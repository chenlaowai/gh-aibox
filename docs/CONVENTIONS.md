<!-- pm:meta
iteration: 141
updated: 2026-12-31
commit: -
-->

# 规范与本项目个性化配置

> 这里只写**和默认习惯不一样**的地方。默认习惯通常是对的，AI 出错大多错在"这个项目的特殊约定"上。

## 源码与部署位置（2026-12-17 起）

- **最新完整源码**：本机工作区 `E:\cjs\CT\LM\Project\dsh_7\gh-aibox-dev`（git 仓库，`main`）；AI `src/`、前端 `web/`、后端 `api/`、`docs/`、`docker/` 都在这里，改完先提交到这里。
- **盒子部署/测试源码**：`/data/CT/project/ai/gh-aibox-src`（原 `gh-aibox-dev-src`、`gh-aibox-dev` 已删除）；该目录与工作区 `gh-aibox-dev` 的跟踪文件同步（源文件用 `git archive HEAD` 覆盖）；`env/sdk`、`build/`、`models/`、`alarm_events/` 是盒子本地生成/数据目录，不提交 git。25（dev/当前在用）与 68（2026-12-17 覆盖部署，任务暂不启动）都按这个布局。
- **老项目 `inference`**：`/data/CT/project/ai/inference` 是旧 Python 服务的目录（`ai_package`、`app.py`、`main.py`、`install_env.sh`、`log/`），
  **不参与新部署**，放回原位置；两盒均有（68 从 25 复制，无旧告警）。**告警媒体不在这里**。
- **模型与告警媒体**：模型在 `/data/CT/project/ai/gh-aibox-src/models`（容器内仍 `/models`）；告警图片/视频与临时片段在
  `/data/CT/project/ai/gh-aibox-src/alarm_events/{save,video_transtation}`（容器内仍 `/data/CT/project/ai/inference/save`、
  `video_transtation`；.NET 的 `/app/wwwroot` 挂载自 `alarm_events/save`）。v1.4.79 起 `ReportAlarmEvent` 的 `image`/`video`
  上报**相对 `DATA_ROOT`** 的路径，无视频用 `no-video.mp4` 标记；DB 里不再写绝对路径。
- **保留的数据目录**：25 的 `/data/CT/project/ai/test`（参考项目）、68 的 `/data/CT/project/ai/text_1`（1.5GB，非部署内容）；25 顶层旧散落文件（196 个、530MB）已删。68 处于网络准入受限网段（gcloud/ISC/外网流媒体被拒），需网络侧放通；详见 KNOWN-ISSUES KI-088。
- **部署脚本**：`.work/box_sync_src.ps1`（同步 `src/` 到盒子，默认 `RemoteDir=/data/CT/project/ai/gh-aibox-src`）、
  `.work/deploy_image.sh`（在盒子 `gh-aibox-src` 下构建并创建 aidetect 容器，挂载 `gh-aibox-src/models` 与 `gh-aibox-src/alarm_events`）、
  `.work/deploy_aibox_api.sh <IP>`（重建 .NET 容器，带 `AITask__BaseUrl` 覆盖与 1001→8080 端口）、
  `.work/deploy_fresh_aidetect.sh <IP> <tag>`（全新创建 aidetect）、`.work/recreate_aidetect.sh`（保留现有 env/镜像重挂载 aidetect）、
  `.work/deploy_web.sh`（替换 nginx dist）。
- **告警保留清理**：`/data/CT/project/ai/gh-aibox-src/tools/purge_orphan_media.py` + `aibox-media-retention.{service,timer}`（每日
  03:30，读 `RecordKeepAlarmInfo` 天数，清 `alarm_events/save` 孤儿文件、`alarm_events/video_transtation` 与
  `/data/CT/project/ai/inference/log` 的旧文件；25 与 68 均已安装）。.NET 的 `DeleteSystemAlarmEventAsync` 负责删 `tb_alarm` 行及
  其图片/视频（依赖相对路径与 `no-video.mp4` 标记，见 KI-087）。
- 宿主自启（2026-12-18 起）：`aidetect` 容器 `restart=always`；`aidetect_watchdog.timer` `OnBootSec=60s`（首探更快）；25 与 68 都已安装并启用 watchdog。整机重启后 aidetect 直接自启，不再等 watchdog；若容器仍 Exited，看 `/var/log/aidetect-watchdog.log` 与 `docker logs aidetect | grep -E 'resource:|recycle'`（dmabuf 回收/复位）。
- 告警片段（2026-12-19 v1.4.81 起）：包环时钟必须跟随真实到达时间（`AlarmRingRecorder::loop` 每包 slew，不得用首包 DTS 锚定后长期漂移）；片段从距 `alarm-pre` 最近的关键帧起播（距锚点 ≥1s），`post` 按 `pre_actual×post_/pre_` 缩放以保持回溯比例；环 keep=pre+post+6s；`AIDETECT_ALARM_BIAS_MS` 可正可负（默认 0）。代价：总时长随 GOP 变化，比例优先（KI-074/ADR-157）。
- aibox-api 容器（2026-12-25 起）：重建必须带 `--log-opt max-size=100m --log-opt max-file=3`；宿主装
  `aibox_api_watchdog.timer`（`tools/aibox_api_watchdog.{sh,service,timer}`，60s 探 `/api/User/UserInfo`，3 次失败自动 restart）。
  `tb_task.report_address`（任务配置“上报地址”）自 2026-12-29 起为**选填**：留空表示告警只记录/在告警预览展示，不外部上报；非空值必须是完整 http(s) URL（非法值会被 worker 判失败重试，KI-061/ADR-158）。`tb_alarm.report_address` 是创建时副本，worker 以任务当前地址为准；任务当前地址为空时会清空告警行旧地址并跳过（ADR-160）。
- 告警上报（2026-12-29 起）：任务配置 `report_address` 是**告警报文**地址；参数配置 `ServiceUpload`（全局字符串参数，可为空）是**告警视频**上传地址。参数页对该参数必须渲染字符串输入并可保存空值；后端 `UpdateParamConfigRequest.ParamValue` 不能有 `[Required]`（否则清空保存 400），Controller 对 `ServiceUpload` 做 http(s) 校验、其它参数保留必填。
- `tb_alarm.video_id` 保存 `UploadVideo` 返回的 `VideoId`；视频上传成功后立即持久化，告警上报失败重试时复用，不要每次重试重复上传视频。自 2026-12-29 迭代 136（v1.4.85）起，通道 `tb_channel.code` 语义为“相机编号”（等同生产 `MediaName` / 接收端 `tb_video_device.code`），`AlarmReportingWorker.ResolveMediaName` 直接使用 `channel.Code`，不再按地址推导；通道管理 UI 标签“相机编号”。一机多通道可共享相机编号（无唯一校验）。迁移工具 `tools/migrate_channel_camera_numbers.py`（默认 dry-run，`--apply` 才写库；ISC cameraIndexCode / gcloud code / RTSP `/live` 设备码，其它保留原 code）。详见 ADR-162/KI-096。
- 重建 `aibox-api` 镜像（2026-12-29 起）：必须以上一版 `aibox-api:latest` 为基底覆盖 `dotnet publish` 产物，并保留旧镜像里的 `appsettings.json`/`appsettings.Production.json`/`web.config`/`Docs`（旧镜像的 `appsettings.json` 含 `Data Source=./Docs/data.db` 等部署定制配置；直接 `COPY . /app/` 会把仓库里的 appsettings 覆盖过去，导致 `SQLite Error 14: unable to open database file`，见 KI-094）。重建前 `docker tag aibox-api:latest aibox-api:pre_...` 留回滚；重建容器仍必须带 `--log-opt max-size=100m --log-opt max-file=3`（KI-061）。
- aibox-api 配置加载顺序（2026-12-30 起）：`ProgramExtensions.AddProgramExtensions` 在 `WebApplication.CreateBuilder` 默认配置之后会加载 `appsettings.json` 及 Docker/Development JSON，必须在其后重新 `.AddEnvironmentVariables()`，确保部署脚本注入的 `AITask__BaseUrl=http://<盒子IP>:9000/` 等环境变量覆盖镜像内保留的旧 appsettings（旧文件可能写死 25）。启动日志会打印 `[startup] AITask:BaseUrl=...`；改动配置加载代码时不要移除最后的 `.AddEnvironmentVariables()`。
- 业务校验提示（2026-12-30 起）：控制器/服务用 `throw new ResultMessageException("给操作员看的原因")`；`HttpGlobalExceptionFilter` 原样返回该 message（HTTP 200 + code 500），不得再替换成通用文案。通道名称必须唯一（排除自身，提示带名称）；相机编号 code 允许一机多通道重复。前端统一由 axios 拦截器显示服务端 `message`，页面不得用固定“失败，请重试”覆盖；业务失败不要静默改名/换名重试；全局提示只对 1 秒内相同文案去重。
- Web 部署与 nginx（2026-12-31 起，迭代 141）：`tools/deploy_web.sh`（与 `.work/deploy_web.sh` 同内容）在替换 dist 前必须把当前 dist 及所有 `dist.bak_iter99_*` 的 `assets/` 用 `cp -an` 合并进 `dist.new/assets/`，保留历史 hashed 资源；否则已打开的旧页面/缓存旧 index 会请求旧 JS 得到 404，前端一直转圈。两盒 `/data/transtation/nginx/conf.d/default.conf` 的 `location /` 必须保持 `add_header Cache-Control "no-store, no-cache, must-revalidate";`（index 不缓存），`/assets/` 仍是 30 天 immutable；改配置后 `nginx -t` + `nginx -s reload`，旧配置备份 `default.conf.bak_staleasset_20261231`。两盒 `/etc/logrotate.d/aibox-nginx` 负责 `/data/transtation/nginx/log/*.log`（daily、rotate 7、compress、delaycompress、dateext、`su linaro linaro`、postrotate `docker exec nginx nginx -s reopen`），不要删除该配置。
## 技术栈与版本

- 语言 / 标准：官方 demo 与 sail 源码按 C++14；**新服务端代码用 C++17**，不要为了复用 demo 把新代码降回 C++14。
- 编译器：g++ 9.4.0（盒子自带 `/usr/bin/g++`）。
- 构建：CMake 3.16.3 + GNU Make 4.2.1。
- SDK：libsophon 0.5.3、sophon-mw 0.15.0、sophon-sail 3.11.0（源码编译）。
- 控制面依赖：Boost 1.71（Beast/Asio，系统已装）、OpenSSL 1.1（JWT HMAC）、`nlohmann/json`（单头文件）。
- 硬件：BM1684X SoC，aarch64，Ubuntu 20.04 LTS，8 核 / 6.1 GiB。
- 模型：反光衣 `yolov11s_fp16_1b_back_reflectivejacket_1.bmodel`，输入 640×640，2 类（穿反光衣 / 未穿反光衣），**输入 /255**；其余 5 个 Damo 模型 0-255。

## 环境搭建（步骤 1）

厂商包来自工作区 `reference/release/`，上传到盒子：

```
/data/CT/project/ai/gh-aibox-src/env/packages/
  libsophon_soc_0.5.3_aarch64.tar.gz
  sophon-mw-soc_0.15.0_aarch64.tar.gz
  sophon-sail_3.11.0.tar.gz
```

`bash env/setup_sdk.sh` 做四件事（可重复执行）：

1. 解压 libsophon 到 `env/sdk/libsophon_soc_0.5.3_aarch64/`。
2. 解压 mw 到 `env/sdk/sophon-mw-soc_0.15.0_aarch64/`。
3. 解压 sail 源码到 `env/src/sophon-sail/`。
4. 原生编译并安装 sail：

```bash
cmake -S env/src/sophon-sail -B env/build/sail \
  -DBUILD_TYPE=pcie -DBUILD_PYSAIL=OFF -DCMAKE_BUILD_TYPE=Release \
  -DINSTALL_PREFIX=$PWD/env/sdk \
  -DLIBSOPHON_BASIC_PATH=$PWD/env/sdk/libsophon_soc_0.5.3_aarch64/opt/sophon/libsophon-0.5.3 \
  -DFFMPEG_BASIC_PATH=$PWD/env/sdk/sophon-mw-soc_0.15.0_aarch64/opt/sophon/sophon-ffmpeg_0.15.0 \
  -DOPENCV_BASIC_PATH=$PWD/env/sdk/sophon-mw-soc_0.15.0_aarch64/opt/sophon/sophon-opencv_0.15.0 \
  -Dthe_libbmcv.so=$PWD/env/sdk/libsophon_soc_0.5.3_aarch64/opt/sophon/libsophon-0.5.3/lib/libbmcv.so
cmake --build env/build/sail -j8
cmake --install env/build/sail
```

安装结果：`env/sdk/sophon-sail/{include/sail, lib/libsail.so, lib/cmake}`。

安装后脚本会修正 `SAILConfig.cmake` 的一处上游 bug：`.in` 模板里的 `${SAIL_LIB_DIRS}` 被 `configure_file()` 提前展开成空，导致 `find_package(SAIL)` 找不到 `libsail.so`。修正后下游 CMake 可以这样用：

```cmake
list(APPEND CMAKE_PREFIX_PATH "$ENV{SAIL_DIR}")  # 或 -DSAIL_DIR=...
find_package(SAIL REQUIRED)
target_include_directories(app PRIVATE ${SAIL_INCLUDE_DIRS} ${LIBSOPHON_HOME}/include)
target_link_directories(app PRIVATE ${SAIL_LIB_DIRS} ${LIBSOPHON_HOME}/lib)
target_link_libraries(app PRIVATE ${SAIL_LIBRARY} bmcv bmrt bmlib)
```

> `find_package(SAIL)` 只提供 sail 自己的路径；libsophon 的 include/lib 和 bmcv/bmrt/bmlib 仍需显式加，否则 `sail/engine.h` 会找不到 `bmlib_runtime.h`。

> `-Dthe_libbmcv.so=...` 不是可选优化。上游 native 分支漏了 bmcv 链接，不传会出现 44 个未定义 bmcv 符号且 `libsail.so` 的 `NEEDED` 里没有 `libbmcv.so.0`（见 ADR-003）。

验证步骤 1：

```bash
source env/env.sh
bash env/test_sail.sh
# 期望：SAIL_OK graph=yolov11s / input images shape=1,3,640,640 / output ... shape=1,6,8400
```

## 命令

| 用途 | 命令（在盒子 `/data/CT/project/ai/gh-aibox-src` 下） |
|---|---|
| 首次安装 SDK | `bash env/setup_sdk.sh` |
| 加载环境 | `source env/env.sh` |
| sail 冒烟测试 | `bash env/test_sail.sh [bmodel]` |
| 编译官方 demo | `bash tests/yolov11_official_demo/build.sh` |
| 运行官方 demo | `bash tests/yolov11_official_demo/run.sh [图片目录或视频]` |
| 端到端验证 | `bash tests/yolov11_official_demo/verify.sh` |
| 编译 C++ 服务 | `cmake -S . -B build/aidetect -DCMAKE_BUILD_TYPE=Release && cmake --build build/aidetect -j8` |
| 运行 C++ 服务 | `source env/env.sh && ./build/aidetect/aidetect`（需 `AIDETECT_JWT_SECRET`） |
| 服务接口冒烟 | `curl -H "Authorization: Bearer <token>" http://127.0.0.1:9000/get_occupancy` |
| 构建 Docker 镜像 | `docker build -t aidetect:dev -f docker/Dockerfile .` |
| 运行 Docker | `docker run -d --name aidetect --privileged --network host -e AIDETECT_JWT_SECRET=... -v /data/CT/project/ai/gh-aibox-src/models:/models:ro ... aidetect:dev` |
| Compose 部署 | `export AIDETECT_JWT_SECRET=... && docker compose -f docker/docker-compose.yml up -d` |
| Compose 状态 | `docker compose -f docker/docker-compose.yml ps` |
| 36 路压测 | 本地 640×360 视频 + 36 个 taskId；`AIDETECT_PREVIEW_INTERVAL_MS=500 AIDETECT_MAX_INSTANCES=2` |
| ISC mock 验证 | 本地 HTTPS mock `127.0.0.1:8443`，校验 `x-ca-signature` 后返回 RTSP；见 `docs/assets/isc_mock.log` |
| 告警视频验证 | RTSP 触发后 `ffprobe` 检查 `save/<task>/<model>/video/*.mp4`，注意 H.264/H.265 |
| 新 FP16 权重归一化探测 | `python3 tests/yolov11_official_demo/probe_model.py --model <bmodel> --image <jpg> --norm 255` |
| 只检查结果 | `python3 tests/yolov11_official_demo/check_results.py` |
| 链接检查 | `readelf -d env/build/sail/lib/libsail.so \| grep NEEDED` |
| 项目记忆校验（工作站） | `pwsh -NoProfile -ExecutionPolicy Bypass -File <skill>/scripts/check-project-memory.ps1 -Target gh-aibox-dev -DocsRoot docs` |

## 环境变量与端口

| 变量 | 默认值 | 必填 | 说明 |
|---|---|---|---|
| `SOPHON_SDK_ROOT` | `env/sdk` | 是 | SDK 根目录，由 `env.sh` 导出 |
| `LIBSOPHON_HOME` | `$SOPHON_SDK_ROOT/libsophon_soc_0.5.3_aarch64/opt/sophon/libsophon-0.5.3` | 是 | libsophon 头/库/bin |
| `FFMPEG_HOME` | `$SOPHON_SDK_ROOT/.../sophon-ffmpeg_0.15.0` | 是 | mw ffmpeg |
| `OPENCV_HOME` | `$SOPHON_SDK_ROOT/.../sophon-opencv_0.15.0` | 是 | mw opencv |
| `SAIL_HOME` | `$SOPHON_SDK_ROOT/sophon-sail` | 是 | sail 库/头文件 |
| `SAIL_DIR` | `$SAIL_HOME/lib/cmake` | 是 | CMake 查找 sail 用 |
| `MODEL` | `/data/CT/project/ai/gh-aibox-src/models/BM1684X/yolov11s_fp16_1b_back_reflectivejacket_1.bmodel`（优先）；测试副本/旧 FP16 回退 | 否 | `run.sh` 可覆盖的模型路径 |

- 服务端口：AI 服务 HTTP/WS 都在 `9000`；合流 id `all_1..all_4`。
- 服务端实际环境变量：`AIDETECT_JWT_SECRET`（必填，HS256 secret）、`AIDETECT_CONFIG_BASE`（默认 `http://10.10.206.68`；旧 `.25` 当前从盒子不可达）、`AIDETECT_REPORT_BASE`（默认 `http://127.0.0.1`）、`AIDETECT_MODEL_ROOT`、`AIDETECT_DATA_ROOT`、`AIDETECT_TMP_ROOT`、`AIDETECT_PORT`（9000）、`AIDETECT_FONT`、`AIDETECT_CONFIG_FILE`（仅本地 mock）、`AIDETECT_MAX_INSTANCES`（默认 2）、`AIDETECT_MODEL_IDLE_SECONDS`（默认 120）、`AIDETECT_MAX_HIGHRES_TASKS`（默认 12）、`AIDETECT_PREVIEW_WIDTH/HEIGHT`（可选，默认按源 1080p 只缩不放）、`AIDETECT_TILE_WIDTH/HEIGHT`（默认 640×360）、`AIDETECT_PREVIEW_INTERVAL_MS`（默认 100，即 10fps 上限）、`AIDETECT_NO_PREVIEW`（关闭预览编码，压测用）、`AIDETECT_ALARM_RING`（1=multi 模式用时间戳包环，默认 0）、`AIDETECT_REC_RING_MB`（包环上限，默认 32 MB）、`AIDETECT_ISC_PROTOCOL`（强制 isc 协议，默认用 URL 的 protocol）、`AIDETECT_ISC_RTMP_PROXY`（rtmp host:port 转发）、`AIDETECT_ISC_ALLOW_DIRECT_RTMP`（允许直连 1935）、`AIDETECT_ALARM_BIAS_MS`（包环取窗相对告警时刻的偏移，网关模式默认 0）、`AIDETECT_DEBUG`（开启 `/debug/trigger_alarm`、`/debug/scheduler`）、`AIDETECT_NO_DUMP`/`AIDETECT_DISABLE_AGG`（仅测试）。
- 模型注册表：`src/model.hpp` 的 `make_model_specs()`；`reflectivejacket` 是 YOLOv11 FP16 `/255`，其余是 Damo FP16 0-255；救生衣路径 `_lifejacket_2`。新增模型必须同时补类别/目标/告警文案/归一化。
- 算法对齐口径（2026-12-01 起；2026-12-29 平台 v0.5.1 更新）：以 `test/aibox-model-web` 为唯一参考；`people/people_big/vest/helmet/helmet_v3` 都是 alpha `1/255`，`behavior` 1.0，`boat` 按宽度分支（2500~2999 用 1/255）。`head`/`head_count`（人数监控）已删除，禁止重新引入。反光衣（vest）固定**整人框**（不做顶部裁剪）：C++ `effective_attr_crop_ratio` 强制 `1.0`，忽略旧任务/DB 的 `crop_ratio`；旧安全帽（helmet）仍默认顶部 70% 并低于阈值再用整人框回退。平台旧 `config.json` 的 vest `crop_ratio` 也被 `normalize_config` 丢弃，属于同一口径。
- 宿主看门狗：`tools/aidetect_watchdog.sh` + `aidetect_watchdog.{service,timer}` 安装到 `/usr/local/bin` 与 `/etc/systemd/system`，每 60s 探 `127.0.0.1:9000/health`（401 也算活着）；连续 3 次失败 `docker restart`，仍失败 sync 后 `sysrq-b` 强制重启（D 状态进程只能这样清，见 ADR-102）。部署新版本用 `docker create` 新容器 + 改名旧容器（restart=no）+ sysrq 重启，旧容器保留回滚。
- 新增环境变量：`AIDETECT_PEOPLE_CONF`（覆盖 people 单阈值，调试用）、`AIDETECT_PEOPLE_DEEP_INTERVAL_MS` 仍存在但 deep 模式已改成每轮重跑（参考实现没有缓存）。
- 集团安全云平台（`src/gcloud.hpp`，通道地址 `gcloud://<视频code>`）：`AIDETECT_GCLOUD_HOST`（默认 `117.88.69.250:9193`）、
  `AIDETECT_GCLOUD_SCHEME`（默认 `http`，也支持 `https`）、`AIDETECT_GCLOUD_APPID`（默认 `844000673`）、
  `AIDETECT_GCLOUD_APPKEY`（默认内置）、`AIDETECT_GCLOUD_STREAM`（默认 0 主码流）、`AIDETECT_GCLOUD_PROTOCOL`
  （outProtocol，默认 3=rtsp）。接口：`GET /vic/cms/v1/camera/livestream?deviceNo=<code>&streamId=0&outProtocol=3`，
  签名 `Base64(HMAC-SHA256(APPKEY,"GET\n<path?query>\n<ts>\n<nonce>\n\n"))`，头 `X-VIC-APP-ID/TIMESTAMP/NONCE/SIGNATURE`。
  前端“探测协议”多一个 98=集团安全云平台（只填视频code；存 protocolType=0 + `gcloud://` 地址，同 MP4=99 的方式），
  通道管理列表/探测/任务都用 AI 的 `/channel/probe` → ffmpeg 验证。
- 实时预览菜单：`任务通道` 只显示 `Task/GetTaskPage` 里 `status==1` 的任务（10s 刷新）；合流通道固定显示。空合流组每秒
  重发 9×“任务未配置”网格（`Aggregator`）。`/task/list` 仍是实际运行态（12 个任务）的权威来源。
- 告警：`finalize_video` 有单所有权（`pending_mu_`/`finalizing`），别在解码线程再去收尾 ring 片段；上报 500 先查重
  （`QueryAlarmPage`）再重试；上报前 MP4 必须过 `mp4_playable` 校验。http client 现在支持 https（`HttpClient::get` 自动判断）。
- 前端算法配置：参数目录在 `web/src/constants/algoConfigCatalog.ts`，卡片组件
  `web/src/views/bi/task-management/AlgoConfigCards.vue`；新增/修改参数必须同步
  `test/aibox-model-web/algorithms.py` 的默认值/范围/步进，并在 aidetect 的
  `common.hpp parse_task_config` 里消费对应 code。2026-12-29 平台 v0.5.1 起反光衣不再有 `crop_ratio` 参数（C++ 固定整人框 1.0，旧 DB/任务值被忽略，前端目录已移除该参数）；旧安全帽仍保留 `crop_ratio`。
- 前端构建/部署：`cd web && TMP=%CD%\.tmpbuild TEMP=%CD%\.tmpbuild npm run build`
  （Windows 下 esbuild 清理系统 TEMP 可能被拦截），产物 `web/dist` 覆盖
  `.25:/data/transtation/nginx/project/aibox/dist`（先备份 `dist.bak_*`），刷新浏览器即生效，无需重启服务。
- 告警视频：只用 `decoder.dump`（H.264/H.265），调用后必须继续读 post 秒；路径字符串必须用成员保存（见 KNOWN-ISSUES TRAP-010/011）。
- 告警编码包环（2026-12-30 迭代 139 起）：正常网关启动、soft reconnect、帧看门狗恢复网关三条路径都必须确保 `AlarmRingRecorder` 运行。看门狗成功 `start_isc_gateway()`/`start_gateway()` 后置 `recorder_restart_pending_`，解码线程在首个恢复帧后、`process_frame` 前 `restart_recorder()`（`src/task.hpp`）。排查告警无视频先看 `alarm clip rc=... ring=on/off multi=... nodump=...`：ring=off 时 ISC 的 `dump_in_worker` 会二次打开一次性 previewURL，DESCRIBE 500 后写 `no-video.mp4`。另：`isc.hpp` previewURL 缓存 30 分钟，强杀/失效网关可能复用失效地址（KI-100）。
- 合流：`bmcv.imdecode/resize/image_copy_to/imencode`；copy 前必须把 tile 格式转成 canvas 格式（TRAP-009）。
- Compose：已安装 v2.29.7；`docker-compose.yml` 需要 `AIDETECT_JWT_SECRET` 环境变量。
- 认证约定：AI **只验证**入站 JWT；出站调后端用 `create_jwt("admin")` 自己签；不实现 `/get_token`、`/refresh_token`。
- `.env`：暂无；凭证不得写入仓库，运行时通过环境变量或外部配置注入。

## 代码规范

- 命名：C++ 文件/类型用 `snake_case` 或上游风格；新增服务端代码统一 `snake_case` 文件名、`CamelCase` 类型。
- 命名空间：新服务端代码放在 `aidetect::` 下；不同模块用 `aidetect::model`、`aidetect::task` 等子命名空间。
- 线程：一个 `sail::Engine` 只能在一个 `ModelInstance` 线程里串行 `process`；禁止多线程并发用同一个 Engine。
- 错误处理：C++ 异常只在模块边界抛出/捕获；接口层返回结构化错误，不把异常文本直接透给前端。
- 日志：禁止打印密码、token、视频 URL 中的凭证；模型路径、taskId、帧号可以打印。
- 注释：构建参数、非上游行为、硬件限制必须写注释；显而易见的代码不写废话注释。
- 编码：源码 UTF-8；官方 demo 的 `cv::putText` 只支持 ASCII，验证时用 `reflectivejacket_en.names`，生产服务需用 FreeType/BM CV 画中文。

## 测试策略

- 必须有测试：SDK 能加载模型（`test_sail.sh`）；官方 demo 能出检测框（`verify.sh`）；改动构建参数后重跑这两条。
- 新模型接入前必须跑 `probe_model.py` 对比 `--norm 1` 和 `--norm 255`；禁止凭印象选归一化。
- 必须人工看：`docs/assets/step2_yolov11_detection.jpg` 这类输出图，确认框落在人身上而不是背景。
- 暂不要求覆盖率；服务端代码开始后，至少给任务状态机、模型调度、告警判定加单测。
- 回归命令固定为 `bash tests/yolov11_official_demo/verify.sh`，输出必须包含 `PASS: demo produced detections`。
- 设计文档（`INTERFACES`/`SERVICE_TASKS`/`SOLUTION`）变更后，在 `PROGRESS` 写清验证方式（与源码/实测对齐）。

## 禁区 / 生成文件 / 密钥

- 不要手改：`env/sdk/`、`env/build/`、`env/src/`（`setup_sdk.sh` 生成）。
- 不要提交：`env/packages/*.tar.gz`、`env/sdk/**`、`tests/**/models/*.bmodel`、`tests/**/bin/**`、`tests/**/results/**`。
- 不要碰：`/opt/sophon`（原厂运行时，旧 Python 服务依赖）。
- 绝不提交/打印：盒子 SSH 密码、Web 账号密码、GitHub token、`AIDETECT_JWT_SECRET`/旧 `JWT_SECRET`。
- 不要把旧 Python 的 `ab=[1,1,...]`（0-255）照搬到 FP16 YOLO11；反光衣必须 `/255`。
- 不要重新引入“一任务一进程/一任务一模型”的旧结构（SOLUTION ADR-007/008）。
- 不要为了回放 MP4 改线上通道 `tb_channel.address` 再重启容器：会把 PID1
  变成 zombie 并残留 9000 端口（KNOWN-ISSUES KI-029）。要回放就建独立
  临时通道/任务，或直接用离线片段验证。

## 非典型做法及原因

- SDK 自包含在 `env/sdk/` 而不是装到 `/opt/sophon`：避免破坏原厂运行时，也方便后续打进 Docker（ADR-001）。
- 在盒子上原生编译 sail，而不是 x86 交叉编译：当前没有可用的 x86 Linux 交叉环境，盒子有 g++/cmake（ADR-002）。
- native 构建显式传 `-Dthe_libbmcv.so=...`：上游脚本漏链 bmcv（ADR-003）。
- 步骤 2 用 FP16 YOLOv11 而不是盒子上的 INT8 反光衣模型：INT8 分类输出全 0，FP16 同结构正常（ADR-004 / KI-001）。
- 官方 demo 源码不改，差异放 `build.sh`/`run.sh`：便于对照上游（ADR-005）。
- 项目记忆文档放 `docs/` 而不是 `docx/`：遵循"其他 md 放 docs"的要求（ADR-006）。
- 新服务单进程 + 共享模型调度，而不是一任务一进程：避免跨进程传图和重复加载（ADR-007）。
- 4 个解码/合流组 ×9 路，而不是全局 36 路一个池：与 4 路合流对齐，固定槽位（ADR-008/011）。
- 迭代 4 MVP 先用线程/连接同步 Beast（ADR-014），不是最终 async；36 路 WS 要换。
- 迭代 4 MVP 只做一个共享反光衣 `ModelService`（ADR-013），不是最终多实例调度。
- 迭代 4 镜像基于 `aibox-api:latest` + 拷贝 OpenSSL 1.1（ADR-015），不是理想 ubuntu 20.04 基础镜像。
- 反光衣先用 FP16、INT8 暂缓：INT8 分类列全 0（ADR-009 / KI-001）。
- 控制面用 Boost.Beast，不引入 Drogon/Crow：系统已有 Boost 1.71/OpenSSL，减少镜像依赖（ADR-010）。
