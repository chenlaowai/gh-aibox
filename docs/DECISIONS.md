<!-- pm:meta
iteration: 141
updated: 2026-12-31
commit: -
-->

# 决策记录（ADR）

> 唯一作用：阻止后来的 AI 把**刻意的设计**当成垃圾清理掉。
> 规则：只增不改；标题写结论；必须写代价；被推翻时新增一条并标注取代关系。

## 索引

| 编号 | 结论 | 日期 | 状态 |
|---|---|---|---|
| ADR-001 | SDK 自包含在 `env/sdk`，不改 `/opt/sophon` | 2026-11-02 | 生效 |
| ADR-002 | 在盒子上原生编译 sail，不做 x86 交叉编译 | 2026-11-02 | 生效 |
| ADR-003 | native 构建显式传 `-Dthe_libbmcv.so` | 2026-11-02 | 生效 |
| ADR-004 | 步骤 2 用 FP16 YOLOv11 做冒烟测试 | 2026-11-02 | 生效 |
| ADR-005 | 官方 demo 源码保持原样，差异放脚本 | 2026-11-02 | 生效 |
| ADR-006 | 项目记忆文档放 `docs/` | 2026-11-02 | 生效 |
| ADR-007 | 新服务用单进程 + 线程流水线 | 2026-11-02 | 生效 |
| ADR-008 | 4 个解码/合流组 ×9 路 | 2026-11-02 | 生效 |
| ADR-009 | 反光衣先用 FP16，INT8 暂缓 | 2026-11-02 | 生效 |
| ADR-010 | 控制面用 Boost.Beast + OpenSSL | 2026-11-02 | 生效 |
| ADR-011 | 任务固定映射到合流槽位 | 2026-11-02 | 生效 |
| ADR-012 | 接口契约以线上源码 + 负责人确认为准 | 2026-11-02 | 生效 |
| ADR-013 | MVP 先用一个共享反光衣 `ModelService` 串行推理 | 2026-11-02 | 生效 |
| ADR-014 | MVP 的 HTTP/WS 用线程/连接同步 Beast | 2026-11-02 | 生效 |
| ADR-015 | Docker 基于本地 `aibox-api:latest` + 拷贝 OpenSSL 1.1 | 2026-11-02 | 生效 |
| ADR-016 | DamoYOLO 后处理直接移植旧 Python 的分数/框两输出逻辑 | 2026-11-02 | 生效 |
| ADR-017 | 合流改 `bmcv` 硬件 decode/resize/copy/encode + dirty 组 | 2026-11-02 | 生效 |
| ADR-018 | ISC 用旧 HMAC/HTTPS 协议解析，证书忽略校验 | 2026-11-02 | 生效 |
| ADR-019 | 36 路压测先按 640×360/1fps 检测/2fps 预览定基线 | 2026-11-02 | 生效 |
| ADR-020 | 安装 Docker Compose v2 静态二进制到 CLI 插件目录 | 2026-11-02 | 生效 |
| ADR-021 | JPEG/JPU 操作用全局互斥串行化 | 2026-11-02 | 生效 |
| ADR-022 | 高分辨率任务默认最多 12 路，超出快速失败 | 2026-11-02 | 生效 |
| ADR-027 | 网关 ffmpeg 必须 fork/exec 并关闭继承 fd，不能用 std::system/posix_spawn | 2026-11-08 | 生效 |
| ADR-028 | 告警媒体 URL 使用 `/aibox/<save相对路径>`，不再直接用 `/data/...` | 2026-11-08 | 生效 |
| ADR-029 | 告警视频落盘后检测 HEVC 并转 H.264 | 2026-11-08 | 生效 |
| ADR-064 | 预览编码改 worker + latest-frame，不做 FIFO | 2026-11-10 | 生效 |
| ADR-065 | 合流槽位按首空顺序分配，停止只留空 | 2026-11-10 | 生效 |
| ADR-066 | 告警上报 `max(task, algo)` 硬门控 + next_report | 2026-11-10 | 生效 |
| ADR-067 | 检测框绑定推理帧时间，推理队列 latest-only | 2026-11-10 | 生效 |
| ADR-068 | 配置区域取原图；单/合流/告警图绘 ROI 绿线 | 2026-11-10 | 生效 |
| ADR-069 | 无合流槽位时 AI 返回 409，前端 36 路预检 | 2026-11-10 | 生效 |
| ADR-070 | 保存后直连 AI 触发热更新，2s 轮询兜底 | 2026-11-10 | 生效 |
| ADR-071 | 所有算法/告警统一按框中心过滤 ROI | 2026-11-10 | 生效 |
| ADR-072 | 仅曾出帧任务 2min 无帧时逐个重启，避免 ISC 会话风暴 | 2026-11-11 | 生效 |
| ADR-073 | 通道/任务状态改用 AI 实时帧健康，不信任后端在线状态 | 2026-11-11 | 生效 |
| ADR-074 | 无任务通道用按需 ffmpeg 探测，不重构常驻 MediaChannel | 2026-11-11 | 生效 |
| ADR-075 | ISC Camera not found 状态直显；UDP 缓冲 8MB 防 4K 花屏 | 2026-11-12 | 生效 |
| ADR-076 | 预览框按帧时间快照对齐；MP4 文件源循环且不上报告警 | 2026-11-12 | 生效 |
| ADR-077 | 预览框逐帧 LK 光流；确认目标保留 5s→1s 消除 ROI 残框 | 2026-11-12 | 生效 |
| ADR-078 | 预览框按检测帧绑定，不再用“最新检测 + 外推”；取消 1s 边缘框缓存 | 2026-11-12 | 生效 |
| ADR-079 | 推理改 FIFO 公平闸门 + 有界并发 + 每任务需求上限，替代全局串行锁 | 2026-11-12 | 生效 |
| ADR-080 | 每个算法标签现渲染底板；告警目标 TTL 2s；轨迹按 label 关联 | 2026-11-12 | 生效 |
| ADR-081 | 标签底板“先画后量”；30+ 任务按容量上限处理，并发保持 2 | 2026-11-13 | 生效 |
| ADR-082 | 标签按开关动态拼接、底板构建期预渲染；预览 720p；并发默认 4 | 2026-11-13 | 生效 |
| ADR-083 | 每算法独立节奏 + 每预览帧只缩放一次（对齐 requireScaled） | 2026-11-13 | 生效 |
| ADR-084 | 检测裁剪改用缩放帧；性能对比必须在任务上量完成后测量 | 2026-11-13 | 生效 |
| ADR-101 | 反光衣上半身 50% 裁剪 + 0.95 阈值；预览按传入帧缩放；推理输入池化 | 2026-11-21 | 生效 |
| ADR-105 | 合流瓦片设备内直拷，每帧只 1 次 JPEG 编码 | 2026-12-01 | 生效 |
| ADR-106 | 预览编码保留 CPU imencode，不直接调 JPU（并发楔死驱动） | 2026-12-01 | 生效 |
| ADR-107 | 状态卡片 10s 阈值、恢复不画黑帧、无人观看不生成 | 2026-12-01 | 生效 |
| ADR-108 | 资源看门狗自适应：软阈值+饥饿判定，硬阈值 1.5× | 2026-12-01 | 生效 |
| ADR-109 | 看门狗 stop_all 放 detach 线程，3s 后硬退出 | 2026-12-02 | 生效 |
| ADR-110 | 预览用 CPU JPEG 质量 75；JPU 编码两次楔死，默认关闭 | 2026-12-02 | 生效 |
| ADR-111 | 合流瓦片不做 LK 跟踪，仅单通道跟踪 | 2026-12-02 | 生效 |
| ADR-112 | 容器必须日志轮转；上报地址只接受绝对 URL | 2026-12-03 | 生效 |
| ADR-113 | RTSP 也走网关+包环，弃用 --dump-only 兜底 | 2026-12-04 | 生效 |
| ADR-114 | 录制时长/回溯比例参数化；包环 keep=duration+2s | 2026-12-04 | 生效 |
| ADR-115 | VPU 卡死回收进程；MP4 限速；网关看门狗退避 | 2026-12-05 | 生效 |
| ADR-116 | dmabuf 零增长：软重连保 decoder、supervisor 退避、预览池化 | 2026-12-05 | 生效 |
| ADR-117 | 合流编码移出画布锁；单流优先；跟踪限频；瓦片框保持 | 2026-12-07 | 生效 |
| ADR-118 | 预览改 ImageBitmap+canvas；解码器 UDP 缓冲 2MB | 2026-12-08 | 生效 |
| ADR-119 | index.html 不缓存；epoch ts；调试帧龄浮层 | 2026-12-09 | 生效 |
| ADR-100 | 出框阈值 0.8、行为上半身裁剪、V3 合规蓝头框、看门狗优雅停任务 | 2026-11-21 | 生效 |
| ADR-099 | 目标框蓝→蓝标签→5s 红框红标签；反光衣整框裁剪；基础框 0.5 / 属性准入 0.8 | 2026-11-20 | 生效 |
| ADR-098 | 人形按 obj 计分（不乘类别 sigmoid）；deep 模式跑 4 块 0.6 瓦片 | 2026-11-20 | 生效 |
| ADR-097 | MP4 直连解码按片源帧率节流、EOF 静默循环；packet ring 只在有网关 fan-out 的通道启用 | 2026-11-19 | 生效 |
| ADR-096 | HEVC bsf 按候选临时启用，不得跨候选粘连 | 2026-11-14 | 生效 |
| ADR-095 | 跟踪中间图/合流瓦片也池化，热路径零按帧分配 | 2026-11-14 | 生效 |
| ADR-094 | 推理输入与预览帧改为每任务池化复用（对齐生产） | 2026-11-14 | 生效 |
| ADR-093 | 失败重连按退避重试（不再立即重试），抑制 BM 缓冲增长 | 2026-11-14 | 生效 |
| ADR-092 | 看门狗阈值 dmabuf>1000/RSS>2000MB；ISC 解码失败时轮换候选 | 2026-11-14 | 生效 |
| ADR-091 | 资源看门狗：BM 缓冲/RSS 超限自重启进程 | 2026-11-13 | 生效 |
| ADR-090 | 预览只按整数倍 VPP 缩放（省 VPP/JPU），CPU 缩放仅兜底 | 2026-11-13 | 生效 |
| ADR-089 | 预览缩放：整数倍用 VPP，非整数倍用 CPU cv::resize | 2026-11-13 | 生效 |
| ADR-088 | 预览默认 1080p 上限（房规优先于生产原尺寸），A/B 数据见迭代 49 | 2026-11-13 | 生效 |
| ADR-087 | 预览按源尺寸编码（取消 1080p 上限），与生产 JpegEncoderInstance 一致 | 2026-11-13 | 生效 |
| ADR-086 | ISC 按通道 streamType 取流（不自适应）+ HEVC Annex-B 直通 | 2026-11-13 | 生效 |
| ADR-085 | ISC 预览走子码流（streamType=0）；单通道预览上限 1920×1080 | 2026-11-13 | 生效 |
| ADR-030 | 安全帽 V3 用 person 上部 35% crop + 生产双阈值，不再二次 sigmoid | 2026-11-08 | 生效 |
| ADR-031 | 算法独有参数存 `tb_algo_config`，类型/范围/选项放 `remark` JSON | 2026-11-08 | 生效 |
| ADR-032 | 无 ROI 的 `boat_life_jacket`/`people_gather` 任务先停用，预览只画目标框 | 2026-11-08 | 生效 |
| ADR-033 | 救生衣只在人形裁剪内推理，禁止全帧扫水面 | 2026-11-08 | 生效 |
| ADR-034 | 抽烟/打电话固定上半身裁剪 + 单候选人 + 分类别持续时长 | 2026-11-08 | 生效 |
| ADR-035 | V3 暂不全量替换，需按摄像头标定 | 2026-11-08 | 生效 |
| ADR-036 | V3 按生产 majorId=1 人形框顶部 70% 裁剪，全量替换 helmet | 2026-11-08 | 生效 |
| ADR-037 | behavior 按生产 5 类 + 分类阈值，不虚构 cigarette 模型 | 2026-11-08 | 生效 |
| ADR-038 | HEVC 告警视频用软件解码 + h264_bm 编码 | 2026-11-08 | 生效 |
| ADR-039 | behavior 按 YOLOv10 5 类 + people 框解析 | 2026-11-08 | 生效 |
| ADR-040 | minor152 救生衣按 major1 人形框，不接独立 boat.bmodel | 2026-11-08 | 生效 |
| ADR-041 | 办公室演示任务去掉 vest，只保留 helmet_v3 | 2026-11-09 | 生效 |
| ADR-042 | Task 增加 frame watchdog，卡流杀 gateway 重连 | 2026-11-09 | 生效 |
| ADR-043 | V3 独立阈值；告警标签板端绘制，不再依赖 Pillow | 2026-11-09 | 生效 |
| ADR-044 | 恢复 6488 vest，V3+vest 双算法并行 | 2026-11-09 | 生效 |
| ADR-045 | 卡流 watchdog 杀 gateway 后注入 UDP 包唤醒 decoder | 2026-11-09 | 生效 |
| ADR-046 | 批量脚本写 `tb_task_algo.created` 必须用 DateTime 字符串 | 2026-11-09 | 生效 |
| ADR-047 | 预览 pending 不画标签；上报间隔取任务与算法较大值 | 2026-11-09 | 生效 |
| ADR-048 | 已确认目标标签常驻；多算法标签按 slot 向上错位 | 2026-11-09 | 生效 |
| ADR-049 | 7 路重点通道优先启动，ISC 被挤后仍需重启恢复 | 2026-11-09 | 生效 |
| ADR-050 | 已确认目标保留 5s 参与预览合成，跨算法叠标签 | 2026-11-09 | 生效 |
| ADR-051 | ISC 优先使用频道 protocol=rtmp，与生产 MediaUrl 对齐 | 2026-11-09 | 生效 |
| ADR-052 | ISC previewURL 10 分钟缓存，减少重连会话泄漏 | 2026-11-09 | 生效 |
| ADR-053 | 取消 7 路优先级，所有通道同等启动；瓶颈是 ISC 会话配额 | 2026-11-09 | 生效 |
| ADR-054 | 错峰 1.2s 启动仍受 ISC 硬配额 11 路限制 | 2026-11-09 | 生效 |
| ADR-055 | 接受 ISC 配额，保持 36 路同等；直连 RTSP 可绕过配额 | 2026-11-09 | 生效 |
| ADR-056 | 告警图标签固定贴框，预览才做多标签 slot 错位 | 2026-11-09 | 生效 |
| ADR-057 | ring 片段落盘失败时回退外部 dump_in_worker 生成告警视频 | 2026-11-09 | 生效 |
| ADR-058 | 接入 threshold_for_people=0.85 与 enable_people_deep_mode | 2026-11-09 | 生效 |
| ADR-059 | pending 期间新告警先 finalize 旧片段，不再丢视频 | 2026-11-09 | 生效 |
| ADR-060 | 看门狗无帧阈值 15s→45s，避免杀告警 packet ring | 2026-11-09 | 生效 |
| ADR-061 | 通道重名由前端自动改 `_2`，避免后端 500 | 2026-11-10 | 生效 |
| ADR-062 | 预览 dets 保留 5s；标签同行贴框且不显示置信度 | 2026-11-10 | 生效 |
| ADR-063 | 标签垂直堆叠；删除中心距离兜底，第二目标重新 5s 倒数 | 2026-11-10 | 生效 |

---

### ADR-001 SDK 自包含在 `env/sdk`，不改 `/opt/sophon`

- 日期：2026-11-02（迭代 1）
- 背景：盒子原厂运行时是 libsophon 0.5.1 + sophon-mw 0.12.0，正在被旧 Python 服务使用；参考包是 0.5.3 + 0.15.0；根分区只剩约 2.8 GiB，`/data` 有 45 GiB；最终还要 Docker 化。
- 候选：A. 直接升级 `/opt/sophon`；B. 解压到 `/data/.../env/sdk` 并靠 `env.sh` 切换；C. 只在 Docker 镜像里装，盒子不装。
- 决定：选 B。SDK 全部落在 `env/sdk/`，`env.sh` 把新库放到 `LD_LIBRARY_PATH` 最前。
- 代价：每次新 shell 必须 `source env/env.sh`；二进制要带 rpath 或依赖该环境；`/opt/sophon` 与新 SDK 并存，排查问题时要确认实际加载的是哪套库。
- 影响文件：`env/env.sh`, `env/setup_sdk.sh`, `env/test_sail.sh`, `tests/yolov11_official_demo/build.sh`
- 取代：无

---

### ADR-002 在盒子上原生编译 sail，不做 x86 交叉编译

- 日期：2026-11-02（迭代 1）
- 背景：算能官方 SoC 文档默认在 x86 上交叉编译；当前工作区没有可用的 x86 Linux + 交叉工具链，盒子本身有 g++ 9.4、cmake 3.16、8 核。
- 候选：A. 搭 x86 交叉编译环境；B. 盒子原生编译（`BUILD_TYPE=pcie` 在上游就是 native 分支）；C. 用官方预编译 wheel（只有 Python，没有 C++ 库）。
- 决定：选 B。`cmake -DBUILD_TYPE=pcie` + 盒子 g++，编译产物是 aarch64 `.so`。
- 代价：占用盒子 CPU/内存数分钟；构建不可在 CI 的 x86 机器上直接复现；`BUILD_TYPE=pcie` 这个名字容易让人误以为在编 PCIe 卡版本。
- 影响文件：`env/setup_sdk.sh`, `docs/CONVENTIONS.md`
- 取代：无

---

### ADR-003 native 构建显式传 `-Dthe_libbmcv.so`

- 日期：2026-11-02（迭代 1）
- 背景：sail 的 native 分支用 `${the_libbmcv.so}` 追加 bmcv；这个变量本应由 `find_package(libsophon)` 的 config 设置。我们传了 `LIBSOPHON_BASIC_PATH` 绕过 find_package，变量为空，`libsail.so` 里留下 44 个未定义 bmcv 符号，`NEEDED` 也没有 `libbmcv.so.0`。
- 候选：A. 改 sail 源码/CMake 加 bmcv；B. 在 cmake 命令行补 `-Dthe_libbmcv.so=<libbmcv.so 绝对路径>`；C. 运行期靠可执行文件链接 bmcv 兜底。
- 决定：选 B。不改上游源码，构建参数一次说清。
- 代价：构建命令多一个不直观的变量；换 SDK 路径时要同步改；后来者如果删掉它，链接仍能过，但运行期会缺符号。
- 影响文件：`env/setup_sdk.sh`, `docs/CONVENTIONS.md`
- 取代：无

---

### ADR-004 步骤 2 用 FP16 YOLOv11 做冒烟测试

- 日期：2026-11-02（迭代 1）
- 背景：盒子上的生产候选 INT8 反光衣模型（`yolov11s_int8_1b_back_reflectivejacket_1.bmodel`）在旧 0.5.1 + Python sail 和新 0.5.3 + C++ bmrt 下都输出分类列全 0；同结构的 FP16 `yolov11s_fp16_1b_back.bmodel` 在同样预处理下能正常输出 0.89+ 的分类分数。`text_1` 项目里的 `yolov11s_int8_1b_{source,nopre,back}.bmodel` 也全部是分类列全 0，说明不是单个文件损坏。
- 候选：A. 继续死磕 INT8，环境搭建卡住；B. 用 FP16 同结构模型完成步骤 2，同时记录 INT8 问题；C. 用 DamoYOLO 模型绕开 YOLO11。
- 决定：选 B。步骤 2 的目标是验证 C++ SDK 能跑通 Bmodel，FP16 足以证明；INT8 作为已知问题单独跟踪。
- 代价：验证的性能数字（inference 约 5.2 ms/帧）不代表最终 INT8 指标；生产选型仍要解决 INT8 重新导出/量化问题；文档必须明确写"本轮验证用 FP16"，不能让人误以为 INT8 已通过。
- 影响文件：`tests/yolov11_official_demo/run.sh`, `docs/KNOWN-ISSUES.md` (KI-001), `docs/PROGRESS.md`
- 取代：无

---

### ADR-005 官方 demo 源码保持原样，差异放脚本

- 日期：2026-11-02（迭代 1）
- 背景：步骤 2 要"用算能官方模型运行 demo"；官方 `YOLOv8_plus_det/cpp/yolov8_bmcv` 的 CMakeLists 只支持原生 `/opt/sophon` 路径或 aarch64 交叉编译器，和我们的自包含 SDK 不兼容。
- 候选：A. 改官方 CMakeLists/源码适配；B. 复制源码进仓库，用自定义 `build.sh` 的 g++ 命令编译；C. 给 `/opt/sophon` 做软链让官方 CMake 直接跑。
- 决定：选 B。源码目录原样复制，不改；编译/运行/断言都在外层脚本。
- 代价：没有走官方 CMake，上游更新时要手动同步源码；编译参数（include/lib/rpath）要自己维护；后续服务端不会直接复用这个脚本。
- 影响文件：`tests/yolov11_official_demo/cpp/yolov8_bmcv/**`, `build.sh`, `run.sh`
- 取代：无

---

### ADR-006 项目记忆文档放 `docs/`

- 日期：2026-11-02（迭代 1）
- 背景：用户要求根目录放基础 `README.md`，其他 md 放 `docs/`；project-memory skill 默认用 `docs/`。
- 候选：A. 用默认 `docs/`；B. 用 `docs/` 并在 AGENTS/校验命令里显式传 `-DocsRoot docs`；C. 放 `docs/ai/`。
- 决定：选 B。6 份固定文档 + DOMAIN/KNOWN-ISSUES + AGENTS 全在根/`docs/`。
- 代价：所有 project-memory 脚本调用都要带 `-DocsRoot docs`；新 AI 若只按 skill 默认路径找 `docs/` 会找不到。
- 影响文件：`AGENTS.md`, `README.md`, `docs/**`
- 取代：无

---

### ADR-007 新服务用单进程 + 线程流水线

- 日期：2026-11-02（迭代 2）
- 背景：旧方案一任务一 Python 进程，36 路时进程/线程爆炸、模型重复加载、跨进程传图；C++ 可以在同一地址空间共享帧和模型。
- 候选：A. 继续保持一任务一进程；B. 一个 C++ 进程 + 线程流水线；C. 4 个进程（每组合流一个）。
- 决定：选 B。控制面、解码组、模型实例、合流、告警都在一个进程内，用有界队列和 `shared_ptr` 帧池连接。
- 代价：一个未捕获异常可能影响全部任务；需要严格的异常边界、看门狗和 Docker 重启策略；线程安全/生命周期管理比多进程更考验代码质量。
- 影响文件：`docs/SOLUTION.md` §3/§5/§9，未来 `src/main.cpp`、`src/task/`、`src/model/`
- 取代：无

---

### ADR-008 4 个解码/合流组 ×9 路

- 日期：2026-11-02（迭代 2）
- 背景：36 路 = 4 个合流 × 9 路；`sail::MultiDecoder` 单实例适合多通道；实测单路 1080p 解码约 241 fps，36×25fps=900fps，需要多解码器分摊。
- 候选：A. 一个 36/40 通道大池；B. 4 个 `MultiDecoder(16)`，每组 9 路；C. 每任务一个 `Decoder`。
- 决定：选 B。每组一个解码线程 + 一个合流线程，组内 9 路固定；若 M2 实测 4 个 MultiDecoder 资源冲突，再退化为 1 个 40 通道实例（不改上层接口）。
- 代价：任务必须归属组；组间负载可能不均；4 个解码实例的 VPU 资源需要实测。
- 影响文件：`docs/SOLUTION.md` §3/§6，未来 `src/video/`、`src/aggregate/`
- 取代：无

---

### ADR-009 反光衣先用 FP16，INT8 暂缓

- 日期：2026-11-02（迭代 2）
- 背景：INT8 反光衣及 `text_1` 里多个 INT8 YOLO 模型分类列全 0；FP16 新权重正常（`class_max=0.913574`，14 框/3 图，inference 5.214ms）。36 路常态 1fps 只需约 0.19 s/s TPU，FP16 可支撑；全速 burst 受限。
- 候选：A. 先解决 INT8 导出再开发；B. 先用 FP16 推进服务端；C. 反光衣改用 DamoYOLO。
- 决定：选 B。服务端按 FP16 设计；INT8 作为后续优化项，不阻塞主线。
- 代价：burst 全速能力有限（8 路 25fps 就超过单 TPU）；性能数字不是最终 INT8 指标；模型调度必须做准入控制。
- 影响文件：`docs/SOLUTION.md` §5/§11，`docs/KNOWN-ISSUES.md` KI-001
- 取代：无

---

### ADR-010 控制面用 Boost.Beast + OpenSSL

- 日期：2026-11-02（迭代 2）
- 背景：需要 HTTP + WebSocket + JWT；盒子已有 Boost 1.71 和 OpenSSL 1.1；Docker 需离线构建，尽量少新增依赖。
- 候选：A. Boost.Beast/Asio；B. Crow（单头文件）；C. Drogon；D. 自己写 socket/WS。
- 决定：选 A。Beast 提供 HTTP/WS，Asio 提供异步 I/O，OpenSSL 做 JWT HMAC；JSON 用已存在的 `nlohmann/json` 单头文件。
- 代价：Beast 样板代码多，WebSocket 分帧/背压要自己处理；开发量比 Crow 大；需要 C++17 和 Boost 链接。
- 影响文件：`docs/SOLUTION.md` §8，未来 `src/app/`、`src/auth/`
- 取代：无

---

### ADR-011 任务固定映射到合流槽位

- 日期：2026-11-02（迭代 2）
- 背景：旧聚合按 `frames` 字典插入顺序拼图，任务启停会导致 3×3 位置跳变；前端预览页期望稳定通道。
- 候选：A. 保持动态顺序；B. 按任务 hash 固定 `(group, slot)`；C. 后端下发通道序号。
- 决定：选 B。`group = hash(taskId)%4`，`slot = (hash/4)%9`，冲突线性探测；9 槽满则任务 pending；合流 id **固定 `all_1..all_4`**。
- 代价：任务集合变化时映射可能变化（同一 taskId 稳定）；hash 冲突要处理。
- 影响文件：`docs/SOLUTION.md` §6，未来 `src/task/`、`src/aggregate/`
- 取代：无

---

### ADR-012 接口契约以线上源码 + 负责人确认为准

- 日期：2026-11-02（迭代 3）
- 背景：设计文档里的 token 签发、WS 8000、`aggregate_i`、相对告警路径、`vpp_3` 等假设与线上实际不符；负责人已逐项确认。
- 候选：A. 按需求文档的理想契约；B. 按线上最新源码 `app.py + main.py + ai_package` + 负责人确认；C. 双套兼容。
- 决定：选 B，并在必要处做最小兼容：
  - token 由前端/后端签发，AI **只验证**；出站 `create_jwt("admin")`。
  - WS **9000** + `all_1..all_4`；header 同时写 `imageType`/`ImageType`。
  - 告警图片/视频 **绝对路径** `/data/CT/project/ai/inference/save/...`。
  - `/get_occupancy` 返回 `vpu_1..3` + `vpp_1..2`，**没有 `vpp_3`**。
  - `/task/start` 保留 `pid` 字段，单进程返回服务 PID。
- 代价：需求文档里的旧表述会显得过时；`docs/INTERFACES.md` 必须作为唯一接口真相源；后续改契约要同步改文档和前端。
- 影响文件：`docs/INTERFACES.md`, `docs/SOLUTION.md`, `docs/CONVENTIONS.md`, `README.md`
- 取代：无

---

### ADR-013 MVP 先用一个共享反光衣 `ModelService` 串行推理

- 日期：2026-11-02（迭代 4）
- 背景：目标是 `ModelScheduler` + 多 `ModelInstance`，按队列水位动态加载/回收；但第一步要先把 HTTP/WS/任务/RTSP/推理/合流跑通，且当前只移植了反光衣 YOLOv11 后处理。
- 候选：A. 直接实现完整调度器（多实例、队列、回收）；B. 先做一个全局 `ModelService`，`infer()` 用互斥串行；C. 每任务一个 Engine。
- 决定：选 B。`ModelService` 启动时加载一个 FP16 反光衣 Engine；所有任务共享，`infer()` 串行。等 Damo 后处理和 36 路压测时再替换为调度器。
- 代价：当前只有一个模型实例，TPU 利用率上不去；多任务串行会互相等待；`ModelService` 的 API 可能与最终调度器不同，后续要改调用点。
- 影响文件：`src/model.hpp`, `src/task.hpp`
- 取代：无（实现 ADR-007/008 的阶段性简化，不推翻目标）

---

### ADR-014 MVP 的 HTTP/WS 用线程/连接同步 Beast

- 日期：2026-11-02（迭代 4）
- 背景：目标方案是 Boost.Beast 异步 + 固定 I/O 线程；但 MVP 要快速跑通 HTTP/WS/鉴权/任务接口，异步 `async_accept`/`async_read` 的状态机容易拖慢首个可运行版本。
- 候选：A. 直接写 async Beast；B. 线程/连接同步 `http::read` + `websocket::stream`；C. 引入第三方 HTTP 库。
- 决定：选 B。accept 后每连接一个线程；WS 每条连接一个读线程 + 一个发送线程；发送队列最多 2 帧，旧帧丢弃。
- 代价：连接数多时线程多；36 路 WS 客户端会接近线程/内存上限；缺少统一超时/背压；后续要换 async 或线程池。
- 影响文件：`src/server.hpp`
- 取代：无（目标架构仍按 ADR-010）

---

### ADR-015 Docker 基于本地 `aibox-api:latest` + 拷贝 OpenSSL 1.1

- 日期：2026-11-02（迭代 4）
- 背景：盒子不能访问外网，本地没有 `ubuntu:20.04` 镜像；可用的 arm64 基础镜像只有 `aibox-api:latest`（Debian 12）和 nginx/dotnet。服务二进制在 Ubuntu 20.04 上链接了 `libcrypto.so.1.1`，Debian 12 只有 `libcrypto.so.3`。
- 候选：A. 拉取/导入 ubuntu:20.04 根文件系统；B. 用 `aibox-api:latest` + 拷贝 `libcrypto.so.1.1`/`libssl.so.1.1`；C. 静态链接 OpenSSL 后从 `scratch`/最小镜像跑。
- 决定：选 B。`docker/Dockerfile` 以 `aibox-api:latest` 为基础，`COPY env/sdk` 和 `docker/lib/libcrypto.so.1.1`、`libssl.so.1.1`，设置 `LD_LIBRARY_PATH`；`--privileged --network host` 访问设备/后端。
- 代价：镜像 901 MB；依赖 `aibox-api` 基础镜像存在；基础镜像升级可能改变 glibc/依赖；OpenSSL 1.1 是手工拷贝，需要在 Dockerfile 里保留来源说明。
- 影响文件：`docker/Dockerfile`, `docker/docker-compose.yml`, `docker/lib/*`
- 取代：无

---

### ADR-016 DamoYOLO 后处理直接移植旧 Python 的分数/框两输出逻辑

- 日期：2026-11-02（迭代 5）
- 背景：4 个 Damo 模型输出是 `[1,8400,C]` 分数 + `[1,8400,4]` 框，旧 Python `Damo_Yolo.py` 有现成的多类 NMS/反映射逻辑；重新设计容易与旧行为漂移。
- 候选：A. 只用 YOLOv11；B. 移植旧 Python 的 `multiclass_nms`/`resize_numpy_with_padding`；C. 用第三方检测库。
- 决定：选 B。C++ 按旧逻辑实现逐类阈值/NMS、`x1y1x2y2` letterbox 反映射、ROI 过滤；类名/目标/文案放 `ModelSpec` 注册表。
- 代价：C++ 与 Python 数值细节可能有微小差异；需要逐个模型实测；Damo 输出布局变更时要改代码。
- 影响文件：`src/model.hpp`, `src/task.hpp`
- 取代：无

---

### ADR-017 合流改 `bmcv` 硬件 decode/resize/copy/encode + dirty 组

- 日期：2026-11-02（迭代 5）
- 背景：旧合流每 tile `cv::imdecode`/`resize`/`imencode`，CPU 热点；sail 提供 `bmcv.imdecode`、`resize`、`image_copy_to`、`imencode`，且旧 Python `aggregate.py` 已用 `image_copy_to`。
- 候选：A. 继续 CPU JPEG 拼图；B. 硬件解码/缩放/拷贝/编码，仅 dirty 组处理；C. 直接由 Task 推送 BMImage（共享设备内存，线程/句柄复杂）。
- 决定：选 B。Aggregator 每组的 `sail::Bmcv` 做硬件链路；`image_copy_to` 前统一格式；`Group::dirty` 避免 4 个空组持续占用 JPU。
- 代价：JPU 仍被 Task 预览编码和聚合解码/编码共享；强杀进程可能锁死 JPU（需重启）；`image_copy_to` 要求格式/尺寸一致，必须显式转换。
- 影响文件：`src/server.hpp`
- 取代：无

---

### ADR-018 ISC 用旧 HMAC/HTTPS 协议解析，证书忽略校验

- 日期：2026-11-02（迭代 5）
- 背景：线上除一个 RTSP 外都是 `isc://`；旧 `video_analysis.py` 的 ISC 流程是 HMAC-SHA256 签名 + HTTPS `/artemis/api/video/v2/cameras/previewURLs` + `data.url`。盒子到真实 `10.10.69.250:443` 连接被拒绝。
- 候选：A. 不支持 ISC；B. 按旧协议实现，证书 `verify_none`；C. 等网络/VPN 再实现。
- 决定：选 B。`IscResolver` 复刻签名字符串/headers/body，HTTPS 不校验证书（与旧 `verify=False` 一致）；用本地 HTTPS mock 验证签名与解析，真实网络问题单列。
- 代价：忽略证书有 MITM 风险（内网/旧系统兼容）；真实 ISC 未联通前只能证明协议/签名/mock，不证明生产可用。
- 影响文件：`src/isc.hpp`, `src/task.hpp`
- 取代：无

---

### ADR-019 36 路压测先按 640×360/1fps 检测/2fps 预览定基线

- 日期：2026-11-02（迭代 5）
- 背景：36 路 1080p/10fps 需要 360 路 1080p 预览编码 + 36 路解码，6 GiB/单 TPU 不现实；需要先证明 36 任务生命周期/调度/合流稳定，再逐级升规格。
- 候选：A. 直接 36×1080p/10fps（很可能 OOM/JPU 锁死）；B. 640×360、1fps 检测、2fps 预览做基线；C. 只跑 4 路高规格。
- 决定：选 B。36 个任务 30 秒稳定，RSS 375 MB、CPU 331%、TPU 24%、2 个模型实例；4 路 `all_i` 均能输出。高规格容量单列待测。
- 代价：不能把该结果当作 36 路 1080p/10fps 验收；需要下一轮准入控制/规格测试。
- 影响文件：`docs/PROGRESS.md`, `docs/REQUIREMENTS.md`
- 取代：无

---

### ADR-020 安装 Docker Compose v2 静态二进制到 CLI 插件目录

- 日期：2026-11-02（迭代 5）
- 背景：盒子 Docker 20.10 无 compose 插件；apt 源证书/镜像包校验失败，无法在线安装；官方 Compose v2 是静态 Go aarch64 二进制，可从工作站下载后上传。
- 候选：A. 继续 `docker run`；B. 下载 Compose v2.29.7 静态二进制，装到 `/usr/local/bin/docker-compose` 和 `/usr/local/lib/docker/cli-plugins/docker-compose`；C. 自己写 compose 兼容脚本。
- 决定：选 B。`docker compose version` 返回 v2.29.7；`config/up/ps` 和任务启动已实测。
- 代价：Compose 二进制 62 MB；系统级安装；`docker-compose.yml` 仍需 `AIDETECT_JWT_SECRET` 环境变量。
- 影响文件：`docker/docker-compose.yml`, `README.md`, `docs/CONVENTIONS.md`
- 取代：无

---
### ADR-021 JPEG/JPU 操作用全局互斥串行化

- 日期：2026-11-02（迭代 5）
- 背景：36 个 1080p 任务同时首帧预览时，多个 `cv::imencode` 与 Aggregator 的 `bmcv.imdecode/imencode` 并发进入 JPU，曾出现 segfault/驱动锁死；JPU 是共享单引擎。
- 决定：全局 `jpeg_hw_mutex()` 串行化 Task `cv::imencode` 与 Aggregator 的 JPEG decode/encode；`common.hpp` 提供 static mutex，resize/copy 仍在锁外。
- 代价：JPEG 吞吐被串行化，36 路 10fps 预览会被限速；但比驱动崩溃好。36×1080 在停止阶段仍会崩，说明这是**容量/驱动上限**，不是并发锁能完全解决。

---

### ADR-022 高分辨率任务默认最多 12 路，超出快速失败

- 日期：2026-11-02（迭代 5）
- 背景：36×1080 在启动/停止阶段多次导致 VPU/JPU 驱动崩溃；12×1080 实测可稳定启动/停止。硬上 36 路 1080 会把整个服务带崩。
- 决定：`HighResGate` 对 `frame_h>=1000` 的 Task 限流，`AIDETECT_MAX_HIGHRES_TASKS` 默认 12；超出任务状态 `error`，错误文案 `high-resolution task capacity reached`；低分辨率 36 路不受限。
- 代价：36 路 1080p 不能全部同时跑；需要后续 4 组 MultiDecoder/准入策略才能提高。36×640 仍是全量 36 路通过。

---

### ADR-023 实时预览改为"按需 + 硬件缩放 + 真内容 10fps"

- 日期：2026-11-05（迭代 6）
- 背景：原实现每个任务无论有没有观看者，都按固定 1920×1080 每 100ms 重新编码；30 路时
  JPU/CPU 被"无人看"的编码占满，真正被观看的通道掉到 2~5fps，且合流发送的是重复帧。
  生产盒子 `10.10.207.46` 在同样硬件上可稳定预览，逆向证据见 `docs/PREVIEW_PIPELINE.md`：
  `DecodeInstance::requireScaled/revokeScaled`（按需缩放）、每任务 `JpegEncoderInstance`、
  `MergeInstance` 合流 JPEG 输出。
- 候选：
  A. 继续提高 JPEG 并发/降分辨率；
  B. 照生产改成按需 + 硬件缩放/编码 + 内容驱动的 10fps 门控；
  C. 预览改 WebRTC/H.264（前端不支持）。
- 决定：选 B。`StreamHub` 统计 taskId/`all_N` 订阅需求；Task 仅在有人观看时生成单通道
  1080p 预览或 640×360 合流瓦片，无人观看时只保留 1fps area 图；`preview_target` 只缩
  不放；`preview_due` 令牌桶输出真 10fps（≤10fps 源不抽不补）；Aggregator 仅在有订阅
  者时用 VPP+JPU 硬件拼图/编码，按内容更新发送。
- 代价：无观看者时 `latest_jpeg` 只有 1fps（area 取图可接受）；预览质量暂无档位；
  multi 解码组在大量失败源下的隔离仍需单独修复（KI-020）。
- 影响文件：`src/server.hpp`, `src/task.hpp`, `docs/PREVIEW_PIPELINE.md`,
  `docs/assets/preview_verify.txt`
- 取代：ADR-021 仍保留（JPU 全局串行），但 36 路"每路都编码"的假设不再成立。
---

### ADR-024 告警视频改为"同一路 decoder 的 dump(5,5)"，按触发时刻对齐

- 日期：2026-11-05（迭代 7）
- 背景：旧 ring 实现按文件 mtime 取"最新 5 个 2s 分片"，RTSP 分片落盘滞后且
  `-reset_timestamps` 丢失 PTS，实测告警图片 OSD 18:57:24、视频 18:57:10–20（视频早于
  图片 4s 结束）；异步 `dump()` 又被立即 finalize，导致dump 文件被判 missing。
  生产用 libdump4 FrameBuffering + ratio 0.5（前 5s/后 5s），告警图片位于视频中间。
- 决定：单解码模式只用 `sail::Decoder::dump(5, post)`，与预览/检测共用一条网络连接；
  触发时刻在渲染告警图片之前记录；dump 异步，继续读 post 秒后再 finalize；
  多解码模式保留时间戳包环/worker 回退。
- 代价：单模式每条 ISC 只允许一条流，和生产的"一路媒体源"一致；multi 模式仍需两条
  （包环），后续要按生产式单连接重构。
- 影响文件：`src/task.hpp`, `src/alarm_recorder.hpp`, `docs/ALARM_VIDEO.md`
- 取代：迭代 6 的"环形 ffmpeg 分片优先"方案。

---

### ADR-025 ISC 解析改为按后端 URL 的 protocol/transcode 请求 Artemis

- 日期：2026-11-05（迭代 7）
- 背景：生产 DB URL 是 `protocol=rtmp&transcode=1&videotype=h264&https=1`，代码按
  `"protocol":"%s"` 转发；我们写死 `protocol=rtsp`，且忽略 transcode/videotype/https，
  连接成功率和出图率低于生产。206.68 到 ISC 的 443/554/1935 又被 ACL RST。
- 决定：解析并转发全部参数；`AIDETECT_ISC_PROTOCOL` 可强制协议；
  `AIDETECT_ISC_RTMP_PROXY` 支持 1935 转发；`AIDETECT_ISC_ALLOW_DIRECT_RTMP` 允许
  直连网络；断流重连重新 resolve；单模式不再起第二个 ffmpeg 录制连接。
- 代价：206.68 当前仍需 `.25` 的 443/554 转发；切 RTMP 需要网络放行 1935 或 1935 转发。
- 影响文件：`src/isc.hpp`, `src/task.hpp`, `docs/ISC_STREAM.md`
- 取代：迭代 5 的"只请求 rtsp、只重写 RTSP host"方案。
---

### ADR-026 告警视频最终采用"单媒体源网关 + 时间戳包环"，取代 ADR-024 的 dump 方案

- 日期：2026-11-05（迭代 7）
- 背景：ADR-024 的单路 `decoder.dump(5,5)` 在单任务下对齐，但在 30 路 + 2560×1440
  部署中触发 `free(): invalid pointer`（libavutil `av_buffer_unref`）导致容器重启、
  任务全丢；旧 ring 的两条连接又有约 2s 时钟偏移。
- 决定：每个单模式任务启动一个 ffmpeg 网关，只拉一条上游 RTSP/ISC，`-c copy` 复制为
  两路本地 MPEG-TS/UDP；`sail::Decoder` 读一路，`AlarmRingRecorder` 读另一路，告警
  取前后 5s。两路来自同一 ffmpeg 解复用/PTS，无连接间偏移；上游只占一个会话。
  包环写完后直接 rename 成 MP4，不再 ffmpeg `-c copy` 二次封装。
- 代价：每任务多一个 ffmpeg 进程（copy 模式，CPU 低）；端口按 (group,slot) 分配；
  网关断流时需重启 ffmpeg 并重连 decoder（已在重连逻辑处理）。
- 影响文件：`src/task.hpp`, `src/alarm_recorder.hpp`, `docs/ALARM_VIDEO.md`
- 取代：ADR-024（dump 方案）；ADR-024 保留为历史记录，不再作为当前实现。

---

### ADR-027 网关 ffmpeg 必须 fork/exec 并关闭继承 fd，不能用 `std::system`/posix_spawn

- 日期：2026-11-08（迭代 15）
- 背景：30 路任务只能打开 6~8 路；日志里 decoder 反复
  `bind failed: Address already in use`。排查发现后启动的 ffmpeg 进程继承了 AI
  进程的 UDP socket，一直占着前一个任务的 decoder 端口。`std::system` 通过 shell
  启动后 ffmpeg 还会被 init 收养，任务停止时无法可靠回收；`posix_spawn` 的
  `POSIX_SPAWN_CLOEXEC_DEFAULT` 在该 glibc/文件动作组合下也未生效。
- 候选：A. 保留 std::system，靠 pkill；B. posix_spawn + CLOEXEC；C. fork 后子进程
  显式关闭 fd 3..1023 再 exec。
- 决定：选 C。子进程 `setsid`、重定向日志、循环 `close(fd)` 后 `execvp("ffmpeg")`；
  父进程记录 pid，stop 时 `kill(-pid)` 并 `waitpid`；UDP 端口用进程内唯一分配，
  启动时清理匹配 `ffmpeg .*udp://127.0.0.1:22` 的残留网关。
- 代价：fork 在 multithread 进程里调用，子进程只能做 async-signal-safe 操作；
  启动清理会短暂终止所有旧网关（AI 重启时正是期望行为）。
- 影响文件：`src/task.hpp`, `src/main.cpp`
- 取代：迭代 7 的 `std::system(ffmpeg ... &)` 网关启动方式。

---

### ADR-028 告警图片/视频 URL 使用 dotnet 静态目录 `/aibox/<save相对路径>`

- 日期：2026-11-08（迭代 15）
- 背景：AI 返回 `/data/CT/project/ai/inference/save/...`，nginx 的 SPA fallback
  把它当路由返回 `index.html`（HTTP 200 text/html），所以告警图片/视频全部
  “加载失败”。dotnet API 容器已把 `/data/CT/project/ai/inference/save` 挂到
  `/app/wwwroot`，静态文件中间件可用 `/aibox/<相对路径>` 访问。
- 候选：A. 给 nginx 加 `/data` 挂载 + alias；B. 前端把 save 前缀映射到
  `VITE_BASE_API`；C. 改 AI/后端返回绝对 URL。
- 决定：选 B（前端 `media.ts`），列表和详情共用；不依赖 nginx 容器新增挂载。
  历史数据仍是 `/data/...`，前端统一转换。
- 代价：媒体 URL 依赖 `VITE_BASE_API=/aibox/`；若以后换 nginx 路径需同步改
  `media.ts`。
- 影响文件：`web/src/views/bi/alarm-preview/media.ts`,
  `web/src/views/bi/alarm-preview/Index.vue`,
  `web/src/views/bi/alarm-preview/components/TableModal.vue`
- 取代：迭代 13 的“直接使用 `/data/...`”判断。

---

### ADR-029 告警视频在落盘后检测 HEVC 并转 H.264

- 日期：2026-11-08（迭代 15）
- 背景：包环 `-c copy` 保留相机编码；HEVC 通道的 MP4 在 Chrome/Edge 的
  `<video>` 里报 `MEDIA_ELEMENT_ERROR: Format error`。板载 `h264_bm` 需要
  `-is_dma_buffer 0` 才能编码普通内存帧。
- 候选：A. 浏览器端用 WASM HEVC 解码；B. 网关实时转码；C. 告警落盘后仅对 HEVC
  片段按需转 H.264。
- 决定：选 C。扫 MP4 的 `hvcC/hev1/hvc1`（moov 可能在文件尾，需全文件扫），
  命中则 `ffmpeg -c:v h264_bm -is_dma_buffer 0 -pix_fmt nv12` 重编码并替换。
- 代价：每个 HEVC 告警多约 6 秒板载编码，告警上报会延后；历史告警未批量转码。
- 影响文件：`src/task.hpp`
- 取代：无

---

### ADR-030 安全帽 V3 用 person 上部 35% crop + 生产双阈值，不再二次 sigmoid

- 日期：2026-11-08（迭代 15）
- 背景：V3 模型输入 256×256，直接跑 4K 全帧时人头太小、误检多；原实现又对
  已经是概率的 class 输出再做一次 sigmoid，且只用一个 `attr_thresh`。
- 决定：只对 person base 的上部 35%（宽 1.05×）crop 推理；class0=安全帽、
  class1=未戴安全帽、class2=人；`helmet_det_threshold` 判有帽并抑制、
  `no_helmet_det_threshold` 判无帽；`helmet_v3_keep_no_sec` 控制持续时长；
  `helmet_v3_repeat_sec=0` 同一目标只报一次；不再二次 sigmoid。
- 代价：person 检测漏人时 V3 也漏；上部 35% 对坐姿/低头目标需要继续用现场
  视频调参；参考视频仍可能有少量误报。
- 影响文件：`src/task.hpp`, `src/common.hpp`
- 取代：迭代 13 的 V3“全帧 + 单阈值 + sigmoid”实现。

---

### ADR-031 算法独有参数存 `tb_algo_config`，类型/范围/选项放 `remark` JSON

- 日期：2026-11-08（迭代 15）
- 背景：生产 Web 每种算法有不同参数（安全帽 V3 4 项、抽烟 11 项、反光衣 4 项、
  人员聚集 2 项等），我们原来每种算法只有 conf/nms/exceed 三项；且 dotnet
  `JsonSerializer.Deserialize` 区分大小写，任务 `value_config` 存 camelCase 时
  反序列化成 null，AI 拉不到参数。
- 决定：从生产 `alg_ability_fetch` 提取 name/code/default/type 写入
  `tb_algo_config`；数值范围/选项以 JSON 存 `remark`；`value_type` 用
  `input-number|switch|select`；前端 `AddOrEdit` 解析 `remark` 渲染，并把
  任务已保存值与默认值按 code 合并；任务 `value_config` 统一存 PascalCase。
- 代价：`tb_algo_config` 行数增加；`remark` 是轻量 schema，不是强类型；新增
  算法时要同步维护参数表。
- 影响文件：`web/src/views/bi/task-management/AddOrEdit.vue`,
  `web/src/views/bi/other-config/Index.vue`, `web/src/services/api/typings.d.ts`,
  `src/common.hpp`, 206.25 `data.db`
- 取代：迭代 8 的“每个算法固定 3 个参数”方案。

---

### ADR-032 无 ROI 的 `boat_life_jacket`/`people_gather` 先停用，预览只画目标框

- 日期：2026-11-08（迭代 16）
- 背景：14K/25K 河道画面被红/蓝框铺满，单帧 70~90 个框；`boat_life_jacket` 与
  `people_gather` 在没有生产 ROI 的情况下把水面纹理误检成人员/救生衣。预览渲染
  还会把所有非目标检测画成绿框，进一步放大噪音。
- 候选：A. 继续调低/调高置信度；B. 复制生产 ROI 后保留算法；C. 先停用这两个算法，
  等 ROI 配置好再启用；D. 只改前端隐藏框。
- 决定：选 C + 渲染过滤。14K/25K/28K 移除 `boat_life_jacket`/`people_gather`，
  八所中/北移除 `boat_life_jacket`；`render_jpeg`/`render_preview_fast`/
  `render_tile_fast` 只画 `target || pending || confirmed`。算法仍保留在
  `tb_algo_mode`，配好 ROI 后可重新勾选。
- 代价：这五个任务暂时没有救生衣/人员聚集告警；生产同款能力需要后续把
  `RuleProperty` ROI 迁到 `tb_task_area` 再启用。
- 影响文件：`src/task.hpp`, 206.25 `tb_task_algo`/`tb_alarm`
- 取代：迭代 15 的“保留 boat/people_gather 全帧检测”配置。

---

### ADR-033 救生衣只在人形裁剪内推理

- 日期：2026-11-08（迭代 17）
- 背景：`boat_life_jacket.bmodel` 全帧推理时把水面纹理分成 70+ 个“未穿救生衣”；
  生产 `MinorBoatLifeJacket` 的 `boxesCropPolicy` 走 `MinorContainer`，是在人/船
  裁剪内运行。
- 决定：新增 `ModelType::BoatLifeJacket`，只消费 `people` 人形框；人形框外扩
  10% 后跑 256×256；class3 最大概率必须 ≥ `safety_jacket_threshold` 且大于
  三个“救生衣”类最大概率才上报。
- 验证：`未穿救生衣_2.mp4` 输出 1 框标签“未穿救生衣”；14K/25K 空水面 0 框。
- 影响文件：`src/model.hpp`, `src/task.hpp`, 206.25 `tb_task_algo`
- 取代：ADR-032 中“移除救生衣算法”的临时做法。

### ADR-034 抽烟/打电话固定上半身裁剪 + 单候选人

- 日期：2026-11-08（迭代 17）
- 背景：原实现只在小头时才扩展，近景吸烟者只截到头，模型把背景人员判成抽烟；
  且每个 head 都上报，容易多框。
- 决定：head 框始终扩成 3×宽、2.5×高；阈值取 `people_ciga_threshold`；
  吸烟类持续 1s、打电话/玩手机按生产 10s；多个候选人只保留
  `score×sqrt(area)` 最大的一个，告警框用扩展后的人体框。
- 验证：4K 参考视频能出“抽烟/打电话”告警图；背景候选人仍可能出现，需后续
  `cigarette/hand/mouth` 特征二次确认。
- 影响文件：`src/task.hpp`, `src/common.hpp`
- 取代：迭代 15 的“按 head 原框上报、最多 3 类各自计时”。

### ADR-035 V3 暂不全量替换安全帽算法

- 日期：2026-11-08（迭代 17）
- 背景：V3 之前类别顺序反了（class0=未戴，class1=安全帽），且用 people 框在
  4K 上检测不到小头。修正后改用 head 供框，4K 可出候选。
- 标定结果：戴黄色安全帽的工人 class0=0.78~1.0（误判未戴）；真正未戴的工人
  class0=0.60，低于 0.7 阈值；阈值无法分开。
- 决定：不把 30 个任务全量切到 V3，继续用 `helmet`；V3 保留为可选算法，
  需按摄像头重新标定裁剪/阈值。
- 影响文件：`src/model.hpp`, `src/task.hpp`
- 取代：迭代 15 的“V3 已优化、可替换”判断。

---

### ADR-036 V3 全量替换：按生产 majorId=1 + 人形框顶部 70%

- 日期：2026-11-08（迭代 18）
- 背景：生产 `BaseAlgItem` 的 `minorId=195` 是 `majorId=1`（PeopleMethod），
  不是 head；生产样本裁剪实测 class0=未戴 0.833/0.879、class1≈0.003。
- 决定：V3 用 `people` 基座、人形框顶部 70%（宽 1.05×）裁剪；class0=未戴、
  class1=安全帽、class2=人员；阈值 `helmet_det_threshold=0.5`、
  `no_helmet_det_threshold=0.7`；30 个 `helmet` 任务全部替换为 `helmet_v3`。
- 影响文件：`src/model.hpp`, `src/task.hpp`, 206.25 `tb_task_algo`
- 取代：ADR-035 的“暂不全量替换”。

### ADR-037 behavior 按生产 5 类 + 分类阈值，不虚构 cigarette 模型

- 日期：2026-11-08（迭代 18）
- 背景：`libalg_plugin_behavior.so` `classes_num=5`，描述“抽烟打电话玩手机”；
  生产没有独立 cigarette/hand/mouth bmodel，`feature_cigarette.db` 无表。
- 决定：behavior 按生产 **YOLOv10 4 box + 5 class** 解析（旧 YOLOv5
  objectness 解析会整体错位）；裁剪用生产 majorId=1 的 people 人形框，
  不再用 head；按 `people_ciga_threshold`、`people_call_threshold`、
  `people_phone_threshold` 分别判定 class0/1/2；吸烟 1s、打电话/玩手机 10s；
  仍只保留最可信候选人。
- 影响文件：`src/model.hpp`, `src/common.hpp`, `src/task.hpp`
- 说明：背景误选仍未根除，生产实际还依赖 `PeopleAttributeMethod` 的
  几何/特征逻辑，当前无对应可提取模型。

### ADR-038 HEVC 告警视频用软件解码 + h264_bm 编码

- 日期：2026-11-08（迭代 18）
- 背景：30 路 decoder 占满 VPU，`ffmpeg` 自动选硬件 HEVC 解码时报
  `VPU_DecIssueSeqInit`/`vpu_EncInit`，转码输出为空，`video_path` 为空。
- 决定：`ensure_browser_mp4` 固定 `-c:v hevc` 软件解码，再用 `h264_bm`
  编码；`finalize_video` 对 ring 输出文件重试 3s，避免 race。
- 验证：2560×1440 HEVC 片段容器内实测 rc=0、输出 751KB。

---

### ADR-039 behavior 按 YOLOv10 5 类 + people 框解析

- 日期：2026-11-08（迭代 19）
- 背景：`behavior.bmodel` 输出 `1×1344×9`，是 4 box + 5 class，没有
  objectness；旧 YOLOv5 解析把 class0 当 obj，类别整体错位。生产
  `minorId=4` 父级为 `majorId=1`，使用 people 框。
- 决定：新增 `postprocess_behavior`；behavior 只吃 people 框；按
  `people_ciga_threshold`/`people_call_threshold`/`people_phone_threshold`
  分类判定；不再用 head 框。
- 验证：4K 参考视频 class0=0.539~1.0 命中近景吸烟者。
- 影响文件：`src/task.hpp`
- 说明：生产没有独立 cigarette/hand/mouth bmodel，`feature_cigarette.db`
  为空库，无法再接入额外特征模型。

### ADR-040 minor152 救生衣按 major1 人形框，不接独立 boat.bmodel

- 日期：2026-11-08（迭代 19）
- 背景：生产 `BaseAlgItem` 中 `minorId=152` 的父级是 `majorId=1`；
  `MinorBoatLifeJacket` 走 `MinorContainer::boxesCropPolicy`，即人形框。
  独立 `libalg_plugin_boat.so`/`boat.bmodel` 是“船舶检测”算法，不是
  minor152 的父模型。
- 决定：保持 people 框外扩 10% → `boat_life_jacket` → class3 阈值；
  不接 `boat.bmodel` 船框，避免把岸边人员漏掉。
- 验证：生产 BoatNoLifeJacket 告警样本是岸边人员；本地
  `未穿救生衣_2.mp4` 出 1 框。
- 影响文件：`src/task.hpp`

### ADR-041 办公室演示任务去掉 vest，只保留 helmet_v3

- 日期：2026-11-09（迭代 20）
- 背景：`数智技术中心_test`（6488bb6c）是办公室画面，却同时挂了
  `helmet_v3` 和 `vest`；办公室人员不穿反光衣，`vest` 必然把 3 个人
  标成“未穿反光衣”。
- 决定：删除该任务的 `vest`，保留 `helmet_v3`；V3 的 no/helmet 同时
  命中时按现有规则跳过，不再出红框。
- 影响：该任务不再有反光衣告警；若以后要演示反光衣，需要换到工地画面
  或单独建任务。
- 影响文件：206.25 `tb_task_algo`

### ADR-042 Task 增加 frame watchdog，卡流杀 gateway 重连

- 日期：2026-11-09（迭代 21）
- 背景：部分通道 `decoder opened` 后 `sail::Decoder::read()` 永久阻塞，
  没有新帧也没有错误，预览停在最后一帧；另一些通道 gateway 已死但一直
  “正在连接”。
- 决定：Task status 线程加看门狗：
  - 已有帧但 15s 无新帧 → `stop_gateway()`，让 read 返回并走重连；
  - 无首帧 60s → 杀 gateway 重试；
  - gateway 启动时重置 `started_ms_`，任务重启重置 `ever_frame_`；
  - 两次强杀间隔 30s，避免抖动。
- 验证：泉惠排水渠1/凤凰咀博物馆/乙烯南路2/龙港/凤凰咀游客均恢复
  `decoder opened`，连续两帧 SHA256 不同。
- 影响文件：`src/task.hpp`

### ADR-043 V3 独立阈值；告警标签板端绘制

- 日期：2026-11-09（迭代 21）
- 背景：V3 之前“helmet 类也高就跳过”，办公室白衬衫人员
  `no=0.809/helmet=1.0` 被判为已戴；告警图标签依赖 Pillow，worker 不在时
  只有红框没有标签。
- 决定：V3 只看 `no_helmet_det_threshold`，独立阈值；`render_jpeg` 不再
  `continue` 等 Pillow，直接在板端用 FreeType/预渲染牌画标签。
- 验证：办公室告警图显示“未戴安全帽 0.94”；14K/25K 救生衣图标签正常。
- 影响文件：`src/task.hpp`

### ADR-044 恢复 6488 vest，V3+vest 双算法并行

- 日期：2026-11-09（迭代 22）
- 背景：ADR-041 为避免办公室误报删除了 6488 的 `vest`；用户明确要求
  “未戴安全帽”和“未穿反光衣”同时检测。
- 决定：恢复 `vest`，保留 `helmet_v3`；V3 独立阈值已能正确出
  “未戴安全帽”，vest 继续出“未穿反光衣”。
- 验证：09:44:49 helmet_v3 告警 `未戴安全帽 0.99`；09:45:16 vest 告警
  `未穿反光衣 0.98`，两条图/视频均落库。
- 影响：6488 恢复双算法告警；取代 ADR-041。
- 影响文件：206.25 `tb_task_algo`

### ADR-045 卡流 watchdog 杀 gateway 后注入 UDP 包唤醒 decoder

- 日期：2026-11-09（迭代 22）
- 背景：`Decoder::read()` 在空 UDP socket 上没有超时；只杀 gateway 不会
  让已经阻塞的 `read()` 返回，看门狗仍无法触发重连。
- 决定：看门狗 `stop_gateway()` 后调用 `wake_decoder_udp()`，向
  `port_dec_` 发 6 个 188 字节垃圾 TS 包，强制 recv 返回，让 decode loop
  进入 fail_count 重连路径。
- 验证：乙烯南路2/凤凰咀博物馆等卡流通道恢复 decoder opened 与连续帧。
- 影响文件：`src/task.hpp`

### ADR-046 批量脚本写 `tb_task_algo.created` 必须用 DateTime 字符串

- 日期：2026-11-09（迭代 23）
- 背景：为恢复救生衣/反光衣插入的 6 条 `tb_task_algo` 记录把
  `created` 写成 `str(time.time())`（Unix 浮点数）。任务编辑点“更新”时
  API 反序列化 `DateTime` 失败，返回 500“服务器错误，请重试”。
- 决定：所有直接写 `tb_task_algo` 的脚本必须写
  `YYYY-MM-DD HH:MM:SS.ffffff`；已有 6 条历史脏数据已修正。
- 验证：6488 与 14K 的 UpdateTask 均返回
  `{"code":200,"message":"调用成功"}`。
- 影响文件：206.25 `tb_task_algo`，`.work/dev/*.sh` 批量脚本

### ADR-047 预览 pending 不画标签；上报间隔取任务与算法较大值

- 日期：2026-11-09（迭代 23）
- 背景：蓝色 pending 框上沿提前出现告警标签；vest 参数
  `helmet_3cls_no_vest_alarm_sec=30` 覆盖了任务“告警上报间隔 3 分钟”，
  同一场景 1 分钟内报了 3 次。
- 决定：`render_jpeg` 在 pending 倒计时后直接跳过标签；`update_alarm`
  的上报间隔取 `max(task cooldown, algorithm repeat)`；间隔内只抑制新上传，
  预览仍保留红框/标签，避免出现裸红框。
- 验证：6488 在 10:42:33 后 3 分钟内无第二条 vest；10:43:03 V3 正常；
  pending 代码路径只画 `3s/2s/1s`。
- 影响文件：`src/task.hpp`

### ADR-048 已确认目标标签常驻；多算法标签按 slot 向上错位

- 日期：2026-11-09（迭代 23）
- 背景：为抑制 3 分钟内的重复标签曾设置 `suppress_label`，导致预览出现
  裸红框；用户要求平时也显示标签，只在多算法同一目标时处理叠加。
- 决定：已确认目标的标签一直显示；`render_jpeg`/`render_preview_fast`
  用递增 `label_slot` 把同帧多个标签向上错位，避免互相覆盖；上传间隔
  只控制是否产生新告警，不再隐藏标签。
- 验证：11:19 办公室预览同时显示“未穿戴救生衣 1.00 / 未穿反光衣 0.96”，
  V3 为蓝色 5s pending，确认后第三条出现。
- 影响文件：`src/task.hpp`

### ADR-049 7 路重点通道优先启动，ISC 被挤后仍需重启恢复

- 日期：2026-11-09（迭代 23）
- 背景：30 个 task 同时抢 ISC 预览会话，7 路重点通道经常被其它任务挤掉；
  本地 DecodePool 有 36 路，不是 decoder 数量问题。
- 决定：`is_priority` 扩展为 14K/25K/28K/八所/博物馆/游客/乙烯南2/
  泉惠排水渠1/龙港，reconcile 时优先启动；看门狗继续负责卡流重连。
- 限制：ISC 返回 500 后任务会 0 decoder，watchdog 只能重试，不能保证
  永久抢回；要永久 7 路需降低/停非重点任务并发。
- 验证：重启后 7 路均取到帧；博物馆仍需单独重启一次恢复。
- 影响文件：`src/server.hpp`

### ADR-050 已确认目标保留 5s 参与预览合成，跨算法叠标签

- 日期：2026-11-09（迭代 23）
- 背景：三个算法在不同帧确认，单帧 `dets_` 往往只包含一个算法的目标，
  预览只能看到一条标签；用户要求多算法标签同时显示。
- 决定：`ModelRuntime` 增加 `active`/`active_ms`，保存最近 5s 的已确认
  目标；`detect()` 末尾按 class/label+IoU 去重后并入当前帧。标签继续用
  `label_slot` 向上错位。
- 限制：若 ISC 流花屏/卡死，合成帧仍会花屏，这是取流问题，不是标签逻辑。
- 影响文件：`src/task.hpp`

### ADR-051 ISC 优先使用频道 protocol=rtmp，与生产 MediaUrl 对齐

- 日期：2026-11-09（迭代 23）
- 背景：生产告警 MediaUrl 是 `protocol=rtmp&https=1&videotype=h264&transcode=1`；
  容器环境 `AIDETECT_ISC_PROTOCOL=rtsp` 强制我们先用 RTSP，很多相机
  `DESCRIBE 500`/`Invalid data`。
- 决定：`start_isc_gateway` 优先读取频道地址中的 `protocol=rtmp`；环境变量
  只在地址没有 protocol 时生效。候选仍保留 RTSP/streamType 0/1 回退。
- 验证：7 路复验 6 路有帧（14K/25K/28K/博物馆/游客/龙港）；泉惠排水渠1
  仍偶发 RTSP 2560 打开后无帧，属 ISC/相机流问题。
- 影响文件：`src/task.hpp`

### ADR-052 ISC previewURL 10 分钟缓存，减少重连会话泄漏

- 日期：2026-11-09（迭代 23）
- 背景：每个 task 重连都重新请求 ISC previewURL，30 个 task 反复刷新会
  耗尽 ISC 预览会话，出现 `DESCRIBE 500`。
- 决定：`IscResolver::resolve` 按 `isc_url|protocol|streamType` 缓存成功
  URL 10 分钟，重连复用同一 URL；失败仍走候选回退。
- 验证：缓存后仍只有 11 个 decoder，说明初始并发 30 已超过 ISC 配额，
  缓存只能减少重连泄漏。

### ADR-053 取消 7 路优先级，所有通道同等启动；瓶颈是 ISC 会话配额

- 日期：2026-11-09（迭代 23）
- 背景：用户要求 36 路同等重要，不应只保 7 路；生产盒子 24 个 task
  全部有画面，而 206.25 30 个 task 只有 11 个 decoder。
- 决定：移除 `is_priority` 特判，所有通道按 DB 顺序启动；不再人为偏好
  7 路。本地 DecodePool 仍为 36 路。
- 结论：11 个 decoder + 31 次 ISC 500 证明瓶颈是 ISC 侧并发预览会话
  配额（约 11），不是本地 decoder 数量或优先级。要 36 路需 ISC 提升
  quota、改用直连 RTSP，或生产侧不同的取流账号/白名单。
- 影响文件：`src/server.hpp`, `src/isc.hpp`

### ADR-054 错峰 1.2s 启动仍受 ISC 硬配额 11 路限制

- 日期：2026-11-09（迭代 23）
- 背景：怀疑 30 task 同时请求 previewURL 触发 ISC 突发限流，改为每 1.2s
  启动一个。
- 结果：仍只有 11 个 decoder、64 次 `DESCRIBE 500`，错峰无效。
- 结论：ISC 对该客户端是**硬并发配额约 11**，与本地 DecodePool 36 路、
  task 优先级、URL 缓存、启动节奏均无关。生产能 36 路说明其 ISC 账号/
  白名单/直连方式不同；本地不修改生产配置无法突破。
- 影响文件：`src/server.hpp`

### ADR-055 接受 ISC 配额，保持 36 路同等

- 日期：2026-11-09（迭代 24）
- 用户决定：ISC 并发配额限制不再处理，保持 36 路同等取流。
- 决定：保留取消优先级、previewURL 10 分钟复用、1.2s 错峰；不再尝试
  突破 ISC 11 路并发。
- 直连 RTSP：本地 DecodePool 4×9=36、HighResLease 36，若 36 路均为
  直连 RTSP/RTMP，ISC 会话限制消失；但 36 路同时 4K 仍受网络带宽/
  VPU 解码能力限制，不能保证任意分辨率稳定。
- 影响文件：`src/server.hpp`, `src/isc.hpp`

### ADR-056 告警图标签固定贴框，预览才做多标签 slot 错位

- 日期：2026-11-09（迭代 25）
- 背景：`render_jpeg` 同时服务预览和告警图，预览的 `label_slot` 多标签
  错位被带进告警图，标签浮在红框上方。
- 决定：`alarm_render_` 为 true 时 `label_slot` 固定 0，标签画在框顶；
  只有实时预览继续向上错位。
- 验证：58427 新告警图标签贴在红框上边沿。

### ADR-057 ring 片段落盘失败时回退 decoder dump 生成告警视频

- 日期：2026-11-09（迭代 25）
- 背景：HEVC 通道 `packet ring clip` 返回成功但实际没有文件，
  `finalize_video` 报 `dump file missing`，video_path 为空；只有 6488
  （H.264/本地）有视频。
- 决定：`clip_recorder` 在 `request_clip` 后校验 out 文件存在且 >1KB，
  不满足返回 -1；容器有 `AIDETECT_NO_DUMP=1`，因此 `save_alarm` 改走
  外部 video service `dump_in_worker` 回退。
- 验证：58427 新告警 15:00/15:01、三亚 f079e823 15:21:19 的
  `video_path` 均为 True，三亚文件 543KB。
- 影响文件：`src/task.hpp`

### ADR-058 接入 threshold_for_people=0.85 与 enable_people_deep_mode

- 日期：2026-11-09（迭代 25）
- 背景：生产任务 UserData 有 `threshold_for_people=0.85`、
  `enable_people_deep_mode=true`；206.25 people base 固定 0.3，V3/vest
  误检分布与生产不同。
- 决定：V3/vest/boat 的算法配置新增两项；`parse_task_config` 解析为
  `ModelConfig.people_conf/people_deep`；Task 构造 people base 时取最大
  `people_conf` 作为 base conf。
- 结果：日志 `people base conf=0.850000 deep=1`；V3 所有任务
  `no_helmet_det_threshold` 对齐 0.7、`keep_no_sec=5`。
- 限制：`enable_people_deep_mode` 只解析/记录，people 模型输入尺寸固定，
  未真正放大分辨率。
- 影响文件：`src/common.hpp`, `src/task.hpp`, 206.25 `tb_algo_config`

### ADR-059 pending 期间新告警先 finalize 旧片段，不再丢视频

- 日期：2026-11-09（迭代 25）
- 背景：`save_alarm` 在 `pending_.active` 时直接返回，导致上一个片段
  未完成期间的新告警 `video=""`。
- 决定：先 `finalize_video(true)` 收尾旧片段，再继续新告警的视频生成。
- 验证：三亚 15:28:30 连续触发的新告警 `video_path=True`。
- 影响文件：`src/task.hpp`

### ADR-060 看门狗无帧阈值 15s→45s，避免杀告警 packet ring

- 日期：2026-11-09（迭代 25）
- 背景：三亚 15:28:30 告警片段还在写，15:28:45 看门狗因 15s 无帧
  重启网关，15:28:51 新告警 clip timeout（rc=134），视频为空。
- 决定：无帧阈值改为 45s，最少重启间隔 60s；给 packet ring 留出
  告警 pre/post 窗口。真正死流仍会重连。
- 影响文件：`src/task.hpp`

### ADR-061 通道重名由前端自动改 `_2`，避免后端 500

- 日期：2026-11-10（迭代 26）
- 背景：`AddChannel` 对重复通道名称抛未处理异常，HTTP 500，前端只显示
  “服务器错误，请重试”。
- 决定：`TableModal.vue` 保存前拉通道列表，重名自动改成 `名称_2` 并提示；
  后端接口未改（当前工作区无 API 源码）。
- 影响文件：`web/src/views/bi/channel-management/components/TableModal.vue`

### ADR-062 预览 dets 保留 5s；标签同行贴框且不显示置信度

- 日期：2026-11-10（迭代 26）
- 背景：推理繁忙时 `dets_` 超过 800ms 即清空，预览红框消失约 3s 后
  又回来；标签还有时带置信度、且多标签向上堆叠离框越来越远。
- 决定：`dets_` 有效期改为 5000ms，期间按速度外推；`render_jpeg`
  不再拼 score；多标签同一行横向排，超出画面宽度才向上换行。
- 验证：09:30:53 预览标签无置信度、贴框，红框不再空窗。
- 影响文件：`src/task.hpp`

### ADR-063 标签垂直堆叠；删除中心距离兜底，第二目标重新 5s 倒数

- 日期：2026-11-10（迭代 27）
- 背景：横向标签不符合生产；已有红框时新目标靠近它会被中心距离匹配，
  继承 confirmed，直接变红，跳过 5s 蓝框倒数。
- 决定：标签第一块底边贴框顶、其余垂直向上；目标匹配只保留
  IoU>0.15，删除中心距离兜底；6488 持续时长恢复 5s。
- 验证：09:52:57 预览“未穿救生衣/未穿反光衣”垂直贴框；新目标需重建
  TargetState，重新 5s 倒数。
- 影响文件：`src/task.hpp`

### ADR-064 预览编码改 worker + latest-frame，不做 FIFO

- 日期：2026-11-10（迭代 28）
- 背景：9 路 tile 在解码线程里同步 `bmcv.imencode`，JPU 互斥串行导致解码
  等待，SAIL 解码器持续交付旧包，合流时间流速越来越慢。
- 决定：每 Task 一个 preview worker；解码线程只在 worker 空闲时拷贝当前帧，
  worker 完成即丢弃过期帧；不建预览队列，保证合流永远是最新内容。
- 代价：JPU 繁忙时单通道可能低于 10fps（丢帧而不是积压）；预览不再与
  解码严格一一对应；告警视频链路不受影响。
- 验证：64s 窗口内 tile OSD 也走 64s；all_1 600 帧/64.1s≈9.36fps。
- 影响文件：`src/task.hpp`

### ADR-065 合流槽位按首空顺序分配，停止只留空

- 日期：2026-11-10（迭代 28）
- 背景：hash 散列把任务打散到 4 组，停止后槽位空洞位置不可预期；生产是
  先启动先占前面的格子，停止只把该格变“任务未配置”，其它格不动。
- 决定：`assign_slot` 从 group0.slot0 开始找第一个空槽；`stop` 只
  `Aggregator::clear(group,slot)` 并释放该槽，不搬动其它任务；新任务填回
  第一个空槽。`VideoRoute=36` 让后端返回 4 个合流通道，前端兜底补 `all_4`。
- 代价：进程重启后任务会按启动顺序重新排布；客户端必须以 taskId 订阅，
  不能把 slot 当持久标识。
- 验证：35 task 时 group0/1/2 各 9 格、group3 0..7；停 group0 slot8 只有
  右下变未配置，重启回 slot8。
- 影响文件：`src/server.hpp`、`web/src/views/bi/current-preview/Index.vue`

### ADR-066 告警上报 `max(task, algo)` 硬门控 + next_report

- 日期：2026-11-10（迭代 28）
- 背景：任务级 3 分钟与算法级 86400s 并存时，旧门控在部分算法上仍按
  3 分钟重复上传。
- 决定：`report_gap=max(task_gap, algo_gap)`；正数 algo_gap 对所有目标生
  效，显式 0 保持“每目标一次 + task floor”；每次上报写 `next_report_ms`，
  下次只有 `now >= next_report_ms` 才允许。日志打印 gap 和剩余时间。
- 代价：门控只在进程内保存，容器重启后首次会放行一次；当前接受并记录。
- 验证：`alarm gate open ... gap_ms=86400000`；12:39:30 后 6488 同算法
  到 12:45+ 无重复。
- 影响文件：`src/task.hpp`、`src/common.hpp`

### ADR-067 检测框绑定推理帧时间，推理队列 latest-only

- 日期：2026-11-10（迭代 30）
- 背景：合流画面出现“框不跟人”。`dets_ms_` 原来记推理完成时间，而框属于
  更早的推理帧；同时推理 FIFO 保留 2 帧，推理慢时处理旧帧，框滞后更明显。
- 决定：`InferJob{BMImage, frame_ts}` 把采集时间带入推理；`dets_ms_ =
  frame_ts`；推理队列只保留最新一帧；预览按 `now - frame_ts` 外推，上限
  1.5s（超过 3s 清空）。生产 `FramePackage::setBoxes/getBoxes` 按帧号存框、
  `board::track::get_iou_tracker` 也印证框要与帧绑定。
- 代价：推理忙时丢中间帧，检测频率可能下降；外推是线性近似，急转向仍会
  有少量偏差（生产用 IoU tracker 进一步处理）。
- 验证：`preview_merge_box_sync_20261110.jpg` 办公室画面框落在人身上；
  单通道/告警图同步。
- 影响文件：`src/task.hpp`

### ADR-068 配置区域取原图；单/合流/告警图绘 ROI 绿线

- 日期：2026-11-10（迭代 30）
- 背景：配置区域取到带检测框/标签/任务条的 `latest_jpeg_`；生产配置页是
  干净原图，且三类预览/告警图都画区域线。
- 决定：新增 `area_jpeg_`，`force_area_` 时用空 dets、无任务条、无 ROI
  渲染原图；`taskArea` 归一化多边形去重后存 `roi_polygons_`，用
  `bmcv.polylines`/`cv::polylines` 绘绿色闭合线（单/合流/告警图），
  配置原图不画。
- 代价：每次配置页请求多一次 VPP+JPU 原图渲染（低频，可接受）；ROI 在
  任务构造时解析，改区域由 10s 配置轮询的 ROI 签名变化触发重启。
- 验证：`preview_area_raw_20261110.jpg` 无框；`preview_single_roi`/
  `merge_roi`/`alarm_roi` 均见 6488 绿色 ROI；14K 保存后
  `preview_14k_roi_20261110.jpg` 出现绿色多边形。
- 影响文件：`src/task.hpp`、`src/server.hpp`

### ADR-069 无合流槽位时 AI 返回 409，前端 36 路预检

- 日期：2026-11-10（迭代 30）
- 背景：AI 无槽位时仍返回 HTTP 200 `{"status":"error"}`，.NET
  `StartTaskAsync` 只看非空响应就 Success，DB 置 Running；第 37 个任务
  点配置区域才报“服务器错误”。
- 决定：AI `/task/start` 失败返回 HTTP 409；前端启动前统计 status=1
  任务，>=36 直接提示并不发 PATCH；后端仍保留最终门控。
- 代价：前端多一次任务列表请求；若 DB 状态与 AI 实际运行不一致，可能
  多拦一次（需先停止/修复异常任务）。
- 验证：AI 直接启动第 37 条 → `409 {"msg":"没有可用的合流槽位"}`；
  后端 PATCH 后 DB 仍 status=2；Web 只弹“合流槽位已满…”，PATCH=0。
- 影响文件：`src/server.hpp`、`web/src/views/bi/task-management/Index.vue`

### ADR-070 保存后直连 AI 触发热更新，2s 轮询兜底

- 日期：2026-11-10（迭代 31）
- 背景：`main.cpp` 只在启动时调用一次 `reconcile_from_backend()`，所谓
  “每 10s 检查配置”实际不会再次执行；签名也不含 ROI 与
  `threshold_for_people` 等参数，导致 Web UI 改 ROI/移除反光衣/调阈值后
  运行中的 Task 仍用旧配置，预览继续出旧标签。
- 生产证据（只读）：`handleRemoteMessage` 解析保存消息后调用
  `onTaskArrived`，再走 `TaskChannel::archiveUpdated` →
  `TaskInstance::taskArchiveApply`；没有构造新 TaskChannel/TaskInstance，
  app.log 17:26:02 仅 `archiveUpdated` + `HandleTaskChanged`，无
  `Task Building`。生产是保存请求直接触发，不是轮询。
- 决定：新增 `POST /task/reload_config`（JWT+CORS）；前端任务/ROI 保存
  成功后直连 9000 触发；`TaskManager` 拉新配置后调用 `Task::update_config`，
  推理线程帧间重建 `models_`/`roi_polygons_`，不释放槽位；2s 轮询保留为
  兜底，仅源地址/任务名变化才 stop/start。
- 代价：模型重建会清空该任务当前检测状态/告警目标；直连失败时最多等
  2s 轮询；2s 轮询对 36 个 task 有周期 HTTP 请求。
- 验证：Playwright 在 14K ROI 页面点保存，请求
  `9000/task/reload_config`；16:27:49 日志
  `direct hot update: 6488` + `hot config applied models=3 rois=1`，
  无 `task started`，响应 `{"status":"ok"}`；槽位不变，预览更新。
- 影响文件：`src/main.cpp`、`src/server.hpp`、`src/task.hpp`、
  `web/src/services/aiTask.ts`、`web/src/views/bi/task-management/AddOrEdit.vue`、
  `web/src/views/bi/task-management/Config.vue`

### ADR-071 所有算法/告警统一按框中心过滤 ROI

- 日期：2026-11-10（迭代 32）
- 背景：`filter_roi` 原来只作用于基础人形检测；V3/vest/boat/behavior 从
  `base` 人形框裁剪推理后没有再过滤，`update_alarm` 和最终 `dets_` 也没有
  ROI 检查，导致绿色区域外的目标仍画框、打标签、告警。
- 生产证据（只读）：`SystemAlarmFilter::BoxInRoiRegion`、
  `isBoxCenterInRegions`、`isBoxCornerPointInRegions`、
  `centerInRoiRegion`，说明生产按框中心/角点判断是否在 TaskRegion 内。
- 决定：统一 `filter_roi_polys`（点在多边形内，取框中心）；算法自己的
  `taskArea` 优先，为空回退任务级 ROI；`update_alarm` 入口过滤，
  `detect()` 写 `dets_` 前再兜底过滤，保证框/标签/告警三者一致。
- 代价：中心点在 ROI 外、但框部分压在 ROI 内的目标会被过滤；与生产
  `isBoxCenterInRegions` 的取舍一致。
- 验证：7c 低阈值下 ROI 外目标无框/无标签；6488 ROI 内目标仍保留；
  测试后已恢复两任务人员阈值 0.9。
- 影响文件：`src/task.hpp`

### ADR-072 仅曾出帧任务 2min 无帧时逐个重启，避免 ISC 会话风暴

- 日期：2026-11-11（迭代 33）
- 背景：gateway 被 watchdog 杀掉后，`Decoder::read()` 仍可能永久阻塞，
  Task 显示 running 但无帧；手动 stop/start 才能恢复。最初按 75s 批量
  重启，导致 ISC previewURL 会话风暴，反而有 23 路无帧。
- 生产证据（只读）：`MediaChannel::mediaReconnect()`、
  `MediaChannel/DecodeInstance/TaskChannel/TaskInstance::healthy()`、
  `TaskInstance::checkRunCondition`，以及 “Try reconnect media”
  “Automatically attempting to reconnect”；生产是按 media channel
  健康状态重连，并做节流。
- 决定：`TaskManager` 只接管 `everFrame=true` 且 2 分钟无帧的任务；
  一次只重启一个，间隔 30s，单任务 10 分钟退避。从未出帧的任务多为
  ISC `missing data.url`/源离线，不做任务重启，避免抢占健康通道会话。
- 代价：曾出帧但 decoder 永久阻塞的通道最多 2 分钟才恢复；不是秒级。
- 验证：5 路重点 ISC 通道全部恢复（age 2~546ms）；09:18 supervisor
  逐个重启长期无帧任务；8 路从未出帧的其它 ISC 通道日志为
  `ISC response missing data.url`，与用户列出的 5 路无关。
- 影响文件：`src/server.hpp`、`src/task.hpp`、`src/isc.hpp`、`src/main.cpp`

### ADR-073 通道/任务状态改用 AI 实时帧健康，不信任后端在线状态

- 日期：2026-11-11（迭代 34）
- 背景：通道页“在线”和任务页“运行中”来自后端配置状态；视频卡住/无帧
  时仍显示正常，无法看出 `Input/output error`/`Camera not found`，与生产
  通道页的“正常 + 分辨率/错误”不一致。
- 决定：`/task/list` 返回 `taskName/channelAddress/resolution/health/
  lastError`；前端通道页按 `channelAddress` 映射运行任务，任务页按
  `taskId` 映射；健康状态由 AI 帧时间判定（ok/connecting/stalled/error），
  并把长 stderr 归一为生产同款短状态。
- 代价：页面每 3~5s 需要直连 9000 拉 `/task/list`；AI 不可达时退化为
  “启动中/未接入”，不会误报“运行中”。
- 验证：Playwright 截图 `preview_ui_channel_health_20261111.png` 显示
  `正常 2560x1440`/`正常 1280x720`/`正常 704x576`；
  `preview_ui_task_health_20261111.png` 显示 `Input/output error`/
  `Camera not found`。
- 影响文件：`src/task.hpp`、`web/src/services/aiTask.ts`、
  `web/src/views/bi/channel-management/Index.vue`、
  `web/src/views/bi/task-management/Index.vue`

### ADR-074 无任务通道用按需 ffmpeg 探测，不重构常驻 MediaChannel

- 日期：2026-11-11（迭代 35）
- 背景：生产通道管理在无任务通道也显示状态/分辨率；生产代码有独立
  `mediaChannels`、`MediaChannel`、`MediaInstance`、`DecodeInstance` 和
  `storage::updateVideoStatus`，而 `TaskChannel` 只负责检测任务。我们
  当前只有 Task 才启动 gateway/decoder，无任务通道显示“未接入”。
- 选项对比：
  - 全量重构：为 39 路建立常驻 MediaChannel/decoder。状态最接近生产，
    但额外占用 39 路 ISC 会话/网络，并可能占用 VPU；当前 36 路 AI 已
    接近上限，容易引发 ISC 会话风暴。
  - 按需探测（采用）：对当前页无任务的在线通道调用
    `POST /channel/probe`，`ffmpeg -c copy` 只读流头 6s，解析分辨率，
    60s 缓存、2 并发、不进 BPU；有任务通道继续用 Task 的真实状态。
- 决定：暂不重构任务/媒体管线；当前共用 Task 内 gateway/decoder，没有
  重复取流，按需探测以极小资源补齐状态/分辨率。只有未来要求所有未配置
  通道持续实时预览时，再做共享 MediaChannel 重构。
- 代价：探测最长 6s，页面首次打开有“正在探测”；ISC 探测会短暂占用
  一个预览会话；每 30s 重新探测当前页。
- 验证：茶水间（无任务直连）`正常 2560x1440`；五公司-冲洗区1（无任务
  ISC）`Input/output error`；截图 `preview_ui_channel_probe_20261111.png`。
- 影响文件：`src/server.hpp`、`web/src/services/aiTask.ts`、
  `web/src/views/bi/channel-management/Index.vue`

### ADR-075 ISC Camera not found 状态直显；UDP 缓冲 8MB 防 4K 花屏

- 日期：2026-11-12（迭代 36）
- 背景：钢筋厂2/3/4 长期显示“已断开 6705s”，单通道 4K 预览底部彩色撕裂。
- 证据：ISC previewURLs 对 `b7cc9d...` 返回
  `Camera not found. cameraIndexCode not found`；生产 app.log 同样用该
  cameraIndexCode 每 5s 重试，说明是 ISC 源/编码问题，不是本地重连。
  4K 花屏是本地 gateway UDP 接收缓冲 1MB 不足导致丢包。
- 决定：Task 状态优先显示 `Camera not found`/`Input/output error`，
  不再用“已断开 Ns”掩盖根因；gateway UDP 接收缓冲 8MB +
  `overrun_nonfatal=1`；不尝试用重启修复不存在的相机。
- 代价：花屏只能降低概率，源端丢包/编码损坏仍可能发生；Camera not found
  需要用户更换正确 cameraIndexCode/直连 URL。
- 验证：group3 三块黑屏显示 Camera not found；6488 复抓无底部撕裂。
- 影响文件：`src/task.hpp`

### ADR-076 预览框按帧时间快照对齐；MP4 文件源循环且不上报告警

- 日期：2026-11-12（迭代 37）
- 背景：预览只用最新检测框，推理提前完成时会拿未来帧框套到旧预览帧，
  看起来框跳/滞后；同时需要支持本地 MP4 循环作为任务源。
- 生产证据（只读）：`FramePackage::setBoxes/getBoxes`、
  `board::track::get_iou_tracker`、`TrackBoxesByHandler`，框与帧绑定。
- 决定：`dets_history_` 保存最近 20 个 `(frame_ts, boxes)`，预览选
  `ts <= now` 的最新快照，再用 `vx/vy` 外推；MP4 通道上传后保存到
  `data_root/media`，Task 用 `-stream_loop -1 -re`，走同一条 gateway/
  decoder/检测/预览链路；`file_source_` 下跳过 `save_alarm` 和 alarm ring。
- 代价：框仍以检测频率更新，只做帧时间对齐+速度外推，不引入逐帧光流；
  MP4 首帧/循环点可能有极短停顿。
- 验证：H264 640x360 MP4 循环，`health=ok`、`resolution=640x360`，
  `tb_alarm` 记录 0；测试通道/任务已清理；前端 MP4 上传栏截图。
- 影响文件：`src/task.hpp`、`src/server.hpp`、`web/src/services/aiTask.ts`、
  `web/src/views/bi/channel-management/components/TableModal.vue`

### ADR-077 预览框逐帧 LK 光流；确认目标保留 5s→1s 消除 ROI 残框

- 日期：2026-11-12（迭代 38）
- 背景：检测频率低于预览帧率，框在检测间隔内不动；人离开 ROI 后最后一个
  边缘框/标签保留约 5s。
- 决定：预览线程对每个检测框在 640 宽灰度图上用
  `calcOpticalFlowPyrLK`（4×4 点阵、中值位移）逐帧移动；新检测框重置
  跟踪点。`rt.active` 确认目标保留 5s→1s。
- 代价：预览线程增加一次灰度转换+光流（仅观看的通道）；快速变向时
  光流可能跟不上，检测框仍由 AI 推理频率纠正。
- 验证：6488 单通道抓图框/人物/ROI 正常；无花屏；36 路检测主循环未受影响。
- 影响文件：`src/task.hpp`、`CMakeLists.txt`（opencv_video）
### ADR-078 预览框按检测帧绑定，不再用“最新检测 + 外推”；取消 1s 边缘框缓存

- 日期：2026-11-12（迭代 39）
- 背景：ADR-076/077 仍把“最新检测框”套到当前预览帧，再靠速度外推和
  640 宽 LK 跟帧；检测约 1s 一次、推理有延迟，框会慢半拍并向右/向上
  漂移；人出 ROI 后 `rt.active` 的 1s TTL 让边缘框继续停留。生产盒子
  用 `FramePackage::setBoxes(frameId, boxes)` / `getBoxes(frameId)`
  把框与检测帧绑定，并由 `IoUTracker` 维持目标身份。
- 决定：
  - `PreviewTrack` 保存 `(ts, box)` 历史；新检测到来时用 `dets_ts` 找
    轨迹在那一帧的姿态，只把“检测框 − 该帧姿态”的增量应用到当前姿态；
  - 帧间用 LK（960 宽、VPU 预缩放）推进，LK 失败时用内框
    `matchTemplate` 兜底；
  - 属性算法漏检时用全帧人员框把标签重锚到人员框上（不再用旧位置）；
  - 框中心离开 ROI 立即删除；新检测快照无匹配且无人员锚点的轨迹删除；
  - 删除 `rt.active` 1s 缓存，不使用“保留最后边缘框”的兜底。
- 代价：属性算法漏检时标签可能闪现/短暂消失；人员框本身偏大/偏移时，
  框会跟着人形框偏；检测仍约 1s 一次，极限快速变向仍可能有一帧误差。
- 验证：见 `docs/PROGRESS.md` 迭代 39；生产逆向证据见
  `docs/assets/prod_box_frame_binding_20261112.txt`；回放图
  `docs/assets/preview_track_follow_20261112.jpg`、
  `preview_track_two_people_20261112.jpg`、
  `preview_track_edge_gone_20261112.jpg`；最终现场边缘前后帧
  `preview_track_edge_last_box_20261112.jpg` →
  `preview_track_edge_cleared_20261112.jpg`。
- 影响文件：`src/task.hpp`（`PreviewTrack`、`track_preview_boxes`、
  `maybe_preview`、`dets_persons_`、`DetSnapshot`）


### ADR-079 推理改 FIFO 公平闸门 + 有界并发 + 每任务需求上限，替代全局串行锁

- 日期：2026-11-12（迭代 40）
- 背景：ADR-013 的“共享模型串行推理”在 15 个任务并行时变成全局锁：实测单次
  推理 187ms 里 172ms 在等锁，TPU 真正计算约 15ms；同时排队 15 个请求，
  4K/5 算法的任务一轮检测 1.7s，预览因快照超过 1.5s 而完全不画框（需求 3）。
  生产盒子不是这个结构：`ImageTaskInstance::workLoop` +
  `onInferenceFinished` 异步回调、`ThreadSafeLazyQueue<FramePackage>` 只留最新帧、
  `FramePackage::algoSubmitted` + `TaskInstance::onAllAlgoSkipped` 明确“跟不上就整帧跳过”。
- 决定：
  - `ModelScheduler::infer` 去掉全局 `infer_mu_`，改 FIFO 票据闸门（严格到达顺序准入），
    并发数 `AIDETECT_INFER_CONCURRENCY`（默认 2）；每模型实例池
    `max(1, 并发/2)`，避免同模型任务挤在一个 engine 锁上。
  - 每任务检测节奏上限 `AIDETECT_DETECT_INTERVAL_MS`（默认 300ms，4K 源 ×1.5）；
    裁剪算法只处理 `AIDETECT_CROP_PERSONS`（默认 4）个最大人形框；
    `AIDETECT_ATTR_MODELS_PER_ROUND` 可把裁剪算法改轮转（默认全部）。
  - 这是生产 `onAllAlgoSkipped` 的等价物：用**需求上限**代替“把请求堆进全局队列”，
    保证任何一个任务都不会被别人的推理饿死。
- 代价：
  - 检测节奏从 10Hz 降到约 3.3Hz（4K 约 2.2Hz），框间完全依赖预览 LK 跟踪；
  - 画面里同时超过 4 个目标时，最小目标这一轮不做属性判定（基础人员框仍在）；
  - 并发=2 是实测保守值，调大不一定更快（bmcv/JPU 是共享硬件）。
- 验证：见 `docs/PROGRESS.md` 迭代 40、`docs/assets/infer_scheduler_measure_20261112.txt`
  与 `docs/assets/preview_test2_{starved,boxes,follow,follow2}_*.jpg`；
  生产证据 `docs/assets/prod_infer_scheduler_syms_20261112.txt`。
- 影响文件：`src/model.hpp`（`enter_queue`/`leave_queue`、profile 计数）、
  `src/task.hpp`（检测节奏、裁剪人数、轨迹聚类、瓦片令牌桶）、`src/common.hpp`
  （`profiling()` 开关）。
- 关系：取代 ADR-013 中“串行推理”的部分；ADR-067 的 latest-only 推理队列保留。

### ADR-080 每个算法标签现渲染底板；告警目标 TTL 2s；预览轨迹按 label 关联

- 日期：2026-11-12（迭代 41）
- 背景：需求 2「检测标签乱飞、检测标签无字（应该是抽烟行为）」的实测根因不是
  绘制顺序，而是三件事叠加：
  1. `/app/labels/label_*.png` 只有 6 个历史名字，而算法上报的
     `report_content` 是 `抽烟/打电话`、`人员聚集`、`人数监控`，没有底板；
  2. FreeType 兜底 badge 用了 `Point(4, bh-4)`，而 OpenCV FreeType2 的
     `putText` 以左上角为原点（`task_bar_mat` 早前已修过同一个坑），文字画到
     底板外 → 纯红条；
  3. 快速预览路径 `render_preview_fast` 只贴底板，没有底板就完全不画标签。
  另外行为模型每轮在 吸烟/打电话/玩手机 之间跳类，`update_alarm` 1s 没命中就删目标、
  预览轨迹又要求 class_id 相同才匹配，导致抽烟目标永远到不了 5s 持续时长。
- 决定：
  - `Task::ensure_label_plate(text)` 在任务启动和热更新时，为本任务所有算法的
    `report_content` 用 FreeType 现渲染「红底白字」底板（左上角原点 `(6,3)`），
    放进 `label_plates_`；单通道/合流/告警图共用。缺底板时兜底 badge 原点改 `(4,2)`。
  - 告警目标存活 TTL：1s → `AIDETECT_TARGET_TTL_MS`（默认 2000ms），容忍间歇性
    分类器；预览幽灵框仍由跟踪器 600ms 人形锚点宽限控制，不受该 TTL 影响。
  - 预览轨迹关联只比 `label`，不比 `class_id`（行为模型 class 会跳）。
  - 同一目标多算法命中，聚类后只保留一种状态：有 confirmed 只画红色标签，
    否则只画一个蓝色倒计时。
- 代价：目标重现在 2s 内会继承 confirmed 状态（红色），不再重新走 3~5s 倒计时；
  标签底板是任务级缓存，算法热更新新增标签时才补渲染。
- 验证：`docs/PROGRESS.md` 迭代 41；图
  `docs/assets/preview_test2_smoking_label_20261112.jpg`、
  `docs/assets/preview_test2_pending_countdown_20261112.jpg`；
  日志 `label plate rendered: 抽烟/打电话`、`label plates=8`。
- 影响文件：`src/task.hpp`（`ensure_label_plate`、`label_draws` badge、
  `target_ttl_ms_`、`track_preview_boxes` 关联、聚类输出状态）、`src/common.hpp`
  （`jpeg_markers_ok`）、`src/server.hpp`（合流瓦片校验/保留上一帧）。

### ADR-081 标签底板“先画后量”；30+ 任务按容量上限处理，并发保持 2

- 日期：2026-11-13（迭代 42）
- 背景：
  1. `ensure_label_plate` 原来用 `getTextSize()` 估算底板尺寸，实测与真实字形不符
     （`抽烟/打电话` 底板 197x34，末字被裁），需要以实际绘制结果为准；
  2. 现场把 33 个任务全部开启后，测试_2 检测轮 199~836ms、预览 2.1fps。
     实测推理闸门 `wait_avg=0`、`peak_pending=5~9`，并发 2 与 4 结果一致，
     说明瓶颈是 33 路解码 + VPP/JPU + 预览跟踪 CPU，而不是推理准入。
- 决定：
  - 底板生成改为在固定红底画布上 `putText`，再用 `inRange+boundingRect` 取真实字形框，
    四周留 8/4 px 裁切；不再依赖 `getTextSize` 的估算值。
  - 推理并发默认保持 2（`AIDETECT_INFER_CONCURRENCY` 可调）；30+ 任务不再通过加并发
    解决，按容量上限处理，需要时减算法/减任务/换盒子。
- 代价：`getTextSize` 相关的旧假设作废；33 任务场景帧率仍低（约 2fps），
  属于硬件容量限制，不是软件缺陷。
- 验证：图 `docs/assets/preview_test2_label_full_text_20261113.jpg`（修复后）/
  `docs/assets/preview_test2_label_clipped_before_20261113.jpg`（修复前）；
  33 任务实测见 `docs/PROGRESS.md` 迭代 42 与 KNOWN-ISSUES KI-031。
- 影响文件：`src/task.hpp`（`ensure_label_plate`）、`docs/KNOWN-ISSUES.md`（KI-031）。

### ADR-082 标签按开关动态拼接、底板构建期预渲染；单通道预览 720p；并发默认 4

- 日期：2026-11-13（迭代 43）
- 背景：
  1. 标签之间有 6px 空行：行为模型把 1.10 倍扩边**裁剪框**当检测框上报，
     比其他算法的人形框高 6px，两段标签栈各自从不同 y 起算；
  2. 标签文案写死 `抽烟/打电话`，与实际开启的算法不符；
  3. 底板在任务启动时用 FreeType 现画，字体/字号虽有但每个任务都重复渲染，
     且生产是把底板和算法资源一起预置的；
  4. 生产实测（只读网页）：22 任务、合流 1920×1080 8.7~9.2fps、单通道 1280×720 4.9fps；
     我们 33 任务合流 3.0fps、单通道 2.5fps。cap=2 时推理 `wait_avg=13~19ms`，
     cap=4 时 `wait_avg=0`、测试_2 单轮 617→399ms。
- 决定：
  - 行为检测框改回人形框 `p`（扩边只用于模型输入裁剪），标签栈自然合拢；
  - `ModelRuntime::display_label` 按 `behavior_enable_smoking/calling/playing`
    拼标签（单词直接显示，多个用 `/` 连接）；
  - 新增 `tools/gen_label_plates.cpp`：构建期把全部标签渲染成
    `docker/labels/plate_*.png` + `labels.json`；运行时只读清单，缺标签才回退现画
    （并打 WARN 提示重新生成清单）；
  - 单通道预览上限 1920×1080 → **1280×720**（对齐生产，省 2.25× VPP/JPU）；
  - 推理并发默认 2 → **4**（`AIDETECT_INFER_CONCURRENCY` 可调）；并加
    `ModelScheduler::load()`，队列深度 > 2×cap 时任务按比例拉长检测间隔
    （最多 3×，即生产 `onAllAlgoSkipped` 的等价物）。
- 代价：
  - 单通道预览从 1080p 降到 720p（生产同款），细节略降；
  - 积压时检测节奏最多降到 1/3（33 任务下测试_2 约 0.7s 一轮）；
  - 生产合流 9fps 与我们 3fps 的差距**没有消除**，只是把推理排队去掉了。
- 验证：`docs/PROGRESS.md` 迭代 43；图
  `docs/assets/preview_test2_labels_flush_20261113.jpg`、
  `docs/assets/prod_preview_channels_20261113.png`、
  `docs/assets/prod_preview_single_20261113.png`、
  `docs/assets/labels_manifest_20261113.json`。
- 影响文件：`src/task.hpp`（行为框、display_label、预览 720p、自适应间隔、阶段计时）、
  `src/model.hpp`（默认并发 4、`load()`）、`tools/gen_label_plates.cpp`、
  `CMakeLists.txt`、`docker/labels/*`。

### ADR-083 每算法独立节奏 + 每预览帧只缩放一次（对齐生产 requireScaled）

- 日期：2026-11-13（迭代 44）
- 背景：cap=4 已把推理排队消掉，但 33 任务时合流仍 2.8fps。profile 显示一帧预览
  把 4K 源缩放了三次（跟踪 4K→960、单通道 4K→1280、瓦片 4K→640），
  `track_ms=109`、`render_ms=30~268`，全在抢同一套 VPP；同时每轮把所有裁剪
  算法都跑一遍（测试_2 单轮 103~617ms）。
- 决定：
  - `ModelRuntime::min_interval_ms/last_run_ms`：裁剪算法按各自间隔刷新
    （`AIDETECT_ALG_INTERVAL_MS` 默认 400ms，boat×1.25、behavior×1.5），
    基础人员模型仍每轮；跳过的算法靠预览跟踪的人形锚点维持标签
    （守护窗口 = max(600ms, 最大间隔×1.5)）。这是生产 `onAllAlgoSkipped`
    的等价物。
  - 预览改为**每帧只缩放一次**：`maybe_preview` 先把源帧缩到 `preview_target`
    （1280×720），跟踪、单通道渲染、合流瓦片共用；检测框在进入跟踪前统一换算到
    预览坐标系，渲染时 `sx=1`。对齐生产 `DecodeInstance::requireScaled`。
- 代价：
  - 裁剪算法刷新率降到 2~2.5Hz/算法（告警确认仍按 5s 持续，不受影响）；
  - 4K 源仍需一次 4K→720 的 VPP 缩放，33 任务时该路预览约 3.7fps；
  - 合流仍低于生产 9fps（我们 33 任务 vs 生产 22 任务）。
- 验证：`docs/PROGRESS.md` 迭代 44；
  `docs/assets/preview_test2_720p_20261113.jpg`、
  `preview_b062_720p_20261113.jpg`、`merge_all1_tiles_20261113.jpg`；
  实测合流 2.8→5.6~7.0fps、`render_ms` 30~268→20~67ms。
- 影响文件：`src/task.hpp`（`algorithm_interval_ms`、裁剪算法门控、`maybe_preview`
  缩放一次、坐标换算、`person_grace_ms_`）。

### ADR-084 检测裁剪改用缩放帧；性能对比必须在任务上量完成后测量

- 日期：2026-11-13（迭代 45）
- 背景：
  1. 33 任务时 4K 源每轮要做 1 次全帧缩放（人形检测）+ N 次人形裁剪（属性算法），
     每次裁剪都从 4K 原图取像素，VPP 压力大；
  2. 迭代 44 的“合流 5.6~7.0fps”是在容器重启后 30~60s 内测的——那时 33 个任务
     还没全部出图，读数虚高；稳定后同版本只有 3.0fps。**性能结论必须等任务上量完成。**
- 决定：
  - 当画面里有人可裁时，每轮先把源帧 `vpp_resize` 到 1280×720 一次（`det_src`），
    人形框按 `det_scale` 换算到该坐标系后从缩放帧裁剪；人形检测仍用原图，
    所以检测框坐标不变。无人可裁的任务不付这次缩放。
  - 性能对比统一口径：容器启动后 ≥3 分钟（33 任务全部 running）、连续测 3 次取范围；
    `count_ws.js` 单次 10s。
- 代价：有人可裁的 4K 任务每轮多一次 4K→720 缩放；实测合流 3.0→6.5~7.1fps、
  4K 单通道持平、2.5K 单通道略降（6.3~8.1 vs 8.2~8.5）。
- 验证：`docs/PROGRESS.md` 迭代 45；`docs/assets/preview_test2_scaled_crops_20261113.jpg`；
  生产侧同口径 22 任务合流 8.7~9.2fps。
- 影响文件：`src/task.hpp`（`det_scaled`/`det_src`/`det_scale`、`crop_norm`、
  四个裁剪点、`maybe_preview` 缩放一次）。

### ADR-085 ISC 预览走子码流；单通道预览上限 1920×1080

- 日期：2026-11-13（迭代 46）
- 背景：
  1. ISC 任务全部 connecting 无画面。排查确认 `isc.hpp` 未改动（三个快照 md5 相同），
     失败在解码环节：ISC 主码流是 H.265，`-c copy` 进 MPEG-TS 后本机解码链路
     `no first frame`；生产预览页看到的 25K 是 704×576、预制场 1280×720，
     即生产预览用的是**子码流**。
  2. 迭代 44/45 把单通道预览上限降到 1280×720，与“≤1080p 保持原分辨率、
     >1080p 缩到 1080p”的规格不符（生产样例 720p 是因为那一路源就是 720p）。
- 决定：
  - ISC 候选顺序：`(proto,0) → (proto,1) → (另一协议,0) → (另一协议,1)`，
    子码流优先；直连 RTSP 相机行为不变。
  - `preview_target` 上限恢复 1920×1080（`AIDETECT_PREVIEW_*` 环境变量仍可覆盖）。
- 代价：1080p 预览的缩放+JPEG 编码成本约为 720p 的 2 倍——29 路有图时
  合流 2.8~3.0fps（720p 上限时为 6.5~7.1fps）；2.5K/ISC 单通道 6.2~8.3fps。
  这是规格与帧率的取舍，按规格执行。
- 验证：`docs/PROGRESS.md` 迭代 46；`docs/assets/preview_test2_1080p_20261113.jpg`；
  ISC 11 路→7 路恢复出图，整机 28 路 ok。
- 影响文件：`src/task.hpp`（`start_isc_gateway` 候选顺序、`preview_target`）。
### ADR-086 ISC 按通道 streamType 取流（不自适应）+ HEVC Annex-B 直通

- 日期：2026-11-13（迭代 47）
- 背景与取证（生产只读）：
  - `libEdgeSystem.so` 的 `ISCStreamFactory::GetMediaUrl` 用 `"streamType": %d` 调
    `/artemis/api/video/v1/cameras/previewURLs`，URL 模板里 streamType 是参数；
  - 生产 `table_media.MediaUrl` 逐路写死 streamType（25K=1、预制场=0、八所_预制区=1），
    说明生产**没有**主/子码流自适应；
  - 生产预览尺寸 = 码流原始尺寸（704×576/352×288/1280×720），二进制中只做
    1920×1080/1920×1088/1280×720 的白名单判断，没有 >1080p 降档分支；
  - 每通道一个 `DecodeInstance`，检测用解码原帧，预览用 `requireScaled` 缩放帧。
- 决定：
  - ISC 候选顺序 = 配置 streamType 优先，另一 streamType 仅兜底；协议同生产（配置优先）；
  - gateway 首次连接从日志识别编码，HEVC 时加 `-bsf:v hevc_mp4toannexb`（位置：`-i` 之后、输出之前），
    识别结果缓存到任务，重连不再探测；
  - 预览 `preview_target` = min(源, 1920×1080)，不放大。
- 结果：25K 主码流 704×576 与生产一致；29/32 任务 ok（凤凰咀两路为 ISC 500）。
- 影响文件：`src/task.hpp`（`start_gateway` bsf、`start_isc_gateway` 候选顺序、`upstream_hevc_`）。

### ADR-087 预览按源尺寸编码（取消 1080p 上限）

- 日期：2026-11-13（迭代 48）
- 背景：用户在生产新加一条 2560×1440 通道；只读测量生产预览 = 2560×1440 @ 5.00fps，
  未缩到 1080p。反编译 `JpegEncoderInstance::onImagePoped` 确认只调用
  `board::create_jpeg_encode(w,h,q)` 与 `board::frameToJpegByCpu(frame,q)`，无缩放步骤；
  质量按 `cmp #2/#1 → csel 70/40` 选择。
- 决定：`preview_target()` 返回源尺寸，不再按 1920×1080 上限；
  `AIDETECT_PREVIEW_WIDTH/HEIGHT` 仍可显式指定上限（4K 压测机用）。
- 代价：4K 片源按原尺寸编码更贵（33 任务、12 路 4K 时测试_2 1.6fps、合流 2.0fps）；
  真实相机 ≤2560×1440，不受影响。
- 影响文件：`src/task.hpp`（`preview_target`）。

### ADR-088 预览默认 1080p 上限（房规优先于生产原尺寸）

- 日期：2026-11-13（迭代 49）
- 背景：迭代 48 实测生产预览按源尺寸出图（2560×1440 通道 5fps 原样输出）。
  用户决定采用房规：≤1080p 不缩放、>1080p 等比缩到 1080p。
- 决定：`preview_target()` 默认按房规；`AIDETECT_PREVIEW_WIDTH/HEIGHT` 覆盖。
- 量化（同机同批 30 任务 A/B）：4K 单帧 JPEG 2.50MB→0.79MB；渲染 160~288ms→39~215ms；
  CPU/内存无变化；4K 单通道 2.0→2.4fps。省的是预览编码/带宽/JPU，不是整机算力。
- 影响：单通道预览清晰度上限 1080p；检测、告警图片仍用解码帧（告警图片尺寸随该规则）。

### ADR-089 预览缩放：整数倍用 VPP，非整数倍用 CPU cv::resize

- 日期：2026-11-13（迭代 50）
- 背景：2560×1440 相机预览花屏（底部彩色噪声、瓦片几乎全花）。对照实验证明
  `bmcv.vpp_resize` 只对整数倍缩小正确：×0.5 正常，×0.75 花屏；预览跟踪的 ×0.375 同样被污染。
- 决定：`maybe_preview` 仅在 `w%tw==0 && h%th==0` 时走 VPP；否则保留源帧，
  由 `render_jpeg`/`render_preview_fast` 的 `cv::resize` 完成缩放。跟踪缩放改为减半到 ≤1280。
- 代价：非整数倍通道多一次 CPU 缩放（实测反而更快：合流 2.9→4.9fps）。
- 影响文件：`src/task.hpp`（`maybe_preview`、`track_preview_boxes`）。

### ADR-090 预览只按整数倍 VPP 缩放（省 VPP/JPU），CPU 缩放仅兜底

- 日期：2026-11-13（迭代 51）
- 背景：用户要求不用 CPU 缩放，并担心 VPP 资源。
- 决定：`preview_target()` 取最小整数 k 使两维整除且 ≤1920×1080（2560×1440→1280×720、
  3840×2160→1920×1080、4096×2160→1024×540、3200×1800→1600×900）；
  `maybe_preview` 因目标是源的整数分之一，恒走 VPP；CPU `cv::resize` 仅在
  `AIDETECT_PREVIEW_WIDTH/HEIGHT` 强制非整数尺寸时兜底。
- 关键结论：**“不缩放”不比“整数倍缩放”省资源**——不缩放仍要做 VPP 格式转换 + JPU 整帧编码，
  只是像素更多；整数倍缩放后这两步都在更小的图上做，省 VPP/JPU。
- 实测：4K 单帧 render 160~288ms→42~79ms；合流 3.4→7.0~7.3fps；2.5K 单通道 6.7→8.9fps；
  CPU/TPU 不变；内存 1527→1473MB。
- 影响文件：`src/task.hpp`（`preview_target`）。

### ADR-091 资源看门狗：BM 缓冲/RSS 超限自重启进程

- 日期：2026-11-13（迭代 52）
- 背景：32 路运行约 40 分钟后 19 路黑屏，dmabuf 925（正常 610~660），重启任务无效、
  重启进程立即恢复 —— BM(ion) 缓冲池耗尽，判断为 ISC 重连风暴 + 长时间预览叠加。
- 决定：`main.cpp` 起一个看门狗线程，每 30s 统计 dmabuf 句柄数与 VmRSS，
  超过阈值（默认 1500 / 2600MB，`AIDETECT_WATCHDOG_DMABUF`、`AIDETECT_WATCHDOG_RSS_MB` 可调）
  时告警并 `_exit(0)`，依赖 docker `--restart unless-stopped` 自动拉起。
- 代价：极端情况下会主动重启一次（约 40s 中断），换取不会长时间黑屏。
- 待办：定位 BM 缓冲泄漏点、给 ISC 重连限速。

### ADR-092 看门狗阈值收紧 + ISC 解码失败时轮换候选

- 日期：2026-11-14（迭代 53）
- 背景：连续运行 15h 后 dmabuf 1359、10 路 ISC 全部无画面；先前的 1500/2600MB 阈值高于实际故障点。
- 决定：
  1. 看门狗触发条件改为 dmabuf>1000 或 RSS>2000MB（可配），稳态 610~660；
  2. `start_isc_gateway` 支持候选轮换：解码器打开编码失败时 `++isc_rot_` 并 stop_gateway，
     下一轮从下一个候选开始，避免在同一条打不开的流上无限重试。
- 影响文件：`src/main.cpp`（阈值）、`src/task.hpp`（`isc_rot_`、候选旋转、失败处理）。

### ADR-093 失败重连按退避重试，抑制 BM 缓冲增长

- 日期：2026-11-14（迭代 54）
- 背景：生产 `app` 连续 39.5h 不重启、dmabuf 恒 133（池化复用，不累积）；
  我们稳态 610~660 且长时间运行会涨到 1359，拆解发现增长来自连不上的 ISC 相机的高频重连
  （每 10 分钟 28 次候选，每次失败泄漏少量 BM 缓冲）。
- 决定：解码器打开编码失败时 `++open_fail_count_` 并按 `open_backoff_ms()` 退避后再试；
  ISC 候选轮换保留。
- 效果：dmabuf 2.5 分钟内稳定 604~618 不增长；候选重试量降到 18 次/3min。
- 下一步：把预览/裁剪的 `vpp_resize` 改为每任务固定缓冲复用（对齐生产的池化做法）。

### ADR-094 推理输入与预览帧改为每任务池化复用

- 日期：2026-11-14（迭代 55）
- 背景：生产靠池化帧做到 39.5h 不重启、dmabuf 恒 133；我们每帧新建 BMImage，15h 涨到 1359。
- 决定：新增 `pooled_frame()` 按 (格式,宽,高) 缓存推理输入（u8 + float32），
  预览帧改为每任务一个 `preview_img_`，用 sail 的 dst 版 `vpp_resize` /
  `vpp_crop_and_resize_padding` 直接写入；工作线程用借用指针，不再转移所有权。
- 效果：dmabuf 稳定 700~730（不增长），RSS 1.0GB（原 1.9GB），检测/预览画面正确。
- 未完成：跟踪中间图与合流瓦片未池化；RSS 仍有 ~5MB/min 慢涨待查。

### ADR-095 跟踪中间图/合流瓦片也池化，热路径零按帧分配

- 日期：2026-11-14（迭代 56）
- 决定：`track_preview_boxes` 接收调用方提供的 scratch（`track_img_`），
  `render_tile_fast` 接收 handle 并使用 `tile_img_`；配合迭代 55 的推理/预览池化，
  热路径不再每帧分配 BMImage。
- 实测：dmabuf 713~744 持平、dmabuf 总大小恒 21.5MB、RSS 855MB（原 1.9GB）。
- 遗留：RSS 仍有 ~4MB/min 匿名内存增长（非 BM），由看门狗兜底，待定位。

### ADR-096 HEVC bsf 按候选临时启用，不得跨候选粘连

- 日期：2026-11-14（迭代 59）
- 背景：`gateway_bsf_hevc_` 曾是每任务粘性标志，一次 HEVC 判定会让后续 H.264 候选都带
  `-bsf:v hevc_mp4toannexb` 而立刻失败，导致多条 ISC 通道长期 connecting。
- 决定：每个候选开始前重置该标志；只在“该候选失败且日志确认 HEVC”时对同一 URL 重试一次并启用，
  重试后复位；同时 gateway 加 `-hide_banner`。
- 效果：预制场、排水渠1 恢复，connecting 从 5 降到 3。

### ADR-097 MP4 直连解码按帧率节流、EOF 静默循环；packet ring 只在有网关 fan-out 的通道启用

- 日期：2026-11-19（迭代 70）
- 背景：MP4 直连解码不节流（3~9s 片源 1 秒内播完），每次 EOF 都被当成 5 次读失败，
  先推黑底白字「正在重连」再重开，实测 125 次/分 → 预览反复闪；告警侧因
  `NO_DUMP=1` + `ALARM_RING=0` 两条路都关，且时间戳混用 steady/wall clock。
- 决定：
  - 本地文件用 libavformat 读帧率并节流到真实速度；EOF 视为循环点，立即重开且不发状态帧；
  - 告警时间统一用 wall clock（帧时刻 = `wall_now - (steady_now - frame_steady)`）；
  - packet ring 只在 `ring_url_`（网关第二路本地 MPEG-TS）存在时启用，其余通道走
    `--dump-only` worker。
- 代价：MP4 循环会在文件长度处有一个极短的重开间隙（保留最后一帧，无黑屏）；RTSP 直连
  通道的告警视频只有后置窗口、没有 pre-roll；4K MP4 预览仍有 <1% 的底部彩条待查。
- 别再改回：把 MP4 塞进 ffmpeg 网关 + 全通道 ring 会触发 codec-open 风暴耗尽 VPU
  会话（全盒 `Failed to open codec`，只能重启盒子，见 KI-040）。

### ADR-098 人形按 obj 计分（不乘类别 sigmoid）；deep 模式跑 4 块 0.6 瓦片

- 日期：2026-11-20（迭代 71）
- 背景：MP4 测试通道（片源=生产告警视频）连人都检不到。REA 证实生产是
  `PeopleMethod`（人形主检测）→ `MinorVest/MinorHelmetDet/MinorCigaretteFeature/
  MinorBoatLifeJacket`（人形裁剪再分类）两段式；`enable_people_deep_mode` 对应
  `get_deep_mode_board_boxes_from_any_detection`，把画面按 0.6×W/H 切 4 块（20% 重叠）
  逐块推理再合并；`threshold_for_people` 默认 0.8 直接作用在 obj 上。
- 决定：① `people`/`people_big` 设 `obj_only`，`postprocess_yolov5` 用 obj 计分且只出
  1 类框（类别列恒 0，乘 sigmoid 会把 0.89 变 0.44）；② deep 任务按 0.6/0.4 四点切
  4 块 + NMS 合并，结果按 `AIDETECT_PEOPLE_DEEP_INTERVAL_MS`（默认 1200ms）缓存；
  ③ 热更新路径必须把 `people_deep` 写回基础人形 `ModelRuntime`。
- 代价：deep 任务每 1.2s 多 4 次 832×480 推理（整机 CPU 约 +100%）；瓦片间隔是唯一节流旋钮。
- 别再改回：整帧 letterbox 在 2.5K/4K 上会直接丢掉远处工人（实测 obj 0.05 vs 0.89）。

### ADR-100 出框阈值回到生产 0.8；行为算法上半身裁剪；V3 输出合规头部蓝框  - 日期：2026-11-21（迭代 73） - 背景：0.5 出框阈值在 4K 远景产生大量误检框；抽烟模型整人裁剪导致误报；生产对每个头部都画框。 - 决定：① 基础人形/头部出框阈值 = `threshold_for_people`(0.8)，`AIDETECT_PEOPLE_DRAW_CONF` 仅作逃生阀；   ② 行为（抽烟/打电话）裁剪 = 人形框上半身 60%；③ V3 对“合规安全帽”输出蓝色头部框，   违规头部框 5s 后变红；④ 看门狗先 `stop_all()` 再退出，释放 ISC 会话。 - 代价：obj<0.8 的小目标（测试_17/4）暂不出框；dmabuf 泄漏仍需池化输入解决。

### ADR-099 目标框状态机与属性裁剪对齐生产

- 日期：2026-11-20（迭代 72）
- 背景：生产告警图证明 NoVest 画人形框、NoHelmet 画人头框；`MinorVest::boxesCropPolicy`
  用整个人形框（100% 宽高），`MinorHelmetDet` 有 5000ms 确认状态。我们此前没有基础人形框、
  反光衣取上 30% 头部裁剪，导致“看不到人”和“人人未穿反光衣”。
- 决定：① 基础人形/人头框蓝色常显，告警未确认时蓝框+蓝底白字，连续 5s 后红框+红底白字；
  ② V3 用裁剪内检出的头部框（映射回原图），其余算法用人形框，二者互不干扰；
  ③ 反光衣/救生衣用整框裁剪；④ 基础出框阈值 0.5（`AIDETECT_PEOPLE_DRAW_CONF`）与
  属性准入阈值 `threshold_for_people`(0.8) 分离；⑤ 属性裁剪小于 40×80 时跳过分类。
- 代价：低分辨率片源（<40px 人形宽）只显示蓝框不显示属性标签；远景通道（obj<0.5）仍无框。
- 遗留：4 头反光衣分类器在小裁剪上不区分穿/不穿（KI-045），需 4K 正例校准。
### ADR-101 反光衣用上半身 50% 裁剪 + 0.95 阈值；预览缩放按传入帧尺寸

- 日期：2026-11-21（迭代 74）
- 证据：4096x2160 实测，整人裁剪对穿/不穿无区分度（0.96~1.00），上半身 50% 裁剪下
  未穿=1.00、穿=0.50~0.80（运行期框 0.80）。
- 决定：① 反光衣（vest）裁剪 = 人形框上半身 50%，阈值下限 0.95；
  ② `render_jpeg` 的 sx/sy 用传入帧尺寸而非成员 frame_w_/frame_h_，避免二次缩放；
  ③ 推理输入改每任务双缓冲池，`InferJob::release` 归还缓冲。
- 代价：上半身裁剪会丢掉下半身信息（对裤长/鞋类算法不适用，按算法区分）。

### ADR-102 预览“转圈”根因：decoder 重开失败悬空指针 + VPU 驱动锁导致进程退出卡死

- 日期：2026-12-01（迭代 84）
- 背景：206.25 的 9000 端口一直 LISTEN 但 HTTP/WS 不应答，前端一直“网络正在连接”。
  现场：`[aidetect] <defunct>` 僵尸（一个线程 D 状态 `msleep`），`ss` 显示 9000 socket
  无属主，`dmesg` 每 60s `can't get lock, core:1`；日志末尾 `sail::Decoder::read` 段错误，
  之前连续 `bmvpu_dec_create failed` / `file loop reopen: Failed to open codec`。
- 根因：MP4 循环重开失败分支 `decoder_holder.reset()` 释放对象后没有清 `decoder_`，
  下一轮 `decoder_->read()` use-after-free；崩溃线程此时持有 VPU/JPU 驱动锁，进程
  `_exit` 卡在 D 状态，fds（含 9000 监听 socket）不释放；容器 PID1 没退出，
  `restart=unless-stopped` 不触发，`docker restart`/普通 `reboot` 也被 D 线程卡住。
- 决定：① `open_decoder()` 统一打开/重开，失败置空 + 指数退避；读循环入口判空，
  绝不对无效 decoder 调 `read()`；② 删除“只要告警过就 `release()` 泄漏 decoder”的
  逻辑，仅 `decoder.dump()` 异步占用时保留；③ 宿主 systemd 看门狗：health 连续 3 次
  失败 → `docker restart`，仍失败 → sync 后 `sysrq-b` 强制重启（D 状态只能这样清）。
- 代价：看门狗极端情况下会整机重启（约 5 分钟不可用）；正常路径只读 health，无副作用。
- 取代：ADR-100 的“看门狗先 stop_all 再 `_exit`”——stop_all 在 D 状态时同样会卡。

### ADR-103 删除人数监控（head_count），算法口径以 test/aibox-model-web 为准

- 日期：2026-12-01（迭代 84）
- 背景：gh-aibox-dev 与 207.46 生产盒子的算法权重/逻辑/参数长期无法完全对齐；
  用户已在 `test/aibox-model-web` 把权重/逻辑/参数对齐到生产精度，并要求删除人头
  算法、其余算法与该项目完全对齐（含输入输出格式与可视化框）。
- 决定：① 删除 `head`/`head_count`：ModelSpec、插件提取名单、`/algorithm/list`、
  `need_person`+`add_base("head")`、labels.json 的“人数监控”底板、gen_label_plates 文案；
  ② 模型层：vest/helmet/helmet_v3 alpha=1/255；people_gather 复用 people 的 1/255 +
  obj_only；boat 标签“未穿戴救生衣”、旧 helmet 标签“未佩戴安全帽”；
  ③ 逻辑层以 `detector.py` 为准：people 单阈值 + deep<2500（1920+ 双跑合并）、
  V3 双裁剪（114% / 头肩 1.36W×0.85H）+ 模型头框 + 每头归属 + 未戴优先、
  vest 顶部 50% 无绝对最小裁剪、boat YOLOv8 三尺度 + 宽度分支、behavior 上半身
  110%W×60%H、gather 用人员聚集标签；
  ④ 跟踪/确认：IoU 0.12 + 中心距兜底、≥2 次命中、confirmed 2s TTL；
  ⑤ 画框：V3 红头框/蓝人形框，属性算法红人形框，base 框按绘制框 IoU>0.4 抑制。
- 代价：V3 每人两次裁剪，2560/4K 单轮时间增加；boat 2560 的 R/B 交换变体未实现
  （KI-039）；`people_conf` 仍取任务下发值（0.8），与参考代码默认 0.75 不同。
- 取代：ADR-099/100/101 中与上述冲突的裁剪比例、阈值下限和 V3 几何头框决定。

### ADR-104 算法配置界面按 aibox-model-web 重构：前端参数目录 + valueConfig code 对齐

- 日期：2026-12-01（迭代 85）
- 背景：旧界面是 8 列复选框 + 平铺数字输入，参数项/默认值/范围与 `test/aibox-model-web`
  不一致；参考界面是“顶部人员底座 + 一算法一专栏 + 滑杆/数字输入”，且后端算法下拉 DTO
  只有 Id/Name、没有 code。
- 决定：
  1. 前端新增 `constants/algoConfigCatalog.ts`，按 `algorithms.py` 固化 7 个算法的
     默认值/范围/步进/开关与人员底座 4 参数；卡片组件 `AlgoConfigCards.vue` 渲染
     （n-slider + n-input-number 双向绑定、n-switch、可折叠参数）。
  2. 不修改 .NET 后端/DB：`tb_task_algo.value_config` 本来就是任意 `TaskAlgoConfig`
     JSON 列表，`collect()` 直接按 aidetect 的 code 生成——新增参数（crop_ratio/
     crop_expand/max_crop_persons/detect_interval_ms/smoking_max_sec）也能持久化。
  3. 人员底座参数复制进每个已选算法的 valueConfig（生产任务结构如此；aidetect 取
     全任务最大值）；读取时取任一算法的值。
  4. 算法 code 由 DB 参数特征反推（DTO 无 code），历史算法按名称兜底并保留 DB 参数
     编辑，`head_count`/`head` 从界面和选择中剔除。
  5. C++ 新增对应字段/解析/使用（crop_ratio、crop_expand、max_crop_persons、
     detect_interval_ms、smoking_max_sec、通用 keep_sec），并纳入 `config_signature`
     以支持 10s 热更新。
- 代价：前端多一份参数目录，改动参考实现参数时需要同步；历史算法没有统一滑杆目录；
  `crowd_head` 无 DB algo_mode 行暂不显示；DB 的 head_count 行未清理（界面已过滤）。
- 取代：旧的“参数全部从 tb_algo_config 渲染、无人员底座卡片”的界面实现。

### ADR-105 合流墙瓦片走设备内直拷，不再「JPEG 编码→解码→再编码」

- 日期：2026-12-01（迭代 86）
- 背景：3×3 合流的旧实现是每个任务把 640×360 瓦片编码成 JPEG，合流线程再解码 9 张、
  拼到 1080p 画布、再编码一张 —— 一帧合流 18 次 JPEG 往返，全部串行在同一把
  `jpeg_hw_mutex` 上。2026-12-01 实测：`tileMs` 3.0~4.7s、合流 1.0fps、单通道 2.4fps。
  生产 `MergeInstance::onChannelImageArrived` 拿的是解码帧而不是 JPEG。
- 决定：`Task::render_tile_bm()` 直接在设备上渲染 640×360 BGR 瓦片，
  `Aggregator::update_frame()` 用 `bmcv.image_copy_to` 写进共享 1080p 画布；
  合流线程每帧只做 1 次 `bmcv.imencode`。状态卡片（断流/重连）仍以 JPEG 提交，
  带 `is_status` 标记，按指针变化只解码一次并保留到该格出现实时瓦片。
- 代价：任务与合流线程共用画布，需要 `canvas_m`；画布是唯一真相源，停止任务时要
  `clear()` 重画「任务未配置」占位。合流帧率仍受 CPU JPEG 编码限制（1080p 约
  40~105ms/帧，实测 7.2fps）。
- 取代：ADR-0xx 中「瓦片先 JPEG 再拼图」的旧合流实现（见 PREVIEW_PIPELINE 第 4.5 节历史描述）。

### ADR-106 预览编码继续用 `sail::Bmcv::imencode`（CPU），不直接调 `bmcv_image_jpeg_enc`

- 日期：2026-12-01（迭代 86）
- 背景：`sail::Bmcv::imencode` 不是硬件编码：`cv::bmcv::toMAT`（整帧 device→CPU）
  + `cv::imencode`（libjpeg）。`tools/jpeg_probe` 实测（空闲）：1080p CPU 25ms、
  JPU 18ms；640×360 CPU 10.6ms、JPU 9.8ms；JPU 只接受 YUV420/NV12，BGR 直接送会
  `rc=6 not support this image format`，必须先 VPP 转 NV12（空闲 1.3ms）。
- 尝试：改用 `bmcv_image_jpeg_enc`（JPU）——合流 2.9→4.25fps、单通道 2.47→3.35fps。
  但并发调用（合流线程 + 任务预览线程，各自独立 handle）后 **JPU 驱动楔死**：
  进程变僵尸、9000 端口 LISTEN 无 accept、`docker rm -f` 挂起、dmesg
  `can't get lock, core:0`，`docker stop/rm` 都清不掉，只能 `sysrq-b` 重启整机。
- 决定：回退到 `Bmcv::imencode`（CPU），并在代码里写明原因；硬件编码要做得先为每个
  编码线程建立独立 `bm_jpu_jpeg_enc_open` 会话、并做长跑（≥24h）验证，否则不值得
  为 1.4 倍合流帧率冒整机重启的风险。
- 代价：1080p 预览编码在 36 路解码负载下仍要 40~105ms，是合流 7fps 的上限来源；
  `AIDETECT_JPEG_QUALITY` 目前无效（libjpeg 默认 95）。
- 证据：`tools/jpeg_probe.cpp`（保留，可复测）、dmesg/watchdog 日志、
  `aidetect:v1.4.11` 镜像（失败版本，可回看）。

### ADR-107 状态卡片只在「真的断流」时出现：阈值 10s、恢复不画黑帧、无人观看不生成

- 日期：2026-12-01（迭代 86）
- 背景：旧逻辑 3s 无帧就推一张黑底「监控视频流状态」并每秒刷新「已断开 Ns」，
  下一帧到达时再推「监控视频流已恢复」。36 路解码在同一个 VPU 上，负载抖动造成
  2~10s 帧间隔很常见，于是健康通道被反复画黑帧；恢复帧还把「已恢复」写进
  `stream_status_`，下次抖动就显示成「监控视频流已恢复 已断开 3s」（用户截图原样）。
  生产对断流保留最后一帧、不叠加恢复 OSD。
- 决定：① `AIDETECT_STREAM_STALE_MS` 默认 **10000**；② 恢复只清状态文本并记日志，
  不再推「已恢复」帧；③ 没有单通道/合流订阅者时不生成状态帧（省掉死通道每秒一次
  FreeType+JPEG）；④ MP4 循环/多解码重连路径同样不推「已恢复」。
- 代价：断流后要 10s 才出现状态卡片（生产也是延迟提示）；如果真需要更快提示，
  调小 `AIDETECT_STREAM_STALE_MS`，但盒子负载高时会把正常抖动也画成断开。
- 取代：旧的「3s 阈值 + 恢复黑帧」状态机。

### ADR-108 资源看门狗改自适应：软阈值只在"真的饥饿"时重启，硬阈值 1.5 倍

- 日期：2026-12-01（迭代 86，v1.4.13）
- 背景：`main.cpp` 的资源看门狗原本是「dmabuf fds > 1000 或 RSS > 2000MB 就
  `stop_all()` + `_exit(0)`」。这条阈值是 2026-11-13 定的，当时 36 路里只有 10~11 路
  真正出图、dmabuf 稳态 600~660。预览修复后 33 路全部解码，dmabuf 稳态就在
  **968~1001**，于是看门狗会在健康状态下周期性重启进程 —— 每次重启都会让所有通道
  断开重连，正是用户报的"任务一直在卡死重启"。
- 决定：
  1. 超软阈值（默认 1000）时，只有 `TaskManager::starved_count(60) >= 3`（≥3 路
     曾经出帧的任务真的 60s 无帧）才重启；否则每 5 分钟打一条 `resource: ... above
     soft limit ... not restarting`。
  2. 硬阈值 = 软阈值 × 1.5（默认 1500）时无条件重启，保留对 BM 堆耗尽的保护。
  3. RSS 阈值（2000MB）保持无条件。
- 代价：dmabuf 在 1000~1500 之间的"慢性但不致命"增长不会被自动清理，需要看
  `resource:` 日志；若真的涨到 1500 会重启一次（有短暂断流）。
- 取代：ADR 中"dmabuf>1000 立即重启"的旧阈值策略（2026-11-13 迭代 40 的决定）。

### ADR-109 资源看门狗：任务清理放 detach 线程，看门狗自身 3s 后硬退出

- 日期：2026-12-02（迭代 87，v1.4.14）
- 背景：`main.cpp` 看门狗原来在自身上下文里 `manager.stop_all()` 再 `_exit(0)`。
  2026-12-02 18:04 dmabuf 1505 触发时，`stop_all()` 卡在 VPU 驱动的 D 状态里，
  `_exit` 永远没执行，而任务已经被停掉、9000 还在 LISTEN → 全通道黑屏 1 小时，
  只能手动重启。**恢复路径本身成了故障源**。
- 决定：`stop_all()` 交给 detached 线程做（尽量优雅关解码器、释放 ISC 会话），
  看门狗最多等 3s，然后 `_exit(1)` 硬退出；`--restart unless-stopped` 会在几秒内
  拉起新进程。宁可丢一次优雅清理，也不能让看门狗阻塞。
- 代价：硬退出时解码器可能没走 RTSP TEARDOWN，ISC 会话可能残留几十秒（可接受，
  远好于整机黑屏）。
- 取代：ADR-108 中"停任务再重启进程"的顺序（保留其阈值判定）。

### ADR-110 预览 JPEG 用 CPU libjpeg + 显式质量 75；不再尝试 sail/libbmcv 的 JPU 编码

- 日期：2026-12-02（迭代 87，v1.4.17）
- 背景：合流墙每帧 1080p 编码是 4~5fps 的上限（`sail::Bmcv::imencode` = toMAT 整帧
  拷回 CPU + libjpeg 默认质量 95，36 路解码时 90~150ms）。生产盒子是
  `board::create_jpeg_encode` / `JpegEncoderInstance`（libboard_sdk 独立实例，
  `MJpegInstance::anyWatcher()` 门控），我们用的是 sail/libbmcv。
- 尝试（两次）：
  1. 2026-12-01 在多线程里直接调 `bmcv_image_jpeg_enc` → JPU 驱动楔死、盒子重启；
  2. 2026-12-02 改成**单线程 worker**（一个 handle、串行、2.5s 超时自禁用）后，
     合流反而 1.44fps、`/health` 5s 超时、worker 段错误（输出 buffer 生命周期 bug），
     同时 dmesg 出现 `No such IOCTL` / `jpuinfo`，JPU 再次楔死 → 再次 `sysrq-b` 重启。
- 决定：JPU 路径保留但不启用（`AIDETECT_HW_JPEG`，默认 0，且需同时修掉 worker 的
  buffer 生命周期问题）；预览/合流一律走 CPU 编码，并把质量显式降到 **75**
  （`cv::bmcv::toMAT` + `cv::imencode(params)`）：合流帧 690KB→529KB（-23%），
  编码时间同步下降。`AIDETECT_JPEG_QUALITY` 从"无效"变为真正生效。
- 代价：q75 有轻微块效应（可调回 90）；合流墙仍在 4~5fps，上限由解码容量决定（KI-057）。
- 证据：`tools/jpeg_probe.cpp`（空闲 1080p CPU 25ms / JPU 18ms，负载下 CPU 110~150ms）、
  dmesg 与崩溃回溯（见 PROGRESS 迭代 87）。

### ADR-111 合流墙瓦片不做 LK 跟踪，只有单通道观看者才逐帧跟踪

- 日期：2026-12-02（迭代 87，v1.4.14）
- 背景：`maybe_preview` 原来对每个被观看的任务都跑 LK 光流（VPP 缩到 960 宽 +
  BGR 转换 + 前后向 LK，实测 `track_ms` 27~51ms/任务/tick）。合流墙 9 格同时观看时，
  每秒约 72 次跟踪，和 36 路解码、JPEG 编码抢同一套 VPP/CPU。
- 决定：只有 `want_single`（有人看单通道）时才跟踪；合流墙直接用最近一次检测快照的框
  （640x360 瓦片、屏幕上约 426x240，几像素差异不可见）。蓝框（基础人形）仍然画在
  两种视图上。
- 代价：合流墙的框在两次检测之间不再"跟着人走"（检测间隔 300~1200ms），
  单通道画质/跟手性不变。

### ADR-112 所有容器必须带日志轮转；告警上报地址只接受绝对 URL，脏值在 DB 层清理

- 日期：2026-12-03（迭代 88）
- 背景：`aibox-api` 容器从创建起就没有日志轮转（json-file 无上限）。`tb_task.report_address`
  里历史脏数据是 "1".."18"（下拉索引被当地址存了），告警继承后 `AlarmReportingWorker`
  每 5s 重试 10 条并打印整段堆栈，一天写了 **34.4GB**；磁盘 89% 后写入变慢，.NET 同步
  控制台 logger 的锁被占住，所有请求链路上的日志写阻塞 → 整个 Web API 假死。
- 决定：
  1. 所有我们创建/重建的容器一律带 `--log-opt max-size=… --log-opt max-file=…`
     （aidetect 100MB×3、aibox-api 50MB×3）；重建厂商容器时保持其原配置，只加日志轮转。
  2. `report_address` 只允许**绝对 http(s) URL**；本机没有可达上报服务时保持为空
     （worker 的查询会过滤空地址，不再重试）。
  3. 一次性清理历史脏值：备份 `data.db` 后把任务/告警里非 `http(s)://` 开头的地址清空。
- 代价：本机不再向外部上报告警（本来也没有可达的上报服务，`shangbao1.com` 无法解析）；
  将来接入真实上报服务时需按任务重新填写完整 URL。
- 取代：无（新增约束）。

### ADR-113 RTSP 也走 ffmpeg 网关 + 时间戳包环（不再用 --dump-only 兜底）

- 日期：2026-12-04（迭代 89，v1.4.18/19）
- 背景：2026-12-04 排查发现 RTSP 通道告警视频缺失 59%（今日 54/91），日志是
  `alarm video failed rc=134`（SIGABRT）；RTSP 走直连解码，没有本地包环，只能再起
  `--dump-only` 子进程去 dump，而 sail `Decoder::dump()` 会崩（历史 `free(): invalid pointer`）。
  能成功的片段也只有后置约 6s，且 MP4 保留相机绝对 PTS（start_time≈70036s，播放器显示 9:25:24）。
- 决定：`Task` 新增 `use_gateway_ = !file_source_ && (isc:// 或 rtsp://)`。RTSP 与 ISC 一样由
  `start_gateway()` 建立一条 `ffmpeg -c copy` 上游，fan-out 两路本地 MPEG-TS（解码 + 包环）；
  本地 MP4 仍直连解码（不产生告警）。`AIDETECT_DIRECT_DECODE=0` 仍是"全部走网关"的开关。
- 代价：每路 RTSP 多一个 `-c copy` ffmpeg（实测 CPU +3~5%/路，网关从 10 个增到 18 个）；
  解码从本地 UDP 读（与 ISC 相同路径，已验证）。
- 效果：RTSP 片段 `start_time=0 / 9.96s / 250 帧`，告警图片位于片段中间（±1s），
  不再出现 rc=134 与 9 小时时间轴；`--dump-only` 只作为极端兜底。
- 取代：ADR 中"非 ISC 源直连解码"的决定（该决定只是为了省 ffmpeg 进程，代价是丢掉了告警前置缓冲）。

### ADR-114 录制窗口参数化（时长×回溯比例）并把包环保留时长改成 duration+2s

- 日期：2026-12-04（迭代 89）
- 背景：生产用全局 `VideoRecordSec=10` + `VideoRecordPrefix=0.5`（前5/后5，见 table_preference），
  我们原来把 5s 前/后写死在 `start_recorder/clip_recorder/save_alarm`。
- 决定：① `Task::set_recording_params(duration, ratio)`，`pre=round(duration*ratio)`、
  `post=duration-pre`，所有出片段的地方共用；② 参数放在现成的"参数配置"页（通用
  `tb_param_config` 表，不新增前端）：`AlarmVideoDurationSeconds`（改名 视频录制时长（秒），5~30）
  + 新增 `VideoRecordPrefix`（录制视频回溯比例，0~1，默认 0.5）；③ `TaskManager` 每 30s 拉
  `GetParamConfigPage` 热更新；④ **包环保留时长 = pre + post + 2s**（margin=post+2）：
  原来 margin 固定 5s，ratio=0.3 时等待 7s post 期间 3s 的 pre-roll 被挤出，片段只有 8s。
- 代价：包环内存略增（10s→12s 的编码包，2.5K 约 +0.5MB/路）；改参数会重建包环
  （正在生成的那一段仍用旧窗口）。
- 验证：ratio=0.3 → 片段 9.96s，告警图在第 3 秒；ratio=0.5 → 告警图在第 5 秒（±1s）。

### ADR-115 VPU 卡死必须回收进程；MP4 测试通道解码限速；网关看门狗指数退避

- 日期：2026-12-05（迭代 90，v1.4.20/21）
- 背景：12-05 早间 36 路全部 connecting、0 帧。日志 45 次 `VPU is hung. VPU requires a
  reset!`，dmesg `VPU seqinit interrupt wait timeout`；进程重启清不掉，整机重启后立刻恢复。
  触发负载是 MP4 测试墙（7×4K+11×2.5K @25fps ≈ 2.5G pix/s，约 2× VPU 预算）+ 8×2.5K RTSP。
  卡死后 36 路无限重试（7 分钟 1102 次 `Failed to open codec`、816 次 frame watchdog），
  每次重开 decoder 漏 dmabuf，dmabuf 50 分钟从 635 涨到 1366 → 回收 → 全通道重连。
- 决定：
  1. **VPU 卡死检测**：`common.hpp::vpu_hung_flag()`，Task 捕获 "VPU is hung" 置位；
     资源看门狗 30s 内发现即 `stop_all()+_exit(1)`（docker 拉起），不再让任务空转重试。
     注意：这个标志只能让新进程重新初始化，硬件仍卡死时要整机重启（写进 KI-063）。
  2. **MP4 解码限速**：`AIDETECT_FILE_MAX_FPS` 代码默认 10（原 0=源帧率），本次部署设 5；
     检测约 3Hz，测试通道 5fps 足够，4K 墙负载降到 ~1/5。
  3. **frame watchdog 指数退避**：网关重启间隔 60s→120s→240s→480s（上限 600s），
     收到帧立即复位 60s；避免上游已死（ISC 500）的通道每分钟重建 decoder，把 dmabuf 转速
     从 +14/min 压到 ~+0.6/min。
- 代价：死通道恢复最慢要等 10 分钟（可接受，UI 会持续显示重连状态）；MP4 测试通道预览变"卡"
  （5fps），但检测/告警不受影响。
- 运维：`nginx` 容器必须带 `--restart unless-stopped`（原来没有，整机重启后容器消失、
  Web 80 全挂、aidetect 连不上后端一个任务都起不来）。

### ADR-116 dmabuf 零增长：软重连保 decoder、supervisor 退避、预览池固定尺寸

- 日期：2026-12-05（迭代 91，v1.4.22~25）
- 背景：每次 `sail::Decoder` 构造分配一整套 VPU 解码缓冲（2.5K 一次约 40~100 个 dmabuf fd），
  销毁时 libsail/驱动不全部归还；死通道被 supervisor 每 ~20 分钟整任务重建一次，把 dmabuf
  从 ~925 推到 1350 触发进程回收（用户看到全通道重连）。生产是每通道一个常驻 DecodeInstance
  加固定尺寸池、从不重建，39 小时不涨。
- 决定：
  1. **不重建**：supervisor 只在解码线程真正卡死（progress age > 900s）时重建；单纯断流/上游
     失败由网关看门狗 + 软重连处理。重建间隔指数退避（10/20/40 分钟），连续 2 次仍无帧就
     不再重建；只有连续健康 10 分钟才重置计数（防抖动通道反复重建）。read() 返回错误也算
     线程有进展，只有真正卡死在 read() 里 900 秒才会被重建。
  2. **软重连**：网关重启复用同一对本地 UDP 端口（`keep_ports` + `reuse_gateway_ports_`），
     decoder 保留；连续 2 次软重连无效才重建 decoder。配合 udp URL 的 `timeout=5s`，
     read() 不再永久阻塞，软重连秒级完成。
  3. **预览池固定尺寸**：`pv_bgr_/pv_scaled_` 改为按 (format,size) 的 map 池。
- 代价/边界：软重连依赖 sail 能在同一 UDP socket 上继续读取；若 decoder 内部已关闭输入，
  第 3 次会自动回退到完整重建。超级visor 放弃重建后，极端情况下某路会一直显示"重连中"，
  直到网关自己恢复或进程重启。
- 回滚：`soft_reconnects_` 上限设为 0 即恢复旧行为；supervisor 退避与池化都是独立改动。

### ADR-117 合流编码移出画布锁；单流优先；跟踪限频；瓦片目标框保持

- 日期：2026-12-07（迭代 94，v1.4.34~40）
- 背景：合流墙流畅（~10fps）但单通道卡顿（6.9~8fps）；合流瓦片框红蓝闪烁、单通道红框常亮。
- 背景数据：`Aggregator` 在 `canvas_m` 内做 1080p JPEG 编码（~100ms），任务瓦片拷贝等锁；
  单流与瓦片同一个 preview 线程；繁忙通道 LK 跟踪 85~155ms/帧；瓦片用 3Hz 原始快照无跟踪，
  快照缺目标时同一人回落成蓝框。
- 决定：
  1. 合流编码在锁外进行（锁内 device→device 拷到 `snap`，~1-3ms）。
  2. `due_single` 优先于 `due_tile`（瓦片 token 顺延，不丢）。
  3. 单流预算 100ms → 66ms；50ms 实测更差，不再下调。
  4. LK 跟踪最多 120ms 一次，中间帧复用 `tracked_out_`。
  5. 瓦片保留最近 2s 的 target/pending/confirmed 框，快照缺目标时补回，消除红蓝闪烁。
- 代价：瓦片偶尔少一帧（单流优先时）；单流框在 120ms 内是上一次跟踪的位置（视觉无感）。
- 回滚：66ms/优先级/跟踪限频/保持窗口都是独立小改动，逐条可退。

### ADR-118 预览帧改用 ImageBitmap+canvas 绘制；解码器 UDP 缓冲降到 2MB

- 日期：2026-12-08（迭代 95，v1.4.41/42 + web）
- 背景：单通道画面时间流速比现实慢且差距增长。实测服务端帧龄恒定（±12ms/3.5min），相机 OSD 有
  ~14s 固定偏移；用 `<img src=blobURL>` 逐帧刷新时，同样 4 分钟画面 OSD 落后从 9s 涨到 31s，
  改 canvas+`createImageBitmap` 后相对帧龄恒定（-3~+24ms）。
- 决定：
  1. `PreviewWebSocket` 回传 Blob；hook 用 `createImageBitmap` 解码，同一时刻只允许一个解码在飞，
     新帧覆盖旧帧（丢旧）；预览页 `<img>` 换 `<canvas>`。
  2. 解码器 UDP 接收缓冲 8MB → 2MB（录像环保持 8MB，不能丢告警前包）。
  3. WS 帧头加 `ts`（steady ms），用于量端到端帧龄；注意 steady 时钟不能直接和浏览器 Date.now() 比，
     只能比偏移的变化量。
- 代价：浏览器端的实现从"换 URL"变成"解码 + 画布"，单帧 CPU 略高，但不再排队；2MB 缓冲下极端短时
  落后会丢几帧（表现为一次轻微撕裂），换取延迟不累积。
- 回滚：前端可退回 `<img>` 路径（会复发）；buffer_size 一行可改回 8MB。

### ADR-119 index.html 不缓存、哈希资源长缓存；帧龄用 epoch ts；调试浮层 ?debug=age

- 日期：2026-12-09（迭代 96，v1.4.43 + nginx + web）
- 背景：canvas 渲染修复部署后用户仍看到单流时间越走越慢。实测服务端实时（解码 25fps、帧龄恒定 3ms、
  App 单流 OSD 180s/180s），真因是 nginx 未给 index.html 任何缓存头，浏览器启发式缓存继续加载旧 bundle。
- 决定：
  1. `location /` 加 `Cache-Control: no-cache`；`location /assets/` 加 `immutable, max-age=2592000`
     （文件名带哈希，可长期缓存）。
  2. WS 帧头 `ts` 用 **epoch ms**（system_clock），浏览器可直接 `Date.now()-ts` 得到真实帧龄；
     steady 时钟只能比偏移变化量，不适合给前端用。
  3. 预览页在 `?debug=age` 时显示"帧龄 ms / fps"浮层，作为事后判断"是盒子慢还是相机时钟慢"的工具。
- 代价：index.html 每次带 ETag 校验（几十字节 304），可忽略。
- 备注：相机自身 OSD 是相机 RTC，存在固定偏移且慢漂（第二排 24h 内 14s→20s），不能用它判定盒子延迟。

### ADR-120 底座人形检测：deep 只认开关、统一 people 640×384 四块 + 包含去重

- 日期：2026-12-09（迭代 97，v1.4.44/45）
- 背景：测试_2(4K)/测试_9(2.5K) 几乎不出人形框；测试_10 一个人身上出现“全身框 + 上半身框”两个蓝框。
  旧实现 deep 用 people_big(832×480)、`w>=2500` 退回 people 整帧、分块后只做 NMS 0.5，没有参考的
  `_dedup_persons`（交集/较小框 >0.75 → 并集）。
- 决定：
  1. 底座始终 `people.bmodel` 640×384；`people_big` 仅保留兼容（任务里出现会被替换）。
  2. `enable_people_deep_mode` 只看开关，任意分辨率切 4 块 0.6（20% 重叠）；
     分块结果先 `dedup_persons` 再 `nms(0.3)`；几何过滤后再 `dedup_persons`。
  3. 去掉 `w<2500` 门限、整帧兜底、1920~2499 双跑合并。
- 代价：4K 每轮多 4 次 people 推理（640×384 很小），但换来 4K/2.5K 稳定出框；
  CPU/TPU 实测 loadavg 反而从 6.5~8.3 降到 2.56（主要来自去掉文件通道 LK）。
- 回滚：deep 分支与 dedup 是独立函数，可单独退回旧逻辑（会复发“框内套框/不出框”）。

### ADR-121 behavior 按 5 个部件类解析：Phone/Hand/Mouth/Call/Smoke 各自阈值

- 日期：2026-12-09（迭代 97，v1.4.44/45）
- 背景：behavior.bmodel 输出 [1,1344,9] = 4 框 + 5 类，后 5 列是**部件概率**，不是“3 种行为”。
  旧实现把 class0(Phone) 当成“抽烟”、class1(Hand) 当“打电话”、class2(Mouth) 当“玩手机”，
  class3(Call)/class4(Smoke) 被忽略 → Web 上大量“抽烟”告警其实是手机/手/嘴的部件框。
- 决定：
  1. 每类独立阈值（Phone 0.32/Hand 0.33/Mouth 0.34/Call 0.31/Smoke 0.30），按类 NMS。
  2. 裁剪改为“整宽 + 上半 50%”（生产 CropPolicy），不再 110%w×60%h。
  3. 烟头框对角线/画面宽 > `cigarette_size_percent`(0.15) 视为误检丢弃。
  4. 抽烟=有烟头框；打电话=有 Call 框；玩手机=Phone 且不与 Call 重叠；优先级 抽烟>打电话>玩手机。
  5. 部件框（手/手机/拨打/烟头）作为蓝色底座框显示，人形框只贴一个行为标签。
- 代价：阈值来自生产 people_*_threshold，任务未配时默认 0.5（偏严），需要任务级配置；
  近景抽烟正例尚未回归。
- 回滚：`postprocess_behavior` 与行为主循环是独立块；退回旧解析会恢复“抽烟误报”。

### ADR-122 MP4 通道预览：15fps 上限 + 文件通道免 LK + 统一设备快路径 + hand-off 拷贝

- 日期：2026-12-09（迭代 97，v1.4.44/45）
- 背景：实时流流畅，MP4 测试通道“很卡”。实测三处叠加：容器 `AIDETECT_FILE_MAX_FPS=5`
  （片源 6~25fps）把 25fps 片压到 5fps；文件通道仍跑 LK 光流（704×576 实测 130ms/次）；
  pending 期间整段走 CPU `render_jpeg`（q95，帧大 40%）。另外 2.5K 预览底部彩条回归：
  `vpp_resize` 返回后 CDMA 未排空，另一线程已开始 `vpp_convert_format`。
- 决定：
  1. `AIDETECT_FILE_MAX_FPS` 默认 10 → **15**（=单通道预览预算），容器/compose 显式 15；0=片源。
  2. 文件通道跳过 LK 光流，但保留跟踪状态机（3Hz V3 标签不会闪没）+ 1.5s 目标框保持。
  3. 单通道统一走 `render_preview_fast`（设备画框 + JPU/CPU 编码）；pending 标签用蓝底板，
     动态文字（`未戴安全帽 3s`）首次现渲染并缓存。
  4. 预览缩放后先 device→device 拷到 `preview_img2_` 再交给 worker：既做 VPP 完成屏障，
     又保证 worker 读的缓冲不会被下一帧写。
- 代价：MP4 解码量增加（15fps 4K = 124M pix/s/路），11 路测试任务实测 loadavg 2.56 有余量；
  目标框在两次检测之间是“阶梯”移动（与参考实现一致，无光流平滑）。
- 回滚：`AIDETECT_FILE_MAX_FPS=5` 可立即恢复旧观感；LK 只需去掉 `!file_source_` 条件；
  统一快路径可退回 `any_pending ? render_jpeg : ...`；hand-off 拷贝可删（会复发底部彩条）。

### ADR-123 behavior 预处理 alpha 必须是 1/255；部件阈值按生产五点表

- 日期：2026-12-10（迭代 98，v1.4.46/47）
- 背景：Web 端“抽烟”任务里的部件小蓝框（拨打/烟头/手机）位置和标签全错。逐帧对照后发现
  behavior.bmodel 的 spec alpha 被写成 **1.0**，而参考（盒子迭代 29）是 **1.0/255**。
  输入大 255 倍 → 五个部件类全部饱和到 0.9~1.0，任何裁剪都会同时“检出”Phone/Call/Smoke。
  同一裁剪用参考代码离线跑：`P/H/M/C/S = 0.001/0.81/0.2/0.0/0.3`；我们：`0.98/0.58/0.06/0.82/0.92`。
- 决定：
  1. `behavior` / `smoking_call` spec 的 alpha 改为 `1.0f/255.0f`（与 helmet/vest 一致）。
  2. `.NET` 算法配置与任务 valueConfig 的五类阈值统一为生产值
     `phone 0.32 / hand 0.33 / mouth 0.34 / call 0.31 / ciga 0.30`，烟头尺寸 0.15。
  3. 补上参考的部件框去重（同标签 + IoU>0.6 取最高分）。
- 代价：任务配置里的旧 0.5 需要迁移（已改 27 条 task valueConfig，备份 data.db.bak_iter98）；
  旧任务若重建仍按新默认值下发。
- 回滚：alpha 一行可回退（会复发“部件框乱飞”）；阈值在 UI 里可改回。

### ADR-124 MP4 播放改回源帧率；预览缓冲双缓冲乒乓、去掉每帧设备拷贝

- 日期：2026-12-10（迭代 98，v1.4.46/47）
- 背景：用户反馈“合流是实时的，单任务通道画面时间慢几秒”。实测：
  1. 容器 `AIDETECT_FILE_MAX_FPS=15`，测试片源 25fps → 播放 0.6 倍速（10s 墙钟 OSD 走 6s，
     循环回绕时甚至倒退），单通道和合流瓦片取同一帧所以“都慢”，只是单通道更明显；
  2. 上一轮为修“2.5K 底部彩条”加的是“每帧 device→device 拷贝到 hand-off 缓冲”，
     4K 下这是一整帧 1080p 拷贝，把解码线程压到 5~7fps（单通道预览 6~7fps）；
  3. 单通道与合流瓦片走同一条 `preview_img` 链路，服务端帧龄差 <10ms、同刻 OSD 差 <1s。
- 决定：
  1. `AIDETECT_FILE_MAX_FPS` 默认 **0 = 源帧率**（`file_hicap_fps_` 默认 0，需要限速时用 env）。
  2. 预览缓冲改成 `preview_buf_[2]` 乒乓：解码线程写 i，交 i^1（上一 tick 的，VPP 必已排空）
     给 worker；删除每帧的 hand-off 拷贝（仅多一帧 ~40ms 延迟）。
  3. 单通道渲染继续走设备快路径，不再因 pending 切 CPU `render_jpeg`。
- 代价：解码负载随源帧率上升（12 路 2.5K/4K 实测 loadavg≈3.5，无 VPU 报错）；
  若再加 4K 通道需换子码流或设 `AIDETECT_FILE_MAX_FPS`。
- 回滚：`AIDETECT_FILE_MAX_FPS=15` 一行；乒乓改回单缓冲+拷贝会复发慢放/彩条二选一。
### ADR-125 单通道预览禁用 LK 光流（默认）；框用 3Hz 检测 + 1.5s 保持

- 日期：2026-12-11（迭代 99，v1.4.48）
- 背景：单通道"越看越卡、时间差越来越大"，切回合流还会"加速补播"。逐层测量：
  WS 帧龄恒定（服务端无积压）→ 解码只有 4fps（gapMs 230~280ms）→
  `preview path track_ms=236~264ms`。原因是 LK 跟踪在**解码线程**里做了
  2560→1280 VPP 缩放 + BGR 转换 + 整图 clone 到 CPU + cvtColor + LK。
  一开单通道解码就从 25fps 掉到 4fps，解码器/网关输入积压，画面持续落后；
  关掉单通道后解码恢复、积压被消化 = 用户看到的"快放追实时"。
- 决定：
  1. `track_preview_boxes` 默认不跑，只有 `AIDETECT_PREVIEW_LK=1` 才启用；
  2. 目标框改成"检测快照 + 1.5s 保持"，对所有通道生效（原来只对本地 MP4）；
  3. 预览缓冲改三缓冲合并（decode 不因 worker 忙丢帧，worker 永远画最新）；
  4. 单通道 token 上限 4；单通道被看时瓦片预算 400ms（不丢弃），>2s 的瓦片不画。
- 代价：框不再逐帧光流跟随（与参考 aibox-model-web 一致），快速移动的人框会 3Hz 步进；
  需要时可开 `AIDETECT_PREVIEW_LK=1`。
- 回滚：设 `AIDETECT_PREVIEW_LK=1` 即回到旧行为（会复现卡顿）。

### ADR-126 前端切通道重建 WebSocket + 相对帧龄闸门

- 日期：2026-12-11（迭代 99）
- 背景：同一 socket 上切 key 时，浏览器/内核里可能还留着上一路的字节；用户会看到
  "切回合流后从旧时间点快放"。另外 `BaseWebSocket.connect()` 直接覆盖 `this.ws`，
  旧连接不会被关闭，服务端会留下仍在订阅 `all_N` 的过期会话。
- 决定：
  1. 菜单切通道调 `switchKey()`：关旧连接、清解码状态、用新 key 新建连接；
  2. 帧龄闸门用"相对基准"（本次连接见过的最小帧龄），超过 2s 的帧直接丢；
     用相对值是为了兼容盒子与浏览器时钟差（实测十几秒）；
  3. `connect()` 进入前先关闭旧 socket。
- 代价：每次切通道多一次 WS 握手（~10-30ms），首帧稍慢但保证是最新画面。
### ADR-127 预览页面自愈：看门狗 + 无限退避重连，不再依赖刷新

- 日期：2026-12-11（迭代 100，v1.4.49）
- 背景：页面跑一段时间后画面停住，刷新即恢复。后台一直正常，说明是前端三条"永久卡死"路径：
  半开 TCP（浏览器不触发 close）、`createImageBitmap` 悬挂、重连 5 次后放弃；且
  `BaseWebSocket` 自带重连会和页面重连各开一条 socket。
- 决定：
  1. hook 独占重连：`autoReconnect:false`，重连由 hook 调度（1/2/5/10/15s 退避，成功复位，永不放弃）；
  2. 帧看门狗 5s（仅在本连接收到过帧后生效，避免空通道无限重连）；
  3. 解码看门狗 3s；时钟基准 30s 滚动；
  4. `visibilitychange/focus/pageshow/online` 时若超过 2s 未更新则重建连接；
  5. 旧 socket 的 onclose 用实例身份判断，防止重复重连；
  6. UI 显示"连接中断，正在重连…"。
- 代价：通道确实无画面时会每 5s 重连一次（已用"本连接收到过帧"条件规避）。
- 回滚：删掉看门狗与唤醒逻辑即可回到旧行为（会复现卡死）。
### ADR-128 人员聚集没有自己的模型：必须挂 people 底座 + 参考参数集

- 日期：2026-12-11（迭代 101，v1.4.50）
- 背景：测试通道「人员聚集」人形框/聚集框都没有。参考实现（aibox-model-web）里
  people_gather 是 `"base": "people"`：没有自己的 bmodel，只对底座人形框做聚类。
  我们的 build_models 只在 V3/boat/behavior 时才 add_base("people")，聚集任务因此只有一个
  从不执行的 people_gather 运行时，`persons` 为空。
- 决定：
  1. `people_gather` 也触发 `need_people`（自动加 people 底座，deep/conf 沿用任务配置）；
  2. 聚集框标签固定「人员聚集」（display_label_for 不再把 YoloV5 当行为模型）；
  3. 参数集对齐参考：cluster_people_threshold 3、cluster_width_expand_ratio 2.5、
     keep_sec 5、repeat_sec 30，页面不再暴露 conf/nms；
  4. 安全帽（旧 4 类）参数集对齐参考：conf_thresh 0.80（未佩戴阈值）、nms 0.70、
     exceed 1、keep 5、repeat 30、crop_ratio 0.70；C++ 在 attr_thresh 未配置时接受 conf_thresh。
- 代价：8 个聚集任务从"零推理"变成每轮 people deep（4 块）推理，loadavg 约 5.8（盒子可承受）。
- 回滚：把 need_people 的 gather 分支去掉即回到"无框"状态。
### ADR-129 算法卡片依赖“参数 code 特征”，改 DB 参数 code 必须同步前端

- 日期：2026-12-11（迭代 102，v1.4.51）
- 背景：`.NET` `GetAlgoModeDropdown` 只返回 id/name，前端靠 DB 参数 code 特征反推算法 code
  （`helmet_3cls_no_helmet* -> helmet`、`cluster_* -> people_gather` 等）。迭代 101 把旧 4 类
  安全帽的参数改名成参考同 key（conf_thresh/keep_sec/repeat_sec）后特征失效，卡片从编辑任务页消失。
- 决定：
  1. `LEGACY_NAME_CODE` 增加 `'安全帽检测' -> 'helmet'`（.NET 名称稳定）；
  2. 增加 `crop_ratio + conf_thresh（且无 helmet_v3_*/safety_jacket_*）-> helmet` 的特征兜底；
  3. 前端目录中该算法的参数 code 与 DB/参考保持同一套 key（conf_thresh/keep_sec/repeat_sec）。
- 约定：以后改 `tb_algo_config` 的 code 时，必须同时检查 `inferAlgoCode()` 的特征与
  `constants/algoConfigCatalog.ts` 的 code，否则卡片会静默消失（不报错）。
### ADR-130 算法卡片参数由前端目录决定，改参数必须同时改三处

- 日期：2026-12-11（迭代 103，v1.4.52）
- 背景：人员聚集卡片仍显示旧的五项参数，而 .NET `tb_algo_config` 已是参考的四项。
  原因是编辑任务页的表单渲染与取值来自 `web/src/constants/algoConfigCatalog.ts`，
  `.NET` 的算法配置行只用于「参数配置」页和任务默认值参考。
- 决定：算法参数要对齐参考时，必须同时改：
  1. `web/src/constants/algoConfigCatalog.ts`（卡片显示的 label/范围/默认值/code）；
  2. `.NET` `tb_algo_config`（参数配置页与新建任务默认值）；
  3. C++ `common.hpp` 的 parse（消费同一个 code）。
  并检查 `AlgoConfigCards.inferAlgoCode()` 的参数 code 特征是否还被打破（ADR-129）。
- 代价：老任务 valueConfig 里会残留旧 code，保存一次即被新目录覆盖；C++ 对未使用的 code 忽略。
### ADR-131 底座依赖规则只允许有一份：models_need_people()

- 日期：2026-12-12（迭代 104，v1.4.53）
- 背景：`apply_pending_config()`（热更新）复制了构造函数的建模型逻辑，`need_people` 判定漏了新加的
  `people_gather` 规则：界面上保存任务后聚集任务的 people 底座被丢掉，画面一个框都没有；
  重启进程又正常，极难排查。
- 决定：把"哪些算法需要人形底座"收敛成唯一的 `Task::models_need_people()`，构造函数与
  `apply_pending_config()` 都调用它；新增依赖规则只改这一处。
- 约定：任何"算法需要底座/前置模型"的新规则，只允许写进 `models_need_people()`，
  不允许在两条路径里各写一份。
### ADR-132 行为算法的参数只保留参考的 14 项（五类阈值 + 烟头尺寸 + NMS + 三时长 + 三开关）

- 日期：2026-12-12（迭代 105，v1.4.54）
- 背景：抽烟/打电话/玩手机卡片缺手部/嘴部阈值与烟头尺寸上限，却暴露了 behavior 分支不使用的
  `conf_thresh`/`exceed_num`，三个类阈值默认值还是 0.50（参考 0.32/0.33/0.34/0.31/0.30）。
- 决定：卡片与 `.NET` 配置统一为参考的 14 项；不再暴露 `conf_thresh`/`exceed_num`
  （`postprocess_behavior` 只按各自类阈值过滤，二者对行为分支无效）。
- 代价：老任务 valueConfig 里残留的 conf/exceed 保存一次即被覆盖，C++ 忽略。
### ADR-133 解码线程卡死必须靠"任务级重建"自愈，且冷却要递增

- 日期：2026-12-13（迭代 106，v1.4.55）
- 背景：测试_1/2 的 RTSP 上游有并发会话限制，重连被拒后 ffmpeg 退出，SAIL 解码线程卡在
  Decoder 构造里（UDP 口都未绑定），任务内没有任何手段能唤醒它。旧看门狗要求网关 pid 非空
  （网关一停就再也不会触发），流监督器 15 分钟阈值且 `fails>=1` 后不再重建 → 只能人工重启。
- 决定：
  1. 帧看门狗：网关缺失也重启；必要时在看门狗线程里直接拉起网关喂数据解锁；
  2. **曾经出过帧**的通道连续 3 分钟无帧 → 置 `self_restart_request_`（从没出过帧的死上游不重建）；
  3. 管理器每 2s 检查并用 `stop()+start()` 重建，全局 30s 限流、单任务 5/10/20/40/60 分钟递增
     冷却，健康 10 分钟后清零；
  4. 流监督器的单次重建保留，作为第二道兜底。
- 代价：真掉线的通道每 5~60 分钟重建一次（dmabuf 约 +40/次，已在 watchdog 的 1000 上限内）。
- 回滚：去掉 self_restart_request_ 的处理即回到"卡死需人工重启"。
### ADR-134 ISC 取流要用原生主码流（transcode=0 + rtsp），不要沿用 Web 预览参数

- 日期：2026-12-13（迭代 107，v1.4.57）
- 背景：`.NET` 下发的 isc:// URL 带 `videotype=h264&transcode=1`（给浏览器播放的转码预览流），
  ISC 平台据此返回 704×576 的转码流；生产盒子用主码流，是 3840×2160。生产/参考平台的实测：
  `rtsp+transcode=0` → hevc 3840×2160；`rtmp+h264+transcode=1` → 704×576。
- 决定：`IscResolver` 默认进入"原生码流模式"：忽略 URL 里的 `videotype`、强制 `transcode=0`、
  协议用 `rtsp`（本机到 1935 无路由）；`AIDETECT_ISC_NATIVE=0` 可整体关闭，
  `AIDETECT_ISC_NATIVE_PROTOCOL` 可改协议。
- 代价：4K 原生流解码量大幅上升（测试_3：0.4MP→8.3MP），已确认盒子余量足够；
  单路如过大可关原生模式或换子码流。
### ADR-135 合流瓦片"过期占位"只允许发生在收到新观众的第一帧

- 日期：2026-12-13（迭代 108，v1.4.58）
- 背景：为避免切回合流时看到几分钟前的旧网格，迭代 102 在每次合成时判定"瓦片超 2s 未更新就画占位"；
  但 4K/重载通道的瓦片渲染偶尔要 2~3.5s（测试_3 `decode gap 3239ms`），于是该格在黑色占位与画面
  之间反复闪。
- 决定：过期占位判定只在 `was_active` false→true 的**第一帧**执行，阈值 5s；之后无论瓦片多旧都
  照常显示（真断流的通道由状态卡提示）。
- 代价：观众离开期间画面可能停在旧帧，切回来第一帧会短暂显示占位（0.1~0.6s）后才恢复。
### ADR-136 告警上报失败必须重试；上报日志要带 video 有无

- 日期：2026-12-14（迭代 109，v1.4.59）
- 背景：`.NET` `ReportAlarmEvent` 偶发 500（其 alarm 上报 worker 忙时 SQLite 写竞争），我们一次失败
  就放弃 → 带视频的那次报告丢失；失败路径又立刻用 `video=""` 上报，库里只剩图片。磁盘上视频其实
  已经生成（`packet ring clip` 成功）。
- 决定：
  1. 第一次上报失败后，后台线程重试 3 次（0.8/1.6/2.4s 退避），不阻塞推理线程；
  2. 上报日志带 `video=yes|NO`，`finalize_video` 打印 `alarm clip ready path bytes`，便于对齐排查；
  3. 失败路径保留（否则该告警完全不上报），但会记录 WARN 并带 video 状态。
- 代价：极端情况下同一告警可能被上报两次（重试成功后旧记录已存在），由 .NET 去重/覆盖。
### ADR-137 ISC 默认不跨 streamType 回退（清晰度优先）

- 日期：2026-12-14（迭代 110，v1.4.60）
- 背景：`start_isc_gateway` 原先在配置码流打不开时自动切到另一路 streamType，测试_3 因此一会儿
  4K（卡顿）一会儿 704×576（流畅），清晰度忽高忽低；用户明确选择"清晰优先"。
- 决定：候选序列只含"配置协议/配置码流 + 另一协议的同码流"；跨 streamType 回退默认关闭，
  `AIDETECT_ISC_STREAM_FALLBACK=1` 可恢复。
- 代价：4K 源缺参数集时通道会黑屏重连（看门狗每 45~60s 重试），不会自动降清晰度。
### ADR-138 预览发布用固定节拍 + 丢旧帧，不跟随解码抖动

- 日期：2026-12-14（迭代 114，v1.4.64）
- 背景：测试_3（4K HEVC）解码只有 ~4-7fps 且会整段停顿，预览"停几秒再连播"；实测生产盒子预览同样
  是 JPEG over WS，但节奏均匀（4K 2.0fps/p50=463ms、720p 5.1fps、合流 10fps）。
- 决定：
  1. 预览由 `pub_loop` 按固定节拍发布最新帧，节拍 = `max(100ms, 实测渲染间隔)`（量化 50ms + 迟滞）；
  2. WS 发送队列只保留最新帧（丢弃旧帧），慢客户端不会看到背靠背的突发；
  3. 合流瓦片直接从源帧缩到 640×360，避免两次 VPP；
  4. 4K 单路预览仍封顶 1080p（生产发的是 4K/2fps，代价是 1.3MB/帧）。
- 代价：慢通道会出现同一帧重复发送（浏览器解码同一张图），带宽按 10fps 上限计；
  4K 通道内容帧率仍受限，但不再"快进"。
### ADR-139 告警片段收尾必须单所有权（infer 线程 vs 解码线程不再并发 finalize）

- 日期：2026-12-14（迭代 116，v1.4.68）
- 背景：`detect()` 在 infer 线程，`save_alarm → finalize_video` 也在 infer 线程；解码线程每帧调
  `finalize_video(false)`，`pending_.ready_ms` 一过就进入同一 `pending_`。两边各 rename、各跑
  `ffmpeg -movflags +faststart` 转码到同一 `.h264.tmp.mp4`、各上报一次 → MP4 moov 损坏（前端 0:00）、
  同秒两条告警行。日志证据：`finalize … size=1478097` 3s 后 `finalize … size=-1` + `already at`，
  `ffmpeg: Unable to re-open … for the second pass`。
- 决定：`PendingVideo` 增加 `finalizing / async_pending / gen`，`finalize_video` 抢 `finalizing`
  所有权后在本线程收尾；`finalize(false)` 只处理 sail dump（`async_pending`），ring/worker 片段由
  `save_alarm` 线程独占；`save_alarm` 另加 `save_alarm_mu_` 串行；同秒文件名冲突加 `_2…`；
  转码临时文件名带序号；上报前用 libavformat 校验（有视频流且时长>0），不可播不写 video。
- 代价：一次告警的转码（HEVC 约 20s）仍占住 infer 线程（不阻塞解码/预览）；`finalize(false)` 对
  ring 片段不再兜底，若 `save_alarm` 线程异常退出可能丢该片段（用校验日志发现）。

### ADR-140 告警上报 500 先按 imgPath 查重再重试（取代 ADR-136 的"直接重试"）

- 日期：2026-12-14（迭代 116，v1.4.68）
- 背景：.NET `ReportAlarmEvent` 是**先插入告警行、再清理旧文件**；`DeleteSystemAlarmEventAsync →
  FileService.Delete` 抛 `ArgumentOutOfRangeException`（`AlarmService.cs:73`），所以它总回 500 但行已入库。
  直接重试因此给每条告警插了第二行（老版本还有并发 finalize 的双重上报，见 ADR-139）。
- 决定：第一次失败后，重试前调 `/aibox/api/Alarm/QueryAlarmPage?taskId=`，按 imgPath（或文件名）匹配最近 20 条，
  命中即视为已上报（日志 `alarm already recorded after 500`），不再 POST；未命中才重试。
- 代价：一次额外查询（仅失败路径）；.NET 的清理 bug 仍在，告警可能显示“上传失败”状态。

### ADR-141 包环窗口按环内实际范围裁剪；pre-roll 不足把缺的秒数补给 post

- 日期：2026-12-14（迭代 116，v1.4.68）
- 背景：冷启动/包环刚重建/短暂卡流时环内没有完整 pre-roll，原逻辑算出的窗口落在环外，片段直接
  `no packet in window` / `deadline`（13:28、15:23 实测无视频）。
- 决定：`write_clip` 把 start/end 夹到 `[ring.front, ring.back]`；写入触发时间 = alarm + max(post,
  pre+post-have_pre)，即缺的 pre 用 post 补齐，片段仍是配置时长；窗口塌缩到一包时退化为用整环。
  片段短于配置 80% 打 WARN；仍从关键帧开始（ADR 旧约：HEVC 中途起播不可解码）。
- 代价：冷启动的片段里告警图不在正中（前置内容不足）；关键帧前置会让实际时长略大于配置（实测 10s 配置 → 11.36s）。

### ADR-142 集团安全云平台用 gcloud://<视频code> 接入，协议前端值 98 存 0

- 日期：2026-12-14（迭代 116，v1.4.68）
- 背景：对接手册要求带 APPID/APPKEY 签名调 `/vic/cms/v1/camera/livestream` 取 rtspUrl；.NET 的
  protocolType 枚举只有 0..5，前端已有 MP4=99（存 0 + 路径）的先例。
- 决定：前端新增“集团安全云平台”(98)，只让用户填“视频code”，地址存 `gcloud://<code>`、protocolType 存 0；
  AI 侧 `gcloud.hpp` 解析/签名/取流，host/APPID/APPKEY 有内置默认（117.88.69.250:9193 / 844000673 /
  内置 key），可用 `AIDETECT_GCLOUD_*` 覆盖；`/channel/probe` 与任务都先 resolve 再走网关+包环；支持 HTTP 与 HTTPS。
- 代价：APPKEY 内置在二进制源码里（与 isc:// 凭证进 DB 同等级暴露）；平台 9193 是明文 HTTP（手册写 HTTPS）。

### ADR-143 空合流组每秒重发占位；任务通道只列 status==1 的任务

- 日期：2026-12-14（迭代 116，v1.4.68）
- 背景：没有任务的合流组没有任何瓦片更新，`dirty` 不再置位，晚到/重连的看客可能看不到画面；
  任务下拉把 55 个任务（43 个已停止）全列出来，实时预览菜单很长。
- 决定：`Aggregator::loop` 在 9 格全空且“1 秒未发”时强制重合成（每秒 1 帧“任务未配置”网格）；
  `current-preview` 用 `Task/GetTaskPage` 的 `status==1` 过滤“任务通道”（合流固定保留），10s 刷新，
  选中项被停用自动切到第一个可用通道；查询失败时保守显示全部。
- 代价：空组合流看客会多收 1Hz 的黑底占位图（约 65KB/s）；任务状态有最多 10s 的显示延迟。

### ADR-144 告警门控的时间哨兵不能用 0 当“开机时刻”（now_ms 是 steady_clock）

- 日期：2026-12-15（迭代 117，v1.4.69）
- 背景：`ModelRuntime::last_alarm_ms` 初值 0 = “从未告警”，但门控写 `now - rt.last_alarm_ms >= report_gap`；
  `now_ms()` 是 `steady_clock`（开机毫秒），开机 < report_gap 时恒 false。多数算法 `最小上报间隔=86400s`，
  盒子重启后 24h 内所有这类算法都不告警（红框照常）。v1.4.68 部署重启暴露；debug trigger 绕过门控所以上一轮没测出。
- 决定：`rt.last_alarm_ms == 0` 显式视为 `INT64_MAX`（从未告警）；`next_report_ms == 0` 的特判保留。其它门控语义不变
  （`report_gap = max(task_gap, algo_gap)`，algo=0 走任务级分钟间隔/每目标只报一次）。
- 代价：无；新增约定：steady_clock 的时间戳字段若用 0 作哨兵，比较前必须显式处理。重启后首轮告警会立刻发（符合预期）。
### ADR-145 告警片段收尾（转码/上报）移到每任务后台线程（v1.4.71，2026-12-15）

- 背景：KI-079 —— 4K HEVC 告警片段 `ensure_browser_mp4()` 软件 HEVC 解码 + h264_bm 转码 108~110s 在推理线程
  同步执行，期间该任务不产生检测；预览在检测 age>5s 时清框，用户看到“大部分时间没有人形框”。
- 决策：ring/worker 片段在 `save_alarm()` 产片后立即交给**每任务一个后台 finalize 线程**（队列保序、串行转码+上报），
  推理线程不等待；异步 `sail::Decoder::dump` 路径保持 decode 线程处理（decoder 所有权）；`join()` 排空队列后退出。
- 代价：告警上报比原来晚（等转码完成）；转码仍占用 CPU（只是不阻塞推理线程）；转码慢时停止任务会等它跑完。
### ADR-146 设备性能瓶颈提示：AI 容量接口 + Web 非阻塞告警（v1.4.72，2026-12-15）

- 背景：用户在 27~28 任务或提高算法数量/检测频率时超过盒子解码/推理/CPU 能力会逐渐变卡（内容时滞、掉帧）；
  需要在“增加任务/算法”时提前提示，但不限制用户配置。
- 决策：AI 侧新增 `GET /capacity/estimate`（当前指标 + 预测；阈值可用 env 覆盖；解码按 1080p@25 等效 32 路，
  推理按当前 TPU%/实例数斜率预测，CPU/load/dmabuf/RSS 用实测值）；Web 直连 AI 9000 端口（同 JWT 密钥 + CORS，
  不经过 .NET，避免改厂商 API），任务页显示负载标签，编辑/新增页显示当前负载与 `n-alert`，保存/启动前弹确认框
  （“仍要保存/仍要启动”）；不限制保存/启动。
- 代价：预测为经验值（新任务默认按 1080p@25、低帧率源按 10fps、推理斜率用当前均值）；阈值需按现场标定；
  AI 端口需从浏览器可达（当前 206.25 已可达，通道管理页早已直连）。
### ADR-147 状态错误短标签 + 告警图渲染前同步目标状态 + 离散 UI 统一深色主题（v1.4.74，2026-12-16）

- 背景：用户反馈三处 UI 问题：长错误文本溢出状态列；告警图（重复告警）仍是蓝框；性能确认框白底与深色站风格不一致。
- 决策：
  - 状态列只显示短中文标签（GCLOUD/RTSP 分类），完整错误放在 `title` 悬停提示；表格状态列用 `.status-cell`
    （max-width + ellipsis）兜底，任何情况下不溢出；不放宽操作列、不改表格整体布局。
  - 告警图不改变渲染语义（红=已确认、蓝=pending），而是在 `save_alarm()` 渲染前用 `sync_alarm_flags()` 从 `rt.targets`
    同步目标状态到检测副本，确保告警图与预览一致。
  - 性能确认框不另造弹窗组件，而是给 `createDiscreteApi` 传与 BI 页相同的 `darkTheme + biTheme/theme.json` 并加
    `Dialog` 深色覆盖，使全站 `window.$dialog/$message/$modal` 与深色风格一致（其它离散弹窗自动一致）。
- 代价：状态列只显示短标签（详细错误需 hover 看 title 或看插件日志）；`sync_alarm_flags` 用 IoU/中心距离匹配（与
  `update_alarm` 同规则），pending 目标在告警图里仍按设计画蓝；Dialog 覆盖只影响离散 API，`n-modal` 继续用各页主题。
### ADR-148 任务状态以后端 DB 为准：30s 停止护栏 + drift-stop（v1.4.75，2026-12-16）

- 背景：StopTask 竞态导致刚停用的任务被 AI reconcile 用旧快照重新启动，且无机制纠正"AI 在跑、后端已停"的漂移（KI-082）。
- 决策：
  - 仍以 .NET DB 的 `GetTaskPage.status` 为期望状态（reconcile 启动 status=1）；不改成 AI 自主保持运行。
  - 30s 停止护栏只影响 reconcile 驱动的启动，后端显式 `/task/start` 不受影响，覆盖"先 AI stop、后 DB 写 2"的窗口。
  - reconcile 增加 drift-stop：停止"运行中但后端 status≠1/已删除"的任务；对启动 <10s 的任务宽限，避免后端 StartTask 先调 AI
    时被误停；后端列表为空（请求异常）时不做 drift-stop。
- 代价：停用后 30s 内不会主动重新拉起"后端仍显示 1"的任务（若后端写库失败最多延迟 30s 恢复，正确性优先）；漂移任务最迟约
  10~12s 自愈；每 2s 多一次 map 比对（82 个任务，开销可忽略）。
### ADR-149 抽烟打电话检测按 behavior_enable_* 过滤并按触发行为上报告警类别（v1.4.76，2026-12-17）

- 背景：behavior.bmodel 的行为检出没有尊重三个行为开关：只开抽烟时仍会输出“玩手机”目标（甚至触发告警），且告警
  `report_content` 固定取模型默认“抽烟”，导致告警类别与图片不一致（KI-083）。
- 决定：在行为裁剪分支按启用开关选优先级最高的行为（抽烟>打电话>玩手机），未启用行为不生成目标、不画部件框；
  `save_alarm` 增加 `alarm_type` 参数，smoking_call 用触发目标的 label 作为 `report_content`（其它算法仍用 spec 默认）。
  `tb_alarm_type` 为 smoking_call 配齐 抽烟/打电话/玩手机 三类，类别按 code 匹配。
- 代价：只开部分行为时，被关闭行为的部件框（手机/拨打等）也不显示；阈值配置需同步维护新增类别（已做）。

### ADR-150 「其他配置」三表清理与阈值配置重构——阈值配置成为算法参数初值单一来源（v1.4.76，2026-12-17）

- 背景：三表里残留 6 个 `*_our`（另 人数监控（人头）/人员聚集（密度图）已不可用），阈值配置仍按旧的 conf_thresh/nms 参数集，
  且首页/新任务页读的是前端目录默认值而不是阈值配置 → 初始化值对不上。
- 决定：
  - 用 vendor Delete API 软删算法模式/告警类别，直接 SQL 处理 `tb_algo_config`（无增删 API）；阈值配置按
    `algoConfigCatalog.ts` 重建 6 个算法的全部参数（含 4 个人员底座参数），删除旧代码/旧参数。
  - 仍被历史告警引用的同名告警类别（未穿反光衣/未戴安全帽/人员聚集）改归属到新算法而不是删行，保住历史告警类别显示；
    真正删除的只有旧算法专属类别（抽烟行为/未穿救生衣）与旧的合并类别（抽烟/打电话）。
  - `AlgoConfigCards` 在任务无保存值时取 DB 阈值配置初值（人员底座同样），无 DB 行才回退目录默认；`inferAlgoCode` 共用。
  - 阈值配置 UI 按“人员底座 + 每算法卡片”重构，数值/开关控件来自目录（min/max/step/unit/help）。
- 代价：清理后旧类别历史告警（约 1924 条）不再计入首页“警告类别比重”（但“任务警告比重”仍计入全部历史告警）；阈值配置
  仍依赖页面手工保存，DB 改动是直接 SQL 维护。

### ADR-151 首页展示修复：告警图片统一解析、任务警告比重 top8+其他、设备标识取主机 MAC、预览看门狗要求连续观看者（v1.4.76~78，2026-12-17）

- 背景：首页现场告警图片拼成 `/aibox//data/...` 404；任务警告比重把 39 个任务全画在 370px 图上文字重叠难读；
  “设备标识”显示的是 aibox-api 容器网桥 MAC；预览看门狗在看客断开>2min 后重连会用过期 pub_age 误回收进程。
- 决定：告警图片复用 alarm-preview 的 `resolveAlarmMediaUrl`；任务警告图改为前 8 + 其他（N 个任务）横向柱并浅色坐标；
  `.NET HomeBasicInfo` 不能改，改由 AI `/get_occupancy` 暴露 `device_mac`（host eth0）, 首页优先显示；`main.cpp` 看门狗仅在
  上一 30s tick 也有观看者时才按 pub_age 回收；警告类别配色扩到 8 色、图例自适应，首页初始化顺序改为先 HomeBasicInfo 后 GetOccupancy。
- 代价：设备标识依赖浏览器直连 AI 9000（失败回退 .NET 容器 MAC）；看门狗回收判定最多晚 30s，但避免误杀。
### ADR-152 工作区为唯一最新源码区，盒子部署源码统一到 /data/CT/project/ai/gh-aibox-src、模型移入该目录（2026-12-17）

- 背景：盒子存在 `gh-aibox-dev-src/gh-aibox-dev`、`gh-aibox-dev`、`gh-aibox-v1.0.0.tar.gz` 等多份旧副本，以及 108 个
  `aidetect:*` 旧镜像；`web/`/`docs/` 在盒子上长期落后于工作区，容易误用旧路径/旧镜像；磁盘紧张（/data 已用 55G/102G）。
- 决定：
  - 最新完整源码只保存在本机工作区 `gh-aibox-dev`（git，推 GitHub main）；盒子上只保留一份部署/测试源码
    `/data/CT/project/ai/gh-aibox-src`，与工作区跟踪文件同步（`git archive` 覆盖）；`env/sdk`（编译 SDK）、`build/`、
    `docker/lib|fonts`、`models/` 属盒子本地生成/数据，不进入 git。
  - 部署模型从 `/data/CT/project/ai/models` 移到 `/data/CT/project/ai/gh-aibox-src/models`；容器内仍挂载为 `/models`
    （`deploy_image.sh`、`docker/docker-compose.yml` 已改），`/data/CT/project/ai` 只保留 `gh-aibox-src`、`inference`、`test`，
    旧目录 `gh-aibox-dev-src`、`gh-aibox-dev`、`aibox-proxy-68`、`bin`、`labels_new`、`leftover_src_20261119`、
    `models.bak_before_68deploy` 删除。
  - Docker 只保留运行镜像与基础镜像：`aidetect:v1.4.78`、`aibox-api:latest`（.NET 运行镜像兼 AI 镜像 `FROM` 基础）、
    `nginx:1.27.0`、`mcr.microsoft.com/dotnet/aspnet:8.0`、`mcr.microsoft.com/dotnet/sdk:8.0`；历史 `aidetect` tag 与悬空镜像
    不再保留（需要回滚时从对应 git tag 重建）。
  - 工作区保留 `.toolchains`（Node 构建链）与 `.work`（部署/测试脚本、Playwright、备份、截图）；其余非项目目录
    （`.idea`、`3`、`edgeproj`、`gh-aibox-main`、`ghidra_*`）清理。
- 代价：盒子绝对路径约定变化，历史脚本/旧文档中的 `/data/CT/project/ai/models`、`gh-aibox-dev-src/gh-aibox-dev` 失效
  （当前生效文档与部署脚本已更新；DECISIONS/PROGRESS 历史记录保留原路径）；源码树包含 `models/` 后需在 `.dockerignore`
  排除 `models/`（同时保留 `build/` 以便 Dockerfile COPY 编译产物）；旧镜像不保留。
### ADR-153 告警媒体上报相对 DATA_ROOT + 无视频 no-video.mp4 标记；保存天数清理由 .NET 按天负责、AI 侧 purge timer 兜底（v1.4.79，2026-12-17）

- 背景：参数“告警记录保存天数”(`RecordKeepAlarmInfo`) 的 DB 清理一直生效，但物理图片/视频从不删除（26GB 堆积、9753 个 >30 天文件）：
  AI 上报绝对路径与 .NET Storage root(`/app/wwwroot`) 不匹配，且约 5% 告警 `video_path=''` 使 `PathUtils.Combine(root,"")`
  抛 `ArgumentOutOfRangeException` 中断清理循环。厂商 .NET 镜像无法在本机重建；文案“默认1000条”为旧残留，无按条数逻辑。
- 决定：
  - AI `task.hpp` 新增 `report_media_path()`，上报相对 `DATA_ROOT` 的 `image`/`video`（`<task>/<model>/img|video/<file>`）；无视频上报
    不存在的相对标记 `no-video.mp4`，避免空路径异常；前端详情对该标记显示“无视频”。
  - 迁移 25 的 `tb_alarm`（7590+7 行绝对→相对、1156 行空 video→标记、4 条参数描述改准确）；历史前端仍兼容旧绝对路径。
  - 保留 .NET 的按天 DB+文件清理为新告警的主动机制；另有 `tools/purge_orphan_media.py` + 每日 systemd timer 兜底清“>N 天且未被
    tb_alarm 引用”的孤儿媒体以及旧 `video_transtation`/`log`（跳过 `.state`）。不实现“1000 条”上限（会与 30 天天数并存并误删）。
- 代价：DB 存的媒体路径格式从绝对变相对（老前端/外部消费方需兼容）；DB 出现 `no-video.mp4` 标记；定时器会直接删文件，需确保
  DB 引用判断正确；.NET 仍只在新告警入库时清理 DB（无新告警时依赖 purge timer 清文件、DB 行由 .NET 后续触发）。

### ADR-154 盒子源码/模型/告警存储统一在 /data/CT/project/ai/gh-aibox-src；整套覆盖部署到 10.10.206.68 且 68 暂不启动任务（2026-12-17）

- 背景：25 与 68 都要用同一套最新代码/配置；原布局 models、inference 与源码分离，Docker 历史镜像/旧拷贝多；68 网络受限导致拷贝来的
  gcloud/ISC 任务无法取流，且与 25 同时跑会占流。
- 决定：
  - 25 与 68 的 `/data/CT/project/ai` 都统一：源码 `/data/CT/project/ai/gh-aibox-src`（git archive 同步跟踪文件）、
    `gh-aibox-src/models`、`gh-aibox-src/inference`（容器内路径保持不变，仅宿主机绑定改）；25 顶层旧散落文件、68 旧 `gh-aibox-dev`/
    旧 inference/旧 Docker 全清；68 从 25 直连 ssh 导入 `aibox-api:latest`/`nginx:1.27.0`、源码 tar、配置 DB；AI 镜像在 68 本机重编译构建。
  - 68 配置 DB 从 25 复制后清 `tb_alarm`/`tb_task_logs`（不迁告警事件），任务全部 `status=2` 不启动；.NET 容器用
    `AITask__BaseUrl=http://10.10.206.68:9000/` 覆盖镜像内 10.10.206.25 地址（验证 GetOccupancy 正常）。
  - 不动 25 的任务与运行；不由 68 经 25 转发网络（用户决定）；68 网络问题按 KI-088 交网络侧处理。
- 代价：68 目前无运行中任务、无告警；两盒不要同时跑同一批源；68 的 netplan/策略需网络侧确认；`.dockerignore` 必须持续忽略
  inference/models/web 等大目录（曾因把 27GB inference 打进 build 上下文卡住）。
### ADR-155 告警媒体独立为 gh-aibox-src/alarm_events；inference 作为老项目目录保留在原位置（2026-12-17）

- 背景：2026-12-17 上午把整个 `/data/CT/project/ai/inference` 移进了 `/data/CT/project/ai/gh-aibox-src`，但 `inference` 实际是旧 Python
  服务目录（ai_package/app.py/main.py/install_env.sh/log），只有 `save/` 与 `video_transtation/` 是当前告警媒体；需求方要求
  `inference` 放回原位置、告警事件另放 gh-aibox-src 新建目录。
- 决定：老项目 `/data/CT/project/ai/inference` 放回原位置（不参与新部署；68 从 25 复制）；告警图片/视频与临时片段独立到
  `/data/CT/project/ai/gh-aibox-src/alarm_events/{save,video_transtation}`；容器内挂载路径保持不变（`/data/CT/project/ai/inference/save`、
  `video_transtation`，.NET `/app/wwwroot`），只改宿主机绑定；`docker-compose`、`.work/deploy_image.sh`、`.work/deploy_aibox_api.sh`、
  `.work/deploy_fresh_aidetect.sh`、新增 `.work/recreate_aidetect.sh`、`tools/purge_orphan_media.py` 默认值同步；`.dockerignore`/
  `.gitignore` 忽略 `alarm_events/` 与 `inference/`。无 AI/后端代码或镜像变化（仍 v1.4.79）、DB 相对路径与前端不变。
- 代价：目录名多一层（alarm_events）；老项目目录与告警目录分离，`.work` 脚本与工具需继续按新默认路径维护；`.dockerignore` 必须保留
  `alarm_events/` 以免 16GB+ 告警文件进入镜像构建上下文。
### ADR-156 告警目标状态每帧/匹配前按 TTL 清理，过期目标不得参与匹配（v1.4.80，2026-12-18）

- 背景：`update_alarm()` 用 `dets.empty()` 提前 return，把 target TTL 清理留在函数末尾，且部分裁剪分支只在有检出时调用它；
  导致无检出期间 confirmed/pending 目标长期存活。人离开很久后再在同一区域出现，会命中旧 confirmed 目标走重复告警分支
  （alarm_due 已到）或累计旧 first_seen，直接绕过“持续确认 keep”（实例：集团压测任务_19 16:55:40，keep=5s，人出现约 2s 即告警）。
- 决定：抽出 `prune_alarm_targets()`（confirmed TTL 2s；pending TTL = max(3s, keep+grace+1s)）；每帧在裁剪算法前对所有非 base
  模型清理一次；`update_alarm()` 在 ROI 过滤后、`dets.empty()` 判断前先清理再匹配。匹配只针对仍存活的目标；保持原 keep 语义：
  目标连续（允许不超过 TTL 的短间隔）存在 ≥keep 才确认；confirmed 目标离开 >2s 后重新出现须重新计时。
- 代价：稀疏检出（间隔超过 confirmed 2s / pending TTL）的重复告警会减少（符合参考语义）；每帧多一遍很小的目标列表清理。
### ADR-157 告警片段时钟对齐真实时间；关键帧取最近；post 按回溯比例缩放（v1.4.81，2026-12-19）

- 背景：所有告警视频告警前占比远大于告警后（见 KI-074）。根因是包环 DTS→墙钟锚定在 avformat 探测后的首包，
  把探测缓冲的 2~4s 算成未来时间（环时间超前）；`request_clip` 按环时间等 post，真实提前结束；另外起播键帧取
  “≤alarm-pre 的最后关键帧”多出一个 GOP，且环内 pre 裕量只有 2s，GOP 大时 fallback 从起点之后起播。
- 决定：
  1. 包环时钟实时跟随真实到达时间：`skew=now-wall_ms`，≤60ms/包 slew `wall0_ms_`，同步移动环内 wall 时间戳
     （不跳变，保 DTS 间距）；取消“按环时间等 alarm+post”的假设，改为等 `clip_end_for()` 计算出的结束点。
  2. `choose_clip_start()`：取最接近目标 pre 起点（alarm-pre）的关键帧，且距 alarm 锚点 ≥1s；回退顺序为锚点前
     最后关键帧 → 起点后首个关键帧 → 起点后首包（保证不裁掉告警帧）。
  3. `clip_end_for()`：`post_actual = pre_actual × post_/pre_`；告警图落在配置的 pre/(pre+post) 位置；环 keep 改为
     pre+post+6s 以容纳关键帧对齐与加长后的 post；冷启动/短环按可用 pre 等比缩短。
  4. `AIDETECT_ALARM_BIAS_MS` 允许负数；默认 0；deadline 3×窗口+15s。
- 代价：流拷贝必须从关键帧起播，总时长不再固定为 videoDuration，随 GOP 在约 ±GOP 范围变化（实测 10s/0.5、
  4s-GOP 源为 6.8~13.6s）；比例精确优先。若必须同时 10s+精确比例，需要对首 GOP 重编码或用 MP4 编辑列表裁剪
  （未做）。解码/推理排队残差约 0.3~0.7s（BIAS_MS 可标定）。
- 取代：ADR-141 的后半段（缺 pre 补 post、片段仍配置时长）；其“夹到环内、从关键帧起播”原则保留。
### ADR-158 aibox-api 卡死恢复与防复发：清理无效 report_address、API 日志轮转、aibox-api watchdog（2026-12-25）

- 背景：25 任务管理页一直转圈，排查确认 `aibox-api` 进程在、端口 1001 在听、DB 可读写、CPU/磁盘正常，但所有 HTTP
  （含 /swagger、/health、/aibox/api/*）无响应，`docker restart` 即恢复；未取得 .NET 线程堆栈，死锁触发点未明。
  同时发现 40 个任务 `report_address='1'`，告警上报 worker 无限重试 3341/1062 条告警（25/68），日志 1.1GB/409MB，
  且 12-17 重建容器时没有 `--log-opt`（KI-061 复发）。
- 决定：
  1. `deploy_aibox_api.sh` 固定带 `--log-opt max-size=100m --log-opt max-file=3`；重建容器不得省略。
  2. 清空所有非 `http(s)://` 的 `report_address`（任务与告警）；告警上报在配置有效 URL 前不启用。
  3. 新增 `tools/aibox_api_watchdog.{sh,service,timer}`：60s 探 `127.0.0.1:1001/api/User/UserInfo`，任何 HTTP 码算活；
     连续 3 次 `000` → `docker restart -t 10 aibox-api`；25/68 都安装。
- 代价：API 再次 `000` 时最多 3 分钟由 watchdog 自动重启（页面短暂不可用）；清空 report_address 的任务不再尝试上传告警
  （此前因非法 URL 从未成功）。恢复上报需在任务里填写完整 URL。
- 关联：KI-061；本次 API 卡死根因未完全定位，watchdog 为兜底。
### ADR-159 告警上报按生产协议实现：全局 ServiceUpload 上传视频 → 任务 report_address 上报生产 JSON；VideoId 持久化在 tb_alarm.video_id（2026-12-29）

- 背景：原 `.NET AlarmReportingWorker` 只 POST 旧 DTO（`AlarmId/TaskName/ChannelName/ImageBase64/VideoBase64` 等），不符合生产盒子与接收端协议。生产反编译（`AlarmUploader/UploadJob/DefaultReporter/AlarmBean::toJson`）确认：先上传视频拿 `VideoId`，再向任务 `MetadataUrl`（UI“上报地址”）POST 生产格式告警 JSON；接收端文档要求 `media.mediaName=设备码`、`result.type=ai_type`、`videoFile=videoId`、`imageDataLabeled=标注图 Base64`、`localLabeledPath` 唯一带后缀。
- 决定：
  1. 参数配置新增全局参数 `ServiceUpload`（文件服务器 HTTP 地址，所有任务共用，默认空），参数页支持字符串编辑/清空；任务 `report_address` 继续按任务配置。
  2. 重写 `AlarmReportingWorker`：视频存在时先 multipart 上传（字段 `TaskSession/BoardId/BoardIp/GBTaskChnId/SipBTaskChnId/UniqueId/GBDeviceId` + `video` 文件）→ 校验 JSON `Result.Code==0` 且 `VideoId` 非空；再 POST 生产格式 JSON（标注图 Base64 作 `ImageDataLabeled`、`VideoFile=videoId`、`Media.MediaName`、类型码/Summary/Description/时间等）；HTTP 200 + 响应 code 0 判成功；失败按 `AlarmReportRetryIntervalSeconds` 重试。AI 的 `no-video.mp4` 标记（文件不存在）按无视频处理：跳过视频上传，`VideoFile` 传空字符串。
  3. `tb_alarm` 增加 `video_id` 持久化 `VideoId`，重试时复用，避免每次重传视频；启动时 `EnsureAlarmReportSchema` 幂等加列/插入 `ServiceUpload` 参数行（旧库兼容）。
  4. 告警类别→生产类型码映射：未佩戴/未戴安全帽→NoHelmet；未穿反光衣（反光服）→NoVest；抽烟/抽烟行为→Smoking；打电话→Calling；玩手机→Playing；人员聚集→PeopleGather；未穿戴/未穿救生衣→BoatNoLifeJacket；工作服/工装/工服/制服→NoSuit；组合“抽烟/打电话”默认 Smoking；已是生产码则原样；未知类别返回失败并重试（需补映射）。
  5. 媒体名：ISC `cameraIndexCode`、gcloud `gcloud://<code>`、其它回退 `tb_channel.code`（接收端 `tb_video_device.code` 不匹配时会失败重试）。
- 代价/边界：图片仅上报标注图（`img_path`，AI 保存的带框图）；无原图/相对框/证据附件；`report_address` 为空的旧 pending 告警不上报；非法 URL 直接标记失败（避免旧版无限 POST）；未知类别/非 ISC/gcloud 通道可能持续失败重试；测试用真值 URL 已按用户要求清空。
- 关联：ADR-158（非法 report_address 清理与日志轮转）；KI-093（边界）/KI-094（镜像重建覆盖 appsettings 的坑）；`Api` 改动同时影响 `UpdateParamConfigRequest`（空值允许）。
### ADR-160 任务上报地址改为选填：留空只记录告警不上报；清空任务地址时清理告警行旧地址（2026-12-29）

- 背景：用户要求任务配置“上报地址”非必填；没有填入时告警只在告警预览记录，不进行外部上报。
- 决定：
  1. 前端任务编辑页移除 `reportAddress` 的 `required` 规则（保留非空 http(s) URL 与 255 字符校验），占位提示明确“选填，留空仅记录告警不上报”。
  2. `.NET AlarmReportingWorker` 以任务当前 `report_address` 作为有效上报地址；任务当前地址为空时跳过该告警（保持其状态不变），并清空告警行历史遗留的 `report_address`，防止清空任务地址后旧 pending/failed 告警继续外发。
  3. 告警入库、告警预览展示逻辑不变：没有上报地址的告警仍写入 `tb_alarm` 并可在告警预览查看。
- 代价/边界：清空任务地址后历史待上报告警不再上报，且之后重新填写地址只影响后续新告警（旧告警行的地址已清空）；`ServiceUpload` 为空时纯记录告警也不受影响。未改 C++/AI 镜像（仍 v1.4.81）。
- 关联：ADR-159（告警上报生产协议）；FR-42。
### ADR-161 RTSP 本地转流 `/live/<设备码>_<流号>` 的 mediaName 取路径设备码（v1.4.84，2026-12-29）

- 背景：测试_1 用本地转流 `rtsp://10.10.206.107:8554/live/11000000021322002057_0`，`tb_channel.code` 是内部测试码 `sdvfsffvs5c4s65c1s6c1`；告警上报第二步 `UploadVideoWarningData` 的 `media.mediaName` 必须是平台 `tb_video_device.code`，旧逻辑回退 channel.code 导致接收端返回 500（视频上传本身已成功并写入 video_id）。
- 决定：`AlarmReportingWorker.ResolveMediaName` 在 `cameraIndexCode`、`gcloud://<code>` 规则之后、`tb_channel.code` 回退之前，对 RTSP 路径 `/live/<设备码>_<流号>` 且设备码为 ≥16 位纯数字、流号为纯数字时，取路径中的设备码作为 mediaName。测试_1 → `11000000021322002057`，测试_2 → `11000000021322001763`。
- 代价/边界：该规则只识别本地转流的 `/live/<数字设备码>_<流号>` 形态；其他 RTSP/本地 MP4 仍回退 `tb_channel.code`，平台无对应设备时仍会失败重试。无需修改 channel 数据或接收端。
- 关联：ADR-159；KI-095；FR-43。

### ADR-162 通道“监控编码”统一为生产语义“相机编号”：tb_channel.code = MediaName = 平台设备码；worker 直接取 channel.Code（v1.4.85，2026-12-29）

- 背景：生产盒子 UI“相机编号”（cameraNumber）绑定通道 `MediaName`，告警上报 `Media.MediaName` 必须等于接收端 `tb_video_device.code`。我方 UI“监控编码”实际是 `tb_channel.code`（内部编号，如 25K `e14c65w1c6we5c1xwe6cweec`、测试_1 `sdvfsffvs5c4s65c1s6c1`），与生产相机编号（25K `f72a1af7a1b843bda1435f7f5611e80f`、测试_1 `11000000021322002057`）不一致；原 worker 只能按地址推导设备码，曾出现 500。
- 决定：
  1. `tb_channel.code` 语义改为“相机编号”（等同生产 `MediaName` / 接收端 `tb_video_device.code`）。两盒所有通道按生产逻辑迁移：ISC `cameraIndexCode`、`gcloud://<code>`、RTSP `/live/<≥16位纯数字设备码>_<纯数字流号>` 取设备码，其它（无平台码的 RTSP/本地 MP4）保留原 code；迁移工具 `tools/migrate_channel_camera_numbers.py`（默认 dry-run，`--apply` 才写库）。
  2. `AlarmReportingWorker.ResolveMediaName` 直接返回 `channel.Code`（trim），删除地址推导逻辑；`Media.MediaName` 与通道相机编号严格一致。相机编号为空则上报失败并提示“通道相机编号为空，无法确定 Media.MediaName”。
  3. 前端通道管理：列表列标题、新增/编辑表单 label/placeholder/校验与类型注释统一为“相机编号”；通道编辑时仍不可修改 code（与生产一致）。
  4. 允许“一机多通道”共享同一相机编号：移除 `ChannelController` 对 `Code` 的唯一性校验（保留通道名称唯一），不新增 DB 唯一索引。迁移后 3 组重复属预期。
- 代价/边界：25 个无平台设备码的 RTSP/本地 MP4 通道保留原内部编号，上报时 `MediaName` 等于原 code；若接收端无对应设备仍可能失败，需后续人工补平台码。新建/编辑通道必须填相机编号。历史 ADR-159/161 的地址推导规则仅作历史记录，不再在运行时使用。迁移前备份 `data.db.bak_cameranumber_20261229_25/68`。
- 关联：ADR-159、ADR-160、ADR-161；FR-44；KI-096；CONVENTIONS。

### ADR-163 反光衣裁剪统一为整人框（对齐 aibox-model-web v0.5.1）：vest 固定 crop_ratio=1.0，移除前端 crop_ratio 参数（v1.4.86，2026-12-29）

- 背景：演示平台 `test/aibox-model-web` 迭代 30 / v0.5.1 依据生产 `libEdgeSystem.so` `PeopleAttributeMethod::boxesCropPolicy`（0x17f97d0）的 RE 结果：位 4（抽烟打电话）才做“整宽+上半 50%”，位 5（反光衣）走 0x17f98c0 直接拷贝源框 `cv::Rect`，整人框进 224×224 分类；平台 `detector._run_vest` 固定 `crop_ratio=1.0`，`algorithms.py` 的 `vest` 去掉 `crop_ratio` 参数，旧 `config.json` 字段被 `normalize_config` 丢弃。
- 决定：
  1. `src/task.hpp` 新增 `effective_attr_crop_ratio(spec_name, configured)`：`vest` 恒返回 `1.0f`（整人框，不做顶部裁剪），不读取 `rt->config.crop_ratio`；旧 `helmet` 保持默认 `0.70f` 顶部裁剪、低于阈值再用整人框回退；其它 AttrClassifier 仍默认 `0.50f`。启动日志改为打印有效裁剪并标记 `vest crop=1.000000(whole-person)`。
  2. `web/src/constants/algoConfigCatalog.ts` 的 vest note/desc 改为整人框并去掉 `crop_ratio` 参数（AlgoConfigCards 只按目录参数生成 valueConfig；新保存任务不再带该 code）。`src/server.hpp` 的算法目录本来就无 vest `crop_ratio`，仅补充整人框说明；`src/model.hpp`/`src/common.hpp` 注释同步。
  3. 不做 DB 迁移：两盒 `tb_algo_config` 中 vest `crop_ratio=0.5` 行（id `20a17df5-2685-41d0-ae62-a64a82a286b1`）和旧任务 `tb_task_algo.value_config` 里的 crop_ratio 保留但运行时忽略，等价于平台 `normalize_config` 丢弃旧 config 字段。旧 helmet 的 crop_ratio 行（`31a7164c-318e-482b-b8e7-2ef437f9ba97`，0.7）继续生效。
  4. 两盒编译并部署 AI 镜像 `aidetect:v1.4.86`（25 `9c7a8a36a847`、68 `5aba41d10836`），前端同步重构建部署；旧容器 `aidetect_prev`（v1.4.81，restart=no）与旧镜像保留回滚。
- 代价/边界：旧 `crop_ratio` DB/任务值会继续被 API 返回给旧客户端，但 UI 不再展示、vest 运行时忽略；`vest` 始终整人框，不能再按任务调整裁剪比例（与平台 v0.5.1 一致）；旧 helmet 行为不变。本决定取代 ADR-101 的“反光衣上半身 50% 裁剪”和旧前端 vest crop_ratio 参数口径，恢复 ADR-099 的整框裁剪语义；与 ADR-103（口径以平台为准）、ADR-104（前端参数目录）一致。
- 关联：ADR-099、ADR-101、ADR-103、ADR-104；FR-45；KI-097；`docs/ALGORITHM_PARITY.md` §2.2/§6。

### ADR-164 API 配置加载顺序：环境变量必须在部署 JSON 之后生效；AITask:BaseUrl 指向本盒 AI（v1.4.87，2026-12-30）

- 背景：206.68 启动新任务“南航1期2地块-出入口(西)1-球机”报“更新任务状态失败”。68 API 容器 env `AITask__BaseUrl=http://10.10.206.68:9000/`，但 `ProgramExtensions.AddProgramExtensions` 在 `WebApplication.CreateBuilder` 已注册环境变量之后又加载部署保留的 `appsettings.json`/`appsettings.Production.json`（内含 `AITask:BaseUrl=http://10.10.206.25:9000/`），JSON provider 最后生效，导致任务启停实际请求 25 AI。25 AI 的 `AIDETECT_CONFIG_BASE=http://10.10.206.25`，回 25 数据库拉不到只在 68 的新任务，25 API 抛“任务不存在”500，AI 返回“拉取任务配置失败: backend code 500”；前端又只显示通用“更新任务状态失败”。
- 决定：
  1. `ProgramExtensions.AddProgramExtensions` 在 `AddJsonFile(...)` 之后重新 `.AddEnvironmentVariables()`，使部署脚本注入的 `AITask__BaseUrl=http://<盒子IP>:9000/` 等环境变量拥有最高优先级；启动时打印 `[startup] AITask:BaseUrl=...` 便于核对。
  2. 继续保留旧镜像的部署定制 `appsettings*.json`（数据库路径等，见 KI-094），不把它们改成硬编码单个盒子 IP；每盒差异统一走部署 env。
  3. 前端任务启停失败时读取 `error.data.message` / `error.message` 显示服务端真实错误，只有取不到详情时才回退为“更新任务状态失败”。
  4. 两盒 API 重建为 `aibox-api:taskstartfix_20261230`（25 `19a885c66cf4`、68 `f1d7053590d1`），旧 v7 保留 `aibox-api:pre_taskstartfix_20261230`；前端同步重构建部署（备份 `dist.bak_iter99_20261230_085642/085643`）。未改 AI 镜像。
- 代价/边界：环境变量现在对所有同名配置项都有最高优先级；这是多盒部署的正确语义。若未来有人移除 `.AddEnvironmentVariables()`，68 会再次回退到 appsettings 中的 25。25/68 的 `appsettings.json` 仍含 25 的旧值但不影响 AITask 地址。启动/停止实测成功，但该摄像头 ISC 源 `10.10.69.250:554/openUrl/rwaU3yo` 返回 DESCRIBE 500，属上游取流问题（KI-098），不是 API 路由问题。
- 关联：ADR-158（API 部署与日志轮转）、KI-094（保留部署 appsettings）、KI-098；FR-46；`docs/CONVENTIONS.md`。

### ADR-165 看门狗恢复网关后必须重建 AlarmRingRecorder；告警视频 ring=off 根因与修复（v1.4.88，2026-12-30）

- 背景：68 的“南航1期2地块-出入口(西)1-球机”在 09:02 启动后因 ISC 长时间 500，09:18:26 才由 frame watchdog 线程拉起网关；而 `start_recorder()` 只在 `run_single` 的正常网关成功分支执行。看门狗路径绕过后 `recorder_` 一直为空，09:29:38 告警时 `alarm clip rc=5 ring=off multi=0 nodump=1`，`dump_in_worker` 重新打开一次性 ISC openUrl 又遇 DESCRIBE 500，最终 `video_path=no-video.mp4`（告警图片和上报正常）。
- 决定：
  1. 帧看门狗成功拉起网关后设置原子标记 `recorder_restart_pending_`；解码线程在 `decoder_->read` 返回成功帧后、调用 `finalize_video/process_frame` 之前消费标记并执行 `restart_recorder()`。无论 `recorder_` 是不存在（首次看门狗恢复）还是旧 ring 指向旧 UDP 端口，都会重建。
  2. 正常网关启动的 `start_recorder()` 和 soft reconnect 的 `restart_recorder()` 保持不变；该修复不改变告警图片、检测、上报协议或 ISC 解析逻辑。
  3. 两盒构建并部署 `aidetect:v1.4.88`（25 `d76903ad782a`、68 `1c33aee64080`），旧容器 `aidetect_prev` 保留 v1.4.86 回滚。API/Web/数据库未改。
- 验证：68 目标任务恢复后 `alarm packet ring started`，10:03:53（vest）与 10:04:00（helmet_v3）新告警均 `alarm clip rc=0 ring=on`，数据库 `video_path` 指向真实 MP4 且 ffprobe 正常（1.90MB/13.36s、1.47MB/10.16s）；25 `reconcile started=21 failed=0`。历史 3 条 no-video 告警无法回填。
- 代价/边界：看门狗每次成功恢复网关都会触发一次 recorder 重建（首个恢复帧之前完成）；该时刻之前的历史告警不会补视频。另发现 `IscResolver` 的 ISC previewURL 缓存 30 分钟（`isc.hpp`），网关被强杀后可能复用失效 openUrl 导致 DESCRIBE 500，需重启 AI 清缓存/等待 ISC 会话释放；该缓存问题作为 KI-100 登记，本次未改 `IscResolver`。
- 关联：KI-098（启动 API 修复与 ISC 源）、KI-099（本问题已修复）、KI-100（ISC previewURL 缓存）；FR-47；`src/task.hpp`。

### ADR-166 业务校验异常必须原样透出 message；通道重名不静默改名（v1.4.89，2026-12-30）

- 背景：68 编辑 `集团压测08` 时把通道名称改为已存在的 `四公司-三亚项目-施工现场入口`，`ChannelController.UpdateChannelAsync` 的唯一性校验正确抛出 `ResultMessageException("通道名称已存在")`，但 `HttpGlobalExceptionFilter` 对所有 `ResultMessageException` 固定返回 `Result.Fail("服务器错误,请重试.")`，前端只显示通用错误。该过滤器影响所有业务校验异常（通道/任务/账号/参数配置/告警删除/文件上传等）。
- 决定：
  1. `HttpGlobalExceptionFilter` 对 `ResultMessageException` 使用 `exception.Message` 作为 `Result.Fail(message)` 的 message（为空才回退“服务器错误,请重试.”）；HTTP 状态与 `code=500` 的业务失败口径保持不变。
  2. 通道新增/编辑的名称唯一校验保留（排除自身），重名消息带具体名称：`通道名称【{name}】已存在，请更换后重试`；相机编号 `code` 仍不要求唯一（一机多通道可共享）。
  3. 前端不再静默规避重名：移除 `TableModal.vue` 新增时自动改成 `${name}_2` 的逻辑；通道详情加载增加请求序号丢弃过期响应；`handle.ts` 只对 1 秒内相同文案去重；`Config.vue` 任务区域保存不再用固定“保存失败，请重试”覆盖服务端原因。模型校验（HTTP 400 + message）保持原样。
- 验证：两盒 API 直连（1001）重名 PUT/POST 返回 `通道名称【xxx】已存在，请更换后重试`，不存在通道返回 `通道不存在`，缺必填字段仍 400 `通道名称 是必填项`，同值保存 200；两盒 Playwright 编辑/新增重名 toast 显示真实原因、新增不产生 `_2` 通道、原值保存提示“编辑成功”；两盒部署 `aibox-api:bizmsg_20261230`（25 `ccd17f92969c` / 68 `e96169db209a`，回滚 `pre_bizmsg_20261230`）与 Web（备份 `dist.bak_iter99_20261230_112312`/`112330`）。
- 代价/边界：业务失败仍是 HTTP 200 + `code=500`（沿用现有前端 Result 协议，客户端以 `isSuccess`/`code` 判断）；异常仍由过滤器以 error 级别记录；操作员看到重名提示后需自行改唯一名称或先处理旧通道，系统不会自动改名。任务区域保存遇到 API 业务错误时只弹全局拦截器提示。
- 关联：PROGRESS 迭代 140；FR-48；KI-101；`HttpGlobalExceptionFilter.cs`、`ChannelController.cs`、`web/src/services/axios/handle.ts`、`web/src/views/bi/channel-management/components/TableModal.vue`、`web/src/views/bi/task-management/Config.vue`。

### ADR-167 Web 部署必须保留历史 hashed 资源；index 不缓存；nginx 日志轮转（v1.4.90，2026-12-31）

- 背景：2026-12-31 17:34 25 上客户端 `10.10.206.44` 在登录页请求旧入口 `/assets/index-B3emaOcl.js` 返回 404；该文件是上一版 dist 的入口，当前 dist 已为 `index-BWrNFPQA.js`。旧部署脚本整目录替换 dist 并删除旧 hashed 文件，而 `/assets/` 又设置了 30 天 immutable 缓存；浏览器旧 index/已打开页面继续引用旧 chunk → 启动脚本加载失败，loader 无限转圈。68 也曾出现同类旧 chunk 404。另外两盒 nginx access.log 未轮转（25 曾 8.5G，68 3.0G）。
- 决定：
  1. Web 部署保留历史 hashed 资源：`deploy_web.sh`（仓库 `tools/deploy_web.sh` 与 `.work` 副本）在 swap 前用 `cp -an` 把当前 dist 与所有 `dist.bak_iter99_*` 的 `assets/` 合并进 `dist.new/assets/`；同名 hashed 文件保留新构建内容，旧文件继续可访问。
  2. nginx `location /` 的 index.html 响应 `Cache-Control` 设为 `no-store, no-cache, must-revalidate`（原 `no-cache`）；`/assets/` 仍 `public, max-age=2592000, immutable`。修改后必须 `nginx -t` + `nginx -s reload`；两盒配置备份 `default.conf.bak_staleasset_20261231`。
  3. 两盒 `/etc/logrotate.d/aibox-nginx`：`/data/transtation/nginx/log/*.log` daily、rotate 7、maxsize 200M、compress、delaycompress、dateext、`su linaro linaro`、postrotate `docker exec nginx nginx -s reopen`。
- 验证：两盒旧入口 JS 与旧 chunk 均恢复 200；25 全新浏览器上下文 `/login`、`/bi/home`、`/bi/channel-management`、`/bi/task-management`、`/bi/alarm-preview` 渲染正常且 spinner=0/pageerror=0；旧 index 模拟加载入口 JS/旧 chunk 全部 200；轮转后 Web 200、API 401，新日志正常写入。
- 代价/边界：历史 hashed 资源会累积（25 87M/2001 文件，68 41M/657 文件），需定期人工清理确认不再被引用的旧备份；旧页面/旧 index 被允许继续加载旧 chunk 是刻意的兼容策略，不要为了省空间删除它们。前端源码与 API/AI 镜像未改（AI v1.4.88，API `bizmsg_20261230`）。
- 关联：PROGRESS 迭代 141；FR-49；KI-102/KI-103；`tools/deploy_web.sh`、`.work/deploy_web.sh`、`/data/transtation/nginx/conf.d/default.conf`、`/etc/logrotate.d/aibox-nginx`。
