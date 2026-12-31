<!-- pm:meta
iteration: 141
updated: 2026-12-31
commit: -
-->

# 已知问题与坑

> 两类都记：已知但暂不修的 bug，以及「看起来像 bug 其实是有意为之」的陷阱（后者更值钱）。

## 已知缺陷

### KI-001 INT8 反光衣 bmodel 分类输出全为 0，FP16 正常

- 现象：用盒子上的 `yolov11s_int8_1b_back_reflectivejacket_1.bmodel` 推理，输出 `class_max=0.000000 class_nonzero=0`，8400 个 anchor 的两个分类列全是 0，因此 demo 一个框都出不来。FP16 新权重 `yolov11s_fp16_1b_back_reflectivejacket_1.bmodel` 在同一张图、同一套 letterbox 下 `class_max=0.913574`，62 个 anchor 超过 0.25。
- 复现（在盒子 `/data/CT/project/ai/gh-aibox-src` 下）：
  ```bash
  python3 tests/yolov11_official_demo/probe_model.py \
    --model /data/CT/project/ai/gh-aibox-src/models/BM1684X/yolov11s_int8_1b_back_reflectivejacket_1.bmodel \
    --image tests/yolov11_official_demo/data/images/reflective_jacket_1280x720.jpg --norm 1
  # 输出：output_shape=(8400, 6) class_max=0.000000 class_nonzero=0 anchors>conf=0

  python3 tests/yolov11_official_demo/probe_model.py \
    --model /data/CT/project/ai/gh-aibox-src/models/BM1684X/yolov11s_fp16_1b_back_reflectivejacket_1.bmodel \
    --image tests/yolov11_official_demo/data/images/reflective_jacket_1280x720.jpg --norm 255
  # 输出：output_shape=(8400, 6) class_max=0.913574 class_nonzero=814 anchors>conf=62
  ```
- 触发条件：所有测试到的 INT8 YOLO bmodel 都有此现象，包括 `text_1` 项目的 `yolov11s_int8_1b_source.bmodel`、`yolov11s_int8_1b_nopre.bmodel`、`yolov11s_int8_1b_back.bmodel`、`yolov8s_int8_1b_nopre.bmodel`，以及部署目录里的 `yolov11s_int8_1b_back_reflectivejacket_1.bmodel`（与 `_back.bmodel` md5 相同）。旧 0.5.1 + Python sail 和新 0.5.3 + C++ bmrt 都复现；C++ 路径 3 张图 0 框，但 inference 仍有 2.755 ms，说明推理在跑、只是分类输出为 0。
- 临时绕过/决策：**暂缓 INT8，反光衣改用 FP16**；C++ 代码路径不变。见 `DECISIONS.md` ADR-009。
- 根因猜测：INT8 bmodel 的 Transpose/分类分支在转换或量化后输出被清零；不是单个文件损坏，更像这批 INT8 模型的量化/导出流程有问题。需要重新导出 ONNX、检查 qtable/校准数据，或换一个已知可用的 INT8 模型对比。
- 相关文件：`tests/yolov11_official_demo/probe_model.py`, `run.sh`, `docs/assets/new_fp16_probe.txt`, `docs/DECISIONS.md` ADR-009

### KI-002 官方 demo 不能显示中文类别名

- 现象：用中文 `reflectivejacket.names` 时，检测框上的标签显示 `???`。
- 原因：官方 demo 用 `cv::putText`，OpenCV 的 Hershey 字体只支持 ASCII。
- 临时绕过：验证时用 `reflectivejacket_en.names`（`vest` / `no_vest`）；**新 C++ 服务已改用 `cv::freetype::FreeType2` + 中文子集字体**（`docker/fonts/wqy-subset.ttf`），预览/告警图能显示“穿反光衣/未穿反光衣”；官方 demo 本身仍是 ASCII。
- 相关文件：`tests/yolov11_official_demo/data/reflectivejacket_en.names`, `cpp/yolov8_bmcv/yolov8_det.cpp`, `src/task.hpp`, `docker/fonts/wqy-subset.ttf`

### KI-003 运行 demo 时出现 `/proc/jpuinfo: Permission denied`

- 现象：每次解码图片打印两条 `Failed to open /proc/jpuinfo: Permission denied`，随后仍打印 `Open /dev/jpu successfully`，解码正常。
- 影响：目前只影响日志观感；Docker 化时要确认容器内 `/dev/jpu`、`/dev/bm*` 设备与权限都映射正确。
- 相关文件：无（libsophon/JPU 运行时行为）

### KI-004 链接时出现 `.dynsym local symbol ...` 警告

- 现象：用 GNU ld 链接厂商预编译的 `libbmcv.so` / `libopencv_*.so` 时出现大量 `.dynsym local symbol at index N (>= sh_info of 3)`。
- 影响：只是警告，产物可正常生成并运行；这是新 binutils 对旧 `.so` 的兼容性提示。
- 处理：不抑制、不手改厂商 `.so`；如果以后升级工具链导致链接失败，再记录新 ADR。
- 相关文件：`env/sdk/**/lib/*.so`

### KI-005 旧实现忽略配置的检测节奏

- 现象：后端下发的 `frameInterval`、`detectSection`、`detectThreshold` 在 `ai_package` 里没有生效，代码硬编码每 5 帧、窗口 10、`sum>=6`；告警视频固定 5+7 秒。
- 影响：前端配置改了但行为不变；告警灵敏度/视频长度与需求不符。
- 处理：新实现把这些全部放进 `TaskContext`/`AlarmEngine` 配置，禁止硬编码；见 `SERVICE_TASKS.md` OLD-03/OLD-09。
- 相关文件：`ai_package/Yolo.py:438/468/470`、`ai_package/Damo_Yolo.py:433/463/465`、`ai_package/video_analysis.py:443`

### KI-006 当前 C++ 服务只支持反光衣模型（已解决，迭代 5）

- 原现象：只移植 YOLOv11 后处理，Damo 模型任务失败。
- 现状：`ModelSpec` 注册 5 类 + 反光衣天空；Damo 两输出后处理、逐类 NMS、ROI、每模型告警已接。实测安全帽 7~9、人员 3~6、抽烟 1（conf 0.1）；救生衣参考视频 `2/4/1`（`docs/assets/lifejacket_ref.log`）。
- 残留：真实 ISC 任务仍未联调。
- 相关文件：`src/task.hpp`, `src/model.hpp`, `docs/assets/damo_*.jpg`, `docs/assets/lifejacket_ref.log`

### KI-007 告警视频未生成，`video` 为空（已解决，RTSP）

- 原现象：本地 5 秒 mpeg4 视频 `decoder.dump` 无文件。
- 现状：`dump` 只支持 H.264/H.265，且调用后必须继续读 post 秒；RTSP 实测生成 9.64 秒、2560×1440 H.264、1.44 MB 文件，后端告警详情 `videoPath` 正确。
- 残留：mpeg4 本地视频仍不能 dump；`decoder.dump` 路径字符串必须保持生命周期（已用 `pending_.tmp_path`）。
- 相关文件：`src/task.hpp`, `docs/assets/alarm_video_frame.jpg`

### KI-008 模型调度只有单实例，不是目标调度器（已被 ADR-079 取代）

- 现状：`ModelScheduler` 按 busy 选择实例，满载时扩容到 `AIDETECT_MAX_INSTANCES`（默认 2）；36 路日志出现 2 条 `model loaded: safetyhelmet`。
- 现状：janitor 按 `AIDETECT_MODEL_IDLE_SECONDS`（默认 120s）回收空闲实例；测试 5s 时 `/debug/scheduler` 从 2 实例变为 1。
- 2026-11-12（迭代 40）：全局 `infer_mu_` 已删除，改为 FIFO 公平闸门 + 有界并发（ADR-079）；15 任务并行时等锁 0ms，见 `docs/assets/infer_scheduler_measure_20261112.txt`。
- 相关文件：`src/model.hpp`

### KI-009 4 组合流只验证了 1 路，36 路未压测（部分解决）

- 现状：36 路 640×360/2fps 30 秒，`all_1..all_4` 均返回 1920×1080 3×3 JPEG；硬件 `bmcv` 合流。2026-11-03 复测 36 路全部 running/stop 正常。
- 残留：36 路 1080p/10fps 未证；4 组 MultiDecoder 36×640 可跑，但 36×1080/RTSP 停止会 `Jpu_GetError`/double free，生产仍每任务 Decoder。
- 相关文件：`src/server.hpp`, `docs/assets/service_aggregate.jpg`

### KI-010 Docker 镜像 902 MB，依赖本地 `aibox-api` 基础镜像

- 现状：已用 `/opt/sophon` 软链修复 bmlib `memory_op.so`；镜像 902 MB，依赖 `aibox-api:latest`。
- 影响：首次构建依赖基础镜像；基础镜像升级可能改变 glibc/依赖。
- 处理：见 ADR-015；后续可导入 ubuntu 20.04 rootfs 或多阶段裁剪。
- 相关文件：`docker/Dockerfile`

### KI-011 HTTP/WS 线程/连接，36 路 WS 客户端有上限

- 现象：每个 HTTP/WS 连接一个线程；WS 还有独立发送线程；发送队列最多 2 帧。
- 影响：少量客户端没问题；36 路预览 + 前端多页面时线程数偏高。
- 处理：见 ADR-014；后续换 async Beast 或固定线程池。
- 相关文件：`src/server.hpp`

### KI-012 本地视频读到 EOF 后忙循环

- 现象：本地测试视频结束后，`decoder.read` 持续返回错误，`Task` 每 200ms 打印 `decoder read failed, retry`；生产 RTSP 不会 EOF，但测试日志会刷。
- 影响：只影响本地测试；不崩服，但日志量大、CPU 空转。
- 处理：本地文件读到 EOF 后应退出或 sleep 更长；RTSP 重连另做。
- 相关文件：`src/task.hpp` `run`

### KI-013 ISC 地址未实现（已实现，真实网络不通）

- 现状：`IscResolver` 已实现 HMAC-SHA256 签名 + HTTPS POST + `data.url`；本地 HTTPS mock 验签 `sig_ok=True`，解析出 RTSP 后任务 area 542,296 字节。
- 现状：2026-11-03 探测用户给的 8 个可用通道，配置全部解析到 `10.10.69.250:443`；本盒子 TCP 全部 `Connection refused`，另一台相同配置盒子可用，属于本机网络路由/VPN 差异。
- 相关文件：`src/isc.hpp`, `docs/assets/isc_mock.log`

### KI-014 盒子没有 docker compose 插件，Compose 文件未实际验证（已解决）

- 现状：已安装 Compose v2.29.7 静态二进制到 `/usr/local/bin/docker-compose` 和 `/usr/local/lib/docker/cli-plugins/docker-compose`；`config/up/ps` 与任务 area 实测通过。
- 注意：Compose 文件要求 `AIDETECT_JWT_SECRET` 环境变量，否则 `config` 直接报错。
- 相关文件：`docker/docker-compose.yml`, `README.md`

### KI-015 救生衣模型缺清晰测试样本（已解决）

- 现象：`lifejacket` 原图 704×576 人物太小，整图未检出。
- 现状：`reference/video/未穿救生衣_1/2/3.mp4` 三段视频分别 `detections=2/4/1`，见 `docs/assets/lifejacket_ref.log`；裁剪样本也曾 `1`。
- 残留：无（更多现场样本仍可补）。
- 相关文件：`docs/assets/lifejacket_ref.log`, `docs/assets/damo_lifejacket.log`

### KI-016 36 路压测不是 1080p/10fps 全规格

- 现象：默认 36 路测试使用 640×360、`frameInterval=25`（1fps 检测）、`AIDETECT_PREVIEW_INTERVAL_MS=500`（2fps 预览）。
- 结果：36 个任务 30 秒稳定，RSS 375 MB，CPU 331%，TPU 24%，2 个模型实例；默认不宣称 36×1080p/10fps。
- 现状：`AIDETECT_DECODE_MODE=multi` + 640 预览时，32/36×1080 输入可 32/36 running、stop 后 `running=[]`，服务存活；32×1080/10fps 实测 CPU 44%、TPU 6%。MultiDecoder dump 补丁对本地 640 告警生成 1.07 MB 视频；RTSP/ISC 的 multi 视频 `Decoder::dump` 崩溃，ISC/RTSP 仍用 `single`。默认 `single` 保留视频。`HighResGate` 默认 12 路。
- 相关文件：`docs/assets/service_load.log`
- 相关文件：`docs/assets/service_load.log`

### KI-017 真实 ISC 需要代理，开发盒直连被拒

- 现象：开发盒 `10.10.206.68` 到 `10.10.69.250:443` TCP `Connection refused`；同网段 `10.10.206.25` 可直连。
- 现状：通过 .25 的 10443（HTTPS）/10444（RTSP）TCP 代理，8 个通道中 7 个出图；八所预制区 RTSP open 失败，25K 偶发 DESCRIBE 500。ISC 解析出的 RTSP 可在 multi 读帧，但 multi 告警视频崩溃，生产用 single。
- 处理：正式网络放行或把代理做成 systemd；见 `docs/ISC_PROXY.md`。
- 相关文件：`src/isc.hpp`, `docs/ISC_PROXY.md`

### KI-018 模型空闲实例不回收（已解决）

- 原现象：`ModelScheduler` 只扩容不回收。
- 现状：janitor 每 5s 扫描，超过 `AIDETECT_MODEL_IDLE_SECONDS` 且 busy=0 的冗余实例被回收；测试 5s 从 2 实例变 1。
- 相关文件：`src/model.hpp`

### KI-019 强杀进程可能锁死 JPU，需重启恢复

- 现象：反复 kill 测试进程后，`cv::imencode`/`bmcv.imencode` 卡在 `jpu_ioctl`；本地 640 也卡；重启盒子后 JPU refcount 0，全部恢复。
- 影响：生产 stop 要走优雅停止；`/task/stop` 会 join 线程，不要直接 kill -9。
- 处理：服务端已按 task stop/join；运维避免强杀；如锁死只能重启。
- 相关文件：无（驱动行为）

### KI-038（已修复）MP4 通道反复黑屏「正在重连」= 直连解码未节流 + EOF 当故障

- 现象（2026-11-19）：所有 MP4 通道预览每 2~4s 在画面和黑底白字「正在重连」之间来回闪，
  看起来像网络抖动，实际 MP4 是最稳定的源。
- 根因：`sail::Decoder` 直连本地文件时按解码速度跑（3~9s 的测试片 1 秒内播完），
  播完 `read()` 返回 EOF；代码把 EOF 当“连续 5 次读失败”，每次都
  `publish_status("正在重连监控视频流...")` 推一张黑底白字状态帧，然后重开——
  `decoder reconnected` 实测 **125 次/分钟**。
- 修复（迭代 70）：`probe_file_fps()` 用 libavformat 取帧率，按 `1000/fps` 节流；
  文件 EOF 视为循环点，立即重开且**不推状态帧**；读失败连续 3 次（≈0.6s）才显示重连。
- 验证：18 路 MP4 全 ok、60s health 零翻转、`decoder reconnected` 0、WS 抓 106 帧无黑底帧。
- 别再退回“文件走 ffmpeg 网关”：实测 18 路 MP4 网关 + 全通道 ring 会触发 codec-open
  风暴把 VPU 会话耗尽（全盒 `Failed to open codec`，只能重启盒子）。

### KI-039（已修复）告警视频消失 + 文件名 19700101

- 现象（2026-11-19）：告警图片在、视频目录空；偶尔有文件但名字是 `19700101_101259.mp4`。
- 根因：① 容器沿用压测 env `AIDETECT_NO_DUMP=1` + `AIDETECT_ALARM_RING=0`，packet ring
  与 sail dump 都被关，只剩 `--dump-only` worker，而 worker 打不开 ISC 一次性 URL
  （rc=5/139）；② `save_alarm` 把 `now_ms()`（steady_clock）当 wall clock 写文件名。
- 修复（迭代 70）：告警时间用 `system_clock` 反推帧时刻，`AlarmRingRecorder` 同步改
  wall clock；packet ring 只在有网关 fan-out 的通道启用（不额外占相机会话），
  其余通道继续走 worker。
- 验证：ISC 任务 `/debug/trigger_alarm` → `packet ring clip frames=249 duration_ms=9946`，
  1.2MB H.264 1280×720/9.95s；图片名 `20261119_235229.jpg`。
- 注意：`NO_DUMP=1` 下 RTSP 直连通道的 worker 只有后置窗口，没有 pre-roll（见 README 下一步 13）。

### KI-040（已记录）codec-open 风暴会耗尽 VPU 会话，重启进程无效

- 2026-11-19 调试 MP4 网关方案时复现：几十路解码器同时 open 失败重试后，全盒
  `bmvpu_dec_create failed` / `VPU_DecIssueSeqInit queueing fail`，此时连本地单个 MP4
  都打不开（`--dump-only` rc=124/5），`docker restart` 无效，**只能重启盒子**。
- 预防：部署前先确认解码路径不产生“全通道同时重开”；改配置后看
  `Failed to open codec` 计数是否持续增长，一旦增长立即停手，别叠加实验。

### KI-041（已修复）人形分数被类别 sigmoid 砍半，0.8 阈值永远不过

- 现象：MP4 通道（生产告警视频片源）完全没有人形框，反光衣/安全帽/抽烟/救生衣全不触发。
- 根因：`postprocess_yolov5` 用 `score = obj * sigmoid(class_logit)`；`people`/`people_big`
  的 4 个类别列在导出模型里恒为 0，`sigmoid(0)=0.5`，0.89 的人形被记成 0.44，低于
  `threshold_for_people`（生产默认 0.8，任务里常配 0.8）。生产按 obj 计分。
- 修复（迭代 71）：`ModelSpec.obj_only`，people/people_big 用 obj 计分、只出 1 类框。
- 验证：同帧人形 obj 0.89 → 检测框 score 0.89 → 反光衣/抽烟立即出框。
- 别再改回：任何“给 people 乘类别概率”的写法都会让人形整体消失。

### KI-042（已修复）deep 人形模式只换模型不切瓦片，远处的人直接消失

- 现象：4K/2.5K 通道画面里明显有工人，模型一个框都不出（整帧 max_obj=0.05）。
- 根因：整帧 letterbox 到 832×480 后远处工人只剩几十像素；生产 `enable_people_deep_mode`
  实为 `get_deep_mode_board_boxes_from_any_detection`：按 0.6×W/H 切 4 块（20% 重叠）
  逐块推理再合并（REA：字面量 0.6/0.4 + 长度 4 的矩形数组）。
- 修复（迭代 71）：`run_detection()` 对 deep 任务跑 4 瓦片 + NMS，结果按
  `AIDETECT_PEOPLE_DEEP_INTERVAL_MS`（默认 1200ms）缓存。
- 验证：测试_1 同一帧 0.6 瓦片 obj 0.89（整帧 0.05），测试_6 4K best 0.887。
- 代价：每任务每 1.2s 4 次推理，整机 CPU 约 +100%。

### KI-043（已实现）生产目标框状态机：蓝框→蓝标签→5s 红框红标签

- 生产告警图实证：NoVest 告警画**人形框**+红底白字；NoHelmet 告警画**人头框**+红底白字。
- `MinorHelmetDet::boxesCropPolicy` 反编译可见 `状态==2 && >5000ms` 的确认逻辑 → 5 秒。
- 我们：基础人形/人头框蓝色常显；告警目标出现时蓝框+蓝底白字（带倒计时）；5s 后红框+红底白字；
  V3 用人头框、反光衣/安全帽/抽烟/救生衣用人形框；同一人被属性框覆盖时隐藏蓝色基础框。
- 验证：测试_18 蓝框+「未戴安全帽 5s」蓝标签+红标签；测试_1 5s 后红框红标签。

### KI-044（已修复）反光衣裁剪用“上 30%”导致人人判“未穿”

- 生产 `MinorVest::boxesCropPolicy`：CropPolicy 矩形 = 源人形框，宽高比例 0xFF/0xFF（100%）。
- 我们原来取人形框上 30%（只含头部），反光衣模型看不到衣服 → 全部“未穿反光衣”。
- 已改为整框裁剪；但 4 头分类器在 38~50px 小裁剪上仍不区分穿/不穿（见 KI-045）。

### KI-045（记录，未完全解决）4 头反光衣分类器在低分辨率裁剪上不区分穿/不穿

- `tools/attr_probe` 实测（测试_18，704×576）：穿橙色/黄色背心的工人与穿棕色外套的工人
  head0 都是 0.95~1.00；已排除归一化（1/255）、BGR、拉伸 vs letterbox 的差异。
- 4K（测试_2，155~215px 宽）无背心人员 head0=1.00（正确），但缺高分辨率“穿背心”正例校准。
- 缓解：`AIDETECT_ATTR_MIN_CROP_W/H`（默认 40×80）跳太小裁剪；根治需生产 4K 正例做类别/阈值校准。



### KI-046（已修复）看门狗 _exit 不释放 ISC 会话 → 全通道 500 / 无画面  - 2026-11-21 15:26：dmabuf=1003，看门狗直接 `_exit(0)`，解码器未关闭 → 上游 ISC 会话堆积 →   ISC 对所有通道返回 500，容器随后 Exited(255)（`--restart` 未生效，需 `docker start`）。 - 修复：`TaskManager::stop_all()`（逐个 `Task::stop()`+`join()`，触发 RTSP TEARDOWN），   看门狗先优雅停任务再退出（v1.0.9）。  ### KI-047（未解决）dmabuf 缓慢泄漏  - 现象：20h 从 ~130 涨到 1003，触发看门狗。 - 推断：`process_frame` 每帧 `sail::BMImage copy(handle, ...)` + `make_shared` 供推理队列，   未池化（生产是池化输入）。下一步改成每任务双缓冲池 + 在飞标记。  ### KI-048（取舍）基础出框阈值恢复 0.8，小目标不再出框  - 迭代 72 用 0.5 让测试_17/4 出框，但 4K 远景纹理 0.5~0.6 的误检全部被画出来（“框乱飞/屋檐框”）。 - 恢复生产阈值 0.8；测试_17/4 这类 obj 0.47~0.56 的通道暂时无框，待确认生产是靠人头/人数模型出框。  ### KI-049（已改）抽烟误报：行为算法改用上半身裁剪  - 整人裁剪 +10% 时 256×256 里香烟只有几像素；改为上 60%（宽 1.10、上边 -5%），贴近生产 minorId=4。

### KI-050（已修复）4K 预览框/标签缩到左上角 1/4

- 4096x2160 通道预览时 `render_jpeg` 用成员 `frame_w_` 缩放，而传入的已是缩放后的
  `preview_img_` 且框已按 pv_scale 缩过一次 → 二次缩放。改为按传入帧自身尺寸缩放。

### KI-051（已修复）反光衣“人人判未穿”

- 4K 实测（attr_probe）：整人裁剪对穿/不穿都给 0.96~1.00（无区分度）；上半身 50% 裁剪下
  未穿=1.00、穿=0.50~0.80。改为上半身 50% 裁剪 + 阈值下限 0.95。
- 验证：测试_6 黄背心工人不再误报；测试_2 白 T 恤工人仍正确报“未穿反光衣”。

### KI-052（已量化：稳态 ~840，无每轮泄漏；基线偏高）dmabuf

- 推理输入已改每任务双缓冲池（infer_buf_[2] + in-flight 标记，InferJob::release 归还）。
- 逐分钟采样（17:52~17:58）：843/839/843/844/842/841，同期每分钟 49~100 条 ISC 重连、33~60 条错误
  —— 围绕 840 振荡、**无增长趋势**，说明池化已堵住每轮新建 BMImage 的泄漏。
- 但 840 相对生产（DecodePool 共享解码器 ~133）偏高；36 路单解码器模式的稳态基线。
  看门狗阈值 1000 仍可用，后续可按组共享解码器降低基线。

### KI-053（未解决）测试_17/4 小目标不出框

- obj 0.47~0.56，低于生产 0.8 阈值；生产能出框疑似来自人头/人数模型，需继续 REA。

## 刻意为之的「坑」

### TRAP-001 `BUILD_TYPE=pcie` 在 aarch64 上表示“原生编译”，不是 PCIe 卡

- 看起来像：以为要插 PCIe 加速卡，或者以为编错了平台。
- 实际是：sail 上游脚本用 `BUILD_TYPE=pcie` 表示 native 构建分支；在 aarch64 盒子上直接编出 SoC 可用的 `.so`。交叉编译才用 `BUILD_TYPE=soc`。
- 依据：`DECISIONS.md` ADR-002
- 改了会怎样：改成 `soc` 会走交叉编译分支，要求 `aarch64-linux-gnu-g++` 和 `LIBSOPHON_BASIC_PATH`，当前盒子没装交叉工具链，直接失败。

### TRAP-002 构建命令里的 `-Dthe_libbmcv.so=...` 不能删

- 看起来像：一个多余的、带点的奇怪变量。
- 实际是：上游 native 分支靠这个变量把 bmcv 加进 `basic_link_libs`；我们绕过了 `find_package(libsophon)`，不传就会留下 44 个未定义 bmcv 符号，`libsail.so` 的 `NEEDED` 里也没有 `libbmcv.so.0`。
- 依据：`DECISIONS.md` ADR-003
- 改了会怎样：`test_sail` 可能在加载/调用 bmcv 时失败；更隐蔽的是 demo 自己链接了 bmcv，可能“看起来能跑”，但其他只链 sail 的程序会挂。

### TRAP-003 官方 demo 的 classnames 解析会吃掉每行最后一个字符

- 看起来像：类别名文件随便用 LF 换行就行。
- 实际是：`yolov8_det.hpp` 里 `line = line.substr(0, line.length() - 1);` 假设行尾有 `\r`；用 LF 文件时会把 `vest` 变成 `ves`。
- 处理：本仓库的 `.names` 文件用 CRLF；新增类别名文件也必须 CRLF，或者改解析代码。
- 相关文件：`tests/yolov11_official_demo/data/*.names`, `cpp/yolov8_bmcv/yolov8_det.hpp`

### TRAP-004 反光衣 FP16 必须 `/255`，不要照搬旧代码的 `ab=[1,1,...]`

- 看起来像：所有 YOLO bmodel 都应该按 0-255 喂，或者都按 0-1 喂。
- 实际是：新反光衣 FP16 `yolov11s_fp16_1b_back_reflectivejacket_1.bmodel` 实测 `norm=1` → 534 个 anchor 误检；`norm=255` → 62 个正常。旧 Python 的 YOLO11 分支用 `convert_to(alpha=1, beta=1)`（0-255），不能照搬。
- 依据：`docs/assets/new_fp16_probe.txt`
- 改了会怎样：0-255 会让分类分数虚高、误检暴增；0-1 喂 Damo 模型则分数塌陷。归一化必须作为模型注册表元数据。

### TRAP-005 `SAILConfig.cmake` 的 `find_library` 路径要补 `${SAIL_LIB_DIRS}`

- 看起来像：装完 sail 后 `find_package(SAIL)` 应该直接可用。
- 实际是：上游 `SAILConfig.cmake.in` 里的 `find_library(... PATHS ${SAIL_LIB_DIRS} ...)` 在 `configure_file()` 时被提前展开成空，安装后的 config 变成 `PATHS  NO_DEFAULT_PATH`，`SAIL_LIBRARY` 为 NOTFOUND。`setup_sdk.sh` 安装后用 `sed` 补回了 `${SAIL_LIB_DIRS}`。
- 处理：如果手工重装 sail，记得重新跑 `setup_sdk.sh`，或手动检查 `env/sdk/sophon-sail/lib/cmake/SAILConfig.cmake`。
- 依据：`DECISIONS.md` ADR-003 同类的“上游构建脚本坑”
- 改了会怎样：`find_package(SAIL)` 静默找不到库，CMake 报 `SAIL_LIBRARY-NOTFOUND`。

### TRAP-006 AI 服务只验证 token，不签发

- 看起来像：AI 服务应该提供 `/get_token`、`/refresh_token`。
- 实际是：token 由前端/后端自己签发；AI 只在 HTTP/WS 入站时验证（HS256/iss/aud/7 天），出站调后端时用 `create_jwt("admin")` 自己签。旧源码也没有签发接口。
- 依据：`docs/INTERFACES.md` §1
- 改了会怎样：多写两个没人调的接口，还要凭空造用户库；更容易把认证职责搞乱。

### TRAP-007 `/task/start` 的 `pid` 是服务进程 PID，不是任务线程/子进程

- 看起来像：前端应该用这个 pid 去停任务。
- 实际是：服务是单进程，`pid` 只是兼容字段；前端停任务只传 `taskId`，AI 按 `taskId` 停对应线程。
- 依据：`docs/INTERFACES.md` §2.1
- 改了会怎样：如果前端把 pid 当任务句柄，重启/多任务时会停错或停不掉；不要引入“pid 即任务”的假设。

### TRAP-008 Docker 基础镜像 Debian 12 需要手工补 OpenSSL 1.1

- 看起来像：基础镜像里有 `libssl.so.3` 就够了。
- 实际是：二进制的 `libsail`/OpenSSL 依赖 `libcrypto.so.1.1`，Debian 12 只有 `.so.3`；Dockerfile 从 `docker/lib/` 拷贝 1.1，并设置 `LD_LIBRARY_PATH`。`ffmpeg` 也要用 SDK 的，不是系统自带的。
- 依据：`docker/Dockerfile`, ADR-015
- 改了会怎样：容器启动时报 `libcrypto.so.1.1: cannot open shared object file`，或告警视频 `ffmpeg: not found`。

### TRAP-009 `image_copy_to` 要求输入/输出格式一致

- 看起来像：任意 `BMImage` 都能直接贴到 canvas。
- 实际是：`cv::imdecode`/`resize` 的格式可能是 `BGR_PACKED`，canvas 若是 `BGR_PLANAR` 会抛 `mismatch BMImage` 甚至 abort；Aggregator 在 copy 前显式 `convert_format` 到 canvas 格式。
- 依据：`src/server.hpp` `Aggregator::loop`
- 改了会怎样：合流线程崩溃/黑图。

### TRAP-010 `decoder.dump` 只支持 H.264/H.265，且必须继续读 post 秒

- 看起来像：调用 `dump(5,5,path)` 后 sleep 等文件即可。
- 实际是：`dump` 只开始写，文件在继续 `decoder.read()` 的 post 秒内才落盘；且 mpeg4 会报 `only support h264 and h265`。另外传给 `dump` 的 path 字符串必须活到写完。
- 依据：`src/task.hpp`, `docs/assets/service_video.log`
- 改了会怎样：视频为空、内存踩坏/`corrupted size vs. prev_size`。

### TRAP-011 告警视频 path 生命周期

- 看起来像：`std::string tmp = ...; decoder.dump(..., tmp);` 返回后就能扔掉。
- 实际是：C++ `dump` 可能保留 path 指针异步写；必须用 `pending_.tmp_path` 成员保持生命周期。之前用局部 string 导致 dump 后堆损坏。
- 依据：`src/task.hpp` `save_alarm`
- 改了会怎样：进程 abort。

### TRAP-012 Docker 里 bmlib 仍找 `/opt/sophon/libsophon-current`

- 看起来像：设置了 `LD_LIBRARY_PATH=/opt/sophon-sdk/...` 就够了。
- 实际是：bmlib 的 a53lite runtime 硬编码 `/opt/sophon/libsophon-current/lib/dyn_load/memory_op.so`；Dockerfile 必须建 `/opt/sophon/libsophon-current` 软链，否则容器启动 `bmlib api fail`/`bm_memset_device failed`。
- 依据：`docker/Dockerfile`, `docs/assets/docker_final.log`
- 改了会怎样：容器反复重启。

### KI-020 multi 解码组在大量失败源下会拖死组内正常通道

- 现象：30 个后端任务（多数 ISC `missing data.url`/`500`）用 `AIDETECT_DECODE_MODE=multi`
  启动后，4 个 MultiDecoder 组的解码线程被失败通道占住，正常通道（如 6488 摄像机）
  也停止出帧；切换 `single` 后 6 个可达通道恢复（704×576/1280×720/1920×1080）。
- "组内隔离"解释：multi 模式是 4 个 `sail::MultiDecoder` 实例 × 9 个 channel，同一组
  的 9 路共享该实例的读/重连线程和 VPU 队列；某一路源失败时，SAIL 会在组实例里反复
  reconnect/报错，其他路即使源正常也可能排不到帧。single 模式是每个 Task 一个
  `sail::Decoder`，失败只影响自己（但更耗句柄/内存），所以当前部署用 single。
- 影响：多路部署的预览/检测容量取决于源可达性，不能宣称 30 路全部可用。
- 绕过：当前生产容器用 `AIDETECT_DECODE_MODE=single`（每任务独立 Decoder）。
- 待办：失败通道隔离（组内重建/降级）、按源失败率踢出任务、恢复后重新加入。
- 依据：`docs/PROGRESS.md` 迭代 6、容器 `single`/`multi` 对比。

### KI-021 生产 Web 登录凭据不可用，未做生产 UI 端到端采样

- 现象：`http://10.10.207.46/` 登录页需用户名/密码，已知的 `Admin/admin` 组合无法登录；
  为避免影响生产，未做口令尝试。
- 影响：生产预览的端到端（浏览器实际播放）没有采样；技术方案结论来自只读的进程/连接/
  二进制符号/配置帮助文本，以及开发盒同硬件的复现。
- 绕过：用 `libEdgeSystem.so` RTTI/字符串 + `libboard_sdk_bm.so` DWARF 符号 +
  `QualityOfPreview` 配置说明还原方案（见 `docs/PREVIEW_PIPELINE.md`）。
- 待办：拿到生产只读账号后，用浏览器抓一次生产预览的 JPEG 流做帧率/分辨率对照。

### KI-022 预览 JPEG 质量暂无档位

- 现象：`bmcv.imencode` 使用 SAIL 默认质量，1080p 单通道约 4.3 MB/s；生产有
  `QualityOfPreview`（0/1/2 或 5~100）。
- 影响：带宽/画质不可调；低带宽现场可能需要降质。
- 待办：增加 `AIDETECT_PREVIEW_QUALITY`，映射到硬件 JPEG 质量参数。
### KI-023 206.68 到 ISC 的直连 ACL 仍存在；10445 转发已加，30 路 RTMP 仍受限

- 现象：`206.68 -> 10.10.69.250` 的 83/443/554/1935 直接连接仍 `refused`；`.25` 的
  10443/10444/10445 转发可用；生产 `207.46 -> 10.10.69.250:1935` 大量 ESTAB。
- 影响：当前只能经 `.25`。30 路 RTMP 经 10445 仅 1 路 ISC 出图（ISC RTMP 会话/
  转码容量）；30 路 RTSP 经 10444 为 **6 路 ISC + 1 路直连**，仍低于生产。
- 绕过/现状：部署以 `AIDETECT_ISC_PROTOCOL=rtsp` + 10443/10444 为主；10445 RTMP 已
  作为可选路径保留（单路 8.5fps 验证通过）。
- 待办：网络放行 443/554/1935，或提升 .25/ISC 的 RTMP 并发/转码容量后再切 RTMP。

### KI-024 任务冷启动前 5 秒内告警没有完整预录

- 现象：任务刚启动、decoder 缓冲不足 5s 时触发告警，dump 只能给出已有部分或只有 post；
  这是所有"前 5s 预录"方案的共性（生产同样需要预热）。
- 影响：刚启动立刻告警时，图片可能靠近/位于视频开头，而不是正中。
- 待办：任务启动后前 N 秒的告警在 reason 里标注"预录未就绪"，或先丢弃前 5s 告警。

### KI-025 部分 ISC 相机在流媒体网关侧返回 500/超时

- 现象：Artemis `previewURLs` 对相机 `23595aa2...`/`f72a...`/`75019c...` 能返回 URL，
  但 RTSP 网关 `DESCRIBE` 返回 `500 Internal Server Error` 或读超时；`6fbed442...`
  直接是 `Camera not found`。
- 影响：这些通道无论怎么重连都没有画面，属于 ISC/相机侧，不是本机解析失败。
- 待办：ISC 侧核对相机在线状态、`streamType`、`transcode` 与网关会话上限；恢复后复测。

### KI-026 multi 模式的告警视频仍不是"单媒体源"

- 现象：单模式已改为"ffmpeg 网关（一条上游）+ 两路本地 MPEG-TS"，解码与包环共用同一
  PTS；multi 模式未走网关，仍直接用相机/ISC URL + 包环/worker，可能再建一条流连接。
- 影响：multi 部署下 ISC 双会话竞争仍可能出现；单模式已与生产"一路媒体源"一致。
- 待办：multi 也改成单媒体源/共享包队列，或恢复 single 作为唯一模式。

### KI-027 告警同框去重与录制配额未实现

- 现象：生产 `AlarmRecorder::isSameRectAlarm`/`lastAlarmTime` 对同框告警去重，并有
  `VideoRecordLimitMB=20` 配额；我们只有模型窗口 + cooldown，没有同框去重/录制配额。
- 影响：同一目标持续停留可能重复产生告警；长时间告警录制可能占盘。
- 待办：按生产补同框去重、`VideoRecordSec/LimitMB/Path/Prefix` 配置。
### KI-028 sail::Decoder::dump 在 30 路/1440p 下会崩溃

- 现象：单模式开启 dump 后，告警视频正常生成且图片居中，但进程在告警上报后
  `free(): invalid pointer`（libavutil `av_buffer_unref`）崩溃，容器重启、30 个任务全丢。
- 影响：dump 不能作为生产告警视频主路径；当前显式 `AIDETECT_NO_DUMP=1`。
- 绕过：单模式用 ADR-026 的"网关 + 时间戳包环"；multi 用包环/worker。
- 待办：向 SAIL/算能反馈复现；在 SDK 修复前不要在生产打开 dump。
### KI-029 改通道地址做 MP4 回放后容器 PID1 变 zombie、9000 端口残留

- 现象：把 b062 的 `tb_channel.address` 临时改成 `/data/.../media/*.mp4`，重启
  aidetect 后进程退出但 PID1 为 `[aidetect] <defunct>`，旧 socket 仍占
  `0.0.0.0:9000`；`docker restart`/`docker rm -f` 都会卡住，最后 `kill` shim
  + 删容器 + 用原 env/binds 重建才恢复。
- 影响：期间 AI 服务不可用；需要 reboot 才能彻底清掉孤儿 netns/socket。
- 绕过：不要用“改线上通道地址 + restart”做回放；要回放就建独立临时通道/任务，
  或直接用离线片段验证。若已卡住：`ps -o pid,ppid,stat -p <容器PID>` 看到
  `Zsl`，`kill -9 <containerd-shim PID>`，`docker rm -f`，再按
  `.work/dev/_recover_aidetect.sh` 的 env/binds 重建。
- 待办：把回放做成独立的 `AIDETECT_DEBUG` 测试任务，不碰线上通道。

### KI-030 合流瓦片偶发一帧彩色花屏（已加丢弃/保留上一帧防护，根因未定位）

- 现象：2026-11-12 抓 all_1 合流时，9 格中的测试_6 格出现过一帧彩虹色块（同一时刻
  测试_6 的单通道预览正常、无花屏）；随后 24 帧复抓正常。
- 复现：`node .work/browser/cap_long.js all_1 .work/m1_now 40`，约 60 帧里 1 帧。
- 影响：合流画面偶尔闪一帧彩色块，不影响检测/告警；单通道不受影响。
- 猜想：合流 composer 每 100ms 取 9 个瓦片 JPEG 解码后 `image_copy_to` 到画布，
  如果某一格拿到的是刚被替换/正在编码的瓦片会解出坏图；也可能是该路解码线程
  偶发丢包（4K/4096 源，UDP 缓冲已 8MB）。
- 待办：给瓦片 JPEG 加完整性校验（SOI/EOI + 解码失败重试一次），或 composer 在
  解码失败时保留上一帧缓存而不是贴黑/贴坏图；需要时单独压测复现。
- 2026-11-12（迭代 41）：已加防护——瓦片编码后校验 SOI/EOI（`jpeg_markers_ok`），
  不合格直接丢弃；composer 解码失败时保留上一帧瓦片而不是贴黑/纯色。
  但**根因仍未定位**（仍可能是该路解码丢包），需要时单独压测复现。
- 相关文件：`src/server.hpp`（`Aggregator::loop`）、`src/task.hpp`（`render_tile_fast`）

### KI-031 33 个任务并行时预览约 2fps（盒子容量上限，不是推理调度）

- 现象（2026-11-13 现场，33 个任务同时 running）：测试_2 单通道 2.1fps、
  all_1 合流 2.3~2.6fps；测试_2（4K）单轮检测 199~836ms（15 任务时 22~32ms）。
- 实测排除项：`infer stats` 5s 内约 400 次推理，`wait_avg=0`、`peak_pending=5~9`，
  即推理准入队列**没有排队**；并发 2 与 4 的帧率/检测轮完全一样。
- 结论：33 路解码 + VPP/JPU 共享硬件 + 预览跟踪的 CPU 开销（aidetect 约 258% CPU，
  CPU 空闲 39%）才是瓶颈。15 任务以内表现正常（同一测试_2 5.8fps）。
- 处理：默认并发保持 2；30+ 任务场景要么减少每任务算法数（4~5 个 → 2~3 个）、
  要么降低预览订阅数量，或换更高算力盒子。需要时可做“按总任务数自适应降检测节奏”。
- 相关文件：`src/model.hpp`（闸门）、`src/task.hpp`（检测节奏/预览）、
  `docs/assets/infer_scheduler_measure_20261112.txt`
### KI-032 合流预览帧率仍略低于生产（33 任务 6.5~7.1fps vs 生产 22 任务 8.7~9.2fps）

- 2026-11-13（迭代 44/45，均按“启动后 ≥3 分钟、连测 3 次”口径）：每算法节奏 +
  预览缩放一次把合流从 2.8 提到约 3.0；再让**检测裁剪也用缩放帧**后
  合流 **6.5~7.1fps**、all_2 5.2fps、2.5K 单通道 6.3~8.1fps（生产 720p 单通道 4.9fps）、
  4K 测试源单通道 2.5~3.2fps。生产当前只配置 22 个任务，合流 8.7~9.2fps。
  现场 33 个任务里只有 21 个 health=ok（6 connecting、6 stalled，项目部网络/ISC 侧），
  所以是“21 路有图 vs 生产 22 路”的同量级对比，合流仍差约 25%；
  剩余因素主要是 12 路 4K 测试源和合流瓦片的渲染预算。

- 现象（2026-11-13，网页只读实测）：
  - 生产 `10.10.207.46`：22 个任务，合流 1920×1080 **8.7~9.2fps**，
    单通道 **1280×720 4.9fps**；
  - 我们 `.25`：33 个任务（多 11 个），合流 **2.5~3.0fps**、单通道 **2.0~2.5fps**。
- 已排除：推理闸门 cap=4 时 `wait_avg=0`、`peak_pending=8~10`，
  单轮检测 72~399ms；把预览降到 720p、加积压降节奏都只带来小幅提升。
  因此瓶颈是 **33 路解码 + 每任务 4~5 个算法的 VPP 预处理 + 预览/合流编码
  抢同一套 VPP/JPU**，不是调度排队。
- 下一步（按生产结构重构）：`ImageInference` 每算法独立实例与节奏、按算法的
  frame-skip 令牌（生产 `onAllAlgoSkipped`/`algoSubmitted` 的语义）、把 33 任务
  的推理需求从 ~104 次/s 压到 ~50 次/s；另需对比同任务数（22）下的帧率。
- 相关文件：`src/model.hpp`、`src/task.hpp`、`docs/assets/prod_preview_channels_20261113.png`

### KI-034 ISC 凤凰咀两路 + 乙烯南路2/排水渠1 仍无画面（ISC 侧）

- 2026-11-13（迭代 46）：ISC 改走子码流后，11 路里 7 路恢复。剩余：
  - 广航局-三公司-凤凰咀-游客中心 / 博物馆：gateway `method DESCRIBE failed:
    500 Internal Server Error`（ISC 侧拒绝；生产预览页游客中心同样 0fps）；
  - 疏浚公司-泉惠项目-乙烯南路2：connecting；排水渠1：stalled（2560×1440）。
- 这些不是本机取流代码问题（`isc.hpp` 三个快照逐字节相同），属于 ISC/相机侧；
  生产侧同时段也只有部分通道有画面。需要项目部在 ISC 上确认这几路的状态。
### KI-034（更新 2026-11-13 迭代 47）ISC 仅剩凤凰咀两路 + 排水渠1

- 改回“按通道 streamType 取流 + HEVC 直通”后，八所_预制区等已恢复；
  剩余：凤凰咀-游客中心/博物馆（gateway `DESCRIBE failed: 500`，生产侧游客中心同样 0fps）、
  泉惠-排水渠1（会反复重连）。均属 ISC/相机侧。

### KI-035 4K 片源按原尺寸预览的帧率代价（迭代 48）

- 2026-11-13：预览改为按源尺寸后，12 路 4K 测试片源（3840×2160/4096×2160）也按 4K 编码，
  33 任务下测试_2 1.6fps、合流 2.0fps；真实相机 ≤2560×1440 不受影响。
- 需要 4K 压测时可设 `AIDETECT_PREVIEW_WIDTH=1920 AIDETECT_PREVIEW_HEIGHT=1080`（迭代 46 的档位）。

### KI-036（已修复）VPP 非整数倍缩放导致预览花屏

- 2026-11-13 迭代 50：`bmcv.vpp_resize` 在 2560×1440→1920×1080（×0.75）等非整数倍下
  输出彩色噪声。已改为整数倍才用 VPP，其余用 CPU `cv::resize`；跟踪缩放同样改为整数倍。
  若今后有人改回固定 960 宽跟踪或加新的缩放点，需注意这条限制。

### KI-037（已澄清）RSS 增长实为启动预热，非泄漏

- 2026-11-14 迭代 57：预热后 4.5 分钟 RSS 仅 +0.5MB（0.1MB/min），dmabuf 持平、
  dmabuf 总大小恒 21.5MB；此前记录的 4MB/min 来自启动阶段池化缓冲/arena 建立。
  若未来再现持续增长，再用 `AIDETECT_NO_INFER` / `AIDETECT_NO_PREVIEW` 二分定位。

### KI-054 人数监控（head_count）已从代码删除，但数据库里可能仍有历史算法行

- 现象：`tb_algo_mode`/`tb_algo_config`/`tb_task_algo` 里如果还留着 `head_count`/`head`
  行，Web 任务配置下拉仍可能列出“人数监控”；新建任务引用它时 aidetect 会打印
  `unsupported model: head_count` 并跳过该算法（不会崩）。
- 影响：界面仍可能出现一个永远不出框的算法选项。
- 待办：在维护窗口清理 DB 行；代码侧已无 head 模型/后处理/底板。

### KI-055 boat 2500~2999 分支的 R/B 交换变体未实现

- 参考实现 `detector.py` 对 `2500 <= frame_w < 3000` 会同时跑“正常 114% 裁剪”和
  “顶部 70% + R/B 交换”两个变体；`bmcv.convert_to` 只接受 RGB_PACKED，宿主侧
  `mat_to_bm_image` 产出 BGR_PACKED 会报 `convert_to error: not support FORMAT_BGR_PACKED`。
- 当前实现：两个变体都按正常 RGB 跑（顶部 70% 仍保留），日志 `boat_life_jacket
  narrow=1`；2560 救生衣正例可能比参考少。
- 待办：换成 `vpp_convert_format` + 逐通道交换的合法预处理，或有 2560 正例后再验证。

### KI-056 2560 任务的 people 全帧分数低于参考程序（软件解码 vs 硬件解码）

- 现象：同一 MP4、同一 `people.bmodel`，参考程序（ffmpeg 软解 BGR）在 2560 上人形
  最高 0.80~0.84；本服务 NV12 硬件解码走 `convert_format` CSC，实测最高 0.25~0.58，
  在 `threshold_for_people=0.8` 下不出框。两边的 deep 条件也不同：工作区参考代码
  是 `frame_w<2500`，机器上跑的是旧版（无该条件、2560 也分块），所以旧演示会出框。
- 影响：2560 通道的人形/属性框比旧演示少；与工作区参考代码逻辑一致，但与旧演示
  画面不一致。这是解码链路差异，不是阈值参数。
- 待办：需要生产“同帧”对比确认生产 2560 的真实分数；若要追平软解分数，可评估
  检测输入改 BGR/VPP 转换或对 people 加 0.05 实测补偿（参考程序注释里的做法）。

### KI-057 36 路任务集超出本机 VPU 解码预算约 2 倍（预览卡顿的容量根因）

- 2026-12-01 实测（v1.4.12，36 路 running）：7 路 3840×2160/4096×2160 的 MP4 测试
  通道解码只有 **4.5~6.7fps**，11 路 2560×1440 约 **17fps**（源 25fps）。按像素率
  估算总解码 ≈ 1.1G pix/s；生产盒子 22 路 704×576/720p 约 220M pix/s。也就是说
  这台盒子的解码负载是生产的 ~5 倍、约是本机 VPU 能力的 2 倍。
- 影响：所有设备操作（VPP 缩放/颜色转换、JPEG 编解码）在 36 路解码时比空闲慢
  3~5 倍（实测 1080p CPU JPEG：空闲 25ms、负载 110~150ms），这是合流只能到
  7fps、单通道 7fps 的根本原因；不是预览参数问题。
- 处理建议（按代价从低到高）：
  1. 8 路 RTSP `.../h264/ch1/main/av_stream` 换子码流 `.../sub/av_stream`
     （生产就是这么做的；检测输入本来也会缩到 640/832）；
  2. 4K 测试 MP4 换 1080p 片源，或设 `AIDETECT_FILE_MAX_FPS=8~10` 降播放帧率
     （画面变慢，但检测节奏只有 ~3Hz，不影响出框）；
  3. 真要保留全部 4K 主码流，需要换更高规格盒子或多盒子分摊。
- 不要做的事：靠调低 `AIDETECT_INFER_CONCURRENCY` / 预览分辨率去"优化"——推理闸门
  实测 `wait_avg=0`，不是推理抢占；降预览分辨率只会牺牲画质。

### KI-058 直接调用 `bmcv_image_jpeg_enc`（JPU）会楔死驱动；部署脚本必须能识别

- 2026-12-01 事故：为把预览编码从 CPU 换到硬件 JPU，`HwJpegEncoder` 在合流线程与
  任务预览线程各自持 handle 并发调用 `bmcv_image_jpeg_enc`。结果进程变僵尸
  （`[aidetect] <defunct>`）、9000 端口 LISTEN 但无人 accept、`docker rm -f` 挂起、
  dmesg `can't get lock, core:0`，`docker stop/restart` 都清不掉，只能
  `sync; echo b > /proc/sysrq-trigger` 重启整机。
- 识别特征：`docker ps` 显示容器 Up 但 `ps` 里进程是 `Z`；`ss -lntp` 里 9000 的
  Recv-Q 很大且无属主；`docker logs` 报 `container is dead or marked for removal`；
  `/var/log/aidetect-watchdog.log` 出现 `health probe failed`。
- 恢复步骤（已验证）：`sysrq-b` 重启 → 开机后 `docker ps -a` 里 aidetect 为 `Dead`
  → `docker rm -f aidetect` → 重新 `docker run`（宿主看门狗有 15 分钟开机保护，
  必须在 15 分钟内把服务拉起来，否则它会判定整机不健康）。
- 结论：预览编码保持 `sail::Bmcv::imencode`（CPU）。若将来要用 JPU，必须每编码线程
  独立 `bm_jpu_jpeg_enc_open` 会话，并做 ≥24h 长跑验证（ADR-106）。

### KI-059 dmabuf fd 数缓慢增长（~27/h），空闲期自动回收兜底

- 现象：进程重启后 dmabuf 425 → 10~20 分钟内约 995（启动期：36 个解码器 + 池化预览缓冲），
  之后**稳态是平的**：2026-12-02 20:35~20:48 两次 5 分钟采样（无观看 / 持续看合流墙）
  都在 **998~1027 之间波动、无净增长**；此前 981→1475（~27/h）的增长与
  **09:00~12:00 的重连风暴（每小时数百次 `file loop reopen failed`/decoder reconnect）
  和频繁任务重启**同步，属于"解码器反复重建"路径，而不是稳态泄漏。
  到 1500 会触发看门狗重启。
- 已排除：合流瓦片直拷（`update_frame` 不分配）、池化预览缓冲（按尺寸分配一次）、
  状态卡片解码（按指针变化才解码）、JPEG 编码（CPU 路径，无 dmabuf）。最可疑的是
  **解码器重开/重连路径**（18 路 MP4 每 3~9s 循环重开一次，RTSP/ISC 断流时 `reset_decode`），
  `sail::Decoder::read_` 每帧 `bm_image_create`，`release()` 只释放 ffmpeg 上下文。
- 现措施（v1.4.14+）：`AIDETECT_RECYCLE_DMABUF`（默认 0.9×硬阈值 = 1350）+
  **只在没有预览订阅者时**重启进程（用户无感）；硬阈值 1500 兜底；看门狗硬退出不卡死。
- 下一步定位：`cat /sys/kernel/debug/dma_buf/bufinfo` 按 size 统计（哪类缓冲在涨），
  再逐特性开关（只跑 MP4 / 只跑 RTSP / 关预览）测斜率；找到后改对应的释放路径。

### KI-060 满载时 `docker rm -f` 会挂起：安全部署顺序

- 现象：容器里有线程处于 D 状态（VPU/JPU 驱动 ioctl）时，`docker rm -f` 等待进程退出
  会一直挂着；之后 `docker run` 报 `name is already in use`、`docker rm -f` 报
  `removal ... already in progress`，服务一直不可用，只能 `sysrq-b` 重启整机。
  2026-12-02 一天内因此重启 3 次。
- 安全顺序（推荐写进部署脚本）：
  1. 通过 API 逐任务 `POST /task/stop`（36 次，JWT），把解码器全部关掉；
  2. 等 8~10s（让 `sail::Decoder` 析构、驱动 ioctl 返回）；
  3. `timeout 90 docker rm -f aidetect`；
  4. `docker run ...`（带 `--log-opt max-size=100m --log-opt max-file=3`）。
- 兜底：若 `rm -f` 仍超时，**不要**再 `docker run`（必然 name conflict），
  直接 `sync; echo b > /proc/sysrq-trigger` 重启，开机后 `docker rm -f` 会成功。
- 相关：宿主看门狗有 15 分钟开机保护（uptime < 900s 不重启整机），所以重启后要在
  15 分钟内把服务拉起来。

### KI-061 厂商容器的 json 日志会无限增长（aibox-api 一天写 34GB），拖死整个 Web

- 现象（2026-12-03）：`aibox-api` 容器日志 **34.4GB**、`/data` 89%，`/aibox/api/*` 全部超时，
  页面能开但所有接口卡死。
- 根因：① 厂商容器创建时**没有配日志轮转**（json-file 默认无上限）；② 上报 worker 遇到
  非法 `report_address`（DB 里存的是 "1".."18" 这种数字索引）会**永远重试并打整段堆栈**；
  两者叠加把盘写满、写慢，.NET 控制台日志写锁阻塞后所有请求一起挂住。
- 已做：删日志 + `--log-opt max-size=50m --log-opt max-file=3` 重建 aibox-api；aidetect 也带
  轮转（100MB×3）；清空非法 report_address（DB 已备份 `data.db.bak_20261203*`）；
  清理 ~10GB 孤儿容器日志目录。
- 注意：**新建/重建任何容器都要带 `--log-opt`**，否则同类事故会复发（nginx 目前日志很小，
  但也建议下次重建时加上）。查大日志：`sudo du -sh /data/docker/containers/*/*-json.log | sort -rh | head`。
- 遗留：以后接真实上报服务器时，任务里的"上报地址"必须填**完整 http(s) URL**，
  且要确认 DNS 可达，否则 worker 会持续重试。
- 复发（2026-12-25）：25 `aibox-api` 全 HTTP 无响应（容器 up、端口在听、CPU 低、DB 正常；`docker restart` 恢复），
  同时 40 个任务 `report_address='1'` 再次存在 → worker 持续报 InvalidOperationException，日志 25=**1.1GB/605 万行**、68=409MB，
  且 12-17 重建容器时 `--log-opt` 丢了（再次证明重建必须带轮转）。处理（25/68）：备份 DB → 清空全部非 http(s)
  report_address（25 告警 3341 / 68 1062；任务各 40）→ 重建 API 带 `max-size=100m max-file=3` → 新增
  `tools/aibox_api_watchdog.{sh,service,timer}`（每 60s 探 `/api/User/UserInfo`，3 次失败 `docker restart`，已装两盒）。
  验证：API 401 探测 3ms、worker 错误 0、日志 4.1K/1.9K、UI 任务管理页正常。告警上报功能对清空地址的任务暂时不生效，
  需要时请配置完整 URL。详见 PROGRESS 迭代 132 / ADR-158。

### KI-062 RTSP 走网关后的代价与回退开关

- 现状（2026-12-04 起）：8 路 RTSP 与 ISC 一样走 `ffmpeg -c copy` 网关 + 时间戳包环，
  目的是告警视频有 5s 前置、PTS 归零。代价是每路多一个 ffmpeg（网关 10→18，CPU +3~5%/路），
  解码从本地 UDP 读而不是直连相机。
- 回退：`AIDETECT_DIRECT_DECODE=1`（默认）对 RTSP **不再生效**——RTSP 固定走网关。
  如确实需要回退到直连（会重新失去 pre-roll、时间轴可能异常），只能改代码把
  `Task::use_gateway_` 的 rtsp 分支去掉；不建议，宁可接受多几个 ffmpeg。
- 注意：`--dump-only` 仍是最后一层兜底（包环失败时），它仍可能 rc=134；看到
  `alarm video failed rc=134` 说明包环本身没起来（查 `alarm packet ring started` 日志）。
- 参数：改"视频录制时长/回溯比例"会重建包环（正在生成的那一段用旧窗口），无需重启任务。

### KI-063 VPU 硬件卡死只能整机重启复位

- 现象（2026-12-05）：`task exception: VPU is hung. VPU requires a reset!`，dmesg
  `core:0 inst:0/1: VPU seqinit interrupt wait timeout`；此后每个 `sail::Decoder` 打开都失败
  （`decoder open: Failed to open codec`），36 路全部 connecting、0 帧。
- 已做的缓解：`vpu_hung_flag()` 让看门狗第一时间 `stop_all()+_exit(1)`，避免 36 路空转重试
  和 dmabuf 泄漏；进程重启能重新 `bm_dev` 初始化，但**硬件真的卡死时仍必须整机重启**。
- 判断方法：`dmesg | grep -i vpu` 出现 `seqinit interrupt wait timeout` +
  `docker logs aidetect | grep -c 'VPU is hung'` 持续增加 → 直接 `sudo reboot`。
- 触发条件：VPU 长时间满载解码（本次是 7×4K+11×2.5K 满帧 25fps 的 MP4 测试墙叠加 8 路
  2.5K RTSP）。不要长时间跑超预算负载；需要压测时用 1080p 素材或限速。

### KI-064 MP4 测试墙的 VPU 预算

- 7 路 4K（8.3Mpix）+ 11 路 2.5K（3.7Mpix）@25fps ≈ **2.5 Gpix/s**，约为 VPU 解码预算的 2 倍；
  再加 8 路 2.5K RTSP（0.74G）和 ISC，长时间跑会把 VPU 推到卡死。
- 现在 `AIDETECT_FILE_MAX_FPS=5`（代码默认 10）把 MP4 墙降到 ~0.5G，实测 32 ok / 4 connecting
  （ISC 外部 500）、dmabuf 936→942 持平。若仍要 25fps 满速压测，请分批或换 1080p 素材。

### KI-065 dmabuf 仍有极慢增长（已从 +10/min 降到 ~10/h 量级）

- 现状（v1.4.25）：36 路稳态 dmabuf ≈1050~1065，25 分钟 +4（约 10/h）；改动前同期是
  +1.6~10/min。剩余增长来自少数通道的硬重建（连续 2 次软重连失败后必须重建 decoder，
  libsail 不会把缓冲全部归还）以及预览/告警会话的临时分配。
- 已做的：死流不重建（upstream_dead + supervisor 指数退避 + 连续 3 次后放弃）、
  软重连保留 decoder、udp 读超时、预览池按尺寸复用。
- 判断：只要 36 路里没有通道反复"起来又卡死"，dmabuf 基本持平；一旦出现新的反复卡死通道，
  会以 ~40/次的速度上涨。看门狗阈值 1350（无观看时回收）仍是兜底。
- 下一步（如果还要更接近 0）：把"连续 2 次软重连失败"也改成不重建，只保留网关重试；
  或把 decoder 生命周期做成进程级池（一个 decoder 换 URL 而不是重建对象）——后者需要
  sail 支持，风险较高。

## 迭代 97 新增

### KI-066 部署重启 aidetect 会触发宿主看门狗整机重启

- 现象：`docker cp` 新二进制 + `docker restart aidetect` 后，容器 ExitCode 255、`docker ps` 为空，
  `uptime` 归零（2026-12-09 20:32 整机重启）。
- 原因：`aidetect_watchdog.timer`（每分钟）连续 3 次 `/health` 失败会 `docker restart`，
  仍失败则 `sysrq-b` 强制重启整机；本次容器停机约 8 分钟，被判定为"服务死了"。
- 处理：部署前 `sudo systemctl stop aidetect_watchdog.timer`，部署+验证后
  `sudo systemctl start aidetect_watchdog.timer`；或把停机控制在 2 分钟内。
- 注意：镜像/二进制本身没问题，重启后 11/11 任务自动 reconcile 恢复。

### KI-067 boat_life_jacket 仍是迭代 29 之前的旧判定

- 参考迭代 29 已改成 `class5=已穿概率`、`未穿=1-class5`、已穿额外画"救生衣框"；
  我们仍保留 `w<2500 or >=3000 → class3/alpha=1.0` 的旧分支。
- 当前只有“安全帽检测”一路启用 boat，预览里能看到人形框但未穿判定语义与参考不同；
  迭代 98 按 `boat_class_scores/class5` 重写后再复验。

### KI-068 近景抽烟正例未回归

- behavior 5 类/每类阈值/烟头尺寸过滤已按参考实现落地，但只用测试_1（远景小人）验证到
  `打电话/玩手机` 标签与参考一致；没有近景抽烟视频确认 `Smoke` 类能被过滤条件放过。

## 迭代 98 新增

### KI-069 `docker restart` 可能卡死（D 状态线程），需要重启整机

- 现象：`docker cp` 新二进制后 `docker restart aidetect` 挂住，`docker ps` 仍显示 Up 但
  `docker exec` 报 “container that has stopped”；宿主的 watchdog 再 `docker restart -t 10` 也挂住；
  最终只能 `sudo reboot`。重启后容器以 ExitCode 255 停在 Dead，要 `docker rm -f` + 重建镜像/容器。
- 原因：进程里有 D 状态线程（VPU/JPU ioctl 未返回）时，SIGKILL 也无法让容器退出。
- 处理/建议：部署脚本先 `docker stop -t 5`（优雅停），失败再 `docker rm -f`；
  卡死时直接重启整机最快（本机 watchog 也可能这么做）。
- 注意：`aibox-model-web`（10000 端口）**没有自启**，重启后要
  `cd /data/CT/project/ai/test/aibox-model-web && bash run.sh`。

### KI-070 已穿救生衣样本上 boat 模型本身误报

- 参考实现（aibox-model-web 迭代 29）在同一批 `已穿救生衣_*.mp4` 上也输出大量
  `未穿戴救生衣 1.0`（wear=0），所以这是模型/素材问题，不是逻辑偏差；
  我们重写 boat 后行为与参考一致。需要换更清晰的“已穿/未穿”素材再回归。
## 迭代 99 新增

### KI-071 安全帽检测相机的 OSD 时钟比盒子慢约 10 秒

- 现象：该 RTSP 相机画面左上角时间比盒子墙钟慢 9~10s（同一时刻抓单通道与合流瓦片
  都是同样的 10s），所以**不能用它的 OSD 判断预览时延**；内容本身是实时的
  （WS 帧龄恒定、解码 25fps）。
- 处理：需要绝对时间校准就给相机做 NTP/校时，或在盒子上把 OSD 关掉/覆盖。

### KI-072 `docker restart` 仍可能挂死，部署请用 stop+cp+start

- 已验证安全的部署序列：`docker stop -t 5 aidetect` → `docker cp <bin> aidetect:/app/aidetect`
  → `docker start aidetect`（本轮多次部署均未挂死）。`docker restart` 仍可能因
  D 状态线程卡住（见 KI-069）。
## 迭代 116 新增

### KI-073 .NET `ReportAlarmEvent` 插入告警行后清理旧文件抛异常（总回 500）

- 现象：`AlarmService.AddAIAlarmEventAsync` 先写行再调 `DeleteSystemAlarmEventAsync`，后者
  `FileService.Delete` 抛 `ArgumentOutOfRangeException`（`AlarmService.cs:73`），接口返回 500、
  `report_status` 可能落在“上传失败”，但行已入库。
- 处理：AI 侧上报 500 后先 `/aibox/api/Alarm/QueryAlarmPage` 按 imgPath 查重，已入库就不再重试；
  告警不会丢，但“上传失败”标签与旧文件清理要 .NET 侧修（ADR-140）。

### KI-074（已修复，v1.4.81）告警片段“前多后少”：包环时钟快 2~4s + 关键帧对齐 + 环内 pre 不足

- 现象：10s/回溯 0.5 的配置下所有告警视频告警前占比远大于告警后（2026-12-18 16:55:40 片段 8.84s，告警图在末尾
  约 8s 处；2026-12-19 10:42:35 安全帽片段 8.52s，图约在 6.2s）。旧描述“配置 10s 实测 11.36s、排队延迟约 2s”
  只是次要部分。
- 根因：
  1) `AlarmRingRecorder` 用第一条 post-probe 包的 DTS 锚定 `now`；avformat 探测缓冲的 2~4s 包随后被突发读出并
     按 DTS 赋予未来时间，环时间永久超前真实墙钟 2~4s；`request_clip` 按环时间等 `alarm+post`，真实只等了 0~2s，
     窗口整体前移（证据：修复前 `ring window newest_ms` 比日志时间大 2~4s；告警后 1s 就 clip rc=0）。
  2) 起播取“≤alarm-pre 的最后关键帧”，多出一个 GOP 的前置而 post 不变；环 keep=pre+post+2 在写片段时只剩 2s pre 裕量，
     GOP>2s 时找不到更早关键帧，fallback 从起点之后起播（更短、继续偏移）。
- 修复（v1.4.81）：环时钟按 `now-wall_ms` 以 ≤60ms/包 slew 并同步移动环内时间；`choose_clip_start()` 取最接近
  目标 pre 起点的关键帧（距 alarm ≥1s）；`clip_end_for()` 按 `post_actual=pre_actual×post_/pre_` 等待与写入，保证告警图
  落在配置回溯比例；环 keep 提到 pre+post+6s；`AIDETECT_ALARM_BIAS_MS` 允许负数；deadline 3×窗口+15s。
- 验证：环时间超前 +2~+4s → **+0.3~+0.9s**；11:01~11:03 新告警 first_pre/post 分别为 4.70/4.70、6.79/6.79、
  3.42/3.42、6.78/6.78（0.5 比例精确）；OSD 抽帧约 50/50；告警上报 video=yes 正常。
- 代价：流拷贝需从关键帧起播，总时长随 GOP 变化（10s/0.5 配置实测 6.8~13.6s，4s-GOP 源）；比例优先。解码/推理
  排队仍有约 0.3~0.7s 残差；可设 `AIDETECT_ALARM_BIAS_MS` 微调（正=窗口前移）。冷启动/短环片段等比缩短。

### KI-075 两路 4K HEVC 同时运行时 1080p HEVC 预览也会掉到 3~5fps

- 现象：本板 4K HEVC 解码 10~17fps（生产盒子同测），两路 4K（测试_3/测试_6）解码时 VPU 饱和，
  日志出现 `decode gap 2~3.5s`、`jpeg truncated`，单通道 10fps 的要求在 4K 源下无法保证。
- 处理：网关转码 1080p@10fps 或改子码流；见 README 下一步。

### KI-076 告警门控 0 哨兵 / 重启后 24h 无告警（v1.4.69 已修）

- 现象：红框在、无告警事件；`alarm gate model=… gap_ms=86400000 left_ms=0` 持续出现。
- 处理：见 ADR-144；重启后验证 `grep -c "alarm gate open"` > 0 且 DB 新行有 video_path。

### KI-077 36 路超载 → dmabuf 1850 触发资源看门狗，重启后 VPU 卡死全黑（需整机重启）

- 现象：36 任务持续约 1 小时后 dmabuf 从 ~1060 跳涨到 1850（硬限 1500），资源看门狗 `_exit(1)`；
  进程重启后 `bmvpu_dec_create failed`/`Failed to open codec`/`PPS id out of range` 持续，全部任务 connecting（黑屏）。
- 处理：把压测任务停掉（DB status=2）+ sysrq-b 重启；10 个原始任务恢复。长期稳定 ≤28 任务（dmabuf≈780）；
  36 任务仅短时压测。监控记录见 `docs/STRESS_TEST.md` 第 6 节（2026-12-15 11:55）。

### KI-078 集团安全云平台流间歇性 504 `device stream is ont online` / 断流（非 code 永久失效）

- 现象：2026-12-15 13:58~14:00 一次性批量启动多个 gcloud 任务时，平台 RTSP 对大量 code 返回
  `OPTIONS failed: 504 device stream is ont online`，任务停在 connecting；同一 code 稍后（14:15~14:22）
  用 ffmpeg 单独拉流又能解出画面（6s 149~153 帧，多数 ≈25fps；部分 720p 源本身 ~10fps），说明是平台/设备
  在线状态的间歇性，不是 code 永久失效。任务_07 的 02942 在 14:19 的 2s 拉流通过、14:22 的 6s 拉流 0 帧。
- 处理：任务侧由 frame watchdog 自动重连（`gateway start failed` → 退避重试）；批量同时启动容易撞上平台
  504 波峰，建议分批（每次 3~5 个、间隔 20~30s），启动后看 `/task/list` 的 health。必要时用
  `/home/linaro/fix_20_codes.py`（test-and-replace）逐个换 code。
- 记录：2026-12-15 逐码复核 20 个未启动压测任务：15 个当前 code 有画面，5 个换成验证通过的 code
  （04→01763、06→01764、11→01765、16→05088、07→05593），任务保持停止；详见 PROGRESS 迭代 119。

### KI-079（已修复，v1.4.71）告警片段收尾（HEVC→H.264 转码）在推理线程同步执行，阻塞该任务检测约 2 分钟（四K）

- 现象（用户报）：`集团压测任务_08`（4K 02940）画面里很多工人，人形框偶尔出现很多、大部分时间一个都没有。
- 根因：预览端在检测快照 `age>5000ms` 时主动清空 dets/persons（`task.hpp:maybe_preview`）；而
  `save_alarm()`（推理线程）在 ring 路径同步调用 `finalize_video(true)` → `ensure_browser_mp4()` 用**软件 HEVC 解码 +
  h264_bm** 转码（`std::system`，日志 `alarm video transcoded hevc->h264`），4K 11.8s 片段实测 **108~110s**
  （14:49:48 finalize → 14:51:38 转码完；期间 `preview dets=0 persons=0 age=12118→72382`，14:51:49 检测恢复）。
  每次 4K HEVC 告警都会让该任务“无框约 2 分钟”；算法本身没缺（`base people deep=1 boxes=6~14` 正常）。
- 修复方向：把告警片段的转码+上报从推理线程移到每任务背景线程/队列（`clip_recorder` 已同步产片）；或硬件解码/降低转码耗时。
  未修前可临时停掉该任务的 HEVC 算法、或容忍告警后约 2 分钟无框。

### KI-080 停止任务后 dmabuf 不回落（27/28 路阶段 ~1250，降到 18 路仍 ~1250）

- 观察：14:31（28 任务）dmabuf≈1228 → 14:35 降到 18 任务后仍 1225，之后 14:53 约 1250；没有按“每任务 ~28 个”回落到
  ~800（停任务/重建 decoder 时部分 dmabuf 未归还，KI-047 的老问题）。看门狗阈值：软限 1000 / 回收 1350（仅在无观看者时）
  / 硬限 1500（触发进程重启，重启后 VPU 可能卡死需整机重启，见 KI-077）。
- 建议：近期安排一次整机重启把 dmabuf 清回基线（重启后约 80 起）；长期任务数控制在 ≤28，且避免反复启停/重建 decoder。
### KI-081（已修复，v1.4.74）告警图仍出现蓝框：重复告警分支 save_alarm 前未置 confirmed/pending

- 现象：2026-12-16 09:09 集团压测任务_08 boat_life_jacket 告警图为蓝框蓝牌（v1.4.62 只修了首报分支）。
- 根因：`update_alarm()` 的 `else if (st.confirmed && alarm_due)` 分支（按最小组间隔重复上报）在循环尾部赋值前就调
  `save_alarm()`；且告警图渲染时同一帧其它目标检测的 flags 可能未同步。蓝框告警前日志 `alarm gate model=… left_ms=3413`
  可定位到该分支。v1.4.74 在告警分支显式置 confirmed 并新增 `sync_alarm_flags()` 渲染前同步全部目标状态。
- 备注：pending（倒计时中尚未确认）目标在告警图里仍是蓝色，这是设计不是缺陷。
### KI-082（已修复，v1.4.75）停用任务被 reconcile 重新拉起（数值技术中心_大门 预览仍开着）

- 现象：2026-12-16 13:49 用户批量停用 7 个任务（含 `数值技术中心_大门` 5519321d），DB status 已为 2，但实时预览仍有画面；
  AI `/task/list` 21 个运行 vs DB status=1 20 个，唯一漂移即该任务。
- 根因：.NET StopTask 先调 AI `/task/stop` 再写 DB status=2；AI reconcile 每 2s 拉状态列表，13:49:48 的旧快照里该任务仍
  status=1 且刚被 stop 已不在 tasks_，于是 `start()` 又把它拉起（日志 `task stopped: 5519321d` 与 `task started: 5519321d`
  同一秒、`task reconcile: started=1`）。reconcile 原先只启动不停止，漂移因此永久。
- 修复：30s 停止护栏 + drift-stop（PROGRESS 迭代 124 / ADR-148）；现场已用 AI `/task/stop` 清理。
### KI-083（已修复，v1.4.76）抽烟打电话检测不尊重行为开关；只开抽烟仍产生"玩手机"框/告警且类别固定为抽烟

- 现象：2026-12-17 07:11 集团压测任务_08（只开抽烟）告警图为"玩手机"蓝框/告警记录类别"抽烟"。
- 根因：behavior 裁剪分支对所有检出无条件 `d.target=true`，不看 `behavior_enable_smoking/calling/playing`；
  `report_content` 固定取 spec 的"抽烟"。日志：00:00~07:24 共 37 次 `label=玩手机`、0 次 `label=抽烟`。
- 修复：按 enabled 选行为、只画启用行为的框；smoking_call 用触发 label 作为告警类别；tb_alarm_type 增加 打电话/玩手机（及
  抽烟/未佩戴安全帽等）类别。验证：测试_4 A/B（1/1/1→打电话 4 次，1/0/0→0 次，恢复→3 次）；合成 ReportAlarmEvent
  玩手机/打电话/抽烟 映射正确（测试行已删）。

### KI-084（已修复，v1.4.78）预览看门狗看客重连后误回收进程

- 现象：v1.4.77 于 2026-12-17 11:23:27 在 11:19 部署启动后出现 `preview stalled: no merged frame for 146s with viewers;
  recycling process`（连续 4 次，11:25:01 进程重启、21 任务重拉）。
- 根因：`lastPublishAgeMs` 在看客断开后不再刷新；新看客重连时检查 `group_wanted && pub_age>120s` 立即为真，即使聚合器正常。
- 修复：`main.cpp` 要求上一 30s tick 也有观看者才回收；v1.4.78 起未再出现。

### KI-085（现状，v1.4.76）清理旧告警类别后首页两图总量口径不同

- 清理后 `GetAlogAlarmStats`（首页警告类别比重）只统计当前有效告警类别（约 5519 条）；`GetTopTaskAlarm`（任务警告比重）
  仍统计全部历史告警（约 7456 条，含旧类别 1924 条）。告警预览中旧告警仍显示旧类别名（查询 JOIN 不按 is_delete 过滤）。
- 是否把旧类别历史行迁移到新类别（如 未穿救生衣 → 未穿戴救生衣）留待下轮决定；当前不做历史数据改写。

### KI-086（现状，v1.4.76）首页设备标识取 AI 主机 MAC

- .NET HomeBasicInfo 的 deviceIdentification 是 aibox-api 容器网桥 MAC（0242AC110002）；首页改为优先用 AI `/get_occupancy`
  的 `device_mac`（宿主机 eth0，去冒号大写 02044F88C6A6）。浏览器访问不到 AI 9000 时回退显示 .NET 的容器 MAC。
### KI-087（已修复，v1.4.79）告警记录保存天数只删库不删文件；空 video_path 使清理抛 ArgumentOutOfRangeException；“默认1000条”是旧文案

- 现象与证据：`RecordKeepAlarmInfo=30` 时 DB 中无 >30 天记录（正常），但 `/data/CT/project/ai/gh-aibox-src/inference/save`
  有 26GB、9753 个 >30 天文件；`aibox-api` 每次告警入库报 `System.ArgumentOutOfRangeException`，栈为
  `AlarmService.cs:124`（`fileService.Delete(item.VideoPath)`）→ `FileService.Delete` → `PathUtils.Combine(List)` →
  `Combine(String,String)`。实测 `PathUtils.Combine("/app/wwwroot","")` 抛 ArgumentOutOfRangeException；绝对路径
  `/data/CT/...` 不抛但拼成 `/app/wwwroot/data/...`（不存在）→ 图片也删不掉。
- 根因：AI 曾上报绝对路径；约 5% 告警（1156 行）`video_path=''`；清理循环在删文件阶段中断。另 `tb_param_config` 的
  “默认1000条”只是 4 行共用的旧描述，代码中没有按条数保留 1000 条的逻辑。
- 修复（v1.4.79）：AI 上报相对 `DATA_ROOT` 的路径，无视频用 `no-video.mp4` 标记；25 DB 迁移（7590 行绝对→相对、1156 行空→标记、
  4 条参数描述改准确）；前端详情对标记显示“无视频”；新增 `tools/purge_orphan_media.py` + 每日 timer 兜底清孤儿文件/tmp/log。
- 验证：合成 40 天前过期行（带视频/无视频标记）→ `ReportAlarmEvent` 200、行与临时图/视频均删除、无异常；新告警相对路径、
  `/aibox/` 图/视频 200；孤儿清理 10157 个文件 11.2GB。

### KI-088（现状，2026-12-17）10.10.206.68 出网受限：gcloud/ISC/外网流媒体被网络准入网关拒绝；25 正常

- 现象：68 无法连接 `117.88.69.250:9193`（gcloud 接口）、`10.10.69.250:443/554`（ISC）、`203.205.90.130:8755`（外网流媒体）、
  `8.8.8.8:53`/`223.5.5.5:53`（公网 DNS）；25 都通。68 上 `http://117.88.69.250/` 返回 155 字节 JS 跳转
  `zr.ccgdc.com?bas=10.10.66.18&...&tbclientip4=10.10.206.68`；`www.baidu.com` 在 68 解析为 `10.10.66.18`（25 为真实 IP）；
  tcpdump 看到 68 的 SYN 后 ~0.1ms 收到伪装成目的地址的 RST，随后 ~56ms 真实 SYN-ACK 才到 → 中间设备主动拒绝。
- 非本机原因：68 `iptables` 全 ACCEPT、`ufw inactive`、无 proxy env、路由与 25 同为默认网关 `10.10.207.254`；差异是 68 的 netplan
  为静态 IP + 公网 DNS `223.5.5.5/223.6.6.6`（被劫持为门户），25 为 DHCP（内网 DNS `10.10.55.3`、域名 ccgdc.com）。
- 处理：未做 25→68 转发（用户决定）；68 任务全部 `status=2` 不启动。需网络管理员为 68 开通与 25 相同的策略/白名单，或换到 25 的
  网段；也可试改 DHCP（DNS 会变成内网 DNS）。gcloud 部分 code 依赖设备在线或缓存 URL（25 上当前 6/21 connecting），放通后仍可能
  有少量 connecting。

### KI-089（现状，2026-12-17）68 覆盖部署完成但任务未启动

- 68（`10.10.206.68`）已清空旧 Docker/旧服务并部署最新项目：`/data/CT/project/ai/gh-aibox-src` 含源码、env/sdk、models（与 25
  一致）、新 inference；配置 DB（通道 86/任务 116/任务算法 1203/区域 39/告警类别与阈值等与 25 相同；`tb_alarm`/`tb_task_logs`
  清空）；`aidetect:v1.4.79`（本机重编译构建）、`aibox-api:latest`（25 镜像 + AITask__BaseUrl 覆盖）、`nginx:1.27.0` 运行中；
  116 个任务全部 `status=2`（不启动；AI running 0）；68 旧 `gh-aibox-dev`、旧 inference 已删除，`text_1`（1.5G）保留。
### KI-090（说明，2026-12-17）目录约定：inference 是老项目目录，告警媒体在 gh-aibox-src/alarm_events

- `/data/CT/project/ai/inference`：旧 Python 服务目录（`ai_package`、`app.py`、`main.py`、`install_env.sh`、`log/`），不参与新部署；
  25 原有，68 从 25 复制；**不含告警媒体**。
- `/data/CT/project/ai/gh-aibox-src/alarm_events/{save,video_transtation}`：告警图片/视频与临时片段（v1.4.79 起 DB 存相对路径）；
  容器内仍挂载为 `/data/CT/project/ai/inference/save`、`/data/CT/project/ai/inference/video_transtation`，.NET 挂 `alarm_events/save`
  到 `/app/wwwroot`；`tools/purge_orphan_media.py` 默认按此路径清理；`.dockerignore` 已忽略 `alarm_events/` 与 `inference/`。
- 历史条目 KI-087 中提到当时路径 `gh-aibox-src/inference/save` 为 2026-12-17 前半天的临时布局，后按本条纠正。
### KI-091（已缓解，2026-12-18）整机重启后 aidetect 未自启；watchdog 开机 3 分钟才首探 → 预览转圈空窗

- 现象：2026-12-18 11:08 25 的 AI 进程因 dmabuf=1413 超过 recycle 阈值（1350，无观看者）自我回收，退出时线程卡在 VPU/JPU
  驱动（D 状态），`docker restart` 120s 超时；宿主 watchdog 11:15 强制 sysrq-b 重启整机。重启后 `aidetect` 容器为
  `Exited(255)`（`restart=unless-stopped` 未自启，RestartCount=0），watchdog `OnBootSec=3min` 使首次探活在 11:18:13，才
  `docker restart` 拉起（11:18:19 health 401、11:18:42 21 任务启动）。11:08~11:18 预览一直转圈。
- 处理：两盒 `docker update --restart=always aidetect`；watchdog timer `OnBootSec=3min→60s`（仓库 `tools/aidetect_watchdog.timer`
  同步）；68 原先没装 watchdog，已补装 `tools/aidetect_watchdog.sh`（/usr/local/bin）+ service + timer（enable --now）。
- 关联：根因/触发仍是 KI-059（dmabuf 增长，重连风暴/解码器重建路径）与 KI-060（D 状态退出卡死、只能整机重启）；详见
  PROGRESS 迭代 129。快速判断方法：`docker ps -a`（aidetect 是否 Exited）、`/var/log/aidetect-watchdog.log`、
  `docker logs aidetect | grep -E 'resource:|recycle|preview stalled'`。
### KI-092（已修复，v1.4.80）告警目标 TTL 在无检出时不清理 → 旧 confirmed 目标命中新检出，绕过 keep（5s）立即告警

- 现象：2026-12-18 16:55:40 集团压测任务_19 未穿反光衣告警，配置持续确认 5s，但视频里人（约 16:55:37.4 进入画面）约 2s 后就告警；
  日志显示 16:33:43~16:55:40 无 vest 检出，16:55:40 首次检出同秒就 `alarm gate open`。
- 根因：`update_alarm()` 在 `dets.empty()` 时 `return false` 在 target TTL 清理之前；helmet_v3/boat 等分支仅在 attrs 非空时调用
  `update_alarm`。无检出期间 `rt.targets` 的老 confirmed/pending 目标（TTL 本应 2s / max(3s,keep+grace+1s)）一直保留；新检出按
  IoU/中心距命中旧目标（16:33:43 的框 1121,602,1208,719 与 16:55:40 的 1035,580,1179,719 IoU≈0.29 > 0.12），进入
  `st.confirmed && alarm_due` 分支（上次告警 16:32:21+600s 已到）立即告警；pending 目标同样可跨长间隔累计 first_seen。
- 修复（v1.4.80）：新增 `prune_alarm_targets()`（confirmed 2s，pending max(3s, keep+grace+1s)），在 `update_alarm()` 匹配前及
  每帧对全部非 base 模型先清理；过期目标不再匹配，重新出现须重新满足 keep。
- 验证：25/68 部署 v1.4.80；25 `reconcile started=21`、任务 21 运行（15 ok / 6 connecting 为既有源问题）、新告警正常；
  附带：告警片段 8.84s（配置 10s）且告警图在末尾为既有取窗问题；“像穿反光背心”可能是独立误判，见 PROGRESS 迭代 130。
### KI-093（说明，2026-12-29）告警上报生产化的边界：mediaName/type 映射、空 report_address 不处理、真值已清空

- 现状：`.NET AlarmReportingWorker` 按生产协议上传；`ServiceUpload` 与任务 `report_address` 是**测试后清空**的状态（默认空），因此当前两盒不会上传告警。旧 pending 告警若 `report_address` 为空不会处理。
- 映射边界：ISC 地址取 `cameraIndexCode`、`gcloud://<code>` 取 code、其它回退 `tb_channel.code`；接收端 `tb_video_device.code`/`ai_type` 不匹配时接口返回失败并进入重试。当前类型映射仅覆盖 NoHelmet/NoVest/Smoking/Calling/Playing/PeopleGather/BoatNoLifeJacket/NoSuit（中文关键字，见 ADR-159）；新增告警类别需同步映射，否则持续失败。
- 图片只上报标注图 Base64（`img_path`），不传原图/RelativeBox/证据数组；`video_path='no-video.mp4'` 为 AI 的无视频标记（文件不存在），worker 按无视频处理：跳过 ServiceUpload，`VideoFile` 为空、仍上报；`AlarmReportDelaySeconds`/`AlarmReportRetryIntervalSeconds` 控制延迟/重试。
- 25 测试告警 `e9446ac5-...`、68 测试告警 `c42eabfa-...` 保留 `report_status=1` 与 `video_id`；其 `report_address` 已清空，不会再次上传。
- 2026-12-29 迭代 134：任务上报地址改为选填；为空时 worker 跳过该任务告警并清空告警行旧地址（不改状态），只保留告警记录/告警预览，不外发。
### KI-094（已修复，2026-12-29）aibox-api 镜像重建误覆盖部署定制 appsettings.json → SQLite “unable to open database file”

- 现象：首次以旧 `aibox-api:latest` 为基底 `COPY` 整个 `dotnet publish` 产物后，API 401 探测正常但所有 DB 接口报 `SQLite Error 14: unable to open database file`；`EnsureAlarmReportSchema` 也静默失败。
- 根因：旧镜像的 `/app/appsettings.json`（1364B，含 `ConnectionStrings.Sqlite=Data Source=./Docs/data.db` 及认证/AES/Storage 等部署定制配置）被仓库 `publish` 里的 142B 精简 appsettings.json 覆盖；`ProgramExtensions` 在环境 json 之后重新加载 appsettings.json，DB 路径变成仓库相对路径 `../../BuildingBlocks/HNKC.AIBox.Entities/Docs/data.db`（容器内不存在）。
- 修复：重建镜像时从旧镜像 `docker cp` 恢复 `appsettings.json`/`appsettings.Production.json`/`web.config`/`Docs` 再构建；当时 25/68 latest（v4）已用旧配置 + 新程序集重建（25 `31b4e47d6ccb`、68 `511a1961de0f`；2026-12-29 迭代 134 后 latest 为 v5），API 401 0.005~0.043s、无 DB 错误。以后重建必须保留旧镜像配置（见 CONVENTIONS）。

### KI-095（已修复，v1.4.84）测试_1 告警上报 500：RTSP 本地转流 mediaName 误用内部 channel.code

- 现象：68 测试_1 告警 `67ebd5f5...`（2026-12-29 15:09:44，人员聚集）report_status=2，video_id=`ff21cfa2-...` 已有；日志先 `video uploaded successfully`，后 `report failed: 告警上报失败 code=500 desc=.`。
- 根因：测试_1 通道 `rtsp://10.10.206.107:8554/live/11000000021322002057_0`，tb_channel.code=`sdvfsffvs5c4s65c1s6c1`（内部测试码）；接收端媒体名需 `tb_video_device.code=11000000021322002057`（同时存在 gcloud://11000000021322002057 通道“集团压测18”）。旧 ResolveMediaName 回退 channel.code → 接收端返回 500。
- 修复：v1.4.84（API v6）对 RTSP `/live/<≥16位纯数字设备码>_<纯数字流号>` 取路径设备码作为 mediaName；测试_2 同理。部署两盒，未改 68 用户配置。
- 验证：原失败告警重试后 report_status=1（video_id 复用 ff21cfa2...，15:22:00）；15:33:10 新告警 video_id=4feb8adb... 也成功上报（PeopleGather）。

### KI-096（说明，2026-12-29，v1.4.85）相机编号迁移的边界：25 个通道保留原编号、3 组同机多通道共享相机编号

- 迁移：两盒各 84 个通道中 29 个已按生产相机编号（平台设备码）迁移，55 个保留原 code；其中 25 个无平台设备码的 RTSP/本地 MP4 通道保留原内部编号，告警上报 `Media.MediaName` 会是该原 code；若接收端没有对应 `tb_video_device.code`，仍可能失败重试，需要后续人工填写平台设备码。
- 重复：`f89293207bb348ea9a1af4cc5f82d3bb`（四公司-三亚项目-钢筋加工区 / 测试视频_3）、`11000000021322002057`（测试视频_1 / 集团压测18）、`11000000021322001763`（测试视频_2 / 集团压测04）；`ChannelController` 已移除 `Code` 唯一性校验（保留名称唯一校验），DB 无唯一索引。允许一机多通道共享相机编号。
- 新建/编辑通道必须填写相机编号；已存在通道不可在编辑页修改 code（表单 disabled），与生产 UI 一致。
- 历史：迁移前数据库备份 `data.db.bak_cameranumber_20261229_25/68`；25K 相机编号 `f72a1af7a1b843bda1435f7f5611e80f`；测试_1 `11000000021322002057`。KI-093/095 中按地址推导 mediaName 的描述已过时，仅作历史参考。

### KI-097（说明，2026-12-29，v1.4.86）反光衣固定整人框后，旧 crop_ratio DB/任务值继续保留但被忽略

- 2026-12-29 平台 `aibox-model-web` v0.5.1 将反光衣裁剪改为整人框（不做顶部裁剪）；C++ `effective_attr_crop_ratio` 对 vest 固定返回 `1.0`，不读取 `ModelConfig.crop_ratio`。两盒 `tb_algo_config` 仍有 vest 的 `crop_ratio=0.5` 行（id `20a17df5-2685-41d0-ae62-a64a82a286b1`），旧任务 `tb_task_algo.value_config` 里也可能带 crop_ratio（两盒各 28 条任务算法记录含该 code，含旧 helmet），均保留不迁移，运行时忽略；Web 参数目录已去掉 vest 的 crop_ratio，新保存任务不再生成该 code。
- 旧安全帽（helmet）仍使用 crop_ratio（默认 0.70，顶部 70% 裁剪，低于阈值再用整人框回退）；阈值配置页整体仍会出现“裁剪比例”，属于旧安全帽卡片，不是反光衣。
- 验证：两盒 AI 启动日志 `vest crop=1.000000(whole-person)`；阈值页反光衣卡片 5 个参数（`helmet_3cls_no_vest_threshold / nms_thresh / exceed_num / helmet_3cls_no_vest_sec / helmet_3cls_no_vest_alarm_sec`），无 crop_ratio；Playwright 无 pageerror/4xx。
- 回滚：旧容器 `aidetect_prev`（`aidetect:v1.4.81`，restart=no，已停止）与旧镜像保留；新容器 `aidetect` 为 `aidetect:v1.4.86`。

### KI-098（待处理，2026-12-30，v1.4.87）修复后“南航1期2地块-出入口(西)1-球机”启动成功但 ISC 取流返回 500

- 任务 `5eeb4ffa-72e7-4975-9ccc-2d8850171e8f`（channel `0f4d0f9a-6c94-4c77-bfbf-c08f523f7f27`，ISC cameraIndexCode `de76ccee1f8649b09891c9810c536313`，streamType=0，protocol=rtmp）在 68 的启停 API 已修复：08:58:34 启动返回 200、AI `task started`（group=0 slot=6），08:59:01 停止恢复 status=2。
- 但任务运行期间 68 AI 持续日志 `gateway exited before video: [rtsp @ ...] method DESCRIBE failed: 500 Internal Server Error`，`gateway no video stream: rtsp://10.10.69.250:554/openUrl/rwaU3yo`，rtmp/rtsp 候选均失败。属 ISC 平台/摄像头源问题：需核实该摄像头在线状态、ISC 设备/码流或尝试其他 streamType；不是 API 任务启动失败问题（启动接口本身已返回成功）。
- 旧失败记录保留在 `tb_task_logs`（08:50:14 / 08:50:53 / 08:51:09 的“启动失败”与 `log_msg` `请求失败: {"msg":"拉取任务配置失败: backend code 500","status":"error"}`）；修复后 08:58:34 已有“启动成功”、08:59:01“停止成功”。
- 另：部署保留的 `appsettings.json`/`appsettings.Production.json` 仍含 `AITask:BaseUrl=http://10.10.206.25:9000/`，但 API 启动日志确认环境变量最后生效：25 为 25、68 为 68；若以后移除 `ProgramExtensions` 的 `.AddEnvironmentVariables()`，此问题会复发。
- 2026-12-30 后续：该任务后来经 frame watchdog 恢复网关并有信号/告警；告警无视频是另一问题（watchdog 路径漏启编码包环，见 KI-099，v1.4.88 已修复）。

### KI-099（已修复，v1.4.88）帧看门狗恢复网关绕过 start_recorder → 告警 no-video.mp4

- 现象：68 “南航1期2地块-出入口(西)1-球机”（task `5eeb4ffa-72e7-4975-9ccc-2d8850171e8f`）09:29:38（vest、helmet_v3）与 09:39:48（vest）有告警事件，但 `tb_alarm.video_path=no-video.mp4`、`video_id=null`；告警图片/上报正常。
- 根因：该任务 09:02 启动后 ISC 500，09:18:26 网关由 frame watchdog 拉起；正常 run_single 的 `start_recorder()` 被绕过，`recorder_` 为空。告警时 `alarm clip rc=5 ring=off multi=0 nodump=1` → `dump_in_worker` 二次打开一次性 ISC openUrl 返回 DESCRIBE 500（`/tmp/aidetect-dump.log`）→ no-video。
- 修复（v1.4.88 `src/task.hpp`）：看门狗成功拉起网关后置原子标记，解码线程收到首个恢复帧时、处理告警前调用 `restart_recorder()`。验证：10:01:43 `alarm packet ring started`；10:03:53 vest `462e4d8b-3ed5-4441-a25f-a86d1c9ce76e` 视频 1,897,701B/13.36s，10:04:00 helmet_v3 `c380e959-30cf-43f7-b368-20d3efd5b888` 视频 1,469,858B/10.16s，均 `alarm clip rc=0 ring=on`，ffprobe H.264 1280×960 正常。旧 3 条历史 no-video 告警保留原状不回填。

### KI-100（说明，2026-12-30）ISC previewURL 30 分钟缓存：网关失效后可能复用失效 openUrl（DESCRIBE 500）

- `src/isc.hpp` 按 camera/protocol/streamType 缓存 `previewURL` 30 分钟（1800000ms）；缓存命中时不重新请求 ISC。2026-12-30 09:58 受控杀掉目标网关后，09:58–10:01 该任务持续 DESCRIBE 500；即使重启 AI 清掉本地缓存，ISC 仍短时返回同一 openUrl，约 3 分钟后 ISC 会话释放并返回新地址 `openUrl/J5bTJde`，10:01:43 恢复出帧。
- 影响：网关异常断开/失效后，若 ISC 端仍占用旧会话，可能长时间无法重连（最长受缓存 TTL 30 分钟影响），表现为任务黑屏/无信号，但不属于告警视频录制逻辑。可重启 AI 清本地缓存并等待 ISC 会话释放，或后续在网关连续 500 时主动失效缓存/限速重新解析；本次未改 `IscResolver`。

### KI-101（已修复，2026-12-30，API/Web bizmsg_20261230）ResultMessageException 业务提示被全局过滤器替换为“服务器错误,请重试.”

- 现象：68 通道管理页编辑 `集团压测08`，把通道名称/监控描述改为已存在的 `四公司-三亚项目-施工现场入口` 后点保存，页面弹出“服务器错误，请重试。”；API 日志实际异常为 `通道名称已存在`（`ChannelController.UpdateChannelAsync` 第 130 行）。
- 根因：`HttpGlobalExceptionFilter` 对 `ResultMessageException` 固定 `Result.Fail("服务器错误,请重试.")`，丢弃 `exception.Message`；所有业务校验异常（通道/任务/用户/参数配置/文件上传等）都受影响。前端另有 1 秒全局错误抑制、新增重名静默改 `_2`、任务区域保存固定提示等掩盖逻辑。
- 修复：过滤器原样返回 `ResultMessageException.Message`（空才回退）；通道重名消息带名称；移除新增重名的静默 `_2` 改名；`handle.ts` 只对 1 秒内相同文案去重；`Config.vue` 任务区域保存改用拦截器真实提示；详情加载增加请求序号防止过期响应覆盖。两盒部署 `aibox-api:bizmsg_20261230`（25 `ccd17f92969c`、68 `e96169db209a`，回滚 `pre_bizmsg_20261230`）与 Web（备份 `dist.bak_iter99_20261230_112312`/`112330`）。
- 验证：两盒 API 与 Playwright 重名编辑/新增均显示“通道名称【xxx】已存在，请更换后重试”，不存在通道显示“通道不存在”，同值保存成功且不产生新通道；未改 AI（仍 `aidetect:v1.4.88`）。
- 注意：业务失败仍是 HTTP 200 + `code=500`；通道名称唯一性校验是刻意保留，重名时需操作员改唯一名称或先处理旧通道，系统不自动改名。

### KI-102（已修复，2026-12-31，v1.4.90）Web 部署后旧 hashed chunk/入口 JS 404 → 前端一直转圈

- 现象：25 前端页面一直转圈；当时 Web/API/AI 均能秒回，但 nginx error.log 2026-12-31 17:34:41 记录客户端 `10.10.206.44` 请求 `GET /assets/index-B3emaOcl.js` → 404（referrer `http://10.10.206.25/login`，Edge/158）。旧备份 `dist.bak_iter99_20261230_112312/index.html` 的入口即该文件；当前 dist 为 `index-BWrNFPQA.js`。68 在 12-30 05:50 也出现旧 `Index-B7ELeXO_.js` 404。
- 根因：Web 部署脚本整目录替换 dist 并删除旧 hashed 资源，而浏览器旧 index/已打开页面仍引用旧 JS；`/assets/` 30 天 immutable 放大了问题，启动脚本加载失败后 index 的 loader 永远转圈。
- 修复：两盒执行 fix_stale_web_20261231：从所有旧备份把 assets 并回当前 dist（25 2001 文件/87M，68 657 文件/41M），旧入口 JS/旧 chunk 恢复 200；nginx index 改 `no-store, no-cache, must-revalidate`；更新 `tools/deploy_web.sh`/`.work/deploy_web.sh` 以保留旧 assets。
- 验证：旧入口 JS 200；25 全新会话 5 个主页面渲染正常（spinner=0、pageerror=0、无业务 404）；旧 index HTML 模拟加载旧入口/旧 chunk 全部 200、登录页正常渲染。
- 注意：历史 assets 会累积，需保留；旧页面继续加载旧 chunk 是刻意兼容。页面仍显示旧版时按 `Ctrl+F5` 强制刷新即可。

### KI-103（已修复，2026-12-31，v1.4.90）nginx access.log 无轮转（25 8.5G、68 3.0G）

- 现象：两盒 `/data/transtation/nginx/log/access.log` 长期增长（25 8.5G，68 3.0G），error.log 25 9.2M / 68 652K；根分区/数据分区当时仍有 50G 可用，不是本次转圈直接原因，但长期会占满 `/data`。
- 根因：nginx 容器 bind-mount 的日志目录未被 logrotate 覆盖（现有 `/etc/logrotate.d/nginx` 只管容器内 `/var/log/nginx/*.log`）；且日志目录权限要求 logrotate 配 `su`。
- 修复：两盒新增 `/etc/logrotate.d/aibox-nginx`（daily、rotate 7、maxsize 200M、compress、delaycompress、dateext、`su linaro linaro`、postrotate `docker exec nginx nginx -s reopen`），并手动 force 轮转：25 `access.log-20261231` 8.5G，68 `access.log-20261231` 3.0G，新日志正常写入。
- 验证：logrotate -d/-f rc=0；轮转后 Web 200、API 401；新 access.log 持续记录 aidetect/API 请求。
