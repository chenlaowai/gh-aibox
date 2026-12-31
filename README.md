<!-- pm:meta
iteration: 141
updated: 2026-12-31
commit: -
-->

# AI 盒子 C++ 检测服务端（gh-aibox-dev）

一句话定位：把原先 Python 写的 BM1684X AI 检测服务端用 C++ 重写并 Docker 化；当前已是**可运行的 MVP+**：5 类模型、ISC、告警 5+5 视频、多实例调度、36 路压测、硬件加速合流、Docker/Compose 均已跑通；实时预览已按生产方案重构为**按需渲染 + 真内容 10fps + 1080p 只缩不放**。

## 当前状态

- **2026-12-31 修复 25 前端页面一直转圈（一百零一，运维/Web 部署，v1.4.90）**：25 上 Web/API/AI 均能秒回，但 17:34 nginx error.log 记录客户端 `10.10.206.44` 请求旧入口 `assets/index-B3emaOcl.js` 返回 404（旧 dist 备份的入口，当前 dist 已换 `index-BWrNFPQA.js`）。根因：`deploy_web.sh` 整目录替换 dist 并删除旧 hashed 资源，浏览器旧 index/已打开页面仍引用旧 JS → 启动脚本未执行，loader 一直转圈；68 12-30 也有同类旧 chunk 404。已把两盒所有历史备份 assets 并回当前 dist（25 2001 文件/87M，68 657 文件/41M），旧入口 JS 恢复 200；更新 `tools/deploy_web.sh`（并同步 `.work`）以后每次部署保留旧 assets；nginx index 改 `no-store, no-cache, must-revalidate`；两盒新增 `/etc/logrotate.d/aibox-nginx` 并轮转 8.5G/3.0G access.log。验证：25 五个主页面 Playwright 渲染正常、spinner=0、pageerror=0，旧 index/旧 chunk 模拟加载全部 200；Web/API 正常。未改 API/AI/DB（AI 仍 v1.4.88、API 仍 `bizmsg_20261230`）。另 25 load 约 13 来自参考演示平台 `aibox-model-web` 的 python+2 个 ffmpeg（非本次转圈原因，未停止）。详见 PROGRESS 迭代 141 / ADR-167 / KI-102 / KI-103 / FR-49。
- **2026-12-30 修复通道编辑报错只显示“服务器错误，请重试”（一百，API/Web，v1.4.89）**：68 编辑通道 `集团压测08` 时把名称改为已存在的 `四公司-三亚项目-施工现场入口`，后端 `通道名称已存在` 校验正确，但 `HttpGlobalExceptionFilter` 把 `ResultMessageException.Message` 替换成固定“服务器错误,请重试.”，前端只弹出通用错误。已修复过滤器原样透出业务原因（空才回退），通道新增/编辑重名提示带通道名称；前端移除新增重名静默改 `_2`、详情过期响应保护、任务区域保存不再固定文案覆盖、全局错误提示仅 1 秒内相同文案去重。部署两盒 `aibox-api:bizmsg_20261230`（25 `ccd17f92969c` / 68 `e96169db209a`，回滚 `pre_bizmsg_20261230`）与 Web（备份 `dist.bak_iter99_20261230_112312`/`112330`），未改 AI（仍 v1.4.88）。验证：两盒 API 与 Playwright 均显示“通道名称【xxx】已存在，请更换后重试”，新增重名不再生成 `_2`，同值保存成功，原数据未变。详见 PROGRESS 迭代 140 / ADR-166 / KI-101 / FR-48。
- **2026-12-30 修复任务告警无视频（南航任务，九十九，v1.4.88）**：68 上 `南航1期2地块-出入口(西)1-球机`（task `5eeb4ffa-...`）有信号和告警但告警预览无视频，`tb_alarm.video_path=no-video.mp4`。根因：该任务 09:02 启动后 ISC 长时间 500，09:18:26 网关由帧看门狗线程拉起，而正常 `start_recorder()` 只在 `run_single` 正常网关分支执行，`recorder_` 未创建；09:29:38 告警日志 `alarm clip rc=5 ring=off multi=0 nodump=1`，走 `dump_in_worker` 二次打开一次性 ISC openUrl 返回 DESCRIBE 500，写成 no-video。修复：`src/task.hpp` 看门狗成功拉起网关后置原子标记 `recorder_restart_pending_`，解码线程收到首个恢复帧时、处理告警前 `restart_recorder()`（兼容网关端口变化）。已部署 `aidetect:v1.4.88` 两盒（25 `d76903ad782a`、68 `1c33aee64080`，旧 `aidetect_prev` v1.4.86 保留回滚）。验证：更新后 10:03:53/10:04:00 新告警 `alarm clip rc=0 ring=on`，数据库 `video_path` 为真实 MP4：`vest/video/20261230_100353.mp4`（1.90MB，H.264 1280×960 13.36s）、`helmet_v3/video/20261230_100400.mp4`（1.47MB，10.16s），ffprobe 正常；25 `reconcile started=21 failed=0`。旧 09:29:38/09:39:48 三条 no-video 告警为历史事件无法回填；另见 KI-100（ISC previewURL 30 分钟缓存导致网关失效后可能等待会话释放）。详见 PROGRESS 迭代 139 / ADR-165 / KI-099。
- **2026-12-30 修复 68 启动任务报“更新任务状态失败”（九十八，v1.4.87）**：根因是 `ProgramExtensions` 在 `WebApplication.CreateBuilder` 加载环境变量后又 `AddJsonFile`（部署保留的 `/app/appsettings.json`/`appsettings.Production.json` 写死 `AITask:BaseUrl=http://10.10.206.25:9000/`），覆盖了部署脚本为 68 注入的 `AITask__BaseUrl=http://10.10.206.68:9000/`。68 启停任务因此被发到 25 AI，25 AI 再按自己的 `AIDETECT_CONFIG_BASE=http://10.10.206.25` 拉 25 数据库，新任务只在 68 → 25 API 返回“任务不存在”500 → AI 返回“拉取任务配置失败: backend code 500”；前端 catch 又只显示通用“更新任务状态失败”。修复：`ProgramExtensions` 在 JSON 后重新 `.AddEnvironmentVariables()` 并打印 `[startup] AITask:BaseUrl=...`；前端启停失败优先显示 `error.data.message` 真实原因。已重建部署两盒 API（`aibox-api:taskstartfix_20261230`：25 `19a885c66cf4`、68 `f1d7053590d1`；回滚 `aibox-api:pre_taskstartfix_20261230`）和前端（备份 `dist.bak_iter99_20261230_085642/085643`）。验证：两盒启动日志分别 `AITask:BaseUrl=http://10.10.206.25:9000/` / `http://10.10.206.68:9000/`；68 实测启动 `5eeb4ffa-...` 返回 200 且调用 `http://10.10.206.68:9000/task/start`、AI `task started`、status=1，随后停止成功恢复 status=2。注意：任务启动已正常，但 ISC 源 `10.10.69.250:554/openUrl/rwaU3yo` 仍返回 DESCRIBE 500（rtmp/rtsp 均失败），上游取流问题见 KI-098。详见 PROGRESS 迭代 138 / ADR-164。
- **2026-12-29 反光衣算法对齐平台 v0.5.1：整人框裁剪（九十七，v1.4.86）**：演示平台 `aibox-model-web` 迭代 30 / v0.5.1 经 RE 实证，生产 `PeopleAttributeMethod::boxesCropPolicy` 位 5（反光衣）直接拷贝源人形框、不做顶部裁剪，并移除了反光衣的 `crop_ratio` 参数。我方 C++ 新增 `effective_attr_crop_ratio`：`vest` 固定 `1.0`（忽略旧任务/DB 的 `crop_ratio=0.5`），旧安全帽仍默认顶部 70% + 整人框回退；Web 阈值配置/任务编辑反光衣卡片去掉“裁剪比例”（仅保留未穿阈值/NMS/触发人数/持续确认/上报间隔 5 项）并改为整人框说明。已构建部署 `aidetect:v1.4.86`（25 `9c7a8a36a847`、68 `5aba41d10836`，旧容器 `aidetect_prev` v1.4.81 保留回滚）与前端（备份 `dist.bak_iter99_20261229_233801/233827`）。验证：两盒启动日志 `vest crop=1.000000(whole-person)`、任务 reconcile `started=21/18 failed=0`、AI/API 401 与 Web 200；Playwright 阈值页反光衣卡片无 `crop_ratio`、无页面错误。详见 PROGRESS 迭代 137 / ADR-163 / KI-097。
- **2026-12-29 通道“监控编码”改为生产相机编号（九十六，v1.4.85）**：接收端要求 `media.mediaName` 等于设备码，生产盒子“相机编号”即 `MediaName`；我方原 `tb_channel.code`（监控编码）是内部编号。已统一：`tb_channel.code` 改为相机编号（= 平台设备码/接收端 `tb_video_device.code`），`AlarmReportingWorker` 直接取 `channel.Code` 作为 `Media.MediaName`，不再按地址推导；前端通道管理列标题/新增编辑抽屉/校验文案全部改为“相机编号”。两盒各 84 个通道按 ISC cameraIndexCode、gcloud code、RTSP `/live` 设备码迁移 29 个（25 个无平台码的 RTSP/本地 MP4 保留原 code），3 组一机多通道共享相机编号，移除了后端 code 唯一性校验（保留名称唯一）。已完成 DB 备份（`data.db.bak_cameranumber_20261229_25/68`）与迁移（dry-run changes=0）；部署 API v7（25 `d1eb158f8f88`/68 `a495a8b04cdd`，回滚 `aibox-api:pre_cameranumber_20261229`）与 Web；两盒 Playwright 验证 UI 显示“相机编号”；25 mock 验证上报 JSON `Media.MediaName=f72a1af7a1b843bda1435f7f5611e80f`（=25K 相机编号）且视频上传/告警上报成功。68 用户配置未动（ServiceUpload 与测试_1 上报地址保留）。AI C++ 不依赖该字段，镜像仍 v1.4.81。详见 PROGRESS 迭代 136 / ADR-162 / KI-096。
- **2026-12-29 修复测试_1告警上报失败（九十五，v1.4.84）**：68 上测试_1的最新告警（15:09:44，人员聚集）显示上传失败：日志显示视频上传成功（videoId `ff21cfa2-...`），随后告警上报被接收端返回 `code=500`。根因：测试_1 是本地转流 RTSP `rtsp://10.10.206.107:8554/live/11000000021322002057_0`，通道内部 code 为 `sdvfsffvs5c4s65c1s6c1`，旧逻辑把它当 `media.mediaName`，而平台设备码是路径中的 `11000000021322002057`（对应 gcloud 通道“集团压测18”）。已修复 `ResolveMediaName`：RTSP `/live/<设备码>_<流号>` 取路径设备码，并部署 API v6 两盒（25 `af5bc0913541`、68 `a66b7b772be3`；回滚 `aibox-api:pre_testmedia_20261229`）。验证：原失败告警重试后 `report_status=1`，15:33:10 新告警也上传+上报成功；68 用户设置的 `ServiceUpload` 与 测试_1 上报地址保持未清理。未改 AI 镜像（仍 v1.4.81）。详见 PROGRESS 迭代 135 / ADR-161 / KI-095。
- **2026-12-29 任务上报地址改为选填（九十四，API/Web）**：任务配置“上报地址”不再必填，留空时告警只入库并在告警预览展示，不做外部上报；非空时仍校验 http(s) URL。`.NET AlarmReportingWorker` 增加保护：任务当前上报地址为空时跳过该任务待上报告警并清掉告警行旧地址（不改状态），有效上报地址改用任务当前 `report_address`。已构建部署两盒 Web/API（Web 备份 `dist.bak_iter99_20261229_145326/145327`；API latest v5：25 `bd476ed12707`、68 `33967bc66ab8`；回滚 `aibox-api:pre_optionalreport_20261229`）。Playwright 25/68 与 25 mock 验证通过；未改 AI 镜像（仍 v1.4.81）。详见 PROGRESS 迭代 134 / ADR-160。
- **2026-12-29 告警上报生产化（九十三，API/Web，25/68 已验证并清空真值）**：rea 更新到 7.2.0；反编译生产 `AlarmUploader/UploadJob/DefaultReporter` 确认“先上传视频拿 VideoId，再向任务上报地址 POST 生产 JSON”。重写 `.NET AlarmReportingWorker`：全局参数 `ServiceUpload` 上传视频（multipart → `VideoId`）→ 任务 `report_address` 上报生产报文（`ImageDataLabeled` 标注图 Base64、`VideoFile=videoId`、`Media.MediaName`、`Summary/Result.Type/Description`、时间戳等），成功条件 HTTP 200 + `Result.Code==0`；失败按重试间隔重试，`tb_alarm.video_id` 持久化复用；非法 URL 不再无限 POST。参数配置页新增“文件服务器 HTTP 地址”（字符串输入、可清空、http(s) 校验），任务上报地址增加 URL 校验；`UpdateParamConfigRequest` 允许空值（否则清空保存 400）。两盒已部署 API（旧镜像保留 `aibox-api:pre_alarmreport_20261229`）与 Web，DB 备份 `/home/linaro/data.db.bak_alarmreport_20261229_{25,68}`。真值测试：25 25K 告警 videoId `86ee7471-f74c-448c-b89c-4fb019484f57`、68 龙港预制场告警 videoId `06e1e66d-3cd5-4b37-a005-9ecaf320a0e0`，均 `reported successfully type=NoVest`；随后两盒清空 `ServiceUpload`/任务与告警 `report_address`、延迟恢复 120s，日志无后续上传。UI Playwright 验证参数保存/清空均 200、非法 URL 被拦截。另修复 `no-video.mp4` 无视频标记被误当缺失视频的问题（跳过视频上传、`VideoFile` 为空，本地 mock 回归通过）。本次未改 C++ AI，镜像仍 `aidetect:v1.4.81`。详见 PROGRESS 迭代 133 / ADR-159 / KI-093/KI-094。
- **2026-12-25 任务管理页一直转圈（九十二，aibox-api 卡死，已恢复）**：25 上 nginx/AI 正常，但 `aibox-api` 进程在、端口 1001 在听、
  CPU/内存/DB 正常，却所有 HTTP（含 `/swagger`、`/health`、/aibox/api/*）0 响应 → `.NET` HTTP 管道卡死；`docker restart` 后恢复。
  同时发现告警上报 worker 因 40 个任务 `report_address='1'`（非法 URL）持续报错：约 540~600 行/分钟，25 日志 **1.1GB/605 万行**、
  68 409MB，且 12-17 重建容器时丢了 `--log-opt` 轮转（KI-061 复发）。修复（两盒）：备份 DB → 清空无效 report_address
  （25 3341/68 1062 条告警 + 各 40 任务）→ 用带 `--log-opt max-size=100m max-file=3` 的 `deploy_aibox_api.sh` 重建 API →
  新增并启用 `tools/aibox_api_watchdog.{sh,service,timer}`（探 `/api/User/UserInfo`，3 次失败自动 `docker restart`）。
  验证：API 401 探测 0.003s、worker 错误 0、日志 4.1K/1.9K、25 `Task/GetTaskPage` 200、Playwright 任务管理页正常渲染。
  注意：40 个任务告警上报地址已清空（原值无法上传），需要上报请配置完整 http(s) URL；备份
  `/home/linaro/data.db.bak_20261225_aiboxapi`。另补记 12-19 修好 68 `env/sdk` 的 ffmpeg 权限（详见 PROGRESS 迭代 132 / KI-061）。
- **2026-12-19 告警视频回溯比例修复（九十一，v1.4.81）**：此前所有片段“前多后少”：根因①包环时钟把 DTS 锚定到探测后的
  第一条包，avformat 探测/缓冲的几秒被当成“现在”，环时间比真实墙钟快 2~4s，`request_clip` 等环时间 alarm+post 时
  真实只等了 0~2s，真实窗口整体前移；②片段从“≤alarm-pre 的最后一个关键帧”起播多出一个 GOP，且环只多留 2s pre，
  GOP>2s 时环里找不到更早关键帧、fallback 从起点之后起播（安全帽检测 GOP≈4s，片段 8.52s）。修复：环时钟 slew 对齐
  真实到达时间；取最接近目标 pre 起点的关键帧；`post` 按 `pre_actual×post/pre` 缩放，保证告警图落在配置回溯比例；
  环 keep 提到 pre+post+6s；`AIDETECT_ALARM_BIAS_MS` 允许负数；deadline 放宽。验证：环时间超前从 +2~+4s 降到
  +0.3~+0.9s；11:01~11:03 四条新告警 pre/post 分别为 4.70/4.70、6.79/6.79、3.42/3.42、6.78/6.78（完全按 0.5）；
  OSD 抽帧也约 50/50。代价：流拷贝必须从关键帧起播，总时长随 GOP 变化（4s-GOP 源实测 6.8~13.6s，10s/0.5 配置），
  比例优先；解码/推理排队仍有约 0.3~0.7s 残差，可用 BIAS_MS 微调。25/68 已部署 v1.4.81。详见 KI-074/ADR-157。
- **2026-12-18 告警“人刚出现 2 秒就报警”分析（九十，v1.4.80）**：集团压测任务_19 16:55:40 `未穿反光衣` 告警，配置
  `helmet_3cls_no_vest_sec=5`；日志显示 16:33:43~16:55:40 没有任何 vest 检出，16:55:40 人第一次被基座检测到（0.816）同秒就出告警。
  根因：`update_alarm()` 在 `dets.empty()` 时提前 return，目标 TTL 清理在函数末尾，且部分裁剪分支只在有检出时调用它 →
  confirmed/pending 目标在无检出期间永不老化；16:55:40 新框（1035,580,1179,719）命中 16:33:43 的旧 confirmed 目标
  （IoU≈0.29>0.12），走 `st.confirmed && alarm_due` 立即重复告警，绕过了 5s keep。修复（v1.4.80）：新增
  `prune_alarm_targets()`，每帧、匹配前先按 TTL 清理（confirmed 2s；pending max(3s,keep+grace+1s)），过期目标不再参与匹配。
  另：该段视频 8.84s（原配置 10s/5+5）且告警图在片段末尾（既有片段取窗问题）；画面里此人像穿荧光背心且紧贴画面下边缘，
  “未穿反光衣”也可能是误判（可另行复核）。25/68 已部署 v1.4.80。
- **2026-12-18 25 实时预览转圈事件（八十九，已恢复）**：11:08 AI 因 dmabuf 超过回收阈值（1413，阈值 recycle 1350）在无观看者时
  自我回收，退出时线程卡在 VPU/JPU 驱动（D 状态，`docker restart` 120s 超时）；宿主 watchdog 于 11:15 强制 sysrq-b 重启整机。
  重启后 `aidetect`（`unless-stopped`）未自启，watchdog 首探在 11:18 才把它拉起，故 11:08~11:18 实时预览无帧转圈。现已恢复：
  21 任务运行（18 ok / 3 connecting 为既有源问题），Playwright 预览 9 秒收到 29.6MB 帧/1920×1080 canvas；刷新页面即可。
  加固（两盒）：`aidetect` 容器 `restart=always`；watchdog timer `OnBootSec=3min→60s`；68 补装 `/usr/local/bin/aidetect_watchdog.sh`
  + service + timer。根因仍是 KI-059（dmabuf 增长，保护回收）+ KI-060（D 状态退出卡死），参见 KI-091。
- **2026-12-17 目录纠正：inference 回原位置、告警媒体独立到 gh-aibox-src/alarm_events（八十八，布局）**：按需求方说明，
  `/data/CT/project/ai/inference` 是老项目（旧 Python 服务）目录，**两盒均放回原位置**（25 原有内容；68 从 25 复制老项目文件，
  仍无旧告警）；告警图片/视频及临时片段独立到 `/data/CT/project/ai/gh-aibox-src/alarm_events/{save,video_transtation}`；
  aidetect/aibox-api 宿主机挂载、`docker-compose`、`.work/deploy_*`、`tools/purge_orphan_media.py` 默认路径同步；`.dockerignore`
  增加 `alarm_events/`；容器按新挂载重建，25 21 任务正常/图片视频 200，68 服务正常且任务仍全部停止（配置与 25 一致）。
  两盒 `/data/CT/project/ai`：25 = gh-aibox-src + inference + test；68 = gh-aibox-src + inference + text_1。详见 PROGRESS 迭代 128 / ADR-155。
- **2026-12-17 告警保存天数修复 + inference 迁入 gh-aibox-src + 覆盖部署到 10.10.206.68（八十七，v1.4.79）**：① 参数配置
  “告警记录保存天数”数据库侧原本生效（每次新告警入库时删 >N 天的 `tb_alarm`），但物理文件一直未删（26GB 堆积）：AI 曾上报绝对路径
  （.NET Storage 根 `/app/wwwroot` 拼不上），且约 5% 告警 `video_path` 为空，`PathUtils.Combine(root,"")` 抛
  `ArgumentOutOfRangeException` 使清理循环中断（每次入库 500）。修复：AI `report_media_path()` 上报相对 `DATA_ROOT` 路径、
  无视频用 `no-video.mp4` 标记；25 库迁移（7590 行绝对→相对、1156 行空视频标记、4 条参数文案更正）；新增
  `tools/purge_orphan_media.py` + 每日 systemd timer 兜底清孤儿文件/临时/日志；前端详情遇标记显示“无视频”。
  “默认1000条”只是旧文案，代码中无按条数保留逻辑。验证：合成过期行触发 `ReportAlarmEvent` 200、记录与临时图/视频均删、
  0 异常；孤儿清理 10157 个文件 11.2GB（/data 52G→41G）；新告警相对路径、`/aibox/` 图/视频 200、首页 12 图无 4xx。
  ② 告警媒体目录：`inference` 是老项目目录，位于 `/data/CT/project/ai/inference`；告警图片/视频在 `/data/CT/project/ai/gh-aibox-src/alarm_events/{save,video_transtation}`（容器内仍 `/data/CT/project/ai/inference/...`；v1.4.79 起上报相对路径）。
  ③ 整套覆盖部署到 68：清空 68 旧容器/镜像（含 `v1.3.0`、`aibox-label/video` 服务）、删 `gh-aibox-dev`/旧 inference、
  models 移入 `gh-aibox-src/models`、env 移入 `gh-aibox-src/env`；源码/配置 DB（通道 86、任务 116、任务算法 1203、区域 39，
  清 `tb_alarm`/`tb_task_logs`）/最新 dist/nginx 配置/AI v1.4.79 镜像（68 重编译构建）+ aibox-api/nginx 镜像均就绪；
  `AITask__BaseUrl=http://10.10.206.68:9000/` 覆盖验证通过；按决定 68 全部 116 任务 `status=2` 未启动（AI running 0）。
  ④ 网络分析结论：68 位于上网行为管理/准入网关（`zr.ccgdc.com`/`10.10.66.18`）后，非白名单 HTTP 被门户重定向、非白名单端口
  被中间设备伪装 RST（tcpdump 证据）；25 直连可访问 gcloud `117.88.69.250:9193`、ISC `10.10.69.250:443/554`、外网流媒体
  `203.205.90.130:8755` 与 DNS `10.10.55.3`。需网络侧给 68 开通相同白名单/网段后再启动任务。详见 PROGRESS 迭代 127 / ADR-153~154 / KI-087~089。
- **2026-12-17 工作区/盒子清理与源码路径统一（八十六，运维）**：工作区删除 `.idea/3/edgeproj/gh-aibox-main/ghidra_*` 等
  15 个无用目录（保留 .toolchains Node 工具链、.work 部署/测试脚本与备份）；盒子删除 106 个旧 `aidetect:*` 镜像 + 悬空镜像
  （最终只留 `aidetect:v1.4.78`、`aibox-api:latest`、`nginx`、dotnet 基础镜像 5 个），删除 `gh-aibox-dev-src` 等 7 个旧目录；
  **最新完整源码统一放在 `/data/CT/project/ai/gh-aibox-src`**（web/api/docs 与工作区一致），部署模型移到
  **`/data/CT/project/ai/gh-aibox-src/models`**（容器内仍挂载 `/models`）；`.work` 部署脚本、文档、`docker-compose.yml`、
  `.dockerignore` 已同步；重建 v1.4.78 容器后 21 任务正常。详见 PROGRESS 迭代 126 / ADR-152。工作区 `gh-aibox-dev` 是最新源码
  权威区，盒子只作部署/构建拷贝。
- **2026-12-17 行为开关/告警类别 + 其他配置三表 + 首页修复（八十五，v1.4.76/v1.4.77/v1.4.78）**：① 抽烟打电话检测按
  `behavior_enable_smoking/calling/playing` 过滤（未启用行为不检测不画框），smoking_call 告警类别按实际触发的行为
  （抽烟/打电话/玩手机）上报；② 「其他配置」删除 6 个 `*_our` + 人数监控（人头）+ 人员聚集（密度图）数据，告警类别补齐/重归属
  （抽烟打电话检测=3 类），阈值配置 UI 重构为“人员底座+每算法卡片”，新任务初值改取阈值配置(DB)；③ 首页：现场告警图片 404
  修复（resolveAlarmMediaUrl）、任务警告比重 top8+其他横向柱可读、设备标识改主机 eth0 MAC（AI device_mac）、警告类别配色/图例、
  首屏顺序；另修预览看门狗看客重连误回收进程。验证：A/B 热更新开关生效、合成告警类别映射正确、阈值 0.75↔0.76 联动新任务页、
  首页截图、21 任务无漂移。详见 PROGRESS 迭代 125 / ADR-149~151 / KI-083~086。
- **2026-12-16 停用后被 reconcile 重新拉起修复（八十四，v1.4.75）**：`数值技术中心_大门` 停用（DB status=2）后仍出现在预览：根因是
  .NET StopTask 先调 AI `/task/stop` 再写 DB status，AI reconcile（2s 一次）用旧快照 status=1 把刚停止的任务又 `start` 了，
  且 reconcile 从不停止"AI 在跑但后端已停"的漂移任务。AI 已加 start/stop 时间戳、reconcile 30s 停止护栏与 drift-stop
  （后端 status≠1 → 停止；10s 新启动宽限）。验证：重启后 AI 20=DB 20 无漂移；强制 `/task/start` DB 已停用任务 12.1s 被 reconcile
  停掉；DB status=1 任务被 stop 后 33.2s 才按后端重新拉起。详见 PROGRESS 迭代 124 / KI-082 / ADR-148。
- **2026-12-16 列表状态遮挡 + 告警图蓝框 + 确认框风格（八十三，v1.4.74）**：① 状态列短标签（`compactStreamError` 映射 GCLOUD/RTSP
  错误为设备不在线/取流失败等）+ `.status-cell` 省略 + 列宽 14/16em，修复长错误溢出覆盖操作列；② 告警图重复告警分支在
  `save_alarm()` 前同步全部目标的 confirmed/pending（`sync_alarm_flags`），修复已确认目标周期重报时告警图仍画蓝框；
  ③ `createDiscreteApi` 传入 `darkTheme + biTheme/theme.json` 并加 `Dialog` 深色覆盖，性能提示确认框与 BI 深色风格一致。
  验证：Playwright 状态行无溢出（tag 1186~1198 < 单元格右 1271）、通道 10 行均 `取流失败`；v1.4.74 重启后 task_08 boat
  周期告警图为红框；详见 PROGRESS 迭代 123。
- **2026-12-15 设备性能瓶颈提示（八十二，v1.4.72/v1.4.73）**：AI 新增 `GET /capacity/estimate`（解码等效/TPU/CPU/load/dmabuf/RSS
  的当前值与 ok/warn/critical 分级，支持 `add_tasks/add_algos/detect_interval_ms` 预测）；任务页右上显示负载标签（10s 刷新）、
  编辑/新增页显示当前负载并在预估超阈值时 `n-alert` 提示、保存与启动前弹“仍要保存/仍要启动”确认框（不限制配置）。
  验证：18 任务时 `decode_units=21.09/32`、`decode_ratio=0.99`、`tpu=28%`、`dmabuf=493`；`add_tasks=10&add_algos=40` 预估 critical（98%）；
  Playwright 验证标签/告警/确认框与截图见 PROGRESS 迭代 122。另修 `Task::status()` 的 fps 为 2s 滚动窗口（避免重启后误报）。
- **2026-12-15 KI-079 修复：告警片段转码不再阻塞推理线程（八十一，v1.4.71）**：`save_alarm()` 把 ring/worker 告警片段交给
  每任务后台 finalize 线程（转码+上报+可播校验），推理线程立即继续检测；异步 sail dump 仍走 decode 线程。
  验证：集团压测任务_08（4K）15:41:14 开始 finalize → 15:43:01 转码完（107s），期间 `base people boxes=5~8` 持续输出、
  `preview dets=8 persons=6 age=580`、15:41:58 截屏有框；15:41:44 第二个告警自动排队。修复前同场景 110s 内
  `preview dets=0 persons=0 age=12s→72s`。重启后 18 任务 dmabuf 回落到 502（进程重启即可清 dmabuf）。详见 PROGRESS 迭代 121/ADR-145。
- **2026-12-15 超载时间漂移 + task_08 人形框间歇消失定位（八十，仅分析）**：① 27 路时各档解码掉到 20~22fps（源 25），
  解码器按低于源的帧率消费本地 UDP 缓冲里的旧包 → 画面内容时间越走越慢；降到 18 路后解码 28~30fps 持续约 2 分钟把
  缓冲消费掉（快进追平），14:36 起回到 25fps。AI 进程内队列均有界（只留最新帧），不会爆内存；风险是 dmabuf 看门狗。
  ② `集团压测任务_08`（4K）大部分时间无人形框：预览在检测快照 age>5s 时清框，而每次 HEVC 告警的片段收尾
  （`finalize_video(true)`→软件 HEVC 解码+h264_bm 转码，`std::system`）在推理线程同步执行，4K 11.8s 片段实测 108~110s，
  期间该任务无检测（`preview dets=0 persons=0 age=12s→72s`）。算法没缺（`base people deep=1 boxes=6~14`）。修复方向：
  转码/上报移到后台线程。③ 停止任务后 dmabuf 不回落（18 路仍 ~1250），建议近期安排一次整机重启清 dmabuf（KI-080）。
  详见 PROGRESS 迭代 120、KI-079/080、`STRESS_TEST.md` 第 7 节。
- **2026-12-15 20 个未启动集团压测流逐个复核+更换 code（七十九，无代码改动）**：用户报 20 个 `集团压测任务_*` 无画面
  （13:55~13:59 批量启动时平台大量 504 `device stream is ont online`，随后停掉）。逐个用平台签名 resolve + 容器
  ffmpeg 拉流测试：15 个当前 code 实测有画面（6s 解码 58~153 帧；部分 720p 源约 10fps）；5 个换成验证有画面的 code
  （04→01763、06→01764、11→01765、16→05088、07→05593），20 个任务全部保持停止未启动。平台流会间歇性 504/断流，
  同一 code 13:58 失败、14:15~14:22 正常；批量同时启动易撞 504 波峰，建议分批启动。详见 PROGRESS 迭代 119。

- **2026-12-15 36 任务压力测试 + 长时监测（七十八，v1.4.70）**：用集团安全云平台 code 补满 36 个任务槽位（现有 10 + 26，
  每任务 3 算法 = 108 个算法-任务实例）。实测解码上限 ≈ 30~31 路 1080p@25 等效（官方 32 路），1080p 源在 28 任务内
  保持 25fps、36 任务掉到 17~19fps；1440p 8 路 25fps、17 路 13~15fps；4K HEVC 仅 2 路 14~18fps；算法侧 TPU 10~26%
  不是瓶颈，瓶颈是 VPU 解码与 CPU（36 任务 docker CPU 575~711%/800%）。36 任务 dmabuf≈1000 触到资源看门狗软限，
  v1.4.69 实测曾因 36 路超载 + 任务 starving 触发看门狗、进程退出卡 D 状态导致 PID1 僵尸需整机重启（28 任务 dmabuf≈780 更稳）。
  编码：36 路解码同时 h264_bm 1080p@25 约 6 路等效（4 路=29fps/路，12 路=12.5fps/路）。已装 systemd 监测服务
  `aidetect_stress_monitor.service`（60s 采样到 /home/linaro/stress_monitor.jsonl），明细见 docs/STRESS_TEST.md。
  另修 frame watchdog 重启网关时把 gcloud:// 直接喂给 ffmpeg 的 bug。
- **2026-12-15 重启后有红框无告警事件（七十七，v1.4.69）**：根因是告警门控把 `last_alarm_ms=0` 当成开机时刻
  （`now_ms()` 是 `steady_clock` 开机毫秒），`now - 0 >= report_gap` 在开机时间 < 间隔时恒 false；多数任务算法
  `最小上报间隔=86400s`，盒子一重启这些算法 24h 不告警（60s/180s 的也要等开机相应时间）。debug trigger 直接调
  save_alarm 不走门控，所以上一轮没发现。已把 0 显式当“从未告警”；重启后 10:17 起 10 个任务自动产生告警并入库
  （`alarm reported ... video=yes`，DB video_path 有值，片段 H.264 2560×1440 8.4~10.4s）。教训：告警门控改动必须
  在重启后等真实目标自动触发一次并查 DB。
- **2026-12-14 告警视频 0:00/缺失 + 合流占位/任务通道过滤 + 集团安全云平台协议（七十六，v1.4.68）**：
  ① 告警视频根因是 **infer 线程的 `save_alarm` 与解码线程的 `finalize_video(false)` 并发收尾同一片段**（两次 rename、两次
  `ffmpeg +faststart` 转码同一 `.h264.tmp.mp4`、两次上报）→ MP4 的 moov 损坏（0:00）+ 重复告警行。已加 finalize 所有权/锁、
  同秒文件唯一名、包环窗口裁剪+pre 不足补 post、报告前 libavformat 校验可播、500 后按 imgPath 查重再重试。实测 22:28:19
  测试_1：单次 finalize/转码/上报，DB 1 行，H.264 1920×1080 11.36s，告警图红框红底，前端 `<video>` readyState=4。
  ② 空合流通道每秒重发 9×“任务未配置”；实时预览“任务通道”只列 status=1 的任务（10s 刷新）。
  ③ 通道管理新增“集团安全云平台”（用户只填视频 code，如 `11000000021322004804`，地址存 `gcloud://<code>`），
  后端按手册签名调 `/vic/cms/v1/camera/livestream` 取 `rtspUrl` 后走网关+包环；`/channel/probe` 实测 `1280x720`。
  ④ 硬性需求复验见 PROGRESS 迭代 116（合流/单路 10fps、蓝→红框、红框告警图、视频时长=配置+关键帧对齐）。
- **2026-12-14 预览定时发布（七十五，v1.4.64）**：新增固定节拍发布器（`pub_loop`），与解码/渲染解耦，
  tick=`max(100ms, 渲染间隔)`；WS 队列只保留最新帧；只看合流时 4K 直缩 640×360（省一次 8.3MP VPP）。
  实测：1080p/720p/合流 9.9~10.0fps（p50=100、p90≤111、max≤151），4K 测试_3 3.8fps
  （p50=151、p90=351、max=501，已无 >1.5s 停顿，优于生产的 2.0fps/p90=649）。
  实测也确认：**生产盒子预览不是压缩流直通**，它同样发 JPEG，且 4K 发的是 3840×2160 原分辨率、2fps。

- **2026-12-14 告警框配色/告警视频/4K 帧率（七十四，v1.4.62）**：
  ① 告警图变蓝是因为 `save_alarm()` 早于 `d.confirmed` 赋值，现已先置 confirmed 再渲染（红色，已抓图验证）；
  ② 测试_3 告警视频 0:00 是切片从 GOP 中间开始（`keyframe=0`）导致 HEVC 转码失败，已改为**强制关键帧对齐**；
  ③ 测试_3 "一卡一快进"实测 1.5fps、p90=3.0s、max=5.7s：4K HEVC 解码仅 10~17fps（生产同测亦然）+
     每帧 4K 缩放/拷贝 + ISC 平台 `DESCRIBE 500` 反复重连。固定帧率需改网关转 1080p@10fps 或子码流。

- **2026-12-14 告警视频补齐 + 预览 10fps（七十三，v1.4.61）**：只有"数智技术中心_第二排"有告警视频，
  因为它是 H.264（出片即报），其它通道是 HEVC，要软件解码+硬件编码转成浏览器可播 MP4（10s 片段约 20s），
  而 `finalize_video` 第二次调用时只认 tmp 文件、没看已移动的最终文件，于是 `dump file missing` 用空
  video 上报。已修（最终文件存在即视为成功）并加了 rc/tmp/最终路径诊断；debug 触发验证 测试_1、
  安全帽检测 都是 `video=yes`。预览帧率：单路目标 85ms≈10fps（实测 9.5）、合流 100ms（实测 10.0），
  源低于 10fps 时跟随源、不补帧。详见 PROGRESS 迭代 111。

- **2026-12-14 告警视频与 4K 测量（七十一，v1.4.59）**：告警没有视频的根因是 **.NET 偶发 500 时我们不重试**，
  带视频的那次报告丢了（磁盘上视频其实已生成）；失败路径还会立刻用 `video=""` 再报一次，库里就只剩图片。
  已改成后台重试 3 次（不阻塞推理）并打印 `alarm clip ready` / `video=yes|NO`，用
  `/debug/trigger_alarm` 端到端验证通过（DB 行 video_path 指向真实文件）。
  另外测出：测试_3 那路相机平台只给 **4K HEVC@25fps** 或 **704×576** 两路，而本板 HEVC 4K 解码
  实测只有 **10~17fps（生产盒子的 ffmpeg 同测也只有 10~17fps）**，所以 4K 无法实时；我们的任务还因为
  每帧额外的 4K 缩放/拷贝掉到 ~0.4fps 并会停死（现由看门狗自愈），表现为"一下卡顿一下流畅"。
  平台这路 4K 还偶发 `PPS id out of range`（中途起流缺参数集）导致任务停在 connecting。
  详见 PROGRESS 迭代 109。

## 当前状态

- **2026-12-30 修复任务告警无视频（南航任务，九十九，v1.4.88）**：68 上 `南航1期2地块-出入口(西)1-球机`（task `5eeb4ffa-...`）有信号和告警但告警预览无视频，`tb_alarm.video_path=no-video.mp4`。根因：该任务 09:02 启动后 ISC 长时间 500，09:18:26 网关由帧看门狗线程拉起，而正常 `start_recorder()` 只在 `run_single` 正常网关分支执行，`recorder_` 未创建；09:29:38 告警日志 `alarm clip rc=5 ring=off multi=0 nodump=1`，走 `dump_in_worker` 二次打开一次性 ISC openUrl 返回 DESCRIBE 500，写成 no-video。修复：`src/task.hpp` 看门狗成功拉起网关后置原子标记 `recorder_restart_pending_`，解码线程收到首个恢复帧时、处理告警前 `restart_recorder()`（兼容网关端口变化）。已部署 `aidetect:v1.4.88` 两盒（25 `d76903ad782a`、68 `1c33aee64080`，旧 `aidetect_prev` v1.4.86 保留回滚）。验证：更新后 10:03:53/10:04:00 新告警 `alarm clip rc=0 ring=on`，数据库 `video_path` 为真实 MP4：`vest/video/20261230_100353.mp4`（1.90MB，H.264 1280×960 13.36s）、`helmet_v3/video/20261230_100400.mp4`（1.47MB，10.16s），ffprobe 正常；25 `reconcile started=21 failed=0`。旧 09:29:38/09:39:48 三条 no-video 告警为历史事件无法回填；另见 KI-100（ISC previewURL 30 分钟缓存导致网关失效后可能等待会话释放）。详见 PROGRESS 迭代 139 / ADR-165 / KI-099。
- **2026-12-30 修复 68 启动任务报“更新任务状态失败”（九十八，v1.4.87）**：根因是 `ProgramExtensions` 在 `WebApplication.CreateBuilder` 加载环境变量后又 `AddJsonFile`（部署保留的 `/app/appsettings.json`/`appsettings.Production.json` 写死 `AITask:BaseUrl=http://10.10.206.25:9000/`），覆盖了部署脚本为 68 注入的 `AITask__BaseUrl=http://10.10.206.68:9000/`。68 启停任务因此被发到 25 AI，25 AI 再按自己的 `AIDETECT_CONFIG_BASE=http://10.10.206.25` 拉 25 数据库，新任务只在 68 → 25 API 返回“任务不存在”500 → AI 返回“拉取任务配置失败: backend code 500”；前端 catch 又只显示通用“更新任务状态失败”。修复：`ProgramExtensions` 在 JSON 后重新 `.AddEnvironmentVariables()` 并打印 `[startup] AITask:BaseUrl=...`；前端启停失败优先显示 `error.data.message` 真实原因。已重建部署两盒 API（`aibox-api:taskstartfix_20261230`：25 `19a885c66cf4`、68 `f1d7053590d1`；回滚 `aibox-api:pre_taskstartfix_20261230`）和前端（备份 `dist.bak_iter99_20261230_085642/085643`）。验证：两盒启动日志分别 `AITask:BaseUrl=http://10.10.206.25:9000/` / `http://10.10.206.68:9000/`；68 实测启动 `5eeb4ffa-...` 返回 200 且调用 `http://10.10.206.68:9000/task/start`、AI `task started`、status=1，随后停止成功恢复 status=2。注意：任务启动已正常，但 ISC 源 `10.10.69.250:554/openUrl/rwaU3yo` 仍返回 DESCRIBE 500（rtmp/rtsp 均失败），上游取流问题见 KI-098。详见 PROGRESS 迭代 138 / ADR-164。
- **2026-12-29 反光衣算法对齐平台 v0.5.1：整人框裁剪（九十七，v1.4.86）**：演示平台 `aibox-model-web` 迭代 30 / v0.5.1 经 RE 实证，生产 `PeopleAttributeMethod::boxesCropPolicy` 位 5（反光衣）直接拷贝源人形框、不做顶部裁剪，并移除了反光衣的 `crop_ratio` 参数。我方 C++ 新增 `effective_attr_crop_ratio`：`vest` 固定 `1.0`（忽略旧任务/DB 的 `crop_ratio=0.5`），旧安全帽仍默认顶部 70% + 整人框回退；Web 阈值配置/任务编辑反光衣卡片去掉“裁剪比例”（仅保留未穿阈值/NMS/触发人数/持续确认/上报间隔 5 项）并改为整人框说明。已构建部署 `aidetect:v1.4.86`（25 `9c7a8a36a847`、68 `5aba41d10836`，旧容器 `aidetect_prev` v1.4.81 保留回滚）与前端（备份 `dist.bak_iter99_20261229_233801/233827`）。验证：两盒启动日志 `vest crop=1.000000(whole-person)`、任务 reconcile `started=21/18 failed=0`、AI/API 401 与 Web 200；Playwright 阈值页反光衣卡片无 `crop_ratio`、无页面错误。详见 PROGRESS 迭代 137 / ADR-163 / KI-097。
- **2026-12-29 通道“监控编码”改为生产相机编号（九十六，v1.4.85）**：接收端要求 `media.mediaName` 等于设备码，生产盒子“相机编号”即 `MediaName`；我方原 `tb_channel.code`（监控编码）是内部编号。已统一：`tb_channel.code` 改为相机编号（= 平台设备码/接收端 `tb_video_device.code`），`AlarmReportingWorker` 直接取 `channel.Code` 作为 `Media.MediaName`，不再按地址推导；前端通道管理列标题/新增编辑抽屉/校验文案全部改为“相机编号”。两盒各 84 个通道按 ISC cameraIndexCode、gcloud code、RTSP `/live` 设备码迁移 29 个（25 个无平台码的 RTSP/本地 MP4 保留原 code），3 组一机多通道共享相机编号，移除了后端 code 唯一性校验（保留名称唯一）。已完成 DB 备份（`data.db.bak_cameranumber_20261229_25/68`）与迁移（dry-run changes=0）；部署 API v7（25 `d1eb158f8f88`/68 `a495a8b04cdd`，回滚 `aibox-api:pre_cameranumber_20261229`）与 Web；两盒 Playwright 验证 UI 显示“相机编号”；25 mock 验证上报 JSON `Media.MediaName=f72a1af7a1b843bda1435f7f5611e80f`（=25K 相机编号）且视频上传/告警上报成功。68 用户配置未动（ServiceUpload 与测试_1 上报地址保留）。AI C++ 不依赖该字段，镜像仍 v1.4.81。详见 PROGRESS 迭代 136 / ADR-162 / KI-096。
- **2026-12-29 修复测试_1告警上报失败（九十五，v1.4.84）**：68 上测试_1的最新告警（15:09:44，人员聚集）显示上传失败：日志显示视频上传成功（videoId `ff21cfa2-...`），随后告警上报被接收端返回 `code=500`。根因：测试_1 是本地转流 RTSP `rtsp://10.10.206.107:8554/live/11000000021322002057_0`，通道内部 code 为 `sdvfsffvs5c4s65c1s6c1`，旧逻辑把它当 `media.mediaName`，而平台设备码是路径中的 `11000000021322002057`（对应 gcloud 通道“集团压测18”）。已修复 `ResolveMediaName`：RTSP `/live/<设备码>_<流号>` 取路径设备码，并部署 API v6 两盒（25 `af5bc0913541`、68 `a66b7b772be3`；回滚 `aibox-api:pre_testmedia_20261229`）。验证：原失败告警重试后 `report_status=1`，15:33:10 新告警也上传+上报成功；68 用户设置的 `ServiceUpload` 与 测试_1 上报地址保持未清理。未改 AI 镜像（仍 v1.4.81）。详见 PROGRESS 迭代 135 / ADR-161 / KI-095。
- **2026-12-29 任务上报地址改为选填（九十四，API/Web）**：任务配置“上报地址”不再必填，留空时告警只入库并在告警预览展示，不做外部上报；非空时仍校验 http(s) URL。`.NET AlarmReportingWorker` 增加保护：任务当前上报地址为空时跳过该任务待上报告警并清掉告警行旧地址（不改状态），有效上报地址改用任务当前 `report_address`。已构建部署两盒 Web/API（Web 备份 `dist.bak_iter99_20261229_145326/145327`；API latest v5：25 `bd476ed12707`、68 `33967bc66ab8`；回滚 `aibox-api:pre_optionalreport_20261229`）。Playwright 25/68 与 25 mock 验证通过；未改 AI 镜像（仍 v1.4.81）。详见 PROGRESS 迭代 134 / ADR-160。
- **2026-12-29 告警上报生产化（九十三，API/Web，25/68 已验证并清空真值）**：rea 更新到 7.2.0；反编译生产 `AlarmUploader/UploadJob/DefaultReporter` 确认“先上传视频拿 VideoId，再向任务上报地址 POST 生产 JSON”。重写 `.NET AlarmReportingWorker`：全局参数 `ServiceUpload` 上传视频（multipart → `VideoId`）→ 任务 `report_address` 上报生产报文（`ImageDataLabeled` 标注图 Base64、`VideoFile=videoId`、`Media.MediaName`、`Summary/Result.Type/Description`、时间戳等），成功条件 HTTP 200 + `Result.Code==0`；失败按重试间隔重试，`tb_alarm.video_id` 持久化复用；非法 URL 不再无限 POST。参数配置页新增“文件服务器 HTTP 地址”（字符串输入、可清空、http(s) 校验），任务上报地址增加 URL 校验；`UpdateParamConfigRequest` 允许空值（否则清空保存 400）。两盒已部署 API（旧镜像保留 `aibox-api:pre_alarmreport_20261229`）与 Web，DB 备份 `/home/linaro/data.db.bak_alarmreport_20261229_{25,68}`。真值测试：25 25K 告警 videoId `86ee7471-f74c-448c-b89c-4fb019484f57`、68 龙港预制场告警 videoId `06e1e66d-3cd5-4b37-a005-9ecaf320a0e0`，均 `reported successfully type=NoVest`；随后两盒清空 `ServiceUpload`/任务与告警 `report_address`、延迟恢复 120s，日志无后续上传。UI Playwright 验证参数保存/清空均 200、非法 URL 被拦截。另修复 `no-video.mp4` 无视频标记被误当缺失视频的问题（跳过视频上传、`VideoFile` 为空，本地 mock 回归通过）。本次未改 C++ AI，镜像仍 `aidetect:v1.4.81`。详见 PROGRESS 迭代 133 / ADR-159 / KI-093/KI-094。
- **2026-12-25 任务管理页一直转圈（九十二，aibox-api 卡死，已恢复）**：25 上 nginx/AI 正常，但 `aibox-api` 进程在、端口 1001 在听、
  CPU/内存/DB 正常，却所有 HTTP（含 `/swagger`、`/health`、/aibox/api/*）0 响应 → `.NET` HTTP 管道卡死；`docker restart` 后恢复。
  同时发现告警上报 worker 因 40 个任务 `report_address='1'`（非法 URL）持续报错：约 540~600 行/分钟，25 日志 **1.1GB/605 万行**、
  68 409MB，且 12-17 重建容器时丢了 `--log-opt` 轮转（KI-061 复发）。修复（两盒）：备份 DB → 清空无效 report_address
  （25 3341/68 1062 条告警 + 各 40 任务）→ 用带 `--log-opt max-size=100m max-file=3` 的 `deploy_aibox_api.sh` 重建 API →
  新增并启用 `tools/aibox_api_watchdog.{sh,service,timer}`（探 `/api/User/UserInfo`，3 次失败自动 `docker restart`）。
  验证：API 401 探测 0.003s、worker 错误 0、日志 4.1K/1.9K、25 `Task/GetTaskPage` 200、Playwright 任务管理页正常渲染。
  注意：40 个任务告警上报地址已清空（原值无法上传），需要上报请配置完整 http(s) URL；备份
  `/home/linaro/data.db.bak_20261225_aiboxapi`。另补记 12-19 修好 68 `env/sdk` 的 ffmpeg 权限（详见 PROGRESS 迭代 132 / KI-061）。
- **2026-12-19 告警视频回溯比例修复（九十一，v1.4.81）**：此前所有片段“前多后少”：根因①包环时钟把 DTS 锚定到探测后的
  第一条包，avformat 探测/缓冲的几秒被当成“现在”，环时间比真实墙钟快 2~4s，`request_clip` 等环时间 alarm+post 时
  真实只等了 0~2s，真实窗口整体前移；②片段从“≤alarm-pre 的最后一个关键帧”起播多出一个 GOP，且环只多留 2s pre，
  GOP>2s 时环里找不到更早关键帧、fallback 从起点之后起播（安全帽检测 GOP≈4s，片段 8.52s）。修复：环时钟 slew 对齐
  真实到达时间；取最接近目标 pre 起点的关键帧；`post` 按 `pre_actual×post/pre` 缩放，保证告警图落在配置回溯比例；
  环 keep 提到 pre+post+6s；`AIDETECT_ALARM_BIAS_MS` 允许负数；deadline 放宽。验证：环时间超前从 +2~+4s 降到
  +0.3~+0.9s；11:01~11:03 四条新告警 pre/post 分别为 4.70/4.70、6.79/6.79、3.42/3.42、6.78/6.78（完全按 0.5）；
  OSD 抽帧也约 50/50。代价：流拷贝必须从关键帧起播，总时长随 GOP 变化（4s-GOP 源实测 6.8~13.6s，10s/0.5 配置），
  比例优先；解码/推理排队仍有约 0.3~0.7s 残差，可用 BIAS_MS 微调。25/68 已部署 v1.4.81。详见 KI-074/ADR-157。
- **2026-12-18 告警“人刚出现 2 秒就报警”分析（九十，v1.4.80）**：集团压测任务_19 16:55:40 `未穿反光衣` 告警，配置
  `helmet_3cls_no_vest_sec=5`；日志显示 16:33:43~16:55:40 没有任何 vest 检出，16:55:40 人第一次被基座检测到（0.816）同秒就出告警。
  根因：`update_alarm()` 在 `dets.empty()` 时提前 return，目标 TTL 清理在函数末尾，且部分裁剪分支只在有检出时调用它 →
  confirmed/pending 目标在无检出期间永不老化；16:55:40 新框（1035,580,1179,719）命中 16:33:43 的旧 confirmed 目标
  （IoU≈0.29>0.12），走 `st.confirmed && alarm_due` 立即重复告警，绕过了 5s keep。修复（v1.4.80）：新增
  `prune_alarm_targets()`，每帧、匹配前先按 TTL 清理（confirmed 2s；pending max(3s,keep+grace+1s)），过期目标不再参与匹配。
  另：该段视频 8.84s（原配置 10s/5+5）且告警图在片段末尾（既有片段取窗问题）；画面里此人像穿荧光背心且紧贴画面下边缘，
  “未穿反光衣”也可能是误判（可另行复核）。25/68 已部署 v1.4.80。
- **2026-12-18 25 实时预览转圈事件（八十九，已恢复）**：11:08 AI 因 dmabuf 超过回收阈值（1413，阈值 recycle 1350）在无观看者时
  自我回收，退出时线程卡在 VPU/JPU 驱动（D 状态，`docker restart` 120s 超时）；宿主 watchdog 于 11:15 强制 sysrq-b 重启整机。
  重启后 `aidetect`（`unless-stopped`）未自启，watchdog 首探在 11:18 才把它拉起，故 11:08~11:18 实时预览无帧转圈。现已恢复：
  21 任务运行（18 ok / 3 connecting 为既有源问题），Playwright 预览 9 秒收到 29.6MB 帧/1920×1080 canvas；刷新页面即可。
  加固（两盒）：`aidetect` 容器 `restart=always`；watchdog timer `OnBootSec=3min→60s`；68 补装 `/usr/local/bin/aidetect_watchdog.sh`
  + service + timer。根因仍是 KI-059（dmabuf 增长，保护回收）+ KI-060（D 状态退出卡死），参见 KI-091。
- **2026-12-17 目录纠正：inference 回原位置、告警媒体独立到 gh-aibox-src/alarm_events（八十八，布局）**：按需求方说明，
  `/data/CT/project/ai/inference` 是老项目（旧 Python 服务）目录，**两盒均放回原位置**（25 原有内容；68 从 25 复制老项目文件，
  仍无旧告警）；告警图片/视频及临时片段独立到 `/data/CT/project/ai/gh-aibox-src/alarm_events/{save,video_transtation}`；
  aidetect/aibox-api 宿主机挂载、`docker-compose`、`.work/deploy_*`、`tools/purge_orphan_media.py` 默认路径同步；`.dockerignore`
  增加 `alarm_events/`；容器按新挂载重建，25 21 任务正常/图片视频 200，68 服务正常且任务仍全部停止（配置与 25 一致）。
  两盒 `/data/CT/project/ai`：25 = gh-aibox-src + inference + test；68 = gh-aibox-src + inference + text_1。详见 PROGRESS 迭代 128 / ADR-155。
- **2026-12-17 告警保存天数修复 + inference 迁入 gh-aibox-src + 覆盖部署到 10.10.206.68（八十七，v1.4.79）**：① 参数配置
  “告警记录保存天数”数据库侧原本生效（每次新告警入库时删 >N 天的 `tb_alarm`），但物理文件一直未删（26GB 堆积）：AI 曾上报绝对路径
  （.NET Storage 根 `/app/wwwroot` 拼不上），且约 5% 告警 `video_path` 为空，`PathUtils.Combine(root,"")` 抛
  `ArgumentOutOfRangeException` 使清理循环中断（每次入库 500）。修复：AI `report_media_path()` 上报相对 `DATA_ROOT` 路径、
  无视频用 `no-video.mp4` 标记；25 库迁移（7590 行绝对→相对、1156 行空视频标记、4 条参数文案更正）；新增
  `tools/purge_orphan_media.py` + 每日 systemd timer 兜底清孤儿文件/临时/日志；前端详情遇标记显示“无视频”。
  “默认1000条”只是旧文案，代码中无按条数保留逻辑。验证：合成过期行触发 `ReportAlarmEvent` 200、记录与临时图/视频均删、
  0 异常；孤儿清理 10157 个文件 11.2GB（/data 52G→41G）；新告警相对路径、`/aibox/` 图/视频 200、首页 12 图无 4xx。
  ② 告警媒体目录：`inference` 是老项目目录，位于 `/data/CT/project/ai/inference`；告警图片/视频在 `/data/CT/project/ai/gh-aibox-src/alarm_events/{save,video_transtation}`（容器内仍 `/data/CT/project/ai/inference/...`；v1.4.79 起上报相对路径）。
  ③ 整套覆盖部署到 68：清空 68 旧容器/镜像（含 `v1.3.0`、`aibox-label/video` 服务）、删 `gh-aibox-dev`/旧 inference、
  models 移入 `gh-aibox-src/models`、env 移入 `gh-aibox-src/env`；源码/配置 DB（通道 86、任务 116、任务算法 1203、区域 39，
  清 `tb_alarm`/`tb_task_logs`）/最新 dist/nginx 配置/AI v1.4.79 镜像（68 重编译构建）+ aibox-api/nginx 镜像均就绪；
  `AITask__BaseUrl=http://10.10.206.68:9000/` 覆盖验证通过；按决定 68 全部 116 任务 `status=2` 未启动（AI running 0）。
  ④ 网络分析结论：68 位于上网行为管理/准入网关（`zr.ccgdc.com`/`10.10.66.18`）后，非白名单 HTTP 被门户重定向、非白名单端口
  被中间设备伪装 RST（tcpdump 证据）；25 直连可访问 gcloud `117.88.69.250:9193`、ISC `10.10.69.250:443/554`、外网流媒体
  `203.205.90.130:8755` 与 DNS `10.10.55.3`。需网络侧给 68 开通相同白名单/网段后再启动任务。详见 PROGRESS 迭代 127 / ADR-153~154 / KI-087~089。
- **2026-12-17 工作区/盒子清理与源码路径统一（八十六，运维）**：工作区删除 `.idea/3/edgeproj/gh-aibox-main/ghidra_*` 等
  15 个无用目录（保留 .toolchains Node 工具链、.work 部署/测试脚本与备份）；盒子删除 106 个旧 `aidetect:*` 镜像 + 悬空镜像
  （最终只留 `aidetect:v1.4.78`、`aibox-api:latest`、`nginx`、dotnet 基础镜像 5 个），删除 `gh-aibox-dev-src` 等 7 个旧目录；
  **最新完整源码统一放在 `/data/CT/project/ai/gh-aibox-src`**（web/api/docs 与工作区一致），部署模型移到
  **`/data/CT/project/ai/gh-aibox-src/models`**（容器内仍挂载 `/models`）；`.work` 部署脚本、文档、`docker-compose.yml`、
  `.dockerignore` 已同步；重建 v1.4.78 容器后 21 任务正常。详见 PROGRESS 迭代 126 / ADR-152。工作区 `gh-aibox-dev` 是最新源码
  权威区，盒子只作部署/构建拷贝。
- **2026-12-17 行为开关/告警类别 + 其他配置三表 + 首页修复（八十五，v1.4.76/v1.4.77/v1.4.78）**：① 抽烟打电话检测按
  `behavior_enable_smoking/calling/playing` 过滤（未启用行为不检测不画框），smoking_call 告警类别按实际触发的行为
  （抽烟/打电话/玩手机）上报；② 「其他配置」删除 6 个 `*_our` + 人数监控（人头）+ 人员聚集（密度图）数据，告警类别补齐/重归属
  （抽烟打电话检测=3 类），阈值配置 UI 重构为“人员底座+每算法卡片”，新任务初值改取阈值配置(DB)；③ 首页：现场告警图片 404
  修复（resolveAlarmMediaUrl）、任务警告比重 top8+其他横向柱可读、设备标识改主机 eth0 MAC（AI device_mac）、警告类别配色/图例、
  首屏顺序；另修预览看门狗看客重连误回收进程。验证：A/B 热更新开关生效、合成告警类别映射正确、阈值 0.75↔0.76 联动新任务页、
  首页截图、21 任务无漂移。详见 PROGRESS 迭代 125 / ADR-149~151 / KI-083~086。
- **2026-12-16 停用后被 reconcile 重新拉起修复（八十四，v1.4.75）**：`数值技术中心_大门` 停用（DB status=2）后仍出现在预览：根因是
  .NET StopTask 先调 AI `/task/stop` 再写 DB status，AI reconcile（2s 一次）用旧快照 status=1 把刚停止的任务又 `start` 了，
  且 reconcile 从不停止"AI 在跑但后端已停"的漂移任务。AI 已加 start/stop 时间戳、reconcile 30s 停止护栏与 drift-stop
  （后端 status≠1 → 停止；10s 新启动宽限）。验证：重启后 AI 20=DB 20 无漂移；强制 `/task/start` DB 已停用任务 12.1s 被 reconcile
  停掉；DB status=1 任务被 stop 后 33.2s 才按后端重新拉起。详见 PROGRESS 迭代 124 / KI-082 / ADR-148。
- **2026-12-16 列表状态遮挡 + 告警图蓝框 + 确认框风格（八十三，v1.4.74）**：① 状态列短标签（`compactStreamError` 映射 GCLOUD/RTSP
  错误为设备不在线/取流失败等）+ `.status-cell` 省略 + 列宽 14/16em，修复长错误溢出覆盖操作列；② 告警图重复告警分支在
  `save_alarm()` 前同步全部目标的 confirmed/pending（`sync_alarm_flags`），修复已确认目标周期重报时告警图仍画蓝框；
  ③ `createDiscreteApi` 传入 `darkTheme + biTheme/theme.json` 并加 `Dialog` 深色覆盖，性能提示确认框与 BI 深色风格一致。
  验证：Playwright 状态行无溢出（tag 1186~1198 < 单元格右 1271）、通道 10 行均 `取流失败`；v1.4.74 重启后 task_08 boat
  周期告警图为红框；详见 PROGRESS 迭代 123。
- **2026-12-15 设备性能瓶颈提示（八十二，v1.4.72/v1.4.73）**：AI 新增 `GET /capacity/estimate`（解码等效/TPU/CPU/load/dmabuf/RSS
  的当前值与 ok/warn/critical 分级，支持 `add_tasks/add_algos/detect_interval_ms` 预测）；任务页右上显示负载标签（10s 刷新）、
  编辑/新增页显示当前负载并在预估超阈值时 `n-alert` 提示、保存与启动前弹“仍要保存/仍要启动”确认框（不限制配置）。
  验证：18 任务时 `decode_units=21.09/32`、`decode_ratio=0.99`、`tpu=28%`、`dmabuf=493`；`add_tasks=10&add_algos=40` 预估 critical（98%）；
  Playwright 验证标签/告警/确认框与截图见 PROGRESS 迭代 122。另修 `Task::status()` 的 fps 为 2s 滚动窗口（避免重启后误报）。
- **2026-12-15 KI-079 修复：告警片段转码不再阻塞推理线程（八十一，v1.4.71）**：`save_alarm()` 把 ring/worker 告警片段交给
  每任务后台 finalize 线程（转码+上报+可播校验），推理线程立即继续检测；异步 sail dump 仍走 decode 线程。
  验证：集团压测任务_08（4K）15:41:14 开始 finalize → 15:43:01 转码完（107s），期间 `base people boxes=5~8` 持续输出、
  `preview dets=8 persons=6 age=580`、15:41:58 截屏有框；15:41:44 第二个告警自动排队。修复前同场景 110s 内
  `preview dets=0 persons=0 age=12s→72s`。重启后 18 任务 dmabuf 回落到 502（进程重启即可清 dmabuf）。详见 PROGRESS 迭代 121/ADR-145。
- **2026-12-15 超载时间漂移 + task_08 人形框间歇消失定位（八十，仅分析）**：① 27 路时各档解码掉到 20~22fps（源 25），
  解码器按低于源的帧率消费本地 UDP 缓冲里的旧包 → 画面内容时间越走越慢；降到 18 路后解码 28~30fps 持续约 2 分钟把
  缓冲消费掉（快进追平），14:36 起回到 25fps。AI 进程内队列均有界（只留最新帧），不会爆内存；风险是 dmabuf 看门狗。
  ② `集团压测任务_08`（4K）大部分时间无人形框：预览在检测快照 age>5s 时清框，而每次 HEVC 告警的片段收尾
  （`finalize_video(true)`→软件 HEVC 解码+h264_bm 转码，`std::system`）在推理线程同步执行，4K 11.8s 片段实测 108~110s，
  期间该任务无检测（`preview dets=0 persons=0 age=12s→72s`）。算法没缺（`base people deep=1 boxes=6~14`）。修复方向：
  转码/上报移到后台线程。③ 停止任务后 dmabuf 不回落（18 路仍 ~1250），建议近期安排一次整机重启清 dmabuf（KI-080）。
  详见 PROGRESS 迭代 120、KI-079/080、`STRESS_TEST.md` 第 7 节。
- **2026-12-15 20 个未启动集团压测流逐个复核+更换 code（七十九，无代码改动）**：用户报 20 个 `集团压测任务_*` 无画面
  （13:55~13:59 批量启动时平台大量 504 `device stream is ont online`，随后停掉）。逐个用平台签名 resolve + 容器
  ffmpeg 拉流测试：15 个当前 code 实测有画面（6s 解码 58~153 帧；部分 720p 源约 10fps）；5 个换成验证有画面的 code
  （04→01763、06→01764、11→01765、16→05088、07→05593），20 个任务全部保持停止未启动。平台流会间歇性 504/断流，
  同一 code 13:58 失败、14:15~14:22 正常；批量同时启动易撞 504 波峰，建议分批启动。详见 PROGRESS 迭代 119。

- **2026-12-15 36 任务压力测试 + 长时监测（七十八，v1.4.70）**：用集团安全云平台 code 补满 36 个任务槽位（现有 10 + 26，
  每任务 3 算法 = 108 个算法-任务实例）。实测解码上限 ≈ 30~31 路 1080p@25 等效（官方 32 路），1080p 源在 28 任务内
  保持 25fps、36 任务掉到 17~19fps；1440p 8 路 25fps、17 路 13~15fps；4K HEVC 仅 2 路 14~18fps；算法侧 TPU 10~26%
  不是瓶颈，瓶颈是 VPU 解码与 CPU（36 任务 docker CPU 575~711%/800%）。36 任务 dmabuf≈1000 触到资源看门狗软限，
  v1.4.69 实测曾因 36 路超载 + 任务 starving 触发看门狗、进程退出卡 D 状态导致 PID1 僵尸需整机重启（28 任务 dmabuf≈780 更稳）。
  编码：36 路解码同时 h264_bm 1080p@25 约 6 路等效（4 路=29fps/路，12 路=12.5fps/路）。已装 systemd 监测服务
  `aidetect_stress_monitor.service`（60s 采样到 /home/linaro/stress_monitor.jsonl），明细见 docs/STRESS_TEST.md。
  另修 frame watchdog 重启网关时把 gcloud:// 直接喂给 ffmpeg 的 bug。
- **2026-12-14 测试_3 固定 4K（七十二，v1.4.60）**：按"清晰优先"执行，ISC 不再跨 streamType 回退
  （`AIDETECT_ISC_STREAM_FALLBACK=1` 可恢复旧行为），4K 打不开时保持重连而不是静默降成 704×576。
  验证：重启后 `resolution=3840x2160`、`decoder opened shape=1,3,2160,3840`。
  仍存在上游问题：平台这路 4K HEVC 常缺参数集（`PPS id out of range`）导致解不出帧，且本板 4K HEVC
  解码实测仅 10~17fps，无法 25fps 实时。详见 PROGRESS 迭代 110。
## 下一步

- **25 前端转圈/部署缓存与日志（2026-12-31 更新）**：已修复旧 hashed 资源 404（两盒 dist 已保留历史 assets，旧入口 JS 恢复 200；nginx index `no-store`）。若某台浏览器仍显示旧版转圈，按 `Ctrl+F5` 强制刷新即可加载新 index；以后部署必须使用保留旧 assets 的 `tools/deploy_web.sh`。两盒 nginx 访问日志已配置 `/etc/logrotate.d/aibox-nginx`（daily/rotate 7/compress）。25 当前 load 约 13（8 核）主要来自参考演示平台 `/data/CT/project/ai/test/aibox-model-web` 的 python+2 个 ffmpeg（>4 核）和 aidetect；如不再需要演示平台建议停掉以减轻负载。
- **通道/业务校验错误提示（2026-12-30 更新）**：API 已统一透出 `ResultMessageException` 的真实 message（v1.4.89，`aibox-api:bizmsg_20261230`）；通道名称仍要求唯一（相机编号可一机多通道重复），重名保存会提示“通道名称【xxx】已存在，请更换后重试”。若要改成已存在名称，请先调整/删除旧通道或换唯一名称；若仍见“服务器错误，请重试.”，先确认两盒 API 镜像为 `bizmsg_20261230` 且浏览器已加载新 Web，再看 `docker logs aibox-api | grep HttpGlobalExceptionFilter`。
- **南航任务现场告警视频/ISC 源（2026-12-30 更新）**：告警无视频已修复（v1.4.88），新告警已验证 MP4 正常；旧 09:29:38（2 条）/09:39:48 的 no-video 告警无法回填。ISC previewURL 有 30 分钟缓存，网关失效后可能长时间复用失效地址（DESCRIBE 500），必要时重启 AI 清缓存或等待 ISC 会话释放；见 KI-100。
- **告警上报正式启用（2026-12-29 起）**：真值测试完成后两盒 `tb_task.report_address` 与参数 `ServiceUpload` 均已清空；任务配置“上报地址”已改为选填，留空时只记录告警、不上报，正式启用时在任务配置填真实上报地址、参数配置填“文件服务器 HTTP 地址”。当前仅 mapped 的类型码可用（NoHelmet/NoVest/Smoking/Calling/Playing/PeopleGather/BoatNoLifeJacket/NoSuit）；非 ISC/gcloud 通道的 `mediaName` 回退 `tb_channel.code`，若接收端设备表不匹配会失败并按 `AlarmReportRetryIntervalSeconds` 重试；旧 pending 告警若 `report_address` 为空不会上报。
- **反光衣整人框基线复核（2026-12-29 v1.4.86 起）**：参考平台已把反光衣改为整人框（去掉 crop_ratio）；现场若出现漏报/误报，先确认 AI 启动日志 `vest crop=1.000000(whole-person)`，再用该场景样本复核（旧“上半身 50%”基线已过时；旧 crop_ratio DB/任务值忽略）。
- **dmabuf 增长/偶发整机重启（KI-059/KI-060/KI-091）**：当前靠“dmabuf>1350 空闲时进程回收 + 宿主 watchdog（失败 3 次 restart、
  仍失败 sysrq-b）”兜底；若 25 再次出现预览转圈，先看 `docker ps -a` 的 aidetect 是否 Exited、`/var/log/aidetect-watchdog.log` 与
  `docker logs aidetect | grep -E 'resource:|recycle'`。可考虑夜间低峰定时重启 AI 或继续定位解码器 dmabuf 泄漏（需评估任务中断）。
- **目录约定（2026-12-17 起）**：老项目在 `/data/CT/project/ai/inference`（不参与新部署）；告警媒体在
  `/data/CT/project/ai/gh-aibox-src/alarm_events/{save,video_transtation}`；模型在 `gh-aibox-src/models`；最新源码在
  `/data/CT/project/ai/gh-aibox-src`（两盒相同）。`.work/recreate_aidetect.sh` 可在不重建镜像的情况下按当前 env 重挂载 aidetect。
- **68 网络开通后启动任务**：需网络管理员为 68 开通与 25 相同的出网策略/白名单（`117.88.69.250:9193` gcloud、`10.10.69.250:443/554` ISC、
  gcloud 返回的外网流媒体如 `203.205.90.130:8755`、内网 DNS `10.10.55.3`），或把 68 换到 25 的网段/策略（可选把 netplan 改 DHCP）。
  开通后在 68 的 DB 把要运行的任务 `status` 改为 1（AI 会 reconcile 启动）；当前 68 全部任务 `status=2` 未启动。
  25 与 68 不要同时跑同一批源（gcloud 任务/10.10.206.107:8554 的 2 路 RTSP 会互相占流）。
- **68 保留项**：`/data/CT/project/ai/text_1`（1.5GB，非部署内容）未动；旧库/旧 dist/旧 nginx 配置备份在 68 的 `*.bak_before_iter127`。
- **工作区 `.work`**：约 10.8GB（旧 tar 包/测试截图/Playwright 等），需要时可再精简；部署脚本（box_sync_src/deploy_image/deploy_web/
  deploy_aibox_api/deploy_fresh_aidetect）在里面。
- **其他配置/旧告警类别口径**：清理后首页「警告类别比重」只统计当前有效告警类别（旧 未穿救生衣/抽烟/打电话/抽烟行为 的历史
  告警不在其中），「任务警告比重」仍统计全部历史告警；如需两图统一口径可在下轮决定是否迁移历史告警的 type_id。
- **抽烟打电话检测现场复核**：v1.4.76 起 task_08 只开抽烟时不再出“玩手机”框；建议现场再看一次 打电话/玩手机 告警的类别与图片。
- **集团平台流间歇性 504**：批量启动多个 gcloud 任务时平台会返回 `504 device stream is ont online`（同一 code 稍后又能拉流，见 KI-078）；启动请分批（每次 3~5 个、间隔 20~30s），并看 `/task/list` 的 health。当前 20 个 `集团压测任务_*` 均保持停止，code 已逐码复核（5 个更换，见 PROGRESS 迭代 119）。
- **集团安全云平台**：`集团测试通道`（`gcloud://11000000021322004804`）与已停止的 `集团测试任务` 保留在 206.25 上可手动启动复验；
  平台默认 `http://117.88.69.250:9193`，APPID/APPKEY 内置默认、可用 `AIDETECT_GCLOUD_HOST/SCHEME/APPID/APPKEY/STREAM/PROTOCOL` 覆盖；
  其它 code 只要在“海康监控清单/集团已接入监控/集团监控的code”列即可直接填。平台 9193 是明文 HTTP（手册写 HTTPS，客户端两者都支持）。
- **4K/高负载帧率**：本板 4K HEVC 解码 10~17fps（生产同测），两路 4K 同时跑时 1080p HEVC 也会被拖到 3~5fps（`decode gap`）；
  硬性需求的“源≥10fps 就 10fps”对 4K HEVC 无法保证，需网关转码 1080p@10fps 或子码流。
- **.NET 告警清理 500**：`ReportAlarmEvent` 插入后 `DeleteSystemAlarmEventAsync` 抛 `ArgumentOutOfRangeException`
  （`AlarmService.cs:73`），AI 侧已按 imgPath 查重避免重复行；告警“上传失败”状态/旧文件清理仍需 .NET 侧修。
- **测试_3（4K）已按"清晰优先"固定 4K**（v1.4.60）。剩余工作在上游：请平台侧修复该路 4K 的
  SDP/参数集；否则可改走"网关转 1080p@~10fps 稳定流"或回到 704×576 子码流。

- **2026-12-13 合流闪烁修复（七十，v1.4.58）**：合流某一格"任务未配置"与画面来回闪，根因是迭代 102
  加的"瓦片超 2s 未更新就画占位"在**每次合成**都判定，而 4K/重载通道的瓦片渲染偶尔要 2~3.5s，
  于是被反复打回占位。已改为**只在收到新观众的第一帧**做过期判定（阈值 5s）。抓 40 帧逐格验证：
  14K 仅第 0 帧、测试_3 仅前 6 帧是占位（等新瓦片），其余全部是画面；`connecting` 通道仍显示
  黑底状态卡（正常离线提示）。详见 PROGRESS 迭代 108。

- **2026-12-13 ISC 分辨率对齐（六十九，v1.4.57）**：测试_3 只有 704×576 而生产是 3840×2160，
  根因是 `.NET` 的 isc:// URL 带的是给 Web 播放器用的预览参数
  `protocol=rtmp&videotype=h264&transcode=1`，ISC 平台据此返回**转码预览流**（704×576）；
  生产要的是不转码主码流。实测平台接口：`rtsp+transcode=0` 返回 hevc 3840×2160。
  已在 `isc.hpp` 增加原生码流模式（默认开，`AIDETECT_ISC_NATIVE=0` 可关）：丢弃 videotype、
  强制 transcode=0、用 rtsp。测试_3 已变为 3840×2160，loadavg≈2.0~2.9。详见 PROGRESS 迭代 107。

- **2026-12-13 RTSP 卡死自愈（六十八，v1.4.55）**：测试_1/测试_2（都在 10.10.206.107:8554 媒体服务器）
  反复"视频流卡住"的原因不是源（5 分钟连续拉流无中断、生产盒子同流流畅），而是
  ①该媒体服务器对同一路 RTSP 有并发会话限制，我们重连时多次收到 `DESCRIBE 404`；
  ②ffmpeg 网关连不上后，SAIL 解码线程卡死在 Decoder 构造里（连 UDP 口都没绑），
  ③旧看门狗要求"网关 pid 非空"、流监督器只重建一次 → 卡死后无法自愈。
  已改为：看门狗在网关缺失时也拉起网关喂数据；任务连续 3 分钟无帧就请求管理器 `stop+start`
  重建（全局 30s 一次、单任务 5/10/20/40/60 分钟递增冷却）。实测杀网关后 45s 自动恢复；
  部署后连续 6 分钟两路稳定 25fps。详见 PROGRESS 迭代 106。

- **2026-12-12 抽烟打电话卡片（六十七，v1.4.54）**：算法内部逻辑本来就对齐（五类部件各自阈值
  `people_phone/hand/mouth/call/ciga_threshold` + `cigarette_size_percent` + 逐类 NMS +
  三个确认时长 + 三个开关），但编辑任务页卡片缺了「手部阈值 / 嘴部阈值 / 烟头尺寸上限」、
  多了 behavior 分支根本不用的 `conf_thresh / exceed_num`，且三个类阈值默认值写成 0.50。
  已按参考重排为 14 项（0.32/0.33/0.34/0.31/0.30、烟头尺寸 0.15、NMS 0.70、确认时长
  1/10/10、上报间隔 0、三个开关），`.NET` `tb_algo_config` 同步补齐 `smoking_max_sec`/`repeat_sec`
  并软删 conf/exceed（备份 `data.db.bak_iter105`）。真浏览器与 API 双向验证均为这 14 项。
  详见 PROGRESS 迭代 105。

- **2026-12-12 测试_1 无框（六十六，v1.4.53）**：现场 RTSP 里有人却一个框都没有，根因是**热更新路径**
  （`apply_pending_config`）复制了一份建模型逻辑、漏了迭代 101 给「人员聚集」加的 people 底座规则：
  用户在界面上保存任务后 `hot config applied models=1`，模型只剩 `people_gather`，底座丢失；
  重启进程（构造路径）又是好的，所以表现为"重启就好、一保存就坏"。已把「哪些算法需要底座」收敛成
  共用函数 `Task::models_need_people()`，构造与热更新都调用它；`/task/reload_config` 实测热更新后
  `models=2`、`base run spec=people deep=1` 持续正常。另把 测试_1 的 `enable_people_deep_mode`
  置 1（参考默认，1080p 远景更稳）。详见 PROGRESS 迭代 104。

- **2026-12-11 人员聚集卡片参数（六十五，v1.4.52）**：编辑任务页的算法卡片参数来自前端常量
  `constants/algoConfigCatalog.ts`（不是 .NET 的 tb_algo_config），迭代 101/102 只改了 DB 和说明
  文字，所以卡片仍是旧的「置信度/NMS/触发人数 3/持续确认 3s/上报间隔 0」。现已改为参考的四项：
  `聚集人数阈值 3（1..30 步1，人）`、`聚集框扩展比例 2.5（1..5 步0.1，倍）`、
  `持续确认 5.0（0..30 步0.5，秒）`、`上报间隔 30（0..600 步5，秒）`，并删除 conf/nms/exceed。
  真浏览器读 DOM 验证：卡片显示 3 / 2.50 / 5.00 / 30，与 aibox-model-web 一致。
  **C++ 内部逻辑与参数此前已对齐**（cluster_width_expand_ratio / cluster_people_threshold /
  keep_sec 5s 兜底，`groups=1 boxes=1 ratio=2.5`），本轮只补 Web 卡片。详见 PROGRESS 迭代 103。

- **2026-12-11 编辑任务卡片（六十四，v1.4.51）**：「安全帽检测（旧 4 类）」从编辑任务页消失的原因是
  前端 `AlgoConfigCards.inferAlgoCode()` 用「DB 参数 code 特征」反推算法（.NET 下拉没有 code），
  迭代 101 把该算法的参数 code 改成参考同 key（conf_thresh/keep_sec/repeat_sec）后特征匹配不上、
  名称兜底表里又没有「安全帽检测」。已补 `'安全帽检测' -> 'helmet'` 名称映射 + `crop_ratio+conf_thresh`
  特征兜底，并把前端目录里该算法的参数 code 同步为参考同 key、人员聚集说明改成聚类文案。
  真浏览器验证：编辑任务页 6 张卡片全部出现（含「安全帽检测（旧 4 类） minor 5」）；.NET API
  验证配置页参数（聚集 2.5/3/5/30、安全帽 0.8/0.7/1/5/30/0.7）。详见 PROGRESS 迭代 102。

- **2026-12-11 人员聚集对齐（六十三，v1.4.50）**：测试通道「人员聚集」一个框都没有的根因是
  `build_models` **没给聚集任务挂人形底座**（参考里 people_gather 是 `"base":"people"`，自己没有
  模型，只对底座人形框聚类）→ `persons` 为空 → 人形框和聚集框都没有。已让聚集任务自动加 people
  底座，并修正聚集框标签（之前被行为标签拼成"抽烟/打电话/玩手机"）、`keep_sec` 兜底 3s→5s。
  参数按参考完全对齐：算法配置页与 `/algorithm/list` 里 people_gather =
  `cluster_people_threshold 3 / cluster_width_expand_ratio 2.5 / keep_sec 5 / repeat_sec 30`
  （去掉 conf/nms），14 个任务 valueConfig 同步；「安全帽检测（旧 4 类）」改为
  `conf_thresh 0.80 未佩戴阈值 / nms 0.70 / exceed 1 / keep 5 / repeat 30 / crop_ratio 0.70`
  （DB `tb_algo_config` 备份 `data.db.bak_iter101`）。实测 9 个聚集任务全部出现蓝色人形框 +
  红色「人员聚集」框（`groups=1 boxes=1 ratio=2.5`）。详见 PROGRESS 迭代 101。

- **2026-12-11 前端自愈（六十二，v1.4.49）**：页面"跑一阵就卡死、刷新才恢复"是前端三条永久卡死
  路径：①半开连接（WiFi/休眠后 TCP 静默死，浏览器不报 close，永不重连）；②`createImageBitmap`
  悬挂导致 `decoding` 永远为 true；③重连 5 次就放弃。现已加**帧看门狗**（5s 无帧自动重连）、
  **解码看门狗**（3s 重置）、**无限退避重连**（1/2/5/10/15s，成功复位）、
  **唤醒自检**（可见/focus/pageshow/online 时超 2s 未更新就重连）、帧龄基准每 30s 滚动，
  并在画面角上提示"连接中断，正在重连…"。服务端补了 WS 会话 120s 无客户端消息的回收。
  已用真浏览器脚本验证"断流→5s 自动重连→恢复 10fps，且只重连一次"。详见 PROGRESS 迭代 100。

- **2026-12-11 实时预览（六十一，v1.4.48）**：单通道"越看越卡、时间差越来越大、切回合流又快速
  补播"的根因不在服务端队列（每会话只留 2 帧、聚合器只留 latest，抓帧帧龄恒定），而是
  **单通道预览的 LK 光流跟踪跑在解码线程**：一开单通道就做 2560→1280 VPP 缩放 + BGR 转换 +
  整图 `clone()` 到 CPU + cvtColor + LK，实测 **236~264ms/帧**，把解码从 25fps 拖到 4fps →
  解码器输入积压 → 画面越来越落后；关掉单通道后解码恢复 25fps，积压被快速消化，就是
  用户看到的"从旧时间点加速播放到实时"。现已默认关闭 LK（`AIDETECT_PREVIEW_LK=1` 可开，
  参考实现本来就没有光流，只用 3Hz 检测框 + 1.5s 保持），并把预览缓冲改成**三缓冲合并**
  （突发帧不再"忙就丢"）、RTSP 单通道 token 上限 4、单通道被看时瓦片降频而不是丢弃、
  超过 2s 的旧瓦片不画。前端切通道改为**重建连接**并加**相对帧龄闸门**（>2s 的帧丢弃），
  `BaseWebSocket.connect()` 先关旧 socket。实测：安全帽检测单通道 3.0fps → **12.9fps**，
  解码保持 25fps，合流仍 10fps 且瓦片持续更新，切换后无积压。详见 PROGRESS 迭代 99。
  注意：该相机自带 OSD 时钟比盒子慢约 10s（单通道与合流瓦片一致），不能用它判断时延。

- **2026-12-10 对齐（六十，v1.4.46/47）**：抽烟/打电话/玩手机“小蓝框”根因 = behavior 模型的
  **alpha 被写成 1.0**（参考是 **1/255**），输入大 255 倍 → 五个部件类全部饱和，于是同一帧被解成
  Phone/Call/Smoke 全高、画出一堆错位部件框。改正后与参考逐帧一致（测试_1：`手拿烟 743,213,782,267`
  vs 参考 `751,222,791,269`；参考只出 手拿烟+烟头）。同时把 `.NET` 任务里的五类阈值从 0.5
  改成生产/参考值 0.32/0.33/0.34/0.31/0.30、`cigarette_size_percent=0.15`，并补上参考的
  “同标签+IoU>0.6 去重”（部件框不再成堆）。顺带按参考重写 `boat_life_jacket`
  （114% 外扩 + class5 已穿概率 + 有效格过滤 + 已穿蓝框），与参考在 已穿救生衣 片上的输出一致。
  **MP4“时间比现实慢”** 根因是容器 `AIDETECT_FILE_MAX_FPS=15` 对 25fps 片源 = 0.6 倍慢放；
  现已默认**源帧率**（25fps 片 = 25fps，实测 10s 墙钟 OSD 走 10s），并把预览缓冲改成双缓冲乒乓、
  删掉每帧的 device→device 拷贝（4K 下那次 1080p 拷贝是解码跟不上的主因）：单通道预览
  **6~7fps → 11~15fps**，同刻单通道/合流瓦片 OSD 差 <1s。详见 PROGRESS 迭代 98。
  部署注意：本轮 `docker restart` 两次卡死（D 状态线程），其中一次只能重启整机；10000 端口
  参考应用无自启，重启后要 `bash run.sh`。

- **2026-12-09 对齐（五十九，v1.4.44/45）**：按**盒子上迭代 29 版**的
  `test/aibox-model-web`（workspace 里那份是旧快照，本轮已全量同步成盒子版）重新对齐
  算法逻辑/参数/可视化，并修掉三个现场问题：
  ① **测试_10 人框内的蓝框** = deep 分块把同一工人检成“全身框 + 上半身框”，
  旧代码只有 NMS 0.5、没有参考的“包含即并集”去重；现已 `dedup_persons` + `nms(0.3)`，
  一个人只剩 1 个蓝框（V3 未戴帽时：蓝人形框 + 红头框 + 红标签，与参考同构）。
  ② **测试_2(4K)/测试_9(2.5K) 不出框** = 旧代码 `w>=2500` 退回整帧 people 640×384，
  4K 里人只有 78×109 模型像素、分数 0.32~0.51，卡在 0.5 阈值下；参考 deep 只看开关、
  任何分辨率都切 4 块 people 640×384。改后 `boxes=2 best=0.66`（4K）/`best=0.87`（2.5K），
  预览稳定出人形蓝框 + 红头框 + 标签。
  ③ **抽烟/打电话误报** = behavior.bmodel 是 **5 个部件类** Phone/Hand/Mouth/Call/Smoke
  （每类独立阈值 0.32/0.33/0.34/0.31/0.30），旧代码按“3 种行为”把 **Phone 报成“抽烟”**、
  完全忽略 Call；现已按参考实现 5 类 + 每类阈值 + 烟头尺寸过滤 + 部件框，测试_1 复验
  `label=打电话 0.334 / 玩手机 0.687`，与参考同视频输出一致。
  ④ **MP4 通道卡顿** = `AIDETECT_FILE_MAX_FPS=5`（片源 6~25fps）+ 文件通道跑 LK
  （704×576 实测 130ms/次）+ pending 期间走 CPU 渲染（q95 大 40%）。现在 15fps 上限、
  文件通道跳过 LK（跟踪状态机保留 + 1.5s 目标框保持）、单通道统一设备快路径，
  实测测试_10 **13~15fps**（改前 4.3~5）、测试_9 10~14fps、测试_2 = 片源 6fps。
  ⑤ 顺带修掉 2.5K 预览底部彩条：VPP resize 返回后 CDMA 未排空就被另一线程转码，
  现增加 device→device hand-off 拷贝做完成屏障。
  详见 PROGRESS 迭代 97。验证：11/11 任务 ok、`loadavg 2.56`（改前 6.5~8.3）、
  构建通过、镜像 `aidetect:v1.4.45`。
- **2026-12-09 修复（五十八，v1.4.43 + nginx + web）**：单通道"时间流速变慢"其实是**浏览器缓存了旧前端**。
  服务端实测解码 25fps、帧龄恒定（3 分钟波动 3ms）、真 App 页面 180s 墙钟对应 181s OSD（无漂移）；
  但 nginx 对 index.html 没有 Cache-Control，浏览器继续用旧的 `<img src=blobURL>` bundle（会累积落后）。
  修复：index.html 加 `no-cache`、哈希资源 `immutable`；帧头 ts 改 epoch ms；预览页加 `?debug=age`
  帧龄浮层。验证：`curl -I /` 返回 `Cache-Control: no-cache`，App 单流帧龄恒定、OSD 1:1 推进。
- **2026-12-08 优化（五十七，v1.4.41/42 + web）**'：单通道画面"时间流速比现实慢、差距越来越大"。
  实测服务端帧龄恒定（±12ms/3.5min）、相机 OSD 本身有 ~14s 固定偏移，问题在**渲染端**：每帧换
  `<img src=blobURL>` 会让浏览器图片加载排队、画面停在旧帧（4 分钟落后 16s）。改为
  `createImageBitmap` 解码 + `<canvas>` 绘制（单解码在飞、旧帧丢弃），并把解码器 UDP 缓冲
  8MB→2MB（短时落后时延迟封顶 ~2-3s 不再累积）、帧头加 `ts` 便于量端到端帧龄。
  验证：canvas 路径 4 分钟相对帧龄 -3~+24ms；App 预览页 canvas 渲染正常。
- **2026-12-07 优化（五十六，v1.4.34~40）**'：合流流畅但单流卡顿 + 合流框红蓝闪烁。
  ① 合流 JPEG 编码移出 `canvas_m`（锁内 device→device 拷贝 ~1-3ms，锁外编码），不再让每个
  任务瓦片拷贝等一次 100ms 编码；② 单流优先于瓦片渲染（瓦片 token 顺延）；单流预算 100ms→66ms；
  ③ LK 跟踪最多 120ms 一次（繁忙场景单次曾 85~155ms），中间帧复用上次结果；④ 瓦片保留最近 2s
  的目标框，快照缺目标时补回——消除"同一个人红框变蓝框"的闪烁。实测：单流 6.9→**8.4~13.4fps**、
  合流 ~10fps 不降、连拍 40 帧 39 帧有红框且像素稳定（改前 2/41 帧红框消失）。
- **2026-12-05 优化（五十五，v1.4.22~25）**：dmabuf 零增长改造。① **死流不重建**：
  `Task::upstream_dead()` 的通道 supervisor 直接跳过；其余通道重建间隔指数退避
  （10/20/40/80 分钟），连续 3 次无帧就不再重建（网关看门狗继续重试）；② **软重连**：
  网关重启复用同一对本地 UDP 端口并保留 decoder，只在连续 2 次软重连无效时才重建；
  udp URL 加 `timeout=5s` 让 `read()` 及时返回，软重连秒级完成；③ **预览池化**：
  `pv_bgr_/pv_scaled_` 改为按 (format,size) 的 map 池，合流/单通道切换不再重建 BMImage。
  效果：dmabuf 由 +1.6~10/min 降到基本持平（详见 PROGRESS 迭代 91）。

- **2026-12-05 修复（五十四，v1.4.20/21）**：早间 RTSP/MP4 全部"重连"事故处理。
  根因是 **VPU 硬件卡死**（dmesg `VPU seqinit interrupt wait timeout`，只有整机重启能清）
  + **MP4 测试墙 7×4K + 11×2.5K 满帧 25fps ≈ 2.5G pix/s（约 2 倍 VPU 预算）**；
  卡死后 36 路无限重试（7 分钟 1102 次 `Failed to open codec`、816 次网关重启），
  每次重开 decoder 漏 dmabuf，dmabuf 50 分钟从 635 涨到 1366 → 进程回收 → 全通道重连。
  修复：① MP4 解码限速 `AIDETECT_FILE_MAX_FPS=5`（代码默认改为 10，实测每路 5fps）；
  ② 捕获 "VPU is hung" 立即 `stop_all()+_exit(1)` 由 docker 拉起，不再让 36 路空转重试；
  ③ frame watchdog 重启网关退避 60s→120s→240s→480s（收到帧即复位）；
  ④ 整机重启清 VPU；⑤ 重建 nginx 容器并加 `--restart unless-stopped`
  （原来没有策略，重启后容器消失、Web 全挂、aidetect 连不上后端）。
  复测：32 ok / 4 connecting（ISC 上游 500，外部）、dmabuf 936→942 基本持平、
  `VPU is hung` 0 次、合流预览 9.4fps、Web 200。

- **2026-12-04 功能（五十三）**：RTSP 告警视频修复 + 录制参数化 + JPEG 质量 70（v1.4.19）。
  ① **8 路 RTSP 改走"ffmpeg 网关 + 时间戳包环"**（`use_gateway_`：ISC 和 RTSP 都走网关，
  本地 MP4 仍直连）：告警片段从"6s、start_time≈70036s、图片偏后、`--dump-only` 经常
  rc=134(SIGABRT) 无视频"变为 **start_time=0 / 9.96s / 250 帧 / 图片正好在中间（±1s）**；
  ② **录制窗口参数化**：`Task::set_recording_params()`，`pre=round(时长×比例)`、
  `post=时长-pre`；包环保留时长改为 `pre+post+2s`（原先 ratio=0.3 时 pre-roll 会被裁掉、
  片段只有 8s）；③ 参数配置页复用通用表：新增「录制视频回溯比例」`VideoRecordPrefix`=0.5，
  原「告警视频时长」改为「视频录制时长（秒）」5~30s；aidetect 每 30s 拉
  `/aibox/api/ParamConfig/GetParamConfigPage` 热更新所有任务（实测 0.3→pre3/post7、0.5→pre5/post5）；
  ④ 预览 JPEG 质量 75→**70**（合流单帧 529KB→**484KB**，q95 时 690KB）。
  实测：36 running（32 ok/4 connecting ISC 上游）、RTSP 8 路全部 `gateway+ring`、无
  `alarm video failed`、`/health` 1.4ms。
- **2026-12-03 修复（五十二）**：整个 Web 端卡死 = **aibox-api 容器日志被告警上报刷到 34.4GB**。
  `tb_task.report_address` 里存的是数字（"1"…"18"，87 个任务）而不是 URL（历史脏数据），
  告警继承后 `AlarmReportingWorker` 每 5s 拿 10 条去 `PostAsync("1")`，永远抛
  "invalid request URI" 并重试（9,670 条告警），异常堆栈把 json 日志写到 34.4GB、`/data` 89%；
  磁盘变慢后 .NET 控制台日志写锁阻塞 → **所有打日志的接口挂住**，Web 整体假死。
  处理：删 34.4GB 日志（89%→56%）→ 用原配置**重建 aibox-api 并加日志轮转 50MB×3** →
  备份 DB 后清空非法 `report_address`（任务 87 条 + 告警全部，含解析不了的 shangbao1.com）→
  上报 worker 无待办，**日志增长 0 B/20s**；另删除 ~10GB 孤儿容器日志，`/data` 降到 **46%**。
  验证：页面 200/2.3ms、登录 POST 200/325ms、`/aibox/api/Task/GetTaskPage` 带 token
  返回 `totalCount=55`、无 token 401/7ms。aidetect 15:59 触发过一次设计的"空闲期回收"
  （dmabuf 1351），非崩溃。
- **2026-12-02 修复（五十一）**：MP4 通道再次黑屏的根因是**资源看门狗卡死**（v1.4.17）。
  18:04 dmabuf 涨到 1505 越过硬阈值，看门狗调用 `stop_all()` 清理任务时卡在 VPU 驱动里
  （进程 2 个 D 状态线程、9000 还 LISTEN、任务已全停）→ 所有通道黑屏，只能手动重启。
  dmabuf 实测：重启后 425 → 10 分钟 ~995（启动期）→ 次日 18:00 1475（约 **27/h**，
  有人看预览时更快）；09:00~12:00 `file loop reopen failed` 每小时 106~845 次，
  就是 MP4 黑屏的直接证据（BM 资源吃紧后解码器重开失败）。
  修复：① 看门狗 `stop_all()` 改 detach + **3s 后硬 `_exit(1)`**，绝不自阻塞；
  ② 新增空闲期主动回收（`AIDETECT_RECYCLE_DMABUF` 默认 1350，无订阅者才重启，用户无感）；
  ③ 合流墙不再跑 LK 跟踪（只在单通道观看时跟踪，省 2 次 VPP + 2 次 LK/任务/tick）；
  ④ JPEG 质量显式 75（合流帧 690KB→529KB，-23%）；⑤ 容器日志轮转 100MB×3
  （旧容器 20h 写了 1.27GB）。硬件 JPU 编码二次尝试（单线程 worker）仍然楔死驱动并
  触发一次重启，已回滚并默认关闭（生产用的是 libboard_sdk 的 `create_jpeg_encode`，
  不是 sail/libbmcv 的 JPU，见 ADR-110）。实测：36 running（31 ok / 5 connecting ISC 上游）、
  18 路 MP4 全 ok、合流 4.7~9fps（暖机后；5.5 分钟连续观看 4.68fps 均值）、`statusCards=0`、健康 1~50ms、`RestartCount=0`、dmabuf 稳态 998~1027 无净增长。
- **2026-12-01 修复（五十）**：实时预览「反复断开重连/极卡」根因修复（v1.4.13）。
  现场实测：合流 **1.0fps**、单通道 2.4fps、`tileMs` 3.0~4.7s；根因是每块 640x360
  合流瓦片都要 JPEG 编码、合流线程再解码 9 张再编码（一帧 18 次 JPEG 往返），而
  `sail::Bmcv::imencode` 实际是「toMAT 整帧拷回 CPU + libjpeg」，在 36 路解码负载下
  1080p 要 110~150ms，且全部串行在一把 `jpeg_hw_mutex` 上 → 瓦片排队 3~4.7s、
  合流 1fps；解码偶发 2~10s 帧间隔时，状态机 3s 就画黑底「已断开」、恢复再画
  「已恢复」黑帧，就是用户看到的"没几秒就断开重连"。修复：① 合流瓦片改**设备内
  直拷**（对齐生产 `MergeInstance`，合流每帧只 1 次 JPEG 编码）；② 状态卡片阈值
  3s→**10s**（`AIDETECT_STREAM_STALE_MS`）、恢复不再画黑帧、无人观看不生成状态帧；
  ③ 单通道去掉重复缩放并把缩放/BGR 缓冲池化；④ 资源看门狗从「dmabuf>1000 直接重启
  进程」改为**自适应**（软阈值只在真饥饿时重启、硬阈值 1.5× 才无条件重启），否则
  36 路真解码后 dmabuf 稳态就在 950~1000，健康状态下也会周期性把全部通道断开重连。
  实测合流 **7.2fps**（峰值 9；10 分钟长跑 5.49fps 稳定、无黑帧）、单通道 2560x1440
  **6.9fps**（`render_ms` 21~67ms）、2.5K 底部彩条消失、RSS 1.43GB→655MB。
  失败尝试：直接用 `bmcv_image_jpeg_enc`（硬件 JPU）并发调用会楔死 JPU 驱动
  （僵尸进程 + 9000 无 accept + 只能重启盒子），已回滚（ADR-106）。
- **2026-12-01 功能（四十九）**：任务算法配置界面重构为 aibox-model-web 风格（v1.4.8）。
  编辑任务页改为：顶部固定「人员底座」专栏（人员检测阈值/大分辨率人员检测/最多裁剪人数/
  检测间隔），下面每个算法一张专栏卡片（启用开关 + minor + 模型说明 + 可折叠参数）；
  数字参数全部是 **滑杆 + 数字输入框** 双向绑定，开关用 switch。参数目录
  `web/src/constants/algoConfigCatalog.ts` 与 `test/aibox-model-web/algorithms.py` 的
  默认值/范围/步进完全一致；人员底座参数会复制进每个已选算法的 valueConfig。
  C++ 同步支持新参数（crop_ratio/crop_expand/max_crop_persons/detect_interval_ms/
  smoking_max_sec），并纳入热更新签名。实测保存回读、10s 内热生效（detect_ms 300→500→300）、
  编辑页/新增页截图均正常。注意 `aibox-model-web` **不是 docker**，是 10000 端口的
  Flask 进程（run.sh/stop.sh），盒子重启不会自启。
- **2026-12-01 修复（四十八）**：预览“一直转圈”根因 + 删除人数监控 + 算法对齐（v1.4.6）。
  ① 根因：MP4 循环重开 decoder 失败时 `decoder_holder.reset()` 后 `decoder_` 悬空，
  下一轮 `read()` use-after-free 崩溃；崩溃线程占着 VPU/JPU 驱动锁卡在 D 状态，
  进程变僵尸但 9000 监听 socket 不释放 → 前端 WS 永远握手不完成（转圈），
  `restart=unless-stopped`/`docker restart`/普通 `reboot` 都不生效。
  已加 `open_decoder()`/空指针守卫/退避、去掉告警后的 decoder 泄漏，并装宿主看门狗
  （health 连续 3 次失败 → docker restart → 仍失败则 sysrq-b 强制重启）。
  ② 按 `test/aibox-model-web` 删除人数监控（head/head_count 源码、目录、底板全部移除）。
  ③ 7 算法权重/预处理/裁剪/阈值/确认/画框对齐：vest/helmet/V3 alpha=1/255，
  people 单阈值、deep<2500、1920+双跑，V3 双裁剪+模型头框，vest 顶部 50% 去掉 48×96
  门槛，boat YOLOv8 三尺度+宽度分支，behavior 上半身，gather 标签“人员聚集”。
  实测 704×576/1080p/4K 通道均正常出框（测试_18 四人、测试_2 4K 两人、office 红头框+标签）。
  遗留：boat 2560 分支 R/B 交换变体未实现；前端“转圈”文案未改（服务端已自愈）。
- **2026-11-21 修复（四十七）**：4K 预览框错位 + 反光衣穿/不穿校准 + 推理输入池化（v1.1.3）。① 4K（4096×2160）预览框/标签缩到左上角 1/4：render_jpeg 用成员 frame_w_ 缩放，而传入的已是缩放过的 preview_img_ → 改为按传入帧尺寸缩放，测试_6 蓝框已正确套人。② 反光衣：4K 实测上半身裁剪下未穿=1.00、穿=0.50~0.80、整人裁剪无区分度 → 改上半身 50% 裁剪 + 阈值下限 0.95，测试_6 黄背心不再误报、测试_2 白 T 恤仍正确报未穿。③ dmabuf 泄漏：推理输入改每任务双缓冲池（InFlight 归还），替代每轮新建 BMImage。待继续：测试_17/4 小目标出框（REA 人头/人数模型）、抽烟误报抽样、dmabuf 长期趋势。部署 v1.1.4（属性最小裁剪 48×96：小于 48px 宽的人形不做属性分类，测试_18 穿背心工人不再误报）。
- **2026-11-21 修复（四十六）**：误检框/抽烟裁剪/人头框/看门狗优雅退出（v1.0.9）。恢复基础出框阈值 0.8（0.5 会把 4K 远景纹理误检全画出来，即“框乱飞/屋檐框”）；行为模型改用上半身 60% 裁剪（整人裁剪下香烟只有几像素，导致误报）；V3 为合规安全帽输出蓝色头部框（生产对每个头部都画框）；看门狗退出前先 stop_all() 优雅停任务，释放上游 ISC 会话（此前 _exit 导致 ISC 会话堆积、所有通道 500/无画面）。实测 36 路全起。遗留：ISC 上游 500 未恢复、dmabuf 缓慢泄漏（需池化推理输入）、4K 反光衣正例校准、测试_17/4 小目标出框原因。部署 v1.0.9。
- **2026-11-20 修复（四十五）**：目标框显示状态机对齐生产 + 反光衣/安全帽裁剪对齐。生产 RE 证实
  `NoVest` 告警画人形框、`NoHelmet` 告警画人头框（5s 确认，`MinorHelmetDet` 反编译可见 5000ms），
  `MinorVest::boxesCropPolicy` 用**整个人形框**（CropPolicy 100% 宽高）。我们改成：基础人形/人头
  检测**蓝框**常显 → 告警目标出现时**蓝框 + 蓝底白字** → 连续 5s 后**红框 + 红底白字**
  （V3 用人头框、其余用人形框，一人一框）；反光衣裁剪由“上 30%”改为整框；基础出框阈值 0.5、
  属性准入仍用 `threshold_for_people`(0.8)，并加 40×80 最小裁剪。实测测试_18 蓝框/蓝标签/红标签、
  测试_1 5s 后红框红标签。遗留：4 头反光衣分类器在 38~50px 小裁剪上仍不区分穿/不穿，需 4K 正例校准。
  部署 `aidetect:v1.0.8`。
- **2026-11-20 修复（四十四）**：MP4 测试通道「连人都检不到」对齐生产。REA 反编译证实生产
  `PeopleMethod`（人形主检测）→ `MinorVest/MinorHelmetDet/MinorCigaretteFeature/
  MinorBoatLifeJacket`（裁剪再分类）两段式，deep 模式是 **0.6×W/H 四块瓦片（20% 重叠）**；
  我们这里有两处不一致：① `postprocess_yolov5` 用 `obj*sigmoid(类别)` 计分，而
  `people/people_big` 类别列恒 0 → 人形分数被乘 0.5（0.89→0.44），永远过不了 0.8 的
  `threshold_for_people`；② deep 模式只换模型、整帧 letterbox（整帧 obj 0.05，0.6 瓦片 0.89）。
  已改 obj 计分 + 4 瓦片 deep + 热更新保留 people_deep。实测测试_1 检出人形
  best 0.84~0.94 并触发反光衣/抽烟/救生衣标签，18 路 MP4 全 ok。
  部署 `aidetect:v1.0.4`。
- **2026-11-19 修复（四十三）**：MP4 通道闪烁与告警视频丢失。根因是本地 MP4 直连解码
  **没有按帧率节流**（片源只有 3~9s，1 秒内播完 → 反复 EOF → 每次推黑底白字「正在重连」，
  实测 125 次/分），加上容器沿用 `NO_DUMP=1`/`ALARM_RING=0` 把 packet ring 与 sail dump
  全关（只剩打不开 ISC 一次性 URL 的 worker），且告警时间误用 steady_clock（文件名 1970）。
  现在按片源帧率节流、EOF 静默循环、告警时间改 wall clock、packet ring 只在有网关 fan-out
  的通道启用。实测 36 路 **33 ok / 3 connecting**、18 路 MP4 全 ok、60s health 零翻转、
  告警出 9.95s H.264 视频与 `20261119_*` 图片。部署 `aidetect:v1.0.2`
  （调试中触发过 VPU 会话耗尽，重启盒子恢复）。
- **2026-11-14 修复（四十二）**：逆生产确认它**没有重启机制**（app 连续 39.5h、NRestarts=0、
  dmabuf 恒 133，靠每通道池化复用帧）；我们的增长来自连不上相机的**高频重连**。
  已给解码失败加重连退避，`dmabuf` 从 +1.3/分钟变为稳定 604~618。
- **2026-11-14 修复（四十一）**：ISC 再次全部无画面，根因仍是 BM 缓冲累积（15h 后 dmabuf 1359，
  稳态 610~660），先把 ISC 解码器拖死。看门狗阈值收紧到 **dmabuf>1000 / RSS>2000MB**；
  并加 **ISC 候选轮换**（解码器打不开编码时换下一个 streamType/协议，不再死循环）。
  重启进程后 29 ok，ISC 全部恢复（25K 704×576、预制场 1280×720）。
- **2026-11-13 修复（四十）**：大面积“没画面”的根因是 **BM(ion) 缓冲池耗尽**（故障时 dmabuf 925，
  正常 610~660），ISC 重连风暴叠加长时间预览把池子顶满，重启任务无效、重启进程立即恢复。
  已加资源看门狗：dmabuf>1500 或 RSS>2600MB 时记日志并自重启进程（阈值可配）；
  缩放算法本身无问题（1280×720 输出干净、dmabuf 不随缩放增长）。
- **2026-11-13 修复（三十九）**：预览缩放**全走 VPP**，按整数倍缩到 1080p 以下
  （2560×1440→1280×720、3840×2160→1920×1080、4096×2160→1024×540）。
  实测整数倍 VPP **比不缩放更省**：4K 单帧 render 160~288ms→42~79ms、合流 3.4→7.0~7.3fps、
  内存 1527→1473MB，CPU/TPU 不变。CPU 缩放仅作非整数尺寸的兜底。
- **2026-11-13 修复（三十八）**：2560×1440 通道预览花屏，根因是 `bmcv.vpp_resize` 只对
  **整数倍**缩小正确（×0.75 会读出彩色噪声）。现在只在整数倍时用 VPP，其余保留源帧由
  `cv::resize`（CPU）缩放；跟踪缩放改为“减半到 ≤1280”。花屏消失，合流 2.9→4.9fps。
- **2026-11-13 修复（三十七）**：按房规把单通道预览上限恢复为 1920×1080（源 ≤1080p 不缩放）。
  A/B 结论：4K 帧 JPEG 2.50MB→0.79MB（−68%）、渲染耗时约减半，但 **CPU/内存无变化**
  （瓶颈在解码+推理）；检测与告警仍用解码原帧，不受影响。生产是原尺寸出图，
  这里是与生产的一处知情差异，`AIDETECT_PREVIEW_WIDTH/HEIGHT` 可随时切回。
- **2026-11-13 修复（三十六）**：生产实测 >1080p 预览**不缩放**——生产新加的 2560×1440 通道
  预览页是 2560×1440 @ 5.00fps；反编译 `JpegEncoderInstance::onImagePoped` 只有
  `create_jpeg_encode(w,h,q)` + `frameToJpegByCpu`，没有 resize。我方 `preview_target` 已去掉
  1080p 上限按源尺寸出图（同一相机：生产 5.00fps / 我方 5.0fps @2560×1440）。
  4K 测试片源需要降档时用 `AIDETECT_PREVIEW_WIDTH/HEIGHT`。
- **2026-11-13 修复（三十五）**：按生产反编译结果对齐取流——① ISC **不自动切主/子码流**，
  按通道配置的 `streamType` 取（生产 `table_media.MediaUrl` 逐路写死，25K=1、预制场=0）；
  ② 补 HEVC 直通（识别到 `Video: hevc` 时 `-bsf:v hevc_mp4toannexb`），主码流 H.265 可解码；
  ③ 预览不放大、>1080p 才缩到 1080p（生产实测 704×576/352×288/1280×720 均为码流原尺寸）。
  25K 现在走主码流 704×576，与生产一致。
- **2026-11-13 修复（三十四）**：ISC 流无画面的根因是**主码流 H.265 解不出来**
  （`frame watchdog: no first frame`），与取流代码无关（`isc.hpp` 三个快照逐字节相同）；
  ISC 候选改为**子码流优先**（生产预览也是 704×576/720p 子码流），11 路 ISC 恢复 7 路，
  整机 21→28 路有图。单通道预览上限恢复规格 **1920×1080**（上一轮误降到 720p）。
  1080p 预览下合流 2.8~3.0fps、2.5K 单通道 6.3fps、ISC 720p 单通道 6.2~8.3fps。
- **2026-11-13 修复（三十三）**：检测裁剪也用缩放帧（有人可裁时每轮 4K→720 缩放一次，
  人形框换算后从缩放帧裁剪，人形检测仍用原图）——33 任务稳定后合流 **3.0→6.5~7.1fps**、
  all_2 5.2fps，2.5K 单通道 6.3~8.1fps（生产 720p 单通道 4.9fps、合流 8.7~9.2fps/22 任务）。
  同时纠正测量口径：任务刚重启 30~60s 内只有部分任务上量，读数偏高；之后统一
  “启动后 ≥3 分钟、连测 3 次”。生产侧核对：当前只配置 **22 个任务**（不是 36）。
- **2026-11-13 修复（三十二）**：按生产结构继续压缩预览开销——①**每算法独立节奏**
  （`AIDETECT_ALG_INTERVAL_MS` 默认 400ms，boat×1.25/behavior×1.5，基础人员模型
  每轮），测试_2 单轮从 103~617ms 降到 56~345ms，推理需求降约 20%；
  ②**每帧只缩放一次**（对齐生产 `DecodeInstance::requireScaled`）：4K 源缩到
  1280×720 后，跟踪/单通道/合流瓦片共用，`render_ms` 从 30~268ms 降到 20~67ms。
  33 任务实测：**合流 2.8→5.6~7.0fps**、测试_2（4K）2.4→3.2~3.7fps、
  2.5K 单通道 6.9~7.9fps（生产 720p 单通道 4.9fps、合流 9fps/22 任务）。
- **2026-11-13 修复（三十一）**：①标签之间的空行是**行为模型用了 1.1 倍扩边裁剪框**
  当上报框（比其他算法的人形框高 6px），已改回人形框，两栈合拢；②标签文案按任务
  实际开启的行为开关生成（只开抽烟 → `抽烟`，多开用 `/` 连成一个标签），底板改为
  **构建期预渲染**：`tools/gen_label_plates.cpp` 生成 `docker/labels/plate_*.png` +
  `labels.json`（16 个标签），运行时只读清单，**不再在任务启动时画字**；
  ③对照生产实测（网页只读）：生产 22 任务、合流 8.7~9.2fps、单通道 1280×720/4.9fps；
  我们 33 任务合流 3.0fps/单通道 2.5fps。推理闸门 cap=4 时 `wait_avg=0`（cap=2 有
  13~19ms 排队），故并发默认改为 **4**；同时把单通道预览上限对齐生产 1280×720，
  并加“积压时自动降检测节奏”。生产合流仍快我们 3 倍，瓶颈在 VPP/JPU/解码共享，
  下一轮按生产每算法独立流水线继续重构（KI-032）。
- **2026-11-13 修复（三十）**：标签底板改为“先画后量”（`putText` 后用
  `inRange+boundingRect` 取真实字形框），修掉 `抽烟/打电话` 末字被裁（底板从
  197x34 变成 182x39），三行标签完整可读。另实测 33 任务现场：推理闸门
  `wait_avg=0`/`peak_pending≤9`（不是调度瓶颈），但 33 路解码+VPP/JPU 把盒子打满——
  测试_2 检测轮 199~836ms、预览 2.1fps；并发 4 与 2 无差别，默认保持 2。
  15 任务以内正常（预览 5.8fps）。见 KI-031。
- **2026-11-12 修复（二十九）**：“检测标签无字”已定位并修复：标签底板原来只有 6 张
  PNG，`抽烟/打电话`、`人员聚集` 等算法上报文本没有底板，走 FreeType 兜底时又把
  原点当成左下角（实际是左上角），文字被画到底板外 → 只剩纯红条；快速预览路径更是
  直接不画。现在任务启动/热更新时用 FreeType 为**本任务所有算法标签**现渲染红底白字
  底板，快速路径直接贴；兜底 badge 原点修正。同时把告警目标 TTL 1s→2s、预览轨迹
  关联改成只比 label（行为模型每轮跳类），抽烟标签才终于能确认并显示；同一目标多
  算法命中时只保留一种状态（不再蓝框+红标签+多个倒计时叠在一起）。
  实证：`preview_test2_smoking_label_20261112.jpg`（抽烟/打电话、未穿救生衣、
  未穿反光衣三行都有字、贴同一个框）、`preview_test2_pending_countdown_20261112.jpg`。
- **2026-11-12 修复（二十八）**：推理调度改为**FIFO 公平闸门 + 有界并发**（默认 2，
  `AIDETECT_INFER_CONCURRENCY` 可调；实测 2 与 4 在 15 任务下无差别，需求远低于容量），
  去掉“所有算法共用一把全局锁”。改造前 15 任务并行时单次推理 187ms 里 172ms 在等锁、
  测试_2（4K/5 算法）一轮检测 1.7s，预览因快照超过 1.5s 而**完全不画框**；改造后
  等锁 0ms、测试_2 一轮 22~32ms，15 任务下正常出框并跟人。同时加了生产
  `onAllAlgoSkipped` 等价的需求上限（每任务检测节奏、裁剪只取最大 4 人）、
  多算法同目标**合成一个框 + 竖排标签**（消除嵌套/偏移框），
  漏检一次不再立刻清框（600ms 人形锚点宽限）。数字与图：
  [调优前后实测](docs/assets/infer_scheduler_measure_20261112.txt)、
  [生产调度符号证据](docs/assets/prod_infer_scheduler_syms_20261112.txt)。
- **2026-11-12 修复（二十七）**：预览框改为**按检测帧绑定 + 人员锚点**：
  轨迹保存 `(帧时间, 框)` 历史，新检测只把“检测框 − 该帧轨迹姿态”的
  增量修正到当前帧，不再把旧检测框重置到新帧；LK 失败时用内框模板匹配
  兜底。属性算法漏检时用全帧人员框把标签重新锚到人身上；框中心离开 ROI
  当帧删除，属性框在最新快照中无匹配且无人员锚点也删除。旧的 1s
  `active` 边缘框缓存已移除。单通道/合流约 8.7fps（36 路）。
- **2026-11-12 修复（二十六）**：预览框逐帧光流跟踪（LK，640 宽灰度），
  检测间隔内框跟着人走；ROI 边缘最后一个确认框保留 5s→1s，人出线后
  很快消失。检测本身仍是 AI 推理频率。
- **2026-11-12 修复（二十五）**：检测框按帧时间对齐（`dets_history_`
  选择不晚于预览帧的最新检测，再速度外推）；通道新增 MP4 协议：上传
  MP4 后任务循环播放，预处理/检测/预览与直播流同路径，但不上报告警。
- **2026-11-12 修复（二十四）**：钢筋厂2/3/4 的 ISC `cameraIndexCode`
  在 ISC 侧返回 `Camera not found`（生产日志也用同码重试），分组黑屏
  状态改为显示 `Camera not found`，不再只显示“已断开 6705s”；需要更换
  正确 cameraIndexCode/直连 URL 才能恢复画面。gateway UDP 接收缓冲
  1MB→8MB，修复 4K 单通道底部彩色撕裂。
- **2026-11-11 修复（二十三）**：无任务通道也能显示视频状态/分辨率。
  生产是 MediaChannel（视频通道）与 TaskChannel（检测任务）分离；我们
  不重构 39 路常驻媒体层（会额外占 ISC/VPU），改为 AI 按需
  `/channel/probe`：`ffmpeg -c copy` 只读流头、6s 超时、60s 缓存、2 并发，
  不进 BPU。通道页未配置任务的直连通道实测 `正常 2560x1440`；任务页
  按生产显示 `未运行/运行中/Input/output error`。
- **2026-11-11 修复（二十二）**：通道/任务列表显示真实视频状态。通道页
  新增“通道状态”，按 AI 帧状态显示 `正常 + 分辨率` / `正在连接` /
  `已断开 Ns` / `Input/output error` / `Camera not found`；任务页状态列
  覆盖后端“运行中”，显示真实健康。`/task/list` 新增 taskName、
  channelAddress、resolution、health、lastError。实测 14K `正常
  1280x720`、25K `正常 704x576`，失败任务显示 I/O 错误。
- **2026-11-11 修复（二十一）**：视频流卡死自动重连。根因是 gateway
  被杀后 `Decoder::read()` 仍阻塞，Task 永远 running 但无帧；现在
  `TaskManager` 对**曾经出过帧**且 2 分钟无帧的 Task 逐个 stop/start
  （30s 间隔、10min 退避），并把 `lastFrameAgeMs/everFrame` 暴露到
  `/task/list`。5 路重点 ISC 通道实测全部恢复；从未出帧的 ISC
  通道不再自动重启，避免抢会话。ISC previewURL 缓存 30min、失败回退
  旧 URL、请求间隔 120ms。
- **2026-11-10 修复（二十）**：ROI 外的检测目标不再画框/告警。原过滤只
  作用于基础人形检测，V3/vest/boat/behavior 的 crop 结果没有过 ROI；
  现在 `update_alarm` 入口和 `dets_` 写回前都按框中心过滤，算法自己的
  region 为空时回退任务级 ROI。实测 7c 低阈值下区域外目标被过滤，6488
  近全屏 ROI 内目标仍保留。
- **2026-11-10 修复（十九）**：运行中任务实时同步 ROI 和算法参数。原
  `main.cpp` 只在启动时调用一次 `reconcile`，且配置签名不含 ROI 和
  `threshold_for_people`；现改为**保存成功后前端直连
  `/task/reload_config` 触发**（生产 `handleRemoteMessage → onTaskArrived
  → archiveUpdated` 的同类事件驱动），推理线程帧间原地热更新
  `models_`/ROI，不释放槽位；2s 轮询保留为兜底，仅源地址/任务名变化才
  stop/start。实测 16:27:49 保存 ROI 后 `direct hot update` +
  `hot config applied models=3 rois=1`、无 task started；移除反光衣后
  models 由 3 个变 2 个，预览不再出旧标签；14K 保存 ROI 后单/合流均出现
  绿色区域线。
- **2026-11-10 修复（十八）**：合流框不跟人已修：检测框时间改为推理帧
  时间、推理队列只留最新帧、预览按帧龄外推；配置区域改取无框原图；
  单通道/合流/告警图按生产样式绘制绿色 ROI 区域线（ROI 保存后前端直连
  AI 触发热更新，2s 轮询兜底，14K 绿线已复验）；第 37 个任务被
  前端 36 路上限和 AI HTTP 409 双重拦截，不再出现“运行中但配置区域
  服务器错误”。
- **2026-11-10 修复（十七）**：新增任务页勾选算法后参数区空白已修复。
  根因是新增模式 `taskDetail` 为 null 时 `idx !== -1` 仍为真，解引用
  `taskAlgoResult` 抛异常；改为仅当 `idx >= 0` 且有记录时读已保存值。
  实测新增页 3 个算法 → 3 张配置卡/20 个输入。
- **2026-11-10 修复（十六）**：合流预览慢动作根因是解码线程内同步做 9 路
  JPEG；改为每任务 preview worker + latest-frame（丢过期帧），实测 64s
  窗口内合流 OSD 也走 64s，all_1 约 9.2fps。重连/未连接通道 1Hz 重发
  状态画面（时钟 + 已断开秒数），单通道不再只有 spinner。合流每格右上
  新增生产式黑底白字任务编号条，重连格也有、未配置格没有。合流槽位改为
  首空顺序分配，停止只留空不搬其它格；`VideoRoute=36` + 前端兜底使
  通道4 出现。上报门控 `max(任务3分钟, 算法86400s)` 已实测生效。
- **2026-11-10 修复（十五）**：多标签改回生产式垂直堆叠；删除新目标按
  中心距离继承红框的兜底，第二目标重新走 5s 蓝框倒数；6488 持续时长
  恢复 5s。
- **2026-11-10 修复（十四）**：通道新增重名自动改 `_2`；标签统一无置信度；
  预览 dets 保留 5s，消除推理空窗导致的 3s 无框。
- **2026-11-09 修复（十三）**：告警视频 ring 落盘失败回退
  `dump_in_worker`，并修复 pending 期间新告警丢视频；告警图标签固定
  贴框；`crowd_head` 隐藏，只保留生产同款人员聚集/人数监控；接入
  “人员检测基础配置” 0.85/deep=1（6488 演示任务 later 调回 0.3/0.0
  以恢复检测）；告警视频 watchdog 15s→45s，15:46 三亚新告警视频均
  True；17:49 视觉验证标签底边贴红框上沿、无间隙，多标签仅在重叠时向上叠；deep=1
  已切换生产 `people_big`（832×480/[1,8190,9]）；Server 2s 轮询配置
  签名，参数修改会自动热更新 task；抽烟按生产阈值调度，无额外几何模型；新增
  [算法逆向对照](docs/ALGORITHM_PARITY.md)、
  [告警视频链路对比](docs/VIDEO_PIPELINE.md)。
- **2026-11-09 修复（十二）**：按用户决定接受 ISC 并发配额限制，保持
  36 路同等取流；取消优先级、previewURL 10 分钟复用、1.2s 错峰。
  直连 RTSP 可绕过 ISC 配额，DecodePool/HighResLease 均 36 路；但 36 路
  同时 4K 仍受网络带宽/VPU 限制。
- **2026-11-09 修复（十一）**：修复任务编辑“服务器错误”——批量脚本插入的
  6 条 `tb_task_algo.created` 是 Unix 浮点数，API 期望 DateTime 字符串；
  改回日期字符串后 UpdateTask 返回 200。V3/vest 双告警均已落库。
  蓝色 pending 只显示倒计时不显示标签；上报间隔取任务 3 分钟与算法间隔
  的较大值，3 分钟内只抑制新上传，预览仍保留红框/标签。已确认目标标签
  一直显示，多算法同一目标标签向上错位；6488 恢复 helmet_v3+vest+boat
  三算法。所有通道同等启动，ISC previewURL 10 分钟复用、每 1.2s 错峰启动；
  仍只有 11 个 decoder、64 次 ISC 500，证明是 ISC 会话硬配额约 11，
  不是本地 36 路 decoder 不足。
- **2026-11-09 修复（十）**：恢复数智技术中心的 `vest`，与 `helmet_v3`
  并行；已实测同一任务 09:44:49 出“未戴安全帽 0.99”、09:45:16 出
  “未穿反光衣 0.98”，两条告警图/视频均落库。看门狗杀 gateway 后额外向
  decoder UDP 端口注入垃圾 TS 包唤醒阻塞 read；五个点名通道均恢复连续帧。
- **2026-11-09 修复（九）**：Task 增加 frame watchdog（15s 无帧/60s 无首帧
  杀 gateway 重连），泉惠排水渠1/凤凰咀博物馆/乙烯南路2/龙港/凤凰咀游客
  均已拿到 decoder 且连续两帧不同；V3 改为独立阈值，办公室白衬衫人员
  已输出“未戴安全帽 0.94”标签；告警图标签改板端直接绘制，不再依赖 Pillow。
- **2026-11-09 修复（八）**：办公室 `数智技术中心_test` 任务去掉 `vest`，
  只保留 `helmet_v3`，消除“未穿反光衣”误报红框；合流通道黑格是
  ISC 500/会话上限导致的无 decoder，不是前端问题。
- **2026-11-08 修复（七）**：behavior 按 YOLOv10 5 类 + people 人形框解析，
  近景吸烟者 class0 命中；救生衣确认 minor152 走 major1 人形框，和生产
  可见逻辑一致；凤凰咀强制触发告警已验证 HEVC→H.264 视频落库，
  DB `video_path` 存在、HTTP 200 `video/mp4`、1920×1080 H.264。
- **2026-11-08 修复（六）**：30 个任务已从 `helmet` 全量切到 `helmet_v3`；
  按生产 `minorId=195/majorId=1` 用人形框顶部 70% 裁剪，class0=未戴、
  class1=安全帽、阈值 0.5/0.7，206.25 日志已出现 `helmet_v3` 实际推理。
  behavior 模型按生产 YOLOv10 5 类解析并用 people 人形框（不再用 head），
  按 cigarette/call/phone 分类阈值判断；参考视频能框住近景吸烟者。
  HEVC 告警视频改为软件 HEVC 解码 + h264_bm 编码，并给 ring 文件加 3s 重试。
- **2026-11-08 修复（五）**：救生衣改为**人形框裁剪**推理（不再全帧扫水面），
  抽烟/打电话改为**始终扩成上半身**再用 0.5 阈值、吸烟 1s、只留最可信的
  一个候选人；14K/25K 预览已无救生衣误检框。V3 修正了类别顺序并改用 head
  供框，但黄帽工人仍被判“未戴”，暂不全量替换。
- **2026-11-08 修复（四）**：实时预览不再显示误检框。根因是 `boat_life_jacket`/
  `people_gather` 在无 ROI 河道场景大量误检，且预览把非目标检测画成绿框。
  已从 14K/25K/28K 移除这两个算法（八所中/北移除救生衣），预览/告警渲染只画
  `target/pending/confirmed`；14K/25K 预览已恢复干净画面。
- **2026-11-08 修复（三）**：告警媒体 URL 改走 dotnet 静态目录 `/aibox/<save相对路径>`
  （`/data/...` 被 nginx SPA fallback 成 index.html，是图片/视频全挂的根因）；
  告警视频写完检测 HEVC 并用板载 `h264_bm` 转 H.264，浏览器可播。
- **五通道取流根因**：ffmpeg 网关继承 AI 的 UDP socket，后启动的网关占用前一个
  decoder 的端口，decoder 报 `Address already in use`。已改 `fork` + 子进程关闭
  fd 3..1023 + 唯一端口分配 + 启动清理残留网关；ISC 按 RTSP/RTMP × streamType
  0/1 回退；reconcile 优先启动五个重点通道。实测 30/30 running、11 路 decoder，
  14K/八所预制区/凤凰咀游客中心/乙烯南路2/龙港钢栈桥全部有画面。
- **生产参数/V3**：`helmet_v3` 双阈值 + 上部 35% person crop + 持续时长/重复间隔，
  参考视频实测只报 2 次；`tb_algo_config` 已同步 8 种算法的生产独有参数
  （数值/开关/下拉），任务编辑页按算法渲染。
- 可运行性：C++ 服务 `build/aidetect/aidetect` 可启动；HTTP/WS 9000、任务启停、occupancy、area frame、任务/合流 WS、5 模型推理、告警图/视频/上报、模型多实例、4 路硬件合流均已验证；Docker 镜像 `aidetect:dev` 902 MB，Compose 已安装并部署。
- **实时预览（2026-11-05 重构）**：对齐生产盒子的"按需缩放 + 每任务 JPEG 编码 + 合流实例"方案：
  - 仅在有人订阅单通道 / `all_N` 时编码；无人观看时只保留 1fps 的 area 图；
  - 单通道 2560×1440 → 1920×1080，1920×1080/1280×720/704×576 原样输出（只缩不放）；
  - 源 >10fps 用令牌桶抽到 **真内容 10fps**，≤10fps 不补帧不抽帧；实测 11fps→10.0、
    9fps→9.0、25fps→10.0，重复帧 0；
  - 3×3 合流 1920×1080，按内容更新发送（实测 9.0~9.8fps，无重复帧）；
  - 告警视频仍为环形分片 `-c copy`，实测 2560×1440@25 源生成
    `2560×1440, 24.92fps, 10.03s` 片段；预览重构不影响告警画质；
  - 详见 [docs/PREVIEW_PIPELINE.md](docs/PREVIEW_PIPELINE.md) 与
    [docs/assets/preview_verify.txt](docs/assets/preview_verify.txt)。
- **告警视频（2026-11-05 重构）**：按生产 `libdump4` 的"回溯比例 0.5"思路，单模式新增**单媒体源网关**（每路一条上游 → 两路本地 MPEG-TS，解码/包环共用同一 PTS），告警包环取前后 5s；实测图片 OSD 19:59:43、视频 9.96s/250 帧，第 5 秒帧 OSD 19:59:42（同场景），图片居中。旧 ring（图片 18:57:24、视频 18:57:10–20）已复现并替换；dump 方案因 30 路下崩溃弃用。详见 [docs/ALARM_VIDEO.md](docs/ALARM_VIDEO.md)。
- **ISC（2026-11-05）**：逆向发现生产 URL 请求 `protocol=rtmp&transcode=1&videotype=h264`，旧代码却写死 `protocol=rtsp`；已改为解析并转发这些参数、断流重新 resolve；单模式由网关只保留一条上游连接，解码/包环读本地流。实测 ISC 单通道 1280×720/9.88fps；30 路容器曾实测 **7 路出图 = 6 路 ISC + 1 路直连 RTSP**；2026-11-06 迁移任务后实测仅 3 路 `decoder opened`，大量 `gateway no video stream`，受 `.25` 代理/ISC 会话限制（生产 .46 为 25 路直连）。206.68 到 ISC 的 83/443/554/1935 均被 ACL 拒绝（HLS 的 83 也不通），.25 已增加 `10445 → 1935`，RTMP 单路 1280×720/8.5fps 验证通过；30 路 RTMP 受 ISC 会话容量限制，当前部署用 RTSP 为主（见 ISC_PROXY.md）。详见 [docs/ISC_STREAM.md](docs/ISC_STREAM.md)。
- **算法插件/五种算法（2026-11-06）**：逆向生产 `libalg_plugin_*.so` 的 `get_plugin/get_params/get_desc/get_extra/get_extern` 自描述插件 ABI，提取 head/crowd/helmet/behavior/suit 六个 bmodel 并验证；已接入五算法并验证：head 2 个 Head 框、helmet 未戴安全帽、vest 未穿反光衣、people_gather/head_count 计数、smoking_call 抽烟告警；插件启动加载器可从 `libalg_plugin_*.so` 自动提取 bmodel；前端源码在 `web/`，已把五算法写入任务配置 DB 并验证显示/勾选；29 个工地任务已迁到新算法，办公室 6488 保留旧 `_our`；停止按钮实测 PATCH 200。新增 `GET /algorithm/list`。详见 [docs/ALGORITHM_PLUGINS.md](docs/ALGORITHM_PLUGINS.md)。
- **前端/任务迁移（2026-11-06）**：前端源码在 `web/`，算法配置由 dotnet `data.db` 驱动；已加入五算法与 `*_our` 旧算法，29 个工地任务迁到新算法，办公室 6488 保留旧算法；任务停止按钮根因 `n-data-table :loading` 覆盖层拦截点击，已改为仅空表时 loading，`pnpm build` 重新部署后停止/启动可点击（PATCH 200）；预览实现蓝框（未确认）→红框（确认）并把检测间隔降到 100ms；已用 NoVest 视频截到蓝框，红框旧位置问题通过 300ms 新鲜度丢弃 + vx/vy 速度外推（800ms）修复，5s 外推过冲已回退，并加同标签 IoU>0.5 去重。详见 [docs/PRODUCTION_ALARM_LOGIC.md](docs/PRODUCTION_ALARM_LOGIC.md)、[docs/PRODUCTION_PARITY.md](docs/PRODUCTION_PARITY.md)。
- **任务参数/告警状态（2026-11-06）**：任务编辑页移除间隔帧数/触发帧数/触发区间/上报间隔/视频时长，只留算法配置；全局上报间隔（分钟）和视频时长（秒）移到参数配置页；检测内部为 3s 蓝框倒计时→红框常驻，目标消失 1s 后重置，上报按全局分钟间隔。前端已重新构建部署，30/30 running。详见 [docs/ALGORITHM_PLUGINS.md](docs/ALGORITHM_PLUGINS.md) 第 9 节。
- **206.25 覆盖部署（2026-11-06）**：aidetect 镜像、805MB 模型、data.db、web/dist 已同步到 10.10.206.25；.25 上 30/30 任务 running、约 6~8/30 路 decoder（生产同样只有 6~8 路有画面，属项目部网络问题）；.68 aidetect 已停以释放 ISC；代理代码复制到 `/data/CT/project/ai/aibox-proxy-68`。详见 [docs/DEPLOY_25.md](docs/DEPLOY_25.md)。
- **2026-11-08 修复（二）**：停止任务 500 的根因是 decoder 读阻塞导致 `thread_.join()` 卡死；停止改为 detached cleanup，先杀 gateway，再异步 join；`.25` 实测 14K、入口2 stop/start 都返回 200；停止时清空 Aggregator 槽位，避免预览串框/旧相机构图。
- **2026-11-08 修复**：任务开始/停止幂等（AI 重启后按 DB status=1 自动 reconcile 29 个任务），告警图片/视频 URL 不再错误加 `/aibox/` 前缀（直接 `/data/...`），补齐生产阈值参数（未戴安全帽/反光衣/抽烟/打电话/人员阈值等）并新增 `helmet_v3`（`minor_helmet.bmodel`，YOLOv10 3 类）。
- **2026-11-07 修复**：`.25` 的 `AIDETECT_ISC_PROTOCOL` 被留在 `rtsp`，已切回 `rtmp`，30 任务恢复 6~8 路 ISC 出图；任务管理开始/停止被 `SecretModal` 的空遮罩挡住（外部图片加载失败、不可见），已移除并验证 PATCH 200；告警状态改为**每目标独立**（IoU/中心距匹配，新目标重新 3s 倒计时）；5 个“救生衣检测_our”任务已切到 `boat_life_jacket`；crowd 按生产 `CrowdMethod::process_people_head` 实现 `crowd_head`（96×160 双类热力图+offsets，softmax 阈值）。
- **船舶救生衣/ crowd 结论（2026-11-06）**：boat 按 YOLOv8（`VERSION_V8`）接入，
  无 ROI 71 框、`model.taskArea` ROI 后 2 框；生产源码/头文件全盘搜索未找到
  `board_algo_sdk.cpp`/`CrowdMethod*`/`HeatMap*`，按用户决定不接 crowd 密度后处理，
  人员聚集继续用 people 计数。
- 最近验证（2026-11-03，AI 盒子）：
  - `cmake --build build/aidetect -j8` → `BUILD_OK`。
  - **Damo**：安全帽 `7~9`、人员 `3~6`、抽烟 `1`、救生衣参考视频三段 `2/4/1`；真实任务 `6488...` 同时跑反光衣+安全帽。
  - **告警视频**：RTSP 触发后生成 H.264 2560×1440、9.64 秒、1.44 MB 视频；后端 `videoPath` 已验证。
  - **ISC**：通过 `10.10.206.25` 的 TCP 代理，8 个真实通道中 **7 个出图**：25K 281,448、三亚入口 99,408、三亚入口2 618,568、凤凰咀博物馆 653,624、游客中心 326,920、宁波 Y2 202,608、龙港钢栈桥 353,344 字节；八所预制区 RTSP open 失败。视觉见 `docs/assets/isc_real_*.jpg`。
  - **Web UI 验收**：登录 `testuser`，任务管理 30 条分 3 页全部启动，每页 10 条均“运行中”；AI `/task/list` 30 running/0 error。截图见 `docs/assets/ui_tasks_page1/2/3.png`、`ui_home.png`、`ui_preview.png`、`ui_alarm.png`；详见 `docs/UI_ACCEPTANCE.md`。
  - **状态图**：640×360 黑底白字居中，长错误文本换行；完整 WenQuanYi 字体已进镜像；验证图 `docs/assets/ui_status_centered.jpg`、`ui_preview.png`。
  - **检测标签**：Pillow 标签服务（9070）按 `draw_bmcv_chinese` 逻辑绘制红底白字，告警图已实测带白字；C++ 通过 `AIDETECT_LABEL_URL` 调用。
  - **合流空位**：未分配任务的槽位用 `no_task.jpg` 显示“任务未配置”，不再纯黑。
  - **当前部署**：`multi` 模式、30 个任务 running、`AIDETECT_NO_DUMP` 已移除；主机标签服务 9070、视频 worker 9071 运行。
  - **告警视频**：主机 `video_server.py` 调 `--dump-only`；单任务生成 500341 字节视频。
  - **首页温度**：AI `/get_occupancy` 返回 `chip_temp=59`、`board_temp=51`；首页首屏有短暂 51/51 的旧值，约 5-9 秒后刷新为 59/51，截图 `ui_home.png`。
  - **帧率/分辨率**（2026-11-05 起）：单通道按源决定——2560×1440→1920×1080，≤1080p 原样；内容帧率 ≤10fps（25fps 源抽到 10，9fps 源保持 9）；合流 1920×1080（640×360/格），按内容更新；告警图片同单通道规则；告警视频单路 2560×1440/25fps（`-c copy`）。
  - **预览心跳**：Aggregator 每 500ms 推送一次 `all_1..all_4`；Task 1s 无帧刷新状态图；状态图时钟在顶部，前端 blob 持续刷新。
  - **预览单通道限制**：前端源码已确认 `sendKey(taskId)` 存在；九宫格/空槽文字由 AI 服务端生成。206.25 的 `params_init.py` 实际硬编码的是 `rtsp://...207.241`，不是 ISC；206.68 的 `isc://` 仍因 ISC `missing data.url` 无画面。
  - **重连**：`Task::run` 改为外层重连循环；网络/解码失败只回到“正在重连”，任务保持 running，不因临时无流变 error。
  - **ISC 可用通道**：14K 实测解析成功；约 30 路中仍有部分 `missing data.url`，属于远程监控网络/ISC 预览 URL 问题，不作为任务失败。
  - **实时预览**：`StreamHub` 按 taskId/`all_N` 统计订阅者；Task 仅在有观看者时编码（单通道 1080p 上限、合流 640×360），Aggregator 仅在有订阅者时硬件拼图+JPU 编码并按内容发送；容器 30 任务下实测 6488 摄像机 2560×1440→1920×1080 单通道 **9.88fps**、其合流组 **9.75fps**，重复帧 0。
  - **告警视频上报**：最新 58427 告警详情 `videoPath` 非空；主机 video worker 9071 生成 500341~2461996 字节 MP4。
  - **父/worker**：父进程 multi 30 路 + `aibox-label.service`/`aibox-video.service` 独立 worker，systemd 已启用。
  - **worker 持久化**：`aibox-label.service`、`aibox-video.service` 已 `systemctl enable --now`，重启自动拉起。
  - **告警图片 404 修复**：nginx 容器补 `/data:/data:ro` 并加 `/aibox/data/ -> /data/` alias；告警卡片图片恢复，告警上报失败状态属于后端外部上报链路。
  - **ISC 网络诊断**：对比 `.25`（DHCP、可访问）与 `.68`（static、被 RST）；本机无 iptables/rp_filter 差异，判断为 ISC/安全设备按源 IP/MAC 的 ACL 差异。报告 `docs/NETWORK_REPORT_25_vs_68.md`，需要网络/安全运维放行。
  - **36 路 640×360**：36 个任务全部 running，stop 后 `running=[]`，`all_1..all_4` 正常。
  - **32 路 1080p/10fps**：`multi` 模式 + 640 预览，32 个任务全部 running、stop 后 `running=[]`，CPU 44%、TPU 6%、内存 888 MB。
  - **断流状态/重连**：坏流任务保持 running，单通道/合流预览显示黑底白字 `监控视频流状态` + `正在连接/正在重连`，实测 53,000 字节 JPEG：`docs/assets/status_reconnect.jpg`。
  - **ISC multi**：`loop=-1` + 阻塞 read 后，ISC 解析出的 RTSP 可在 multi 模式读帧（25K area 285,480）；但 multi 模式 RTSP 告警视频 `Decoder::dump` 崩溃，ISC 生产仍用 single。
  - **36×1080**：`AIDETECT_DECODE_MODE=multi` + 640 预览，36 个任务全部 running、stop 后 `running=[]`，服务存活；4 组解码纯压测 150 帧/通道 8.24 秒、RSS 129 MB。多模式对本地文件可生成 1.07 MB 告警视频。
  - **硬件合流**：`bmcv.imdecode` + `bmcv.resize` + `bmcv.image_copy_to` + `bmcv.imencode`，3×3 九宫格正确。
  - **Docker/Compose**：902 MB 镜像；容器内任务/area/WS、真实 ISC 通过；Compose v2.29.7 `config/up/ps` 通过。
  - 项目记忆检查：`8 通过 / 0 警告 / 0 失败`。
- 已知限制（重要）：
  - 开发盒到 ISC 需经 `10.10.206.25` 的 10443/10444 TCP 代理（见 `docs/ISC_PROXY.md`）；代理重启后要重跑，建议正式网络放行。
  - 默认 `single` 保留 ISC/RTSP 告警视频；`multi` 可跑 32/36 路 1080p 和 ISC 读帧，但 RTSP 告警视频仍崩溃，暂不作为 ISC 默认。
  - 救生衣参考视频已验证 `2/4/1`；更多现场视频可补。
  - `ModelScheduler` 已支持按 busy 扩容 + 空闲实例回收（`AIDETECT_MODEL_IDLE_SECONDS`，默认 120s）。
  - 告警视频只支持 H.264/H.265 输入；mpeg4 本地视频无法 dump。
  - HTTP/WS 仍是线程/连接同步 Beast，不是最终 async 方案。
  - 曾因频繁强杀进程/驱动异常导致 JPU 卡死；重启盒子后恢复。生产要优雅停服务。
  - 镜像 902 MB，基于本地 `aibox-api:latest`（Debian 12）+ 拷贝 OpenSSL 1.1。

## 下一步

- **25 前端转圈/部署缓存与日志（2026-12-31 更新）**：已修复旧 hashed 资源 404（两盒 dist 已保留历史 assets，旧入口 JS 恢复 200；nginx index `no-store`）。若某台浏览器仍显示旧版转圈，按 `Ctrl+F5` 强制刷新即可加载新 index；以后部署必须使用保留旧 assets 的 `tools/deploy_web.sh`。两盒 nginx 访问日志已配置 `/etc/logrotate.d/aibox-nginx`（daily/rotate 7/compress）。25 当前 load 约 13（8 核）主要来自参考演示平台 `/data/CT/project/ai/test/aibox-model-web` 的 python+2 个 ffmpeg（>4 核）和 aidetect；如不再需要演示平台建议停掉以减轻负载。
- **通道/业务校验错误提示（2026-12-30 更新）**：API 已统一透出 `ResultMessageException` 的真实 message（v1.4.89，`aibox-api:bizmsg_20261230`）；通道名称仍要求唯一（相机编号可一机多通道重复），重名保存会提示“通道名称【xxx】已存在，请更换后重试”。若要改成已存在名称，请先调整/删除旧通道或换唯一名称；若仍见“服务器错误，请重试.”，先确认两盒 API 镜像为 `bizmsg_20261230` 且浏览器已加载新 Web，再看 `docker logs aibox-api | grep HttpGlobalExceptionFilter`。
- **南航任务现场告警视频/ISC 源（2026-12-30 更新）**：告警无视频已修复（v1.4.88），新告警已验证 MP4 正常；旧 09:29:38（2 条）/09:39:48 的 no-video 告警无法回填。ISC previewURL 有 30 分钟缓存，网关失效后可能长时间复用失效地址（DESCRIBE 500），必要时重启 AI 清缓存或等待 ISC 会话释放；见 KI-100。
- **告警上报正式启用（2026-12-29 起）**：真值测试完成后两盒 `tb_task.report_address` 与参数 `ServiceUpload` 均已清空；任务配置“上报地址”已改为选填，留空时只记录告警、不上报，正式启用时在任务配置填真实上报地址、参数配置填“文件服务器 HTTP 地址”。当前仅 mapped 的类型码可用（NoHelmet/NoVest/Smoking/Calling/Playing/PeopleGather/BoatNoLifeJacket/NoSuit）；非 ISC/gcloud 通道的 `mediaName` 回退 `tb_channel.code`，若接收端设备表不匹配会失败并按 `AlarmReportRetryIntervalSeconds` 重试；旧 pending 告警若 `report_address` 为空不会上报。
- **反光衣整人框基线复核（2026-12-29 v1.4.86 起）**：参考平台已把反光衣改为整人框（去掉 crop_ratio）；现场若出现漏报/误报，先确认 AI 启动日志 `vest crop=1.000000(whole-person)`，再用该场景样本复核（旧“上半身 50%”基线已过时；旧 crop_ratio DB/任务值忽略）。
- **dmabuf 增长/偶发整机重启（KI-059/KI-060/KI-091）**：当前靠“dmabuf>1350 空闲时进程回收 + 宿主 watchdog（失败 3 次 restart、
  仍失败 sysrq-b）”兜底；若 25 再次出现预览转圈，先看 `docker ps -a` 的 aidetect 是否 Exited、`/var/log/aidetect-watchdog.log` 与
  `docker logs aidetect | grep -E 'resource:|recycle'`。可考虑夜间低峰定时重启 AI 或继续定位解码器 dmabuf 泄漏（需评估任务中断）。
- **目录约定（2026-12-17 起）**：老项目在 `/data/CT/project/ai/inference`（不参与新部署）；告警媒体在
  `/data/CT/project/ai/gh-aibox-src/alarm_events/{save,video_transtation}`；模型在 `gh-aibox-src/models`；最新源码在
  `/data/CT/project/ai/gh-aibox-src`（两盒相同）。`.work/recreate_aidetect.sh` 可在不重建镜像的情况下按当前 env 重挂载 aidetect。
- **68 网络开通后启动任务**：需网络管理员为 68 开通与 25 相同的出网策略/白名单（`117.88.69.250:9193` gcloud、`10.10.69.250:443/554` ISC、
  gcloud 返回的外网流媒体如 `203.205.90.130:8755`、内网 DNS `10.10.55.3`），或把 68 换到 25 的网段/策略（可选把 netplan 改 DHCP）。
  开通后在 68 的 DB 把要运行的任务 `status` 改为 1（AI 会 reconcile 启动）；当前 68 全部任务 `status=2` 未启动。
  25 与 68 不要同时跑同一批源（gcloud 任务/10.10.206.107:8554 的 2 路 RTSP 会互相占流）。
- **68 保留项**：`/data/CT/project/ai/text_1`（1.5GB，非部署内容）未动；旧库/旧 dist/旧 nginx 配置备份在 68 的 `*.bak_before_iter127`。
- **工作区 `.work`**：约 10.8GB（旧 tar 包/测试截图/Playwright 等），需要时可再精简；部署脚本（box_sync_src/deploy_image/deploy_web/
  deploy_aibox_api/deploy_fresh_aidetect）在里面。
- **其他配置/旧告警类别口径**：清理后首页「警告类别比重」只统计当前有效告警类别（旧 未穿救生衣/抽烟/打电话/抽烟行为 的历史
  告警不在其中），「任务警告比重」仍统计全部历史告警；如需两图统一口径可在下轮决定是否迁移历史告警的 type_id。
- **抽烟打电话检测现场复核**：v1.4.76 起 task_08 只开抽烟时不再出“玩手机”框；建议现场再看一次 打电话/玩手机 告警的类别与图片。
- **集团平台流间歇性 504**：批量启动多个 gcloud 任务时平台会返回 `504 device stream is ont online`（同一 code 稍后又能拉流，见 KI-078）；启动请分批（每次 3~5 个、间隔 20~30s），并看 `/task/list` 的 health。当前 20 个 `集团压测任务_*` 均保持停止，code 已逐码复核（5 个更换，见 PROGRESS 迭代 119）。
0. **boat 救生衣对齐（迭代 98 首选）**：参考迭代 29 已改为
   `class5=已穿概率、未穿=1-class5`，已穿时额外画“救生衣框”（蓝）；我们仍是旧的
   class3/alpha=1.0 分支。当前只有“安全帽检测”一路启用 boat，改完用该通道复验。
1. **抽烟正例回归**：找一段近景抽烟视频，确认 `Smoke` 类经烟头尺寸过滤后出“抽烟”，
   并检查部件框（手拿烟/嘴叼烟/手机/拨打）位置；测试_1 已确认 Phone/Call 两类不串。
2. **部署流程**：部署前 `systemctl stop aidetect_watchdog.timer`（health 失败会 docker restart
   再 sysrq-b 重启整机，本次就发生了一次），部署完 `systemctl start`。
3. **VPU 解码预算（KI-057）**：当前 11 路测试任务（3×4K + 2×2.5K + 704/1080）实测
   约 400M pix/s，`loadavg 2.56` 有余量；恢复到 36 路（7×4K + 11×2.5K）前先换
   1080p/子码流，或把 `AIDETECT_FILE_MAX_FPS` 降到 10。
4. 底层属性算法仍约 1s 一次、远小目标的人形框本身偏大；下一步用更紧的人形框裁剪或
   生产同款 10fps 基础检测做对比，区分“跟踪误差”与“检测框误差”；
5. 合流瓦片偶发一帧彩色花屏（单通道正常），先加瓦片 JPEG 完整性校验/重解码保护；
6. 历史告警里的 HEVC 视频按需批量转 H.264（当前只对新告警转码）；
5. “人员检测基础配置”已接入；deep=1 时加载生产 `people_big`
   （832×480/[1,8190,9]），不再是固定 384×640；
6. 30 路并发下 ISC 仍只稳定约 11 路；已改为所有通道同等、previewURL 复用、
   1.2s 错峰，剩余需 ISC 会话/项目部网络放行；
7. 告警同框去重（`isSameRectAlarm`）与 `VideoRecordLimitMB` 配额；冷启动预录预热提示；
8. V3 需按摄像头做 helmet/no-helmet 阈值与裁剪标定；当前黄帽样本仍会误判，
   不全量替换。`sensitivity_helmet_v3` 也未在 ability schema 暴露；
9. 抽烟/打电话已按生产 `people_*_threshold` 调度；生产没有独立
   hand/mouth/cigarette 行为模型，`CigaretteBoxMethod` 是路面烟头检测；
10. 增加预览 JPEG 质量/带宽档位（对齐生产 `QualityOfPreview`）；
11. 合流任务编号条当前在 Task 构造时取 `taskName` 并缓存，改名需重启任务；
    86400s 上报门控只在进程内保存，容器重启后首次仍会放行一次，后续可
    落盘到 `/data/.../save/.state` 做跨重启保持。
12. 4K MP4 预览偶发底部彩条（106 帧样本里 1 帧，<1%），先按“解码/JPEG 截断”方向排查，
    与迭代 50 的 VPP 花屏不是同一问题。
13. RTSP 直连通道的告警视频由 `--dump-only` 独立进程生成，只有后置窗口、没有 pre-roll；
    要补 pre 需给这些相机受控的第二条会话，或把通道改回网关 fan-out。
14. deep 人形模式每 1.2s 每任务 4 次 832×480 推理（CPU ~365%→465%）；TPU 吃紧时先调
    `AIDETECT_PEOPLE_DEEP_INTERVAL_MS`，再考虑按 ROI 只裁有效区域。
15. 生产 Minor 算法还有独立的 `boxesCropPolicy`（安全帽取头部/上半身、抽烟取上身），
    我们目前统一取“人形框上 30%”；后续按 REA 结果逐个对齐裁剪比例与最小尺寸
    （生产 `table_threshold` 62/63：人形最小 20×20px）。
16. 4 头反光衣分类器在 38~50px 宽的小裁剪上对“穿/不穿”都给 head0≈1.0（`tools/attr_probe`
    可复现）；需要生产 4K 正例（穿背心）做类别/阈值校准，或对小于阈值的通道只画人形框不判属性。
17. 测试_17（14K 航道远景）人形 obj 只有 0.47~0.56，低于绘制阈值 0.5 时仍无框；这类远景
    通道若要出框，需要更低阈值或换更敏感的人形模型（会带来误检，先保持现状并记录）。
18. boat 2500~2999 分支：参考实现的第二个变体会对裁剪做 R/B 交换，`bmcv.convert_to`
    不支持 BGR_PACKED，本版先用正常 RGB 跑顶部 70% 裁剪（KI-039）；等有 2560 救生衣
    正例再补通道交换或换预处理。
19. 前端“实时预览”仍只显示“网络正在连接，请稍候…”：服务端已加看门狗自愈，但前端
    可在 10s 无帧时给出“监控画面可能异常/重新连接”提示（`web/src/views/bi/current-preview`）。
20. 数据库里 `tb_algo_mode` 若仍有 `head_count`/`head` 行，界面仍可能列出人数监控；
    代码侧已按“unsupported model”忽略，数据清理需要单独执行（本机 DB 未改）。
21. 算法配置界面：`crowd_head` 在 DB 没有 `tb_algo_mode` 行，暂不显示卡片（aidetect 仍支持）；
    历史算法（person/reflectivejacket/...）只在被任务选中时用 DB 参数兜底渲染，未做
    与参考目录一致的滑杆；卡片描述单行省略，可悬停查看全文。
22. 前端构建注意：Windows 下 esbuild 清理 `%TEMP%` 可能被拦截，需把 `TMP/TEMP` 指到
    `web/.tmpbuild`；部署只替换 nginx 的 `dist`（旧目录自动备份 `dist.bak_*`），无需重启服务。

## 5 分钟跑起来

以下命令在 AI 盒子（`ssh linaro@10.10.206.68`）上执行：

```bash
cd /data/CT/project/ai/gh-aibox-src
source env/env.sh

# 编译服务（首次或改代码后）
cmake -S . -B build/aidetect -DCMAKE_BUILD_TYPE=Release
cmake --build build/aidetect -j8

# 启动（9000；JWT secret 从环境变量注入，不要写进仓库）
export AIDETECT_JWT_SECRET='<from team secret store>'
export AIDETECT_CONFIG_BASE='http://10.10.206.68'
export AIDETECT_REPORT_BASE='http://127.0.0.1'
./build/aidetect/aidetect

# 另开 shell 验证
curl -s -H "Authorization: Bearer <token>" http://127.0.0.1:9000/get_occupancy
```

Docker（推荐 Compose；v2.29.7 已安装）：

```bash
cd /data/CT/project/ai/gh-aibox-src
export AIDETECT_JWT_SECRET='<secret>'
docker compose -f docker/docker-compose.yml up -d
docker compose -f docker/docker-compose.yml ps
```

等价 `docker run`：

```bash
docker build -t aidetect:dev -f docker/Dockerfile .
docker run -d --name aidetect --privileged --network host \
  -e AIDETECT_JWT_SECRET='<secret>' \
  -v /data/CT/project/ai/gh-aibox-src/models:/models:ro \
  -v /data/CT/project/ai/gh-aibox-src/alarm_events/save:/data/CT/project/ai/inference/save \
  -v /data/CT/project/ai/gh-aibox-src/alarm_events/video_transtation:/data/CT/project/ai/inference/video_transtation \
  aidetect:dev
```

> `env/packages/`、`env/sdk/`、`env/src/`、`env/build/`、`build/`、`tests/**/models/`、`tests/**/bin/`、`tests/**/results/` 是生成物，不提交仓库。

## 文档地图

| 文件 | 何时读 |
|---|---|
| [docs/PROGRESS.md](docs/PROGRESS.md) | 接手时先读最后 3 条 |
| [docs/PREVIEW_PIPELINE.md](docs/PREVIEW_PIPELINE.md) | 生产预览方案逆向、我们的重构、10fps/1080p 规则 |
| [docs/assets/preview_verify.txt](docs/assets/preview_verify.txt) | 预览帧率/分辨率/重复帧实测数据 |
| [docs/ALARM_VIDEO.md](docs/ALARM_VIDEO.md) | 生产 libdump4 回溯方案、告警图/视频对齐、旧 ring 问题 |
| [docs/ISC_STREAM.md](docs/ISC_STREAM.md) | 生产 ISC RTMP 协议、我们的解析重构与网络结论 |
| [docs/ALGORITHM_PLUGINS.md](docs/ALGORITHM_PLUGINS.md) | 生产算法插件 ABI、五种算法模型/阈值与集成进度 |
| [docs/ALGORITHM_VALIDATION.md](docs/ALGORITHM_VALIDATION.md) | 五算法生产告警样本验证报告 |
| [docs/NETWORK_POLICY_68_25_46.md](docs/NETWORK_POLICY_68_25_46.md) | .68/.25/.46 三机网络策略差异 |
| [docs/PRODUCTION_ALARM_LOGIC.md](docs/PRODUCTION_ALARM_LOGIC.md) | 生产蓝框→红框告警逻辑与我们的实现 |
| [docs/PRODUCTION_PARITY.md](docs/PRODUCTION_PARITY.md) | 与生产插件/编解码/预览/告警机制对齐度 |
| [docs/PROD_STREAM_MODEL_SCHEDULER.md](docs/PROD_STREAM_MODEL_SCHEDULER.md) | 生产取流/任务启停/模型调度机制 |
| [docs/DEPLOY_25.md](docs/DEPLOY_25.md) | 206.25 覆盖部署记录 |
| [docs/assets/alarm_isc_verify.txt](docs/assets/alarm_isc_verify.txt) | 告警/ISC 对齐与网络实测数据 |
| [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) | 看当前代码目录、数据流、SDK 布局 |
| [docs/INTERFACES.md](docs/INTERFACES.md) | 对接前端/后端、改接口、查 token/WS/配置字段 |
| [docs/SERVICE_TASKS.md](docs/SERVICE_TASKS.md) | 理解旧线程/进程、拆新模块、查旧缺陷 |
| [docs/SOLUTION.md](docs/SOLUTION.md) | 目标架构、模型调度、合流、Docker |
| [docs/REQUIREMENTS.md](docs/REQUIREMENTS.md) | 判断"算不算做完"、看 FR/AC |
| [docs/CONVENTIONS.md](docs/CONVENTIONS.md) | 写代码前（命令、路径、端口、禁区） |
| [docs/DECISIONS.md](docs/DECISIONS.md) | 想"优化"现有设计前 |
| [docs/DOMAIN.md](docs/DOMAIN.md) | 业务术语 |
| [docs/ISC_PROXY.md](docs/ISC_PROXY.md) | ISC 网络代理与真实通道验证 |
| [docs/UI_ACCEPTANCE.md](docs/UI_ACCEPTANCE.md) | Web UI 截图与接口验收、告警图片修复 |
| [docs/NETWORK_REPORT_25_vs_68.md](docs/NETWORK_REPORT_25_vs_68.md) | .25/.68 ISC 网络差异与运维建议 |
| [docs/KNOWN-ISSUES.md](docs/KNOWN-ISSUES.md) | 已知缺陷/MVP 限制 |

## 事实

- 技术栈：C++17、g++ 9.4.0、CMake 3.16.3、Boost 1.71（Beast/Asio）、OpenSSL 1.1、nlohmann/json。
- SDK：libsophon 0.5.3、sophon-mw 0.15.0、sophon-sail 3.11.0，位于 `env/sdk/`。
- 运行环境：AI 盒子 Ubuntu 20.04 LTS aarch64，BM1684X SoC，8 核，6.1 GiB 内存。
- 模型：反光衣 YOLOv11 FP16；DamoYOLO FP16：`safetyhelmet`、`lifejacket`、`cigarette`、`person`、`reflectivejacket_sky`。注册表在 `src/model.hpp`，输入归一化/类别/目标/告警文案见 `docs/INTERFACES.md` §5.2。
- 主要代码：`src/common.hpp`、`src/model.hpp`、`src/isc.hpp`、`src/task.hpp`、`src/server.hpp`、`src/main.cpp`；`CMakeLists.txt`；`docker/`。
- 测试证据：`docs/assets/damo_*.jpg`、`service_aggregate.jpg`（36 路 3×3）、`alarm_video_frame.jpg`、`service_video.log`、`service_load.log`、`isc_mock.log`。
- 负责人 / 验收人：项目负责人。
