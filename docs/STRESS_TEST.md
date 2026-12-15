# 压力测试：36 路任务 + 解码/编码/算法并发上限（v1.4.70，2026-12-15）

> 环境：206.25（BM1684X，8 核 / 6 GiB）。官方指标：单芯片 **32 路 1080P@25fps 实时解码**、
> **12 路 1080P@25fps 编码**。测试方法：保留现有 10 个有画面的任务，用集团安全云平台视频 code
> 新建 26 个通道/任务补到 36 个槽位（4 组 × 9），每个任务 3 个算法（安全帽检测V3 + 船舶-救生衣检测 +
> 反光衣检测，共 **108 个算法-任务实例**），按 6/6/6/8 分 4 批启动，服务端 60s 采样（`/home/linaro/stress_monitor.jsonl`）。

## 1. 数据

| 阶段 | 任务数 | 流分辨率（ok 数） | 实测解码 fps | 约 1080p@25 等效路数 | dmabuf fd | load | CPU(docker) | TPU | RSS |
|---|---|---|---|---|---|---|---|---|---|
| 基线 | 10 | 8×1440p + 1×1080p + 1×4K | 235~243 | 16.8~17.9 | 347（重启后） | 4.8~6.8 | 119~327% | 6~18% | 0.34~0.9G |
| 批1 | 16 | 8×1440p + 3×1080p + 4×720p + 1×4K | 331 | 20.2 | 489 | 4.0 | 339% | 10~14% | 0.69G |
| 批2 | 22 | 10×1440p + 5×1080p + 4×720p + 2×4K | 324 | 19.7 | 655 | 9.0 | 540% | 12% | 1.24G |
| 批3 | 28 | 14×1440p + 6×1080p + 4×720p + 2×4K | 430~472 | 27.9~30.1 | 780 | 11.4~12.8 | 533% | 12~16% | 1.24G |
| 批4 | 36 | 17×1440p + 6×1080p + 10×720p + 2×4K | 461~480 | 26.7~28.9 | 983~1005 | 10.7~14.8 | 575~711% | 22~26% | 1.7~1.9G |

- 「约 1080p@25 等效路数」= Σ(流像素×fps) / (1920×1080×25)；所有数据都来自 `stress_monitor.jsonl` 的两点
  `frames` 差分，采样 60s。
- **解码上限**：观测到最高 ≈ **31 路 1080p@25 等效**（28~36 任务阶段，dmabuf 已接近/越过 1000 软限），
  与官方 32 路 1080p@25（≈1.66 Gpix/s）基本一致（实测 1.5~1.6 Gpix/s）。
- **不同分辨率的实测行为**（源均为 25fps）：
  - 1920×1080：至 28 任务仍 **24.7~25fps**；36 任务掉到 17~19fps（超载）。
  - 2560×1440：8 路时 **25fps**；12 路 20.6fps；17 路 13~15fps。
  - 3840×2160（HEVC）：2 路 14~18fps（本板 4K HEVC 解码远低于 25fps，生产同测 10~17fps）。
  - 1280×720（平台 relay 部分码流）：部分任务源本身只有 10fps 左右（解码 8~14fps，受源与负载共同影响）。
- **算法并发**：36 任务×3 算法 = **108 个算法-任务实例** 同时运行，TPU 占用仅 10~26%、模型调度器
  9 个实例（各模型 2 个），**推理不是瓶颈**；瓶颈是 VPU 解码与 CPU（36 任务时 docker CPU 575~711%
  / 800%，load 11~15）。继续加算法会增加 TPU/VPP，但可先于解码饱和。
- **编码**：用 `h264_bm` 对 1080p@25 黑帧做并行编码（容器内，36 路解码同时运行）：
  4 路并行 20s 内容用 17s（每路≈29fps）、8 路用 28s（≈17.9fps）、12 路用 40s（≈12.5fps）→ 聚合
  ≈ 143~150 fps 1080p，即 **约 6 路 1080p@25 等效**，低于官方 12 路（官方应是空载单编，且我们同时有
  36 路解码、源为合成黑帧）。预览走的是 **JPEG(JPU)** 而非 H.264：单通道/合流 10fps 的 JPEG 编码
  未成为瓶颈（36 任务时仍可预览，详见 `PREVIEW_PIPELINE.md`）。

## 2. 稳定性与限制（重要）

- **36 任务时的 dmabuf 软限**：每任务约 27~28 个 dmabuf fd（10 任务 347、36 任务 ~990-1005），
  默认 `AIDETECT_WATCHDOG_DMABUF=1000`。超过 1000 且**有任务 starving** 时 `main.cpp` 资源看门狗会
  `_exit(1)` 让容器重启；v1.4.69 实测 36 任务曾到 dmabuf=1139 + stalled → 进程退出时某线程卡在 D 状态
  → 容器 PID1 变僵尸、9000 端口仍 LISTEN → 宿主看门狗需整机重启（ADR-102/KI-069 的老问题）。
  **36 任务能跑但长期稳定风险高；28 任务（dmabuf≈780）更稳。**
- 「有画面」的 36 路要求**流本身有效**：集团平台部分 code 设备不在线（`504 device stream is ont online`），
  v1.4.70 用 `gcloud_pull_test.py` 预检后替换了 11 个离线 code；仍有少量流偶发连接失败。
- 帧率看板：`/task/list` 的 `frames`（累计解码帧）做差分；`gapMs`/`lastFrameAgeMs` 看卡顿。

## 3. 长时间监测

- 监控脚本 `/home/linaro/stress_monitor.py`，systemd 服务 `aidetect_stress_monitor.service`
  （`enabled`，开机自启，每 60s 追加一行到 `/home/linaro/stress_monitor.jsonl`，16MB 自动轮转）。
  字段：uptime/load/cpu%/mem/occupancy(cpu/tpu/temp)/任务 health/每任务 resolution+frames+models/
  scheduler 实例数/ffmpeg 进程数/容器线程数/RSS/dmabuf fd 数/docker stats。
  Token 由容器内 `AIDETECT_JWT_SECRET` 现签（30 天有效），重启后自动继续。
- 辅助脚本（都在 `/home/linaro/`）：`box_status.py`（当前状态）、`mon_summary.py`（最近样本+速率）、
  `stress_analyze.py`（按样本输出 decoded fps / 1080p@25 等效 / 资源）、`start_stress.py`（分批启动）、
  `ai_stop_stress.py`（AI 侧停压测任务）。
- 读取示例：`python3 /home/linaro/stress_analyze.py /home/linaro/stress_monitor.jsonl | tail -20`；
  `tail -1 /home/linaro/stress_monitor.jsonl`。

## 4. 持续观测（2026-12-15 10:55 → 11:39，36 任务连续 44 分钟）

- 36 个任务全程 35 ok + 1 connecting（`集团压测任务_15`，code `11000000021322003000` 平台流时有时无），
  没有出现 `resource watchdog` 重启、没有容器重启（`docker inspect` restart=0），`aidetect_stress_monitor.service` 持续采样。
- 解码：约 567~612 fps（**31~32.6 路 1080p@25 等效**），各分辨率：17×1440p≈16.0fps、6×1080p≈19.8fps、
  10×720p≈15.6fps、2×4K≈15.3fps（源均 25fps，属超载分配）。
- 资源：load 8.6~11.4，进程 CPU 48~56%（docker CPU 288~350%/800%），TPU 18~40%，RSS 1.3~1.4GB，
  温度 51~53 / 59~60℃；**dmabuf 从 983 缓慢涨到 1087**（约 +2/min，仍高于 1000 软限但未触发 starving 重启；
  按此速率约 2~3 小时会到 1500 硬限 → 预计资源看门狗会重启一次进程；作为超载压测态可接受，长期稳定态建议 ≤28 任务）。
- 告警：10:45~11:00 自动产生 41 条（39 条带视频）；之后受各算法 86400s 上报间隔限制，只零星新增。
- **算法扩容小测**：给 4 个压测任务再加 2 个算法（抽烟打电话检测 + 人员聚集）→ 共 116 个算法-任务实例，
  日志 `task config changed, hot update`（不重启任务）；TPU 从 24% 升到 32~42%，解码 568~574fps（几乎不变），
  CPU/温度不变 → **推理侧仍有余量（约 2~3 倍空间），瓶颈仍是 VPU 解码与 dmabuf/CPU**。
- 结论：官方 32 路 1080p@25 解码在本板实测可达到约 30~32 等效（约 94~100%）；36 路混合分辨率（43~48 等效需求）
  能全部运行但会按比例降帧；12 路 1080p@25 编码在 36 路解码同时只能做到约 6 路等效（空载未单独测）。

## 5. 最终 soak 快照（2026-12-15 11:49，36 任务连续约 54 分钟）

- 36/36 任务在跑（35 ok + 1 connecting `集团压测任务_15`），**容器 restart=0、resource watchdog=0**；
  dmabuf 自 11:30 起稳定在 ~1050~1075（高于软限 1000 但不再增长，未触发 starving 重启）。
- 解码 588.7fps / **32.4 路 1080p@25 等效**（1440p 16.5fps、1080p 20.1fps、720p 15.8fps、4K 15.3fps），
  load 8.4、进程 CPU 50.7%、TPU 32%、RSS 1.40GB、温度 53/61℃；告警继续按各算法上报间隔自动产生。
- 监测服务保持 enabled/active；`stress_monitor.jsonl` 持续增长，后续读数按第 3 节方法查看。

## 6. 2026-12-15 11:55 超载事故：36 任务把 dmabuf 推到硬限 → 进程重启后 VPU 卡死 → 全黑

- 11:54:48 日志 `resource: dmabuf=1454 above recycle threshold 1350 but viewers are active; waiting for idle`；
  11:55:18 `resource watchdog: dmabuf=1850 rss_mb=1525 (stalled=0), restarting process` → 11:55:21 `hard exit`；
  11:56:22 又出现 `VPU hung reported by a decoder; recycling process to free VPU channels`（进程再次退出）。
- 重启后 VPU 驱动异常：`bmvpu_dec_create failed` / `Failed to open codec` / `PPS id out of range` 持续刷屏，
  36 个任务全部 `connecting`（TPU=0，解码器打不开）→ 前端全黑。**需整机 sysrq 重启才能清 VPU**（ADR-102）。
- 处理：把 26 个 `集团压测任务_*` 在 DB 置为 status=2（`stop_stress_tasks.py`）→ sysrq-b 重启 → 10 个原始任务
  全部恢复 ok（8×2560x1440 + 1×1920x1080 + 1×3840x2160），预览实测 all_1 9.75fps、单通道 10.00fps，
  `Failed to open codec` 归零。之后保持 10 任务正常运行；压测任务保留在 DB（停止态），要再压可用
  `start_stress.py <n>` 分批拉起（建议 ≤28 任务）。
- 结论修正：36 任务不是“dmabuf 平台化”能长期稳定——11:30 后曾有 ~20 分钟平台期（~1060），但 11:50 后再次
  上涨并在 11:54~11:55 跳到 1850 触发硬限。**36 路只能作为短时压测；长期稳定请 ≤28 任务**（28 任务时
  dmabuf≈780、1080p 仍 25fps、解码≈28~30 等效）。当时画面出现噪点/绿块与超载时解码错误
  （PPS/参考帧缺失、VPP 未完成、JPEG 截断丢弃）一致，正常负载（如当前 10 任务）不会出现。
