# 告警视频：生产方案逆向与时间对齐重构（最终版）

> 需求：告警图片时间点应位于告警视频时间段的正中（前后各 5 秒，共 10 秒）；
> 旧实现出现"图片 18:57:24、视频 18:57:10–18:57:20"这类明显偏移。
> 生产盒子 `10.10.207.46` 全程只读，未修改任何文件/配置。

## 1. 生产方案（逆向结论）

`libEdgeSystem.so` / `libdump4.so` 证据：

```
AlarmRecorder
AlarmRecorder::isSameRectAlarm / getLastALarmTime / setLastALarmTime
libdump4::dumper / dump_task / FrameBuffering
Mp4V2Writer::Mp4V2Writer(media_source_info, dump_task)
VideoRecordSec, VideoRecordPath, VideoRecordPrefix, EnableVideoRecord
VideoRecordLimitMB (default 20 MB)
```

生产配置帮助文本：

> "Recording video backtracking ratio (default 0.5, if the duration is 10 seconds and
> set to 0.4, the alarm will be 4 seconds before and 6 seconds after)"
>
> "Set the duration ratio of backtracking from the moment when the alarm is triggered
> to the time before the alarm when recording a video. ..."

链路：**每路一条媒体源** → `FrameBuffering` 按 PTS 保留 ~10s 编码包 → 告警触发
`AlarmRecorder`（同框去重）→ 取 [触发-5s, 触发+5s] → `Mp4V2Writer` 重封装（不转码）。

生产实测（alarm.db id=20525）：图片 OSD **11:55:49**，视频 **11:55:43–11:55:54**
（704×576/25fps/276 帧/11.04s），图片位于中间。

## 2. 旧实现的问题（已复现）

旧实现用 `ffmpeg -c copy -f segment` 环形分片，告警后按**文件 mtime**取最新 5 个分片再
`-c copy -t 10`：

- 分片落盘滞后（要等下一个关键帧），`-reset_timestamps 1` 丢失原始 PTS；
- 没有"告警图片所在帧"与分片内容的任何时间映射；
- 复现结果（20261105_185715）：图片 OSD **18:57:24**，视频 **18:57:10–18:57:20**，
  **视频比图片提前 4 秒结束**——正是用户反馈的现象。
- 另外异步 `decoder.dump()` 被立即 finalize，dump 文件还没写完就被判 missing。

证据：`docs/assets/alarm_before_ring_image.jpg`、`alarm_before_ring_first.jpg`、
`alarm_before_ring_last.jpg`。

## 3. 尝试过但不采用的方案：sail::Decoder::dump()

单模式直接用同一路 decoder 的 `dump(5,5)` 时，时间是对齐的（图片 OSD 19:12:22，
视频 19:12:17–19:12:27，11s/275 帧），但在 30 路 + 2560×1440 部署下触发了一次
`free(): invalid pointer`（libavutil `av_buffer_unref`）导致容器重启、任务全丢。
因此 **dump 不能作为生产告警视频方案**；相关代码保留为多模式回退。

## 4. 最终方案：单媒体源网关 + 时间戳包环

### 4.1 一条上游连接（对齐生产 media source）

每个任务启动一个 `ffmpeg` 网关进程：

```
相机/ISC RTSP（唯一一条上游连接，-c copy）
  └─ ffmpeg 复制为两路本地 MPEG-TS/UDP
       ├─ udp://127.0.0.1:<portA>  → sail::Decoder（预览/检测）
       └─ udp://127.0.0.1:<portB>  → AlarmRingRecorder（告警包环）
```

- 上游只建一条连接，解决 ISC "一个 openUrl 只允许一路" 的会话冲突；
- 两路本地流来自**同一个 ffmpeg 解复用/PTS**，解码帧与包环没有连接间的时钟偏移；
- 端口按 `(group,slot)` 分配（22000 起），网关重启时重新分配/复用；
- 网关 URL 在断流重连时对 `isc://` 重新 resolve。

### 4.2 时间戳包环

`src/alarm_recorder.hpp`（libdump4 等价）：

- 从本地 UDP 读编码包（不解码、不转码），记录 DTS/PTS/关键帧；
- 按首个包的到达时间建立 `wall = wall0 + (dts - dts0)` 映射，保留 `pre+5s`；
- 告警时取 `[alarm-5s, alarm+5s]` 的包，优先从 ≤start 的最后一个关键帧开始；
- 用 libavformat 重封装 MP4，DTS 归零并单调化；不改变分辨率/帧率；
- 写完后 Task 直接 `rename` 到最终路径（不再 ffmpeg `-c copy`，避免时间戳重写丢帧）。

### 4.3 与生产对齐

| 项 | 生产 | 我们 |
|---|---|---|
| 上游连接 | 每路一条媒体源 | 每路一条（ffmpeg 网关） |
| 缓冲 | libdump4 FrameBuffering（PTS） | 时间戳编码包环（PTS/wall） |
| 取窗 | 触发前后 5s，ratio 0.5 | 触发前后 5s |
| 封装 | Mp4V2Writer 重封装 | libavformat 重封装 |
| 解码/预览 | 同一媒体源 | 同一网关的本地流 |
| 告警去重 | `isSameRectAlarm` | 模型窗口 + cooldown（未做同框去重） |

## 5. 验证

### 5.1 旧实现（对照）

| 项 | 相机 OSD |
|---|---|
| 图片 | 18:57:24 |
| 视频 | 18:57:10–18:57:20（10.03s，2560×1440） |

视频结束早于图片 4s。

### 5.2 最终实现（网关 + 包环，容器 30 任务）

告警图 OSD **19:59:43**；视频 **9.96s / 250 帧 / 2560×1440 / 25fps**；
视频第 5 秒帧的 OSD 为 **19:59:42**，画面中白衬衫人员的位置与告警图一致，
即告警图片位于视频正中（±1s）。

证据：`docs/assets/alarm_after_gateway_image.jpg`、`alarm_after_gateway_mid.jpg`、
`alarm_after_gateway_last.jpg`。

### 5.3 预览不受影响

同一网关下 6488 单通道预览 1920×1080 / **9.88fps**，不同帧 79/79，重复帧 0。

## 6. 边界/遗留

- 任务冷启动前 5 秒内告警没有完整预录（生产同样需要预热，KI-024）。
- 同框告警去重、`VideoRecordLimitMB` 配额未实现（KI-027）。
- 包环从非关键帧开始时，个别播放器可能首帧短暂花屏；已优先回退到关键帧，仍建议
  后续补"首帧强制 IDR"（可用硬件编码重编首 GOP）。
- 多解码模式（multi）未走网关；multi 部署仍用包环/worker 回退（KI-026）。

### 5.4 ISC 告警复验（206.68，经 .25，1280×720）

告警任务 `fefe86ed`（camera 1aae，ISC RTSP 经 .25:10444，网关 + 包环）：

| 项 | 结果 |
|---|---|
| 告警图片 OSD | **21:20:12** |
| 视频 | 1280×720 / 249 帧 / 9.946s |
| 视频第 5 秒帧 OSD | **21:20:12**，画面与告警图一致 |
| 结论 | ISC 告警视频同样居中 |

证据：`docs/assets/isc_alarm_image.jpg`、`isc_alarm_mid.jpg`。
## 7. 2026-12-04：RTSP 也走网关+包环；录制时长/回溯比例参数化（v1.4.19）

### 7.1 问题（实测）

- 11,089 条告警里 1,916 条（17%）没有视频；12-04 当天 91 条里 54 条没有（59%）；
  **没有视频的全部是 8 路 RTSP**，有视频的全部是 ISC。
- 日志直接证据：`alarm video failed rc=134`（134 = 128+6 = SIGABRT），即 `--dump-only`
  子进程崩溃；RTSP 直连解码没有本地包环，只能靠这个子进程兜底。
- 侥幸成功的 RTSP 片段：`start_time≈70036.584s`（相机绝对 PTS 未归零，播放器显示
  `0:06 / 9:25:24`）、时长 6.04s、只有后置：告警图 OSD 08:01:13，片段 08:01:14→08:01:20。

### 7.2 修复

1. `Task::use_gateway_ = !file_source_ && (isc:// 或 rtsp://)`：**RTSP 与 ISC 一样走
   `start_gateway()`**（一条 `ffmpeg -c copy` 上游 → 解码 UDP + 包环 UDP），本地 MP4 仍直连。
2. `Task::set_recording_params(duration, ratio)`：`pre=round(duration*ratio)`、`post=duration-pre`；
   `start_recorder/clip_recorder/save_alarm` 全部改用这两个值。
3. **包环保留时长 = pre + post + 2s**（margin=post+2）。原来 margin 固定 5s：
   ratio=0.3（pre3/post7）时，写片段前要等 7s 的 post，期间 3s 的 pre-roll 被挤出环，
   片段只有 8s——已修正。
4. 参数入口（与生产 `VideoRecordSec`/`VideoRecordPrefix` 对齐，走现成"参数配置"页）：
   - `AlarmVideoDurationSeconds` → 显示名「视频录制时长（秒）」，5~30，默认 10；
   - 新增 `VideoRecordPrefix` →「录制视频回溯比例」，0~1，默认 0.5；
   - aidetect 每 30s 调 `GetParamConfigPage` 热更新所有任务。

### 7.3 验证（v1.4.19）

| 项 | 结果 |
|---|---|
| RTSP 片段（第五排，ratio 0.5） | `start_time=0` / **9.96s** / 250 帧 / 2560×1440 |
| 图片位置 | 片段第 5 秒帧 OSD 14:30:35 vs 告警图 14:30:36 → **正中（±1s）** |
| ratio=0.3（参数 API 热改） | 30s 内日志 `pre=3 post=7`；片段仍 9.96s，第 3 秒帧 OSD 14:28:52 vs 图 14:28:55 |
| ratio 改回 0.5 | 日志 `pre=5 post=5`，第 5 秒帧与图同秒 |
| 失败兜底 | 已不再出现 `alarm video failed rc=134`；`--dump-only` 仅极端兜底 |
| 参数页 | `GetParamConfigPage` 返回「视频录制时长（秒）=10」「录制视频回溯比例=0.5」 |

### 7.4 代价与边界

- 每路 RTSP 多一个 `-c copy` ffmpeg（网关 10→18，CPU +3~5%/路）；解码从本地 UDP 读。
- 参数改动会重建包环；正在生成片段的那一段仍用旧窗口。
- 生产对照：`EnableVideoRecord=1 / VideoRecordSec=10 / VideoRecordPrefix=0.5 /
  VideoRecordLimitMB=20`；其告警视频实测 `start_time=0 / 10.24s / 256帧`（704×576）、
  `2560×1440 / 12.2s / 305帧`，今日 4 图 4 视频 1:1。
## 8. 2026-12-19：包环时钟对齐 + 关键帧取最近 + 回溯比例保持（v1.4.81）

### 8.1 问题（实测）

- 10s/回溯 0.5 配置下，告警图明显偏向片段末尾（前多后少）：
  - 2026-12-18 16:55:40：片段 8.84s，起始 OSD 16:55:31、告警图 OSD 16:55:39（约 8s 前置 / 0.8s 后置）。
  - 2026-12-19 10:42:35：碎片 8.52s（2560×1440 H.264，源 GOP≈4s），告警图在约 6.2s；`ring window newest_ms`
    比实际写日志时间超前 2~4s。

### 8.2 根因

1. **包环时钟超前**：`AlarmRingRecorder::loop()` 用探测后第一条包的 DTS 锚定 `now`；`avformat_find_stream_info`
   探测/缓冲的 2~4s 包随后被突发读出，按 DTS 递增获得未来时间，环时间长期比真实墙钟快 2~4s；`request_clip` 按环时间
   等 `alarm+post`，真实只过了 0~2s 就写片段 → 真实窗口前移，图靠近末尾。
2. **关键帧对齐与环内 pre 不够**：片段必须从关键帧起播；旧规则取 ≤alarm-pre 的最后一个关键帧，多出一个 GOP 的
   pre 而 post 不变；环 keep=pre+post+2 在等待 post 的过程中只剩 2s 的 pre 裕量，GOP>2s 时环里没有更早关键帧，
   fallback 取起点之后的关键帧（片段更短、窗口偏移）。

### 8.3 修复（v1.4.81）

- 环时钟：每包 `skew=now-wall_ms`，≤60ms/包 slew `wall0_ms_` 并同步移动环内 wall 时间戳（不跳变，保 DTS 间距）。
- 起播：`choose_clip_start()` 取最接近目标 pre 起点（alarm-pre）的关键帧，距 alarm 锚点 ≥1s；回退：锚点前最后
  关键帧 → 起点后首个关键帧 → 起点后首包。
- 比例：`clip_end_for()` 按 `post_actual = pre_actual × post_/pre_` 计算结束点并等到环到达该点才写；环 keep 改为
  pre+post+6s；冷启动/短环按可用 pre 等比缩短。
- `AIDETECT_ALARM_BIAS_MS` 允许负数（默认 0）；deadline 放宽到 3×窗口+15s。

### 8.4 验证（25，v1.4.81 后）

| 告警 | pre / post | 片段总长 |
|---|---|---|
| 11:01:49 vest（gcloud 1280×720） | 4.70 / 4.70 s | 9.41 s |
| 11:03:01 vest（2560×1440，GOP≈4s） | 6.79 / 6.79 s | 13.57 s |
| 11:03:50 helmet_v3（2560×1440） | 3.42 / 3.42 s | 6.83 s |
| 11:03:57 boat（2560×1440） | 6.78 / 6.78 s | 13.57 s |

- 环时间超前：修复前 +2~+4s → 修复后 **+0.3~+0.9s**。
- OSD 抽帧：11:01:49 片段起始 11:01:44 / 图 11:01:48 / 末尾约 11:01:53；11:02:54 安全帽片段起始 11:02:03 /
  图 11:02:09 / 末尾约 11:02:16（约 50/50）。
- 告警上报 `video=yes` 正常，无 clip 失败。

### 8.5 代价与边界

- 流拷贝必须从关键帧起播，**总时长无法同时保持恰好 10s 且比例精确**；现在优先保证比例（以 alarm 锚点为中心
  pre:post 精确）。总时长随 GOP 变化：4s-GOP 源在 10s/0.5 下实测 6.8~13.6s；冷启动片段等比更短。
- 解码/推理排队仍有约 0.3~0.7s 残差（图内容比锚点略早）；可设 `AIDETECT_ALARM_BIAS_MS`（正数=窗口前移）标定。
- 若要同时严格 10s + 精确比例，需要对首 GOP 重编码或使用 MP4 编辑列表裁剪（未做，见 KI-074 / ADR-157）。
