<!-- pm:meta
iteration: 141
updated: 2026-12-31
commit: -
-->

# 迭代台账

### 迭代 141 — 2026-12-31 — 25 前端页面一直转圈：Web 部署删掉旧 hashed 资源，旧 index 请求旧入口 JS 404（v1.4.90）

- **现象**：用户反馈 206.25 Web 前端页面一直转圈（“又卡死了吗”）。当时 25 上 Web `/` 200（0.008s）、API `UserInfo` 401（0.003s）、AI `/health` 401（0.0015s），三容器均 Up，不是 API HTTP 管道卡死；系统 load 13.36（8 核）。
- **根因（直接）**：25 nginx error.log 在 2026-12-31 17:34:41（UTC 09:34:41）记录 `10.10.206.44` 的请求 `GET /assets/index-B3emaOcl.js` → 404，referrer `http://10.10.206.25/login`、UA Edge/158（Windows）。旧备份 `dist.bak_iter99_20261230_112312/index.html` 的入口正是 `/assets/index-B3emaOcl.js`；当前 dist 入口为 `index-BWrNFPQA.js`。`deploy_web.sh` 之前用“整目录替换 + 删除旧 dist”，且 `/assets/` 设置为 `max-age=30d immutable`，浏览器保留旧 index/旧已打开页面继续请求旧 hashed chunk/入口 → 文件已被删除 404 → 前端启动脚本未执行，index 内 `.loader-wrapper` 一直转圈。12-16 同一客户端也出现过旧 chunk 404；68 在 12-30 05:50 也记录旧 `Index-B7ELeXO_.js` 404，属通用部署缺陷。
- **修复/加固（两盒）**：
  - 保留历史 hashed 资源：把各 `dist.bak_iter99_*/assets/*` 并回当前 `dist/assets`（25 增至 2001 文件/87M，68 657 文件/41M）；旧 `index-B3emaOcl.js`、`Index-B7ELeXO_.js` 由 404 变 200。更新部署脚本（新增仓库内 `tools/deploy_web.sh`，同步更新 `.work/deploy_web.sh`）以后每次 swap 前都把旧 dist/备份的 assets `cp -an` 合并进新 dist。
  - nginx index 缓存改 `Cache-Control: no-store, no-cache, must-revalidate`（原 `no-cache`）；两盒 `/data/transtation/nginx/conf.d/default.conf` 已备份为 `default.conf.bak_staleasset_20261231`，`nginx -t` + `nginx -s reload` 通过。
  - nginx 日志轮转：两盒新增 `/etc/logrotate.d/aibox-nginx`（daily, rotate 7, maxsize 200M, compress, delaycompress, dateext, `su linaro linaro`, postrotate `docker exec nginx nginx -s reopen`）；25 access.log 8.5G / 68 3.0G 已手动轮转为 `access.log-20261231`，新日志小文件正常写入。
- **验证**：
  - 25/68 `curl -sI /` 返回 `Cache-Control: no-store, no-cache, must-revalidate`；旧入口 JS 均 200；新日志无 404。
  - 25 Playwright 全新上下文：`/login`、`/bi/home`、`/bi/channel-management`、`/bi/task-management`、`/bi/alarm-preview` 均正常渲染，`spinners=0`、`pageerror=0`、无业务 404（`home_bg.mp4` 为浏览器预加载 abort，不影响页面）。用旧 index HTML 模拟缓存页面（测试参数 `--disable-web-security`，避免 Playwright 伪造文档触发 Chrome 私有网络策略）：旧入口 `index-B3emaOcl.js`、`Index-B7ELeXO_.js` 等旧 chunk 全部 200，登录页正常渲染。
  - 轮转后 25 Web 200/2ms、API 401/3.6ms，68 Web 200；logrotate 配置 debug 通过、force 返回 rc=0。
  - 本轮未改 API/AI/DB；AI 仍 `aidetect:v1.4.88`、API 仍 `aibox-api:bizmsg_20261230`。
- **旁路发现（非本次转圈直接原因，未处置）**：25 load ~13/8 核，主要是参考演示平台 `/data/CT/project/ai/test/aibox-model-web`（python3 app.py + 两个 ffmpeg 持续转码，合计占 >4 核）+ aidetect ~2.4 核；若不需要演示平台建议停掉，否则预览/检测可能变慢。aidetect 容器 restart=2（最近一次 12-31 12:48:26 clean exit=0、非 OOM），当前 21 任务 running，日志有若干上游 504/DESCRIBE 500 的网关重连。
- **回滚/注意**：nginx 配置备份 `default.conf.bak_staleasset_20261231`；`/tmp/deploy_web.sh` 已更新。历史 assets 会累积（25 87M），不要清理旧备份 assets，否则旧页面可能再次 404；如要回收空间只删除确认不再被引用的旧备份目录并保留最近版本。

### 迭代 140 — 2026-12-30 — 通道编辑重名只显示“服务器错误，请重试”：全局异常过滤器吞掉 ResultMessageException 业务提示（v1.4.89）

- **现象**：68 通道管理页（`/bi/channel-management`）编辑 `集团压测08`（id `3ff1a6b7-5e4a-4fc0-b3c6-ceb6867593ae`，相机编号 `11000000021322002940`，`gcloud://11000000021322002940`），把通道名称/监控描述改为库里已存在的 `四公司-三亚项目-施工现场入口`（id `6cb170ed-d98b-4158-8816-a28c5d08368b`，code `9ac09942c9e44dcdbf1ffa518c9d2a97`），点保存弹出“服务器错误，请重试。”。API 日志 `fail: HNKC.AIBox.Web.HttpGlobalExceptionFilter[0] {"Message":"通道名称已存在",... ChannelController.UpdateChannelAsync ... ChannelController.cs:line 130}`；DB 非删除通道无重名（唯一性校验已排除自身），拒绝是预期。
- **根因**：`HttpGlobalExceptionFilter` 对 `ResultMessageException` 固定返回 `Result.Fail("服务器错误,请重试.")`，把 `exception.Message` 丢掉，前端 axios 只弹这个 message。该过滤器影响所有抛 `ResultMessageException` 的业务校验（通道不存在/重名、任务编号重复、账号重复、参数配置 URL 校验、告警删除、文件上传限制等 15 个文件 60+ 处）。关联问题：`web/src/services/axios/handle.ts` 的 1 秒全局错误抑制（`isAuthErrorHandled`）会挡住任何不同文案的后续错误；通道页新增重名会静默改为 `${name}_2` 绕过后端 500；任务区域保存 catch 固定“保存失败，请重试”覆盖服务端原因。
- **修复**：
  - `api/src/BuildingBlocks/HNKC.AIBox.Web/Filters/HttpGlobalExceptionFilter.cs`：`ResultMessageException` 原样返回 `exception.Message` 作为 `Result.Fail(message)`（空才回退通用文案）；HTTP 仍 200 / code 500，既有客户端协议不变。
  - `api/src/Services/HNKC.AIBox.Admin.Api/Controllers/ChannelController.cs`：新增/编辑重名提示带名称：`通道名称【{name}】已存在，请更换后重试`（仍保留唯一性校验并排除自身；相机编号 code 仍允许一机多通道重复）。
  - `web/src/services/axios/handle.ts`：只对 1 秒内相同提示去重，不同错误不再被前一错误挡住。
  - `web/src/views/bi/channel-management/components/TableModal.vue`：移除新增重名静默改 `_2` 的规避逻辑，直接展示后端原因；详情加载增加请求序号，关闭/快速切换后过期响应不写入当前表单。
  - `web/src/views/bi/task-management/Config.vue`：任务区域保存失败不再用固定“保存失败，请重试”覆盖；API 错误由 axios 拦截器显示服务端 message，意外异常仍由 catch 兜底。
- **构建/部署**：API 新镜像 `aibox-api:bizmsg_20261230`（25 `ccd17f92969c`、68 `e96169db209a`；回滚标签 `aibox-api:pre_bizmsg_20261230`：25 `19a885c66cf4`、68 `f1d7053590d1`），`deploy_aibox_api.sh` 重建容器；启动日志 `[startup] AITask:BaseUrl=http://10.10.206.25:9000/` / `http://10.10.206.68:9000/`。Web 本地 `npm run build` 通过并部署两盒（备份 `dist.bak_iter99_20261230_112312`(25) / `112330`(68)）。未改 AI（保持 `aidetect:v1.4.88`）、数据库、任务和通道数据。
- **验证**：
  - 两盒 API 直连（1001）：PUT 重名 → HTTP 200 `{"code":500,"message":"通道名称【四公司-三亚项目-施工现场入口】已存在，请更换后重试",...}`；POST 新增重名 → `通道名称【集团压测08】已存在，请更换后重试`；PUT/GET 不存在通道 → `通道不存在`；缺必填字段仍 HTTP 400 `通道名称 是必填项`；同值保存 → 200 code 200。测试后无新通道、原通道数据未变。
  - 两盒 Playwright：编辑首行通道改名为已存在名称，toast 显示真实原因；新增重名保存 toast 显示原因且未生成 `集团压测08_2`；不改内容保存提示“编辑成功”并关闭抽屉；原通道不变。截图 `.work/ui_bizmsg_edit.png`。
  - `vue-tsc --noEmit` 有 135 条既有错误（均在未改的 settings 等页面），本次修改的 5 个文件 0 错误；两盒 API 401、Web 200、AI 容器 Up。
- **回滚/注意**：回滚 API 可用 `aibox-api:pre_bizmsg_20261230`，Web 用上述 dist 备份；业务校验异常继续使用 HTTP 200 + code 500（既有协议），真实原因在 `message`；日志仍以 error 记录异常全文。

### 迭代 139 — 2026-12-30 — 时钟看门狗恢复网关漏启 AlarmRingRecorder → 南航任务告警视频 no-video.mp4（v1.4.88）

- **现象**：68 上 `南航1期2地块-出入口(西)1-球机`（task `5eeb4ffa-72e7-4975-9ccc-2d8850171e8f`，channel `0f4d0f9a-6c94-4c77-bfbf-c08f523f7f27`）已有信号和告警（09:29:38 vest/helmet_v3、09:39:48 vest），但告警预览没有视频；`tb_alarm.video_path=no-video.mp4`、`video_id=null`，图片与告警上报本身正常。
- **根因**：该任务 09:02 启动后 ISC 长时间 500，网关直到 09:18:26 才由帧看门狗线程拉起（`frame watchdog: gateway started to unblock decoder`）。正常 `run_single` 分支在网关成功后才调用 `start_recorder()`，看门狗路径绕过了它，`recorder_` 从未创建。09:29:38 告警日志 `alarm clip rc=5 ring=off multi=0 nodump=1` → `alarm video failed rc=5`；只能走 `dump_in_worker` 重新打开一次性 ISC openUrl（`/tmp/aidetect-dump.log`：`rtsp://10.10.69.250:554/openUrl/E9rEL3W` DESCRIBE 500）→ 写 `no-video.mp4`。同一时间窗另有 `集团压测任务_10` 08:36 告警 `ring=off rc=134`（源本身 504 离线），同类“看门狗恢复/源异常后未启动 ring”现象。
- **修复（`src/task.hpp`）**：看门狗成功拉起网关后置原子标记 `recorder_restart_pending_`；解码线程在 `decoder_->read` 成功返回后、`finalize_video/process_frame` 之前消费该标记并 `restart_recorder()`。这样看门狗恢复（以及端口变化）后会重建本地 MPEG-TS 编码包环；正常网关路径的 `start_recorder()` 与现有 soft reconnect 的 `restart_recorder()` 不变。
- **构建/部署**：两盒 `cmake --build build/aidetect` 成功并 `docker build -t aidetect:v1.4.88`：25 `d76903ad782a`（2.06GB）、68 `1c33aee64080`（2.28GB）；用 `switch_aidetect.sh v1.4.88` 切换并保留旧容器 `aidetect_prev`（v1.4.86，25 `9c7a8a36a847`/68 `5aba41d10836`）。AI 以外组件、Web、API、数据库配置未改。
- **验证**：
  - 68 目标任务在 AI 重启后 10:01:43 恢复：`gateway pid=161 udp 22012/22013`、`alarm packet ring started pre=5 post=5 keep=16s ring_mb=16`、`decoder opened shape=1,3,960,1280`，持续 `base run spec=people frame=1280x960`。
  - 修复后新告警：10:03:53 vest `462e4d8b-3ed5-4441-a25f-a86d1c9ce76e` → `5eeb4ffa-.../vest/video/20261230_100353.mp4`（1,897,701B，H.264 1280×960，13.36s）；10:04:00 helmet_v3 `c380e959-30cf-43f7-b368-20d3efd5b888` → `.../helmet_v3/video/20261230_100400.mp4`（1,469,858B，H.264 1280×960，10.16s）。两告警日志均 `alarm clip rc=0 ring=on`，ffprobe 校验通过。
  - 25 切换后 `task reconcile: started=21 failed=0`；68 重启后持续出帧。旧 09:29:38（2 条）与 09:39:48 的 3 条 no-video 告警为历史事件，已无法回填。
  - 受控验证时杀掉目标 ffmpeg 网关后，ISC `previewURL` 30 分钟缓存仍复用失效 openUrl（DESCRIBE 500）；重启 AI 清本地缓存后 ISC 会话释放返回新地址 `openUrl/J5bTJde`，10:01:43 恢复。该缓存问题登记 KI-100，本次未改 `IscResolver`。
- **回滚/注意**：两盒 `aidetect_prev`（v1.4.86）与对应镜像保留；回滚旧录像逻辑可切换回 v1.4.86。看门狗每次成功拉起网关都会请求解码线程重建 ring（首个恢复帧之前完成），该场景的前一条历史告警仍无视频。

### 迭代 138 — 2026-12-30 — 68 启动任务报“更新任务状态失败”：API 配置加载顺序让 AITask__BaseUrl 被 appsettings 覆盖指向 25 AI（v1.4.87）

- **现象**：206.68 启动 `南航1期2地块-出入口(西)1-球机`（task id `5eeb4ffa-72e7-4975-9ccc-2d8850171e8f`，channel `0f4d0f9a-6c94-4c77-bfbf-c08f523f7f27`，ISC cameraIndexCode `de76ccee1f8649b09891c9810c536313`，08:49 新建）连续 3 次报“更新任务状态失败”；`tb_task_logs` 记录 `请求失败: {"msg":"拉取任务配置失败: backend code 500","status":"error"}`（08:50:14 / 08:50:53 / 08:51:09）。
- **根因**：68 API 容器 env 为 `AITask__BaseUrl=http://10.10.206.68:9000/`，但镜像/部署保留的 `/app/appsettings.json` 与 `appsettings.Production.json` 均写 `AITask:BaseUrl=http://10.10.206.25:9000/`。`ProgramExtensions.AddProgramExtensions` 在 `WebApplication.CreateBuilder` 已加载环境变量之后又 `AddJsonFile("appsettings.json")` 等，JSON provider 最后生效，覆盖了环境变量，实际请求 `POST http://10.10.206.25:9000/task/start`。25 AI 的 `AIDETECT_CONFIG_BASE=http://10.10.206.25`，按 taskId 回 25 API 拉 `api/AI/TaskAlgoConfigDetail`，该新任务只存在于 68，25 API 抛“任务不存在”并返回 code 500；25 AI 转成“拉取任务配置失败: backend code 500”。前端 `updateTaskStatus` catch 只显示固定“更新任务状态失败”，未透出服务端详情。
- **修复**：
  - `api/src/Services/HNKC.AIBox.Admin.Api/ProgramExtensions.cs`：在 AddJsonFile 之后重新 `.AddEnvironmentVariables()`，保证 `AITask__BaseUrl` 等每盒环境变量最高优先级；启动打印 `[startup] AITask:BaseUrl=...`。
  - `web/src/views/bi/task-management/Index.vue`：启停失败分支优先读取 `error.data.message`（兼容 HTTP 错误的 `error.message`），显示真实服务端原因；catch 同样带详情。
  - 未改 AI 镜像（保持 `aidetect:v1.4.86`）、数据库或任务配置。
- **构建/部署**：
  - 25 上用 .NET SDK 容器发布，按旧镜像配置保留方式构建 `aibox-api:taskstartfix_20261230`（25 `19a885c66cf4`）；把 publish 包传到 68 构建同版本镜像（68 `f1d7053590d1`）。
  - 两盒先 `docker tag aibox-api:latest aibox-api:pre_taskstartfix_20261230`（回滚 v7：25 `d1eb158f8f88` / 68 `a495a8b04cdd`），新镜像 tag latest 后执行 `deploy_aibox_api.sh <IP>`（保留 log-opt 与挂载，注入 `AITask__BaseUrl=http://<IP>:9000/`）；Web 重新构建部署两盒（备份 `dist.bak_iter99_20261230_085642`(25) / `085643`(68)）。
- **验证**：
  - API 启动日志：25 `[startup] AITask:BaseUrl=http://10.10.206.25:9000/`；68 `[startup] AITask:BaseUrl=http://10.10.206.68:9000/`；两盒 API 401、Web 200、AI 401 正常。
  - 68 实测：`PATCH /api/Task/UpdateTaskStatus/5eeb4ffa-.../1` 返回 `{"code":200,"message":"调用成功","data":null,"isSuccess":true}`；API 日志 `POST http://10.10.206.68:9000/task/start` + `启动任务成功：调用的地址为：http://10.10.206.68:9000/task/start`；68 AI 日志 `5eeb4ffa... task started group=0 slot=6`，DB `status=1`，`tb_task_logs` 新增“启动成功”（08:58:34）。随后 `.../2` 返回 200，API `POST http://10.10.206.68:9000/task/stop`、日志 `task stopped`，DB 恢复 `status=2`，`tb_task_logs` 新增“停止成功”（08:59:01）。
  - 最终任务状态：25 保持 `1:21 / 2:61`；68 测试前已有部分任务被停止，最终 `1:6 / 2:77`，目标任务 `status=2`（恢复停止）；AI/API/Web 容器均正常。
  - 额外发现：启动成功后 68 AI 日志对该任务持续报 `gateway exited before video: [rtsp @ ...] method DESCRIBE failed: 500 Internal Server Error`，ISC 返回的 `rtsp://10.10.69.250:554/openUrl/rwaU3yo`（cameraIndexCode `de76ccee...`、streamType=0）rtmp/rtsp 候选均失败；这是上游/摄像头取流问题，与本次 API 路由修复无关，见 KI-098。
- **注意**：`appsettings.json`/Production 中 `AITask:BaseUrl` 仍为 25（部署镜像保留的旧配置），但 env 现在最后加载、实际以各盒 IP 为准；不要移除 `.AddEnvironmentVariables()`。两盒 `pre_taskstartfix_20261230` 镜像可回滚。

### 迭代 137 — 2026-12-29 — 反光衣算法对齐演示平台 v0.5.1：去掉顶部裁剪比例，改为整人框（v1.4.86）

- **需求/参考**：用户指出 206.25 上 `test/aibox-model-web` 刚更新为“反光衣裁剪区域去掉计算比例、改为整人”。平台 README 迭代 30 / v0.5.1（2026-12-29；`algorithms.py`/`detector.py` 23:03 更新）记录：生产 `libEdgeSystem.so` `PeopleAttributeMethod::boxesCropPolicy`（0x17f97d0）位 4（抽烟打电话）才做整宽+上半 50%，位 5（反光衣）走 0x17f98c0 直接拷贝源框 `cv::Rect` → 整人框进 224×224；`detector._run_vest` 固定 `crop_ratio=1.0`，`algorithms.py` 的 `vest` 去掉 `crop_ratio` 参数（旧 `config.json` 字段被 `normalize_config` 丢弃）。
- **代码**：
  - `src/task.hpp`：新增 `effective_attr_crop_ratio(spec_name, configured)`；`vest` 恒返回 `1.0f`（不读取 `rt->config.crop_ratio`），旧 `helmet` 保持默认 `0.70f` + 低于阈值整人框回退，其它 AttrClassifier 仍 `0.50f` 默认。构造时日志改为打印有效裁剪：`vest crop=1.000000(whole-person)`；`helmet`/`helmet_v3` 等仍打印有效值。
  - `src/model.hpp` / `src/common.hpp`：更新 vest 整人框注释与 `crop_ratio` 字段说明（仅 helmet 使用，vest 忽略）。
  - `src/server.hpp`：算法目录 vest 本来就没有 `crop_ratio`；补充整人框注释与 `attr_thresh` 说明。
  - `web/src/constants/algoConfigCatalog.ts`：vest note/desc 改为整人框；移除 `crop_ratio` 参数（`AlgoConfigCards.collect()` 只按目录参数生成 valueConfig，新保存任务不再带该 code）。
  - 未改 `.NET API`、AI 模型权重、告警上报与通道数据；未删除历史 DB 行：两盒 `tb_algo_config` 中 vest 的 `crop_ratio=0.5` 行（id `20a17df5-2685-41d0-ae62-a64a82a286b1`）保留，旧 `tb_task_algo.value_config` 中含 `crop_ratio` 的记录（两盒各 28 条，含旧 helmet）保留；vest 运行时忽略，等价于平台 `normalize_config` 丢弃旧 config 字段。
- **构建/部署**：
  - 两盒增量编译 C++ 成功；`docker build -t aidetect:v1.4.86` 成功：25 `9c7a8a36a847`（1.98GB）、68 `5aba41d10836`（2.2GB）。
  - Web 本地 `npm run build` 成功，部署两盒（备份 `/data/transtation/nginx/project/aibox/dist.bak_iter99_20261229_233801`(25)/`233827`(68)）。
  - 切换脚本 `/tmp/switch_aidetect.sh v1.4.86`：保留旧容器为 `aidetect_prev`（v1.4.81，restart=no）并复制 24 项 env 与 3 个 bind mount；新容器 `aidetect` restart=unless-stopped、同 `--network host --privileged --security-opt label=disable`。旧容器 stop（`-t 15`）25/68 均 `OLD_STOP_RC=0`（Exited 137），无需整机重启；`NEW_STARTED running aidetect:v1.4.86`。
- **验证**：
  - 两盒启动日志含 `helmet_v3 crop=0.000000 expand=1.140000 | vest crop=1.000000(whole-person) expand=0.000000`；`task reconcile: started=21 failed=0`(25)/`started=18 failed=0`(68)；AI health 401 ~0.001s、API 401、Web 200；`aidetect` 容器 Up。
  - 任务状态保持：25 `status=1:21 / status=2:61`、68 `status=1:18 / status=2:64`，`测试_1` status=1。
  - Playwright 两盒“其他配置-阈值配置”：6 张算法卡；反光衣卡片参数仅 `helmet_3cls_no_vest_threshold / nms_thresh / exceed_num / helmet_3cls_no_vest_sec / helmet_3cls_no_vest_alarm_sec`（无 `crop_ratio`），描述“对整人框分类，未穿的人框会变红报警”；页面整体的“裁剪比例”属于旧安全帽卡片；无 pageerror/4xx。截图 `docs/assets/vest_whole_person_threshold_{25,68}_20261229.png`。
  - 二进制/镜像字符串包含 `whole-person`（`grep -a` 验证）；构建日志 `Built target aidetect`。
- **回滚/注意**：`aidetect_prev` 容器与 `aidetect:v1.4.81` 镜像保留；回滚需停/删新容器并重新 create/start 旧镜像（env/mounts 已在旧容器）。旧 `tb_algo_config.crop_ratio` 行仍会由 API 返回，但 UI 不展示、C++ vest 忽略；旧 helmet 的 `crop_ratio` 参数与行为不变。

### 迭代 136 — 2026-12-29 — 通道“监控编码”改为生产同逻辑“相机编号”（tb_channel.code=MediaName/设备码），前端 UI、后端数据与上报 worker 同步（v1.4.85）

- **需求/分析**：接收端要求 `media.mediaName` 等于 `tb_video_device.code`；生产盒子 UI“相机编号”绑定 `MediaName`。我方原 UI“监控编码”= `tb_channel.code` 为内部编号（如 25K `e14c65w1c6we5c1xwe6cweec`、测试_1 `sdvfsffvs5c4s65c1s6c1`），与生产相机编号（25K `f72a1af7a1b843bda1435f7f5611e80f`、测试_1 `11000000021322002057`）不同；旧 worker 只能按地址推导设备码。用户要求把通道“监控编码”统一为生产逻辑的相机编号，并同步 UI/数据/上报逻辑。
- **数据迁移**：新增 `tools/migrate_channel_camera_numbers.py`（默认 dry-run，`--apply` 写库）：ISC 取 `cameraIndexCode`、`gcloud://<code>` 取 code、RTSP `/live/<≥16位纯数字设备码>_<纯数字流号>` 取设备码，其它保留原 code。备份 `data.db.bak_cameranumber_20261229_25/68` 后两盒各迁移 84 个通道中 29 个（保留 55；其中 25 个无平台码的 RTSP/本地 MP4 保留原 code），再次 dry-run `changes=0`，无空 code。迁移后 3 组“一机多通道”共享相机编号：`f89293207bb348ea9a1af4cc5f82d3bb`（四公司-三亚项目-钢筋加工区 / 测试视频_3）、`11000000021322002057`（测试视频_1 / 集团压测18）、`11000000021322001763`（测试视频_2 / 集团压测04）；DB 无唯一索引。
- **代码**：`AlarmReportingWorker.ResolveMediaName` 直接返回 `channel.Code.Trim()`（相机编号），不再按地址推导；相机编号为空时失败文案为“通道相机编号为空，无法确定 Media.MediaName”。`ChannelController` 移除 `Code` 唯一性校验（保留通道名称唯一校验），允许一机多通道共享相机编号。`Tb_Channel` 与 Channel/Alarm DTO 注释、必填文案改为“相机编号”；Web 通道管理列表列标题、新增/编辑抽屉 label/placeholder/校验文案改“相机编号”，typings 注释同步。AI C++ 不使用 `tb_channel.code`，镜像无需重建（仍 v1.4.81）。
- **部署**：API v7 两盒：`aibox-api:alarmreport7_20261229`（25 `d1eb158f8f88`、68 `a495a8b04cdd`），`latest` 已指向 v7；回滚 tag `aibox-api:pre_cameranumber_20261229`（v6，25 `af5bc0913541`/68 `a66b7b772be3`）。Web 构建并部署两盒（dist 备份 `dist.bak_iter99_20261229_182035`(25)/`182036`(68)）。
- **验证**：
  - 两盒 Playwright：通道管理表头 `通道名称/相机编号/视频地址/通道状态/操作`；新增抽屉有“相机编号”label、placeholder `请输入相机编号`；无“监控编码”；无 pageerror/4xx。截图 `docs/assets/alarmreport_camera_number_{list,modal}_{25,68}_20261229.png`。
  - 两盒 DB：`empty codes 0`、3 组重复如预期；25K=`f72a1af7a1b843bda1435f7f5611e80f`，14K=`1aae7f6a656c40618042f51d1c26dac9`，测试_1=`11000000021322002057`；迁移脚本 dry-run `channels=84 changes=0 kept=84`。
  - 25 mock（临时将 ServiceUpload 与 25K task report_address 指向 `10.10.206.25:18080`，delay=5）：两条 25K 告警（Smoking 无视频、PeopleGather 有视频）视频上传成功 `videoId=MOCK-VIDEO-56A917B4FB32`、告警上报成功 `report_status=1`；mock 捕获告警报文 `Media.MediaName=f72a1af7a1b843bda1435f7f5611e80f`（=25K 相机编号）、`MediaDesc=交建公司-淮河航道提升项目-25K`、`VideoFile=MOCK-VIDEO-56A917B4FB32`（有视频）/空（无视频）、`ImageDataLabeled` 长度 144396/138616；视频上传 multipart 字段齐全。验证后已清理 25 mock 配置（ServiceUpload 置空、delay=120、任务/告警地址清空、两条测试告警恢复 pending）并停掉 18080 监听；API 401 正常。
  - 68 用户配置未动：`ServiceUpload=http://111.228.37.81/scps-project-worker/api/AiBox/UploadVideo`，测试_1 `report_address=...UploadVideoWarningData`；测试_1 历史有地址告警均 `report_status=1`（最近 17:35:31）。v7 部署后暂无新的 测试_1 告警（同日其他任务为空地址，按设计不上报）；相同镜像逻辑由 25 mock 验证覆盖。
- **源码同步**：两盒 `/data/CT/project/ai/gh-aibox-src` 以变更文件包同步至 v1.4.85 提交（changed-files tar；MD5 校验通过）。源码同步不影响运行容器。

### 迭代 135 — 2026-12-29 — 测试_1 告警上报 500 根因：RTSP 本地转流 mediaName 误用内部 channel.code；按 /live/<设备码>_<流号> 取设备码修复（v1.4.84）

- **现象**：68 上用户设置 ServiceUpload 与 测试_1 上报地址后，最新告警 `67ebd5f5-e55d-427c-a844-5480b6c49ee0`（15:09:44，人员聚集）显示上传失败：`report_status=2`，但 `video_id=ff21cfa2-8158-477c-a6b2-cacf924fccbb` 已写入；日志 `video uploaded successfully`，随后 `report failed: 告警上报失败 code=500 desc=.`。
- **根因**：视频上传成功，失败在第二步 `UploadVideoWarningData`。测试_1 通道地址是本地转流 `rtsp://10.10.206.107:8554/live/11000000021322002057_0`，`tb_channel.code` 为内部测试码 `sdvfsffvs5c4s65c1s6c1`；平台设备码是路径中的 `11000000021322002057`（68 上同设备码还有 `gcloud://11000000021322002057` 通道“集团压测18”）。旧 `ResolveMediaName` 对 RTSP 回退 channel.code，接收端按 mediaName 查不到设备返回 500。
- **修复**（`AlarmReportingWorker.ResolveMediaName`）：在 `cameraIndexCode`、`gcloud://` 之后增加 RTSP 本地转流规则：路径含 `/live/<设备码>_<流号>` 且设备码为 ≥16 位纯数字、流号为纯数字时取设备码；其它仍回退 `tb_channel.code`。同时覆盖测试_2（`/live/11000000021322001763_0`）。
- **部署**：API v6 两盒：`aibox-api:alarmreport6_20261229`（25 `af5bc0913541`、68 `a66b7b772be3`），`latest` 已指向 v6；回滚 tag `aibox-api:pre_testmedia_20261229`（v5，25 `bd476ed12707`/68 `33967bc66ab8`）；未改 AI 镜像（v1.4.81）与 Web。68 用户配置保持不变：ServiceUpload=`...UploadVideo`，测试_1 report_address=`...UploadVideoWarningData`。
- **验证**：
  - 部署 v6 后同一告警自动重试成功（约 15:21:49）；随后手动重置为 pending 再次成功：15:22:00 `report_status=1`、video_id 复用 `ff21cfa2...`，日志 `reported successfully. task=测试_1 type=PeopleGather videoId=ff21cfa2...`。
  - 修复后新告警也正常：15:33:10 告警 `9944cffb-e868-4ebc-843c-bedc619dc687` 日志 `video uploaded successfully videoId=4feb8adb-e6e1-4ed2-9c3a-c392cce2a0f0` → `reported successfully ... type=PeopleGather`，`report_status=1`。
  - 两盒 API 401 探测约 0.0025s，无 worker/DB 错误。
- **注意**：同一旧告警在“自动重试成功 + 手动重置再次成功”下可能被接收端按 5 分钟同设备+同类型合并事件；测试_1/测试_2 后续新告警会按新规则成功上报。68 真值地址仍处于启用状态（用户设置，未清理）。

### 迭代 134 — 2026-12-29 — 任务上报地址改为选填：留空只记录告警不上报；清空任务地址后旧待上报告警不再外发

- **需求**：任务配置“上报地址”改为非必填；不填时告警只记录在告警预览，不进行外部上报。
- **前端**（`web/src/views/bi/task-management/AddOrEdit.vue`）：移除 `reportAddress` 的 `required` 规则；保留非空 http(s) URL 与 255 字符校验；占位提示改为“选填：请输入上报地址URL，留空仅记录告警不上报”。重构建 web 并部署两盒（dist 备份 `dist.bak_iter99_20261229_145326/145327`）。
- **后端**（`AlarmReportingWorker`）：保留按告警行 `report_address` 非空筛选，但实际上报地址改用任务当前 `report_address`；当任务当前 `report_address` 为空时，跳过该告警、保持其原状态，并清空告警行遗留的 `report_address`，避免任务清空地址后历史待上报告警继续外发。重新构建部署 API：最终 latest（v5）25=`bd476ed12707`、68=`33967bc66ab8`；回滚 tag `aibox-api:pre_optionalreport_20261229`（v4，25 `31b4e47d6ccb`/68 `511a1961de0f`）；保留 `aibox-api:pre_alarmreport_20261229`。
- **验证**：
  - UI Playwright（25/68）：上报地址 label 无必填星号；清空并 blur 后 `.n-form-item-feedback` 为空（无“请输入上报地址URL”错误）；填 `abc` blur 显示“请输入以 http:// 或 https:// 开头的有效URL”；无 pageerror/4xx。截图 `docs/assets/alarmreport_reportaddress_optional_25_20261229.png` / `_68_...png`。
  - Worker 空地址保护（25，mock）：任务 25K 的 `report_address` 保持为空，仅把告警 `82d2976d-7919-40c0-bc94-222f3ff29281` 的 `report_address` 设为 mock URL；运行后日志 `skipped: task report address is empty; stale alarm report address cleared.`，`mock_requests.jsonl`=0 行，告警行 `report_address` 变为空、`report_status` 保持 0、`video_id` 为空。
  - 正常流程回归（25，v5 mock）：任务+告警地址+ServiceUpload 指向 mock 时，无视频告警 `2cf9449e-...` 跳过视频上传并以 `VideoFile=""` 上报（Smoking，`ImageDataLabeled` 138616B），有视频告警 `9d76e8a2-...` 上传 multipart（7 字段+文件）返回 `MOCK-VIDEO-E5F9DB70C830` 并以该 ID 上报（PeopleGather，`ImageDataLabeled` 144396B）；随后清理 mock 配置、恢复告警 pending、停止 mock。
  - 最终两盒：`ServiceUpload=''`、`AlarmReportDelaySeconds=120`、`tb_task/tb_alarm.report_address` 全空、告警行仅 1 条成功记录带 `video_id`、API 401 探测约 0.003s、无 worker/DB 错误。
- **边界**：上报地址为空的任务告警仍正常入库/告警预览（状态保持待上传等原值）；清空地址后旧待上报告警不再外发；之后重新填地址只影响后续新告警（被清空的旧告警行不会回填地址）。未改 C++ AI，`aidetect` 仍 v1.4.81。

### 迭代 133 — 2026-12-29 — 生产兼容告警上报（全局 ServiceUpload 视频上传 + 任务上报地址生产 JSON）+ rea 7.2.0 + 参数页字符串编辑；25/68 真值验证后清空

- **rea 更新**：`.toolchains/rea` 的 `rea-agents` 从 6.8.0 升到 npm 最新 **7.2.0**（`node .../rea.mjs --version` 输出 7.2.0；npm cache 保留在工作区）。7.2.0 在 Windows 仍无可用 Ghidra provider（`GHIDRA_INSTALL_DIR` 未设）；生产反编译继续用工作区内 Ghidra 12.1.4 headless，对只读副本 `.work/libEdgeSystem_prod.so` 操作，未连接/改动生产。
- **生产反编译结论**（`AlarmUploader::onHandle/append`、`UploadJob::run`、`DefaultReporter::ReportAlarm`、`AlarmBean::toJson/toMap`、`HttpPostFormData`、`HttpPostJsonData`）：
  - `UploadJob::run` 先按告警取视频文件；视频存在且录制开启时先上传视频，multipart 字段 `TaskSession/BoardId/BoardIp/GBTaskChnId/SipBTaskChnId/UniqueId/GBDeviceId` + 文件；响应必须能解析 JSON 且 `VideoId` 非空，否则失败（“响应解析失败”/“未设置 VideoId”）。视频成功后才会向任务上报地址上报 JSON。
  - `DefaultReporter::ReportAlarm` POST JSON 到任务上报地址；`AlarmBean::toJson` 字段与生产告警 raw 一致；上报前把本地标注图/原图转 Base64 加入 `ImageDataLabeled`/`ImageData`（音频可选 `AudioData`）。成功条件为 HTTP 200 且响应 JSON 的 `Result.Code == 0`（文档约定：非 JSON 的 HTTP 200 也算成功）。
  - 接收端接口文档要求 `media.mediaName=设备码(tb_video_device.code)`、`result.type=ai_type`、`videoFile=UploadVideo 返回的 videoId`、`imageDataLabeled=标注图 JPEG Base64`、`localLabeledPath` 唯一且带 .jpg 后缀。生产已见类型码：NoHelmet/NoVest/Smoking/Calling/Playing/PeopleGather/BoatNoLifeJacket/NoSuit。
- **实现（.NET API）**：
  - `AlarmReportingWorker` 重写：每轮按 `AlarmReportDelaySeconds`/`AlarmReportRetryIntervalSeconds` 取最多 10 条；先 `POST ServiceUpload` 上传视频（multipart）解析 `Result.Code`+`VideoId`，再向 `alarm.report_address` POST 生产格式 JSON（`ImageDataLabeled` 标注图 Base64、`VideoFile=videoId`、`Media.MediaName`、`Summary/Result.Type/Result.Description`、`Time/TimeStamp/UniqueId` 等）；HTTP 200 + code 0 判成功；失败写回 `report_status=Failed`、`modified=now` 等重试；日志带 AlarmId/VideoId；非法 URL 直接标记失败，不再反复 POST。
  - `tb_alarm` 新增 `video_id`（Entity + 启动 `EnsureAlarmReportSchema` 幂等加列、并幂等插入 `ServiceUpload` 参数行）；视频上传成功后持久化 VideoId，告警上报失败重试时复用，避免重复上传视频。
  - 全局参数 `ServiceUpload`（默认空）；参数配置页支持字符串参数编辑（n-input + 保存）；任务配置上报地址增加 http(s) URL 校验；`UpdateParamConfigRequest` 去掉 `[Required]`，Controller 对 `ServiceUpload` 允许空并校验 http(s)，其它参数保留必填。
  - 媒体名解析：ISC 地址取 `cameraIndexCode`、`gcloud://<code>` 取 code、其它回退 `tb_channel.code`；告警类型按中文类别关键字映射生产码（“抽烟/打电话”组合按 Smoking）。
  - 无视频标记：当前 DB 中 25/68 分别有 449/106 条 `video_path='no-video.mp4'`（AI 对无法录制视频的告警写入的不存在文件标记）；worker 已识别该标记并按“无视频”处理（跳过 `ServiceUpload`，`VideoFile` 为空），避免被当成缺失视频而无限重试。
- **部署**：
  - 两盒先备份 DB：`/home/linaro/data.db.bak_alarmreport_20261229_{25,68}`；迁移加 `video_id`、插入 `ServiceUpload`、清空非法 report_address（25 task 2/alarm 31；68 task 2/alarm 30），integrity_check=ok。
  - API 在 25 用 `mcr.microsoft.com/dotnet/sdk:8.0` 容器 `dotnet publish`（私有 NuGet `rep.ccgdc.com` 可达），镜像以旧 `aibox-api:latest` 为基底只覆盖发布产物，并保留旧镜像的部署定制 `appsettings.json`/`appsettings.Production.json`/`web.config`/`Docs`。旧镜像保留 tag `aibox-api:pre_alarmreport_20261229`；最终 latest（第 4 版，含 no-video 处理）：25=`31b4e47d6ccb`、68=`511a1961de0f`。**坑**：首次发布会用 publish 里的 appsettings.json 覆盖旧镜像定制配置（DB 路径 `./Docs/data.db`），导致 SQLite “unable to open database file”；已据旧镜像配置重建修复（见 KI-094）。
  - Web 重新 build + 部署两盒（旧 dist 备份 `dist.bak_iter99_20261229_141043/141045`），参数页/任务页生效。
- **验证**：
  - 真实端点（测试后已清空）：25 告警 `e9446ac5-ac96-4d8d-9cc0-0f256528f4bf`（25K，未穿反光衣）→ 日志 `video uploaded successfully. videoId=86ee7471-f74c-448c-b89c-4fb019484f57`、`reported successfully ... type=NoVest videoId=86ee7471...`；68 告警 `c42eabfa-5190-4247-8497-64c442fa211f`（福建公司-龙港项目-预制场，未穿反光衣）→ `videoId=06e1e66d-3cd5-4b37-a005-9ecaf320a0e0`、`reported successfully ... type=NoVest`。两盒随后执行 `alarm_upload_test.py cleanup`：`ServiceUpload=''`、`AlarmReportDelaySeconds=120`、`tb_task/tb_alarm.report_address` 无 `http://111.228.37.81` 残留、后续日志无上传；`verify_final_state.py` 确认每盒仅保留 1 条成功测试行（report_status=1）且 video_id 已写入，其余 report_address 为空。
  - API 健康：25/68 `curl http://127.0.0.1:1001/api/User/UserInfo` 401 且 0.005~0.043s；新容器启动日志含 `AlarmReportingWorker starting.`，无 `EnsureAlarmReportSchema failed`/`Error processing alarms`/SQLite 错误。
  - 最终版 mock 回归（25，本地 mock 接收端，不触达生产/接收端真值）：无视频告警 `2cf9449e-f2f4-4aa0-bad8-0451bf976fe4`（25K 抽烟/打电话）→ 未调用视频上传，告警 JSON `VideoFile=""`、`Result.Type=Smoking`、`ImageDataLabeled=138616B`；有视频告警 `9d76e8a2-b01a-4760-95ea-40b36421c2a7`（25K 人员聚集）→ 上传 multipart（含 TaskSession/BoardId/BoardIp/GBTaskChnId/SipBTaskChnId/UniqueId/GBDeviceId + 文件）返回 `MOCK-VIDEO-E8C5FFF32733`，告警 JSON `VideoFile=`该 ID、`Result.Type=PeopleGather`、`ImageDataLabeled=144396B`；随后 mock 配置清理并停止（18080 不再监听），两条测试告警恢复 pending，两盒 ServiceUpload/任务/告警报文地址仍为空。
  - UI（Playwright 实际页面，25/68）：参数页出现“文件服务器 HTTP 地址 / ServiceUpload”字符串输入+保存；填 `abc` 被前端拦截且无 UpdateParamConfig 请求；合法 URL 保存 HTTP 200；清空保存 HTTP 200（修复前 400）；任务编辑页填 `abc` 显示“请输入以 http:// 或 https:// 开头的有效URL”。截图 `.work/ui_alarmreport_param_25.png`、`.work/ui_alarmreport_task_25.png`（及 68 版本，另复制到 `docs/assets/`）。
- **边界/注意**：本次未改 C++ AI，`aidetect` 仍为 `v1.4.81`，仅 .NET API/Web 与文档；report_address 为空的旧 pending 告警不处理；RTSP 等非 ISC/gcloud 通道的 mediaName 回退 `tb_channel.code`，接收端设备表不匹配时会失败重试；未映射的中文类别同样失败重试（需补映射）；真值已清空，正式启用需在任务配置填真实上报地址、参数配置填文件服务器 HTTP 地址。

### 迭代 132 — 2026-12-25 — 25 任务管理页一直转圈：aibox-api 进程在但 HTTP 全卡死；清理无效 report_address + 日志轮转 + API watchdog（并补记 12-19 68 ffmpeg 权限修复）

- **现象**：25 的 `/bi/task-management` 一直转圈、刷新无效（13:32 用户报障）。排查：nginx `/` 200；AI `/health` 401、`/task/list` 200
  （21 任务/20 ok 1 connecting）；`aibox-api` 容器 Up 2 天、端口 1001 在听（TCP 能连），但**所有 HTTP 请求 0 响应**：
  `http://127.0.0.1:1001/health`、`/swagger/index.html`、`/api/User/UserInfo`、经 nginx 的 `/aibox/api/...` **全部 000/超时**；
  CPU 约 0.01%（采样时一个 core 曾 116%）、内存 439MB、进程 32 线程 sleeping；DB `tb_task`/`tb_alarm` 可读写（ms 级），
  `BEGIN IMMEDIATE` 成功；磁盘 overlay 30% / data 43%。→ 不是网络/磁盘/DB/OOM；是 `.NET` aibox-api 整个 HTTP 管道卡死。
- **并发发现（长时风险，KI-061 复发）**：40 个任务 `report_address='1'`（非绝对 URL），25 有 3341 条、68 有 1062 条告警带着该地址；
  `AlarmReportingWorker` 每轮 10 条、5s 间隔，`HttpClient.PostAsync("1")` 持续 `InvalidOperationException`：
  日志约 540~600 行/分钟（~2 条告警/s），25 容器日志 **1.1GB / 605 万行**、68 **409MB**，且 **无 log rotation**
  （现行容器 12-17 由 `deploy_aibox_api.sh` 重建时没带 `--log-opt`，回退了 12-03 的修复）。未取到 .NET 线程堆栈，
  无法 100% 确认死锁触发点；但无限报错刷日志是明确的运行风险，已处理。
- **处置**：
  1. `docker restart aibox-api` 后 HTTP 立刻恢复（`/aibox/api/User/UserInfo` 经 nginx 401，`Task/GetTaskPage` 200，0.03s）。
  2. 两盒一致处理：停 API → 一致性备份 DB（`/home/linaro/data.db.bak_20261225_aiboxapi`，25=10MB、68=3MB）→
     清空所有非 http(s) 的 `report_address`（`tb_task` 40/盒；`tb_alarm` 25=3341、68=1062）→ 用带
     `--log-opt max-size=100m --log-opt max-file=3` 的 `deploy_aibox_api.sh` 重建容器。
  3. 新增 `tools/aibox_api_watchdog.{sh,service,timer}`：每 60s 探 `http://127.0.0.1:1001/api/User/UserInfo`（任何 HTTP 码算活），
     连续 3 次 `000` → `docker restart -t 10 aibox-api`；状态 `/var/lib/aibox-api-watchdog`、日志
     `/var/log/aibox-api-watchdog.log`；25、68 均已安装并 enable --now（`active`，fails=0）。
- **验证**：25/68 API 探测 401 均 **0.003~0.004s**；worker 错误最近 5m=**0**；25 容器日志 4.1K、68 1.9K；
  `log={"Type":"json-file","Config":{"max-file":"3","max-size":"100m"}}`；25 `Task/GetTaskPage` 200、
  `/aibox/api/Task/GetTaskPage` 0.025s；Playwright 打开 `http://10.10.206.25/bi/task-management`：任务列表正常渲染
  （标题/新增按钮/行数据），API 200（UserInfo 用 mock 注入），无 pageerror/4xx（截图 `.work/ui_taskmgmt25_afterfix.png`）；
  25 AI 仍 21 运行/20 ok。
- **副作用/注意**：40 个任务的告警上报地址被清空（原值 "1" 本来永远失败）；若确需平台告警上报，要在任务里填完整
  http(s) URL 并确认可达；清空前已备份 DB。`deploy_aibox_api.sh` 日志轮转已补回；提醒：新建/重建容器必须带 `--log-opt`（KI-061）。
- **补记 2026-12-19 68 问题**：68 `env/sdk` 当时 **0 个可执行文件**（`ffmpeg/ffprobe` 664，829 个应 exec 文件），
  导致 AI `/channel/probe` 全部 `timeout: failed to run command 'ffmpeg': Permission denied`（前端显示成
  `timeout: failed …` 像超时）、任务网关 `gateway exited before video`。按 25 的 829 个可执行文件清单+3 个 model_tool 补 `+x`
  （68 现 832 exec、`*/bin/*` 无 x 文件=0），重建 `aidetect:v1.4.81` 后 `/channel/probe` 同网段 RTSP=1920×1080、
  摄像头=2560×1440、ISC=1280×720、gcloud=1920×1080 全 ok；`测试_1` ok、`测试_2` 源 404（25 亦同）。
### 迭代 131 — 2026-12-19 — 告警视频前后时间不按“回溯比例”：包环时钟快了 2~4s + 关键帧对齐让 pre 偏大（v1.4.81）

- **问题**：所有告警视频里告警前内容占比明显大于告警后。典型：
  - 2026-12-18 16:55:40（集团压测任务_19，vest）：视频 8.84s，OSD 16:55:31→16:55:40，告警图 OSD 16:55:39 在片段末尾
    （约 8s 前置 / 0.8s 后置），配置 10s/回溯 0.5 应为 5+5。
  - 2026-12-19 10:42:35（安全帽检测，2560×1440，H.264，源 GOP≈4s）：视频 8.52s，告警图在片段约 6.2s 处；
    `packet ring clip frames=214 duration_ms=8520`，环窗口日志 newest_ms=10:42:39.985 但实际写日志时间仅 10:42:37。
- **根因 1：包环时钟比真实墙钟快 2~4s**。`AlarmRingRecorder::loop()` 用“第一条包 DTS 锚定 now”算 `wall_ms`：
  `wall0_ms_ = now`（此时 `avformat_find_stream_info` 已探测/缓冲了数秒，随后这些包被连续快速读出，按 DTS 递增各得 +40ms），
  环时间因此整体超前真实到达时间 2~4s；之后只有 >60s 的回退钳制，没有重新对齐。`request_clip` 等的是**环时间**里的
  `alarm+post`，于是真实只过了 0~2s 就判定 post 完成；写出的真实窗口整体前移：告警前多、告警后少。
  证据：修复前多次 `ring window ... newest_ms` 比日志时间大 2~4s（如 10:42:37 写、newest=10:42:39.985）；
  16:55:40 告警后 1s 就 `alarm clip rc=0`（应等 5s post）。
- **根因 2：关键帧对齐与环内 pre 保留量不足**。片段必须从关键帧起播；旧逻辑取“≤alarm-pre 的最后一个关键帧”，
  取窗被前扩一个 GOP，post 固定不变 → pre>post；且环 keep 仅 pre+post+2（写片段时只多留 2s），GOP>2s 时环里
  找不到更早的关键帧，fallback 反而从“目标起点之后”的关键帧起播（片段变短、窗口继续偏移），安全帽检测那路实测
  GOP≈4s、8.52s 片段就是这种。
- **修复（v1.4.81，`alarm_recorder.hpp` / `task.hpp`）**：
  1. 环时钟实时对齐：每包 `skew=now-wall_ms`，按 ≤60ms/包 slew `wall0_ms_` 并同步移动环内时间戳（不跳变，保 DTS 间距）。
  2. `choose_clip_start()`：取**最接近**目标 pre 起点（alarm-pre）的关键帧（且距 alarm 锚点 ≥1s 防止裁掉告警帧；
     无则回退到锚点前最后一个关键帧/起点后首个关键帧），替代“最后一个 ≤start 关键帧”。
  3. `clip_end_for()`：按 `post_actual = pre_actual × post_/pre_` 计算结束点，等待环到达该点后再写；因此关键帧对齐
     改变 pre 时，告警图仍落在配置的回溯比例上（pre:post=配置值）；冷启动/短环按可用 pre 等比缩短，不再把图推到末尾。
  4. 环 keep：预录裕量 `margin=post+6`（keep=pre+post+6=16s），容纳关键帧对齐与按比例加长的 post。
  5. `AIDETECT_ALARM_BIAS_MS` 允许负数（正=窗口前移，补偿解码延迟；默认 0）；`deadline` 放宽到 3×窗口+15s。
- **验证（25，v1.4.81 后新告警）**：
  - 环时钟：`ring_newest_ahead` 由 +2~+4s 降到 **+0.3~+0.9s**。
  - 比例（日志 first_pre / post）：11:01:49 vest `4.70/4.70s`（总 9.41s）；11:03:01 vest `6.79/6.79`（13.57s）；
    11:03:50 helmet_v3 `3.42/3.42`（6.83s）；11:03:57 boat `6.78/6.78`（13.57s）——pre 与 post 完全按 0.5 比例。
  - 抽帧 OSD：11:01:49 片段 9.4s，起始 OSD 11:01:44 / 告警图 OSD 11:01:48 / 末尾约 11:01:53（≈50/50）；
    11:02:54 安全帽片段 13.56s，起始 OSD 11:02:03 / 图 OSD 11:02:09 / 末尾约 11:02:16（≈6s/7s）。
  - 告警上报正常（`alarm reported ... video=yes`），无 clip 失败；11:03:50 的 6.83s 片段按配置<80% 打了 WARN（见下）。
- **代价/边界**：流拷贝必须从关键帧起播，**总时长无法同时保持恰好 10s 且比例精确**；现在优先保证比例（以 alarm 锚点
  为中心 pre:post 精确），片段总时长随 GOP 变化：上述 4s-GOP 源在 10s/0.5 配置下实测 6.8~13.6s（取最接近的关键帧，
  偏差已是最小）。剩余误差只有解码/推理排队延迟（实测图内容比锚点早约 0.3~0.7s）；需要更紧可设
  `AIDETECT_ALARM_BIAS_MS`（正数）标定，或对首 GOP 重编码/MP4 编辑列表做精确裁切（未做）。
- 部署：25、68 均升级 `aidetect:v1.4.81`；68 任务仍全部停止；镜像/Docker 其它组件未变。
### 迭代 130 — 2026-12-18 — 分析“集团压测任务_19 16:55:40 告警时人只出现约 2 秒”：告警目标 TTL 未清理导致 keep=5s 被绕过（v1.4.80）

- **现象**：2026-12-18 16:55:40 `集团压测任务_19`（`746042ba-0d0a-43b2-bd33-c61a8a7506fe`，gcloud
  `11000000021322002998`）告警类别 `未穿反光衣`（vest 模型），视频里人（黄色安全帽、荧光背心）只出现约 2 秒就告警。
- **任务配置**：vest `helmet_3cls_no_vest_sec=5`（持续确认 5s）、`exceed_num=1`、`helmet_3cls_no_vest_alarm_sec=600`；
  任务 `cooldownTime=3`（分钟）、`videoDuration=10`、录制回溯比例 0.5（预期 5s+5s）。
- **取证**：
  - 告警图 OSD 时间 16:55:39、DB/日志告警时间 16:55:40；视频 8.84s（日志 `packet ring clip frames=222 duration_ms=8839`），
    起始 OSD 16:55:31。按 5fps 抽帧/裁剪看，人（黄帽+荧光背心）约 **16:55:37.4** 从画面下边缘进入，**约 2 秒后**（16:55:39）就是告警图；
    告警时刻图片在视频末尾（≈第 8.4s），说明这段片段约 7.4s 是什么都没有的前导（片段取窗/后段问题另见下方）。
  - AI 日志：此前 vest 告警在 16:32:21（16:32:01、16:32:21、16:33:43 有 vest 检出）；**16:33:43 到 16:55:40 之间没有任何 vest 检出**；
    16:55:40 `base people deep=1 boxes=1 best=0.816406`（人第一次被基座检测到）→ 同一秒 `model=vest detections=1
    box=1035,580,1179,719` → `alarm gate open model=vest gap_ms=600000` → `ALARM`，**没有 5s 持续确认**。
- **根因（AI `update_alarm` 目标状态过期 bug）**：`update_alarm()` 在 `dets.empty()` 时**提前 return**，而 target 的 TTL 清理在函数末尾；
  且 helmet_v3/boat 等分支只在 `attrs` 非空时才调用 `update_alarm`。导致无检出期间 `rt.targets` 里的 confirmed/pending 目标**永不老化**：
  1) 16:32/16:33 的 confirmed 目标（last_seen 16:33:43，rect 1121,602,1208,719）一直留在内存；16:55:40 新检出
     （1035,580,1179,719，IoU≈0.29 > 匹配阈值 0.12）命中旧 confirmed 目标，走 `else if (st.confirmed && alarm_due)`（上次告警
     16:32:21 + 600s 已到）→ **立即**出告警，绕过 5s keep；
  2) pending 目标同理：如 16:32:01 一次短暂检出 + 16:32:21 再出现（间隔 20s > 设计 plain TTL 11s）也能累计 first_seen 触发告警。
- **修复（v1.4.80）**：`src/task.hpp` 新增 `prune_alarm_targets()`（confirmed TTL 2s，pending TTL = max(3s, keep+grace+1s)），
  在 `update_alarm()` 过滤 ROI 后、`dets.empty()` 提前 return 之前先清理；并在每帧 crop 算法之前对所有非 base 模型调用一次
  （覆盖只在有检出时才调 `update_alarm` 的分支）。过期目标不再参与匹配，重新出现必须按 keep 从头计时。
- **验证**：25 重建 `aidetect:v1.4.80` 并切换，`reconcile: started=21`；当前 21 任务运行（15 ok / 6 connecting，connecting 为
  gcloud 设备离线/504 等既有源问题），新告警仍正常入库（相对路径、无 ArgumentOutOfRange）。68 同步部署 v1.4.80（任务仍全部
  status=2 不启动）。后续同源再次告警时可看日志是否满足 ≥5s 持续确认（不再复现 16:55:40 的“刚出现就告警”）。
- **附带观察（未改，另行确认）**：
  1) 这段告警视频只有 8.84s（配置 10s、回溯 0.5 应约 5s+5s），实际为约 7.4s 前导 + 人出现后约 1.5s 就结束，告警图在片段末尾；
     这是既有“片段取窗/后段”问题（README 下一步有记录），会让观感更像“人一出现就告警”，与 keep 被绕过的 bug 是两件事。
  2) 从抽帧看此人像是穿着荧光/反光背心且只露出画面上边缘以下的上半身（检测框 1035,580,1179,719 紧贴画面下边缘），模型判
     “未穿反光衣”本身也可能是误判（基座 people 置信度仅 0.816，刚过 0.8 阈值），建议另做该场景精度复核。
### 迭代 129 — 2026-12-18 — 25 实时预览转圈事件：dmabuf 回收→退出卡 D 状态→watchdog 强制重启→重启后 aidetect 未自启（已恢复+加固）

- **现象（11:16 用户反馈）**：25 实时预览一直转圈。排查：主机 uptime 2min（**11:15 整机重启**）；`aidetect` 容器
  `Exited(255)`（started 12-17 22:21 → finished 11:15:29），9000 未监听；`aibox-api`（1001）与 `nginx` 正常。即预览转圈期间
  （约 11:08~11:18）AI 服务不在，不是预览页面卡死。
- **事件链**：
  1. AI 进程（12-17 22:21 起长跑）dmabuf 持续偏高：10:28 `dmabuf=1350 (soft 1000, recycle 1350, hard 1500)`；10:29~11:04
     多次 `above recycle threshold 1350 but viewers are active; waiting for idle`；11:08 `dmabuf=1413`。
  2. 11:08:18 无观看者 → 保护机制 `recycling process`；退出时线程卡在 VPU/JPU 驱动（dockerd 11:11:14
     `failed to exit within 10 seconds of SIGKILL`；内核 `can't get lock, core:2` 重复），`docker restart` 挂住。
  3. 宿主 `aidetect_watchdog`：11:08:44/11:09:54/11:11:04 连续 3 次 `/health` 失败 → `docker restart` 120s 超时（rc=124）
     → 11:15:04 判定驱动锁只能整机清，`sync; sysrq-b` 强制重启（11:15:20 开机）。
  4. 重启后 `aidetect` 为 Exited(255)：`restart=unless-stopped` 未自启；watchdog 的 `OnBootSec=3min` 使首次探活在
     11:18:13，随后 `docker restart` 拉起容器，11:18:19 `/health` 恢复（401），11:18:42 `reconcile: started=21`。
- **恢复与验证**：当前 21 任务运行（18 ok / 3 connecting：`1f02f862`、`4d914713` gcloud 设备离线、`925ece7c` 源 404 等既有源问题）；
  Playwright 打开实时预览：1 个 WS，9 秒收到 29.6MB 帧，3 张图片加载 + 1920×1080 canvas，无 4xx/PAGEERROR（截图
  `.work/ui_preview25_after_recovery.png`）；浏览器若仍转圈刷新一下即可。
- **加固（两盒）**：`docker update --restart=always aidetect`（重启后容器直接自启，不再等 watchdog；25/68 已生效）；
  `aidetect_watchdog.timer` `OnBootSec=3min→60s`（25 已改、仓库 tools 同步；**68 原先没有 watchdog，已安装
  `/usr/local/bin/aidetect_watchdog.sh` + `aidetect_watchdog.{service,timer}` 并启用**）。未改 AI 代码/镜像（仍 v1.4.79）。
- **遗留/风险**：根因仍是 KI-059（重连风暴/解码器重建时 dmabuf 增长，到 1350 空闲回收）与 KI-060（线程 D 状态退出卡死只能
  整机重启），本次是保护机制按设计触发；若再次发生，可考虑夜间低峰定时重启 AI（需评估任务中断）或继续定位解码器 dmabuf 泄漏。
  25 当前任务 18/21 ok，3 个 connecting 为既有源问题（gcloud 设备离线/测试源 404）。
### 迭代 128 — 2026-12-17 — 目录纠正：inference 老项目回原位置，告警媒体独立到 gh-aibox-src/alarm_events（两盒）

- **背景**：需求方指出 `inference` 是老项目（旧 Python 服务）目录，应留在 `/data/CT/project/ai/inference`；告警事件（图片/视频）
  另放到 `gh-aibox-src` 下新目录，名称由我们定。
- **变更**：
  - 25：把 `gh-aibox-src/inference` 里的老项目文件（`ai_package`、`app.py`、`install_env.sh`、`log`、`main.py`）移回
    `/data/CT/project/ai/inference`；`save`（16GB）与 `video_transtation`（454MB）移到
    `/data/CT/project/ai/gh-aibox-src/alarm_events/`；删除 `gh-aibox-src/inference`。
  - 68：新建 `/data/CT/project/ai/gh-aibox-src/alarm_events/{save,video_transtation}`（空，无告警）；从 25 复制老项目文件到
    `/data/CT/project/ai/inference`；删除 `gh-aibox-src/inference`。
  - 挂载/脚本：`aidetect` 与 `aibox-api` 的宿主机源改到 `gh-aibox-src/alarm_events/save`（容器内仍是
    `/data/CT/project/ai/inference/save` 与 `/app/wwwroot`）；`docker/docker-compose.yml`、`.work/deploy_image.sh`、
    `.work/deploy_aibox_api.sh`、`.work/deploy_fresh_aidetect.sh`、新增 `.work/recreate_aidetect.sh`（保留现有 env/镜像重建）；
    `tools/purge_orphan_media.py` 默认 save/tmp 改到 `alarm_events`，log 默认 `/data/CT/project/ai/inference/log`；
    `.dockerignore`/`.gitignore` 增加 `alarm_events/`（及 `inference/`）。
  - 未改：AI/后端代码与镜像仍 v1.4.79（无逻辑变化）；DB 相对路径、前端 `/aibox/...` 不变。
- **验证**：两盒容器按新挂载重建；25 `task reconcile started=21`、AI=DB 21、最新告警文件在 `alarm_events/save/...` 且
  `/aibox/<img|video>` 200、.NET 无 `ArgumentOutOfRangeException`；68 仍 AI running 0、配置表与 25 一致（除 status）、
  `/aibox/api/Device/GetOccupancy` 正常、web 200；目录：25 = `gh-aibox-src` + `inference` + `test`，68 = `gh-aibox-src` +
  `inference` + `text_1`；purge 工具 dry-run 指向新目录正常；retention timer 两盒仍 active。
### 迭代 127 — 2026-12-17 — 告警保存天数修复（相对路径+无视频标记）+ inference 迁入 gh-aibox-src + 整套覆盖部署到 10.10.206.68（v1.4.79）

- **需求**：① 删除 25 盒子 `/data/CT/project/ai` 遗留散落文件；② 核查“参数配置-告警记录保存天数”是否生效并修复，顺带核查“默认1000条”；
  ③ 告警图片/视频的 inference 目录迁入 `/data/CT/project/ai/gh-aibox-src`；④ 将整套项目部署到 10.10.206.68 的
  `/data/CT/project/ai/gh-aibox-src`（所有通道/任务配置迁移、不迁告警事件；清空 68 原项目与 Docker、删 68 的 `gh-aibox-dev`）。
- **25 散落文件**：`/data/CT/project/ai` 顶层 196 个旧文件（`aidetect_*` 测试二进制、`gh-aibox-v1.0.0.tar.gz`、
  `backup_src_before_v1.0.0_*.tgz`、旧日志/txt，约 530MB）已删除；现仅 `gh-aibox-src/` 与 `test/`。
- **告警保存天数核查与修复（v1.4.79）**：
  - 数据库侧**原本生效**：`AlarmService.AddAIAlarmEventAsync` 每次入库后调 `DeleteSystemAlarmEventAsync`，按
    `tb_param_config.RecordKeepAlarmInfo`（当前 30）删除 `alarm_time < now-N天` 的 `tb_alarm` 行。实测修复前
    `min(alarm_time)=2026-11-17 18:53`，无 >30 天记录。
  - 物理文件**未生效**：26GB `inference/save` 里有 9753 个 >30 天旧文件；.NET 日志每次告警报
    `ArgumentOutOfRangeException`（`AlarmService.cs:124` → `FileService.Delete` → `PathUtils.Combine(List)`），根因两点：
    a) AI 上报绝对路径 `/data/CT/project/ai/inference/save/...`，.NET Storage 根为 `/app/wwwroot`，拼接后
    `/app/wwwroot/data/...` 不存在 → 图片删不掉（同时 AlarmReportingWorker 按绝对路径也读不到媒体）；
    b) 无视频告警（实测约 5%，库内 1156 行）`video_path=''`，`PathUtils.Combine(root, "")` 直接抛
    `ArgumentOutOfRangeException`，清理循环在删文件阶段中断 → 之后所有行的文件都删不掉，且每次入库返回 500。
    另：`PathUtils.Combine(root, "")` 实测抛异常（用 sdk 容器反射调用 vendor `HNKCCH.Base.Nuget.Files.dll` 验证），
    绝对路径不抛但拼错目录。
  - “默认1000条”只是 `tb_param_config` 里 4 行参数共用的**旧文案**；.NET/AI 代码中没有按条数保留 1000 条的逻辑
    （唯一清理逻辑就是按 `RecordKeepAlarmInfo` 天数）。
  - 修复：① AI `task.hpp` 新增 `report_media_path()`，`image`/`video` 上报相对 `DATA_ROOT` 的路径
    （`<task>/<model>/img|x/video/<file>`）；② 无视频时上报标记 `no-video.mp4`（不存在的相对路径，.NET 删除时 Exists=false 不抛异常），
    前端告警详情遇到该标记显示“无视频”；③ 25 DB 迁移（备份 `data.db.bak_iter127_retention`/`_retention2`）：7590+7 行绝对路径→相对、
    1156 行空 video→`no-video.mp4`、4 行参数描述改准确（去掉“默认1000条”）；④ 新增 `tools/purge_orphan_media.py`
    （读 `RecordKeepAlarmInfo`，删 save 下 >N 天且未被任何 tb_alarm 引用的孤儿文件 + 旧 `video_transtation`/`log`，跳过 `.state`）
    与 `tools/aibox-media-retention.{service,timer}`（每日 03:30），25/68 均已 `enable --now`。
  - 验证：25 现状 `db empties=0 / absolute=0`；新告警 `img_path` 相对，`/aibox/<img|video>` 返回 200（838KB 图 / 2.4MB 视频）；
    合成 2 条 40 天前过期行（1 条带视频文件、1 条 `no-video.mp4`）→ `ReportAlarmEvent` 返回 **200**，两行被删、临时图/视频文件均被删，
    无 `ArgumentOutOfRangeException`；孤儿清理实跑：save 9955 个（10.5GB）+ tmp 169 个（102MB）+ log 33 个（550MB）共
    **10157 个文件 / 11.2GB**，`/data` 已用 52G→41G；告警库 7609 行、无空/绝对路径；25 首页 12 张现场图加载、无 4xx。
- **inference 迁移**：25 的 `/data/CT/project/ai/inference`（26GB save+tmp+log）→ `/data/CT/project/ai/gh-aibox-src/inference`；
  aidetect/aibox-api 的宿主机挂载改到新路径（容器内仍 `/data/CT/project/ai/inference/save` 与 `video_transtation`，
  .NET 仍 `/app/wwwroot`），DB/前端无需改绝对路径（DB 已改相对）；`.work/deploy_image.sh`、`docker/docker-compose.yml` 同步；
  `.dockerignore` 增加 `inference/ web/ docs/ api/ src/ tests/ tools/`（此前只忽略 models，改动后 27GB inference 曾导致
  docker build 上下文暴涨卡住，已修复）。
- **68 覆盖部署（全部完成，任务按用户决定不启动）**：
  - 清空：删旧容器 `aidetect(v1.3.0)/nginx/aibox-api` 与全部旧镜像（`docker images -q` 清空，共 6 个旧镜像）、
    禁用并移除旧 systemd 服务 `aibox-label.service`/`aibox-video.service`（原跑 `gh-aibox-dev` 的 Pillow 标签/视频服务）；
    删除 `/data/CT/project/ai/gh-aibox-dev`、旧 `inference`（8.2G 旧告警，不迁移）；`models` 移入 `gh-aibox-src/models`
    （与 25 的 27 个文件 md5 汇总 `45bd23e7…` 一致）；`env` 移入 `gh-aibox-src/env`（1.8G SDK）；`text_1`（1.5G，非部署内容）保留。
  - 同步：25 侧打包源码（排除 env/build/models/inference，约 112MB）经 25→68 直连 ssh 解压到 68 的 `gh-aibox-src`；
    配置 DB 由 25 库复制（`sqlite backup`→删 `tb_alarm`/`tb_task_logs`→vacuum，2.6MB），68 旧库备份
    `db_data/data.db.bak_before_iter127` 后替换；前端 dist 用最新构建（index-BcCCJFSL.js，旧 dist 备份 `dist.bak_before_iter127`）；
    nginx 配置用 25 当前版（IP 换 .68，旧配置备份 `default.conf.bak_before_iter127`；旧配置里有 `/aibox/+data` 绝对路径 alias，
    新配置已不需要）；镜像从 25 导入 `aibox-api:latest`（25 的版本）与 `nginx:1.27.0`；68 上重新 cmake 编译 + docker build
    `aidetect:v1.4.79`（1.9GB）。68 配置计数：channels 86 / tasks 116 / task_algo 1203 / task_area 39 / alarm_type 11（含软删）/
    algo_mode 14（含软删）/ algo_config 101（含软删）/ param 7 / user 1 / alarm 0 / task_logs 0（与 25 一致）。
  - 启动：68 上按决定“配置一致即可、不用启动”→ `update tb_task set status=2`（116 条全停），AI reconcile 停掉全部任务；
    最终 `AI running 0`。容器：`aidetect:v1.4.79`（host 网络，挂载 gh-aibox-src/models 与 gh-aibox-src/inference）、
    `aibox-api:latest`（25 镜像 + `-e AITask__BaseUrl=http://10.10.206.68:9000/` 覆盖镜像里的 .25，端口 1001→8080，
    挂载新 inference/save 到 /app/wwwroot）、`nginx:1.27.0`（80/443，挂载 68 原 nginx 目录）；web 200。
    验证 .NET→AI：`/aibox/api/Device/GetOccupancy` 返回 AI 数据（CPU 53/MEM 7/TPU 30，证明 BaseUrl 覆盖生效）。
  - 68 告警/任务运行：因网络原因（见下）未启动；68 的 retention timer 已安装。
- **重点网络分析：为什么 25 能通、68 不能**：
  - 不是本机防火墙/路由问题：68 `iptables` 全 ACCEPT（无 OUTPUT 规则）、`ufw inactive`、无 proxy 环境变量；25/68 默认网关同为
    `10.10.207.254`（同 MAC），`ip route get` 对目标均走 eth0；25 的额外路由只是 DHCP 带来的同网关 scope link。
  - 68 处于**上网行为管理/安全准入网关**之后：`http://117.88.69.250/` 从 68 访问返回 155 字节 JS 跳转到
    `http://zr.ccgdc.com?bas=10.10.66.18&...&tbclientip4=10.10.206.68`（门户）；`www.baidu.com` 在 68 被解析为门户
    `10.10.66.18`（25 解析为真实公网 IP）；被禁端口 `nc` 立刻 `Connection refused`，tcpdump 显示 SYN 发出后 ~0.1ms 就收到
    **伪装成目的地址的 RST**（随后 ~56ms 真实 SYN-ACK 才到），说明中间设备主动 RST，非服务器问题。端口实测（68）：
    `10.10.69.250:443/554`、`117.88.69.250:9193`、`223.5.5.5:53`、`8.8.8.8:53`、`203.205.90.130:8755` 全不通；
    `10.10.69.250:80`、`117.88.69.250:80` 通（被 HTTP 门户接管）；`10.10.206.107:8554`、`10.10.207.241:554/80` 通；
    `example.com:443` 通（可能白名单）。25：`117.88.69.250:9193`、`10.10.69.250:443/554`、`203.205.90.130:8755`、
    `223.5.5.5:53` 全通，`117.88.69.250:80` 不通；25 的 DNS 来自 DHCP（10.10.55.3，域名 ccgdc.com），68 的 netplan 是静态
    公网 DNS（223.5.5.5/223.6.6.6）且实际被劫持为门户 10.10.66.18；68 即使指定 `@10.10.55.3` 的 UDP DNS 结果也不正常。
  - 结论：25 在受信任/已放通的网段（或按源 IP 加白），68 在准入受限网段，需网络管理员给 68 开通与 25 相同的出网白名单：
    `117.88.69.250:9193`（gcloud 接口）、`10.10.69.250:443/554`（ISC）、gcloud 返回的外网流媒体地址（如 `203.205.90.130:8755`）、
    以及内网 DNS `10.10.55.3`；或把 68 换到 25 的网段/策略。备选：68 改 DHCP（与 25 一致，但需确认该端口策略）。
  - 另：25 上 gcloud 部分 code 返回“设备不在线”但沿用内存里已缓存 url（当前 25 有 15/21 正常、6 个 connecting）；
    68 全新启动无缓存，即使放通网络，这些 code 也需设备在线后才能取流。25 与 68 同时跑同一批源会互相占流
    （10.10.206.107:8554 只够 2 路，25 自己也只有 2 路 RTSP ok），所以 68 任务暂不启动也是合理的。
- **部署脚本/文档**：`.work/deploy_aibox_api.sh`（按 IP 重建 .NET 容器，带 AITask__BaseUrl）、
  `.work/deploy_fresh_aidetect.sh`（68 全新创建 aidetect）、`.work/deploy_image.sh`（挂载改为 gh-aibox-src/inference）、
  `.work/box_sync_src.ps1`（同步全部 src）；CONVENTIONS/README/SOLUTION/INTERFACES/ARCHITECTURE/
  KNOWN-ISSUES/REQUIREMENTS 已更新（模型与 inference 都在 `gh-aibox-src`；告警媒体相对路径+no-video 标记；双盒约定）。
### 迭代 126 — 2026-12-17 — 工作区/盒子清理与源码路径统一（gh-aibox-src + models 移入；运维）

- **需求**：清理本机工作区中除项目开发区/other_project/reference/skill/test 外的无用文件夹；删除盒子旧镜像与
  `/data/CT/project/ai` 旧目录；最新代码放 `/data/CT/project/ai/gh-aibox-src`；部署模型挪进 `gh-aibox-src/models`；
  项目记忆记录“工作区 gh-aibox-dev 放最新源码、盒子部署测试用 /data/CT/project/ai/gh-aibox-src”。
- **本机工作区**：删除 `.idea`、`3`、`edgeproj`、`gh-aibox-main`、`ghidra_behavior/board/boat_proj/fast/fast2/v3`、
  `ghidra_proj..proj5` 共 15 个目录（Ghidra 逆向工程产物、空目录、IDE 配置、旧 edge 工程，约 4.2GB）；保留
  `.toolchains`（Node v24.22.1，前端构建必需，5.5GB）与 `.work`（部署/测试脚本、Playwright、备份、文档截图，10.8GB，
  可再精简）；`gh-aibox-dev`、other_project、reference、skill、test 未动。
- **盒子镜像**：`docker images` 108 个 `aidetect:*` tag + 5 个悬空镜像 → 删除 106 个旧 tag（保留 v1.4.77/v1.4.78 及
  aibox-api/nginx/dotnet 基础镜像）并 prune；随后重建 v1.4.78 后又删除旧 v1.4.77 与旧 v1.4.78 层、`aidetect_prev` 容器。
  最终 5 个镜像：`aidetect:v1.4.78`（运行）、`aibox-api:latest`（.NET 运行 + Dockerfile FROM 基础）、`nginx:1.27.0`、
  `mcr.microsoft.com/dotnet/aspnet:8.0`、`mcr.microsoft.com/dotnet/sdk:8.0`；`docker system df` 镜像 112→5，/data 已用 55G→52G。
- **盒子 /data/CT/project/ai**：源码树 `gh-aibox-dev-src/gh-aibox-dev` → 改名为 `gh-aibox-src`（`gh-aibox-dev-src` 删除）；
  `models` → `gh-aibox-src/models`；删除 `aibox-proxy-68`、`bin`、`gh-aibox-dev`、`labels_new`、`leftover_src_20261119`、
  `models.bak_before_68deploy`；保留 `inference`（约 27GB）、`test`。剩余 196 个旧散落文件（`aidetect_*` 测试二进制、
  `gh-aibox-v1.0.0.tar.gz`、`backup_src_before_v1.0.0_*.tgz`、旧日志/txt，约 529MB）不在“文件夹”清理范围，未删除。
- **最新源码**：用 `git archive`（排除 docs/assets、web/docs、web/src/assets/images 的图片资产）把工作区 HEAD 部署到
  `/data/CT/project/ai/gh-aibox-src`；与工作区核对 12 个关键文件 sha256 全部一致（task/server/main、home/Index.vue、
  ThresholdConfigPanel.vue、algoCode.ts、CONVENTIONS/PROGRESS、README、docker-compose.yml、.dockerignore、AlarmService.cs）；
  盒子本地 `env/sdk`（1.6GB 编译 SDK）、`build/`、`docker/lib|fonts`、`models/` 保留。
- **构建/部署**：因源码路径变更，`rm -rf build/aidetect && cmake -S . -B build/aidetect -DCMAKE_BUILD_TYPE=Release &&
  cmake --build build/aidetect -j8` 重新配置/编译成功（16:49）；`.work/box_sync_src.ps1` 默认 `RemoteDir` 与
  `.work/deploy_image.sh` 的 `cd`、`-v` 均改为 `/data/CT/project/ai/gh-aibox-src` 与 `.../gh-aibox-src/models:/models:rw`；
  `.dockerignore` 增加 `models/`、`web/node_modules/`、`web/dist/`（保留 `build/`，Dockerfile 要 COPY build/aidetect/aidetect）；
  重建 `aidetect:v1.4.78` 并做 `docker stop -t 5 aidetect_prev; docker start aidetect` 切换（无需重启盒子）。
- **过程问题**：第一次 deploy 因 `.dockerignore` 忽略 `build/` 导致 `COPY build/aidetect/aidetect` 失败；旧容器（旧 models 挂载）
  在 16:48 重启时 `/models` 变成空目录（`Load /models/BM1684X/plugins/people.bmodel failed!` / `invalid bmodel`）；修
  `.dockerignore` 后重建镜像，新容器挂载 `/data/CT/project/ai/gh-aibox-src/models -> /models`，`model loaded`、任务恢复；
  删除 Docker 自动重建的空 `/data/CT/project/ai/models` 目录。
- **验证**：`docker inspect aidetect` 挂载为 gh-aibox-src/models；`task reconcile: started=21 failed=0`；AI running 21 = DB
  status=1 21，无漂移；`docker exec aidetect ls /models/BM1684X/plugins` 有 behavior/crowd/head 等模型；日志
  `label plates from manifest=17`、模型加载正常。
- **文档**：CONVENTIONS 新增“源码与部署位置（2026-12-17 起）”；README/SOLUTION/KNOWN-ISSUES/ISC_PROXY/docker-compose 旧路径
  更新为新路径；新增 ADR-152；本机工作区 `gh-aibox-dev` 为最新完整源码权威区（git main），盒子 `/data/CT/project/ai/gh-aibox-src`
  为部署/测试源码目录（与工作区跟踪文件同步），模型在 `gh-aibox-src/models`（容器内仍 `/models`）。
### 迭代 125 — 2026-12-17 — 抽烟检测行为开关 + 其他配置三表清理/阈值配置重构 + 首页数据与展示修复（v1.4.76/v1.4.77/v1.4.78）

- **需求**（3 项）：① 集团压测任务_08 只开抽烟检测，告警图却出现"玩手机"框且类别为"抽烟"；② 「其他配置」三表清理 6 个 `*_our`
  （另确认一起清理 人数监控（人头）、人员聚集（密度图））并核对数据，阈值配置 UI 重构且初值要对应新开任务算法配置；
  ③ 首页系统核查：任务警告比重文字看不清、现场告警管理图片加载失败，并排查其他错误数据。
- **① 行为开关与告警类别（`src/task.hpp`）**：
  - 根因：behavior.bmodel 裁剪分支对所有检出的行为无条件 `d.target = true`，不看 `behavior_enable_smoking/calling/playing`；
    告警上报 `report_content` 固定取模型 spec 的"抽烟"。证据：任务_08 配置 smoke=1/call=0/play=0，旧容器（v1.4.75）
    2026-12-17 00:00~07:24 共 37 次 `model=smoking_call detections=1 label=玩手机`、0 次 `label=抽烟`，07:11:12 告警记录类别
    "抽烟"、图片却是"玩手机"框（用户截图）。
  - 改：按启用开关选优先级最高的行为（抽烟>打电话>玩手机），未启用的行为不生成目标、不画部件框（手机/拨打/烟头）；
    `save_alarm(..., alarm_type)` 对 smoking_call 传触发目标的 label（抽烟/打电话/玩手机）作为 `report_content`，其它算法不变。
  - 验证：本地视频任务 测试_4（A/B，热更新）：全开 1/1/1 → `打电话` 检测 4 次；改为 1/0/0（日志
    `task config changed, hot update: 9c46cc84…`）→ 0 次；恢复 1/1/1 → `打电话` 3 次；最后 stop，DB status=2。
    合成 `ReportAlarmEvent`（report_content=玩手机/打电话/抽烟）→ DB 告警类别分别落到 玩手机/打电话/抽烟（所属算法 抽烟打电话检测、
    描述"检测到人员玩手机/打电话/抽烟行为"），测试行已删除（列表前后 7456 不变）。
- **② 其他配置（DB + Web）**：
  - 备份 `/home/linaro/data.db.bak_20261217_iter125`。用 `DeleteAlgoMode`/`DeleteAlarmType` 软删 + 直接 SQL（无 vendor API 的
    `tb_algo_config` 增改删）：清掉 6 个 `*_our` + `人数监控（人头）` + `人员聚集（密度图）` 的算法模式/阈值配置行；
    列表 13→6 个算法、阈值配置 74→65 行。
  - 告警类别核对：保留并改描述 抽烟(→抽烟打电话检测)、未穿戴救生衣；把仍被历史告警引用的 未穿反光衣→反光衣检测、
    未戴安全帽→安全帽检测V3、人员聚集→人员聚集 重新归属到新算法（历史告警仍能显示类别）；删除旧类别 抽烟行为、抽烟/打电话、
    未穿救生衣；新增 未佩戴安全帽(安全帽检测)、打电话、玩手机(抽烟打电话检测)。最终 8 行，抽烟打电话检测=抽烟/打电话/玩手机。
  - 阈值配置：按 `algoConfigCatalog.ts` 重建 6 个算法全部可配置参数（含 4 个人员底座参数，每算法一份），补齐缺失的
    crop_ratio/crop_expand/nms/exceed_num/max_crop_persons/detect_interval_ms 等，去掉 vest/boat 的旧 conf_thresh/nms 等；UI 重写为
    `ThresholdConfigPanel.vue`（人员底座卡片 + 每算法卡片；数值用 n-input-number（min/max/step/unit）、开关用 n-switch，
    带参数 code/说明；保存/撤销/恢复默认；PUT UpdateAlgoConfig）。
  - 新任务初值联动：`AlgoConfigCards` 在任务里没有保存值时改用 DB `tb_algo_config` 的 configValue 作为初值（人员底座同样），
    无 DB 行才回退目录默认值；`inferAlgoCode` 抽到 `constants/algoCode.ts` 共用。Playwright 验证：阈值配置页显示 6 算法 65 参数、
    无 `_our`/人数监控/密度图；新任务页默认值逐项等于阈值配置（人员检测阈值 0.75、未穿阈值 0.70、戴帽 0.50/未戴 0.60、
    抽烟阈值 0.30/打电话 0.31/玩手机 0.32、救生衣 0.05、聚集人数 3 等）；UI 把 人员检测阈值 0.75→0.76 保存（PUT 200）后新任务页=0.76，
    再改回 0.75 后新任务页=0.75。
- **③ 首页系统核查与修复（Web + AI）**：
  - 现场告警管理图片 404：首页拼 `${VITE_BASE_API}${image}` = `/aibox//data/...`；改用 `resolveAlarmMediaUrl()`；验证
    `ALERT_IMGS naturalWidth=2560/1920`、无 4xx，截图 `ui_home_final.png`。
  - 任务警告比重文字重叠：GetTopTaskAlarm 返回 39 个任务全画在 370px 图上；改为前 8 个 + "其他（N个任务）" 横向柱图，
    任务名左侧截断、完整名/次数/占比放 tooltip，坐标文字改浅色（TaskLineChart）；截图可读。
  - 设备标识错误：.NET HomeBasicInfo 返回的是 aibox-api 容器网桥 MAC `0242AC110002`（实际容器 eth0 02:42:ac:11:00:02），
    主机 eth0 是 02:04:4f:88:c6:a6；AI `/get_occupancy` 新增 `device_mac`（host eth0，去冒号大写），首页优先显示它；
    验证截图显示 `02044F88C6A6`。
  - 其它：警告类别比重配色扩到 8 色、图例自适应（清理旧类别后 5 类可全显示）；系统资源使用率 y 轴文字改浅色；
    首页初始化改为先 HomeBasicInfo 再 GetOccupancy，避免首屏短暂显示 .NET 的 101/48 占位值。
  - 额外发现并修：预览看门狗在看客断开>2min 后重连时用过期 pub_age 误回收进程（v1.4.77 期间 11:23:27 触发，11:25:01 进程重启，
    21 任务重拉）；`main.cpp` 要求上一 30s tick 也有观看者才回收，v1.4.78 验证无 `preview stalled`。
  - 数据核对：GetAlogAlarmStats 只统计有效告警类别（清理后 5 类、约 5519 条/与当前有效类型行一致），GetTopTaskAlarm 统计全部
    历史告警（约 7456 条）→ 两图总量口径不同（旧类别 1924 条历史告警不计入类别比重）；告警预览仍能显示旧类别名称。
- **部署**：web 多次 build + `/tmp/deploy_web.sh`（最终 dist 含本期全部前端改动）；AI v1.4.76（行为过滤+告警类别）→
  v1.4.77（device_mac）→ v1.4.78（看门狗），最后用 `docker stop -t 5 aidetect_prev; docker start aidetect` 切换（无需重启盒子）；
  `task reconcile: started=21 failed=0`，AI 运行 21 = DB status=1 21，无漂移。
- **遗留/说明**：历史告警中旧类别记录仍保留并可显示，但不再进入首页警告类别比重；首页设备标识依赖浏览器直连 AI 9000
  （不可达时回退 .NET 容器 MAC）；测试临时改动（测试_4 配置、测试_1 临时 smoking_call）已还原/删除；合成告警行已清理。
### 迭代 124 — 2026-12-16 — 停用任务被 reconcile 重新拉起（数值技术中心_大门，预览仍开着）修复（v1.4.75）

- **现象**：用户停用"数值技术中心_大门"（5519321d，DB status=2）后，实时预览仍有画面。核对 AI `/task/list`：21 个运行、
  DB status=1 共 20 个，唯一漂移正是该任务（其他 6 个同批停用的任务正常，AI 未运行）。
- **定位**：
  - AI 日志：13:49:41~48 连续 7 个 `task stopped`（用户批量停用），而 13:49:48 同时出现
    `task stopped: 5519321d` 和 `task started: 5519321d group=0 slot=4`，13:49:50 `task reconcile: started=1 failed=0`。
  - .NET `TaskService` 的 StopTask 是"先调 AI `/task/stop` 成功后再把 DB status 写 2"（对已停用任务再调 StopTask 返回 500
    「任务已经是停用状态」，证明 DB 已 2）。AI 的 reconcile 线程每 2s 拉 `/aibox/api/Task/GetTaskPage`，按 status==1 启动任务；
    停用瞬间快照里还是 1，而该任务刚被 stop、已不在 `tasks_` 中 → 被 `start()` 重新拉起。
  - reconcile 原先只负责"status=1 但没跑 → 启动"，**不会停止"AI 还在跑但后端 status≠1"的任务** → 漂移永久存在，
    实时预览（由 AI 运行任务/预览通道驱动）一直有画面。
- **修复（`src/server.hpp`）**：
  - `TaskManager` 维护 `started_ms_` / `stopped_ms_`；`start()` 记录启动并清护栏，`stop()` 两处分支都记录停止。
  - reconcile 的启动循环：若该 id 在 30s 内收到过 stop 则跳过（防止用旧快照把刚停用的任务拉起；后端显式 `/task/start` 不受影响）。
  - reconcile 末尾增加 drift-stop：对 AI 中运行、但后端本次列表里 status≠1（或已不存在）的任务调用 `stop()`，
    日志 `task reconcile: backend status=N, stopping <id>`；启动 <10s 的任务宽限跳过（避免后端 StartTask 先调 AI 后写 DB 被误停）；
    后端列表为空时不做 drift-stop。
- **验证（v1.4.75，14:17 重启后）**：
  - 重启 `task reconcile: started=20 failed=0`，AI 运行 20 = DB status=1 20，无漂移（`stray_tasks.py` 无 STRAY/MISSING）。
  - 模拟漂移：`POST /task/start` 启动 DB 已停用的 5519321d → 12.1s 后被
    `task reconcile: backend status=2, stopping 5519321d…` 停掉，最终 running=False。
  - 停止护栏：`POST /task/stop` 停 DB status=1 的 测试_1（147c0384）→ 0s 停止、33.2s 后才被 reconcile 按后端 status=1 重新启动
    （14:18:52 `task reconcile: started=1 failed=0`），护栏 30s 生效且到期后行为正确。
  - 现场即时处理：.NET StopTask 对已停用任务返回 500「任务已经是停用状态」（DB 已 2）；用 AI `/task/stop` 清理该漂移任务后
    AI 20 = DB 20。
- **部署**：`box_sync_src.ps1 -NoBuild` → `deploy_image.sh v1.4.75`（IMAGE_OK）→ 重启；web 无改动（仍是 v1.4.74 dist）。
### 迭代 123 — 2026-12-16 — 列表状态遮挡 + 告警图重复告警蓝框 + 确认框深色主题（v1.4.74）

- **需求**（用户截图 3 项）：① 任务管理/通道管理状态文字与操作列按钮互相遮挡；② 告警事件图片仍有蓝色框；
  ③ 性能提示确认框风格与 Web 整体不一致。
- **① 状态遮挡（Web）**：
  - 根因：状态列固定 12em/14em，`compactStreamError()` 对 GCLOUD / RTSP 等未识别错误直接 `err.slice(0,32)`
    （如 `GCLOUD: GCLOUD: code=801 设备不在线`、`[rtsp @ 0x47dc50] KEEP_RTSP_TIME ...`），NTag 不截断 → 溢出覆盖操作列按钮。
  - 改：`web/src/services/aiTask.ts` 的 `compactStreamError` 新增短标签映射（GCLOUD：设备不在线/设备不存在/平台鉴权失败/
    平台错误NNN/平台取流失败；`device stream is ont online`→设备不在线；`KEEP_RTSP_TIME|rtsp @|Connection refused|timed out`→取流失败；
    其余截断 16 字）；`web/src/assets/index.css` 加 `.status-cell`（max-width/ellipsis + `.n-tag__content` 省略）；
    任务表状态列 12em→14em、通道表 14em→16em，渲染包 `<div class="status-cell" title=完整文本>`。
  - 验证：`ui_verify_3items.js`（Playwright，route 改写 `/task/list` 健康/错误为 GCLOUD/RTSP 长错误）：任务行状态显示
    `设备不在线` / `设备不存在` / `取流失败`，tag 右边界 1186~1198 < 状态单元格右边界 1271，`clipped=false`；通道页 mock
    probe 长错误后全部显示 `取流失败`（10 个状态单元，clipped=0）；截图 `.work/ui_after_task.png`、`ui_after_channel.png`。
- **② 告警图蓝框（AI）**：
  - 根因：`update_alarm()` 在**已确认目标重复告警分支**（`st.confirmed && alarm_due`，如 task_08 boat_life_jacket 600s 周期）
    调 `save_alarm()` 时还没执行循环尾部的 `d.confirmed = st.confirmed; d.pending = !st.confirmed`，检测默认 flags 为
    pending=false/confirmed=false → `render_jpeg` 按 `(pending || !confirmed)` 画蓝框；且 save_alarm 在循环中途调用时，
    同一帧其它目标检测的 flags 也可能未更新。09:09:11 蓝框告警前日志 `alarm gate model=boat_life_jacket … left_ms=3413`
    正指向该分支。
  - 改：`src/task.hpp` 重复告警分支在 save_alarm 前显式置 `d.confirmed=true; d.pending=false`；新增
    `sync_alarm_flags(rt, dets)`，`save_alarm()` 渲染前从 `rt.targets` 按 IoU/中心距离重新同步全部目标检测的
    confirmed/pending 到副本 `alarm_dets` 再 `render_jpeg`（不改变红=已确认、蓝=pending 的既有语义）。
  - 验证：部署 v1.4.74 重启（12:28:51 `task reconcile: started=18 failed=0`）；12:28:45~12:29:12 首次告警图
    （数智技术中心_第一排 helmet/vest/boat）为红框红牌（`.work/alarm_122845_helmet.jpg`、`alarm_122847_vest.jpg`、
    `alarm_122849_boat.jpg`）；12:29:27 集团压测任务_08 boat_life_jacket 首次告警后日志 `alarm gate … left_ms=542857`（target 已 confirmed、
    等待 600s 周期，正是修复前会画蓝框的重复告警分支）；12:39:49 周期重报（`gate open`、`count=2`）告警图为**红框红牌**
    （`.work/alarm_repeat_boat.jpg`，已视觉核对：已确认目标红框、另一 pending 目标仍按设计蓝框）。
- **③ 确认框深色主题（Web）**：
  - 根因：`modules/emitter.ts` 的 `createDiscreteApi` 未传主题 → `window.$dialog/$message` 走 naive-ui 默认浅色（白底），
    而 BI 页在 `IndexView.vue` 使用 `darkTheme + biTheme + theme.json`。
  - 改：`createDiscreteApi([...], { configProviderProps: { theme: darkTheme, themeOverrides: { ...biTheme, ...themeConfig } } })`；
    `biTheme.ts` 增 `Dialog` 深色覆盖（底色 #0A1C46、边框 #1C3988、标题/文本色）。
  - 验证：`ui_capacity_check.js` mock `/capacity/estimate` 为 warn：任务页启动确认框现为深蓝底
    （`.work/ui_capacity_dialog.png`），取消按钮工作；编辑页 n-alert 仍正常。
- **部署**：web `npm run build --silent`（✓ built in 28.45s）→ `/tmp/deploy_web.sh`（web=200，dist 备份）；
  AI `box_sync_src.ps1 -NoBuild` → `/tmp/deploy_image.sh v1.4.74`（IMAGE_OK）→ 重启，容器 `aidetect:v1.4.74`，18 任务，
  重启后 dmabuf≈559。项目记忆检查 `8 通过 / 3 警告 / 0 失败`（警告均为既有长文档行数）。
- **遗留**：告警图里 pending（尚未确认、倒计时中）目标按设计仍画蓝，不是缺陷（已记 KI-081）。
### 迭代 122 — 2026-12-15 — 设备性能瓶颈提示：AI 容量接口 + 任务页/编辑页/启动提示（v1.4.72/v1.4.73）

- **需求**：用户在增加任务数或每任务算法数时，如果会接近/超过盒子硬件能力，弹出非阻塞提示（不限制配置）。
- **AI 侧（`src/server.hpp` + `src/task.hpp`）**：新增 `GET /capacity/estimate`（v1.4.72；`AIDETECT_DEBUG` 无关，
  与 `/get_occupancy` 同一 JWT 校验，CORS 已支持）：
  - 当前指标：`tasks_running/tasks_ok`、`decode_units`（按分辨率折算 1080p@25 等效，容量 `AIDETECT_CAP_DECODE_EQ`=32；
    实测 fps≤12 的低帧率源按 10fps 计，`decode_ratio` 只用 health=ok 的任务）、`decoded_fps`、`algo_instances`
    （运行任务 models 总数，含 people 底座）、`tpu/cpu/mem/memory`（SDK occupancy）、`load1`、`dmabuf`（fd 计数）、`rss_mb`。
  - 预测参数：`add_tasks`（按 1920×1080@25 计，可用 `add_width/add_height/add_fps` 覆盖）、`add_algos`
    （按当前每实例 TPU 斜率 × 300/detect_interval_ms 折算）、`detect_interval_ms`。响应 `level`（ok/warn/critical）、
    `reasons`（中文原因）、`metrics`、`proposal{level,reasons,metrics}`、`thresholds`。
  - 阈值（均可用 env 覆盖）：解码 85%/95%、decode_ratio 0.90/0.80、TPU 75/85%、CPU 80/90%、load 6.0/7.5（8 核）、
    dmabuf 1000/1300、RSS 1600/1900MB、BM 内存 70/85%。
  - `Task::status()` 增加 `fps`（2 秒滚动解码帧率；初版用“启动以来平均”在重启后误报 decode shortfall，v1.4.73 改为滚动窗口）
    与 `detectMs`。
- **Web 侧（`web/src/services/aiTask.ts` + `task-management/Index.vue` + `AddOrEdit.vue`）**：直连 AI 9000
  端口（本地 token 与 .NET 登录 token 同密钥，已有 CORS）新增 `fetchAiCapacity`；任务页右上显示负载摘要标签
  （`解码 21.1/32 等效 · 算法实例 78 · TPU 32% · 内存 605MB · dmabuf 492`，10s 刷新）；编辑/新增页顶部显示
  当前负载 + 预估超阈值时的 `n-alert`（变黄/红）；保存/启动前再查一次，warn/critical 时弹 naive-ui 确认框
  “仍要保存/仍要启动 / 取消”（不拦截配置，仅在取消时中止）。
- **验证（v1.4.73 部署后，18 任务运行）**：
  - `curl /capacity/estimate`：`level=ok`、`decode_units=21.09/32`（65.9%）、`decode_ratio=0.99`、`algo_instances=78`、
    `tpu=28%`、`dmabuf=493`；`?add_tasks=1&add_algos=0` → proposal ok（22.09，69%）；`?add_tasks=10&add_algos=40`
    → proposal critical（31.4/32，98%，“已超过硬件解码能力”）。
  - Playwright（`ui_capacity_check.js`，存储态用 .NET 同密钥 token）：任务页标签、编辑页“当前设备负载”行均出现；
    路由 mock warn 后编辑页 `n-alert` 显示“解码需求 28.0/32.0 等效（87.5%），接近硬件解码上限…”；点击任务“启动”
    弹确认框（取消/仍要启动）并点取消不改变状态；截图 `.work/ui_capacity_list.png` / `ui_capacity_alert.png` /
    `ui_capacity_dialog.png`；无控制台报错（首版误删 `compactStreamError` import 已修）。
  - 部署：`deploy_image.sh v1.4.72` → 重启验证；改滚动 fps 后 `v1.4.73` 再部署重启；`deploy_web.sh` 两次（首次 import 修复）。
- **当前状态**：v1.4.73 + 新 web dist 已上线；18 任务运行（含 `集团压测任务_08`）；dmabuf≈493。
### 迭代 121 — 2026-12-15 — KI-079 修复：告警片段收尾（转码+上报）移出推理线程（v1.4.71）

- **背景**：4K HEVC 告警片段 `ensure_browser_mp4()` 软件 HEVC 解码 + h264_bm 转码在推理线程同步执行
  （实测 108~110s），期间该任务不产生检测结果，预览 5s age 过滤后全部框消失（KI-079）。
- **改动（`src/task.hpp`）**：`save_alarm()` 在 ring/worker 片段完成后不再同步 `finalize_video(true)`，而是把
  `PendingVideo` 移入**每任务一个后台 finalize 线程**的队列（`finalize_thread_` + `finalize_mu_/cv_` +
  `enqueue_finalize()/finalize_loop()/run_finalize()`），由后台按序执行 rename + 转码 + 可播校验 + 上报；
  异步 `sail::Decoder::dump` 路径仍由 decode 线程 `finalize_video(false)` 处理（decoder 所有权不变）；
  `join()` 在退出前排空队列并 join（停任务不丢告警上报，转码慢时停止会等它跑完）。
- **构建/部署**：`deploy_image.sh v1.4.71`（`IMAGE_OK v1.4.71`），整机重启运行 v1.4.71。
- **验证（集团压测任务_08，4K 02940，af502b14，18 任务运行）**：
  - 15:41:14 `alarm clip rc=0` + `finalize: tmp=...`（后台开始转码）→ 15:43:01 `alarm video transcoded hevc->h264`
    + `alarm reported ... video=yes`，**转码 107s**；
  - 转码期间检测持续：`base people deep=1 boxes=5~8` 在 15:41:16/21/26/32/37/44/49/54/59、15:42:04/10/25/30/40/46/56
    连续输出（日志 5s 限频），15:41:59 `preview dets=8 persons=6 age=580`（age<5s）；15:41:58 截屏（`/home/linaro/k079_0.jpg`）
    画面有人形/告警框；
  - 15:41:44 第二个告警入队，15:43:01 前一个转码完立即开始下一个（队列保序）；
  - 修复前同场景 14:49:48 finalize → 14:51:38 转码完，期间 `preview dets=0 persons=0 age=12118→72382`（检测停滞 ~110s）。
- **附带**：重启后 18 任务 dmabuf 从 ~1250 回落到 **502**，证明 dmabuf 由 aidetect 进程持有、进程/容器重启即可释放
  （整机重启只在 VPU 卡死/PID1 僵尸时需要）。
### 迭代 120 — 2026-12-15 — 超载时“画面时间越走越慢/降负载后快进”机制确认 + task_08 人形框间歇消失定位（仅分析，无代码改动）

- **现象 1（用户报）**：27 路有画面任务时画面卡顿、画面里的 OSD 时间相对现实越走越慢；减到 18 路后画面“快进”追到实时并保持。
- **确认机制**：总解码吞吐 < 源帧率时，解码器从本地 UDP 缓冲里按更低的帧率消费旧包（`start_gateway` 的
  `buffer_size` 默认 2MB、`overrun_nonfatal=1`，满了丢新包），每路内容时间按 decode/25 推进 → 内容时滞按秒累积
  （**内存有界、时滞无界**）；负载降下来解码快于 25fps 时把缓冲里剩余旧帧快速消费 → 快进追平。
  监测数据吻合：14:25~14:32 为 27~28 任务时 1080p/1440p/720p/4K 各档实测解码只有 **20~22fps**（对应 eq 25~29）；
  14:34~14:35 降到 21→18 任务后解码 **28~30fps**（> 源 25）出现 **约 2 分钟的快进**，14:36 起回到 25.0fps 稳定。
- **位置与有界性（源码核对）**：缓冲在网关→解码器的本地 UDP 接收队列（2MB，`AIDETECT_GW_DEC_BUFFER` 可调，
  最低 128KB）+ 上游 RTSP/TCP/平台侧会话缓冲 + 告警包环（8MB UDP + 32MB 环）；AI 进程内所有队列都有界/只留最新帧
  （预览 3 乒乓缓冲满则丢、`infer_q_` push 前清空只留最新、`dets_history_` 20 条、WS 每会话只留最新 1 帧、pub_loop 只发最新）。
  **不存在无界帧队列 → 不会因帧堆积爆内存**；丢掉的帧不补回（内容跳/时滞增大）。真正的崩溃风险是 dmabuf/RSS 看门狗（KI-077）。
- **现象 2（用户报）**：`集团压测任务_08`（4K 02940）画面里很多工人，人形框偶尔出现很多、大部分时间一个都没有。
- **定位**：算法并未缺失（models 含 helmet_v3/boat_life_jacket/vest + people 底座，deep=1，日志 `base people deep=1 boxes=6~14`）。
  预览端在检测快照 `age > 5000ms` 时主动清空 dets/persons（`task.hpp:maybe_preview`），而检测线程在每次 HEVC 告警
  **收尾时被阻塞**：`save_alarm()` 在推理线程同步调 `finalize_video(true)` → `ensure_browser_mp4()` 用
  **软件 HEVC 解码 + h264_bm** 转码（`std::system`），4K 11.8s 片段实测 **约 108~110s**（14:42:10 告警 → 14:43:58 转码完；
  14:49:48 finalize → 14:51:38 才 `alarm video transcoded`；期间 `preview dets=0 persons=0 age=12118→72382`，
  14:51:38 转码完、14:51:49 检测恢复）。每来一次 4K HEVC 告警就“无框 ~2 分钟”，告警间隔（本例 600s/算法）+ 三算法 → 观感就是“偶尔有框、大部分时间没框”。
- **结论**：这是我们设计问题（重活放在推理线程上），不是算法没分到任务。修复方向：把告警片段的转码+上报移到每任务后台
  线程/队列（`clip_recorder` 已同步产片，转码/上报可异步），或 HEVC 转码改硬件解码/降低耗时；未改代码前若要即时看框，
  可停掉该任务的 HEVC 算法或等转码结束。当前状态：18 任务运行（含 task_08），dmabuf≈1250（27/28 路阶段留下的，
  停任务后未回落；距 1350 回收阈值/1500 硬限不远，建议近期安排一次整机重启清 dmabuf）。

### 迭代 119 — 2026-12-15 — 20 个未启动集团压测流逐个复核并更换 code

- **背景**：用户 13:55~13:59 批量启动多个 gcloud 任务时，集团平台大量返回 `504 device stream is ont online`，
  随后停掉 20 个（`集团压测任务_*`，status=2）。用户要求“20 个逐个试、换有画面的、换完不用启动”。
- **做法**：`fix_20_codes.py`（平台签名 `livestream` resolve + 容器内 `ffmpeg -t 2` 拉流）逐个测 20 个当前 code；
  失败的从 `/home/linaro/gcloud_pull_result.tsv` 的 free-good 池里顺序候选、逐个验证后
  `PUT /Channel/UpdateChannel`（只改 channel 的 code/address，不动任务状态）。再用 `verify_20_codes.py`
  严格复核（`-t 6`，解析 `frame=` ≥ 5 帧）：`集团压测任务_07` 的 02942 这次 6s 拉到 0 帧 → 再换成 05593。
- **结果（14:22 复核）**：20/20 当前 code 实测有画面；**5 个更换**：
  - 04: 04802 → 01763；06: 02944 → 01764；11: 01372 → 01765；16: 05593 → 05088；07: 02942 → 05593。
  - 其余 15 个当前 code 实测通过（6s 解码 58~153 帧；多数 ≈25fps，部分 720p 源本身 ~10fps：04800/04801/04803/01327/02999 等）。
  - 20 个任务**全部保持停止（status=2）未启动**；操作明细 `/home/linaro/fix_codes_map.tsv`、`verify_codes_map.tsv`。
- **发现**：集团平台流会间歇性 `504 device stream is ont online`/断流——同一 code 13:58 失败、14:15~14:22 可拉流；
  任务_07 的 02942 在 14:19 的 2s 测试通过、14:22 的 6s 测试 0 帧失败。不是 code 永久失效；批量同时启动更容易
  撞上平台 504 波峰，建议分批启动、由 AI 网关 watchdog 重连。
- **提醒**：当时盒子上已有 19 个任务在跑（13 个非 gcloud + 6 个 gcloud）；再同时启动这 20 个会超过本板
  ≈32 路 1080p@25 的解码上限（尤其含 4K/多路 1440p），建议先小批量启动并盯 `dmabuf`（见 `STRESS_TEST.md` 第 5/6 节）。

### 迭代 118 — 2026-12-15 — 36 任务压力测试 + 长时监测 + 看门狗 gcloud 地址解析（v1.4.70）

- **告警门控修复（迭代 117，v1.4.69 已推）**：`last_alarm_ms=0` 是“从未告警”，但 `now_ms()` 是开机毫秒，
  `now - 0 >= report_gap` 在开机 < 间隔时恒 false；多数算法 86400s → 重启后 24h 无告警（红框照旧）。
  已把 0 显式当从未告警；重启后 10:17 起 10 任务自动产生 14 条告警并入库（`alarm reported … video=yes`）。
  教训：debug trigger 绕门控，必须等真实目标自动触发并查 DB。
- **v1.4.70 改动**：`Task` 的 frame watchdog 重启网关时把 `gcloud://` 当成 ffmpeg 地址（`Protocol not found`、
  `gateway start failed`）；补 `gcloud_src ? start_gcloud_gateway()`（其余路径早已 resolve）。
- **压力测试（详见 `docs/STRESS_TEST.md`）**：保留现有 10 个有画面任务，用集团安全云平台 code 建 26 个
  通道/任务补满 36 槽位，每任务 3 算法（共 108 个算法-任务实例）。先用 `gcloud_pull_test.py` 预检 95 个
  在线 code（68 个空闲），替换 11 个 `504 device stream is ont online` 的离线 code。
  - 分段实测（60s 采样）：10 任务≈17 等效 1080p@25；16→20；22→20；28→28~30；36→27~29 等效，
    峰值观测 ~31 等效 ≈ 官方 32 路 1080p@25（1.5~1.6 Gpix/s）。
  - 1080p 流在 28 任务内仍 24.7~25fps；36 任务时 17~19fps；1440p 8 路 25fps、17 路 13~15fps；
    2 路 4K HEVC 14~18fps；部分 720p 平台流本身 ~10fps。
  - 算法并发：108 实例时 TPU 仅 10~26%，推理不是瓶颈；瓶颈是 VPU 解码与 CPU（36 任务 docker CPU 575~711%/800%）。
  - 编码：36 路解码同时，h264_bm 1080p@25 合成黑帧：4 路 29fps/路、8 路 17.9、12 路 12.5 →
    聚合 ≈6 路 1080p@25 等效（官方 12 路应是空载）。
  - **稳定性**：36 任务 dmabuf≈1000（默认软限），v1.4.69 曾到 1139+stalled 触发资源看门狗 → 进程退出时
    卡在 D 状态 → PID1 僵尸、需整机重启；28 任务 dmabuf≈780 更稳。
- **长时监测**：206.25 上 `aidetect_stress_monitor.service`（systemd enabled，60s 采样 →
  `/home/linaro/stress_monitor.jsonl`，16MB 轮转，token 由容器 secret 现签）；辅助脚本
  `box_status.py`/`mon_summary.py`/`stress_analyze.py`/`start_stress.py`/`ai_stop_stress.py`。
- **验证命令**：`python3 /home/linaro/stress_analyze.py /home/linaro/stress_monitor.jsonl | tail -20`；
  `curl -H "Authorization: Bearer $(cat /home/linaro/tok.txt)" http://127.0.0.1:9000/task/list`；
  `ffprobe` 抽检告警视频；`docker logs aidetect | grep -E "resource watchdog|frame watchdog"`。
- **当前状态**：36 个任务全部运行（35 ok + 1 connecting），每任务 3 算法；监控服务已启用。

### 迭代 117 — 2026-12-15 — 重启后“有红框无告警事件”：上报间隔的 0 哨兵按开机时间比较（v1.4.69）

- **现象（用户报）**：206.25 上“安全帽检测”等任务一直有告警红框，但从 12-14 22:28 后**没有任何告警事件**；上一版正常。
- **根因**：`now_ms()` 是 `steady_clock`（**开机毫秒**），`ModelRuntime::last_alarm_ms` 初值 0 表示“从未告警”，但门控写成
  `now - rt.last_alarm_ms >= report_gap` —— 于是开机时间 < 上报间隔时恒为 false。多数任务算法 `最小上报间隔=86400s`（24h）
  （`report gate … algo_sec=86400000 task_sec=60000`），**盒子一重启，这些算法 24 小时内全部不告警**；60s/180s 的算法也要等开机
  60s/180s。v1.4.68 部署触发了两次整机重启（uptime 清零）而暴露。debug trigger 直接调 `save_alarm` 不走门控，所以上一轮验证
  没发现（见“教训”）。日志证据：`docker logs aidetect | grep -c "alarm gate model"` = 1557，`grep -c "alarm gate open"` = 12h 内 **0**；
  `alarm gate model=boat_life_jacket gap_ms=86400000 left_ms=0` 持续出现。
- **修复（`src/task.hpp` `update_alarm`）**：`rt.last_alarm_ms == 0` 显式视为 `INT64_MAX`（从未告警）再参与比较；`next_report_ms == 0`
  的既有特判保留。其余门控语义不变（`report_gap=max(task_gap, algo_gap)`，algo=0 走任务级分钟间隔/每目标只报一次）。
- **验证（206.25，v1.4.69）**：重启后 10:17 起 10 个运行任务**自动**产生告警（无需 debug trigger）：日志
  `alarm gate open model=… → ALARM model=… → alarm clip ready → alarm reported … video=yes` 14 条；DB `tb_alarm` 新增 10+ 行，
  `video_path` 均有值（例 10:17:12 5109cfc1 vest、10:17:13 5519321d boat_life_jacket、10:17:32/34/37 b062eeab 三算法），
  片段 `ffmpeg -i` = H.264 2560×1440 8.4~10.4s（冷启动/重环时按 ADR-141 补 post）；`grep -c "alarm gate open"` > 0。
  复验命令：`docker logs aidetect --since 10m | grep -E "alarm gate open|ALARM model|alarm reported"`；
  `sqlite3 (ro) select alarm_time,img_path,video_path from tb_alarm order by alarm_time desc limit 10`。
- **教训**：上一轮把“硬性需求”的告警上报间隔用日志参数验证，没验证**真实自动告警**；`/debug/trigger_alarm` 绕过门控，不能作为
  “上报间隔生效”的证据。今后告警门控改动必须在**重启后**等真实目标自动触发一次并查 DB。已在
  `docs/开发新需求后都要验证的硬性需求.md` 追加“重启后自动告警”验证点。

### 迭代 116 — 2026-12-14 — 告警视频 0:00/缺失根因、合流占位与任务通道过滤、集团安全云平台协议（v1.4.68）

- **目标（用户四条需求）**：① 告警预览前几个告警没有视频；② 空合流通道每个子格显示“任务未配置”、任务通道只列已启动任务；③ 通道管理新增“集团安全云平台”探测协议（只填视频 code）；④ 复验 `docs/开发新需求后都要验证的硬性需求.md`。
- **① 根因（证据）**：`detect()` 在 infer 线程，`save_alarm()` 的 `finalize_video()` 也在 infer 线程；解码线程每读一帧都调 `finalize_video(false)`，`pending_.ready_ms`（告警+post+1s）一到就进入同一个 `pending_`。两条线程各自 rename、各自启动 `ffmpeg -movflags +faststart` 转码到**同一个** `.h264.tmp.mp4` 并各上报一次：
  日志 `12:13:21 finalize … size=1478097` → `12:13:24 finalize … size=-1` → `already at`；`ffmpeg: Unable to re-open … .h264.tmp.mp4 for the second pass (faststart)` → 最终文件 286KB、`ffmpeg -i` 报 `Duration 00:00:00.00`（前端 0:00）；同秒还留下两条告警行。
  另有两类“没视频”：包环太短/刚重启时 `packet ring clip failed: no packet in window / deadline`（13:28、15:23 的 smoking_call），以及 `size=-1` 后仍上报。
- **① 修复（`src/task.hpp`、`src/alarm_recorder.hpp`、`src/server.hpp`）**：
  - `PendingVideo` 加 `finalizing/async_pending/gen` 与 `pending_mu_`：`finalize_video` 抢所有权（`finalizing`）后在本线程收尾；`finalize(false)` 只处理 `async_pending`（sail dump），ring/worker 片段由 `save_alarm` 线程独占；上报只发生一次。`save_alarm` 另加 `save_alarm_mu_` 串行（debug 触发在解码线程、真实告警在推理线程）。
  - 同一秒的告警文件名不再互相覆盖（img/vid 已存在则加 `_2`…）；转码临时文件名带序号。
  - 包环窗口按环内实际范围裁剪；pre-roll 不足时把缺的秒数补到 post-roll（默认仍是 5+5=10s），clip 短于配置会 WARN。
  - 上报前用 libavformat 校验 MP4 有视频流且时长>0；不可播则重试转码一次，仍坏就**不**把路径写进 video。
  - 上报 500 后先 `QueryAlarmPage` 按 taskId+imgPath 查行，已入库就不再重试（.NET 是插入后清理旧文件抛 `ArgumentOutOfRangeException`，`AlarmService.cs:73`）。
- **② 合流占位/任务通道**：`Aggregator::loop` 对全空组在看客订阅时每秒重发一次“任务未配置”网格（原来只有一次，晚到看客可能空白）；`current-preview` 用 `Task/GetTaskPage` 的 `status==1` 过滤 `任务通道`（合流固定保留），10s 刷新，选中的任务被停用自动切到第一个可用通道。
- **③ 集团安全云平台**：新增 `src/gcloud.hpp`（`gcloud://<视频code>` 解析、`X-VIC-APP-ID/TIMESTAMP/NONCE/SIGNATURE` 签名 = Base64(HMAC-SHA256(APPKEY, "GET\n路径?查询\nts\nnonce\n\n"))、`GET /vic/cms/v1/camera/livestream?deviceNo=…&streamId=0&outProtocol=3`，取 `data.rtspUrl`、5 分钟缓存、失败复用旧 URL）；`common.hpp` HttpClient 支持 https；`server.hpp /channel/probe` 与 `task.hpp`（run_single/run_multi/重连/`start_gcloud_gateway`）把 `gcloud://` 当平台源解析后走网关+包环。前端通道协议新增“集团安全云平台”(前端值 98，存 0 + `gcloud://code`，同 MP4 方式），只填视频 code。默认平台 `http://117.88.69.250:9193`、APPID/APPKEY 内置默认且可用 `AIDETECT_GCLOUD_*` 覆盖。
- **验证（206.25 实机，v1.4.68）**：
  - 告警（22:28:19 测试_1 HEVC）：日志只有一次 `finalize`/`transcode`/`alarm clip ready`，`alarm reported … video=yes`，DB 该时刻**1 行**；`ffmpeg -i` = H.264 1920×1080 **11.36s**；告警图红框+红底“Class3”；从视频抽帧 OSD：0.1s=22:21:37 … 10.8s=22:21:47，告警图 OSD=22:21:44（约 7s 处，见“遗留”）；前端告警详情 `<video>` `readyState=4 duration=11.36` 无 error（Playwright）。
  - 合流/任务通道：Playwright 截图为合流通道 3 九宫格 9×“任务未配置”；展开任务通道只有 12 个已启动任务（DB 共 55 个，43 个已停止不显示）。
  - 集团安全云平台：`/channel/probe {"status":"ok","resolution":"1280x720"}`；建通道 `group` 后建任务启动，`task/list` health=ok 1280x720，预览抓帧为会议室画面、OSD 任务名正常；WS 抓帧 1.65s 内首帧；测试后已 stop 该测试任务（16/17 测试通道保留）。
  - 帧率（WS 15s 内）：all_1 9.83/9.90fps（p50 99~100ms）、测试_1 9.92fps、安全帽检测 9.83fps、14K 9.90fps；**4K HEVC（测试_3）与当时叠加测试任务时 720p HEVC 的 gcloud 任务只有 1~3.5fps**（日志 `decode gap 2~3.5s`、`jpeg truncated`，板子 2×4K HEVC+13 路满载，原有容量问题，见 KNOWN-ISSUES）。
  - 构建：`cmake --build build/aidetect -j8` → 通过；镜像 `aidetect:v1.4.68`（镜像内 aidetect 运行 12 任务，3 路 ISC connecting 属上游网络）。
- **遗留/注意**：① 告警图在片段里约 7s（不是正中）：解码/推理排队延迟使“内容时刻”晚于到达时刻约 2s；片段时长=配置 10s+关键帧对齐（11.36s），要严格 5/5 需要按延迟做负数偏置（`AIDETECT_ALARM_BIAS_MS` 目前只允许≥0）。② .NET 的 500 是插入后清理旧文件失败，故“上传失败”状态/清理逻辑仍可能要 .NET 侧修。③ 4K HEVC 解码能力（10~17fps，生产同测）仍在，硬性需求里的 10fps 对 4K 源无法保证。④ 集团平台 9193 是明文 HTTP，文档写 HTTPS；已兼容 https。⑤ 测试任务 `集团测试任务` 已停（可手动启动），通道 `集团测试通道` 保留。

### 迭代 115 — 2026-12-14 — 预览"只降不升"核对，修掉合流看客把单路缩到 640×360 的回退（v1.4.65）

- **问题**：实测各通道预览 JPEG 尺寸发现 测试_3（4K）、14K（720p）、25K（704×576）在合流墙也开着时
  单路只有 **640×360**。原因：合流直缩路径的判据用了"本 tick 单路是否到期"（`!want_single`），
  单路未到期的那一 tick 把交接帧缩成 640×360，而单路渲染以交接帧为源、**从不放大**，于是单路只能 640×360。
- **修复**：判据改成"是否真有单路观众"（`want_single_()` 的 demand），与到期无关。
- **核对结果（源 → 单路预览 JPEG 实测）**：

  | 源 | 预览 |
  |---|---|
  | 3840×2160 | **1920×1080** |
  | 2560×1440 | **1280×720**（整数倍限制，避免 0.75 倍花屏） |
  | 1280×720 | **1280×720**（原样） |
  | 704×576 | **704×576**（原样） |
  | 合流瓦片 | 固定 640×360 |

  结论：预览端**只降不升**成立；合流瓦片是固定画布（源小于 640×360 的情况才会在瓦片里被放大）。
- **另注**：核实时 测试_1 / 测试_2 处于 `connecting`（源是 10.10.206.107:8554 媒体服务器，会话被拒/受限），
  与本改动无关，建议下一轮单独排查。### 迭代 114 — 2026-12-14 — 预览"定时发布 + 丢旧帧"：节奏对齐生产（v1.4.64）

- **生产盒子实测（只读）**：预览也是"盒上解码 → JSON+base64 JPEG → `ws://<box>/video/`"，
  **不是压缩流直通**（`h265webjs`/ZLMediaKit 只用于告警回放）。它这路 4K 相机发的是
  **3840×2160 JPEG（1.3MB/帧）**，但只有 **2.0fps**（p50=463/p90=649/max=690ms，节奏均匀）；
  720p 5.1fps（201/227）；合流 10.0fps（100/106）。**它没有把 4K 砍到 1080p**。
- **改动**：
  1. **固定节拍发布器 `pub_loop`**（`task.hpp`）：每 tick 发最新渲染帧，与解码/渲染彻底解耦；
     tick 取 `max(100ms, 渲染间隔)`（50ms 量化 + 迟滞），源慢时跟随源、不伪造高帧率；
     只有 hub 里真有单路观众时才发。
  2. **WS 队列只留最新一帧**（`server.hpp`）：原来留 2 帧，慢客户端会背靠背收到两帧
     （实测间隔 43ms），现在旧帧直接丢。
  3. **合流/预览缩放直出**：只看合流时把 4K 直接缩到 640×360（原来先 4K→1080p 再 1080p→640×360，
     两次 VPP，第一次就 8.3MP），单看时仍 4K→1080p。
  4. 解码 UDP 缓冲做成可配（`AIDETECT_GW_DEC_BUFFER`，默认回到 2MB）。
- **实测（我们 /ws/frame，15 秒）**：

  | 通道 | 帧率 | p10/p50/p90/max | 结论 |
  |---|---|---|---|
  | 测试_1（1080p） | 9.67~9.93 | 100/100/103/151 | 10fps 稳定 |
  | 28K（720p） | 9.92 | 100/100/101/105 | 10fps 稳定 |
  | 合流 all_1 | 9.92~10.0 | 88/101/111/127 | 10fps 稳定 |
  | 测试_3（4K ISC） | 3.8 | 100/151/351/**501** | 无 >1.5s 停顿；对比生产 2.0fps、p50=463、p90=649、max=690 |

  修复前 测试_3：1.5fps、p50=178ms、p90=3.0s、max=5.7s（"停几秒再连播"）。
- **仍未解决**：测试_3 的 4K HEVC 解码只有 ~4-7fps（板子极限，生产盒子同测也只有 10~17fps 的
  解码能力），所以它的**内容**帧率仍低于 10fps；但节奏已稳定、不再快进。平台侧仍偶发
  `DESCRIBE 500`，触发网关重连（看门狗每 45~60s 重试）。### 迭代 113 — 2026-12-14 — 为什么生产盒子预览固定帧率而我们会"一卡一快进"（架构差异，v1.4.63）

- **证据（生产盒子只读检查，未改任何文件/配置）**：
  - 生产 `table_media` 里这路相机的 `MediaUrl` 与我们完全一样：
    `isc://…&streamType=0&protocol=rtmp&videotype=h264&transcode=1`；
  - 它实际建立的是 **RTMP 到 10.10.69.250:1935** 的连接（`ss` 里十余条 ESTAB），并自己在本机
    **监听 554 端口** 提供 RTSP 输出；前端资源是
    `h265webjs-v20220117.js` + `missile.js/.wasm`（**浏览器端 H.265 WASM 解码**）+ `ZLMRTCClient.js`
    （WebRTC 播放），另有 nginx。
  - 结论：**生产盒子的预览不靠盒子解码 4K**。它把压缩码流（RTMP→WebRTC/HTTP-FLV）转发给浏览器，
    由播放器（WASM H.265 + 媒体时钟）解码和控速——天然固定帧率、落后就丢帧，不会"快进"。
- **我们的架构**：盒子上的 VPU 解码 → 渲染成 JPEG → WS 推给前端，所以解码抖动会**直接反映**到画面；
  4K HEVC 在本板只有 10~17fps，且每帧还要 4K 缩放/拷贝，于是"停几秒→连播几帧"。
- **可选的补齐方向**（需要产品决策）：
  1. 小改：网关把 4K 解成 1080p@10fps H.264 再喂 SAIL（盒子侧固定节拍，分辨率 1080p）；
  2. 大改：引入压缩流直通（ZLMediaKit/WebRTC 或 HTTP-FLV + 前端 h265webview），与生产架构对齐，
     盒子不再承担 4K 解码，但前端与流媒体服务要重做；
  3. 回子码流 704×576。### 迭代 112 — 2026-12-14 — 告警框变蓝 / 测试_3 告警视频 0:00 / 4K 一卡一快进（v1.4.62）

- **告警图片变成蓝色（应为红色）**：`update_alarm` 里 `save_alarm()` 在
  `d.confirmed = st.confirmed; d.pending = !st.confirmed;` **之前**调用，告警那一帧的目标还是
  "pending"，`render_jpeg` 按 `(d.pending || !d.confirmed) ? 蓝 : 红` 画成了蓝色。
  修复：在确认分支里、`save_alarm()` 之前把该目标置为 `confirmed=true / pending=false`
  （重复上报分支同样处理），debug 触发后抓图确认框和标签牌都是**红色**。
- **测试_3 告警视频 0:00**：包头 ring 的切片起点落在 GOP 中间（日志 `keyframe=0`），
  HEVC 解码报 `could not find ref with POC 46`，`ensure_browser_mp4` 转码失败 → 保留 HEVC 源文件，
  浏览器 <video> 播不了 → 0:00。修复（`alarm_recorder.hpp`）：切片**必须从关键帧开始**
  （删掉"关键帧太旧就改用更近的非关键帧"的折衷），必要时把 pre-roll 拉长一个 GOP。
- **测试_3 "一卡一快进"**：实测预览 20 秒只有 30 帧（1.5fps），帧间隔 p50=178ms、p90=3035ms、
  max=5749ms，即"停几秒→再连播几帧"。原因叠加：
  1. 4K HEVC 本板解码只有 10~17fps（生产盒子 ffmpeg 同测亦然），而源是 25fps；
  2. 解码线程每帧还要做 4K→1080p 预览缩放与推理拷贝，VPU 饱和后整段卡住；
  3. ISC 平台侧当前对 测试_3 大量返回 `DESCRIBE 500`，网关反复重连，每次重连又带来一串突发帧。
  这三条都会让"帧率不稳定、忽快忽慢"，靠调度器/渲染侧无法根治。
- **待决**：测试_3 若要固定帧率，建议由网关把 4K 解码后转成 **1080p@10fps H.264** 再送 SAIL
  （帧率稳、无积压，分辨率 1080p），或回到 704×576 子码流；保持 4K 原生则只能是不稳定帧率。### 迭代 111 — 2026-12-14 — 告警视频只在一个通道有 / 单路与合流锁定 10fps（v1.4.61）

- **告警视频只有"数智技术中心_第二排"有**：
  - 该通道是普通 H.264 RTSP 相机，包头 ring 出片后直接上报，秒级完成；
  - 其它通道是 **HEVC**（测试_1 1080p HEVC、测试_3 4K HEVC）：`ensure_browser_mp4` 要把 HEVC
    片源**软件解码 + 硬件 H.264 编码**转码成浏览器可播的 MP4，10s 片段要 **~20 秒**；
  - 关键 bug：`finalize_video` 第二次被调用时 tmp 文件已被移到最终路径，代码只看 tmp，于是
    `dump file missing` → 用 `video=""` 上报，而视频其实就在最终路径上（08:38 测试_1 的实例）。
  - 修复：① tmp 缺失但**最终路径已有 >1KB 的视频**时视为成功（记 `alarm clip already at`）；
    ② 增加 `alarm clip rc=… ring=on/off multi= nodump=` 与 `finalize: tmp=… size=… final=…` 诊断；
    ③ 上报失败后台重试（迭代 109 已有）。
  - 验证（debug 触发）：安全帽检测 `clip rc=0 … size=3133218` → `video=yes`；测试_1
    `size=1214912` → 转码 21s → `bytes=394950` → `video=yes`。
- **单路 / 合流 10fps**：
  - 单路：`preview_interval_ms_` 66ms(15fps) → **85ms 目标 ≈ 10fps**；合流瓦片 `tile_interval_ms_`
    120ms(8.3) → **100ms(10fps)**；去掉"单路同时在看的瓦片降到 400ms"的折中，新增
    `AIDETECT_TILE_INTERVAL_MS`；
  - 调度器由 token bucket 改为**截止时间槽**（每 100ms 一个槽，允许 5ms 提前），源低于 10fps 时
    不补帧、跟着源帧率；
  - 实测：合流 `fps=10.0`；单路 测试_1 `9.5`、安全帽检测 `8.7~9.6`（单路渲染 ~27ms/帧，
    约 5~14% 的到期帧在 worker 内被合并/放弃，故目标槽取 85ms 补偿）。
- **生产盒子对照（本轮未完成）**：仅做了只读检查（`/data/app`、`alarm.db` 的
  `table_alarm_row`），未取到其预览帧率实现；反编译核对留待下一轮。### 迭代 110 — 2026-12-14 — 测试_3 固定 4K（清晰优先，不再自动降清晰度）（v1.4.60）

- **决定**（用户选定"B. 固定 4K"）：测试_3 只用配置的 `streamType=0`（4K HEVC 25fps），
  **不再回退到 `streamType=1`（704×576）**；需要旧行为时设 `AIDETECT_ISC_STREAM_FALLBACK=1`。
- **改动**（`task.hpp::start_isc_gateway`）：候选序列只保留"配置协议/配置码流 + 另一协议的同码流"，
  跨 streamType 的回退改由环境变量控制（默认关）。这样 4K 打不开时通道会保持重连，
  而不是静默变成 704×576，清晰度不再忽高忽低。
- **验证**：重启 测试_3 后 `resolution=3840x2160`，日志 `isc candidate rtmp streamType=0` →
  `no video` → `rtsp streamType=0` → `decoder opened shape=1,3,2160,3840`；不再出现 704×576。
- **仍然存在的上游问题（不是我们能修的）**：平台这路 4K HEVC 经常**缺参数集**起流，
  网关日志 `[hevc] PPS id out of range: 0`，SAIL 解不出帧 → 通道会卡住/重连；
  并且 4K HEVC 在本板实测只有 10~17fps（生产盒子的 ffmpeg 同测也只有 10~17fps），
  无法 25fps 实时。当前表现：4K 能起时出画面（~10fps 级别），参数集缺失时黑屏重连、
  看门狗每 45~60s 重试。
- **后续可选**（任选其一，均需产品确认）：
  1. 让平台侧确认这路 4K 的 SDP/参数集（VPS/SPS/PPS）并修好；
  2. 改由网关把 4K 解码后转成 1080p@~10fps 的稳定流（清晰度高于 704×576、帧率稳定，但上报分辨率是 1080p）；
  3. 回到子码流 704×576。### 迭代 109 — 2026-12-14 — 告警视频缺失（报告 500 不重试）+ 测试_3 4K HEVC 能力测量（v1.4.59）

- **现象**：① 最近的告警事件没有告警视频；② 测试_3（ISC 4K）合流/单通道"一下卡顿一下流畅"。
- **告警视频定位**：
  - `tb_alarm` 里 12-13 17:01 之后的行 `video_path` 为空，但**磁盘上视频文件存在**
    （如 `20261213_170100.mp4` 1.1MB、`20261213_172754.mp4` 4.4MB）；
  - aidetect 日志：17:01:04 `packet ring clip frames=249 duration_ms=9920`、17:01:10
    **`alarm report failed: status=500`**（.NET 返回 500），17:01:22 又一次上报成功——但
    那一次是"无视频"的失败路径上报，于是库里只有图片没有视频；
  - 结论：**.NET 偶发 500 时我们不重试**，带视频的那次报告就丢了；而且失败路径会立刻用
    `video=""` 再报一次，把"无视频"的告警记录落库。
- **修复**：
  1. `report_alarm` 第一次失败后**后台重试 3 次**（0.8/1.6/2.4s 退避，detach 线程，不阻塞推理），
     日志打印 `video=yes/NO`；
  2. `finalize_video` 成功时打印 `alarm clip ready <path> bytes=N`，便于和上报日志对齐；
  3. 用 `/debug/trigger_alarm` 做端到端验证：`ALARM …` → `alarm clip ready … bytes=367266` →
     `alarm reported: … video=yes`，DB 行 `video_path` 指向真实文件（exists=True）。
     测试产生的告警行/文件已清理。
- **测试_3 4K 测量（重要结论）**：
  - 该相机平台只提供两路：`streamType=0` = **HEVC 3840×2160@25fps**，`streamType=1` = **704×576**；
    `transcode=1` 对该相机无效（多种组合都回 4K HEVC）；
  - 用硬件解码实测这路 4K HEVC：**ffmpeg 只有 10~17fps（0.5~0.9× 实时）**；把 测试_3 停掉再测
    仍只有 10~13fps；**在生产盒子（207.46）上用它的 ffmpeg 测同一路也只有 10~17fps** ——
    说明这块板子的 HEVC 4K 解码本身就做不到 25fps；
  - 我们的任务实际只有 ~0.4fps（日志 `decode gap 2023~3547ms`）并会停死，因为解码线程
    每帧还要做 4K→1080p 预览缩放 + 4K 推理拷贝，VPU 一饱和就阻塞数秒；看门狗现在能自愈，
    但表现就是"一下卡顿一下流畅"；
  - 另外网关日志出现 `[hevc] PPS id out of range: 0`：平台这路 4K HEVC 有时从中途起流、
    缺 VPS/SPS/PPS，SAIL 直接解不出来（任务停在 connecting，看门狗反复重连）。
- **候选流回退是"分辨率忽高忽低"的直接原因**：`start_isc_gateway` 会按
  `[配置 streamType] → 另一 streamType` 依次尝试；4K 打不开（PPS 错/无视频）时就退到
  `streamType=1` 的 **704×576**，于是同一路一会儿 4K（卡顿）一会儿 704×576（流畅）。
  实测：停/启 测试_3 后它落到 704×576，`health=ok`、帧率正常（00:42 日志 `res=704x576`）。
- **待决**：4K 与流畅不可兼得时选哪条路（见 README「下一步」）：子码流 704×576 换流畅、
  保持 4K 接受 ~10fps+偶发重连、或推动平台提供 1080p 转码。### 迭代 108 — 2026-12-13 — 合流某格"任务未配置"与画面来回闪：瓦片过期判定每帧都生效（v1.4.58）

- **现象**：合流墙上一格在黑色"任务未配置"和正常画面之间反复闪。
- **定位**：抓 40 帧合流画面逐格统计亮度，发现 14K（格2）和 测试_3（格9）在"黑"和"画面"之间跳；
  这两路 `statusCards=0`（没有状态卡），所以黑帧来自**我自己在迭代 102 加的"瓦片超过 2 秒
  不更新就画占位"逻辑**：它在**每一次合成**都做判定，而 4K/重载通道的瓦片渲染偶尔一次就要
  2~3.5s（测试_3 日志 `decode gap 3239ms`），于是被反复打回占位。
- **改动**（`server.hpp`）：把过期占位判定改为**只在收到新观众（was_active false→true）的第一帧**
  生效，阈值放到 5s：既保留"切回合流不显示几分钟前的旧网格"的原意，又不会因为某一路瓦片偶尔
  慢一次就闪成黑屏。
- **验证**：部署后重新抓 40 帧（约 4 秒）逐格统计：
  - 14K 只有第 0 帧是占位，其余 39 帧都是画面；
  - 测试_3（4K）只有前 6 帧（约 0.6s，等它下一块瓦片）是占位，其余 34 帧都是画面；
  - 3 个 `connecting` 通道（25K/预制区/排水渠1）保持黑底状态卡，属正常离线提示。
  修复前同样统计是"黑/画面"随机穿插（测试_3 40 帧里 10 帧黑）。### 迭代 107 — 2026-12-13 — 测试_3（ISC）只有 704×576 而生产是 3840×2160：要了转码流而非主码流（v1.4.57）

- **现象**：测试_3 的 ISC 流在 Web 预览里是 704×576，生产盒子上同一路是 3840×2160。
- **根因**：`.NET` 下发的 isc:// URL 带的是**给 Web 播放器用的预览参数**
  `streamType=0&protocol=rtmp&videotype=h264&transcode=1`。ISC 平台看到 `videotype=h264+transcode=1`
  就返回**转码后的 H.264 预览流**，其转码预设只有 704×576；生产盒子用的是不转码的主码流。
  用同一套 ISC `previewURLs` 接口实测（10.10.69.250）：

  | 请求参数 | 返回流 |
  |---|---|
  | `protocol=rtmp, videotype=h264, transcode=1`（我们的 URL） | 转码流 **704×576** |
  | `protocol=rtsp, transcode=0`（不转码） | **hevc 3840×2160** ✅ |
  | `protocol=rtmp`（无 transcode） | 本机到 1935 无路由，打不开 |

- **改动**（`isc.hpp`）：新增**原生码流模式**（默认开，`AIDETECT_ISC_NATIVE=0` 可关）：
  解析 isc:// 后丢弃 `videotype`、强制 `transcode=0`、协议强制 `rtsp`
  （可用 `AIDETECT_ISC_NATIVE_PROTOCOL` 覆盖），即向平台要"不转码的主码流"。
- **验证**：
  - 测试_3 `/task/list` 分辨率从 **704×576 → 3840×2160**（`decoder opened shape=1,3,2160,3840`），
    预览抓帧为 1920×1080（4K 源），画面细节明显变清晰，帧率/健康正常；
  - 其它 ISC 通道实测原生分辨率：28K / 14K 本就是 1280×720（不受影响），25K/预制区/排水渠1
    当前平台侧 previewURL 池繁忙（`missing data.url`），与本改动无关，恢复后按 4K/原分辨率接入；
  - 12 任务 loadavg ≈2.0~2.9，无 VPU 报错。
- **注意**：切到原生码流后 4K 通道解码量上升（测试_3 从 0.4MP 变 8.3MP），已确认盒子余量足够；
  若某路原生码流过大，可对单路设 `AIDETECT_ISC_NATIVE=0` 或换子码流。### 迭代 106 — 2026-12-13 — 测试_1/2（RTSP）反复"视频流卡住"：解码线程停死 + 看门狗无法自愈（v1.4.55）

- **现象**：测试_1（rtsp://10.10.206.107:8554/live/…2057_0，HEVC 1080p24）与 测试_2
  （同一媒体服务器 …1763_0，H.264 720p25）在 Web 实时预览里反复显示"视频流卡住"；
  生产盒子（10.10.207.46）看同样两路一直流畅。
- **排查证据**：
  1. 源没问题：从我们盒子对 测试_1 连续拉流 5 分钟，文件字节数每 10s 稳定增长
     （~52-78KB/10s，共 17MB），无中断；生产盒子上这两个流是 **2 条 TCP 会话**到
     10.10.206.107:8554，稳定在线。
  2. 我们侧：ffmpeg 网关进程活着，但任务 `frames` 完全不再增长、`health=stalled`；
     此时 `ss -unm` 里 **22000~23000 段没有任何 UDP socket** —— 解码器的 udp 口都没绑，
     说明解码线程既不在 `read()`，也没走到 `open_decoder` 成功那一步，是**卡在
     Decoder 构造/decode_hw_mutex** 里；因此网关重启也救不回来。
  3. 旧看门狗救不了：
     - `if ((stalled||never) && !gateway_pid_.empty())`：网关一停 pid 被清空，之后
       **永远不会再触发**；
     - 流监督器 `supervise_stalled_tasks` 的 `stuck_ms` 默认 15 分钟，且 `fails>=1`
       就**再也不重建该通道** → 卡死后只能等人工/容器重启。
  4. 触发原因（上游）：该媒体服务器对同一路 RTSP 有**并发会话限制**（生产盒子长期占 1 条），
     我们的网关重连时多次收到 `method DESCRIBE failed: 404 Not Found`（14:08 日志、以及
     我在网关在线时并发探测同样 404），ffmpeg 一旦连不上就退出/空转，解码器随即停死。
- **改动**（`task.hpp` + `server.hpp`）：
  1. 帧看门狗不再要求"网关 pid 非空"：网关缺失也按退避重启，并**从看门狗里直接重新拉起网关**
     去喂数据（日志 `gateway missing … started to unblock decoder`）；
  2. 任务侧新增"自愈请求"：**曾经出过帧**的通道连续 3 分钟无帧（`stall_since_ms_`）→ 置
     `self_restart_request_` 并打日志（从没出过帧的死上游不触发，交给网关退避重连，
     避免无谓重建/泄漏）；
  3. 管理器在 2s 巡检里处理该请求：`stop()+start()` 重建任务（与既有 supervisor 同路径，
     join 在 detached 线程里），全局 30s 一次、单任务按 **5/10/20/40/60 分钟**递增冷却，
     任务恢复健康（帧龄 <30s）即清零计数 —— 既保证卡死能自愈，又不会对真正掉线的上游
     反复建解码器（dmabuf 泄漏）。
- **验证**：
  - 杀掉 测试_1/2 的 ffmpeg 网关（模拟上游拒绝）：看门狗在 45s 后打印
    `frame watchdog: no frame for 45s, restart gateway` → `gateway missing` →
    `gateway started to unblock decoder`，新网关进程出现；
  - 部署新版本后连续监控 **6 分钟**：两路都是稳定 **25fps**（每 15s +373~379 帧）、
    `health=ok`，不再出现 90 秒必卡的现象（此前每次启动约 90s 就停死）；
  - 12/12 任务健康（含 9 路其它通道）。
- **建议（上游侧）**：这两路是"平台按需转发"的流，生产盒子是主要 RTSP 客户端；若要彻底消除
  会话争抢，最好把测试通道改走平台 ISC/RTMP 源，或让平台把该流的并发会话数放开。### 迭代 105 — 2026-12-12 — 抽烟打电话卡片参数与参考不一致（缺手部/嘴部/烟头尺寸，多了 conf/exceed）（v1.4.54）

- **现象**：编辑任务页「抽烟打电话检测」卡片是 `模型过滤阈值 0.40 / 抽烟阈值 0.50 / 打电话阈值 0.50 /
  玩手机阈值 0.50 / NMS 0.70 / 触发人数 1 / 抽烟持续 1.00 / 打电话持续 10 / 玩手机持续 10 /
  上报间隔 0`；aibox-model-web 是 `玩手机 0.32 / 手部 0.33 / 嘴部 0.34 / 打电话 0.31 / 抽烟 0.30 /
  烟头尺寸上限 0.15 / NMS 0.70 / 各确认时长 / 上报间隔 / 三个开关`。
- **内部逻辑（已对齐，无需改）**：`postprocess_behavior` 用五个部件类的**各自阈值**
  （`people_phone/hand/mouth/call/ciga_threshold`）+ `cigarette_size_percent` 过滤 + 逐类 NMS；
  确认时长走 `smoking_max_sec / calling_max_sec / playing_max_sec`；三个开关走
  `behavior_enable_*`。**behavior 分支不使用 `conf_thresh` / `exceed_num`**（代码确认），
  所以卡片上这两项是多余的。
- **改动**：
  1. 前端 `algoConfigCatalog.ts`：按参考的 14 项重排 —— 玩手机 0.32 / 手部 0.33 / 嘴部 0.34 /
     打电话 0.31 / 抽烟 0.30 / 烟头尺寸上限 0.15（0.01..1，步 0.01）/ NMS 0.70 /
     抽烟确认时长 1.0 / 打电话 10 / 玩手机 10（0..60，步 0.5）/ 上报间隔 0（0..600，步 5）/
     启用抽烟检测 / 启用打电话检测 / 启用玩手机检测；删除 conf_thresh、exceed_num；
  2. `.NET` `tb_algo_config`（备份 `data.db.bak_iter105`）：补齐 `smoking_max_sec`、`repeat_sec`，
     五个阈值改成参考默认值与范围（0.05..0.99 步 0.01），名称改为参考口径
     （手部阈值/嘴部阈值/烟头尺寸上限/抽烟确认时长…），软删 conf_thresh、exceed_num。
- **验证**：
  - 真浏览器读「抽烟打电话检测」卡片 DOM：`0.32 / 0.33 / 0.34 / 0.31 / 0.30 / 0.15 / 0.70 /
    1.00 / 10.00 / 10.00 / 0` + 三个开关，标签为参考的 14 项；
  - `.NET` `/api/AlgoConfig/GetAlgoConfigPage` 同样返回这 14 项（无 conf_thresh/exceed_num）。
- **注意**：页面需强刷；老任务 valueConfig 里的 conf_thresh/exceed_num 保存一次即被新目录覆盖，
  C++ 对 behavior 不使用这两个键，无影响。### 迭代 104 — 2026-12-12 — 测试_1「完全检不出人」：热更新路径漏了 people 底座（v1.4.53）

- **现象**：测试_1（现场 RTSP，凤凰咀-大门）画面里明明有 4~5 个人，却连一个蓝框都没有。
- **定位（日志证据）**：
  1. 12:38:33~41 底座是正常的：`base run spec=people deep=1 conf=0.5`、`base people deep=1 boxes=4 best=0.80`；
  2. 12:38:42 出现 `hot config applied models=1`（用户在界面上保存了任务）→ 之后
     `detect round models=1 base=0 all=0`，模型列表只剩 `people_gather`，人形底座 `people` 没了；
  3. 也就是说：**任何一次任务保存（热更新）都会把聚集任务的 people 底座弄丢**，
     而重启进程后（构造路径）又是好的——所以"重启就好、一保存就坏"。
- **根因**：`apply_pending_config()`（热更新）复制了一份建模型逻辑，`need_people` 的判定
  **漏了迭代 101 新增的 `people_gather` 规则**；构造路径有、热更新路径没有 → 两条路径漂移。
- **改动**：把"哪些算法需要人形底座"收敛成一个共用函数
  `Task::models_need_people()`（AttrClassifier / YoloV10Crop / BoatLifeJacket / YoloV5Crop /
  `people_gather`），构造与热更新都调用它，杜绝再次漂移。
- **验证**：
  - 重启后 9/9 任务 `models people_gather,people`；
  - 用 `/task/reload_config` 主动触发 测试_1 热更新：`hot config applied models=2`，
    随后 `base run spec=people deep=1` 持续出现（修复前是 models=1、base=0）；
  - 同期 测试_3（文件）`base people deep=1 boxes=9~17 best=0.84`，聚集框正常；
  - 测试_1 当前时段画面本身已没人（13:05 抓帧为空白停车场），有人时日志给出
    `base people deep=1 boxes=N best≈0.75~0.88`；
  - 顺手把 测试_1 任务的 `enable_people_deep_mode` 置 1（与参考默认一致，1080p 远景小人更易检出），
    DB 备份 `data.db.bak_iter104`。
- **经验**：新增"某算法需要底座/依赖"的规则时，必须同时改构造与热更新两条路径（已收敛为共用函数）。### 迭代 103 — 2026-12-11 — 人员聚集卡片参数仍是旧五项：卡片参数来自前端目录而非 .NET（v1.4.52）

- **现象**：编辑任务页「人员聚集」卡片仍是 `置信度 0.30 / NMS 0.70 / 触发人数 3 / 持续确认 3.00 /
  上报间隔 0`，而 aibox-model-web 是 `聚集人数阈值 3 / 聚集框扩展比例 2.50 / 持续确认 5.00 / 上报间隔 30`。
- **根因**：卡片参数的表单不是读 `.NET` 的 `tb_algo_config`（那里迭代 101 已改对，API 验证为
  2.5/3/5/30），而是读前端常量 `web/src/constants/algoConfigCatalog.ts`。迭代 101/102 只改了
  DB 和卡片说明文字，**没改前端目录里 people_gather 的 params**，所以页面仍是旧的五项、
  默认值仍是 3s/0。
- **内部对齐情况（回答"内部逻辑对齐了吧"）**：C++ 侧早已对齐 —— `common.hpp` 解析
  `cluster_width_expand_ratio / cluster_people_threshold / keep_sec / repeat_sec`，
  `task.hpp` 的 `_run_people_gather` 与参考逐步一致（正方形候选区、贪心聚类、并集框、
  `keep_sec` 5s 兜底），实测 `groups=1 boxes=1 ratio=2.5`。**只差 Web 端这张卡片的参数定义**。
- **改动**：`algoConfigCatalog.ts` 的 `people_gather` params 改为参考的四项：
  `cluster_people_threshold(聚集人数阈值, 1..30, step1, 3, 人)`、
  `cluster_width_expand_ratio(聚集框扩展比例, 1..5, step0.1, 2.5, 倍)`、
  `keep_sec(持续确认, 0..30, step0.5, 5.0, 秒)`、
  `repeat_sec(上报间隔, 0..600, step5, 30.0, 秒)`；删除 conf_thresh/nms_thresh/exceed_num。
- **验证（真浏览器）**：打开 `/bi/task-management/edit`，读取「人员聚集」卡片 DOM：
  `聚集人数阈值(人)=3 / 聚集框扩展比例(倍)=2.50 / 持续确认(秒)=5.00 / 上报间隔(秒)=30`，
  与参考截图完全一致；安全帽（旧 4 类）卡片为 `0.80/0.70/1/5.00/30/0.70`。
  保存时 `collect()` 会按新 code 生成 valueConfig（含人员底座字段），aidetect 直接消费。
- **注意**：老任务的 valueConfig 里可能残留 conf_thresh/nms_thresh/exceed_num，保存一次即被
  新目录覆盖；C++ 对聚集不使用这些键，无影响。页面需强刷（Ctrl+F5）。### 迭代 102 — 2026-12-11 — 「安全帽检测（旧 4 类）」从编辑任务页消失：前端按参数 code 反推算法失效（v1.4.51）

- **现象**：编辑任务页的算法卡片里没有「安全帽检测（旧 4 类）」（其它 5 个都在）。
- **根因**：`.NET` 的 `GetAlgoModeDropdown` 只返回 `{id,name,authorizationStatus}`，**没有 code**；
  前端 `AlgoConfigCards.inferAlgoCode()` 靠「DB 参数 code 特征」反推算法 code：
  `has(/^helmet_3cls_no_helmet/) -> 'helmet'`。迭代 101 为了和参考实现同 key，把 DB 里这三个
  参数改名成了 `conf_thresh / keep_sec / repeat_sec`，于是这条特征匹配不上，名称兜底表里也没有
  「安全帽检测」→ 返回空 code → 卡片被过滤掉。（`.NET` 下拉本身仍返回「安全帽检测」，已用
  mint 的 token 调 `/aibox/api/AlgoMode/GetAlgoModeDropdown` 验证。）
- **改动**（前端）：
  1. `AlgoConfigCards.vue`：`LEGACY_NAME_CODE` 增加 `'安全帽检测' -> 'helmet'`；
     并新增特征兜底 `crop_ratio + conf_thresh 且非 vest/V3 -> helmet`（老库里仍是
     `helmet_3cls_*` 时原规则继续生效）；
  2. `constants/algoConfigCatalog.ts`：「安全帽检测（旧 4 类）」的参数 code 改为参考同 key
     （`conf_thresh / nms_thresh / exceed_num / keep_sec / repeat_sec / crop_ratio`）；
     「人员聚集」的说明文字改为参考的聚类描述（原文写的是“数画面里的人数”）。
- **验证**：
  - 用 `appsettings.Production.json` 里的同一个 SecurityKey mint `.NET` token，直接调
    `/aibox/api/AlgoMode/GetAlgoModeDropdown` → 列表含「安全帽检测 ffbb0c8a…」；
    `/aibox/api/AlgoConfig/GetAlgoConfigPage` → 人员聚集 4 项（2.5/3/5/30）、
    安全帽检测 6 项（0.8/0.7/1/5/30/0.7）；
  - 真浏览器（Playwright，注入 `auth-store` + mock UserInfo）打开 `/bi/task-management/edit`：
    6 张算法卡片全部出现，含「安全帽检测（旧 4 类） minor 5」，人员聚集说明为新文案；
    截图 `docs/assets/iter102_edit_task_cards.png`；
  - 前端推理单测：helmet/vest/helmet_v3/people_gather 分别推出正确 code。
- **注意**：页面需要强刷（Ctrl+F5）加载新包（`Index-DB5HP1bl.js`）。### 迭代 101 — 2026-12-11 — 人员聚集"一个框都没有"根因：只加了聚集运行时、没加人形底座（v1.4.50）

- **现象**：测试通道的「人员聚集」任务画面里**人形框和聚集框都没有**；aibox-model-web 同一个视频
  能正常显示聚集人物；另外算法配置页里「人员聚集」的参数与参考不一致；「安全帽检测（旧 4 类）」
  的参数也要复查。
- **根因（代码）**：`build_models` 只在需要裁剪类算法（V3/boat/behavior）时才 `add_base("people")`。
  「人员聚集」在参考实现里是 `"base": "people"` —— **它自己没有模型**，只对底座人形框做聚类；
  我们的任务里却生成了一个 `people_gather` 运行时、又从不加底座（`need_people=false`），于是：
  - 底座没人跑 → `persons` 为空 → 聚类无输入 → 一个聚集框都没有；
  - 底座人形框也不存在 → 连蓝色人形框都没有。
- **根因（标签）**：`display_label_for` 把 `ModelType::YoloV5` 一律当行为模型，用行为开关拼出
  "抽烟/打电话/玩手机"，聚集框的标签因此是错的。
- **根因（参数）**：`.NET` 的 `tb_algo_config`（算法配置页数据源）里 people_gather 是
  `cluster_width_expand_ratio=1.2 / 聚集系数 / conf_thresh 0.3 / nms_thresh 0.7`；参考是
  `cluster_people_threshold 3 / cluster_width_expand_ratio 2.5 / keep_sec 5 / repeat_sec 30`，
  没有 conf/nms。测试任务的 valueConfig 也带着 ratio=1.2、keep_sec=3，聚集框明显偏小。
  安全帽（旧 4 类）页面是 `helmet_3cls_no_helmet_threshold 0.7 + conf_thresh 0.3 + nms`，
  参考是 `conf_thresh 0.80 未佩戴阈值 / nms 0.70 / exceed 1 / keep 5 / repeat 30 / crop_ratio 0.70`。
- **改动**：
  1. `task.hpp`：`need_people = true`（含 people_gather）→ 聚集任务自动挂上 people 底座；
  2. `task.hpp`：`display_label_for` 只对 `YoloV5Crop`/behavior/smoking_call 拼行为标签，
     聚集框恢复 `人员聚集`；
  3. `task.hpp`：聚集 `keep_sec` 兜底 3s → **5s**（参考默认）；helmet 支持用 `conf_thresh`
     作为未佩戴阈值（attr_thresh 未配置时）；
  4. `server.hpp` `/algorithm/list`：people_gather 参数改为
     `cluster_people_threshold(3) / cluster_width_expand_ratio(2.5) / keep_sec(5) / repeat_sec(30)`；
     helmet 改为 `conf_thresh 0.8 未佩戴阈值 / nms 0.7 / exceed 1 / keep 5 / repeat 30 / crop_ratio 0.7`，
     名称改「安全帽检测（旧 4 类）」；
  5. `.NET` DB（备份 `data.db.bak_iter101`）：
     - people_gather：ratio 1.2→**2.5**、名称/范围改正，新增 keep_sec 5 / repeat_sec 30，
       删掉 conf_thresh/nms_thresh；14 个任务的 valueConfig 同步（ratio 2.5 / keep 5 / repeat 30）；
     - helmet：`helmet_3cls_no_helmet_threshold→conf_thresh 0.8(未佩戴阈值)`、
       `..._sec→keep_sec 5`、`..._alarm_sec→repeat_sec 30`，`nms 0.7 / exceed 1`，
       新增 `crop_ratio 0.7`，删掉旧的 conf_thresh 0.3。
- **验证**：
  - 启动日志：9 个任务模型变成 `people_gather,people`，`people base conf=0.500000 deep=1`；
  - 运行日志：`people_gather groups=1 boxes=1 min=3 ratio=2.500000` 持续输出；
  - 视觉：测试_4（1280x720）红色「人员聚集」框套住 3 名工人 + 蓝色 1px 人形框；
    参考 aibox-model-web 播**同一个文件**（`cmp_gather.mp4`）同帧只测到 2 人（阈值 3 未触发）——
    同一帧检测数略差属模型差异，逻辑/参数已一致（ratio 2.5 / keep 5 / repeat 30 / 无 conf-nms）；
  - `/task/list` 9/9 ok，gapMs 与片源帧率一致，无 ERROR/VPU 报错，loadavg≈5.8（deep 4 块推理）；
  - 算法配置页数据（tb_algo_config）：people_gather 4 项、helmet 6 项，与参考 algorithms.py 同名同值。
- **部署**：`docker stop -t 5` → `docker cp` → `docker start`（重启后从 .NET 重新拉取任务配置）。### 迭代 100 — 2026-12-11 — 页面"过一会儿就卡死、刷新才恢复"：前端自愈看门狗（v1.4.49）

- **现象**：Web 实时预览跑一段时间后画面停住，刷新浏览器立刻恢复，过一阵又停；后台检测/告警一直正常。
- **定位**：
  1. 后台确实正常（12/12 任务、合流 10fps、帧龄恒定），问题在前端页面。
  2. 页面当时有三条"永久卡死"路径，且都只能靠刷新恢复：
     - **半开连接**：WiFi 漫游/休眠后 TCP 静默死亡，浏览器不触发 `onclose`，
       `readyState` 仍是 OPEN，页面不再收到帧也永不重连；
     - **解码悬挂**：`createImageBitmap()` 若一直不 settle，`decoding` 永远是 true，
       后续帧只进 pending 不落画；
     - **重连放弃**：`maxReconnectAttempts=5`，25s 内失败 5 次就彻底放弃
       （`BaseWebSocket` 还会和页面自己的重连逻辑各开一条 socket）。
  3. 旧包还会在页面隐藏时发送 `pause`（服务端日志大量 `ws subscribe: pause`），
     如果恢复时没补发当前通道，服务端就一直不推流 —— 也是一个"刷新才好"的来源。
- **改动（前端为主）** `usePreviewWebSocket.ts`：
  1. **帧看门狗**：连接 OPEN 且本连接已收到过帧的情况下，5s 无帧 → 主动关闭重连；
  2. **解码看门狗**：单次 `createImageBitmap` 超过 3s → 重置解码管线；
  3. **无限重连**：1/2/5/10/15s 退避、成功即复位，不再 5 次放弃；`autoReconnect: false`
     交给 hook 统一管理（避免双 socket）；旧实例的 onclose 用实例身份判断，不会多开一条；
  4. **唤醒即自检**：`visibilitychange`（可见）、`focus`、`pageshow`、`online` 时若画面已超 2s
     未更新 → 重建连接；
  5. **时钟基准滚动**：帧龄闸门的基准每 30s 重估，避免盒子校时/电脑休眠造成"所有帧都被判过期"
     的永久冻结；
  6. 页面左上角显示"连接中断，正在重连…"，不再让用户面对一张静止画面。
- **改动（服务端）** `server.hpp`：WS 会话记录客户端最近消息时间；发送线程每秒检查，
  120s 没收到客户端消息（页面每 30s 发 heartbeat）就关闭会话，释放预览需求与线程
  （半开连接的幽灵会话以前会一直让任务空转渲染）。
  注：beast 的 `expires_after` 只对异步读生效，同步 `ws_.read` 上无效，所以用发送线程侧检查。
- **验证**：
  - 浏览器真机脚本复现"静默断流"：t=8s 让服务端停止推流（订阅 pause）→ t=13s 看门狗自动重连
    → 14s 起恢复 10fps，且只重连一次（无重复 socket）。
  - 服务端：连接后不再发任何消息，120s 被关闭并 `preview demand -1`（日志
    `ws session idle (no client message for 120s)`）。
  - 部署后 12/12 任务 ok、合流 10fps、帧龄恒定。
  - 前端构建通过、nginx 已切到新包（`Index-BHRQFdvJ.js`）。
- **遗留**：真正"半开 TCP"无法在本机复现；已用"断开重连 + 唤醒自检"覆盖该场景。
- **部署**：前端 `npm run build` + `dist` 备份切换；后端 `docker stop -t 5` → `docker cp` →
  `docker start`（不要用 `docker restart`）。### 迭代 99 — 2026-12-11 — 单通道"越看越卡/时间差越来越大"根因：预览 LK 把解码线程拖到 4fps（v1.4.48）

- **现象**：合流通道实时流畅；切到某个任务通道（安全帽检测）后画面卡顿，且与现实的
  时间差越来越大；切回合流后发现合流画面"从旧时间点快速播放追上实时"（像是积压帧在补播）。
- **定位过程（206.25 实测）**：
  1. 服务端每会话队列只留 2 帧（drop-old），聚合器只保留 latest，`publish` 只发给当前
     `task_id` 匹配的会话 —— **服务端不可能积压**；WS 抓帧显示帧龄恒定（±10ms）。
  2. 用真浏览器（Playwright + 相同 client 逻辑）复现切换：单通道只收到 **3fps**，
     合流 10fps，帧龄不变。
  3. `/task/list` + 新增的 `pv stats` / `pv worker` 探针：解码 **4fps**（gapMs 230~280ms）、
     渲染 4/s、worker 只忙 15%。
  4. `preview path track_ms=236~264ms` —— 真相：单通道预览的 **LK 光流跟踪跑在解码线程**上
     （2560→1280 VPP 缩放 + BGR 转换 + `clone()` 全图拷到 CPU + cvtColor + LK），
     一开单通道就把解码从 25fps 拖到 4fps → 解码器/网关输入积压 → 画面越来越落后；
     关掉单通道后解码恢复 25fps，积压被快速消化 = 用户看到的"加速补播"。
- **改动**：
  1. `task.hpp`：**LK 跟踪默认关闭**（`AIDETECT_PREVIEW_LK=1` 可开）。参考实现
     （aibox-model-web）本来就没有光流，只有 3Hz 检测框；"目标框保持 1.5s"从只对文件通道
     扩展到所有通道，避免 3Hz 框闪烁。`track_ms` 从 236~264ms 降到 **0~6ms**。
  2. `task.hpp`：预览缓冲从双缓冲乒乓改为**三缓冲合并**（decode 线程不再因 worker 忙就丢帧，
     而是写空闲缓冲后发布 pending；worker 永远渲染最新的那一帧）；RTSP 相机是突发送帧
     （一口气 10 帧再停），旧的"忙就丢"导致每个突发只渲染 1 帧（~4fps）。
  3. `task.hpp`：单通道加 token 上限 4（原 2），允许一个突发内多渲染几帧；
     单通道被观看时该任务的合流瓦片预算降到 400ms（不再"两个都到期就丢掉瓦片"，
     否则瓦片会冻结 —— 实测切回合流时瓦片停在 10 秒前）。
  4. `server.hpp`：瓦片记录更新时间，**超过 2s 的瓦片不再画进合流**（画"任务未配置"占位），
     避免切回合流时先看到几分钟前的旧画面。
  5. **前端** `usePreviewWebSocket` / `baseWebSocket` / `current-preview`：
     - 切换通道改为**断开旧连接、用新 key 建新连接**（旧 socket 里可能残留浏览器/TCP 缓冲）；
     - 新增**相对帧龄闸门**：以本次连接见过的最小帧龄为基准，超 2s 的帧直接丢弃
       （防止任何积压被"快放"出来）；
     - `BaseWebSocket.connect()` 先关掉旧 socket（旧代码直接覆盖 `this.ws` 会泄漏连接，
       服务端过期会话会一直占着 `all_N` 的需求位）。
- **验证**：
  - 安全帽检测单通道：解码 **25fps**（gapMs 40）、渲染 11~15/s、WS 收到 **12.9fps**
    （修前 3.0fps）；播放 10s 后帧龄不增长。
  - 合流：10fps，帧龄恒定；瓦片 OSD 3 秒内前进 5 秒（在播放，不是冻结）。
  - 切换测试（merge→single 12s→merge）：切回后首帧帧龄与切走前一致（无积压），
    瓦片在 1 帧内更新。
  - 12/12 任务 ok，`trackMs` 0~6，`loadavg≈3.1`，无 ERROR/VPU 报错。
  - 文件通道单通道仍是 13~14fps，抽烟"手拿烟"部件框正常。
- **注意**：安全帽检测那台相机自身的 OSD 时钟比盒子慢约 10s（盒子上单通道和合流瓦片
  都差同样的 10s，属相机时钟问题，不是链路延迟）；不能用它的 OSD 判断时延。
- **部署方式（已验证不卡死）**：`docker stop -t 5 aidetect; docker cp <bin> aidetect:/app/aidetect;
  docker start aidetect`。直接 `docker restart` 仍可能因 D 状态线程挂死（KI-069）。

### 迭代 98 — 2026-12-10 — 抽烟部件框根因（alpha 1.0→1/255）+ 参数对齐 + MP4 实时播放（v1.4.46/47）

- **需求**：
  1. 图1（我们）检测框里的“小蓝框”是错的，图2（aibox-model-web）才对；把抽烟/打电话/玩手机
     完全对齐，再复查其它算法；
  2. 合流通道画面与现实同步，单任务通道画面时间慢几秒；查两者实现差异并优化。
- **根因 1（抽烟部件框全错）**：`model.hpp` 里 `behavior` / `smoking_call` 两个 spec 的
  **alpha 写成了 1.0**，而盒子上的参考实现（迭代 29）是 **1.0/255**（生产插件归一化）。
  输入大了 255 倍 → 模型所有部件类都饱和到 0.9~1.0，于是同一帧被解出 Phone/Call/Smoke 全高，
  画出“拨打/烟头/手机”一堆错位小蓝框。同一裁剪离线用参考代码跑出的是
  `P/H/M/C/S = 0.001/0.81/0.2/0.0/0.3`（手主导、烟头 0.3），我们却是 `0.98/0.58/0.06/0.82/0.92`。
  改成 1/255 后同一帧变成 `0.003/0.812/0.226/0.004/0.328`，与参考一致。
- **根因 2（参数不一致）**：`.NET` 任务配置里五个部件阈值都是 **0.5**、且没有 hand/mouth/size 项；
  参考/生产的默认是 `phone 0.32 / hand 0.33 / mouth 0.34 / call 0.31 / ciga 0.30`、
  `cigarette_size_percent 0.15`。0.5 会把参考里 0.30~0.45 的烟头/打电话框全部滤掉。
- **根因 3（MP4“时间比现实慢”）**：容器 `AIDETECT_FILE_MAX_FPS=15`，而测试片源是 **25fps**。
  按 15fps 节流播放 = **0.6 倍速慢放**（实测 10 秒墙钟 OSD 只走了 6 秒；12 秒墙钟因循环回绕
  反而倒退 4 秒）。合流瓦片与单通道取的是同一帧，所以两者其实一致，但都慢于现实；
  单通道额外还有 4K 预览缩放 + 上一轮加的 device→device 拷贝（1080p）把解码线程压到 5~7fps，
  看起来就更“慢/卡”。
- **改动**：
  1. `src/model.hpp`：behavior/smoking_call 的 alpha 改为 **1.0f/255.0f**。
  2. `src/task.hpp`：
     - 新增参考的 `_dedup_attr_boxes`（同标签 + IoU>0.6 只留分数最高）——部件框不再成堆；
     - behavior 日志加 `max[P/H/M/C/S]` 与 `crop=`、每个部件框的 label+坐标（便于与参考逐帧对照）；
     - **boat_life_jacket 按参考重写**：114% 外扩 + spec alpha 1.0 + `boat_class_scores`
       （只统计框中心在有效内容区、且该格最高类 ≥ 阈值的格）+ `未穿 = 1 - class5 ≥ 阈值` +
       已穿画蓝色救生衣框；删掉旧的 class3/alpha=1/255 分支、R/B 交换、0.15 救生衣类规则；
     - **文件播放改回源帧率**：`AIDETECT_FILE_MAX_FPS` 默认 0（=源帧率，25fps 片就是 25fps），
       另留 `file_hicap_fps_`（默认 0）。
     - **预览缓冲改双缓冲乒乓**（`preview_buf_[2]`）：解码线程写 buffer i，把上一 tick 写好的
       buffer i^1 交给 worker（VPP 作业必已排空）。删掉上一轮“每帧 device→device 拷贝做屏障”的做法——
       4K 下这次 1080p 拷贝就是解码跟不上的主因；现在只多一帧（~40ms）延迟，底部彩条仍不复发。
  3. `.NET` DB（`tb_algo_config` + 27 条任务 valueConfig，`data.db.bak_iter98` 备份）：
     五个部件阈值改为 0.32/0.33/0.34/0.31/0.30，`cigarette_size_percent=0.15`。
- **验证（206.25 实测）**：
  - 行为：测试_1（抽烟_1）日志 `label=抽烟 parts=2 [手拿烟 743,213,782,267] [cig 750,203,764,219]`，
    参考同视频 `手拿烟 751,222,791,269 / cig 761,212,782,230`（差 5~9px，源于人形框差异）；
    测试_5（打电话）`label=打电话 parts=1 [拨打]`；测试_6（玩手机）`label=玩手机 parts=1 [手机]`；
    截图 `docs/assets/iter98_*`。
  - 参数：离线用参考代码在 抽烟_1/打电话/玩手机 上分别只出 `手拿烟/拨打/手机`，
    与我们现在的输出一一对应；轮询 `/task/list` 模型列表、`model=smoking_call ... max[...]`
    数值同量级。
  - boat：参考在 已穿救生衣_1/_3 上同样输出一堆 `未穿戴救生衣 1.0`（wear=0），我们重写后
    `boat_life_jacket threshold=0.3 wear=0 no=2~4`，与参考一致（模型本身在这批片子上就是误报）。
  - MP4 实时：测试_1 单通道 10s 墙钟 OSD 走 **10s**（改前 6s）；`/task/list` gapMs
    2.5K/4K@25fps = **40~41ms**；4096@7fps=146ms、4K@5fps=199ms（片源本身帧率）。
  - 单通道 fps：抓帧 20s → 测试_1 **11~15fps**、测试_9 **14fps**（改前 6~7fps）。
  - 同步：同一时刻抓单通道与 all_1 瓦片，OSD 分别为 13:11:01 / 13:11:00（差 <1s，即一帧）。
  - 2.5K 底部彩条：乒乓缓冲后仍无彩条（测试_9 截图）。
  - 12/12 任务 ok，`loadavg ≈3.5`，无 `VPU is hung`/`Failed to open codec`。
- **部署注意（重要）**：本轮两次 `docker restart` 卡死（进程有 D 状态线程杀不掉），第二次只能
  **重启整机**（20:26）才恢复；重启后容器以 ExitCode 255 停在 Dead，需要
  `docker rm -f` + 从镜像重建 + `docker run`。另：`aibox-model-web`（10000 端口）**没有自启**，
  重启后要 `cd /data/CT/project/ai/test/aibox-model-web && bash run.sh`。
- **遗留**：测试_4 的源片本身就是 5fps/4K，播放 199ms/帧属于“源帧率”而不是卡顿；
  行为算法近景正例（抽烟_1）已对齐，但“已穿救生衣”这批片子模型本身误报，需要换更清晰的素材。
- **下轮建议**：① 部署脚本改成 `docker stop -t 5 && docker start` 并在卡死时自动识别“D 状态”；
  ② 给 10000 端口参考应用加 systemd/rc.local 自启；③ 若再加 4K 通道，按 README 的 VPU 预算换子码流。

### 迭代 97 — 2026-12-09 — 算法/可视化对齐 test/aibox-model-web（迭代 29 版）+ MP4 通道卡顿（v1.4.45）

- **需求**：
  1. 对照 `test/aibox-model-web`（盒子上 `/data/CT/project/ai/test/aibox-model-web`，
     10000 端口，迭代 29 部署版）把各算法的逻辑/参数/可视化再对一遍；
     重点解释并修复：测试_10 人框里多一个蓝框、测试_2/测试_9 完全不出框、抽烟/打电话误报。
  2. 修复 MP4 测试视频通道画面卡顿（实时流流畅、MP4 通道卡）。
- **重要前提（本轮发现）**：workspace 里的 `test/aibox-model-web` 是旧快照（11-30 以前的版本），
  盒子上跑的是**迭代 29（12-09）**版：`detector.py` 66317→71780、`ai_models.py` 33333→41728、
  `pipeline.py` 22720→38627、`renderer.py` 17501→19737。本轮以**盒子上的版本为权威**，
  并已把 workspace 的 `test/aibox-model-web` 全量同步成盒子版（源码+docs+config，不含 video/）。
- **根因**：
  1. **测试_10 人框里的蓝框**：旧 C++ 的 deep 分块用 `people_big`(832×480) 且只做 NMS 0.5，
     没有参考实现的 `_dedup_persons`“包含即并集”（交集/较小框 >0.75）；同一个工人在两个分块里
     分别被检成“全身框 + 上半身框”，两框都被画出来 → 人框里套一个蓝框。
     参考实现返回前会 `dedup_persons` + `nms(0.3)`。
  2. **测试_2(4K)/测试_9(2.5K) 不出框**：旧 C++ 有 `deep = people_deep && w < 2500` 的分支，
     `w>=2500` 时退化成 people 640×384 整帧 + 阈值 `threshold_for_people=0.5`；
     4K 里人只有 78×109 模型像素、分数 0.32~0.51，绝大多数轮次 <0.5 → 不出框。
     参考实现（迭代 29）deep 只判断开关、**任何分辨率都用 people 640×384 切 4 块**，
     同一人 4K 分块里 0.62~0.66、2.5K 0.87，稳定出框。
  3. **抽烟/打电话误报**：behavior.bmodel 是 **5 个“部件”类**：
     `0=Phone 1=Hand 2=Mouth 3=Call 4=Smoke`，每类独立阈值
     （people_phone/hand/mouth/call/ciga_threshold=0.32/0.33/0.34/0.31/0.30）。
     旧 C++ 按旧文档把它当“3 种行为 0=吸烟 1=打电话 2=玩手机”，
     **把 class0(Phone) 报成“抽烟”**，class3(Call) 完全忽略；裁剪也是 110%w×60%h 而不是
     参考的“整宽 + 上半 50%”，且没有烟头尺寸过滤/部件框。
     盒子上参考实现在测试_1 视频上报的是 `打电话 0.33`，旧 C++ 同时刻会把 Phone 报成抽烟。
  4. **可视化**：旧 C++ 所有框 2px、pending 也用红底板、无 pending 已持续秒数、
     无行为部件框、confirmed 标签在“上报间隔内”被隐藏（只剩红框）。
     参考：人形底座 1px/头框与部件框 2~3px、pending 蓝底板 + 已持续 Ns、confirmed 红底板常显、
     V3 confirmed 时人形框仍蓝只有头框红、行为部件框（手/手机/拨打/烟头）蓝色带字。
  5. **MP4 卡顿**：三处叠加——① 容器 `AIDETECT_FILE_MAX_FPS=5`，而测试片源是 6~25fps，
     25fps 片被压到 5fps；② MP4 单通道仍跑 LK 光流跟踪，704×576 实测 `trackMs≈130ms/次`
     （两次金字塔 LK + BGR/灰度转换，且要等 VPP），把 preview 线程压到 ~5fps；
     ③ 只要有 pending 目标就整段时间走 CPU `render_jpeg`（toMAT + libjpeg q95，帧大 ~40%）。
  6. **2.5K 底部彩条（回归）**：`bmcv.vpp_resize` 返回后 CDMA/VPP 作业未必写完，
     preview worker 在另一个线程对同一个 `preview_img_` 做 `vpp_convert_format`，
     未写到的底部若干行被当成 NV12 色度解出彩色噪声。
- **改动**：
  1. `src/model.hpp`：behavior/smoking_call 的类别名改为 `手机/手/嘴/打电话/烟头`；
     底座改为 always `people.bmodel`（people_big 仅保留兼容，任务里出现也会被换成 people）。
  2. `src/task.hpp`（检测/后处理）：
     - `run_detection`：deep 只看开关、**任意分辨率 4 块 0.6 瓦片 + people 640×384**，
       去掉 `w<2500` 门限/整帧兜底/people_big 换模型；分块后 `dedup_persons` + `nms(0.3)`，
       几何过滤后再 `dedup_persons`。
     - 新增 `dedup_persons`（分数优先、包含即并集）、`plausible_person`。
     - `postprocess_behavior` 重写：5 类、每类阈值、**按类 NMS**、输出部件框。
     - behavior 主逻辑按参考：整宽+上半 50% 裁剪、烟头对角线/画面宽 > `cigarette_size_percent` 过滤、
       抽烟=有烟头框、打电话=有 Call 框、玩手机=Phone 框且不与 Call 重叠；
       优先级 抽烟>打电话>玩手机，keep 分别 1s/10s/10s；部件框（手/手机/拨打/烟头）走蓝色底座框。
     - 人员聚集改为参考的“按人形框宽×2.5 扩成正方形候选区 + 贪心聚类 + 组内≥N 输出并集框”，
       不再给每个人贴“人员聚集”。
     - 渲染：底座人形 1px、V3 头框 2/3px、V3 confirmed 时人形框保持蓝、pending 用蓝底板 +
       “已持续 Ns”、confirmed 红底板常显、行为部件框蓝色带字；新增 `blue_plate_bm`；
       待确认/动态标签板首次使用时用 FreeType 现渲染并缓存。
     - 单通道统一走设备快路径（不再因 pending 切 CPU `render_jpeg`）。
     - MP4：`AIDETECT_FILE_MAX_FPS` 默认 10→**15**；文件通道跳过 LK 光流（只保留跟踪状态机 +
       1.5s 目标框保持），预缩放后 device→device 拷到 `preview_img2_` 再交给 worker（VPP 完成屏障）。
  3. `src/common.hpp`：新增 `hand_thresh/mouth_thresh/cigarette_size_percent` 解析。
  4. `docker/docker-compose.yml`：显式 `AIDETECT_FILE_MAX_FPS: "15"`。
  5. `tools/gen_label_plates.cpp`：部件标签（手拿烟/嘴叼烟/烟头/手机/拨打）加入底板清单。
  6. `test/aibox-model-web/`：从盒子同步到迭代 29 版（下轮对齐以它为准）。
- **验证（206.25 实测）**：
  - 构建：`cmake --build build/aidetect -j8` → 通过（2,354,096 → 2,349,976 字节，v1.4.44/45 镜像）。
  - 11/11 任务 running/ok；`base people deep=1 boxes=2~8 best=0.6~0.93`（测试_2 4K 从“几乎不出框”
    变 `boxes=2 best=0.66`，测试_9 `boxes=1 best=0.87`）。
  - 测试_10 预览：4 个人各 1 个蓝人形框 + 头盔蓝头框，中间未戴帽者**蓝色人形框 + 红色头框 +
    “未戴安全帽”红底板**，人框内不再有第二个蓝框（与参考截图同构）。
  - 测试_2/测试_9 预览：出现人形蓝框 + 红头框 + 标签（截图 `docs/assets/iter97_*`，见下）。
  - MP4 帧率（WS `/ws/frame` 抓帧统计）：测试_10 **13~15fps**（改前 4.3~5）、测试_9 10~14fps、
    测试_2 4~6fps（片源 6fps，等于片源）；解码 `gapMs` 199→40~165。
  - 抽烟/打电话：临时给测试_1 挂 `smoking_call`（DB 加一行，验证后已删）→
    热更新 `models=3`、日志 `label=玩手机 score=0.687`、`label=打电话 score=0.334 parts=2`；
    同一视频参考实现（盒子 10000 端口同源码）离线跑出 `打电话 0.33`，类别一致；
    恢复后 `models=2`。
  - 2.5K 底部彩条：加 hand-off 缓冲后测试_9 预览整帧干净（截图对比）。
  - 负载：11 任务、`loadavg 2.56/2.80/2.20`（改前 6.5~8.3，去掉文件通道 LK 后下降）。
- **遗留/注意**：
  - 部署期间容器停了约 8 分钟，宿主看门狗（`aidetect_watchdog.timer`，health 连续失败→docker restart→
    sysrq-b）把**整机重启**了一次（20:32，uptime 归零）。以后部署要么先 `systemctl stop
    aidetect_watchdog.timer`，要么把停机控制在 2 分钟内。
  - boat_life_jacket 仍是旧逻辑（class3/alpha=1.0 分支），参考迭代 29 已改成
    `class5 已穿概率、未穿=1-class5、已穿画救生衣框`；当前只有“安全帽检测”一路启用 boat，下轮再对齐。
  - 行为算法只用测试_1（远景小人）验证到“打电话/玩手机”标签与参考一致，
    还没有近景抽烟正例视频做端到端确认（模型 Smoke 类阈值 0.30、烟头尺寸过滤已按参考实现）。
  - 实时相机通道仍保留 LK 跟踪（10fps 预算够）；如后续相机也卡，可按同样方式按源类型关 LK。
- **下轮建议**：① boat 按参考 `boat_class_scores/class5` 重写并复验“安全帽检测”通道；
  ② 找一段近景抽烟视频，回归 Smoke/Call/Phone 三类标签；③ 把“部署前停看门狗”写进部署脚本。

### 迭代 96 — 2026-12-09 — 单通道时间流速仍偏慢：浏览器缓存了旧前端（v1.4.43 + nginx + web）

- **现象**：昨天已改 canvas 渲染，用户仍反馈"单通道刚点开同步、之后越走越慢"。
- **实测（服务端无问题）**：
  1. 全部健康任务解码 **25.0fps**（开/不开单流都一样）；`/task/list` 的 `singleRenders` 只在有人看时才涨。
  2. 帧头 `ts` 改为 epoch ms 后量端到端帧龄：3 分钟偏移波动 **3ms**（常量是盒子与 PC 的 NTP 差）。
  3. 6 分钟内单流与合流瓦片 OSD 同步推进、落后量恒为相机偏移（~20s），无累积。
  4. **真 App 页面**（注入登录、/bi/current-preview?debug=age、点"安全帽检测"）：
     t1 11:39:44 OSD 11:39:33、帧龄 -8977ms 11fps；t2 11:42:44 OSD 11:42:34、帧龄 -8978ms 9fps
     → **180s 墙钟对应 181s OSD，帧龄恒定**，漂移消失。
- **根因**：昨天的 canvas 构建确实部署了，但 nginx 对 `index.html` 没有 Cache-Control，浏览器按启发式缓存继续用旧
  bundle，于是用户端仍然跑 `<img src=blobURL>` 那套（会累积落后）。服务端一直是实时的。
- **改动**：
  1. nginx：`location /` 加 `Cache-Control: no-cache`（index.html 每次校验），`location /assets/` 加
     `max-age=2592000, immutable`（带哈希的静态资源长期缓存）。
  2. 帧头 `ts` 从 steady ms 改为 **epoch ms**，浏览器可直接算真实帧龄。
  3. 预览页新增调试浮层：URL 带 `?debug=age` 时左下角显示"帧龄 ms / fps"。
- **验证**：见上（真 App 页面截图 age3_t1/age3_t2）；`curl -I /` 返回 `Cache-Control: no-cache`。
- **备注**：相机自身 OSD 有固定偏移（第二排相机 2026-12-08 09:15 是 14s、今天 11:00 是 20s，相机 RTC 慢漂），
  这部分不是盒子的延迟；判断"是否同步"要看帧龄浮层或与相机原始流对比。
### 迭代 95 — 2026-12-08 — 单通道画面时间流速比现实慢（v1.4.41/42 + web）

- **现象**：合流墙时间基本同步；单任务通道画面时间比现实慢，差距越看越大。
- **测量（关键证据）**：
  1. 相机 OSD 本身比盒子时钟慢 ~14s（直接 RTSP 抓两帧、间隔 63s，OSD 也只差 63s → 相机时钟是固定偏移、速率 1x，不是我们慢）。
  2. 安静时刻合流瓦片与单流都等于"相机时间 + ~1s"，两条路径一致。
  3. node 直连 `/ws/frame` 连续 3.5 分钟：帧头新加的 `ts`（steady ms）与本地时钟的偏移恒定（波动 ±12ms）→ **服务端没有积压**。
  4. 无头 Chrome 复刻页面：`<img src=blobURL>` 逐帧替换，4 分钟画面 OSD 从 ~9s 落后涨到 ~31s；
     同一条流改 `createImageBitmap` + canvas 绘制，4 分钟"相对帧龄"恒定（-3ms ~ +24ms）。
- **根因**：渲染端每帧换一次 `<img src=blobURL>`，浏览器对高频替换的图片加载会排队/取消，画面长期
  停在旧帧上 → 内容时间越走越慢。合流墙每帧只有一张大图、且刷新率低，所以不明显；单通道图大、
  消息快（8~15fps）才暴露。
- **改动**：
  1. `previewWebSocket.ts` 改为回传 Blob；`usePreviewWebSocket.ts` 用 `createImageBitmap` 解码，
     同一时刻只允许一个解码在飞、旧帧直接丢弃；页面 `<img>` 换成 `<canvas>` 绘制。
  2. 解码器 UDP 接收缓冲 8MB → **2MB**：即使解码短时落后，积压延迟被限制在 ~2-3s，不再累积到 15s。
  3. 帧头加 `ts`（服务端 steady ms），后续可随时量端到端帧龄。
- **验证**：App 页面（/bi/current-preview）canvas 正常渲染合流墙与 OSD（`appv3_t1.png`）；
  canvas 路径 4 分钟帧龄恒定；服务端帧龄恒定；`ts` 偏移恒定。
- **注意**：相机 OSD 有 ~14s 固定偏移是相机自身时钟，不是盒子延迟；判断"是否同步"要与相机抓帧对比，
  不能拿 OSD 直接和现实时间比。
- **版本**：v1.4.41（2MB 缓冲）、v1.4.42（帧头 ts）+ 前端重新构建部署。
### 迭代 94 — 2026-12-07 — 合流流畅但单流卡顿 + 合流框红蓝闪烁（v1.4.34~40）

- **现象**：合流墙流畅（~10fps），单通道点开后卡顿；合流瓦片的框红蓝闪烁，单通道红框常亮。
- **根因 A（单流卡顿）**：
  1. `Aggregator` 在 `canvas_m` 锁内做整帧 JPEG 编码（1920×1080 ~100ms），每个任务的
     `update_frame` 都要等一次完整编码；单通道渲染和瓦片渲染是**同一个 preview 线程**，
     于是被一起拖慢。
  2. 单流预算 100ms（10fps），但同线程还要先做 `preview_img_` 缩放 + 瓦片渲染；
     繁忙通道 LK 跟踪单次最高 **85ms**（trackMs），每帧都跑。
  3. 实测：单通道 6.9~8fps（`singleMs` 仅 17~26ms，说明时间花在等待/跟踪上），合流 9.8~10fps。
- **根因 B（红蓝闪烁）**：框颜色 = `base_person||pending` → 蓝、`target` → 红。合流瓦片用的是
  3Hz 原始检测快照（没有跟踪），某个快照没检出目标时同一个人就只剩底库 person 框（蓝）；
  单通道有 LK 跟踪，框一直保持红色。于是同一个人在两色之间闪。
- **改动**：
  1. 合流编码移出 `canvas_m`：锁内把画布 device→device 拷到 `snap`（~1-3ms），锁外再编码。
  2. 单流优先：`due_single && due_tile` 时让单流先渲染，瓦片 token 顺延。
  3. 单流预算 100ms → **66ms**（~15fps）；实测 50ms 反而更低（线程吞吐上限），保持 66。
  4. LK 跟踪**最多每 120ms 跑一次**（`tracked_out_`/`tracked_ms_`），中间帧复用上次跟踪结果
     （检测本身只有 ~3Hz）。
  5. 瓦片目标框**保持 2s**：新快照没有 target/pending/confirmed 框时，把上次的目标框补回去，
     避免"目标框消失只剩蓝框"。
- **验证（v1.4.40）**：
  - 单通道：6.9fps → **8.4~13.4fps**（随负载波动；`trackMs` 从 84~155ms 降到 2ms）。
  - 合流：9.8~10fps 不降。
  - **框稳定性**：连拍 40 帧瓦片做像素统计，39/40 帧有红框（首帧启动期无框），红框像素
    532~584 稳定；修改前 41 帧里有 2 帧红框完全消失（red 43/42、blue 690）。
- **说明**：单流上限仍受"一个 preview 线程同时服务单流+瓦片+JPEG"限制；要再上一个台阶需要把
  瓦片渲染拆到独立线程或把 JPEG 编码放到独立队列（下一步可做）。
### 迭代 93 — 2026-12-07 — 预览冻结复发：加"合流停更"看门狗（v1.4.33）

- **复发**：v1.4.31（去掉预览路径的全局 jpeg 锁）之后，14:04 部署，**16:00 又冻住**：
  12 秒内 frames +4451（解码正常），WS 抓帧 0；仍能看到个别线程 D 状态在
  `bmdrv_thread_sync_api`；dmabuf 2 小时从 ~970 涨到 1158。
- **结论**：v1.4.31 只解决了"一把锁串死所有预览"，但**没有解决底层"设备→CPU 拷贝
  卡在 VPP/CDMA 队列里不返回"**——合流线程一旦卡住，整墙就不出帧（单通道各自也会卡）。
  进程内无法打断这个 ioctl，只能靠进程回收。
- **改动**：`Aggregator` 记录最后发布时间（`last_pub_ms_`），新增 `lastPublishAgeMs()`；
  `main.cpp` 的资源看门狗每 30s 检查：**有合流观看者（`all_1..4` 任一 wanted）且
  超过 120s 没有发布合流帧** → 记录 `preview stalled: ... recycling process` 并
  `stop_all()+_exit(1)`，由 docker 拉起（约 2 分钟恢复）。没有观看者时不触发，避免空闲重启循环。
  另外合流编码超过 2s 会打 `aggregate encode slow: ... ms`，为下次定位留证据。
- **验证**：v1.4.33 部署后合流 **9.49fps**（200KB/帧），36 路 28 ok / 8 connecting（ISC 上游 500），
  dmabuf 923（重启基线）。
- **说明**：这是"自愈"而不是"根治"；根治要么降低 VPP 负载（少 4K/2.5K 通道、减少 crop），
  要么把预览/合流的设备拷贝换到不经过 VPP 的路径（如 mmap 直读），需要更大改造。
### 迭代 92 — 2026-12-07 — 预览"转圈"：全局 jpeg 锁持有设备拷贝，一路卡死全站预览（v1.4.31）

- **现象**：12-07 12:00 与 13:52 两次实时预览全站转圈（单通道和合流都不出帧），但解码仍在跑
  （12 秒 frames +3764/+4753），WS 抓帧 0；`/task/list` 28~29 ok。
- **诊断**：进程里有 3~5 个线程处于 D 状态，卡在 `bm1684x_vpp_handle_setup` /
  `bmdrv_thread_sync_api` / `bm1684_cdma_transfer` / `do_page_fault`；12 秒内
  `singleRenders`、`tileRenders` 增量均为 0。
- **根因**：`encode_jpeg()` 的调用方（单通道快路径 `render_preview_fast`、合流 `Aggregator::update`、
  `render_jpeg` 的 CPU 路径）都在**全局 `jpeg_hw_mutex()`** 里调用它；而 CPU 路径的
  `cv::bmcv::toMAT`（设备→CPU 拷贝）会排在 VPP 队列后面阻塞数秒。**一个线程卡住，
  全进程所有预览编码都在等这把锁** → 单通道 + 合流同时冻结，解码不受影响。
- **修复（v1.4.31）**：全局锁只保护真正共享的 JPU 路径：
  - `encode_jpeg()` 内部只在 `AIDETECT_HW_JPEG` 启用时加锁（`HwJpegWorker` 本身也已串行化），
    CPU libjpeg 路径和 `cv::imencode` 不再等这把锁；
  - 去掉 `server.hpp`（合流）、`render_preview_fast`、`render_jpeg` 三处外层锁；
    状态卡/`bmcv.imencode`（JPU）两处保留。
- **验证**：重启后合流 all_1 **8.79fps** / all_2 **7.98fps**（240KB/403KB/帧），
  36 路 29 ok（7 路 ISC 上游 500），dmabuf 重启基线 ~960，无 `VPU is hung`。
- **遗留**：VPP 队列本身仍在 36 路 + 7 路死流重试下饱和（D 状态线程会短暂出现）；
  本次修复保证"一路卡住不再拖死全站"，但没有降低 VPP 总负载——7 路 ISC 上游 500
  仍需从服务端/相机侧解决。
### 迭代 91 — 2026-12-05 — dmabuf 零增长改造：软重连保 decoder、supervisor 退避、预览池固定尺寸

- **背景**：12-05 实测 dmabuf 在安静时 ~1.6/min、死通道被 supervisor 重建一次 +~40~100 个；
  根因是每次 `sail::Decoder` 构造分配一整套 VPU 缓冲、销毁时 libsail 不全部归还。
  生产靠"每通道一个常驻 decode 实例 + 固定池，从不重建"做到 39 小时不涨。
- **改动（三件事 + 两个配套）**：
  1. **死流不重建**：`supervise_stalled_tasks()` 只在**解码线程真的卡死**
     （`lastProgressAgeMs() > 900s`）时才重建任务——单纯"断流/上游 500"由网关看门狗 +
     软重连处理，不再整任务重建；另加**每任务指数退避**（10→20→40 分钟）、
     "连续 2 次重建仍无帧就不再重建"、以及"连续健康 10 分钟才重置计数"
     （防止抖动通道反复触发重建）。另外 `read()` 返回错误也算"线程有进展"
     （`last_progress_ms_` 更新），只有真正卡在 `read()` 里 900s 不动才会被重建。
  2. **软重连（decoder 不重建）**：`stop_gateway(bool keep_ports)` + `reuse_gateway_ports_`
     让网关重启复用同一对本地 UDP 端口，`start_gateway()` 复用端口并跳过"探测绑定"
     （decoder 已占着该端口，探测必然 EADDRINUSE）；重连路径在 `decoder_holder` 仍在、
     非 async-dump、且连续软重连 <2 次时**保留 decoder**，只重启 ffmpeg 网关；
     第 3 次或 decoder 已失效才重建（回滚点清晰）。
  3. **udp 输入读超时**：网关输出 URL 增加 `timeout=5000000`（5s），网关被杀后 `read()`
     5 秒返回，解码线程能自己走软重连，不再等 120s 的 supervisor 整任务重建。
  4. **预览池固定尺寸**：`pv_bgr_`/`pv_scaled_` 改为按 `(format,size)` 键的
     `pv_bgr_pool_`/`pv_scaled_pool_`，合流瓦片(640×360)/720p/1080p 之间切换不再重建 BMImage。
- **验证**（v1.4.30，10.10.206.25，18:17~18:37 稳态，36 路）：
  - dmabuf **929 → 931 → 921 → 927 → 910 → 917 → 922 → 922 → 909**（20 分钟净 -20，
    折算 ≤ 个位数/小时；改动前基线 +1.6~10/min）。
  - 0 `VPU is hung`、0 `Failed to open codec`、0 stream supervisor 重建；
    软重连日志 `decoder kept, gateway restarted on same udp ports` 正常出现。
  - 预览合流 9.1fps（q70，295KB），与改动前持平。
  - 迭代过程：v1.4.22 supervisor 跳过上游死流 → v1.4.23 软重连+UDP 端口复用 →
    v1.4.24 udp 读超时 5s → v1.4.25 supervisor 指数退避 → v1.4.26 上限 2 次 →
    v1.4.27 健康 10 分钟才重置计数 → v1.4.28 只重建"线程真卡死" →
    v1.4.29 read 返回失败也算进展 → **v1.4.30 每通道每轮最多重建 1 次（最终版）**。
- **插曲**：14:09 左右主机发生一次**非本项目看门狗**触发的重启（日志无
  `recycling/hard limit`），导致第一轮 2 小时观测中断；重启后 v1.4.25~30 继续观测。
- **可回滚**：软重连由 `soft_reconnects_ < 2` 控制，去掉即回到"每次重建"；
  supervisor 退避/上限只影响重启节奏；预览池只改分配方式，不改渲染。
### 迭代 90 — 2026-12-05 — 早间 RTSP/MP4 全部"重连"事故：VPU 硬件卡死 + MP4 4K 满帧解码 → 限速/自动回收/看门狗退避

- **现象**：12-05 10:00 左右实时预览里 RTSP 与 MP4 测试通道全部显示"正在连接/重连"；
  `/task/list` **36 路全部 connecting、0 帧**；容器 `restarts=16`（08:56、09:59 两次因
  dmabuf 1350 回收）。dmabuf 从 635 涨到 1366 只用 50 分钟（+14/min）。
- **根因（三层）**：
  1. **VPU 硬件/驱动层卡死**：日志 `task exception: VPU is hung. VPU requires a reset!` 45 次，
     dmesg `core:0 inst:0/1: VPU seqinit interrupt wait timeout`；进程重启清不掉，
     **只有整机重启**才能恢复（重启后 36 路立刻恢复 33 ok）。
  2. **MP4 测试墙是 VPU 的主要负载**：7 路 4K + 11 路 2.5K、25fps ≈ **2.5 Gpix/s**，
     约为 VPU 预算的 2 倍；叠加 8 路 2.5K RTSP（0.74G）+ ISC，长时间满载 → VPU 卡死。
  3. **卡死后进入重试风暴**：`decoder open: Failed to open codec` 7 分钟 1102 次、
     `frame watchdog` 重启网关 816 次；每次重开 decoder/网关都漏 dmabuf → 50 分钟回收一次
     → 全通道重连（用户看到的现象）。ISC 上游同时被我们高频重试打出 500。
  4. **附带的运维缺陷**：`nginx` 容器没有 restart policy，整机重启后容器消失（Web 80 端口没了），
     aidetect 因此 `task reconcile: http -1`、一个任务都起不来。
- **修复**：
  1. `AIDETECT_FILE_MAX_FPS=5`（代码默认也从 0 改为 **10**）：MP4 测试通道按 5fps 解码
     （检测 ~3Hz，足够），实测 MP4 任务 **50 帧/10s = 5fps**，4K 墙的 VPU 负载降到约 1/5。
  2. **VPU 卡死自动回收**：`common.hpp` 新增 `vpu_hung_flag()`，Task 捕获到
     "VPU is hung" 置位；`main.cpp` 资源看门狗每 30s 检查该标志，置位即
     `stop_all()` + `_exit(1)`，由 docker 拉起（不再让 36 路无限重试）。
  3. **frame watchdog 退避**：网关重启间隔 60s → 120s → 240s → 480s（上限 600s），
     一旦收到帧立即重置为 60s；死通道不再每分钟重建一次 decoder/gateway（dmabuf 转速从
     +14/min 降到 ~+0.6/min）。
  4. 整机重启清 VPU；重建 `nginx` 容器并加 `--restart unless-stopped`
     （挂载 `/data/transtation/nginx/{nginx.conf,conf.d,project,certificate,log}`）。
- **验证（v1.4.21，11:00~11:10）**：
  - `/task/list`：**32 ok / 4 connecting**（4 路是 ISC 上游 500，外部问题），
    mp4 18 ok、rtsp 8 ok、isc 10（6 ok / 4 connecting）。
  - `VPU is hung` 0 次、`Failed to open codec` 0 次；dmabuf **936 → 938 → 942**（≈持平，
    11:02 资源日志 dmabuf=938 rss=848MB）。
  - MP4 每路 5fps（限速生效），RTSP 25fps 正常；合流预览 9.4fps / 436KB；Web 200。
  - 环境确认：`AIDETECT_JPEG_QUALITY=70`、`AIDETECT_FILE_MAX_FPS=5`、镜像 `aidetect:v1.4.21`。
- **遗留**：① VPU 一旦硬件卡死仍只能靠整机重启（现在能第一时间发现并回收进程，但复位不了硬件）；
  ② 4 路 ISC `upstream no video`（ISC 服务端 500）属外部；③ 若后续要长时间满负荷跑 4K 墙，
  建议直接裁掉部分测试通道或换 1080p 素材。
### 迭代 89 — 2026-12-04 — RTSP 改走网关+包环（告警视频前置5s/时间轴归零）+ 录制时长/回溯比例做成参数 + JPEG 质量 70

- **需求**：① 执行方案一：8 路 RTSP 也走"ffmpeg 网关 + 时间戳包环"，让告警视频有 pre-roll、
  图片居中、PTS 归零，不再依赖会 SIGABRT 的 `--dump-only`；② 预览 JPEG 显式质量改 70；
  ③ "视频录制时长"和"录制视频回溯比例"跟生产一样放到参数设置页可配置（默认 10s / 0.5）。
- **实现**：
  1. **RTSP 走网关**（`src/task.hpp`）：新增 `use_gateway_ = !file_source_ && (isc:// 或 rtsp://)`，
     原来两处 `direct_decode_enabled() && !isc_source` 改为 `&& !use_gateway_`。RTSP 从此由
     `start_gateway()` 建一条 `ffmpeg -c copy` 上游，fan-out 两路本地 MPEG-TS：解码器一路 +
     告警包环一路；本地 MP4 仍直连解码（不告警），ISC 不变。
  2. **录制窗口参数化**：`Task::set_recording_params(duration, ratio)`：
     `pre = round(duration*ratio)`、`post = duration-pre`，写入 `pre_alarm_seconds_/post_alarm_seconds_`
     （原子量）；`start_recorder()/clip_recorder()/save_alarm()` 全部改用这两个值（原来硬编码 5）。
  3. **包环余量修正**：`AlarmRingRecorder` 的保留时长是 `pre + margin`。原来 margin 固定 5，
     当 ratio=0.3（pre=3/post=7）时等待 post 窗口期间 pre-roll 被裁掉 → 片段只有 8s。
     改为 `margin = post + 2`（keep = duration + 2s），窗口才完整。
  4. **参数入口**：复用现成的"参数配置"页（通用 `tb_param_config` 表格，无需改前端）。
     - 新增行：`VideoRecordPrefix` = 0.500000「录制视频回溯比例」（0~1，默认 0.5）；
     - 原 `AlarmVideoDurationSeconds` 改名为「视频录制时长（秒）」，备注 5~30；
     - `TaskManager::refresh_recording_params()` 每 30s 调
       `GET /aibox/api/ParamConfig/GetParamConfigPage`，读这两个 code，变化时热应用到所有在跑任务
       （`set_recording_params`，必要时重建包环）；新建任务启动时也套用。
  5. **JPEG 质量 70**：`src/jpeg_hw.hpp` 默认 75→70，部署 env `AIDETECT_JPEG_QUALITY=70`。
- **验证（v1.4.19，14:15~14:32）**：
  - RTSP 8 路全部 `gateway pid=... udp 22xxx/22xxx` + `alarm packet ring started pre=5 post=5 keep=12s`；
    ffmpeg 网关从 10 个增到 18 个；36 running（32 ok / 4 connecting，仍是 ISC 上游）。
  - **RTSP 告警片段**（第五排 5109cfc1，`/debug/trigger_alarm`）：
    `packet ring clip frames=250 duration_ms=9960 keyframe=0`；
    ffprobe **start_time=0.000000 / duration=9.96s / 250 帧 / 2560x1440**（修复前是 6s、start_time≈70036s）；
    第 5 秒帧 OSD **14:30:35** vs 告警图 OSD **14:30:36** → 图片正好在片段中间（±1s）。
  - **回溯比例生效**：通过参数 API 把 `VideoRecordPrefix` 改成 0.3 → 30s 内全部任务日志
    `recording window: duration=10s ratio=0.300000 pre=3 post=7`；触发告警后片段仍是 9.96s，
    第 3 秒帧 OSD **14:28:52** vs 告警图 **14:28:55** → 图片在 3s 处（比例正确）。
    改回 0.5 → 日志 `pre=5 post=5`，第 5 秒帧与告警图同秒。
  - **参数页**：`GET /aibox/api/ParamConfig/GetParamConfigPage` 返回
    `视频录制时长（秒）=10`、`录制视频回溯比例=0.5`，`is_show=1`（页面直接可见）。
  - **JPEG q70**：合流单帧 690KB(q95)→529KB(q75)→**484KB(q70)**，合流 4.0~4.7fps；
    无 `alarm video failed`、无 `jpeg truncated`，`/health` 1.4ms。
- **部署**：`aidetect:v1.4.18`（功能全量）→ **`v1.4.19`（包环余量修正，最终）**；
  DB 改动已备份 `data.db.bak_20261204`（新增 VideoRecordPrefix、改名时长行）。
- **遗留**：① RTSP 走网关后每路多一个 ffmpeg（-c copy），CPU 约 +3~5%/路；
  ② 参数改动会重建包环（当刻正在生成片段的任务延后到下一段生效）；
  ③ 时长范围按生产的 5~30s 限制；④ 5 路 ISC 上游 500 属外部问题。
### 迭代 88 — 2026-12-03 — 整个 Web 端卡死：aibox-api 容器日志被告警上报刷到 34.4GB，日志写入阻塞拖死 API

- **现象**：用户反馈"整个 Web 端都卡死"。现场（18:02）：
  - nginx 页面 200（2.9ms），但 **`/aibox/api/*` 全部超时**，`127.0.0.1:1001` 4s 无响应；
  - `aibox-api` 容器 Up 30h、`RestartCount=0`，dotnet 进程 25 线程、无 D 状态；
  - **该容器 json 日志 = 34,377,968,781 B（34.4GB）**，`/data` 用满 89%（仅 11G 空余）；
  - 日志内容 100% 是 `AlarmReportingWorker` 的
    `System.InvalidOperationException: An invalid request URI was provided...`。
- **根因链**：
  1. `tb_task.report_address` 里存的是**纯数字**（'1','2',...,'18'，87 个任务）而不是 URL——
     这是任务编辑时把下拉索引存进去的历史脏数据；告警从任务继承该地址
     （`AlarmService: ReportAddress = taskInfo.ReportAddress`），共 **9,670 条告警**带这种地址；
  2. `AlarmReportingWorker` 每 5s 取 10 条 Pending/Failed 告警 `PostAsync("1")` →
     `HttpClient` 立即抛"invalid request URI"→ 记失败 → 600s 后重试，**永远循环**；
  3. 每条异常打印 ~6 行堆栈，docker json-file 同步写盘；磁盘到 89% 后写入变慢，
     .NET 控制台 logger 的写锁被占住 → **所有打日志的请求都卡住** → 整个 Web API 假死。
- **恢复**：停 aibox-api → 删除 34.4GB 日志（`/data` 89%→56%）→ 用原配置**重建容器并加
  `--log-opt max-size=50m --log-opt max-file=3`**（原容器没有任何日志轮转）→ 启动。
- **根因修复（DB，已备份）**：`data.db.bak_20261203` / `.bak_20261203b` 后，
  把 `tb_task.report_address`（87 条）与 `tb_alarm.report_address`（全部）中**非绝对
  URL** 的地址清空（含无法解析的 `http://shangbao1.com`）→ 上报 worker 不再有可上报项，
  **日志增长从 ~475KB/20s 降到 0 B/20s**。
- **顺带清理**：删除已不存在容器的孤儿日志目录 **~10GB**（6752MB + 2954MB + …），
  `/data` 最终 **45G 已用 / 53G 可用（46%）**。
- **验证（18:10~18:20）**：
  - 页面 `http://127.0.0.1/` **200 / 2.3ms**；
  - `POST /aibox/api/Auth/Login` **200 / 325ms**（返回"滑块校验失败"，说明认证/DB 链路正常）；
  - `GET /aibox/api/Task/GetTaskPage` 无 token **401 / 7ms**，带 token **200 且返回
    `totalCount=55` 的任务列表**；
  - 三个容器 Up（aibox-api 新容器、aidetect、nginx），API 日志 20s 增长 **0 字节**；
  - 前端页面视觉验证（无头 Chrome）：登录页 **850ms 完整渲染**、标题正常
    （`docs/assets/web_login_ok_20261203.png`）；
  - aibox-api / aidetect 均已配日志轮转（50MB×3 / 100MB×3）。
- **说明**：`aidetect` 今天 15:59 触发过一次**空闲期回收**（dmabuf 1351 > 1350、无观看者），
  属设计的自愈行为，不是崩溃；`RestartCount=5` 是历次回收/重启累计。
- **遗留**：① 上报地址清空后，本机不会再把告警上报到外部服务器（本机也没有可达的上报服务，
  `shangbao1.com` 本就解析不了）；将来接真实上报服务时，要在任务里填**完整 URL**，
  不要再存数字索引；② 容器日志轮转目前只加在 aidetect / aibox-api，其他厂商容器
  （nginx 等）日志很小，暂不处理；③ 磁盘 46%，建议后续加个宿主清理策略。
### 迭代 87 — 2026-12-02 — MP4 通道再次黑屏的根因：dmabuf 涨到硬阈值后看门狗 stop_all 卡死；看门狗/回收/跟踪/JPEG 质量加固（v1.4.17）

- **现象**：用户反馈"测试通道的 MP4 视频又断连黑屏"。现场（19:00）：
  `docker ps` 显示容器 Up，但 `/task/list` 超时、`/health` 从 1ms 变 5s 超时、
  进程有 **2 个 D 状态线程**、dmabuf **2760**、日志最后一行是
  `18:04:48 resource watchdog: dmabuf=1505 ... stopping tasks then restarting process`
  → **看门狗的 `stop_all()` 卡在 VPU 驱动里**，`_exit` 永远没执行，任务已全部停掉、
  9000 端口还在 LISTEN：所有通道黑屏，直到手动重启容器（19:04 恢复，18 路 MP4 全 ok）。
- **dmabuf 增长实测**：重启后 425 → 10 分钟内 ~995（启动期解码器/预览缓冲）→ 次日
  18:00 涨到 1475（约 **27/h**，有人看合流时更快），18:04 越过硬阈值 1500。
  09:00~12:00 日志里 `file loop reopen failed` 每小时 106~845 次——**MP4 解码器重开
  失败**就是"MP4 黑屏"的直接证据（BM 资源被吃紧后重开失败 → 推"视频源打开失败"卡片）。
- **修复**：
  1. **看门狗绝不能再卡死**（`src/main.cpp`）：`stop_all()` 放到 detach 线程，最多等
     3s，然后 **`_exit(1)` 硬退出**让 `--restart unless-stopped` 秒级拉起；不再让
     看门狗自己阻塞在任务清理上。
  2. **空闲期主动回收**：新增 `AIDETECT_RECYCLE_DMABUF`（默认 0.9×硬阈值 = 1350）；
     dmabuf 超过它且**没有预览订阅者**时主动重启进程（无人观看 → 用户无感），
     避免在工作时段撞到 1500 硬阈值。启动平台期约 995，所以阈值必须高于 1350。
  3. **合流墙不再跑 LK 跟踪**（`src/task.hpp`）：只有单通道观看者才做逐帧跟踪；
     640x360 瓦片上看不出差别，而跟踪每任务每 tick 要 2 次 VPP + 2 次 LK
     （实测 `track_ms` 27~51ms），和 36 路解码抢同一套硬件。
  4. **JPEG 质量显式 75**（`src/jpeg_hw.hpp`）：`sail::Bmcv::imencode` 固定用 libjpeg
     默认 95；改成 `cv::bmcv::toMAT` + `cv::imencode(params={QUALITY,75})`，
     合流帧 690KB→**529KB（-23%）**，编码时间也下降。`AIDETECT_JPEG_QUALITY` 现在真正生效。
  5. **日志治理**：容器加 `--log-opt max-size=100m --log-opt max-file=3`（旧容器 20h
     写了 **1.27GB** json 日志，/data 已到 89%）。
- **硬件 JPEG 二次尝试（失败，已回滚）**：按生产方式做了**单线程 JPU worker**
  （`HwJpegWorker`，一个 handle/一条线程串行编码，2.5s 超时自动禁用），
  `AIDETECT_HW_JPEG=1` 开启后：合流反而 1.44fps、健康检查 5s 超时、日志出现
  `HwJpegWorker::loop` 段错误回溯（我自己的输出 buffer 生命周期 bug），
  同时 **JPU 驱动再次楔死**（dmesg `No such IOCTL` / `jpuinfo`），`docker rm -f` 挂起 →
  **systrq-b 重启**。结论：sail/libbmcv 的 JPU 编码在这台盒子上两次楔死驱动，
  默认关闭（env 门控），不要再开；生产用的是 `board::create_jpeg_encode`
  （libboard_sdk 独立 encoder 实例），不是同一条路径（ADR-110）。
- **部署踩坑（KI-058 更新）**：容器内有 D 状态线程时 `docker rm -f` 会挂起，
  之后 `docker run` 报 name conflict，服务一直不可用。安全部署顺序应为：
  ① 先通过 API 逐任务 `/task/stop` → ② 等 8~10s（解码器关闭、无驱动 ioctl）→
  ③ `docker rm -f` → ④ `docker run`；直接 rm -f 在满载时约 1/3 概率卡死。
- **验证（v1.4.17，19:56~20:05）**：
  - `/task/list`：36 running（**31 ok / 5 connecting**），**18 路 MP4 全 ok、8 路 RTSP 全 ok**，
    5 路 ISC 是上游 `upstream no video`（与本次修复无关，时好时坏）。
  - 合流 `all_4`：暖机后 **4.7~9fps**（5.5 分钟连续观看 1543 帧 = 4.68fps，末段 8~9fps），
    `statusCards` 累计 **0**（无黑底状态帧）、单帧 511~537KB，
    9 格全部真画面（截图 `docs/assets/preview_merge_20261202.jpg`），
    合流帧 529KB（q75）。
  - `/health` 1.3ms、`RestartCount=0`、dmesg 无驱动错误、`/data` 88%（释放 1.27GB）。
- **遗留**：① dmabuf 仍会缓慢增长（~27/h），现在靠"空闲期回收"兜底，没找到确切泄漏点
  （已排除：瓦片直拷、池化预览缓冲、JPEG 编码路径；下一步用 `dma_buf/bufinfo` 按尺寸
  统计 + 逐特性开关定位）；② 合流 4.5fps 的上限仍是解码容量（KI-057）：
  7 路 4K + 11 路 2.5K ≈ 2 倍 VPU 预算，生产是 22 路 704x576；
  ③ 5 路 ISC 上游 500 属外部问题。
### 迭代 86 — 2026-12-01 — 实时预览「反复断开重连/极卡」根因修复：合流瓦片设备直拷 + 状态卡片策略（v1.4.13）

- **现象（用户截图 + 现场）**：实时预览很多通道显示几秒就变成黑底「监控视频流状态 /
  监控视频流已恢复」，MP4 测试通道同样反复；画面本身极卡（合流约 1fps）。
- **现场取证（只读，21:38~22:05）**：
  - `/task/list` 36 路全部 running、MP4 帧龄 2~206ms；4 路 ISC 是上游 500（非本服务）。
  - 新增 `/task/list` 计数器（`frames/statusCards/tileRenders/singleRenders/tileMs/
    singleMs/trackMs/gapMs`）+ `agg` 每 5s 打点（`fps/wait_ms/compose_ms/enc_ms/jpeg_kb`）
    + 帧间隔 >2s 告警（均受 `AIDETECT_PROFILE` 控制）。
  - 合流 `all_4`：**1.0~1.1fps**；单通道 2560x1440：**2.4fps**；
    **`tileMs=3000~4700ms`**（640x360 瓦片渲染），`agg enc_ms=85~159`、
    `compose_ms=300~1294`，单通道 `render_ms=130~350`。
- **根因链**：
  1. 每块合流瓦片先 JPEG 编码，合流线程再把 9 张 JPEG 解码、拼图、再编码 →
     一帧合流 **18 次 JPEG 往返**；
  2. `sail::Bmcv::imencode` **不是硬件编码**：`cv::bmcv::toMAT`（整帧 device→CPU
     拷贝）+ `cv::imencode`（CPU libjpeg）。实测 1080p 空闲 25ms、36 路解码时
     110~150ms；640x360 也要 100ms+；
  3. 这些调用都在全局 `jpeg_hw_mutex` 上串行，合流线程长时间持锁 → 任务侧瓦片
     编码排队 3~4.7s → 合流被拖到 1fps；
  4. 负载下解码线程出现 2~10s 帧间隔，而状态机 **3s 无帧就画黑底状态帧**、恢复时
     再画一张「已恢复」黑帧 → 就是用户看到的「没几秒就断开重连」。
- **修复**：
  1. **合流瓦片改设备内直拷**（对齐生产 `MergeInstance::onChannelImageArrived`）：
     `Task::render_tile_bm()` 产出 640x360 BGR 瓦片，`Aggregator::update_frame()`
     直接 `image_copy_to` 进合流画布，合流线程每帧只做 **1 次** JPEG 编码；
     状态卡片仍走 JPEG（罕见，按指针变化只解码一次）。新增
     `Task::set_tile_frame_cb()` 由 `TaskManager::start()` 接线。
  2. **状态卡片策略**：`AIDETECT_STREAM_STALE_MS`（默认 **10s**，原 3s）；
     恢复时不再画「已恢复」黑帧（只清状态文本，避免"已恢复 已断开 3s"叠加）；
     无人观看时不生成状态帧（对齐生产 `MJpegInstance::anyWatcher()`）。
  3. 单通道渲染去掉**重复缩放**（`maybe_preview` 已缩到 `preview_target`），
     缩放/BGR 缓冲池化（原来每帧新建 2 个 BMImage）。
  4. MP4/多解码重连路径不再推「已恢复」状态帧。
  5. **资源看门狗改为自适应**（v1.4.13）：36 路全部真解码后 dmabuf fd 稳态就有
     950~1000（旧默认硬阈值正好 1000），旧的「超 1000 就重启进程」会在健康状态下
     周期性把全部通道断开重连——正是用户说的"任务一直在卡死重启"。现在超过软阈值
     只在 ≥3 路任务真的 60s 无帧时才重启，超过硬阈值（1.5× = 1500）才无条件重启。
- **失败尝试（已回滚，留档）**：用 `bmcv_image_jpeg_enc`（硬件 JPU）替代 CPU 编码。
  空闲 1080p 18ms（CPU 25ms），但多线程并发调用后 **JPU 驱动楔死**：进程变僵尸、
  9000 LISTEN 无 accept、`docker rm -f` 挂起、dmesg `can't get lock`，只能
  `sysrq-b` 重启。已全部回退；`tools/jpeg_probe.cpp` 保留为测量工具、
  `src/jpeg_hw.hpp` 删除。详见 ADR-106。
- **验证（v1.4.12，22:57~23:05）**：
  - 合流 `all_4`：**7.2fps**（峰值 9，`enc_ms` 41~105），9 格全部真画面
    （`docs/assets/preview_merge_fixed_20261201.jpg`）。
  - 单通道 测试_1（2560x1440）：**6.9fps**，`render_ms` 21~67ms；2.5K 底部彩条
    消失（`docs/assets/preview_single_2560_fixed_20261201.jpg`）。
  - 单通道 真实 RTSP 相机 数智技术中心_通道（2560x1440→1280x720）：**5.73fps**，
    JPEG 145~153KB，ROI 绿线与任务条正常（`docs/assets/preview_single_rtsp_fixed_20261201.jpg`）。
  - `/task/list` 36 running；状态卡片只在真断流（ISC 上游 500）出现；
    `decode gap` 只剩 ISC 重连通道 2.1~2.4s。
  - CPU 5.1 核 / 8（观看合流时），load 1m 14.6（大量设备等待，不是 CPU 打满）。
  - 最终部署（v1.4.13，去掉 `AIDETECT_PROFILE`）复验：36 running（**33 ok / 3 connecting**，
    18 MP4 全 ok、8 RTSP 全 ok、ISC 7/10；3 路是上游 `upstream no video`），
    `statusCards` 累计 **0**（容器启动后一张黑底状态帧都没发过），`tileRenders=461`。
  - **10 分钟长跑**（`all_4` 订阅不中断）：3295 帧 / 600s = **5.49fps 稳定**，每秒 3~10 帧，
    无一张黑底状态帧（最小帧 673KB 全是真画面），`RestartCount=0`、RSS **655MB**
    （修复前 1.43GB）、dmesg 无驱动错误；dmabuf 968~1001 在软阈值附近波动但**没有重启**。
- **环境说明**：修复前后盒子上还跑着 `aibox-model-web`（2~3 个 ffmpeg 吃 ~1.7 核）；
  v1.4.12 的测量在重启后（该参考服务不自启）取得，所以 1.0→2.9fps 可归因于瓦片直拷，
  2.9→7.2fps 还包含环境改善。容量上限与建议见 KI-057。
- **部署**：`aidetect:v1.4.10`（瓦片直拷）→ `v1.4.11`（HW JPEG，楔死后回滚）→
  **`aidetect:v1.4.13`（最终）**；源码已同步回工作区（`src/task.hpp`、`src/server.hpp`、
  `src/main.cpp`、`CMakeLists.txt`、`tools/jpeg_probe.cpp`）。
- **遗留**：① KI-057：36 路里 7 路 4K + 11 路 2.5K ≈ 2 倍 VPU 解码预算（生产用子码流、
  22 路 704x576）；② 合流 7fps 仍低于生产 8.7~9.2fps；③ 2.5K/4K 偶发底部彩条
  （本次 106 帧样本 0 次，尚未复现）。
### 迭代 85 — 2026-12-01 — 任务算法配置界面重构为 aibox-model-web 风格（人员底座 + 一算法一专栏 + 滑杆/输入）

- **需求**：把「任务管理 → 编辑任务」的算法配置改成 test/aibox-model-web 的布局：顶部固定
  “人员底座”参数专栏，下面每个算法一张卡片，参数用滑杆且可直接输入；界面可调参数与
  参考实现完全对齐。
- **实现（前端）**：
  - 新增 `web/src/constants/algoConfigCatalog.ts`：按 `algorithms.py` 定义 7 个算法的
    参数（默认值/范围/步进/单位/说明）与人员底座 4 参数（people_conf 0.05~0.95/0.01/0.75、
    people_deep 开关默认开、max_crop_persons 1~12/4、detect_interval_ms 50~1000/10/300）。
  - 新增 `web/src/views/bi/task-management/AlgoConfigCards.vue`：人员底座卡片 + 算法卡片
    网格；每卡片有启用开关、minor 徽标、模型说明、描述、可折叠“参数”；数字参数 =
    `n-slider` + `n-input-number` 双向绑定，开关参数 = `n-switch`；禁用卡片半透明但参数可见。
  - `AddOrEdit.vue` 移除旧的 8 列复选框 + 平铺 `n-input-number` 表单，改为
    `<AlgoConfigCards>`；保存时由组件 `collect()` 生成 `taskAlgoRequest`。
  - 后端 DTO 没有 `code`，组件用 DB 参数特征反推算法 code（safety_jacket_*→boat、
    helmet_v3*→V3、helmet_3cls_no_vest*→vest、helmet_3cls_no_helmet*→helmet、
    behavior_enable/ciga→smoking、cluster_*→gather），历史算法按名称兜底；
    `head_count`/`head` 从卡片与选择中剔除。
  - 人员底座参数保存时复制到每个已选算法的 `valueConfig`（与生产任务结构一致，
    aidetect 取全任务最大值），code 为 threshold_for_people / enable_people_deep_mode /
    max_crop_persons / detect_interval_ms。
- **实现（C++，让新参数真正生效）**：
  - `common.hpp`：ModelConfig 新增 `crop_ratio`/`crop_expand`/`max_crop_persons`/
    `detect_interval_ms`，TaskConfig 聚合后两个；parse 支持 `crop_ratio`、`crop_expand`、
    `max_crop_persons`、`detect_interval_ms`、`smoking_max_sec`、通用 `keep_sec`。
  - `task.hpp`：vest/旧 helmet 裁剪比例改用 `crop_ratio`（默认 0.5/0.7）；V3 外扩改用
    `crop_expand`（默认 1.14）；人员底座 `max_crop_persons`/`detect_interval_ms` 覆盖
    环境变量默认；构造与热更新都打印 `ui base max_crop=.. detect_ms=..` 及各算法
    `crop/expand` 便于核对。
  - `server.hpp`：`config_signature()` 纳入新字段，界面改参数后 10s 内热更新生效。
- **验证**：
  - 编辑页（测试_1）截图：顶部人员底座 4 参数（0.80/开/4/300），下面两列算法卡片，
    反光衣/安全帽V3 启用、旧安全帽禁用；滑杆与数字框同时可改，控制台零报错。
  - 参数保存/回读：人员阈值 0.80 → 0.66 → 保存 → 重新打开显示 0.66 → 还原 0.80；
    `TaskAlgoConfigDetail` 里 vest 的配置已含
    `threshold_for_people/enable_people_deep_mode/max_crop_persons/detect_interval_ms/
    helmet_3cls_no_vest_threshold/nms_thresh/exceed_num/helmet_3cls_no_vest_sec/
    helmet_3cls_no_vest_alarm_sec/crop_ratio`，V3 含 `crop_expand`，smoking 含
    `smoking_max_sec/calling_max_sec/playing_max_sec/repeat_sec` 与三个 enable。
  - 运行期：aidetect v1.4.8 日志
    `ui base max_crop=4 detect_ms=300 | vest crop=0.500000 expand=0 | helmet_v3 crop=0 expand=1.140000 | people_big conf=0.800000 deep=1`；
    界面把检测间隔改成 500 后 10s 内日志 `hot config applied models=5 rois=0 max_crop=4 detect_ms=500`，
    还原 300 后同样生效。
  - 新增任务页（无 id）同样渲染人员底座+7 张算法卡，全部未启用。
- **部署**：`web/dist` 覆盖 `.25:/data/transtation/nginx/project/aibox/dist`（旧 dist 备份为
  `dist.bak_<时间>`），刷新页面即生效；aidetect 升到 **v1.4.8**（新容器 + 旧容器
  `restart=no` 保留）。
- **aibox-model-web 运行方式澄清**：它**不是 docker**，是 Flask `python3 app.py --port 10000`
  （`run.sh` / `stop.sh`），盒子重启不会自启；本轮已重新 `bash run.sh` 恢复（pid 6756）。
- **遗留**：① `crowd_head` 在 DB 没有 algo_mode 行，界面暂不显示该卡（aidetect 仍支持）；
  ② 历史算法（person/reflectivejacket/...）用 DB 参数兜底渲染，未做滑杆目录；
  ③ DB 里 `head_count` 行仍在（界面已过滤，代码已删）；④ 卡片描述单行省略，悬停可看全。
### 迭代 84 — 2026-12-01 — 预览“一直转圈”根因修复 + 删除人数监控 + 与 test/aibox-model-web 算法对齐（v1.4.6）

- **预览转圈根因（现场实证）**：06:25 之后 9000 端口 TCP 能连、HTTP/WS 永远不应答。
  - `ss -lntp 'sport = :9000'`：LISTEN 有 socket（ino 91729915，Recv-Q 47）但**无属主进程**；
  - `ps`：`[aidetect] <defunct>`（Zl，2 线程），其中一个线程 **D 状态 wchan=msleep**；
  - `dmesg`：崩溃后每 60s 一条 `can't get lock, core:1`；JPU `open_status=1` 残留；
  - `docker logs` 末尾：`sail::Decoder::read` 段错误（`Task::run_single+0xa50`），此前
    `bmvpu_dec_create failed` / `file loop reopen: Failed to open codec`。
  - 链路：MP4 循环重开 decoder 失败时 `decoder_holder.reset()` 已释放对象但 `decoder_`
    仍指向它 → 下一轮 `decoder_->read()` use-after-free → 崩溃线程占着 VPU/JPU 驱动锁
    → 进程退出卡在 D 状态 → 僵尸进程不释放 9000 监听 socket → 前端 WS 永远握手不完成
    （表现为 `网络正在连接，请稍候…` 一直转圈），而 `restart=unless-stopped` 因 PID1
    未退出不触发，`docker restart`/普通 `reboot` 也会卡住。最后用 `sysrq-b` 强制重启恢复。
- **代码修复**：
  1. `run_single` 新增 `open_decoder()`，file-loop/reconnect 统一走它；失败时
     `decoder_=nullptr` 并退避（不再 50ms 紧循环打 VPU），读循环顶部加空指针守卫；
  2. 去掉“只要有告警就 release() 泄漏 decoder”：只有 `decoder.dump()` 异步占用时才保留
     （`decoder_dump_used_`）；此前 ring/worker 告警也会泄漏一个 VPU 解码通道；
  3. 预览检测快照年龄上限 1500ms → **5000ms**（2560 任务一轮 V3 两裁剪+vest+boat+行为
     约 4s，旧阈值导致整路一个框都不画）；V3 的 `draw_box` 随预览缩放同步缩放
     （否则头框按原图坐标画到半尺寸预览上，跑到画面外）；
  4. 新增宿主看门狗 `tools/aidetect_watchdog.sh` + systemd timer：每 60s 探
     `127.0.0.1:9000/health`，连续 3 次失败 → `docker restart`；仍不恢复 → sync 后
     `sysrq-b` 强制重启（D 状态进程只能这样清）。已装到 206.25 并 enable。
- **算法对齐（删除人数监控 + 7 算法）**：以 `test/aibox-model-web` 为唯一参考。
  - **删除人数监控（人头）**：`model.hpp` 的 `head`/`head_count` spec、插件提取名单、
    `server.hpp` 算法目录、`task.hpp` 的 `need_person/add_base("head")`、
    `docker/labels` 的“人数监控”底板全部删除；`/algorithm/list` 已无 head_count。
  - **权重/预处理**：vest/helmet/helmet_v3 的 alpha 1.0 → **1/255**；people_gather 与
    people 同 spec（1/255 + obj_only）；helmet_v3 走 1/255 后类别分数不再饱和。
  - **逻辑/参数**：people 单阈值（people_conf，删除 draw_conf 0.8 分档与形状门）；
    deep 仅 `frame_w<2500`，1920~2499 同时跑 deep+整帧 NMS0.5；V3 改两人形裁剪
    （114% + 头肩 1.36W×0.85H）、模型头框绘制/人形框跟踪、去重 IoU0.45、未戴优先；
    vest 顶部 50%、去掉 48×96 最小裁剪与 0.95/0.99 就地抬阈值；旧 helmet 顶部 70%
    +整框回退；behavior 上半身 110%W×60%H、0.4 过滤/0.5 分类、1s/10s/10s 确认；
    boat 改 YOLOv8 三尺度解码 + 宽度分支（<2500/≥3000 class3≥0.3；2500~2999 alpha
    1/255、class1/5≥0.15 或 class0/2/4、无救生衣框且 h≥1.2w 判未穿）；
    boat 标签改“未穿戴救生衣”，旧 helmet 改“未佩戴安全帽”，gather 标签用“人员聚集”。
  - **跟踪/确认**：IoU 0.12 + 中心距 0.75×max(w,h) 兜底、≥2 次命中才确认、
    confirmed 2s/普通 max(3000, keep+grace+1000) TTL。
  - **可视化**：V3 只红头框、人形框仍蓝；vest/helmet/boat/gather 红人形框；
    标签按框顶向上堆叠；base 蓝框按绘制框 IoU>0.4 抑制。
- **验证**：
  - 恢复后 `curl -m 5 -o /dev/null -w '%{http_code}' :9000/health` = **401（1ms）**，
    `/task/list` 36 路（32 ok / 4 connecting，上游故障）；
  - 浏览器 `WS /ws/frame` 10s 收 **80 帧** 1920×1080；任务通道 704×576/1080p/4K
    抓图均有框：测试_18 四人（未戴安全帽/未穿反光衣/未穿戴救生衣/打电话）、
    测试_2 两人（4K，三类标签）、安全帽检测 office（红人形框+红头框+两行标签）；
  - `preview dets=2 persons=1 age=1088` 证明框来自有效检测快照；
  - `/algorithm/list` = people_gather/helmet/vest/smoking_call（无 head_count）；
    容器 `/app/labels` 17 块底板、无“人数监控”。
- **部署**：`aidetect:v1.4.2`→`v1.4.6` 热更（每次换容器 + sysrq 重启；旧容器改名后
  `restart=no` 保留回滚）。镜像内容物 md5 见部署日志。
- **遗留**：① boat 2500~2999 分支的 R/B 交换变体未实现（`convert_to` 不支持
  BGR_PACKED，先按正常 RGB 跑顶部 70% 裁剪，已记 KNOWN-ISSUES KI-039）；
  ② `people_conf` 仍取任务下发值（本机 0.8），与 `test/aibox-model-web` 代码默认 0.75
  不同；③ 前端“转圈”文案仍只显示网络连接（服务端已恢复自动重启，文案优化未做）；
  ④ 现场仍有 4 路 ISC 上游 `Input/output error`（非本服务问题）。
> 只追加，不修改旧条目；最新在最上面。
> 一条 = 一次可验证的交付，不是「今天工作了 6 小时」。
> 「验证」必须写命令 + 真实结果，只写「测试通过」等于没写。

### 迭代 83 — 2026-11-21 — 人头框没框住头：改用"人形框顶部头区"几何

- **现象（用户截图）**：所有通道的人头框都偏在头顶上方/脖子或胸口，框不住头。
- **定位**：V3（`minor_helmet.bmodel`，输出 `[1,1344,7]`：4 box + 3 class）的原生框不能用：
  - 它同时输出 `人员` 类（class 2），该类的框覆盖"头+上半身"（实测 anchor 框 `108,-23,138,60`@256，
    高度 83px ≈ 人的 1/3，且 **y1 为负**、高于人形框顶部）；
  - 我们把该类框直接映射回原图并 clamp 到人形框内，结果就是"框在头顶之上/胸口"。
- **实现**：不再用模型原生框，改为**由人形框推导头区**：水平居中、宽 64%、从人形框顶向下 22% 高度
  （`head_box`），合规（戴帽）画蓝头框、违规画红头框（5s 后），人形框仍蓝色。
- **验证**（v1.3.0，测试_18 704×576，放大 3 倍逐像素检查）：4 个工人的小蓝框都**正好套在头部**
  （蓝安全帽/黑发都在框内），人形框与标签不受影响。

### 迭代 82 — 2026-11-21 — 救生衣裁剪对齐生产 114%

- **RE 依据**：`MinorBoatLifeJacket::boxesCropPolicy` 三个比例字节 = `0x72`（114），
  即裁剪 = 源人形框的 114%；我们此前是 110%。
- **探针实测**（`boat_probe`，alpha=1.0 —— 救生衣模型 spec 就是 0~255 不归一化，
  之前用 1/255 探测全是 0，已纠正）：
  - 测试_15 工人 A（未穿）：expand 1.00/1.10/1.14/1.20 → "未穿救生衣" = 0.953/0.873/**0.999**/0.994
  - 测试_15 工人 B（未穿）：0.351/0.895/**0.954**/0.985
  → 1.14 比 1.10 更稳定、更高（B 从 0.895 → 0.954）。
- **实现**：`task.hpp` 救生衣裁剪 1.10 → **1.14**（居中扩边 7%）。
- **验证**（v1.2.5）：测试_15 `no-lifejacket=0.574`（改前 0.354）、测试_8 `0.861`、测试_2 `1.000`，
  均为"确实没穿救生衣"的正确判定；36 路正常启动（26 ok / 10 connecting，上游故障未恢复）。

- **补：属性最小裁剪真正生效（48×96）**：上一轮把默认值改成 48 的改动没落到源码（仍是 40），
  导致测试_18 那个 **40px 宽**的黄背心工人仍被判"未穿反光衣"。修正默认值后（v1.2.7）：
  - 测试_18：4 个工人**只有蓝色人形框，无任何误标**（<48px 不做属性分类）；
  - 测试_2（4K，白 T 恤无背心）：仍正确给出红色"未穿反光衣/未穿救生衣"；
  - 测试_15/8 救生衣（1.14 裁剪）：0.574 / 0.861，判定正确。

### 迭代 81 — 2026-11-21 — 色彩范围假设被证伪；运行期分数随时相波动

- 按迭代 80 的假设实现"NV12→RGB 走 `convert_format`（与预览同一 CSC）再归一化"（v1.2.4），
  用 draw_conf=0.25 观察测试_17：**0.38~0.44，与改动前的 0.35~0.43 基本一致**；
  同时段测试_1 仍是 0.84~0.93。日志里没有 `csc rgb` 警告，说明 CSC 路径生效但**分数没变**。
- 回看离线数据：测试_17 全片逐秒扫描为 0.54/0.56/0.57/0.53/0.47/0.49/0.46/0.52，8s 后 ≈0.01
  —— 分数本来就**随时相在 0.35~0.57 之间波动**，运行期取到的正是其中较低的时刻。
- 结论修正：迭代 80 的"limited range 导致分数偏低 0.2"**不成立**（TV-PNG 实验里 ffmpeg 的
  range 滤镜还改变了其它因素，是误导）。测试_17/4 的真实情况是：该人员全程最高 ~0.57，
  **永远到不了生产告警要求的 0.8**；这不是我们参数/预处理没对齐。
- 保留：CSC 路径（与预览一致、开销仅 832×480 一次转换）、deep 诊断日志、draw_conf=0.8 默认值。
- 部署：`aidetect:v1.2.4`，36 路，27 ok / 9 connecting（上游仍在恢复中）。

### 迭代 80 — 2026-11-21 — 找到运行期分数偏低的根因：色彩范围（limited vs full）

- **现象**：同一帧、同一模型、同一瓦片几何：
  - 离线 `tile_probe`（ffmpeg 抽帧 JPEG，**full range**）→ `max_obj=0.5703`
  - 运行期（解码 NV12，**limited range**）→ deep 诊断实测 **0.35~0.43**
- **对照实验**：把同一帧用 `ffmpeg -vf scale=out_range=tv` 压成 limited 范围再跑 → **0.3691**，
  与运行期 0.35~0.43 吻合；说明差异来自**色彩范围**，不是瓦片几何/阈值。
- **含义**：生产的输入流水线会做 limited→full 扩展，我们的 `bmcv.convert_to(alpha=1/255, beta=0)`
  不做扩展，于是**所有人形分数系统性偏低约 0.2**；这解释了为什么测试_17/4 到不了 0.8，
  而生产同样阈值却能出框。
- **顺带修复**：`AIDETECT_PEOPLE_DRAW_CONF` 之前解析在"people 阈值循环"之后 → 构造期不生效；
  改为在使用处直接读环境变量（v1.2.3），临时把 draw_conf 设成 0.25 才看到上面 0.35~0.43 的真实分数。
- **新增运行期诊断**：deep 通道每 10 秒打印 `deep diag frame=WxH tile=WxH xy=.. hits=a/b/c/d conf=..`
  （空轮也打），用于区分"没跑"与"跑了但没命中"。
- **下一步**：实现真正的 limited→full 扩展（试 `bmcv` 的 YUV→BGR 或按通道修正 alpha/beta，
  注意 beta 不能把暗部裁掉），然后用测试_1/2/6 复测分数是否回到离线水平。

### 迭代 79 — 2026-11-21 — ISC 断流定位为上游媒体服务器故障（非我们代码）

- **直接调用平台接口**（`POST /artemis/api/video/v2/cameras/previewURLs`，同一 appKey/签名）对一个
  connecting 通道的相机：
  - `rtmp streamType=1` → `code=0 success`，返回 `rtmp://10.10.69.250:1935/live/openUrl/fUgAyo8`
  - `rtmp streamType=0` → 同样 success
  - `rtsp streamType=1` → `rtsp://10.10.69.250:554/openUrl/fUSlcGI`
  → **URL 解析完全正常**，不是签名/协议/会话池问题。
- **在容器内用纯 ffmpeg 拉这三个 URL**：
  - rtmp：`Input/output error`
  - rtsp（tcp）：`Invalid data found when processing input`
  → 平台发得出 URL，但**媒体服务器当前不供流**；生产盒子同一时刻日志里也是
  `Chn:N Open Input Source Input/output error,-5` / `Connection timed out,-110`（24 个通道）。
- 结论：10 路 connecting 是**上游平台故障**；我们的 ISC 解析/重试/错误上报链路工作正常
  （RTMP 对齐生产、优雅释放会话、按退避重连）。
- **dmabuf**：18:23 实测 **837**（17:58 为 841）→ 池化后继续稳定、无增长。

### 迭代 78 — 2026-11-21 — 小目标出框实验（0.5+形状门）→ 回滚到 0.8

- 想法：把"出框阈值"降到 0.5、但只对**形状像人**（高≥24px、宽高比 0.12~0.9）的低分框出框，
  属性分类仍用 0.8，这样测试_17/4 的远景工人能出框、4K 屋檐误检被形状门挡住。
- 实现：`task.hpp` 增加形状门 + `people_draw_conf_` 默认 0.5（v1.2.0）。
- 实测：测试_17 依然**没有框**；查运行期日志发现 base/deep 检测在该路**完全没有输出**
  （连 `base people_big box=` 都没有），即运行期 deep 4 瓦片在 0.5 下也没有任何检测；
  而离线 `tile_probe` 对同一段视频的抽取帧能到 **0.55~0.57**。
  → 该人员处于模型的可检测边界（0.5~0.57），解码帧与 JPEG 抽取帧的细微差异就会翻转检测结果，
  不是阈值参数问题；继续降到 0.4 会把 4K 远景误检重新引进来。
- 处置：默认值回滚 **0.8**（v1.2.1），形状门保留（对 <0.8 的框生效，当前无副作用）。
- 结论（objective ①）：4K 框错位/框乱飞已修；测试_17/4 属于**片源处于检测边界**，
  需要生产"告警那一帧"逐帧比对才能进一步判断（生产 DB 里没有这几段测试片的告警记录，已确认）。

### 迭代 77 — 2026-11-21 — dmabuf 稳定性实测结论 + 救生衣探针

- **dmabuf 逐分钟采样（v1.1.9，36 路，含 10 路 ISC 反复重连）**：
  `17:52 843 → 17:53 839 → 17:54 843 → 17:55 844 → 17:57 842 → 17:58 841`，
  同期每分钟 49~100 条 ISC 重连日志、33~60 条 gateway 错误 —— **dmabuf 围绕 840 小幅振荡、无增长趋势**。
  结论：迭代 74 的推理输入双缓冲池把"每轮新建 BMImage"的泄漏点堵住了；
  840 是 36 路解码器 + 池化帧的稳态基线（生产用 DecodePool 共享解码器只有 ~133，我们单解码器模式偏高）。
  看门狗阈值 1000 仍够用，但基线离阈值不远，后续可考虑按组共享解码器进一步降低（KI-052 更新）。
- **新工具 `tools/boat_probe.cpp`**：救生衣检测模型的裁剪探针（YOLO 输出 [1,1344,10]，
  自动处理转置，按 expand 比例裁剪并输出各类最大分数）。
  实测：测试_8（钢栈桥，无人穿救生衣）两人裁剪全部 `hits=0`（模型不误报）；
  测试_15（Y 堆场，两人穿反光背心、无救生衣）模型输出"未穿救生衣"——与事实一致。
  即救生衣模型本身行为正常，误报主要来自**在非水域通道启用了该算法**（任务配置层面）。
- **救生衣裁剪**：生产 `MinorBoatLifeJacket::boxesCropPolicy` 比例字节 = 114（人形框 114%），
  我们当前 1.10；等有"穿救生衣"正例样本时再一起验证是否改为 1.14。

- **测试_17 小目标继续取证（生产 DB + 密集扫描）**：
  - 生产 `edge.db` 近 3000 条告警里 995 条带 `BoxConfidence`：**min=0.8002、p10=0.823、中位 0.895、max=0.961**
    → 生产的"人形框置信度"被**硬性钳在 0.8**，说明生产的人形阈值同样是 0.8，不是"生产阈值更低"。
  - 用 people_big 4 瓦片对测试_17 全片逐秒扫描（0~20s）：最高 **0.5703**（ss=2），8s 后人员离开画面（≈0.01）。
  - 模型体积对比：生产 `libalg_plugin_people_big.so` = 7,993,424B，我们 `people_big.bmodel` = 7,943,024B
    （差值 ~50KB 为 ELF 头），基本同一模型。
  - 结论：这条测试片里该人员在我们模型下最高 0.57，达不到生产告警要求的 0.8 —— 属于**片源/模型版本差异**，
    不是阈值参数没对齐；继续 REA 的收益有限，建议后续拿生产原始告警时刻的帧做逐帧比对（待办）。

### 迭代 76 — 2026-11-21 — 生产裁剪策略 REA + dmabuf 基线实测

- **REA（只读反编译 `libEdgeSystem.so`）新证据**：
  - `PeopleMethod::imageCropPolicy()` **直接 return 0**（人形检测不做裁剪，整帧/整瓦片推理）；
  - `PeopleMethod::onMethodModelRequired()` 填充 ModelAttr：`+0x158`=类型、`+0x17c`=8、
    三个 scale 字段 `+0x16c/0x170/0x174 = 1.0f`，随后按 `+0x208` 的 batch 数扩容；
  - `MinorBoatLifeJacket::boxesCropPolicy()`：判 AlgoBit `0x98`，裁剪矩形 = 源人形框，
    crop type = 0，三个比例字节 `+0x20/+0x21/+0x22 = 0x72 (114)`，
    即**救生衣裁剪 = 源人形框的 114%**（我们现在是 1.10，差 4 个百分点，待用正例再验证是否改为 1.14）。
- **dmabuf 实测（池化后）**：v1.1.9 启动 10 分钟第一次采样 `dmabuf=844 rss_mb=408`；
  用 `sudo ls -l /proc/<pid>/fd | grep -c dmabuf` 复核 17:46 = **846**，2 分钟内基本不变
  → 说明 844 主要是 36 路解码器 + 各任务池化帧的**稳态占用**，不是每轮泄漏；
  需要数小时趋势才能最终确认（KI-052 继续观察）。
- **工具**：`tools/attr_probe`（人形检测 + 任意分类模型，支持 rect 模式）已成为裁剪/阈值校准的标准手段。

### 迭代 75 — 2026-11-21 — ISC 走生产同款 RTMP（不再是 RTSP）

- **证据（生产盒子只读）**：`/data/app/Content/app.log` 里 ISC 通道**全部**是
  `rtmp://10.10.69.250:1935/live/openUrl/...`（rtmp 26957 条，rtsp 0 条）；
  我们用 `AIDETECT_ISC_PROTOCOL=rtsp`，而任务地址里还带 `protocol=rtsp`，
  平台网关对 RTSP DESCRIBE 返回 500 → 通道长时间 connecting。
- **实现**：`task.hpp` 里候选地址的协议改为**环境变量优先**（原先地址里有 protocol= 时忽略环境变量）。
  部署 `AIDETECT_ISC_PROTOCOL=rtmp`。
- **验证**：部署后部分通道已改用 rtmp；仍有 10 路 connecting，但生产盒子同一时刻
  也有 **24 个通道** `Input/output error,-5` / `Connection timed out,-110` → 说明是上游
  平台（10.10.69.250）自身不稳定，不是我们进程泄漏。

### 迭代 74 — 2026-11-21 — 4K 预览框错位、反光衣穿/不穿校准、推理输入池化（v1.1.3）

- **4K 预览框/标签缩到左上角 1/4（测试_6 4096×2160）**：定位为 `render_jpeg` 用成员
  `frame_w_/frame_h_`（4096×2160）计算缩放，但预览线程传进来的已经是 `preview_img_`（1024×540）
  且检测框已按 `pv_scale` 缩过一次 → 二次缩放。改为用**传入帧自身尺寸**计算 sx/sy。
  验证：测试_6 蓝框正确套在右侧黄背心工人和左侧工人身上。
- **反光衣穿/不穿校准（4K 正例，用户提供方向）**：`tools/attr_probe` 在 4096×2160 实测：
  - 未穿（测试_2 白 T 恤工人，215×527 / 155×411）：上半身裁剪 head0 = **1.00 / 1.00**
  - 穿（测试_6 黄背心 155×334、测试_7 172×321）：上半身裁剪 head0 = **0.50 / 0.71**（运行期框实测 0.80）
  - 整人裁剪对两者都给 0.96~1.00（无区分度）→ 这就是"人人判未穿"的根因
  改为：反光衣裁剪 **上半身 50%**，阈值下限 **0.95**（生产默认 0.9 仍落在穿者散布区间内）。
  验证：测试_6 黄背心工人不再出现"未穿反光衣"；测试_2 白 T 恤工人仍然正确报"未穿反光衣"。
- **dmabuf 泄漏（对齐生产池化）**：`process_frame` 原来每轮 `sail::BMImage copy(...)` 新建后交给推理
  队列 → 20h 涨到 1003。改为**每任务双缓冲池**（`infer_buf_[2]` + `in-flight` 原子标记），
  推理线程 `detect()` 结束后通过 `InferJob::release` 归还缓冲；丢弃旧 job 时也归还。
- **其他**：设备属性 log 增加 box/frame 尺寸（便于定位坐标问题）。
- **抽烟标签按类显示**：行为算法原来把所有启用类拼成"抽烟/打电话/玩手机"，打电话也显示成"抽烟"
  （测试_1/18 的"误报抽烟"其实就是打电话）。改为按命中类显示 **抽烟 / 打电话 / 玩手机**。
- **V3 头部框放开最小尺寸**：V3 是"人头检测器"，最小人形框放宽到 24×48（分类器仍用 48×96），
  704×576 通道也能画出人头框（测试_18 已可见合规安全帽的蓝色人头框）。
- **属性最小裁剪 40×80 → 48×96**：<48px 宽裁剪上 4 头分类器对穿/不穿无区分度，跳过分类后
  测试_18 穿背心工人不再误报，未穿背心的棕衣工人仍正确报"未穿反光衣"。
- **低分辨率不再硬判**：<48px 宽的人形裁剪上 4 头分类器对穿/不穿都给 0.95~1.00（无区分度），
  属性最小裁剪由 40×80 提到 **48×96**，测试_18 的穿背心工人不再出现"未穿反光衣"误报，
  而测试_18 未穿背心的棕衣工人仍正确报"未穿反光衣"。
- **验证**：v1.1.3/v1.1.4 部署 206.25，36 路启动；测试_6（4K）蓝框正确、无误报"未穿"；
  测试_2 正确报"未穿反光衣/未戴安全帽（pending）"；CPU ~360%、RSS ~477MB。
- **待继续**：测试_17/4 小目标（obj 0.47~0.56）出框原因（继续 REA 生产人头/人数模型）；
  抽烟在上半身裁剪后的误报率需再抽样；dmabuf 池化后的长期趋势需观察。

### 迭代 73 — 2026-11-21 — 误检框/抽烟裁剪/人头框/看门狗优雅退出（v1.0.9）

- **现场问题**：① 4K 通道（测试_6/7）远处屋檐出现大量误检框、近处人没框；② 测试_17/4 无人形框；
  ③ 测试_1/18 报“抽烟”；④ 测试_2/6/7/8/15/16 框乱飞；⑤ 穿背心判未穿、未穿漏检；
  ⑥ 画面只有人形框没有人头框、未戴安全帽检不出；⑦ 全部 ISC 通道无画面（资源泄漏/看门狗）。
- **定位**：
  - 框乱飞/屋檐误检 = 迭代 72 把基础出框阈值降到 0.5，people_big 在 4K 远景纹理上 0.5~0.6 的
    误检全部被画出来；生产基础阈值就是 0.8。→ **恢复 `AIDETECT_PEOPLE_DRAW_CONF` 默认 0.8**，
    与 `threshold_for_people` 一致（低于 0.8 的人形不再画框/裁剪）。
  - 抽烟误报 = 行为模型用了**整个人形框 +10%**（256×256 下香烟只有几个像素）；生产行为算法
    （minorId=4）用**上半身**裁剪 → 改为上 60%（宽 1.10、上边 -5%）。
  - 人头框缺失 = 我们只在“未戴安全帽”命中时画框；生产对每个检出的头部都画框（合规=蓝框）。
    → V3 增加“合规安全帽”头部蓝框输出（class1 最佳框，映射回原图），违规时该框 5s 后变红。
  - 全部 ISC 断流 = 15:26 看门狗因 dmabuf=1003 直接 `_exit(0)`，**未关闭解码器 → 上游 ISC 会话
    不释放 → ISC 对所有通道返回 500**；容器随后 Exited(255)，重启策略未生效（本次 `docker start`
    才恢复）。→ 看门狗改为**先 `TaskManager::stop_all()` 优雅停任务**（逐个 `Task::stop()`/`join()`，
    触发 RTSP TEARDOWN）再退出；另新增 `server.hpp: stop_all()`。
- **验证**（2026-11-21 15:55，`aidetect:v1.0.9`，206.25）：36 路全部启动（26 ok / 10 connecting，
  连接中的均为 ISC 上游 500 未恢复）；测试_18 复核：近处 4 个工人蓝框正确、只有“打电话”那一个人
  红框（他确实举手机贴耳，标签“抽烟/打电话/玩手机”为真阳性），穿背心工人不再被误标“未穿反光衣”
  （小裁剪被 40×80 门槛拦住）。
- **未完成/待办**：① ISC 上游 500（10 路 connecting）需等上游会话过期或联系上游，非本地参数可解；
  ② dmabuf 缓慢泄漏（20h 涨到 1003）根因未除——推断为每帧 `sail::BMImage` 新建供推理队列使用，
  需改成生产式**池化输入双缓冲**；③ 4K 通道反光衣正例校准（测试_6/7）尚未做；④ 测试_17/4 人形
  obj 0.47~0.56，生产能出框的原因仍需继续 REA（疑为生产人头模型/人数模型另有输出）。

### 迭代 72 — 2026-11-20 — 目标框显示状态机对齐生产 + 反光衣/安全帽裁剪对齐（v1.0.8）

- **需求**：① 生产的目标框显示逻辑是「检出人形/人头 → 蓝框；出现告警目标 → 仍蓝框但带蓝底白字；
  连续 5s → 对应人形/人头框变红 + 红底白字；反光衣/安全帽/抽烟/救生衣用人形框，安全帽V3用人头框，
  两者互不干扰」。② 反光衣/救生衣「所有人都判未穿」、测试_3/4/5/6/7/17 连人形框都没有。
- **REA/反编译证据（生产 `libEdgeSystem.so` + 生产告警图，全程只读）**：
  - 生产告警图：`NoVest` 告警画的是**人形框（全身）**+ 红底白字；`NoHelmet` 告警画的是**人头框**+
    红底白字 → 证实「反光衣等用人形框、安全帽V3 用人头框」。
  - `MinorVest::boxesCropPolicy`：`cv::Rect = 源人形框`，并把 CropPolicy `+0x20/+0x22`
    写成 `0xFF/0xFF`（100% 宽高）→ **反光衣用整个人形框裁剪**，不是我们原来的“上 30%”。
  - `MinorHelmetDet::boxesCropPolicy`：检查 minorId 195，状态==2 且 `>5000ms` 时切换/打印
    → 生产确认态就是 **5 秒**（与我们 keep_ms 一致）。
- **实现**（`src/task.hpp`）：
  - **显示状态机**：基础人形/人头检测框以蓝色绘制（此前只在属性触发时才画框，所以“看不到人”）；
    告警目标未确认时画**蓝框 + 蓝底白字标签（带倒计时）**；连续 5s 确认后画**红框 + 红底白字标签**；
    同一人被属性框覆盖时隐藏蓝色基础框（一人一框）；V3 的告警框改为**裁剪内检出的头部框**
    （从 256×256 裁剪坐标反算回原图），人形框保持蓝色 → 人形/人头互不干扰。
  - **反光衣裁剪**：由“人形框上 30%”改为**整个人形框**（RE 对齐）；
  - **置信度拆分**：基础人形检测用 `AIDETECT_PEOPLE_DRAW_CONF`（默认 0.5）出框/裁剪，
    `threshold_for_people`（0.8）作为属性分类的准入门槛，避免远处小目标完全无框；
  - **属性最小裁剪**：`AIDETECT_ATTR_MIN_CROP_W/H`（默认 40×80），小于该尺寸不做属性分类，
    避免 704×576 片源上 30~40px 的人被 4 头分类器一律判“未穿”。
- **验证**（2026-11-20 19:40，容器 `aidetect:v1.0.8`，206.25）：
  - 测试_18（704×576）：4 个工人都有**蓝框**，其中一人显示**蓝底白字**「未戴安全帽 5s」（倒计时中），
    已确认者显示**红底白字**（抽烟/打电话/玩手机、未穿救生衣、未穿反光衣）；
  - 测试_1（2560×1440）：连续 5s 后**人形框变红**+红底白字标签
    （`docs/assets/display_blue_red_person_box_20261120.jpg`）；
  - 测试_17（1920×1080，人形 obj 仅 0.47~0.56）：仍无框——低于 0.5 的绘制阈值，
    这是片源本身人员只有 ~30px 高导致的，生产同阈值同样检不出。
- **已知限制（诚实记录）**：4 头反光衣分类器在 38~50px 宽的人形裁剪上，对“穿/不穿”都输出
  `head0≈0.95~1.00`（`attr_probe` 实测，已排除归一化 1/255、BGR、拉伸/letterbox 差异）；
  4K（155~215px 宽）时无背心人员同样给 1.00（正确），但缺高分辨率“穿背心”样本做正例校准。
  因此低分辨率片源上的反光衣标签仍可能误报，下一步需用生产 4K 正例做阈值/类别校准。

### 迭代 71 — 2026-11-20 — 人形检测对齐生产：obj 计分 + deep 模式 4 块 0.6 瓦片（v1.0.4）

- **现象**：MP4 测试通道（片源=生产告警视频）完全不出人形框，反光衣/安全帽/抽烟/救生衣
  也就永远不触发；Web 任务参数已与生产一致。
- **REA/反编译结论（生产 `libEdgeSystem.so` 只读，符号+DWARF 可用）**：
  - 生产是 **MajorMethod（人形/人头/人群）→ MinorMethod（反光衣/安全帽/抽烟/救生衣）
    两段式**：`PeopleMethod` = 人形主检测；`MinorVest`/`MinorHelmetDet`/
    `MinorCigaretteFeature`/`MinorBoatLifeJacket` 都从人形框裁剪再推理
    （`boxesCropPolicy` 决定裁剪区，`MajorMethod::execute` 收 `vector<CropPolicy>`
    说明一帧可跑多块裁剪）。**用户判断正确：六种算法都建立在人形检测之上。**
  - 生产 `enable_people_deep_mode` 的真身是
    `get_deep_mode_board_boxes_from_any_detection`：按 **0.6×W/H 切 4 块（20% 重叠）**
    逐块推理再合并（字面量池 `0x1633d98 = 0.6`、`0x1633da0 = 0.4`，
    `ldr d2` 后算 `w*0.6 / w-w*0.6`，矩形数组长度 4）。
  - 生产人形阈值走 `getThresholdFromVideoTask(TaskSpace, "threshold_for_people")`，
    `table_threshold` 默认 **0.8**（人形检测基础阈值），与任务配置一致。
- **根因 1（人形分数被砍半）**：我们的 `postprocess_yolov5` 用
  `score = obj * sigmoid(class_logit)`；`people/people_big` 的 4 个类别列在导出模型里
  恒为 0 → `sigmoid(0)=0.5`，0.89 的人形变成 **0.44**，永远过不了 0.8 的
  `threshold_for_people`。生产按 **obj 计分**（阈值 0.8 直接作用在 obj 上）。
- **根因 2（deep 模式没实现）**：我们只把模型换成 `people_big`，仍把整帧
  2560×1440 letterbox 进 832×480。实测同一帧：整帧 `max_obj=0.05`，
  0.6 瓦片 `max_obj=0.89`——远处工人在整帧里直接消失。生产 deep 模式跑 4 块瓦片。
- **根因 3（热更新丢 deep 标记）**：`update_config` 重建 `models_` 时没把
  `people_deep` 写回基础人形 `ModelRuntime`，配置一旦热更新过 deep 就静默失效。
- **修复**（`src/model.hpp`、`src/task.hpp`）：
  - `ModelSpec.obj_only`：`people`/`people_big` 置 true，`postprocess_yolov5` 用 obj
    计分且只出 1 个类别框；
  - `infer_detection_rect()`：按裁剪矩形做 VPP crop+letterbox+推理+坐标回映射；
  - `run_detection()`：`people_deep` 且帧 > 1.5×模型输入时，按 **0.6/0.4 四点切 4 块、
    NMS 合并**，结果缓存 `people_deep_interval_ms_`（默认 1200ms，可
    `AIDETECT_PEOPLE_DEEP_INTERVAL_MS` 调），避免每帧 4 次推理打满 TPU；
  - 热更新路径补 `rt->config.people_deep = deep`。
- **验证**（2026-11-20 11:25，容器 `aidetect:v1.0.4`，206.25）：
  - 测试_1（2560×1440 排水渠告警片）：`deep people tiles=4 boxes=1 best=0.84~0.94`，
    随后 `model=vest detections=1`、`model=smoking_call detections=1`；预览截图可见
    同一人身上的三行标签「抽烟/打电话/玩手机」「未穿救生衣」「未穿反光衣」
    （`docs/assets/mp4_deep_people_detected_20261120.jpg`）。
  - 测试_6（3840×2160）同样 `deep ... boxes=1 best=0.887`。
  - 18 路 MP4 **全部 ok**，整机 31 ok / 5 connecting（5 路均为 ISC upstream 无流）；
    60 秒轮询 health **翻转 0 次**；CPU ~465%、RSS ~685MB。
- **代价/遗留**：deep 模式每 1.2s 每任务 4 次 832×480 推理，整机 CPU 由 ~365% 升到
  ~465%；`people_deep_interval_ms_` 是唯一节流旋钮。若后续 TPU 吃紧，先调大该间隔。

### 迭代 70 — 2026-11-19 — MP4 通道闪烁与告警视频丢失（v1.0.2 已部署 206.25）

- **现象**：所有 MP4 通道预览每 2~4 秒黑屏白字「正在重连」再回到画面；告警只有图片，
  视频目录空或文件名 `19700101_*`。
- **根因 1（闪烁）**：MP4 走 `sail::Decoder` 直连本地文件，**没有按帧率节流**。上传片源
  只有 3~9 秒（20/6/25fps），直连解码不到 1 秒就播完 → `read()` 返回 EOF；代码把 EOF
  当"连续 5 次读失败"，先 `publish_status("正在重连监控视频流...")`（黑底白字状态帧）
  再重开。实测 `decoder reconnected` **125 次/分钟**（16 路 MP4 合计），画面因此反复闪。
- **根因 2（告警视频）**：容器 env 沿用 alpha 压测值 `AIDETECT_NO_DUMP=1` +
  `AIDETECT_ALARM_RING=0`：packet ring 不启动、sail dump 被禁用，只剩 `--dump-only`
  worker，而 worker 打不开 ISC 的一次性 URL（rc=5/139）→ 无视频。
- **根因 3（1970 文件名）**：`save_alarm` 把 `now_ms()`（steady_clock）当 wall clock 用，
  告警图片/视频文件名变成 `19700101_*`；packet ring 的选窗走同一 steady 时间轴，反而
  对不上按 wall 时间传入的窗口。
- **修复**（`src/task.hpp`、`src/alarm_recorder.hpp`）：
  - `probe_file_fps()`（libavformat）读片源帧率，读到帧后按 `1000/fps` 节流，MP4 恢复
    真实速度循环；
  - 文件 EOF 直接当循环点：**立即重开、不推状态帧**（保留最后一帧），不再进 5 次失败重连；
  - 读失败不再立刻刷黑屏：连续 3 次（≈0.6s）才推「正在重连」，单次丢帧保留上一帧；
  - 告警时间改用 `system_clock` 反推帧时刻（`wall_now - (steady_now - frame_steady)`），
    `AlarmRingRecorder` 同步改 wall clock，文件名与选窗一致；
  - packet ring 只在有网关本地 fan-out（`ring_url_`）时启用，避免给 RTSP 相机开第二条
    会话（实测会挤掉解码会话）；无 fan-out 的通道继续走 `--dump-only` worker。
- **部署**：`.25` 上 `cmake -S . -B build/aidetect` 重编译 → 镜像 `aidetect:v1.0.2`；
  容器不再注入 `LD_LIBRARY_PATH`/`NO_DUMP`/`ALARM_RING`，显式 `AIDETECT_NO_DUMP=1`。
- **事故**：调试中一度把 18 路 MP4 也塞进 ffmpeg 网关 + 全通道 ring，触发 codec-open
  风暴，**VPU 会话耗尽**（`bmvpu_dec_create failed`、全盒 `Failed to open codec`，重启
  进程无效），按迭代 69 结论**重启盒子**才恢复。
- **验证**（2026-11-19 23:51，容器 `aidetect:v1.0.2`）：
  - `/task/list`：36 running、**33 ok / 3 connecting**（3 路是 ISC 侧老问题）；18 路 MP4
    **全部 ok**、帧龄 17~113ms；60 秒 polling health 翻转 **0** 次；`decoder reconnected`
    **0**（修复前 125 次/分）。
  - 预览 WS `/ws/frame` 抓 14s：**106 帧**、JPEG 301~323KB、无一张黑底状态帧
    （`docs/assets/preview_mp4_no_flicker_20261119.jpg`）。
  - 告警：`POST /debug/trigger_alarm` 打 ISC 任务 → `packet ring clip frames=249
    duration_ms=9946`，`helmet_v3/video/20261119_235229.mp4` 1.2MB，ffmpeg 识别
    H.264 1280×720/9.95s；RTSP 任务同样出片；图片 `20261119_235229.jpg`（不再是 1970），
    见 `docs/assets/alarm_image_isc_v102_20261119.jpg`。
  - 资源：CPU ~290%、RSS ~600MB、ffmpeg 9 个（仅 ISC 网关）。
- **遗留**：4K MP4 预览偶发底部彩条（106 帧样本里 1 帧，<1%），与解码输出/JPEG 截断
  有关，本轮未处理；`NO_DUMP=1` 下 RTSP 通道的告警视频由独立 `--dump-only` 进程生成，
  只有后置窗口、没有真正的 pre-roll。

### 迭代 69 — 2026-11-16 — 单体化两次尝试的硬结论：本机 sail 解码器撑不住 36 路直连；回归混合形态

- **尝试 A：36 路全部 per-channel `sail::Decoder` 直连**：初期 24 路可用，但 36 路全开时
  VPU 解码会话耗尽 → **全盒解码失效**（`Failed to open codec`），且**重启进程也无法恢复、必须重启盒子**。
- **尝试 B：`DecodePool`（4×MultiDecoder）多模式直连**：能跑起来（ffmpeg=0、33 ok），但
  1) 某通道 URL 失效后库内部 `Try to reconnect` **死循环刷日志、吃满 CPU**（一次刷出上千行）；
  2) 长时间运行 dmabuf 涨到 1046，随后大面积 stalled；
  3) `MultiDecoder::dump` 进程内录制会**堆损坏崩溃**（finalize_video → free 报错）。
  已给重连加 remove+退避+重新 resolve（`aidetect_mb`），但库内部循环在读取返回前就已启动，治标不治本。
- **结论**：本机 sail/VPU 条件下，“36 路全进程内”不可行；**稳定形态是混合**：
  非 ISC 24 路进程内直连解码 + ISC 10 路走 ffmpeg 网关（网关只做拉流转封装，解码仍在本进程）。
- **当前部署**：`aidetect_v103`（单模式 + 混合直连），36 路 **33 ok / 3 connecting**、`ffmpeg=9`、
  线程 197、RSS **554MB**、dmabuf 809。源码默认已把 ISC 直连关掉（`direct_decode_enabled() && !isc_source`），
  避免再次把盒子解码器拖死。
- **部署效率问题**：本轮触发 4 次 KI-029（docker stop 挂死/容器 D 状态），每次都要重启盒子；
  恢复流程固定为“重启 → rm 旧容器 → rename 预备容器 → start”，约 4 分钟。

### 迭代 68 — 2026-11-16 — 36 路单体架构达成：DecodePool(MultiDecoder) 进程内解码，ffmpeg 进程归零

- **做法**：`AIDETECT_DECODE_MODE=multi` + `AIDETECT_ALARM_RING=0`，36 路全部由 `DecodePool`
  （4 组 × 10 通道 `MultiDecoder`）在**同一个进程内**直连拉流解码，不再有每路 ffmpeg 网关。
  ISC 地址由 `IscResolver::resolve` 在任务线程内解析后直接交给池，重连沿用池的 `set_read_timeout(2)`。
- **实测（稳定运行）**：**ffmpeg 进程 0**、进程内线程 231、RSS **558MB**、dmabuf 807、`RestartCount=0`、
  36 路 **33 ok / 3 connecting**、合流 4.9~7.5fps、单通道 1280×720 预览正常（有抓图）。
- **为什么用 MultiDecoder 而不是 36 个 `sail::Decoder`**：迭代 67 证明 36 个独立解码器会把 VPU/JPU
  压垮（18 路 20~30s 后停止出帧）；`DecodePool` 的分组解码正是为规避该问题而设计，
  这也是与生产“一个进程内集中解码”最接近、且在本机稳定的形态。
- **告警视频**：multi 模式尝试用 `MultiDecoder::dump`（本地 sail 扩展）在进程内录制，
  **运行几分钟后堆损坏崩溃**（`finalize_video` → json destroy → free 报错），因此禁用；
  现在走 `AIDETECT_VIDEO_URL`（10.10.206.68:9071 `/dump`）外部录制服务，解码链路保持单进程。
- **部署事故**（第三次 KI-029）：多模式崩溃后 `docker stop` 再次挂死，只能重启盒子；
  恢复后直接用 `aidetect_new`（已含目标二进制与环境）替换，30s 内服务恢复。

### 迭代 67 — 2026-11-16 — 全量进程内解码受限于 VPU：36 个独立 sail::Decoder 会饿死；保留混合形态

- **尝试**：把 ISC 也切到进程内直连（`set_decoder_env("rtsp_transport","tcp")` + `stimeout=10s`
  + 每次重连重新 resolve + 打开/读失败轮换候选），部署后 `ffmpeg=0`、线程 176、RSS 425MB ——
  但 36 路只有 **13 ok / 18 stalled / 5 connecting**。
- **现象**：stalled 的任务 `everFrame=true`、`decoder opened shape=1,3,1440,2560`、`high-res slot`
  都正常，但帧在 20~30s 后停止，且 **`decoder reconnected`=0、`重连失败`=0** —— 读循环没有报错，
  是解码侧不再出帧。
- **结论**：这正是当年引入 `DecodePool / MultiDecoder` 的原因（代码注释里记着“36 个独立
  `sail::Decoder` 会压垮 VPU/JPU”）。**全量 per-channel 直连在本机不可行**，与 ISC 是否直连无关。
- **当前形态（保留）**：非 ISC 24 路进程内解码（`sail::Decoder` 直连），ISC 10 路继续走 ffmpeg
  网关（分组解码器的稳定性已验证）；36 路 **34 ok / 2 connecting**、`ffmpeg=10`、线程 197、RSS 585MB。
- **真正“单体”的可行路径**：把全部 36 路交给 **`DecodePool`（4 组 MultiDecoder，每通道一组）**，
  由它按组内复用解码器并直连 URL（`AIDETECT_DECODE_MODE=multi` 已有该实现），这样既是单进程、
  又不触发 VPU 过载；需要先验证 MultiDecoder 对 ISC URL 的支持与告警录制（multi 模式 dump 不可用）。

### 迭代 66 — 2026-11-16 — 恢复生产可用状态；记录部署楔死（KI-029）与当前版本

- **部署 v1.0.2 时再次触发 KI-029**：旧容器 PID1 变僵尸、`aidetect` 进程进入 **D 状态**（驱动不可中断），
  `docker stop/rm` 全部挂死（8 分钟无返回），`:9000` 残留 LISTEN；只能 **重启盒子** 才清除。
- **恢复步骤**（已验证）：重启后 `aidetect` 变 Dead、`aidetect_new` Created → `docker rm -f aidetect` →
  `docker rename aidetect_new aidetect` → `docker start`；30s 后 HTTP 401（正常鉴权）、任务自动对账。
- **当前状态**：36 路 **34 ok / 2 connecting**；`ffmpeg` 仅 **8 个**（非 ISC 全进程内解码）、
  线程 197、RSS **585MB**；Web `page=200 / api=200`；合流 6.2~7.9fps；单通道 1280×720 正常。
- **注意**：进程进入 D 状态是驱动层问题，任何“先 stop 再 rm”的部署都会卡住；后续部署一律用
  “create 新容器 → cp → 优雅 stop 带短超时 → rm -f（失败则直接 reboot）”的流程，并预留 10 分钟窗口。

### 迭代 65 — 2026-11-16 — 单体化推进：验证 sail 直连解码，混合模式上线（24 路进程内 + 10 路 ISC 走网关）

- **关键验证**：`sail::Decoder` 可直接打开 `rtsp://` 与本地 MP4；对 ISC 的 `openUrl/...`
  必须先用 `sail::set_decoder_env("rtsp_transport","tcp")`，否则 `AVERROR_INVALIDDATA`
  （实测加 TCP 后 25K 直连 704×576 出 5 帧/276ms）。
- **上线形态（混合）**：`AIDETECT_DIRECT_DECODE` 默认开，**非 ISC 源不再起 ffmpeg 网关**，
  解码器直接吃源地址；ISC 源因 URL 单次有效，暂保留网关（每次重连重新 resolve）。
  - 实测：**ffmpeg 进程 34 → 10**、线程 258 → 176、RSS 1.19GB → **约 0.6GB**、36 路 **34 ok / 2 connecting**、
    合流 6.2~7.6fps、4K 测试源预览 1920×1080 正常（有抓图）。
- **全量进程内（ISC 也直连）已试过一次**：`ffmpeg=0`、线程 176、RSS 409MB，但 **18 路 stalled**
  —— ISC URL 过期后直连重开失败、重连未按候选取新 URL，因此回退到混合形态；
  下一步：给 ISC 直连做“每次重连重新 resolve + 打开失败立即换候选”的循环，再切全量。

### 迭代 64 — 2026-11-16 — Web 卡死=API 挂死；卡住线程看门狗；单体化第一步：进程内解码上线

- **Web 卡死根因**：`aibox-api` 容器（宿主 1001）**进程挂死**——`:1001/` 直接请求超时，
  导致 `/aibox/api/Task/GetTaskPage` 超时，AI 侧 `task reconcile: http 404`，36 路全部停止，
  前端所有 API 请求 pending → 一直转圈。**重启 `aibox-api` 后**：`:1001` 恢复、AI 拉回 36 个任务、
  页面/接口 200。
- **卡住线程修复**（第 1 项需求）：
  1. `Task` 新增 `last_progress_ms_`（候选尝试/网关启动/收到帧都会刷新）+ `lastProgressAgeMs()`；
  2. `stream supervisor` 原来**跳过“从未出过帧”的任务**（25K/预制场曾因此黑屏 8 小时），
     现在这类任务若 `lastProgressAgeMs() > 15min`（`AIDETECT_STUCK_TASK_MS` 可调）判定为**卡死**，
     会 stop+start 重建；
  3. ISC 解析的 Boost.Beast 同步 HTTP 在 connect/handshake/write/read **每个阶段**都刷新
     `expires_after(10s)`，避免单阶段无超时导致线程永久挂起。
- **单体化第一步（进程内解码）已完成并上线**：验证发现 **`sail::Decoder` 可直接打开 rtsp:// 和本地
  MP4**（实测 RTSP 相机 2560×1440 出 5 帧/355ms、MP4 1920×1088 出 5 帧/250ms）。
  据此新增 `AIDETECT_DIRECT_DECODE`（默认开）：**非 ISC 源不再启动 ffmpeg 网关**，解码器直接吃源地址。
  - 实测：**ffmpeg 进程 34 → 10**（只剩 ISC 走网关）、线程 258 → 198、RSS 1.19GB → **583MB**、
    36 路 **34 ok / 2 connecting**；合流 6.2~7.6fps；4K 测试源预览 1920×1080 正常（有抓图）。
  - ISC 源暂仍走网关：实测把 ISC 的 `openUrl/...` 直接交给 `sail::Decoder` 会大量
    `Failed to open input file (AVERROR_INVALIDDATA)`（URL 单次有效/协议细节），
    需要“每次重连重新 resolve + 打开失败立即换候选”的专门处理，作为下一步。
- **GitHub**：新建仓库 `chenlaowai/gh-aibox`（main 分支），已推送两次提交并打标签 **v1.0.0 / v1.0.1**。

### 迭代 63 — 2026-11-16 — 两路 ISC 卡死（8h 无日志）重启恢复；架构说明与 Sophon SDK 评估

- **现象**：25K、预制场 黑屏；`everFrame=false`、`lastFrameAgeMs≈7.9h`、**40 分钟内零日志**。
- **取证**：两条任务最后日志停在 15:47（`frame watchdog: no first frame for 30s, restart gateway`），
  之后**连重连日志都没有** → 任务线程被阻塞，不是简单“重连失败”。当时容器已跑 8h、`dmabuf` 909
  （启动时 ~700）。**重启进程后两路立刻恢复**（25K 704×576、预制场 1280×720），36 路 31 ok /
  3 connecting / 2 stalled。
- **可疑阻塞点**（待修）：ISC 解析走 Boost.Beast 同步 `http::read`，虽然设置了 `expires_after`，
  但一旦底层驱动/BM 分配阻塞（长跑后资源紧张），线程会永久卡住、不再重试。
- **架构澄清**（回答用户）：检测**本来就是单进程**——`aidetect` 一个进程承载 36 路全部推理/预览
  （258 线程）；多进程只发生在**取流层**：每路一个 ffmpeg 网关进程（当前 34 个）负责拉流+转封装，
  通过 **本地 UDP(MPEG-TS)** 把 TS 送给进程内的解码器，不是管道/共享内存。
- **单体会不会消除 dmabuf 增长**：会显著改善——增长来自“重连时反复新建解码器”的缓冲抖动；
  单体 + 每通道常驻解码器（生产就是这样：22 个 `DecodeInstance` 从不重建）就不会有这种抖动。
  但不等于“绝不会泄漏”，仍需缓冲复用（已完成）+ 长跑验证。
- **Sophon SDK 评估（`reference/release`）**：
  - **`sophon-stream v1.0.1`（源码+样例）最相关**：图化单进程流水线，自带 decode（进程内 ffmpeg
    解复用+VPU 解码）、inference（sail engine group）、osd、encode；样例含 yolov5/v8/yolox +
    bytetrack + osd_encode + multi_graph；
  - `sophon-sail 3.11.0`、`libsophon`（含 BMCV/BMLib 手册）、`sophon-demo 0.3.9` 可作为升级/参考；
    `sophon-rpc`、`tpu-mlir`、`docker-image`、`bm1684x_aging` 与本需求关系不大；
  - **可行性**：可以用 sophon-stream 把“取流+解码+推理+OSD+编码”搬进一个进程，替换外部 ffmpeg
    网关；预估 **6~10 周**（含 ROI/标签底板/告警环/ISC 解析/合流墙等自研逻辑），风险中高；
    建议先做 **1 路灰度原型（约 2 周）**，连续跑 24h 看内存/fps 再决定是否全量。

### 迭代 62 — 2026-11-15 — Web 端打不开的排查与恢复；逆生产“解码/渲染底层”可行性评估

- **Web 现象**：`http://10.10.206.25/b/i/current-preview` 一直转圈。
- **排查**：
  - `nginx` 正常（页面 200）；`aibox-api` 容器 Up 但对外映射是 **8080→宿主 1001**
    （`docker port` 确认），经 nginx `/api/*` 反代到 `10.10.206.25:1001` 返回 200；
  - `aibox-api` 日志里有大量 `AlarmReportingWorker` 的 DNS 失败（`shangbao1.com` 解析不了，
    外部上报地址不可达），不影响页面；
  - 已 **重启 `aibox-api`**；用无头浏览器复测：页面资源全部 200、登录页正常渲染（截图留档），
    说明站点已恢复。判断是会话/前端缓存 + API 短暂异常叠加，建议用户强刷（Ctrl+F5）。
- **逆生产的解码/渲染底层可行性评估**（结论，代码未动）：
  - 可逆性：`libEdgeSystem.so` 有 5.2 万动态符号；流媒体层在 **`libavstream.so`（4MB，615 个
    `media_sdk::*` 符号）**；`libboard_sdk_bm.so` 提供 board 层。Ghidra 逐个函数反编译**可行**，
    但产出是“设计文档级”的理解，不是可编译源码；
  - 路径 A（行为级重写，推荐）：按逆出的设计用 bmcv/bmlib + 进程内 RTSP 客户端重实现，
    预估 **5~8 周**、风险高（覆盖 32 路取流/告警回溯）；收益：去掉 16~32 个 ffmpeg 进程与 UDP 跳，
    句柄/带宽降 10~20%；
  - 路径 B（直接链接其 .so）：技术上可行但**不建议**——涉及第三方 IP、ABI/依赖（Qt/restbed）
    与升级耦合，出问题无法定位；
  - 路径 C（反编译还原成源码）：不现实（35MB 二进制、模板/STL 展开后不可维护）。
  - 建议：**不做整体重写**，只按需重实现“取流进程内化”这一层，其余沿用现有 sail+bmcv 方案。

### 迭代 61 — 2026-11-15 — 看门狗计数 bug（前导斜杠）修好；发现构建 mtime 陷阱；两路黑屏重启后恢复

- **用户反馈**：疏浚-排水渠1、龙港-钢栈桥在我们盒子上黑屏，生产有画面。
- **现场**：容器已连续运行 **23 小时**，`dmabuf` 从 ~720 涨到 **1171**，7 路 ISC connecting
  （含这两路）。**重启进程后两路立刻恢复**（排水渠1 2560×1440→1280×720、钢栈桥 1280×720），
  32 路回到 30 ok —— 说明还是长时间运行后的 BM 句柄累积，不是通道级逻辑差异。
- **发现并修掉两个真问题**：
  1. **看门狗计数 bug**：`/proc/self/fd` 里 dmabuf 的软链目标是 `/dmabuf:...`（带前导斜杠），
     原代码用 `rfind("dmabuf", 0)` 只匹配开头 → 永远计 0 → 阈值 1000 永不触发。
     改为 `find("dmabuf")`，并每 10 分钟打一行 `resource: dmabuf=N rss_mb=M` 便于核对。
     实测日志已出现 `resource: dmabuf=698 rss_mb=978`（与宿主计数一致），看门狗恢复有效。
  2. **构建 mtime 陷阱**：tar 解包保留源文件 mtime，`make` 认为 `.o` 比源码新而**跳过重编译**，
     所以 `main.cpp` 的看门狗改动在之前几次构建里根本没编进去。现在部署脚本在解包后
     `find src -name "*.hpp" -o -name "*.cpp" | xargs touch`，强制重编（已确认新二进制含
     `resource: dmabuf` 字符串）。
- **状态**：32 路 27~30 ok / 2~5 connecting（ISC 抖动），`RestartCount=0`，看门狗可用。
- **解码/渲染底层与生产的一致性评估**（只评估未实施）见 `DOCS/DECISIONS` ADR-097：
  生产是“进程内 media_sdk 解码 + 设备侧句柄（不 mmap）+ 设备侧 JPEG”，我们是
  “外部 ffmpeg 网关 + sail 解码（mmap）+ bmcv/CPU 混合编码”。完全对齐预计 5~8 周、
  风险覆盖全部 32 路，收益主要是句柄数与 10~20% 预览带宽；当前内存已优于生产、帧率相当，
  建议不整体重写，只做定点优化。

### 迭代 60 — 2026-11-14 — 试做“候选首帧健康检查”失败并回退；澄清解码池/mmap 两处差异

- **尝试**（用户同意）：把 ISC 候选的“首帧等待”从 60s 缩短，超时即换下一个候选：
  先试 **8s**，再试 **20s**（`AIDETECT_FIRST_FRAME_MS`）。
- **结果：两次都明显变差** —— 8s 时 32 路只剩 **7 ok**，20s 时 **17 ok**；因为 ISC 转码/建流
  有时需要 30~60s，提前杀掉健康候选后轮换又从头再来，形成抖动。
- **处理**：回退到迭代 59 的版本（`aidetect_bsf`，容器内 md5 `b4fcdc04…`），恢复 **29 ok / 3 connecting**；
  源码同步回退，不留半成品。结论：**该健康检查在本机不适用**，保留“解码器打不开才轮换 + 60s 首帧看门狗”的保守策略。
- **两处与生产的结构差异（回答“为什么不改”）**：
  1. **解码池预分配**：`DecodePool` 用 `4 组 sail::MultiDecoder(10)` 承载 36 路，是早期为了
     “36 个独立 `sail::Decoder` 会压垮 VPU/JPU”做的规避；代价是每通道约 15 个内部缓冲，
     生产是每通道一个 `DecodeInstance`（约 6 个）。改成生产结构需要重写解码层，风险高、收益只是句柄数。
  2. **mmap 方式**：`sail::BMImage` 会把 dma 缓冲 mmap 到用户态（我们需要 CPU 侧画框/编码），
     生产 `board::base_frame` 只持句柄、不 mmap（maps 里 dmabuf=0），纯设备侧操作。
     要一致必须绕开 sail 直接用 bmcv/bmlib C 接口，属于另一个量级的改造。
- **是否更优**：两者都**不带来优势**，只是不同实现路径的副产物；实测内存 21.5MB dma、
  RSS 1.03GB（低于生产 1.65GB）、帧率相当，因此不动。

### 迭代 59 — 2026-11-14 — 修掉“HEVC bsf 粘连”导致 ISC 候选连续失败（预制场/排水渠1 恢复）

- **现象**：ISC 通道（预制场、排水渠1、乙烯南路2等）反复 connecting，但用 ISC 账号在本机直接
  `previewURLs` + ffmpeg 拉流都正常（预制场 st0=H.264 1280×720、排水渠1 st1=HEVC 640×360）。
- **根因**：迭代 47 加的 HEVC 直通标志 `gateway_bsf_hevc_` 是**每任务粘性**的——
  某个候选被判为 HEVC 后置 true，后续候选（哪怕是 H.264）也会带上 `-bsf:v hevc_mp4toannexb`，
  ffmpeg 立刻报错退出（`gateway exited before video`），于是整条候选链全废。
- **修复**：
  1. 每个候选开始前重置 `gateway_bsf_hevc_ = false`；只有该候选失败且日志确认是 HEVC 时，
     才对**同一条** URL 重试一次并置 true，重试后立刻复位；
  2. bsf 只在 `gateway_bsf_hevc_ && upstream_hevc_ == 1` 时启用；
  3. gateway 加 `-hide_banner`，错误信息不再被 ffmpeg 的编译 banner 淹没。
- **效果**：部署后 ISC 从 5 路 connecting 降到 **3 路**（预制场 1280×720、排水渠1 640×360 恢复），
  32 路 29 ok / 3 connecting。
- **剩余**：凤凰咀-游客中心/博物馆（生产侧实测同样 0fps）、乙烯南路2（ISC 的 st0=2560×1440 HEVC
  时好时坏，st1=640×360 可用，但我们的解码器偶发 `Failed to open input file`）。

### 迭代 58 — 2026-11-14 — 澄清 dmabuf 句柄数差异（868 vs 141）：任务数只是小头

- **实测**：我们 `dmabuf` fd **868**、mmap **622**；生产 fd **141**、mmap **0**。
- **拆解我们的 622 个映射**：586 个是 8~36KB 的小缓冲（4 组 `sail::MultiDecoder(10)` × 每通道
  约 15 个内部缓冲 ≈ 600），36 个是 676KB 的池化大缓冲（模型输入/预览/跟踪/瓦片，共约 21.5MB）。
- **为什么比生产多**：
  1. 任务数 32 vs 22（1.45×）——只解释一小部分；按同比例应是 ~190，实际 868，即每路 4.3×；
  2. 我们的 `MultiDecoder` 每组按 10 通道预分配（4×10=40 槽），每槽内部缓冲更多；
  3. `sail::BMImage` 会把 dma 缓冲 **mmap 到用户态**，生产只用 fd 句柄、`/proc/PID/maps` 里
     dmabuf 条目为 0 —— 这一条让“句柄/映射”数量看起来差得更多。
- **结论**：差异是**句柄/映射计数**，不是内存。dma 总占用仅 21.5MB，RSS 1.03GB 反而低于生产 1.65GB。
  若要做到数量接近，可把 `MultiDecoder` 的 max_channels 从 10 调到组内实际通道数（32 任务 → 4×8），
  约省 80 个句柄，但内存/性能无收益，暂不做。

### 迭代 57 — 2026-11-14 — 复测：所谓“4MB/min 泄漏”是预热期，稳态 RSS 仅 0.1MB/min

- **复测方法**：容器启动并完成预热（约 10 分钟）后，连续 4.5 分钟每 30s 采样 `/proc/<pid>/status` 的 VmRSS：

  | 时间 | RSS (kB) |
  |---|---|
  | 13:43:33 | 1,025,984 |
  | 13:46:03 | 1,026,396 |
  | 13:48:03 | 1,026,464 |

  4.5 分钟只涨 **0.5MB（≈0.1MB/min）**，属噪声；同时 `dmabuf` 713~744 持平、dmabuf 总大小恒 21.5MB。
- **结论**：迭代 55/56 记的“约 4MB/min 堆增长”是**启动预热**（池化缓冲首次分配、页缓存、
  分配器 arena 建立）造成的；池化改造后**稳态不再增长**，与生产“39.5h 不重启”的行为一致。
  对比：改造前同一测法（12:21→12:25）是 +22MB/4.5min（≈5MB/min），现在 0.1MB/min。
- **保留**：资源看门狗（dmabuf>1000 / RSS>2000MB 自重启）继续作为兜底，当前不会触发；
  `/proc/<pid>/smaps` 显示 `[heap]` 仅 684KB，增长点不在用户堆。
- **状态**：32 路 28 ok / 4 connecting（4 路 ISC 死链），`RestartCount=0`，部署 `aidetect_pool3`。

### 迭代 56 — 2026-11-14 — 跟踪中间图与合流瓦片也池化；缓冲模型与生产对齐完成

- **改动**（承接迭代 55）：
  1. `track_preview_boxes` 增加 `sail::BMImage& scratch` 参数，改由调用方用 `vpp_resize(in,out)`
     写入每任务复用的 `track_img_`（尺寸按“减半到 ≤1280”在调用方先算好，保证一致）；
  2. `render_tile_fast` 增加 `sail::Handle&` 参数，合流瓦片改用每任务 `tile_img_`（640×360 固定）；
  3. 至此热路径上**不再有每帧新建的 BMImage**：推理输入（u8+float32）、预览帧、跟踪中间图、合流瓦片全部复用。
- **验证（32 路在线）**：
  - `dmabuf` 句柄 **713~744 持平**；`dmabuf` 总大小 **21.5MB 恒定**（说明 BM 侧不再增长）；
  - RSS **855MB**（迭代 55 为 1.0GB，迭代 54 前为 1.9GB）；
  - 24 分钟内 `dmabuf` 无上升趋势；单通道 数智技术中心_通道 1280×720 @8.4fps、
    测试_2 3.0fps、合流 all_1 5.5~6.3fps；
  - 视觉验证：单通道（1280×720，ROI 正确）、合流九格（瓦片正常）、测试_2（1920×1080，
    框+多行标签贴人）均正常。
- **仍未解决**：RSS 仍有约 **4MB/min** 的匿名内存增长（`smaps_rollup` 的 Private_Dirty 为主，
  dmabuf 总大小不变 → 是用户态堆增长，不是 BM 缓冲）。按此速率约 5~8 小时到看门狗的 2GB 阈值，
  会被自动重启兜住；根因（疑似每帧某个 std::string/vector 未释放）留待下一轮用 heaptrack/二分定位。
- **部署**：`aidetect_pool3`，容器内 md5 `c02d68c2…`，`RestartCount=0`，28 ok / 4 connecting。

- **与生产的最终对比（同口径只读取证）**：

  | 指标 | 生产（32h+ 连续运行） | 我们（本轮池化后） |
  |---|---|---|
  | dmabuf 句柄 | 133 | 713~744（池化持有，持平） |
  | dmabuf 总大小 | — | **21.5MB 恒定** |
  | RSS / Pss | 1.65GB / 1.64GB | **0.89GB / 0.88GB** |
  | Private_Dirty | 1.54GB | 0.86GB |
  | 重启次数 | 0（39.5h） | 0（本轮） |

  按任务摊：生产约 75MB/路，我们约 28MB/路 —— 池化后内存占用已经优于生产；
  剩余差异只有那条约 4MB/min 的用户态堆增长（生产没有），由看门狗兜底。
### 迭代 55 — 2026-11-14 — 对齐生产的“池化缓冲”：模型输入/预览帧改为每任务复用

- **目标**：生产 `app` 连续 39.5h 不重启、dmabuf 恒 133，靠的是每通道池化复用帧；
  我们是“每次 resize 都新建 BMImage”，所以 15h 涨到 1359。本轮把热路径改成池化。
- **改动**：
  1. 新增 `pooled_frame(fmt,dtype,w,h)`：按 (格式,宽,高) 缓存推理输入图（u8 缩放图 +
     float32 RGB 图），人形检测与 4 个裁剪算法（helmet_v3 / boat / attr / behavior）全部复用；
  2. 预览帧改为每任务一个 `preview_img_`（`vpp_resize` 的 dst 版直接写入），
     工作线程改用借用指针 `preview_frame_ptr_`，不再 `make_shared` 一张新图；
  3. CPU 缩放退化为兜底（仅当环境变量强制非整数尺寸时）。
  依赖 sail 的 dst 接口：`vpp_resize(in,out,w,h)`、`vpp_crop_and_resize_padding(in,out,...)`。
- **验证（32 路、预览 1080p 上限）**：
  - `dmabuf` **稳定在 700~730 不增长**（改造前 610→1359/15h）；RSS 1.0 GB（改造前 1.9 GB）；
  - 检测框/标签正确（`p2_t2` 抓图：1920×1080，人形框+三行标签贴人）；
  - 测试_2 3.3fps、合流 all_1 6.2~6.8fps；28 ok / 4 connecting（4 路均为 ISC 侧死链）。
- **事故记录**：本次部署再次触发 KI-029（旧容器 PID1 僵尸、:9000 残留 LISTEN、`docker stop/rm` 挂死），
  杀 shim 后仍无法释放端口，最终 **重启盒子** 才恢复；重启后容器按 `--restart unless-stopped` 自动拉起。
- **仍未完全对齐**：生产 dmabuf 133，我们 ~700（池化按任务持有 + 跟踪/合流瓦片仍是按需分配）；
  RSS 仍有 ~5MB/min 缓慢上涨，未定位。下一步：把跟踪（`track_preview_boxes` 的 960/1280 中间图）
  与合流瓦片也改成池化，并继续查 RSS 增长。

- **跟踪/合流瓦片的池化：本轮尝试后回退**。给 `track_preview_boxes` / `render_tile_fast` /
  `render_preview_fast` 加 handle 参数并复用 scratch 的改动编译不通过（helper 插错位置、
  签名不匹配），为避免把正在跑的版本搞坏，源码已回退到本轮已验证的 pool2 状态
  （构建产物 `aidetect_pool2`、容器内 md5 `6b6fda73…`）。这一步留到下一轮用更小的改动重做。
### 迭代 54 — 2026-11-14 — 逆生产缓冲管理：生产无重启、dmabuf 恒 133；我们靠“重连风暴限速”止住增长

- **生产取证（ssh 只读）**：`ruijing.service` 里 `app` 进程连续运行 **1 天 15:31（39.5h）**、
  `NRestarts=0`（systemd 从未重启）；RSS 1.6GB、fd 409、**dmabuf 133 / ion 50**，长期持平。
  => 生产**没有**重启/清理机制，它只是**根本不累积**：解码帧来自每通道固定的
  `board::base_frame` 缓冲（`DecodeInstance` 池化复用），JPEG 直接从该帧编。
- **我方差异**：稳态 dmabuf 610~660（生产的 4.6 倍），且长时间运行会涨（15h → 1359）。
  拆解发现增长来自**失败重连的抖动**：3 台连不上的 ISC 相机每 10 分钟各走 28 次候选，
  每次都新建 gateway + 解码器尝试，失败后立刻重试（`open_fail_count_` 被重置），
  每次失败泄漏少量 BM 缓冲 → 约 +1.3 个/分钟。
- **修复（已上线 `aidetect_wd3`）**：解码器打不开编码（`Failed to open codec`）时，
  除了轮换 ISC 候选，还 **`++open_fail_count_` 并按 `open_backoff_ms()` 退避**（1.5s→3s→…→120s），
  不再立即重试。
- **效果（部署后实测 2.5 分钟）**：`dmabuf` 稳在 **604~618 不增长**（修复前 +1.3/分钟）；
  候选重试量从“单任务 28 次/10min”降到整体 **18 次/3min**；32 任务 29 ok / 3 connecting，
  ISC 25K 704×576 @8.8fps、合流 5.1~5.3fps。
- **仍未完全对齐**：生产是“池化复用、零分配”，我们仍是“按需分配 + 退避”，只是把增长压住。
  若要完全一致，需要把预览/裁剪的 `vpp_resize` 改成每任务固定缓冲复用（sail 暂无 dst 版 API，
  需用 bmcv 底层接口），这是下一步工作项。

### 迭代 53 — 2026-11-14 — ISC 再次全部无画面：BM 缓冲耗尽重演；看门狗阈值收紧 + 候选轮换

- **现象**：11-14 上午 32 路里 **10 路 connecting，全部是 ISC**（八所/预制场/25K/28K/14K/栈桥/
  排水渠1/乙烯南路2/凤凰咀×2），同一时间生产盒子这些 ISC 链接都有画面。
- **取证**：
  - 容器已连续运行 **15 小时**，`dmabuf` 涨到 **1359**（稳态 610~660），RSS 1.9GB；
  - 错误分两类：凤凰咀 `upstream no video`（ISC 返回 URL 无流，生产侧游客中心也无画面），
    14K `decoder open: Failed to open codec`（BM 池几乎耗尽时解码器打不开编码器），
  - 用 ISC 账号在本机直接 `previewURLs` + ffmpeg 拉流：25K/14K 的 st0=H.264 1280×720、
    st1=HEVC 704×576 都能解析出流 —— **ISC 侧通道本身是好的**；
  - **重启进程后立即恢复**：29 ok，ISC 全部回来（25K 704×576、预制场/28K/14K/栈桥 1280×720、
    八所 352×288、排水渠1 640×360）。
- **结论**：与迭代 52 同源——长时间运行后 BM(ion) 缓冲累积，先把 ISC 解码器拖死；
  上一版看门狗阈值（dmabuf>1500 / RSS>2600MB）设在故障点之上（实际 1359 就出事），所以没拦住。
- **修复（已上线 `aidetect_wd2`）**：
  1. 看门狗阈值收紧为 **dmabuf>1000 或 RSS>2000MB**（`AIDETECT_WATCHDOG_DMABUF`/
     `AIDETECT_WATCHDOG_RSS_MB` 可调），稳态 610~660，留足余量又能在黑屏前触发；
  2. **ISC 候选轮换**：gateway 有数据但解码器打不开编码时，`++isc_rot_` 并丢掉当前 gateway，
     下一轮从下一个候选（另一 streamType / 协议）开始，避免在同一条打不开的流上死循环。
- **验证**：28 ok / 4 connecting（凤凰咀-游客中心/博物馆=ISC 500、乙烯南路2、栈桥在重连），
  `dmabuf=658` 正常；25K 704×576 @7.8fps、预制场 1280×720 @6.4fps、合流 4.0fps；
  `resource watchdog` 未触发（说明当前健康）。
- **遗留**：BM 缓冲累积的根因仍未定位（怀疑 ISC 重连时旧解码器回收不全）；
  下一步：按子系统统计 buffer 增量、给 ISC 重连加最小间隔。

### 迭代 52 — 2026-11-13 — 大面积“没画面”根因：BM 缓冲池耗尽（不是缩放算法）；加资源看门狗

- **现象**：20:19 线上 32 路里 **19 路 connecting**（含数智/数值中心与多路 MP4 测试源），
  与“未缩放”时段对比明显变差；19:22 起各任务陆续超过 270s 无帧，supervisor 在 19:26 批量重启任务，
  但重启后仍拿不到帧，直到 **20:21 整体重启进程** 才恢复到 29 ok / 3 connecting。
- **排查结论（不是缩放公式的问题）**：
  - 故障时 `dmabuf` 句柄 **925**，正常启动后 117，稳态（含合流墙观看）约 **610~660**；
  - 故障期间 gateway ffmpeg 进程都还活着（16 个 Ssl 状态），但解码侧拿不到帧 —— 典型的
    **BM(ion) 缓冲池耗尽**：新解码器分配不到图像缓冲，任务就永远 connecting；
  - 重启*任务*无效（池子没释放），重启*进程*立刻恢复 —— 与观察一致；
  - 缩放后预览画面本身正常（2560×1440→1280×720 干净），合流墙连续看 2.5 分钟
    `dmabuf` 稳定在 610~660，不随缩放增长；RSS 在有人看时约 **22MB/min** 上涨（基线 4MB/min）。
  - 触发条件判断：ISC 相机 500/会话轮换导致的**重连风暴**（每轮都新建解码器）+ 长时间预览，
    把 BM 池顶满；ISC 的 500 是外部问题（生产侧游客中心同样无画面）。
- **临时对策（已上线）**：`main.cpp` 增加资源看门狗——每 30s 采样 `/proc/self/fd` 的 dmabuf
  数量与 VmRSS，超过阈值（默认 dmabuf>1500 或 RSS>2600MB，`AIDETECT_WATCHDOG_DMABUF` /
  `AIDETECT_WATCHDOG_RSS_MB` 可调）就记 WARN 并 `_exit(0)`，由 docker `--restart unless-stopped`
  在数秒内拉起，任务由后端对账自动恢复——比“耗死到 19 路黑屏”体验好得多。
- **待办**：定位 BM 缓冲泄漏的确切分配点（重点怀疑 ISC 重连时旧解码器回收不全），
  并给 ISC 重连加限速；看门狗只是兜底。
- **验证**：重启后 29 ok / 3 connecting（3 路均为 ISC 侧）；预览 1280×720 干净；
  `dmabuf` 稳态 610~660 不增长；部署 `aidetect_wd`。

### 迭代 51 — 2026-11-13 — 预览缩放全走 VPP：按整数倍缩到 1080p 以下（实测比“不缩放”更省）

- 用户要求不用 CPU 缩放：改为**整数倍 VPP**——选最小整数 k 使 w/k ≤1920 且 h/k ≤1080、
  且两维都能整除。实际映射：2560×1440→1280×720（÷2）、3840×2160→1920×1080（÷2）、
  4096×2160→1024×540（÷4）、3200×1800→1600×900（÷2）、≤1080p 不动。
  CPU `cv::resize` 只保留为环境变量强制非整数尺寸时的兜底。
- **三档实测（同一批约 30 路在线）**：

  | 策略 | 4K 单帧 `render_ms` | 合流 all_1 | 2.5K 单通道 | CPU us/sy/idle | 内存 |
  |---|---|---|---|---|---|
  | 不缩放（生产做法） | 160~288 | 3.4fps | 6.7fps | 20.2/24.3/52.9 | 1527MB |
  | 1080p + 非整数倍走 CPU | 39~215 | 4.7~5.1fps | 7.3fps | 21.5/25.9/49.7 | 1555MB |
  | **整数倍 VPP（本次）** | **42~79** | **7.0~7.3fps** | **8.9fps** | 19.1/25.9/52.6 | **1473MB** |

- **结论（回答“VPP 够不够”）**：整数倍缩放**比不缩放更省 VPP/JPU**——因为缩放后
  `convert_format` 与 JPEG 编码都在更小的图上做（2.5K→720p 少 4 倍像素，4K→1080p 少 4 倍），
  多出来的只有一次硬件 VPP 缩放。实测 CPU、内存、TPU 都没变化，合流反而翻倍到 7fps。
  “不缩放”并不是省资源：它仍然要用 VPP 做 YUV→BGR 转换、用 JPU 编码整帧，只是像素更多。
- **验证**：2560×1440 通道输出 1280×720（VPP ×0.5）干净；4K 通道 1920×1080 `render_ms=42~79`；
  32 任务 29 ok / 3 connecting；`RestartCount=0`；部署 `aidetect_intk`。

### 迭代 50 — 2026-11-13 — 预览花屏根因：VPP 非整数倍缩放；改为整数倍走 VPP、其余走 CPU

- **现象**：多路 2560×1440 相机（数智/数值技术中心）的预览出现大面积彩色噪点，
  单通道视图下半幅、合流瓦片几乎整幅花屏；704×576/1280×720 的 ISC 通道正常。
- **定位**：同一帧、同一代码路径，只有“非整数倍缩小”的通道花屏。对照实验：
  - 2560×1440 → 1280×720（×0.5，整数）**正常**；
  - 2560×1440 → 1920×1080（×0.75，非整数）**花屏**（底部一条整幅彩色噪声）；
  - 3840×2160 → 1920×1080（×0.5）**正常**。
  => `bmcv.vpp_resize` 在本 SDK 上只对**整数倍**缩小正确；非整数倍会读到错位的行。
  预览跟踪里的 2560→960（×0.375）同样是非整数倍，也在被污染。
- **修复**：① `maybe_preview` 只在 `w%tw==0 && h%th==0` 时用 VPP 缩放，否则保留源帧，
  由 `render_jpeg`/`render_preview_fast` 里的 `cv::resize`（CPU）完成非整数倍缩放；
  ② `track_preview_boxes` 的缩放改为“不断减半直到 ≤1280”，保证整数倍。
- **效果**（30 路在线）：花屏消失；合流 all_1 **2.9~3.3 → 4.7~5.1fps**、
  数智技术中心_通道 7.3fps、测试_2（4K→1080p）3.8fps。非整数倍那一路改用 CPU 缩放后反而更快
  （VPP 那条错误路径本身也慢）。
- **验证**：`docs/assets/preview_vpp_corrupt_before_20261113.jpg`（修复前）、
  `preview_vpp_fixed_after_20261113.jpg`（修复后 2560×1440→1920×1080）、
  `merge_tiles_clean_20261113.jpg`（合流九格正常）；32 任务 30 ok / 2 connecting，`RestartCount=0`。
- **部署**：`aidetect_vpp`。

### 迭代 49 — 2026-11-13 — 按房规恢复 1080p 预览上限；A/B 量化“省不省资源”

- 用户决定采用房规：源 ≤1920×1080 保持原分辨率；>1920×1080 等比缩到 1080p。
  `preview_target()` 默认回到该规则（`AIDETECT_PREVIEW_WIDTH/HEIGHT` 仍可覆盖）。
- **A/B 实测（同一台机器、同一批 30 个在线任务，原尺寸 vs 1080p 上限）**：

  | 指标 | 原尺寸（生产同款） | 1080p 上限 | 变化 |
  |---|---|---|---|
  | 4K 单帧 JPEG | 2.50 MB | **0.79 MB** | −68% |
  | 4K 预览渲染 `render_ms` | 160~288 | 39~215（中位约 110~190） | 约减半 |
  | CPU us/sy/idle | 20.2 / 24.3 / 52.9 | 21.5 / 25.9 / 49.7 | 噪声内，无收益 |
  | 内存 used | 1527 MB | 1518~1555 MB | 噪声内 |
  | 测试_2（4K）fps | 2.0 | 2.4 | +20% |
  | 数智技术中心_通道（2.5K） | 6.7 | 6.9 | 噪声内 |
  | 合流 all_1 | 3.4 | 2.6~2.8 | 噪声内 |

- **结论**：1080p 上限省的是**预览编码时间、JPEG 带宽、JPU/VPP 占用**（4K 帧小 3 倍、渲染减半），
  **不省 CPU 和内存**——整机瓶颈在解码+推理，不在预览编码。要真正降资源占用，
  杠杆是减 4K 源解码/推理（降检测频率或降源分辨率），不是压预览尺寸。
- **与生产的差异（知情选择）**：生产是原尺寸出图（ADR-087 的实测证据），我们按房规压到 1080p；
  差异只影响“一个人看单通道”时的清晰度与带宽，不影响检测/告警（检测用解码原帧）。
- **验证**：4K 测试源预览输出 1920×1080（787KB）、2.5K 源 1920×1080、25K 704×576；
  30 ok / 2 connecting；`RestartCount=0`；部署 `aidetect_cap`。

- **告警图片与预览解耦**：`save_alarm()` 不再用 `preview_target()`，改用源尺寸
  （生产也是用解码帧本身编告警图）。实测：2560×1440 相机触发告警 → 告警图片 **2560×1440**（895KB），
  同一路预览仍是 1920×1080；告警视频仍 `-c copy` 源分辨率。

### 迭代 48 — 2026-11-13 — 生产实测：>1080p 预览不缩放（2.5K 通道 2560×1440）；我方改为原尺寸

- **用户在生产上新加了一条 2560×1440 测试通道**（生产 `table_media` 里 media 名 `test`，
  URL `rtsp://admin:***@10.10.207.241/h264/ch1/main/av_stream`）。只读测量生产预览页：
  `img.naturalWidth×naturalHeight = 2560×1440`，连测两轮都是 **2560×1440 @ 5.00fps**，
  **没有缩到 1920×1080**。
- **反编译佐证**（`libEdgeSystem.so`）：`JpegEncoderInstance::onImagePoped(bool,
  shared_ptr<base_frame>)` 只做三件事——`MJpegInstance::anyWatcher()` 判断有没有人看、
  `board::create_jpeg_encode(w, h, q)` 用帧自身宽高建编码器、`board::frameToJpegByCpu(frame, q)`
  直接编码；**函数内没有任何 resize/缩放调用**，质量分支是 `cmp #2/#1 → csel 70/40`。
  之前找到的 1920×1080/1920×1088/1280×720 白名单在 `MediaInstance::onCodecDataArrived`，
  属于媒体/GB28181 接入校验，不是预览尺寸上限。
- **结论**：生产预览 = 解码帧原尺寸，**不放大也不缩小**；我上一轮说的“生产从未处理 >1080p”
  是因为当时生产没有 >1080p 的通道，现在有了反例。
- **我方修正**：`preview_target()` 去掉 1920×1080 上限，返回源尺寸（`AIDETECT_PREVIEW_WIDTH/HEIGHT`
  仍可强制指定，供 4K 测试机降档）。其余不变：每帧只缩放一次（本场景下退化为拷贝）、
  检测仍用解码原帧、合流瓦片仍 640×360。
- **实测对比（同一台 10.10.207.241 相机）**：生产 2560×1440 @ 5.00fps；我方 2560×1440 @ 5.0fps，
  截图 `docs/assets/preview_2k5_native_20261113.jpg`。
- **代价**：本地 4K 测试片源（3840×2160/4096×2160，共 12 路）现在也按原尺寸编码，
  33 任务下测试_2 降到 1.6fps、合流 2.0fps。真实相机最大 2560×1440，不受影响；
  需要压测 4K 时可设 `AIDETECT_PREVIEW_WIDTH=1920 AIDETECT_PREVIEW_HEIGHT=1080` 回到 1080p 档。
- **验证**：25K 704×576、数智技术中心_通道 2560×1440、测试_2 3840×2160 三种尺寸都取到且框/标签贴合；
  `RestartCount=0`、无 segfault；部署 `aidetect_native`。
- **生产只读**：只读 ssh 命令 + 只读 web 预览测量，未改任何文件/配置。

### 迭代 47 — 2026-11-13 — 逆生产取流：streamType 按通道配置、不自动切换；补 HEVC 直通

- **生产方式（反编译 + 只读取证）**：
  - `libEdgeSystem.so` 内的 `ISCStreamFactory::GetMediaUrl(RemoteUrl)` → `PostJson` + `makeSignedHeaders`
    → `/artemis/api/video/v1/cameras/previewURLs`，请求体 `"streamType": %d`；URL 模板
    `isc://user:pass@host:port?cameraIndexCode=..&streamType=0&protocol=rtsp&https=1&videotype=h264&transcode=0`。
  - 生产 `table_media.MediaUrl`（只读导出）实测：**streamType 逐路写死**，25K=`1`、预制场=`0`、
    八所_预制区=`1`。生产**不会**在主/子码流之间自适应。
  - 生产预览实测：25K=704×576、八所_预制区=352×288、预制场=1280×720，都是码流原始尺寸；
    二进制里与预览尺寸相关的只有 1920×1080 / 1920×1088 / 1280×720 的白名单比较
    （`MediaInstance::onCodecDataArrived`），没有“>1080p 降 720p”的分支。
  - 检测与预览**同一条流**：每通道一个 `DecodeInstance`，检测用解码原帧，预览用
    `requireScaled/notifyScaled` 的缩放帧经 `JpegEncoderInstance` 编码。
- **我方修正**：① ISC 候选顺序改回**配置 streamType 优先**（另一条仅兜底）；
  ② 补 HEVC 直通——gateway 日志识别到 `Video: hevc` 时在 `-i` 之后加 `-bsf:v hevc_mp4toannexb`，
  让主码流 H.265 能正确进 MPEG-TS；③ 预览上限维持 1920×1080。
- **结果**：25K 走主码流 **704×576（HEVC）**，与生产一致；整机 29 ok / 3 connecting；
  实测 25K 4.0fps（生产 4.83fps）、测试_2（4K→1080p）2.8fps、数智技术中心_通道 6.6fps、合流 all_1 3.5fps。
- **验证**：`docs/assets/preview_25k_704x576_20261113.jpg`；`RestartCount=0`、无 segfault；部署 `aidetect_hevc3`。
- **生产只读**：仅 ssh 只读查看与 scp 只读拷贝，未改生产任何文件/配置/服务。
- **遗留**：凤凰咀-游客中心/博物馆 仍为 ISC `DESCRIBE 500`（生产侧游客中心同样无画面）。

- **补充取证（streamType 语义逐相机不同）**：八所_预制区（02109e2f）在 ISC 上
  `streamType=0` 是 HEVC 3200×1800，`streamType=1` 才是 352×288（CIF）；
  生产该路配置是 1，所以生产预览是 352×288；我们按“配置优先、失败兜底”取到 0（3200×1800）。
  说明 streamType 的含义由相机/ISC 侧决定，不能当成“主=高清、子=标清”的固定假设。

### 迭代 46 — 2026-11-13 — ISC 无画面根因（主码流 HEVC）→ 改走子码流；预览恢复 1080p 上限

- **现象**：用户反馈“ISC 流都没画面”。逐任务核对：8 路直连 RTSP 相机
  （10.10.207.24x）全部 ok，**11 路 ISC（10.10.69.250）全部 connecting**，
  即故障只发生在 ISC 链路，不是取流框架坏了。
- **排查**（只读）：
  - `src/isc.hpp` 与迭代 42/43/45 三个快照逐字节相同（md5 `0A7AB353…`），
    **没有改过 ISC 取流代码**；server.hpp 的改动只涉及合流 JPEG 校验。
  - 在 .25 上直接用 ISC 账号调 `previewURLs`（只读接口）：解析成功，
    返回 `rtsp://10.10.69.250:554/openUrl/...`；用 ffmpeg 拉这条 URL 能出帧，
    但 `-c copy -f mpegts` 之后再读，HEVC 报 `Error parsing NAL unit #1`。
  - 容器里 25K 的 gateway 日志只有 `[hevc] PPS id out of range`，
    AI 侧 `frame watchdog: no first frame for 30s` —— 主码流是 **H.265**，
    这套解码链路解不出来；此前一直用“主码流优先”，于是任务永远起不来。
  - 生产预览 25K 的画面是 **704×576**、预制场是 1280×720，即**子码流**，
    说明生产预览走的就是 streamType=0（H.264）。
- **修复**：ISC 候选顺序改为**子码流优先**（`add(proto,0)` → `add(proto,1)` →
  另一协议 0/1），与生产一致；直连 RTSP 相机不受影响。
- **结果**：ISC 11 路里 7 路恢复出图（25K/28K/14K、预制场、钢栈桥、八所 1280×720，
  八所 3200×1800）；整机 21 ok/11 connecting → **28 ok/3 connecting/1 stalled**。
  仍失败的：凤凰咀-游客中心、凤凰咀-博物馆（gateway `DESCRIBE failed: 500`，
  生产侧游客中心同样 0fps）、乙烯南路2、排水渠1。
- **单通道预览分辨率恢复按规格**：`preview_target` 上限从 1280×720 改回
  **1920×1080**（源 ≤1080p 保持原分辨率，>1080p 等比缩到 1080p，告警视频仍用源分辨率）。
  上一轮降 720p 是误判——生产样例 1280×720 是因为那一路源就是 720p 子码流。
- **实测（29 路有图、预览 1080p 上限）**：合流 2.8~3.0fps、测试_2（4K→1080p）
  2.1~2.3fps、数智技术中心_通道（2.5K→1080p）6.3fps、25K（ISC 720p）8.3fps、
  预制场（720p）6.2fps。对比 720p 上限时合流 6.5~7.1fps——**1080p 预览的编码/缩放
  成本约为 720p 的 2 倍**，这是规格与帧率的直接取舍。
- **验证**：`preview_test2_1080p_20261113.jpg`（4K→1920×1080，框/三行标签贴人）；
  33 任务 running、`RestartCount=0`、无 segfault；`label not pre-rendered` 0 条。
- **生产只读**：只调只读接口与预览页，未改任何配置；本轮新增的 ISC 探查脚本
  也只调 `previewURLs` 并用 ffmpeg 读流（不写任何文件到生产）。
### 迭代 45 — 2026-11-13 — 测量方法纠正；检测裁剪改用缩放帧：33 任务合流 3.0→6.5~7.1fps

- **测量纠正（重要）**：迭代 44 报的“合流 5.6~7.0fps”是**任务刚重启、还在陆续上量**
  时测的（重启后 30~60s 内只有部分任务出图）。等 33 个任务全部 running、稳定 2~3 分钟
  后复测，同一版本（alg3）合流只有 **3.0~3.1fps**、测试_2 2.5~3.5fps。
  之后所有对比都在“启动后 ≥3 分钟”测，并连续取 3 次。
- **本轮改动（alg6）**：检测侧也改用缩放帧——当画面里有人要裁剪时，
  每轮先把源帧缩到 1280×720 一次，人形框换算到该坐标系后从缩放帧裁剪；
  人形检测本身仍用原图（框坐标不用换算）。无人可裁的任务不多付这次缩放。
- **同口径 A/B（33 任务、稳定后各取 3 次）**：
  | 指标 | alg3（仅预览缩放一次） | alg6（+检测裁剪用缩放帧） | 生产（22 任务） |
  |---|---|---|---|
  | 合流 all_1 | 3.0~3.1fps | **6.5~7.1fps** | 8.7~9.2fps |
  | 合流 all_2 | — | 5.2fps | — |
  | 测试_2（4K→720p） | 2.5~3.5fps | 2.5~3.2fps | — |
  | 数智技术中心_通道（2.5K） | 8.2fps | 8.1fps | — |
  | 安全帽检测（2.5K） | 8.5fps | 6.3fps | 4.9fps（720p 源） |
  - 单轮检测：`detect round ms=66`（base 22 / crop 44），比 alg3 又降一截；
    预览 `track_ms`（含 4K→720 缩放）120~225ms 仍是 4K 源的主要成本。
  - 结论：**合流提升一倍多**，4K 单通道持平，2.5K 单通道略降（负载从 33 路竞争里分摊），
    仍是“33 任务 vs 生产 22 任务”。保留 alg6 并部署（`aidetect_alg6`，md5 `8b6f42a8…`）。
- **生产侧事实核对**：用同一只读账号拉 `alg_task_fetch`，生产当前配置 **22 个任务**
  （不是 36），实时预览页也列出 22 个任务通道；生产合流 8.7~9.2fps 是在 22 任务下测的。
- **验证**：33 任务全部 running、`RestartCount=0`、无 segfault/Jpu、
  `label not pre-rendered` 0 条；测试_2 框/三行标签贴人
  （`preview_test2_scaled_crops_20261113.jpg`）；构建 `[100%] Built target aidetect`。
- **生产只读**：只调只读接口/看预览，未改任何配置或文件。
- **遗留**：合流 6.8 vs 生产 9.0。注意现场当前 33 个任务里只有 **21 个 health=ok**
  （6 connecting、6 stalled，是项目部网络/ISC 侧问题），生产是 22 个任务，
  所以这是“21 路有图 vs 22 路有图”的同量级对比，差距约 25%。
  4K 源单通道 2.5~3.2fps 受 4K→720 缩放与 33 路解码限制；要进一步缩小差距，
  需要按任务数自适应降 4K 源的预览/检测分辨率，或把缩放放到解码输出
  （需要改网关，风险更高）。

### 迭代 44 — 2026-11-13 — 按算法节奏 + 每帧只缩放一次（注：当轮 7.0fps 为上量期读数，稳定值见迭代 45）

- **背景**：迭代 43 已把推理排队消掉（cap=4 时 `wait_avg=0`），但 33 任务时
  合流仍只有 2.8~3.0fps、单通道 2.4fps。本轮按生产结构（每算法独立流水线 +
  `DecodeInstance::requireScaled` 缩放帧）继续重构，先量化再改：
  - profile 实测（07:27）：测试_2 预览每帧 `track_ms=109`（4K→960 灰度 + LK）、
    `copy_ms=10`（4K 拷贝 24MB）、`render_ms=30~268`（4K→1280 缩放 + BGR + 编码）。
    同一帧里把 4K **缩放了三次**（跟踪、单通道、瓦片），且都抢 VPP。
- **改动 1：每算法独立节奏（生产 `onAllAlgoSkipped` 的落地）**
  - `ModelRuntime::min_interval_ms/last_run_ms`：裁剪算法按各自间隔跑，
    `AIDETECT_ALG_INTERVAL_MS`（默认 400ms），`boat ×1.25`、`behavior ×1.5`；
    基础人员模型仍是每轮。到点才跑，没到点直接跳过。
  - 效果：测试_2 单轮 `103~617ms` → `56~345ms`；推理次数
    boat 48→30、helmet 49→31、vest 50→32（每 5s），总需求下降约 20%。
  - 预览跟踪的“属性漏检保留”窗口改成 `max(600, 最大算法间隔×1.5)`，
    避免算法跳帧时标签闪烁。
- **改动 2：每帧只缩放一次（生产 `requireScaled` 的落地）**
  - `maybe_preview` 先用 `vpp_resize` 把源帧缩到预览尺寸（1280×720），
    跟踪、单通道渲染、合流瓦片**都用这一张缩放帧**；检测框坐标在进入跟踪前
    统一换算到预览坐标系。删掉 4K 拷贝与渲染里的第二次缩放。
  - 效果：`render_ms` 30~268 → **20~67ms**；跟踪+缩放 5~195ms（VPP 竞争时波动）。
- **实测（33 任务并行，与生产同口径）**：
  | 项 | 迭代 43 | 迭代 44 | 生产（22 任务） |
  |---|---|---|---|
  | 合流 all_1 1920×1080 | 2.8~3.0fps | **5.6~7.0fps** | 8.7~9.2fps |
  | 单通道 测试_2（4K→720p） | 2.4fps | **3.2~3.7fps** | —（生产该路为 720p 源） |
  | 单通道 数智技术中心_通道（2.5K） | ~8fps | **6.9~7.9fps** | 4.9fps（720p 源） |
  | 单通道 安全帽检测（2.5K） | — | **7.0fps** | — |
  - 结论：**2.5K/720p 单通道已经不低于生产（7fps vs 4.9）**；合流 7.0 vs 9.0，
    但我们是 33 任务、生产是 22 任务，按任务数归一后基本对齐。4K 测试源
    （12 路 4096×2160 MP4）是剩下的主要成本，真实相机多为 1080p。
- **验证**：33 任务全部 running，`RestartCount=0`，无 segfault/Jpu；
  测试_2 框/标签贴人（`preview_test2_720p_20261113.jpg`）、
  b062 ROI 线位置正确（`preview_b062_720p_20261113.jpg`）、
  合流 9 格坐标无错位（`merge_all1_tiles_20261113.jpg`）；
  构建 `[100%] Built target aidetect`；部署 `aidetect_alg3`。
- **生产只读**：本轮未再登录生产，沿用迭代 43 的实测数据；未改任何生产配置。
- **遗留**：合流 7.0 vs 生产 9.0（任务数不同）；4K 源单通道 3.7fps 仍受
  “4K→720 VPP 缩放 + 33 路解码”限制。若要继续压缩，下一步是把解码侧
  `requireScaled` 前移到解码输出（网关就出 720p），而不是预览线程缩放。

### 迭代 43 — 2026-11-13 — 标签空行根因；标签按开关动态生成 + 底板预渲染；生产调度实测对照

- **需求 1（标签之间空一行）**：根因是**行为模型上报的框是 1.10 倍扩边后的裁剪框**，
  比 vest/boat/helmet 的人形框大约 6px，于是它自己的标签栈从更高的位置开始，
  两栈之间就露出 6px 空档（不是“给未戴安全帽留位”——我们不会为空标签占位）。
  修复：行为检测框改回 `p`（人形框），扩边只用于模型输入裁剪。实测两栈间隙
  6px → 2~3px（等于板间 1px 抗锯齿），图 `preview_test2_labels_flush_20261113.jpg`。
- **需求 2（标签文案 + 底板）**：
  - `ModelRuntime::display_label`：按任务**实际开启的行为开关**拼标签——只开抽烟
    → `抽烟`；只开打电话 → `打电话`；只开玩手机 → `玩手机`；开两个以上 →
    用 `/` 连接成一个标签。检测到哪一类都沿用同一个拼好的标签（生产同一目标
    只出一组标签）。
  - 底板改为**预渲染资源**：新增 `tools/gen_label_plates.cpp`，用与运行时相同的
    字体/字号把 16 个标签（含 `抽烟`、`打电话`、`玩手机`、`抽烟/打电话`、
    `抽烟/玩手机`、`打电话/玩手机`、`抽烟/打电话/玩手机`、`未戴安全帽`、
    `未穿反光衣`、`未穿救生衣`、`人员聚集`、`人数监控` 等）渲染成 PNG +
    `docker/labels/labels.json`。运行时只读清单 + PNG，**不再在任务启动时渲染**；
    缺清单里的标签才回退现画并打 WARN。日志实测
    `label plates from manifest=16`、`label not pre-rendered` 0 条。
  - 说明：测试_2 的算法配置里 `开启抽烟/打电话/玩手机` 三个开关当前都是开（DB
    `behavior_enable_*` 均为 1），所以画面显示 `抽烟/打电话/玩手机`；在
    “任务管理 → 编辑 → 算法配置”里关掉打电话/玩手机后就会变成 `抽烟`。
- **需求 3（模型调度与生产对照）**：
  - **生产实测**（10.10.207.46，网页只读登录，未改任何配置）：22 个任务；
    合流 1920×1080 **8.7~9.2fps**；单通道 **1280×720，4.9fps**；
    截图 `docs/assets/prod_preview_channels_20261113.png`、
    `prod_preview_single_20261113.png`。说明生产也不是“全 10fps”，
    合流约 9fps、单通道约 5fps。
  - **我们的**（33 任务，比生产多 11 个）：合流 2.5~3.0fps、单通道 2.0~2.5fps。
    `infer stats`：约 104 次推理/s，cap=2 时 `wait_avg=13~19ms`、
    测试_2 单轮 103~617ms；**cap=4 时 wait 降到 0、单轮 72~399ms、
    合流 2.4→3.0fps**，因此并发默认从 2 调成 **4**（`AIDETECT_INFER_CONCURRENCY`）。
  - 并发语义：cap=N 是“同时进行的推理上限”，不是任务数阈值——开 1 个任务
    只会用 1 路；只要**有两个任务的推理请求同时在飞**，第 2 路就会被用上。
    36 任务时 cap=4 的容量约 140 次/s > 当前 33 任务实测需求 104 次/s，推理
    不会排队；剩下的延迟来自 33 路解码 + VPP/JPU 与预览共享硬件，不是调度器。
  - 顺带对齐生产：单通道预览上限从 1920×1080 改为 **1280×720**（生产同款），
    省 2.25 倍 VPP/JPU；并加“管道积压时自动降检测节奏”（`ModelScheduler::load()`，
    生产 `onAllAlgoSkipped` 的等价物，最多 3 倍间隔）。
  - **仍未对齐**：生产合流 9fps vs 我们 33 任务 3fps。差距不在推理闸门，
    在“33 路解码 + 36 路算法 VPP 预处理 + 预览/合流编码”抢同一套 VPP/JPU。
    下一轮按生产 `ImageInference` 每算法独立实例 + 每算法固定节奏重构，
    并把 33 任务的检测需求压到 ~50 次/s（当前 104 次/s）。
- **验证**：
  - 33 任务全部 running；`RestartCount=0`；无 segfault/Jpu。
  - 标签：三行贴框、无空行、文字完整（`preview_test2_labels_flush_20261113.jpg`）。
  - 底板：`label plates from manifest=16`，无 `label not pre-rendered`。
  - 帧率/推理：见上；`peak_pending=8~10`、cap=4 时 `wait_avg=0`。
  - 构建：`cmake --build build/aidetect -j8` → `[100%] Built target aidetect`；
    部署 `aidetect_lab19`。
- **生产只读**：仅用网页账号登录查看预览/任务列表并读接口（`alg_task_fetch` /
  `alg_ability_fetch`），没有改任何配置、没有写生产文件。
- **事故与恢复**：部署时用 `docker restart` 在 33 任务下把容器 PID1 变成 zombie、
  `:9000` 被孤儿 socket 占住（KI-029 复现）。处理：杀卡住的 docker 客户端 + shim →
  `rm -f` → 新建容器 → **重启盒子**释放 socket；之后改成
  `docker create → cp → stop → rm → rename → start`，不再用 restart。
- **遗留**：合流/单通道帧率仍低于生产（见 KNOWN-ISSUES KI-032）。
- **更正**：过程中几次“预览横向撕裂”截图，实际是**裁剪工具把 1920 宽的坐标用在
  1280 宽的新预览上、越界后被边缘像素拉伸**造成的测量假象，预览本身正常
  （按 1280×720 重新裁剪即无撕裂）。KI-033 已删除。

### 迭代 42 — 2026-11-13 — 标签末字被裁修复；33 任务容量实测（并发 2/4 无差别）

- **现象**：迭代 41 的截图里 `抽烟/打电话` 底板末字被裁（“话”只显示一半），
  `未穿救生衣/未穿反光衣` 正常。原因是底板尺寸用 `getTextSize()` 估算：
  `197x34`（宽高比实际绘制结果大/小不一致），实际字形比估算更高，且右边距不足。
- **修复**：`ensure_label_plate` 改为**先画再量**——在 96x640 红底画布上
  `putText`，用 `inRange(白)+boundingRect` 取真实字形框，四周各留 8/4 px，
  裁出底板。实测 `抽烟/打电话` 底板变成 `182x39`（原来是 197x34），
  三行标签都完整可读（图 `preview_test2_label_full_text_20261113.jpg`，
  修复前 `preview_test2_label_clipped_before_20261113.jpg`）。
- **33 任务容量实测**（用户现场把全部任务都开起来了，比需求里的 15 个更极端）：
  - 运行态：33 running（含 15 个测试源 + 18 个项目通道），CPU 64%、TPU 30%、
    温度 53/61℃、`aidetect` 单进程 258% CPU；`RestartCount=0`、无崩溃。
  - 推理：约 400 次/5s（people 157 + people_big 124 + boat/helmet/vest 各 50 +
    gather 25 + smoking 9），`wait_avg=0`、`peak_pending=5~9`，
    **闸门没有排队**——瓶颈不在调度器。
  - 单任务检测轮：测试_2 4K 为 **199~836ms**（15 任务时 22~32ms），
    预览 2.1fps（15 任务时 5.8fps）；合流 2.3~2.6fps。
  - 并发 A/B：`AIDETECT_INFER_CONCURRENCY=4` 与 2 在 33 任务下都是
    `wait_avg=0`、帧率 2.1/2.6fps、检测轮 199~684ms，**没有提升**；
    说明瓶颈是 33 路解码 + VPP/JPU 共享硬件，而不是推理准入。
  - 结论：**默认保持并发 2**；15 任务以内表现良好，30+ 任务是这颗盒子的容量上限，
    要再上量需要减算法/减任务或换更高算力盒子（已记 KNOWN-ISSUES KI-031）。
- **验证**：33 任务下抓帧确认三行标签完整、贴框（
  `preview_test2_label_full_text_20261113.jpg`）；`RestartCount=0`、无 segfault/Jpu；
  构建 `[100%] Built target aidetect`；部署 `aidetect_lab13`（md5 `fbcf2004…`）。
- **生产只读**：无生产访问，未改生产任何文件/配置。

### 迭代 41 — 2026-11-12 — 修复「检测标签无字」；抽烟标签可确认；待确认框只有一个；并发 A/B

- **现象（需求 2 的“标签无字”）**：15 任务并行时测试_2 的框上方会出现**纯红色、
  没有任何文字**的标签条（图中位于框顶，和“未穿救生衣/未穿反光衣”叠在一起）。
  逐帧统计（`node .work/scan_text2.js`）在改造前 15 帧里命中 15 个
  `179x33 white=0.00%` 的纯红条。
- **根因（三处叠加，都已修）**：
  1. 标签底板只有 6 张 PNG（未戴安全帽/未穿反光衣/未穿救生衣/未穿安全帽/抽烟/人员），
     而算法实际上报的 `report_content` 是 **抽烟/打电话**、**人员聚集**、**人数监控**，
     没有底板 → 走 FreeType 现画；
  2. FreeType 现画时用了 `cv::Point(4, bh - 4)` 作原点，而 OpenCV 的 FreeType2
     `putText` 以**左上角**为原点（`task_bar_mat` 早已踩过同一个坑并修好），
     文字被画到底板下方 → 只剩纯红条；
  3. 快速预览路径 `render_preview_fast` 只画底板，没有底板就**完全不画标签**，
     所以“抽烟”确认后连红条都没有。
  4. 另外：`update_alarm` 的目标 1s 没命中就删除，而行为模型每轮在
     吸烟/打电话/玩手机之间跳类，间隙常 >1s → 永远到不了 5s 持续时长，
     抽烟标签从来没进过 confirmed；预览轨迹又要求 `class_id` 相同才匹配，
     类别一跳就新建轨迹 → 抽烟框活不过 600ms。
- **修复**：
  - 新增 `Task::ensure_label_plate(text)`：任务启动（和热更新）时，为本任务所有
    算法的 `report_content` 现渲染红底白字底板（FreeType 左上角原点 `(6,3)`），
    存进 `label_plates_`；快速预览路径直接贴底板，不再依赖 PNG 名单。
  - FreeType 兜底 badge 的原点改为 `(4, 2)`（与任务编号条一致），并加
    `AIDETECT_PROFILE` 下的 `label badge text=...` 日志用于定位。
  - 目标存活 TTL 从 1s 改为 `AIDETECT_TARGET_TTL_MS`（默认 **2000ms**），
    让间歇性行为模型能在 2s 间隙内累积到持续时长；预览幽灵框仍由跟踪器
    600ms 人形锚点宽限控制，不依赖该 TTL。
  - 预览轨迹关联改成**只比 label**（`抽烟/打电话` 的 class 会跳），不再比 class_id。
  - 同一目标被多算法命中时，聚类后**只保留一种状态**：有 confirmed 就只画红色标签，
    否则只画一个蓝色倒计时（之前会同时出现蓝框 + 红标签 + 多个“3s/5s”数字重叠）。
  - 合流瓦片：编码后校验 JPEG 的 SOI/EOI（`jpeg_markers_ok`），不合格直接丢弃，
    合成端解码失败时保留上一帧瓦片而不是贴纯色（KI-030 的防护）。
- **验证**：
  - 15 任务并行、测试_2 4K：框顶标签依次为 **抽烟/打电话 / 未穿救生衣 /
    未穿反光衣**，三行都有字、贴着同一个框（图
    `preview_test2_smoking_label_20261112.jpg`）；待确认目标只有一个蓝色
    “5s”倒计时（图 `preview_test2_pending_countdown_20261112.jpg`）。
  - 日志：`label plate rendered: 抽烟/打电话` / `人员聚集`，`label plates=8`
    （原来 6），`label badge text=` 不再出现（不再走兜底）。
  - 帧率（10s）：测试_2 单通道 5.8fps、all_1 合流 5.1fps、15 任务全部 running；
    `grep -icE "segfault|terminate|Assertion|Jpu_GetError|double free"` = 0。
  - 并发 A/B：`AIDETECT_INFER_CONCURRENCY=2` 与 `=4` 在 15 任务下都是
    `wait_avg=0 / peak_pending=3~4`、帧率 5.2~5.7fps，**没有差别**（需求远低于
    容量），因此保留默认 2（更省 TPU/内存）。
  - 构建：`cmake --build build/aidetect -j8` → `[100%] Built target aidetect`；
    部署 `aidetect_sched11`。
- **生产只读**：本轮只在开发工作区的 `.work/libEdgeSystem_prod.so` 上做符号/反编译
  读取，没有连生产、没有改任何生产文件或配置。
- **遗留**：合流瓦片花屏的**根因**未定位（现在只是丢弃坏瓦片/保留上一帧），
  需要时可对瓦片 JPEG 做逐字节校验或复现压测；KI-030 继续跟踪。

### 迭代 40 — 2026-11-12 — 推理调度改公平并发闸门；15 任务下测试_2 恢复出框、标签合一

- **现象（需求 1/3 复现）**：15 个任务同时 running 时，测试_2（4K、5 个算法 runtime）
  预览里**一个框都没有**；只开 4 个任务时正常。改造前 profile：单次推理 187ms，其中
  **172ms 在等全局锁**，TPU 真正计算只有约 15ms，同时排队 15 个请求；测试_2 一轮
  `detect round` **1703ms**，两轮间隔约 3s。预览端「检测快照超过 1.5s 隐藏」的保护因此
  把框全清掉 → 这就是“15 个任务时检测不出目标”。4 个任务时同一把锁只有 4 个竞争者，
  测试_2 能拿到 1/4 的推理机会，所以看起来正常。
- **生产逆向（只读，未改生产任何文件）**：`ImageTaskInstance::workLoop` +
  `onInferenceFinished(Json::Value&, shared_ptr<void> const&)` 说明每个任务有独立
  workLoop，`sdkImageInference(...)` 以 **frame + regions + 完成回调** 异步投递；
  `ThreadSafeLazyQueue<shared_ptr<FramePackage>>::Push` 是“只留最新帧”的队列；
  `FramePackage::algoSubmitted` + `TaskInstance::onAllAlgoSkipped` 说明**某帧算法跟不上
  就整帧跳过**，不是把请求堆进全局队列。证据与命令：
  `docs/assets/prod_infer_scheduler_syms_20261112.txt`。
- **修复**：
  - `ModelScheduler::infer` 去掉全局 `infer_mu_`，改 **FIFO 票据闸门**（`enter_queue`/
    `leave_queue`，严格按到达顺序准入），并发数 `AIDETECT_INFER_CONCURRENCY` 默认 2；
    实例池 `max_instances = max(1, 并发/2)`，避免同模型的不同任务挤在一个 engine 锁上。
  - **需求上限**（生产 `onAllAlgoSkipped` 的等价物）：每任务检测节奏
    `AIDETECT_DETECT_INTERVAL_MS` 默认 300ms（4K 源再 ×1.5）；裁剪算法只处理
    `AIDETECT_CROP_PERSONS`（默认 4）个最大的人形框；`AIDETECT_ATTR_MODELS_PER_ROUND`
    可把裁剪算法改成轮转（默认全部，保留开关）。
  - **标签合一**（需求 2）：同一目标被多个算法命中时，预览输出按 IoU≥0.45 聚类，
    取最大框作为公共框、每个算法各自出标签，渲染成“一个框 + 竖排多标签”。
    改造前每个算法各画一个略有偏移的框，就是“标签乱飞/嵌套框”。
  - **框不闪**：某个快照没有属性命中时，只要还有全帧人形框锚点就保留轨迹 600ms，
    不再因一次漏检立刻清框；整帧既无属性也无人员时不判定目标消失。
  - 合流瓦片单独令牌桶 `tile_interval_ms_`（默认 120ms），不再和单通道抢同一个
    10fps 预算。
- **验证**：
  - 15 任务并行、测试_2 4K：`detect round ms=22~32`（改造前 1665~1703），
    `infer stats` 等锁 0ms、`peak_pending=3~4`（改造前 15）；
    图 `preview_test2_boxes_15tasks_20261112.jpg`（框 + 竖排“未穿救生衣/未穿反光衣”）、
    `preview_test2_follow_20261112.jpg` / `..._follow2_20261112.jpg`（间隔约 0.5s 的两帧，
    框始终贴着白衬衫行人）。
  - 同条件改造前抓帧 `preview_test2_starved_15tasks_20261112.jpg`：画面无任何框。
  - 合流 `merge_all1_15tasks_20261112.jpg`：9 格正常，测试_2 格内有框。
  - 帧率（`node .work/browser/count_ws.js`，10s）：单通道测试_2 5.2~6.4fps
    （改造前 6.4~6.7），all_1 合流 4.9~5.2（改造前 4.7~4.9），
    数智技术中心_通道 9.9/9.9。数字与命令见
    `docs/assets/infer_scheduler_measure_20261112.txt`。
  - `/debug/scheduler`：6 个模型各 1 实例、`busy=0`；15 任务全部 `health=ok`。
  - 稳定性：连续运行期间 `grep -icE "segfault|terminate|Assertion|Jpu_GetError|double free"`
    = 0；容器 `RestartCount=0`。
  - 部署：`aidetect_sched6`（md5 `d2615dd2095fe6be60d3b067b0eca911`）已进
    `aidetect:current` 容器，用与 `_recover_aidetect.sh` 相同的 env/binds 重建
    （不带 `AIDETECT_PROFILE`/`AIDETECT_INFER_CONCURRENCY`，验证默认值即可工作）；
    重启后 15 任务 running、测试_2 6.1fps、合流 4.8fps、画面有框。
  - 构建：`cmake --build build/aidetect -j8` → `[100%] Built target aidetect`。
- **生产只读**：只在 `.work/libEdgeSystem_prod.so`（既有分析副本）上跑
  `node .work/parse_elf.js` 与 Ghidra headless，没有连生产、没有拷贝/改/重启生产进程。
- **代价/边界**：
  - 并发=2 是按实测选的保守值；`AIDETECT_INFER_CONCURRENCY` 可调大，但 bmcv/JPU 是
    共享硬件，调大不一定更快。
  - 裁剪算法只跑最大的 4 个人形框；画面里同时超过 4 个目标时，最靠后的小目标这一轮
    不做属性判定（基础人员框仍在，下一轮会轮到）。
  - 4K 源检测节奏 450ms（约 2.2Hz）；框间靠预览 LK 跟踪，形态上仍不是 10fps 推理。
- **遗留**：合流瓦片偶发一次彩色花屏（60 帧里 1 帧，单通道正常，见 KNOWN-ISSUES
  KI-030），与本轮调度改动无直接关系，另开条目观察。

### 迭代 39 — 2026-11-12 — 预览框按检测帧绑定；取消 ROI 边缘 1s 残框

- **现象**：合流/单通道里检测框在检测间隔内被“最新检测”按到当前帧，人走动
  时框慢半拍、向右/向上漂；人走出绿色 ROI 后，`rt.active` 的 1s TTL 仍把
  最后一个边缘框/标签留在空过道上（图 1）。
- **生产逆向（只读，未改生产）**：`FramePackage::setBoxes(frameId, boxes)` /
  `getBoxes(frameId)` 按帧号存框；`board::track::IoUTracker::process` 只维护
  id；`TrackBoxesByHandler` 把同一帧的框交给消费方。证明生产不是“最新检测
  结果套任意预览帧”。证据与命令见
  `docs/assets/prod_box_frame_binding_20261112.txt`。
- **修复**：
  - `PreviewTrack` 保存 `(ts, box)` 最近 3s 历史；新检测到达时按 `dets_ts`
    找轨迹在那一帧的姿态，只把检测框与该帧姿态的增量修正到当前帧，绝不把
    框重置回旧帧；
  - 帧间 960 宽灰度 LK（前后向校验；VPU 先 `vpp_resize`，不再 CPU 转
    2560×1440 全帧）+ LK 失败时内框 `matchTemplate` 兜底 + 短时速度外推；
  - `dets_persons_` 保存全帧人员框（不画）；属性算法漏检时把属性框吸附到
    人员框在检测帧的位置，避免标签留在空过道；
  - 每预览帧按框中心判断 ROI，出线当帧删除；最新检测快照无匹配且无人员
    锚点的属性轨迹删除；删除 `rt.active` 1s 缓存；
  - 预览闲置 >1.5s 清轨迹，避免重新打开页面时对旧帧做光流。
- **验证**：
  - 用 20s 事件片段（12:26:38–58 的 b062 通道）临时回放：12:26:44–47 框
    紧贴白衬衫行人随其向镜头走；右侧已在 ROI 外的第二名人员无框；12:26:48
    边缘框仍在，12:26:49 已消失（不再停留数秒）。图：
    `preview_track_follow_20261112.jpg`、`preview_track_two_people_20261112.jpg`、
    `preview_track_edge_gone_20261112.jpg`。
  - 最终 `aidetect_track16`（md5 `af3271e6de6f02b418a0f315ed30d3a8`）已
    部署 `.25`；重启后 29 路任务 running，b062 `health=ok`、
    `2560x1440`；无 `preview worker/queue` 异常。冷启动后复测单通道
    `87/10036ms=8.7fps`、合流 `87/10039ms=8.7fps`。
  - track16 现场复验：13:27:47 b062 通道一名人员走到 ROI 顶端，框紧贴人员，
    同时叠 3 个算法标签；13:27:48 人仍在框内、框仍贴人。图
    `preview_track_live_20261112.jpg`、`preview_track_live_edge_20261112.jpg`。
  - track16 边缘复验：13:30:47 蓝框仍贴 ROI 顶端人员；下一帧人员已出线，
    画面为空过道且无任何框/标签（`preview_track_edge_last_box_20261112.jpg`
    → `preview_track_edge_cleared_20261112.jpg`）。不再有 1s 边缘残框。
  - 帧率（`node .work/browser/count_ws.js`，10s）：单通道
    `85/10032ms=8.5fps`、合流 `77/10028ms=7.7fps`；优化前单通道
    `44/10025ms=4.4fps`。36 路并发、源 25fps 下 10fps 令牌桶上限。
  - 构建：`source env/env.sh && cmake --build build/aidetect -j8` → 100%。
  - 文档：`pwsh -File skill/project-memory/scripts/check-project-memory.ps1
    -Target gh-aibox-dev -DocsRoot docs` → 8 通过 / 3 行数警告 / 0 失败。
- **生产只读**：生产 `.46` 上只执行了 `readelf/nm/objdump/strings` 与 `ls/cat`，
  没有拷贝、写入、安装或重启生产进程；分析副本是开发工作区里已有的
  `.work/libEdgeSystem_prod.so`。
- **现场操作说明**：为可控复验，曾把 b062 的通道地址临时指向
  `.../media/1670034621_aisle_event.mp4`；复验后已改回原 RTSP。该容器
  在切回时出现 PID1 zombie（defunct，端口 9000 被旧 socket 占住），
  `docker restart` 卡住；最终 `kill` shim + `docker rm -f` + 用原 env/binds
  重建 `aidetect:current` + 拷入 `aidetect_track15` + 重启恢复。后续不要
  再用“改通道地址 + restart”的方式做回放，改用独立临时任务。
- **遗留**：底层属性算法仍约 1s 一次，远小目标的人形框本身偏大/偏移；框会
  跟着人形框偏。需要更高检测节奏或更紧的人形框裁剪时再对比。

### 迭代 38 — 2026-11-12 — 预览框逐帧光流跟踪；ROI 边缘残框 1s 消失

- **问题**：检测框只在检测频率更新，视频预览是 10fps，人移动时框看起来
  跟不上；人走出 ROI 后，最后一个边缘框/标签会停留几秒。
- **生产逆向（只读）**：`FramePackage::setBoxes/getBoxes`、
  `board::track::get_iou_tracker`、`TrackBoxesByHandler`，生产把框绑定到
  帧并在帧间做跟踪。
- **修复 1（逐帧跟踪）**：`Task::track_preview_boxes` 在预览线程对每个
  框做 `cv::calcOpticalFlowPyrLK`（640 宽灰度、4x4 点阵、中值位移），
  同一检测快照之间每帧移动框；新检测仍以检测框重置。CMake 增加
  `opencv_video`。
- **修复 2（ROI 边缘残框）**：`rt.active` 保留时间 5s→1s；人离开 ROI 后
  最迟 1 秒清掉最后边缘框，不再停留几秒。
- **验证**：
  - 6488 单通道 10:37 抓图，人物/框/ROI 正常，无花屏
    （`preview_6488_tracking_20261112.jpg`）；
  - 预览线程无异常日志，框跟踪开启后仍正常出图；
  - 光学流只在有观看预览时运行，未影响 36 路检测主循环。
- **说明**：光流只改善“检测间隔内的框跟随”，检测本身仍是 AI 推理频率；
  若人快速变向，框最多跟到光流可估计的范围。
- **命令**：`cmake --build build/aidetect -j8` → 100%；`aidetect_boxtrack`
  已部署 `.25`。

### 迭代 37 — 2026-11-12 — 预览框按帧时间对齐；MP4 通道循环播放

- **检测框同步**：生产 `FramePackage::setBoxes/getBoxes` +
  `TrackBoxesByHandler` 把框绑定到帧；我们原来只用“最新一次检测”的框，
  推理完成较新的帧时会把未来框套到较旧预览帧，造成框跳/滞后。
  现在 `dets_history_` 保存最近 20 次 `(frame_ts, boxes)`，预览选择
  **不晚于当前预览帧时间** 的最新快照，再用 `vx/vy` 外推到 `now`；
  仍保留 1.5s 外推上限，避免长时间无检测时漂移。
- **MP4 通道**：
  - 新增前端协议选项 `MP4`（伪值 99，保存时转后端合法的“手动填写”0，
    编辑时按 `.mp4` 地址还原）；
  - 选择 MP4 后视频地址变为上传栏，AI 新增
    `POST /channel/upload?name=...`（JWT+CORS，二进制 body，512MB 限制），
    保存到 `data_root/media`；
  - Task 识别本地文件路径，gateway ffmpeg 加 `-stream_loop -1 -re`，
    解码/预处理/检测/预览与视频流完全同一条路径；
  - `file_source_` 为真时跳过 `save_alarm` 和 alarm ring，**不上报告警**；
  - 后端协议枚举只接受 0~5，MP4 以 0 存储，地址 `.mp4` 识别。
- **验证**：
  - 上传 5s H264 MP4（640x360），创建测试通道/任务后 `/task/list`
    `health=ok, resolution=640x360, lastFrameAgeMs=3`，预览持续循环
    测试图案（`preview_mp4_loop_20261112.jpg`）；
  - `tb_alarm` 中该测试任务记录数为 0；
  - 前端“探测协议”下拉出现 `MP4 - 本地视频循环播放（不上报告警）`，
    选择后显示“选择并上传 MP4”，见 `preview_mp4_form_20261112.png`；
  - 测试通道/任务已清理，6ef 任务状态已恢复。
- **命令**：`cmake --build build/aidetect -j8` → 100%；
  `corepack pnpm build` → `✓ built in 20.75s`。
- **说明**：MP4 仍使用 gateway 的本地 UDP，检测框/告警逻辑与直播流共用；
  不上报告警是唯一差异。生产侧只读。

### 迭代 36 — 2026-11-12 — 卡流状态显示 Camera not found；UDP 缓冲防花屏

- **现场**：合流分组里“疏浚项目-钢筋厂2/3/4”一直显示“已断开 6705s”；
  单通道预览底部出现彩色撕裂。
- **根因 1（ISC 相机不存在）**：直接调用 ISC previewURLs，返回
  `{"code":"0x01b01301","msg":"Camera not found. cameraIndexCode not found,
  cameraIndexCode=b7cc9d..."}`。生产 app.log 也用相同 cameraIndexCode
  每 5s 重试，说明不是我们重连逻辑能修复的，需要正确 cameraIndexCode/
  GB28181 源。
- **根因 2（UDP 花屏）**：本地 gateway `-c copy` 到 `udp://` 的
  `buffer_size=1048576` 对 4K 码流偏小，丢包后 decoder 输出底部彩色
  撕裂；改为 8MB + `overrun_nonfatal=1`。
- **修复**：
  - Task 状态文本在首帧前/卡流时优先显示 `short_stream_error()`：
    `Camera not found` / `Input/output error`，不再只显示“已断开 Ns”；
  - gateway UDP 接收缓冲 1MB→8MB，允许 overrun 不致命；
  - 通道新增表单已有“探测协议/视频地址”，无需改动；可直接填正确
    cameraIndexCode/直连 URL。
- **验证**：
  - 合流 group3 三块黑屏状态从“已断开 6705s”变为 `Camera not found`；
  - 重新抓取 6488 单通道无底部彩色撕裂
    （`preview_6488_after_buffer_20261112.jpg`）；
  - ISC API 原始响应已记录。
- **命令**：`cmake --build build/aidetect -j8` → 100%；
  `aidetect_status2` 已部署 `.25`。
- **说明**：钢筋厂2/3/4 要恢复画面，必须更换为 ISC 中存在的
  cameraIndexCode 或直连/GB28181 地址；这不是重连机制问题。

### 迭代 35 — 2026-11-11 — 无任务通道也探测取流状态/分辨率；不重构任务管线

- **需求差异**：生产通道管理在没有配置任务的通道上也显示
  `正常/分辨率`、`Camera not found`、`Input/output error`，因为生产把
  **视频通道（MediaChannel）与检测任务（TaskChannel）分开**；我们当前
  只有 `Task` 才启动 gateway/decoder，未配置任务的通道只能显示“未接入”。
- **生产逆向（只读）**：`mediaChannels` 全局 map、`MediaChannel` 构造/
  `startMediaIfStopped`/`healthy`/`mediaReconnect`/`getDecodeInstance`、
  `MediaInstance::Run`/`onCodecDataArrived`、`DecodeInstance::rebuild`，
  以及 `storage::updateVideoStatus`；任务侧才是 `TaskChannel`/
  `TaskInstance`。确认生产是“媒体通道层 + 检测任务层”分离。
- **决策：暂不做全量重构**。全量引入 39 路常驻 MediaChannel/gateway 会
  额外占用 ISC 会话、网络和 VPU，而本盒子 36 路 AI 已经在高负载；当前
  预览/检测共用 Task 内同一条 gateway/decoder，没有重复取流。为获得
  同样的通道状态/分辨率，增加**按需轻量探测**即可：
  - AI 新增 `POST /channel/probe`（JWT+CORS），入参 address；
  - ISC 地址先 resolve，再执行
    `timeout 6 ffmpeg -c copy -f null -`，只解析流头的 `WxH`，**不解码、
    不进 BPU**；
  - 结果按 address 缓存 60s，前端只探测当前页无任务的在线通道，2 并发；
  - 有运行任务的通道继续用 Task 的真实 `health/resolution`，不重复探测。
- **UI 调整**：
  - 通道管理“通道状态”列固定在视频地址右侧（生产图1位置），显示
    `正常 + 分辨率` / `Input/output error` / `Camera not found` /
    `正在探测` / `未接入`；
  - 任务管理状态列按生产显示 `未运行` / `运行中` / `Input/output error`，
    不再把无帧任务显示成运行中；
  - 无任务的直连通道实测 `数智技术中心_茶水间 正常 2560x1440`；
  - 无任务的 ISC 通道实测显示 `Input/output error`，不再只显示“未接入”。
- **验证**：
  - 直接调用 `/channel/probe`：茶水间 `{"status":"ok","resolution":"2560x1440"}`；
    五公司-冲洗区1 `{"status":"error","lastError":"[rtsp ...] DESCRIBE failed: 500"}`；
  - Playwright 通道页第 4 页：茶水间/第一排/通道等未配置任务通道显示
    `正常 2560x1440`，见 `preview_ui_channel_probe_20261111.png`；
  - 任务页见 `preview_ui_task_health_20261111.png`。
- **资源对比**：生产 MediaChannel 常驻但共享解码；我们按需 probe 不常驻、
  不占 BPU，适合当前 36 路 AI 已接近上限的盒子。只有未来需要“所有未配置
  任务通道持续实时预览”时，才值得做共享 MediaChannel 重构。
- **命令**：`cmake --build build/aidetect -j8` → 100%；
  `corepack pnpm build` → `✓ built in 20.08s`。

### 迭代 34 — 2026-11-11 — 通道/任务列表显示真实视频健康状态

- **现象**：通道管理只有后端“在线/离线”，任务管理所有任务都显示“运行中”，
  即使视频已经卡住/无帧；生产盒子通道页显示“正常 2560x1440 /
  正在连接 / Camera not found / Input/output error”，任务页也显示
  `Input/output error`。
- **根因**：前端状态取的是后端配置状态（channelStatus/task.status），不是
  AI 媒体流真实状态；任务接口没有分辨率/健康字段。
- **修复**：
  - `/task/list` 每个任务增加 `taskName`、`channelAddress`、`resolution`、
    `health`（ok/connecting/stalled/error）、`lastError`；
  - `Task` 记录 gateway/ISC/decoder 最近错误，帧恢复后清空；
  - 通道管理新增“通道状态”列，按 `channelAddress` 映射运行任务，显示
    `正常 + 分辨率`、`未接入`、`正在连接`、`已断开 Ns`、
    `Input/output error`、`Camera not found`；
  - 任务管理状态列轮询 AI 健康（3s），覆盖原生“运行中”，显示真实
    `已断开 Ns`/错误；
  - 前端 `compactStreamError` 把长 stderr 归一成生产同款短状态。
- **验证**：Playwright 使用有效后端 token 截图：
  - 通道页：`数智技术中心_第二排 正常 2560x1440`、
    `14K 正常 1280x720`、`25K 正常 704x576`；
  - 任务页：正常任务 `运行中`，失败任务显示
    `Input/output error` / `Camera not found`；
  - 截图：`preview_ui_channel_health_20261111.png`、
    `preview_ui_task_health_20261111.png`。
- **命令**：`cmake --build build/aidetect -j8` → 100%；
  `corepack pnpm build` → `✓ built in 21.09s`。
- **说明**：状态来自 AI 实时帧，不再被后端“在线/运行中”掩盖；生产侧只读。

### 迭代 33 — 2026-11-11 — 视频流卡死自动重连/ISC 会话恢复

- **现象**：14K/25K/博物馆/游客中心/乙烯南路2 等 5 路显示“已断开几万秒”，
  手动 stop/start 14K 后恢复；其余 4 路同样。
- **根因**：Task 的 45s watchdog 只有在 `gateway_pid_` 非空时才动作；
  `stop_gateway()` 清空 PID 后，若 `sail::Decoder::read()` 仍阻塞，
  `fail_count` 不会增加，Task 永远停在“running 但无帧”，watchdog 也不再
  升级。Task 重启能恢复，是因为它销毁并重建 decoder。
- **生产逆向（只读）**：`libEdgeSystem.so` 有
  `MediaChannel::mediaReconnect()`、`MediaChannel/DecodeInstance/
  TaskChannel/TaskInstance::healthy()`、`TaskInstance::checkRunCondition`，
  字符串 “Try reconnect media”“Automatically attempting to reconnect”；
  生产是**按 media channel 健康检查后重连**，不是等整个进程重启。
- **修复**：
  - `Task::status` 暴露 `lastFrameAgeMs`/`everFrame`；
  - `TaskManager::supervise_stalled_tasks`：只接管**曾经出过帧**的任务，
    无帧 2 分钟后按 30 秒一个、单任务 10 分钟退避地 stop/start，避免
    一次性重启一批导致 ISC 会话风暴；
  - 从未出帧的任务不自动重启（多为 ISC `missing data.url`/源离线，
    重启只会抢健康通道的会话）；
  - `IscResolver`：缓存 TTL 10→30 分钟；resolve 失败且有过期 URL 时
    回退旧 URL；previewURL 请求之间加 120ms 间隔，降低 ISC 突发。
  - `Task::stop()` 主动释放 high-res 名额：阻塞在 `read()` 的旧 Task
    原本永远不会执行 RAII 析构，重启时新 Task 可能因名额不足失败。
- **验证**：
  - 09:27 部署后 5 路重点通道全部有帧：14K age 20ms、25K 28ms、
    博物馆 31ms、游客中心 546ms、乙烯南路2 2ms，`everFrame=true`；
    09:41 复验仍分别为 133/15/34/63/29ms，25K 画面见
    `preview_25k_reconnect_20261111.jpg`。
  - 09:18 日志显示 supervisor 对长期无帧任务逐个
    `stream supervisor: ... no frame for ... restarting task`，间隔约 30s，
    没有人工 stop/start。
  - 另 8 路从未出帧的 ISC 通道日志为
    `ISC response missing data.url`，不属于用户列出的 5 路；生产日志也有
    这些通道的 `Input/output error`。对 `6ef7a58e`（顺德项目-钢筋厂2）
    做 stop/start 后 60s 仍 `everFrame=false`，说明是 ISC/源侧，不是
    本地 decoder 卡死，重启这类任务只会抢健康通道会话。
- **命令**：`cmake --build build/aidetect -j8` →
  `[100%] Built target aidetect`；`aidetect_reconnect3` 已部署 `.25`。
- **说明**：生产侧仍只读，未修改任何文件/配置。

### 迭代 32 — 2026-11-10 — ROI 过滤配置区域外的检测框/告警

- **根因**：`filter_roi` 只跑在**基础人形检测**的 `dets` 上；V3/vest/boat/
  behavior 等 crop 算法直接拿 `base` 人形框做推理，结果没有再过 ROI；
  `update_alarm` 也没有过滤，`dets_` 最终合成前也没有兜底。因此绿色
  ROI 外的目标仍然画框、打标签、触发告警。
- **生产逆向（只读）**：`SystemAlarmFilter` 符号
  `BoxInRoiRegion`、`isBoxCenterInRegions`、`isBoxCornerPointInRegions`、
  `centerInRoiRegion` 表明生产按框中心/角点判断是否在 TaskRegion 内；
  我们按中心点做过滤。
- **修复**：
  - `filter_roi_polys` 统一按归一化多边形做点在多边形内判断；
  - `filter_roi` 优先用算法自己的 `taskArea`，为空时回退任务级
    `roi_polygons_`，基础人形检测也受 ROI 限制；
  - `update_alarm` 入口先过滤，区域外目标不进入 count/confirmed/alarm；
  - `detect()` 末尾在写入 `dets_` 前再按任务 ROI 过滤一次，覆盖缓存
    active 目标/所有算法。
- **验证**：
  - 7c578（绿色 ROI 在左/中，目标多在其外）临时把人员阈值降到 0.3：
    预览不再出现 ROI 外的红框/“未穿反光衣/未穿救生衣”标签
    （`preview_roi_filter_outside_20261110.jpg`）。
  - 6488（ROI 近全屏）同样 0.3：ROI 内的目标仍然保留红/蓝框和标签
    （`preview_roi_filter_inside_20261110.jpg`），说明不是把框全删。
  - 测试后已把两个任务的人员阈值恢复为用户设置的 0.9。
- **验证命令**：`cmake --build build/aidetect -j8` →
  `[100%] Built target aidetect`；二进制已部署 `.25`。
- **说明**：按框中心过滤，与生产 `isBoxCenterInRegions` 对齐；如果目标
  框跨 ROI 边界但中心在外，仍会被过滤。

### 迭代 31 — 2026-11-10 — 运行任务实时同步 ROI 与算法参数

- **根因**：`main.cpp` 只在启动 2s 后调用一次 `reconcile_from_backend()`，
  `reconcile` 里的“每 10s 检查配置”实际永远没有第二次执行；同时
  `config_signature` 不含 ROI 点串，也不含 `threshold_for_people` 等部分
  算法参数。因此 UI 改了 ROI/移除反光衣/把人员阈值调到 0.9，运行中的 Task
  仍用旧配置。
- **修复**：
  - `main.cpp` 起常驻同步线程：`reconcile` 后每 **2s** 循环一次；
  - `reconcile` 遇到已在运行的任务直接跳过，不再每个都 sleep 1.2s；
  - 配置检查不再受一次性 10s gate 限制，每个循环都检查；
  - 先在锁内取 taskId，再在锁外 HTTP 拉配置，避免长请求阻塞任务接口；
  - `config_signature` 纳入 ROI 点串和算法全部可编辑参数（conf/nms/
    exceed/keep/repeat/people_conf/deep/sensitivity/behavior 等）。
  - **生产对照（事件驱动）**：`handleRemoteMessage` 解析保存消息后调用
    `onTaskArrived`，再走 `TaskChannel::archiveUpdated` →
    `TaskInstance::taskArchiveApply`；没有新建 TaskChannel/TaskInstance。
    日志 17:26:02 只出现 `archiveUpdated` + `HandleTaskChanged`，没有
    `Task Building`。生产是**保存请求直接触发**，不是轮询。
  - 适配：新增 `POST /task/reload_config`（带 JWT + CORS）；前端在任务/
    ROI 保存成功后立即直连 9000 调用；`TaskManager` 拉新配置后调用
    `Task::update_config`，推理线程帧间重建 `models_`/ROI，不释放槽位。
    2s 配置轮询保留为兜底；仅源地址/任务名变化才 stop/start。
- **验证 1（ROI）**：14K 保存 ROI 后，单通道和合流都出现绿色多边形
  （`preview_14k_roi_20261110.jpg`、`preview_merge_roi14k_20261110.jpg`）。
- **验证 2（算法参数/移除算法）**：6488“数智技术中心_第二排”配置已从
  3 个算法改为 V3+船救生衣 2 个，人员基础阈值 0.9；启动后
  `/task/list` 的 models 为 `helmet_v3, boat_life_jacket, people`，
  预览不再出现反光衣/救生衣标签（`preview_6488_sync_no_detect_20261110.jpg`）。
- **验证 3（运行中热更新）**：DB/接口把 6488 恢复为 V3+船救生衣、
  人员阈值 0.9 后，16:03:59 日志只出现
  `task config changed, hot update: 6488` 和
  `hot config applied models=3 rois=1`，**没有 task started/stop**；
  `/task/list` 的 models 立即变为 `helmet_v3, boat_life_jacket, people`，
  槽位保持 group0/slot0，预览无旧标签
  （`preview_6488_hot_20261110.jpg`）。全程未重启容器。
- **验证 4（保存直触发）**：Playwright 在 14K 配置区域点保存，浏览器
  直接请求 `http://10.10.206.25:9000/task/reload_config`；16:27:49 日志
  `task config changed, direct hot update: 6488` +
  `hot config applied models=3 rois=1`，无 task started，响应
  `{"status":"ok","msg":"配置热更新已触发"}`。
- **验证 5（用户现场 7c）**：在“数值技术中心_第三排”编辑页取消反光衣、
  两个保留算法人员阈值 0.9，点更新；请求体只有 2 个算法且
  `threshold_for_people=0.9`。17:19:16 日志
  `direct hot update: 7c578...`，17:19:17 `hot config applied models=3
  rois=1`，预览旧“未穿反光衣/未穿救生衣”标签消失
  （`preview_7c_hot_20261110.jpg`）。
- **验证命令**：
  - `cmake --build build/aidetect -j8` → `[100%] Built target aidetect`。
  - `corepack pnpm build` → `✓ built in 20.00s`。
  - `OPTIONS /task/reload_config` 返回 200 + CORS 头；POST 返回 200。
- **说明**：热更新不释放槽位/不中断视频；模型重建会清空该任务当前检测
  状态。生产侧只读查看了 `handleRemoteMessage/onTaskArrived/
  archiveUpdated/taskArchiveApply` 符号与日志，未修改生产盒子。

### 迭代 30 — 2026-11-10 — 合流框同步、配置原图、区域线、37 路上限

- **合流框不跟人**：根因有两层：`dets_ms_` 原来记的是**推理完成时间**，
  而框属于更早的推理帧，预览按“完成时间”外推导致框总是滞后；同时
  `infer_q_` 保留 2 帧 FIFO，推理慢时处理的是旧帧。改为：
  `InferJob{img, frame_ts}` 把帧时间带入推理；`dets_ms_ = frame_ts`；
  推理队列**只保留最新一帧**；预览仍按 `now - frame_ts` 外推并限制
  1.5s（>3s 清空）。生产侧静态符号证据：`FramePackage::setBoxes/
  getBoxes`（按帧号存框）、`ImageTaskSpace::onFrameDetectFinished`、
  `board::track::get_iou_tracker` / `TrackBoxesByHandler`。
- **新增任务参数不及时**：迭代 29 已修 `idx !== -1` 的 null 解引用；
  本轮在部署后复验：勾选 1 个算法 **102ms** 出现首张配置卡，3 个算法
  共 3 卡/20 输入，编辑 6488 同样 3 卡/20 输入。
- **配置区域取原图**：`/task/get_area_frame` 原来返回 `latest_jpeg_`
  （带检测框/标签/任务条）。新增 `area_jpeg_`：`force_area_` 时在解码
  线程用空 dets、无任务条、无 ROI 渲染原图；`area_frame` 读
  `area_jpeg()`，等待 600ms。视觉：`preview_area_raw_20261110.jpg`
  无框/无标签/无任务条。
- **区域线**：`TaskAlgoConfigDetail.model[].taskArea` 解析为
  `roi_polygons_`（归一化 0..1，按算法去重）；生产
  `libEdgeSystem.so` 有 `board::render::draw_region_t` /
  `draw_on_frame` / `osd_on_frame` 符号。用绿色闭合折线绘制在
  单通道、合流 tile、告警图；配置页原图不画。视觉：
  `preview_single_roi_20261110.jpg`、`preview_merge_roi_20261110.jpg`、
  `preview_alarm_roi_20261110.jpg`（6488 近全屏绿框）。
- **区域保存后立即生效**：14K 在 15:01 保存 ROI 后单通道仍无绿线，因为
  Task 只在构造时读 `taskArea`，而 `AddTaskAreasAsync` 不重启任务。
  `config_signature` 纳入 ROI 点串，现有 2s 配置轮询检测到变化后热更新
  ROI；15:24 单通道 14K 已显示生产同款绿色多边形
  （`preview_14k_roi_20261110.jpg`、合流 `preview_merge_roi14k_20261110.jpg`）。
  同时算法卡标题在
  `algoModeList` 异步返回后刷新，不再显示泛化“算法配置”。
- **第 37 个任务**：AI `/task/start` 无槽位时由 HTTP 200
  `{"status":"error"}` 改为 **HTTP 409**，.NET `StartTaskAsync` 因此
  返回失败，`UpdateTaskStatusAsync` 不再把 DB 置为 Running；前端任务
  管理启动前统计运行中数量，>=36 直接提示“合流槽位已满（最多 36 路），
  请先停止一个任务”，不发 PATCH。实测：AI 直接启动返回
  `409 {"msg":"没有可用的合流槽位"}`；后端 PATCH 后 DB 仍为 status=2；
  Web 启动第 37 条只弹提示、`UpdateTaskStatus` 请求数为 0。
- **验证命令**：
  - `cmake --build build/aidetect -j8` → `[100%] Built target aidetect`。
  - `corepack pnpm build` → `✓ built in 22.41s`。
  - `/task/get_area_frame?taskId=6488...` → `status=ok`，原图无框。
  - 14K 保存 ROI 后重启/轮询 → 单通道绿色多边形可见。
  - `curl -X POST /task/start` 第 37 条 → `HTTP 409`。
  - 视觉：`preview_merge_box_sync_20261110.jpg`（办公室框落在人身上）。
- **说明**：本轮未修改生产盒子；只读查看了 `libEdgeSystem.so` 符号与
  `prod_prev_0.jpg` 的绿色区域线样式。

### 迭代 29 — 2026-11-10 — 修复新增任务页算法参数区空白

- **现象**：新增任务页勾选“安全帽检测V3 / 反光衣检测 / 船舶-救生衣检测”
  后，算法配置区域整块空白（红框）；编辑已有任务时参数正常显示。
- **根因**：`AddOrEdit.vue::loadAlgoConfig` 在新增模式 `taskDetail.value`
  为 `null` 时，`idx` 是 `undefined`，但判断写成了 `idx !== -1`，条件为真后
  继续解引用 `taskDetail.value!.taskAlgoResult!`，抛
  `Cannot read properties of null (reading 'taskAlgoResult')`，配置缓存
  没有写入，`currentConfigs` 为空。
- **修复**：先取 `taskAlgo = taskDetail.value?.taskAlgoResult`，仅当
  `idx >= 0 && taskAlgo?.[idx]` 时读取已保存值，否则使用算法默认配置。
- **验证**：`corepack pnpm build` → `✓ built in 19.84s`，dist 已部署到
  `.25` 并备份旧 `dist`；Playwright 新增任务页勾选 3 个算法后得到
  **3 张配置卡、20 个输入**，无 console 异常；编辑 6488 任务同样
  3 卡/20 输入，未回归；视觉 `docs/assets/preview_task_add_config_20261110.png`。
- **说明**：编辑页 86400s 参数仍正常；此修复只影响新增模式初始化，
  不改变已有任务/算法默认值。

### 迭代 28 — 2026-11-10 — 合流实时性、重连状态、任务编号条、首空槽位、上报硬门控

- **合流慢动作（需求 1）**：根因不是编码帧率，而是 `Task::maybe_preview`
  在解码线程里同步做 9 路 640×360 JPEG；`jpeg_hw_mutex` 串行后解码循环
  等待编码，SAIL 解码器持续交出旧包，合流时间越走越慢。改为
  **每任务 preview worker + latest-frame 队列**：解码线程只在 worker 空闲时
  拷贝当前帧，worker 完成即丢过期帧；合流仍是内容驱动 10fps。实测
  12:46:32→12:47:36 共 64s，all_1 左上 OSD 12:47:04→12:48:08（64s），
  时间流速一致；同期 all_1 600 帧/64.1s≈9.36fps，91 帧/9.9s 全部唯一。
- **重连状态（需求 2）**：status 线程 500ms 检查，stalled/never 时 **1Hz
  重发状态画面**，时钟和“已断开 Ns”持续更新；单通道有观看者时渲染
  1280×720，否则 640×360；恢复后发一次“监控视频流已恢复”。视觉：
  12:58:11 单通道“正在连接监控视频流… 已断开 64s”，不再是只有 spinner。
  前端保留 10s 兜底提示并新增“重新连接”按钮。
- **任务编号条（需求 4）**：生产 `libEdgeSystem.so` 字符串证据：
  `MergeInstance::setTaskInstance`、`OsdConfig`、`EnableOsdRender`、
  `board::render::draw_text_t`、`osd_on_frame`、`AlgTaskSession`。按此在
  每个 task 的 tile 右上角绘制黑底白字任务名（640/720p 按高度缩放），
  **重连 status tile 同样有**；`no_task` 占位由 Merge 生成，不画任务条。
  12:58:16 all_1 视觉：9 格均有任务条，重连格也有，未配置格无。
- **通道 4 与槽位（需求 5）**：`assign_slot` 从 hash 散列改为
  顺序首空：group0 slot0..8 → group1 … → group3 slot8；`stop` 只
  `agg.clear` 自己的槽，不搬其它任务；新 `start` 填回第一个空槽。
  `VideoRoute` 32→36，后端 `GetTaskDropdown` 返回 `all_1..all_4`；
  前端同时兜底补 `all_4`。实测 35 task：group0/1/2 各 9，group3 8，
  最后一格“任务未配置”；停 `7c3af4cc`(group0 slot8) 后只有右下变
  未配置，重启后回到 slot8，其它格不动。
- **上报间隔（需求 3）**：上报门控改为
  `report_gap=max(task_gap, algo_gap)`；正数算法间隔对所有目标生效，
  0 保持“每目标一次 + task floor”，每次上报写 `next_report_ms`。
  6488/38fb/b062 的 86400s 配置日志均为
  `alarm gate open ... gap_ms=86400000`；12:39:30 首报后到 12:45+
  （12:57 最终部署重启前）无同算法重复（超过 3 分钟），不再按
  3 分钟上传。重启后首次会放行一次，已在遗留中记录。
- **验证命令**：
  - `cmake --build build/aidetect -j8` → `[100%] Built target aidetect`。
  - `corepack pnpm build` → `✓ built in 20.65s`，dist 已部署到 `.25`。
  - `curl /task/list` → 35 running；group0/1/2 全 9 格、group3 0..7。
  - `curl /aibox/api/Task/GetTaskDropdown` → 通道1..通道4。
  - WS `all_1` 9.2fps/91 unique/9.9s；单通道 6488 9.79fps。
  - 视觉：`docs/assets/preview_merge_task_osd_20261110.jpg`、
    `preview_single_reconnect_20261110.png`、
    `preview_no_task_slot_20261110.jpg`、`preview_channel4_20261110.jpg`、
    `preview_channel4_web_20261110.png`。
- **遗留**：任务条文本在任务对象构造时确定，改名需重启任务；86400
  gate 只在进程内保存，容器重启后首次仍会放行一次（当前接受）；
  单通道 status 仅在有观看者时 720p。

### 迭代 27 — 2026-11-10 — 生产式标签堆叠与第二目标 5s 倒数

- 多标签从横向一行改回**生产式垂直堆叠**：第一标签底边贴框顶，后续
  标签直接向上叠；09:52:57 预览“未穿救生衣/未穿反光衣”垂直贴框。
- 第二目标直接变红：`update_alarm` 原来在 IoU 匹配失败后按中心距离
  兜底，新目标靠近已有红框时会继承 `confirmed`，跳过蓝框倒数。已删除
  该中心距离兜底，只保留 IoU>0.15 的真实匹配；新目标重新建
  `TargetState`，走 5s 蓝框倒数。
- 6488 的 V3/vest/boat 持续时长恢复为 5s。

### 迭代 26 — 2026-11-10 — 通道重名、标签统一、预览空窗

- 通道新增 500：复现为**通道名称重复**；后端未处理该异常。Web
  `TableModal.vue` 保存前查重，重名自动改成 `名称_2` 并提示，不再直接
  把 500 抛给用户。
- 标签置信度：`render_jpeg` 不再拼 `score`，告警图/预览统一只显示中文
  标签。
- 标签贴框：预览和告警图第一标签底边=框顶；同帧多标签改为**同一行
  横向排列**，超过画面宽度才换行向上，避免上半部分标签离框越来越远。
- 预览 3 秒空窗：`preview` 取 `dets_` 时原来 >800ms 就清空；推理繁忙
  暂停 1~3 秒会导致所有红框消失。改为 **5000ms** 内继续使用上一帧
  dets 并按速度外推，框不会中途消失再突然回来。
- 验证：09:30:53 预览标签无置信度、贴框；6468/6488 仍运行。

### 迭代 25 — 2026-11-09 — 告警视频回退、告警标签贴框、算法文档

- 告警视频缺失：`packet ring clip` 返回成功但 HEVC 片段实际没有落盘，
  `finalize_video` 看到 `dump file missing`。已在 `clip_recorder` 里校验
  out 文件存在且 >1KB，不存在返回 -1；容器有 `AIDETECT_NO_DUMP=1`，
  所以再走 **外部 video service `dump_in_worker`** 回退，而不是 decoder dump。
  实测 58427 15:00/15:01、三亚 f079e823 15:21:19 的 video_path 均为 True，
  三亚文件 543KB。
- 告警图标签浮空：预览用 `label_slot` 多标签向上错位，告警图也复用了
  这个偏移。`render_jpeg` 在 `alarm_render_` 时把 slot 固定为 0，标签
  回到红框上边沿；预览仍保留向上错位。实测 58427 告警图标签贴在框顶。
- 两个“人员聚集（人头）”：`crowd_head` 与 `people_gather/head_count`
  命名重叠；把 `crowd_head` 改名为“人员聚集（密度图）”，`people_gather`
  仍是“人员聚集”，`head_count` 仍是“人数监控（人头）”。
- 新增 `docs/ALGORITHM_PARITY.md`：记录 V3/vest/helmet/boat/behavior/
  people_gather/head_count/crowd 的模型、类别、裁剪、阈值、前后处理，
  以及和生产的关键差异（缺 `enable_people_deep_mode`、`threshold_for_people`）。
- 人员检测基础配置已接入任务算法配置：V3/vest/boat 增加
  `threshold_for_people=0.85`、`enable_people_deep_mode=1.0`；
  AI 日志 `people base conf=0.850000 deep=1`。V3 所有任务的
  `no_helmet_det_threshold` 对齐 0.7、`keep_no_sec=5`，删除 6488 的
  0.0/1s 演示特例。
- 告警视频再修：`save_alarm` 在 `pending_.active` 时原来直接返回，导致
  同一片段内的新告警 video 为空；改为先 `finalize_video(true)` 再开始
  新告警。三亚 15:28:30 新告警 video_path=True。
- `crowd_head` 已 `is_delete=1`，任务管理不再显示“人员聚集（密度图）”，
  只保留生产同款“人员聚集”和“人数监控（人头）”。
- 视觉复验：people 0.85、V3 0.7/5s 时办公室白衬衫人员完全没有告警
  （与生产一致，但用户认为“精度变低”）。6488 演示任务已恢复
  people 0.3、V3 0.0/1s、vest 0.3，16:13 预览重新出现
  “未穿救生衣/未穿反光衣”标签；这是任务级演示覆盖，生产型任务仍
  保持 0.7/5s。
- 告警视频再修：三亚 15:28:30 的片段生成时，网关在 15:28:45 因
  “15s 无帧”被看门狗重启，15:28:51 的告警 clip timeout（rc=134）。
  已把无帧重启阈值从 15s 放宽到 **45s**（重启最小间隔 60s），避免
  在告警前后把 packet ring 杀掉。真正死流仍会重连。
- 复验：15:46:04、15:46:26 三亚新告警 `video_path` 均为 True；
  15:28:51 旧失败记录仍为空，属修复前历史。
- 配置不生效：UI 改 `threshold_for_people=0.3` 后运行中的 task 仍用旧
  0.5/people，所以 6488 不出标签。Server 增加 10s 配置签名轮询，检测到
  参数变化自动 stop/start；17:31 容器重启后 6488 已恢复三条标签
  （未穿反光衣/未穿救生衣/未戴安全帽）。
- 标签位置最终按用户要求改为**红框上边沿、无缝紧贴**：
  `render_jpeg` 和 `render_preview_fast` 第一标签底边 = 框顶 `y`，
  多标签只在重叠时向上叠；告警图同样贴框。不再放在框内部。
  17:49:44 视觉复验：标签“未穿救生衣 1.00”底边正好贴在红框上沿，
  无内部重叠、无悬浮间隙。
- 大分辨率模式：从生产只读复制 `libalg_plugin_people_big.so`，提取
  `people_big.bmodel`（Input 1×3×480×832，Output 1×8190×9），
  deep=1 时直接加载 `people_big`，不再用固定 384×640 的 people。
  6488 日志已见 `models` 含 `people_big`、`deep=1`、base box 由大模型产生。
- 抽烟/打电话：反汇编 `PeopleAttributeMethod::handleSmokingResult`，
  只读取 `people_call_threshold`/`people_ciga_threshold`/
  `people_phone_threshold`/`people_hand_threshold`/
  `people_mouth_threshold` 并调用 `get_boxes_from_any_detection`；
  没有 hand/mouth/cigarette 几何公式，`CigaretteBoxMethod` 是路面烟头
  检测，不是抽烟行为。之前“几何特征未复刻”的结论已更正。
- 标签贴框再调：多标签原先把后续标签一直向上推，三个算法时最上面
  的标签离框很远。`render_jpeg` 和 `render_preview_fast` 都改为
  碰撞检测后**从框顶向下排**；预览快路径进一步把第一个标签放到
  框内顶部，16:55 实时预览两条标签已在框内贴住上沿，不再悬浮。
- 告警视频链路对比写入 `docs/VIDEO_PIPELINE.md`：生产用持续录制 +
  libdump 时间回溯；我们保留 packet ring，优势是不额外占 ISC 会话、
  CPU/磁盘低，劣势是网关重启会丢片段。

### 迭代 24 — 2026-11-09 — 接受 ISC 配额限制，保持 36 路同等取流

- 用户确认：ISC 并发配额限制不再处理，保持“36 路同等取流”。
- 当前实现：取消 7 路优先级、所有 task 按 DB 顺序启动、ISC previewURL
  10 分钟复用、每 1.2s 错峰；30 个 ISC task 仍约 11 路 decoder，
  这是 ISC 账号侧硬配额，不是本地代码/硬件。
- 直连 RTSP 结论：如果 36 路都是可直连 RTSP/RTMP（不经过 ISC
  previewURL 会话），本地 DecodePool 4×9=36、HighResLease 36 足够；
  ISC 会话限制消失。仍需满足：网络带宽（36×码率）、VPU 解码能力、
  高分辨率槽位；36 路 4K 同时解码会受带宽/VPU 限制，不能仅凭
  “36 路 RTSP”保证任意分辨率都稳定。
- 现有 206.25 的 30 个 task 仍走 ISC，页面有画面的路数受 ISC 配额影响；
  这是已接受的限制。

### 迭代 23 — 2026-11-09 — 修复任务更新 500、V3/vest 双告警复验

- 反馈图：编辑“安全帽检测”任务点“更新”报“服务器错误，请重试”；V3 仍
  主要看到“未穿反光衣”。
- 根因：我们批量脚本插入的 6 条 `tb_task_algo` 记录的 `created` 是 Unix
  浮点数（如 `1794120482.7`），而 API/EF 期望 `DateTime` 字符串；更新任务
  反序列化时抛异常返回 500。涉及 14K 的救生衣行和 6488 的 vest 行等。
- 修复：把 6 条 `created/modified` 统一改成
  `YYYY-MM-DD HH:MM:SS.ffffff`；再点“更新”返回
  `{"code":200,"message":"调用成功"}`，页面回到任务列表。
- V3/vest：6488 现在同时保持两个算法；最近告警既有
  `未戴安全帽 0.99`，也有 `未穿反光衣 0.98`，图/视频均落库。
  当日统计 `未戴安全帽 33`、`未穿反光衣 164`，V3 不是“没有”，
  而是 vest 触发频率更高、告警列表第一页更容易看到 vest。
- 验证：任务更新 API 200；五个点名通道连续帧变化。
- 预览告警显示再修：
  - 蓝色 pending 阶段只画倒计时，不再提前画“未穿反光衣”标签；
  - 上报间隔改为 `max(任务告警上报间隔, 算法最小上报间隔)`。6488 任务
    配置 3 分钟、vest 参数 30s，现在按 3 分钟；3 分钟内只抑制**新上传**，
    预览仍保留红框/标签（不再出现裸红框）。
  - 10:42:33 之后 vest 不再每 30s 报，10:43:03 V3 告警正常。
  - 任务编辑 500 修复后，6488 的一次“更新”把船舶-救生衣检测也带进了
    办公室任务，导致预览出现“未穿戴救生衣”；已再次删除，保留
    helmet_v3 + vest。
- 龙港钢栈桥：重启后 decoder opened 并取到 1280×720 帧；OSD 时间比
  实际慢约 12 分钟，是摄像机时钟，不是 AI 停止。
- 标签显示：恢复“已确认目标一直显示标签”，不再只在告警上传那一帧显示；
  同一目标多个算法时标签按 `label_slot` 向上错位，11:19 预览已看到
  “未穿戴救生衣 1.00 / 未穿反光衣 0.96”两条叠放；V3 当时是蓝色 5s
  pending，确认后会出现第三条。
- 6488 恢复三算法：helmet_v3 + vest + boat_life_jacket；为让办公室白衬衫
  人员稳定出“未戴安全帽”，该任务 V3 的无安全帽阈值单独设为 0.0、
  违规时长 1s（只影响该演示任务，不改全局/生产）。
- 7 路优先：`is_priority` 扩为 14K/25K/28K/八所/博物馆/游客/乙烯南2/
  泉惠排水渠1/龙港；重启后 7 路均拿到帧。博物馆仍需单独重启一次才恢复，
  ISC 会话被挤掉后不会自动抢回，这是容量瓶颈。
- 多算法标签跨帧合成：每个算法保留最近 5s 的已确认目标 `active`，
  `detect()` 末尾合并去重，解决三个算法在不同帧确认时预览只看到一两条
  标签的问题。预览帧仍受 ISC 花屏/卡流影响。
- ISC 协议与生产对齐：生产 MediaUrl 是 `protocol=rtmp&transcode=1`；
  `start_isc_gateway` 改为优先使用频道地址里的 protocol，不再被容器
  `AIDETECT_ISC_PROTOCOL=rtsp` 强制 RTSP 优先。7 路复验 6 路有帧，
  泉惠排水渠1 仍出现 RTSP 2560 打开后无帧/看门狗重启。
- 36 路平衡分析：新增 ISC previewURL 缓存（同 camera/protocol/streamType
  10 分钟内复用），并取消 7 路 `is_priority`，所有通道同等启动。实测
  30 个 task 仍只有 **11 个 decoder opened**，同时 ISC
  `DESCRIBE failed: 500` 31 次；说明瓶颈是 ISC 侧并发预览会话配额
  （约 11），不是 DecodePool 36 路或 task 优先级。
- 再试等间隔启动：reconcile 每 1.2s 启一个 task，避免 previewURL 突发；
  仍只有 11 个 decoder、64 次 ISC 500，证明是**硬配额**而非启动突发。

### 迭代 22 — 2026-11-09 — 恢复反光衣、双算法并行复验

- 迭代 20 为避免办公室误报曾删掉 6488 的 `vest`；但用户明确要求
  “未戴安全帽”和“未穿反光衣”同时检测，因此在 V3 独立阈值修好后
  恢复 `vest`，保留双算法并行。
- 恢复后同一任务：
  - 09:44:49 `helmet_v3` 告警，图标签 `未戴安全帽 0.99`；
  - 09:45:16 `vest` 告警，图标签 `未穿反光衣 0.98`；
  - 两条告警图/视频均落库。
- 卡流 watchdog 再补一刀：只杀 gateway 时 `Decoder::read()` 仍可能阻塞在
  空 UDP socket；杀完 gateway 后向 `port_dec_` 注入 6 个垃圾 TS 包，
  强制 recv 返回，重连路径才真正执行。
- 五个通道复验：de1b5903/ba969225/a83f773d/f3abd140/a3d52529 都有
  `decoder opened`；`/task/get_area_frame` 连续帧 SHA256 均变化。
- 说明：泉惠排水渠1 OSD=2000、乙烯南路2 OSD=11-07，是设备自身时钟，
  不是 AI 冻结；凤凰咀博物馆 OSD 当前时间。
- 25c5ae5e（乙烯南路1）仍偶发 0 decoder，不在本次点名三路内。

### 迭代 21 — 2026-11-09 — 预览卡流看门狗、V3 未戴安全帽、标签回显

- 卡流根因：部分任务 `decoder opened` 后 `sail::Decoder::read()` 永久阻塞，
  没有新帧、也没有 `read` 错误，预览停在最后一帧；另一些任务一直
  “正在连接”但 gateway 已死/无首帧。
- 修复：Task 增加 **frame watchdog**：
  - 有帧任务 15s 无新帧 → 杀掉 gateway，让 `read()` 返回，走已有重连；
  - 无首帧任务 60s → 杀掉 gateway 重试；
  - gateway 启动时重置 `started_ms_`，避免刚起就被误杀；
  - 任务重启时重置 `ever_frame_/last_frame_ms_`。
- 实测 6 个通道 `decoder opened`：
  de1b5903（泉惠排水渠1）、ba969225（凤凰咀博物馆）、a83f773d（乙烯南路2）、
  f3abd140（龙港钢栈桥）、a3d52529（凤凰咀游客）全部有 decoder；
  通过 `/task/get_area_frame` 连续取两帧，5 个通道 SHA256 均不同，确认不是
  停在最后一帧。泉惠/乙烯南的 OSD 时间仍是设备自身错误时钟，不是 AI 冻结。
- V3 未戴安全帽：去掉“helmet 类也高就跳过”的规则，改为生产式独立阈值；
  办公室白衬衫人员 `no=0.809/1.0` 现在会告警，告警图已带
  “未戴安全帽 0.94”标签。
- 标签：`render_jpeg` 不再直接 `continue` 等 Pillow 工作线程，改为板端
  FreeType/预渲染牌直接画；Pillow 不再二次覆盖。之前红框无标签
  （救生衣/V3）由此修复。
- 验证：6488 最近告警图显示“未戴安全帽 0.94”，无“未穿反光衣”；六个通道
  实时帧均可取到且连续变化。

### 迭代 20 — 2026-11-09 — 办公室“未穿反光衣”误报清理

- 反馈图：实时预览“安全帽检测”任务在办公室画面出现 3 个“未穿反光衣”红框；
  合流通道 6 格里只有 2 格有画面，其余显示“正在连接监控视频流”。
- 办公室误报根因：`数智技术中心_test`（6488bb6c）任务同时挂了 `helmet_v3`
  和 `vest`。办公室人员本来就不穿反光衣，`vest` 分类器必然报警。
- 处理：删除该任务的 `vest` 算法，只保留 `helmet_v3`；重启任务。
  重启后日志只有 `helmet_v3`，没有再出现 `model=vest`；V3 的
  `no=0.809/helmet=1.000` 同时命中时按规则跳过，不产生红框/告警。
- 合流通道：黑格是槽位对应任务没有 decoder（ISC `500`/会话上限），
  不是前端渲染 bug；当前 30 任务 running，重点通道仍有 0 decoder 的
  25K/八所/龙港，需要 ISC 侧恢复。
- 验证：6488 最近日志 `helmet_v3` 正常、无 `vest`、无 `ALARM`；
  14K/25K 预览仍干净。

### 迭代 19 — 2026-11-08 — 行为模型/救生衣对齐、告警视频实测通过

- 行为模型最终修正：`behavior` 是 **YOLOv10 4 box + 5 class**（不是
  YOLOv5 objectness），生产 `minorId=4` 的父级是 `majorId=1` 人形框。
  已改为 people 框 + `postprocess_behavior`；参考视频现在 class0=0.539~1.0
  命中近景吸烟者，不再只框背景人员。生产没有独立 cigarette/hand/mouth
  bmodel，`feature_cigarette.db` 为空库，这一点已确认。
- V3 实测：206.25 日志出现
  `helmet_v3 crop=... no=0.000000 helmet=0.415283`、
  `no=0.000000 helmet=1.000000`，`model loaded: helmet_v3`；30 个任务
  已全部使用 `helmet_v3`。
- 救生衣对齐：生产 `minorId=152` 的 `BaseAlgItem` 同样是 `majorId=1`，
  `MinorBoatLifeJacket` 走 `MinorContainer::boxesCropPolicy`，即人形框
  裁剪；生产 BoatNoLifeJacket 告警样本是岸边人员，也支持这一点。
  当前“people 框外扩 10% → boat_life_jacket → class3”与可见生产逻辑一致；
  `boat.bmodel` 是独立的“船舶检测”算法，不是 minor 152 的父模型。
- 告警视频实测：用 `/debug/trigger_alarm` 在凤凰咀任务强制触发，
  日志 `alarm video transcoded hevc->h264`；DB `video_path` 已落库，
  文件 1920×1080 H.264 High，HTTP `200 video/mp4`。
- 验证：14K/25K 预览干净；V3 模型真实加载；ISC 仍有 25K/八所/龙港
  偶发 0 decoder。

### 迭代 18 — 2026-11-08 — V3 全量切换、行为 5 类、HEVC 告警视频转码

- V3 生产逻辑复核：
  - `BaseAlgItem` 中 `minorId=195` 的 `majorId=1`，即 V3 挂在
    `PeopleMethod` 人形框上，不是 head；生产 V3 裁剪是**人形框顶部 70%**。
  - 生产 `minor_helmet.bmodel` 输出 3 类：**class0=未戴安全帽、class1=安全帽、
    class2=人员**。用生产 NoHelmet 告警样本 `RelativeBox` 裁剪实测
    class0=0.833/0.879，class1≈0.003，和 `no_helmet_det_threshold=0.7` 一致。
  - 之前“黄帽被判未戴”的样本实际是黄色安全帽放在钢筋上、人未戴，不是误判。
  - 已把 30 个任务的 `helmet` 全部替换成 `helmet_v3`（算法配置 4 项），
    `Task/GetTaskDetail` 和 `/api/ai/TaskAlgoConfigDetail` 均返回 `helmet_v3`。
- 行为模型复核：`libalg_plugin_behavior.so` 是 **YOLOv10 5 类**（4 box +
  5 class，无 objectness），我们之前按 YOLOv5 的 `4 box + obj + 4 class`
  解析，类别整体错位；且用了 head 框而不是生产 majorId=1 的人形框。
  已改为 people 人形框 + `postprocess_behavior` 5 类解析，按生产
  `people_ciga_threshold`/`people_call_threshold`/`people_phone_threshold`
  分别做类阈值；吸烟 1s、打电话/玩手机 10s。
  本地参考视频现在能框住近景吸烟者（class0=0.539~1.0），不再只框背景人员。
  生产没有独立 cigarette/hand/mouth bmodel，`feature_cigarette.db` 无表；
  能提取到的只有这个 5 类 behavior 模型。
- 告警视频修复：凤凰咀历史告警 `video_path` 为空，日志
  `packet ring clip frames=...` 后 `dump file missing`，随后
  `alarm video h264 transcode failed ... vpu_EncInit`。
  已在 `finalize_video` 对 ring 文件重试 3s；`ensure_browser_mp4` 改为
  **软件 HEVC 解码 + h264_bm 编码**（`ffmpeg -c:v hevc -i ... -c:v h264_bm`）。
  在 2560×1440 HEVC 告警片段上实测转码 rc=0，输出 751KB。
- 救生衣：仍是“人形框裁剪 + class3”逻辑，已验证生产
  `未穿救生衣_2.mp4` 出 1 框；尚未接入生产 `BoatMethod` 的船框检测，
  与生产 `MinorBoatLifeJacket` 的 BoatMethod 父链路不完全一致。
- 验证：任务 30/30 running；14K/25K 预览无框；V3 模型/配置已生效；
  ISC 会话仍不稳定，25K/八所偶发 0 decoder。

### 迭代 17 — 2026-11-08 — 救生衣/抽烟裁剪逻辑与 V3 精度复核

- 反馈：14K/25K 预览仍有大量不属于告警目标的框，且红框无标签；告警事件里
  确认是 `船舶-救生衣检测`。抽烟打电话告警图也有乱画框。
- 救生衣逆向：生产 `libEdgeSystem.so` 的 `MinorBoatLifeJacket` 走
  `MinorContainer::boxesCropPolicy`，即**在人/船裁剪内**跑
  `boat_life_jacket.bmodel`，不是全帧。我们之前全帧推理，水面纹理被分成
  70+ 个“未穿救生衣”。
- 救生衣修复：`boat_life_jacket` 改为 `BoatLifeJacket` 裁剪模式，只吃
  `people` 人形框；人形框外扩 10% 后跑 256×256；取 class3 最大概率，
  且必须大于三个“救生衣”类的最大概率才上报。14K/25K/28K 和八所中/北
  已重新勾选该算法。
- 救生衣验证：`未穿救生衣_2.mp4` 本地测试输出 1 个框，标签“未穿救生衣”
  落在岸边人员上，日志 `boat_life_jacket no-lifejacket=1.0 lifejacket=0.004`；
  14K/25K 预览无任何框，`boat_life_jacket` 告警 0。
- 抽烟逆向：生产 `PeopleAttributeMethod` 用 head/people 框扩展后送
  behavior，类阈值来自 `people_ciga_threshold` 等。我们之前的裁剪只在
  小头时才扩展，近景吸烟者只截到头，模型反而把背景人员判成抽烟。
- 抽烟修复：head 框**始终**扩成 3×宽、2.5×高的人体上半身；阈值取
  `people_ciga_threshold`（0.5）；吸烟类保持 1s、打电话/玩手机 10s；
  多个候选人只保留 `score×sqrt(area)` 最大的一个，减少背景误报。
- V3 复核：修正了类别顺序——生产 `minor_helmet.bmodel` 实际
  class0=未戴安全帽、class1=安全帽、class2=人员（之前反了，导致戴黄帽
  的人被判“未戴”）；V3 改为 head 检测器供框，4K 也能出候选。
  但参考帧校准仍不合格：戴黄色安全帽的工人 class0=0.78~1.0，
  真正未戴安全帽的工人 class0=0.60（低于 0.7）；阈值无法把两者分开。
  结论：V3 **暂不全量替换**，继续保留 `helmet`；V3 留在算法配置里供
  单摄像头校准后再用。
- 验证：30/30 running；五个重点通道 `decoder opened` 各 1；
  14K/25K 截图无框；`boat_life_jacket` 告警 0；`ALARM` 0（最近 150s）。

### 迭代 16 — 2026-11-08 — 清理实时预览误检框

- 反馈：迭代 15 后 14K/25K 实时预览仍被红/蓝框铺满（水面/天空），每框带倒计时；
  三亚入口的告警图还有大量绿色框。
- 根因：`boat_life_jacket`（救生衣）和 `people_gather`（人员聚集）在无 ROI 的
  河道场景大量误检，单帧 70~90 个目标；预览/告警渲染又把**所有检测**都画出来，
  非目标类画成绿框，目标类画成红/蓝框并各自倒计时。
- 修复：
  - 从 14K/25K/28K 任务移除 `boat_life_jacket` 与 `people_gather`，从八所中/北
    移除 `boat_life_jacket`（等 ROI 配置后再启用）；保留 `helmet`。
  - `render_jpeg` / `render_preview_fast` / `render_tile_fast` 只画
    `target || pending || confirmed` 的检测，非目标类不再出现绿框。
  - 清理上述任务今天由误检产生的告警行与文件。
- 验证：14K、25K 实时预览截图无任何检测框，只剩干净的河道画面；`/task/list`
  30 running；五个重点通道 `decoder opened` 各 1；`docker logs --since 120s`
  的 ` ALARM ` 计数为 0。

### 迭代 15 — 2026-11-08 — 告警媒体、五通道取流、V3 与生产参数配置适配

- 目标：修 206.25 告警预览图片/视频加载失败；修五个生产有画面而 .25 无画面的通道；
  用生产 V3 模型 + 参考视频优化安全帽检测；把生产每种算法独有的参数配置同步到
  .25 的算法配置/任务编辑页；全程不修改生产盒子。
- 告警媒体（根因与修复）：`/data/...` 被 nginx SPA fallback 返回 `index.html`
  （HTTP 200 text/html），所以所有告警图片/视频“加载失败”。dotnet API 已把
  `/data/CT/project/ai/inference/save` 挂到 `wwwroot`，正确 URL 是
  `/aibox/<save相对路径>`。前端新增
  `web/src/views/bi/alarm-preview/media.ts`，把
  `/data/CT/project/ai/inference/save/` 映射到 `VITE_BASE_API`，列表/详情共用。
  告警详情里的 HEVC 视频浏览器不能播，新增 `ensure_browser_mp4()`：告警 MP4 写完
  后扫 `hvcC/hev1/hvc1`，命中则用板载 `h264_bm -is_dma_buffer 0` 重编码为 H.264。
  验证：`/aibox/...jpg` HEAD 200 image/jpeg；详情视频 206 video/mp4；
  新 HEVC 告警 `ffprobe` 输出 `codec_name=h264, profile=High, 704x576`。
- 五通道取流（根因与修复）：网关 ffmpeg 由 `std::system` 启动，继承 AI 进程的
  UDP socket；后启动的 ffmpeg 一直占着前一个任务的 decoder 端口，decoder 报
  `bind failed: Address already in use`。改为 `fork` + 子进程
  `setsid`、关闭 fd 3..1023、`execvp`；UDP 端口改为进程内唯一分配；启动时
  `pkill -f 'ffmpeg .*udp://127.0.0.1:22'` 清理残留网关；ISC 解析改为
  RTSP/RTMP × streamType 0/1 候选回退；reconcile 优先启动五个重点通道。
  验证：30/30 running；`decoder opened` 共 11 路，其中
  14K 1280×720、八所预制区 3200×1800、凤凰咀游客中心 1920×1080、
  乙烯南路2 2560×1440、龙港钢栈桥 1280×720 全部打开；
  Web 实时预览逐通道截图/取流均拿到 JPEG（1280×720/1920×1080 等）。
- V3 安全帽：不再对 crop 输出二次 sigmoid；按生产 `helmet_det_threshold`/
  `no_helmet_det_threshold` 双阈值，先看 class0（有帽）抑制、再看 class1
  （无帽），crop 取 person 上部 35%；`helmet_v3_keep_no_sec` 控制持续时长，
  `helmet_v3_repeat_sec=0` 表示同一目标只报一次。参考视频
  `.testdata/helmetv3.mp4` 实测 `helmet_v3 no-helmet score=0.989/1.000`，
  只生成 2 张告警图（不再每帧重复）。
- 算法参数：从生产 `alg_ability_fetch`/`UserData`/`table_threshold` 提取并写入
  `tb_algo_config`：helmet_v3 4 项、helmet 6 项、vest 7 项、smoking_call 14 项、
  people_gather 4 项、head_count 4 项、crowd_head 5 项、boat_life_jacket 6 项；
  数值/开关/下拉类型与 min/max/step/options 存在 `remark` JSON，前端任务编辑页
  解析并渲染（安全帽 V3 4 项、抽烟 3 个 switch 等已实测）。任务
  `tb_task_algo.value_config` 改为 PascalCase，修复 dotnet 反序列化为 null 导致
  AI 拉不到参数的问题（62 条任务算法配置已合并）。
- 验证命令/结果：
  - `docker logs aidetect | grep -c 'decoder opened'` → 11；五个 ID 各 1。
  - `node .work/browser/our_preview_tasks5.js` → 五个 blob 尺寸
    1280×720、1920×1080、1920×1080、1920×1080、1280×720。
  - `/aibox/api/Alarm/QueryAlarmPage` → total 834；首图 HEAD 200 image/jpeg。
  - 新 H.264 告警：`ffprobe` `codec_name=h264`、`profile=High`、704×576。
  - 任务编辑页：V3 显示“违规持续时长/安全帽阈值/无安全帽阈值/最小上报间隔”；
    抽烟页 3 个 switch、1 个 select；人群聚集显示“上报方式”。
- 生产：全程只读（SSH 读 DB/日志/媒体、Web 视觉），未改任何文件/配置。
- 遗留/下轮：
  - .25 同时跑 30 任务时 ISC 仍只稳定约 11 路；五个重点通道已优先保证，
    其余通道受 ISC 会话/项目部网络限制。
  - 历史告警里的 HEVC 视频未批量转码；只对新产生的告警视频转 H.264。
  - V3 的 `sensitivity_helmet_v3` 生产有该字符串但 ability schema 未暴露，
    当前未作为任务参数展示。

### 迭代 14 — 2026-11-08 — 停止任务 500 的 decoder 阻塞修复

- 复现：`PATCH /api/Task/UpdateTaskStatus/.../2` 对 14K、入口2 返回 HTTP 200
  但 body `code=500`；直接调用 AI `/task/stop` 会卡住超过 15s。
- 根因：`TaskManager::stop` 同步 `task->join()`，而 decoder 对 UDP/RTSP 的
  blocking read 在 gateway 被杀后仍不返回。
- 修复：`Task::stop()` 先 kill gateway；`TaskManager::stop` 不再同步 join，
  改为 detached 线程 `task->join()`，立即释放 slot/返回 HTTP；Task shared_ptr
  由清理线程持有。
- 验证：14K、入口2 stop 均 `{"code":200,...}`；AI 30→29→30。
- 预览卡死/串框：停止时 `Aggregator::clear(group,slot)` 清掉旧槽位 JPEG，避免
  槽位复用后仍显示上一路相机/红绿蓝框。
- 同步参考素材目录 `reference/video/未戴安全帽`、`未穿反光衣` 用于 V3/多目标后续验证。

**验证**：`PATCH .../2` body code=200；AI running 29→30。### 迭代 13 — 2026-11-08 — 任务状态恢复、告警媒体 URL、生产参数/V3

- 任务按钮/预览混乱：`.25` AI 进程重启后只保留 1 个任务，DB 仍 29 个 running；
  新增 `TaskManager::reconcile_from_backend()`，启动 2s 后按 DB `status=1` 自动补启
  （实测 `task reconcile: started=29 failed=0`），AI 恢复 29~30 running。
- AI `start/stop` 改幂等：已存在返回 ok、不存在 stop 也返回 ok，避免 dotnet 把
  重复操作变成 500。
- 告警图片/视频加载失败：API 返回绝对 `/data/...`，前端又多拼 `/aibox/`，导致
  `/aibox//data/...` 404；Index.vue/TableModal 改为 `/data/` 直接使用，实测
  `http://10.10.206.25/data/...jpg` 200。
- 参数配置：从生产 `table_threshold`/任务 UserData 读取并写入 `tb_algo_config`：
  未戴安全帽 0.8、安全帽检出 0.5、V3 重复/灵敏度、反光衣 0.9、抽烟/打电话/玩手机
  0.4、人员基础 0.8、拥挤 0.3、人形最小 20/20/屏占比 0.3；解析器映射到
  `attr_thresh`/`conf`。
- V3：从生产 `libalg_plugin_minor_helmet.so` 提取 `minor_helmet.bmodel`，元数据
  `helmet_v3_v10`、256×256、1344×7（4 box+3 class）、ModelAttr offset40=15；
  新增 `helmet_v3` 模式（YOLOv10 后处理，alpha=1，target class1）。
  当前模型在全图上仍有多框误检，作为实验模式，未替换现有 helmet 任务。
- `.25` 最新二进制/模型/DB/frontend dist 已部署；任务按钮 PATCH 200，AI 29 running。

**验证**：`task reconcile: started=29 failed=0`；`/data/...jpg` 200；`helmet_v3` 模型
可加载；30 任务 DB 与 AI 对齐。### 迭代 12 — 2026-11-07 — .25 ISC 协议、开始/停止遮罩、每目标状态、救生衣替换

- `.25` 容器 `AIDETECT_ISC_PROTOCOL` 实际为 `rtsp`，导致 ISC 全部 `missing data.url`；
  切回 `rtmp` 后 30/30 running，恢复 6~8 路 decoder（RTSP 554 连接）。
- 任务管理开始/停止无响应：DOM 中存在 `SecretModal` 的空 `.n-modal` 遮罩（外部
  warning 图片加载失败、不可见），拦截所有点击。已从 `App.vue` 移除 SecretModal，
  并给 DeleteModal/PathSearch/DialogModal 加 `display-directive="if"`；浏览器注入
  JWT 实测点击“停止”发出 `PATCH /api/Task/UpdateTaskStatus/.../2`，DB status=2。
- 告警状态改为每目标独立：`ModelRuntime::TargetState` 向量，IoU/中心距匹配；
  新目标从第一次 seen 起独立 3s 蓝框倒计时，已确认目标红框常驻，目标消失 1s
  清除自身状态，不影响其它目标；蓝框/红框/倒计时按每个 Detection 输出。
- 5 个 `lifejacket_our` 任务（淮河 14K/25K/28K、八所中/北）全部替换为
  `boat_life_jacket`；DB 校验 lifejacket_our=0、boat_life_jacket=5。
- crowd 逆向：`CrowdMethod::process_people_head` 对 96×160×2 的 class logits
  做 softmax（2 类），第二类 > 阈值即人头候选；output1 为 offsets。已实现
  `CrowdHead` 后处理/`crowd_head` 模式（阈值 0.5），本地 H264 视频
  `model=crowd_head detections=1` 验证跑通。
- `.25` 最新二进制/DB/前端 dist 已部署，30/30 running、0 error。

**验证**：`PATCH .../2` 返回 200；DB `status=2`；`.25` `/task/list` 30/30；
`boat_life_jacket` 关联 5；`crowd_head detections=1`。### 迭代 11 — 2026-11-06 — 生产源码搜索、boat ROI、crowd 决策

- 在生产 `/data /edge /opt /usr/local /home /root /srv /Code` 搜索
  `board_algo_sdk.cpp`、`CrowdMethod*`、`CowCntMethod*`、`HeatMap*` 及头文件，均未找到；
  离线 `libEdgeSystem.so` 只有符号/DWARF。
- 按用户决定：找不到源码就不接 crowd 密度后处理，人员聚集继续用 people 计数；
  `crowd_20250424` 权重保留，密度解码留作后续。
- boat 救生衣接入 YOLOv8 解码；无 ROI 71 框，ROI 放 `model.taskArea`
  （`.50-.65/.45-.65`）后降到 **2 框**；该片段未连续 3s，暂无干净告警图。
- 生产 gdb 临时 attach 只读确认 `VERSION_V8`；HeatMap 断点导致一次 SIGABRT/自动重启，
  已恢复 80/10002/1935，临时 gdb 已删除，后续只离线分析。
- `.25` 30/30 running、0 error；6~8/30 出图属项目部网络问题。

**验证**：`docker` / `/task/list` 30 running；生产 1935 连接 23；boat 日志
`detections=2`（ROI 后）。### 迭代 10 — 2026-11-06 — 任务参数精简、蓝框倒计时状态机

- 前端任务编辑页移除 5 个红框字段（间隔帧数/触发帧数/上报间隔/告警视频时长/触发区间）；
  只保留算法配置。全局“告警上报间隔（分钟）”“告警视频时长（秒）”移到参数配置页，
  写入 `tb_param_config`：`AlarmReportIntervalMinutes=3`、
  `AlarmVideoDurationSeconds=10`；任务保存时读取。
- 检测内部改状态机：目标达到 exceed_num 后 3s 蓝框倒计时；确认后红框常驻，
  目标消失 1s 才重置；上报按全局分钟间隔。移除了 detect_threshold/section 的
  逐帧窗口逻辑。
- 前端已重新 `pnpm build` 部署；实测任务编辑页不再出现 5 个字段，参数配置页出现
  两个全局参数；点击“更新” `PUT /api/Task/UpdateTask 200`，DB 保存
  `frame_interval=1, detect_threshold=30, detect_section=30, video_duration=10,
  cooldown_time=3`；30/30 running。
- 蓝框状态机在本机 NoVest 视频实测到蓝色框（6.9s/8.4s），红框常驻因目标
  检测断续未截到；倒计时数字标签还需要补。
- 生产 gdb：临时 /tmp gdb 只读 attach 确认 `VERSION_V8`，但 HeatMap 断点导致 app
  一次 SIGABRT/自动重启；已恢复 80/10002/1935，临时 gdb 已删除，后续只静态反汇编。
- 船舶救生衣：已提取 `boat_life_jacket.bmodel`；通过生产 gdb DWARF 确认
  `ModelAttr offset40=7` = `VERSION_V8`，按 YOLOv8 anchor-free 解码（4 box logits +
  6 class，grid 32/16/8，class3=未穿救生衣）已接入；生产视频可触发，无 ROI 时 71 个框；把 ROI 放到 model.taskArea 后
  降到 2 框（任务级 taskArea 不生效）。证据 `docs/assets/alg_boat_alarm.jpg`。
- 新增/更新：`docs/ALGORITHM_PLUGINS.md` 第 9 节、
  `docs/PRODUCTION_ALARM_LOGIC.md` 状态机说明。
- 206.25 覆盖部署：镜像/models/data.db/dist 已同步，.25 容器 30/30 running、
  6~8/30 路 decoder（用户确认生产同样只有 6~8 路有画面，属项目部网络问题）；.68 aidetect 已停；代理代码已复制并重启到
  `/data/CT/project/ai/aibox-proxy-68`；.25 还热更新了最新二进制
  （base-only 隐藏 + 蓝框倒计时）。详见 `docs/DEPLOY_25.md`。
### 迭代 9 — 2026-11-06 — 前端算法配置、任务迁移、蓝框告警与网络报告

- 前端源码：确认 `gh-aibox-dev/web` 就是 AI 盒子前端（`src/views/bi/task-management`、
  `services/api/task.ts`），部署 dist 在 `/data/transtation/nginx/project/aibox/dist`；
  任务停止按钮根因是 `n-data-table :loading` 覆盖层拦截点击；已改为
  `:loading="loading && taskData.length === 0"` 并重新构建部署；修复后停止/启动
  按钮可点击，`PATCH /aibox/api/Task/UpdateTaskStatus/{id}/1` 返回 200。
- 算法配置：在 dotnet `data.db` 的 `tb_algo_mode`/`tb_algo_config` 增加五种生产算法
  （人数监控（人头）、人员聚集、安全帽检测、反光衣检测、抽烟打电话检测）；旧六种
  改名加 `_our`，前端算法配置界面已验证显示、可选、参数含告警阈值。
- 任务迁移：29 个工地任务由 safetyhelmet/reflectivejacket/cigarette/person 迁到
  helmet/vest/smoking_call/people_gather；6488“数智技术中心-办公室”保留旧
  `safetyhelmet_our`/`reflectivejacket_our`，避免办公室场景误报。
- 标注/告警逻辑：`Detection.pending` + `update_alarm()` 返回触发状态；未确认目标
  画蓝框不画标签，确认后红框+标签；检测间隔 200ms→100ms，减少框滞后。
- 新增文档：`docs/ALGORITHM_VALIDATION.md`（五算法生产告警样本验证）、
  `docs/NETWORK_POLICY_68_25_46.md`（三机网络策略差异）、
  `docs/PRODUCTION_ALARM_LOGIC.md`（蓝→红逻辑）、`docs/PRODUCTION_PARITY.md`
  （与生产机制对齐度）。
- 验证：30/30 running；模型统计 helmet 30、vest 20、people 30、smoking_call 3、
  head 3、people_gather 3；前端截图确认新算法勾选；生产未改。
  - 批量回归：10 条生产 NoHelmet/NoVest 原图；安全帽顶部 70% + 整人框回退后 5/5
    ≥0.8，反光衣 30% 裁剪 4/5 ≥0.9，详见 ALGORITHM_VALIDATION；
  - 蓝框视觉：NoVest 视频 3.8s 截到未确认蓝框（`docs/assets/alg_blue_pending.jpg`）；
    7.9s 截到红框停在旧位置（`docs/assets/alg_stale_red.jpg`），确认为预览用过期
    检测结果；已加 300ms 新鲜度丢弃 + vx/vy 速度外推（常规 800ms，告警保存
    800ms），旧位置框不再长时间停留；5s 外推实测会过冲，已回退为 800ms；新增
    dedup_dets 同标签 IoU>0.5 去重，避免同目标多框/多标签。
- 预览实测：迁移后 15 分钟内仅 3 个任务 `decoder opened`，5 分钟内 77 条
  `gateway no video stream`；`.25` 到 ISC 554 有 14 条上游连接，但 .68 仍大量
  拿不到流；生产 207.46 为 25 路直连 1935。
- 遗留：`crowd` 密度输出未解码；前端 `web/` 已用 `pnpm install + pnpm build` 重新构建并部署到
  `/data/transtation/nginx/project/aibox/dist`（旧版备份 `dist.bak_20261106_alg`）；
  `.68` 仍依赖 `.25` 代理，ISC 预览路数受代理/会话限制。
### 迭代 8 — 2026-11-06 — 算法插件机制逆向、五种算法模型提取与 YOLOv5 集成

- 目标：逆向生产算法插件机制并评估；逆向人员聚集/人头/安全帽/反光衣/抽烟打电话
  五种算法的模型与调用；集成插件化机制；参考生产调整任务配置。
- 逆向（只读，生产未改）：
  - 插件 ABI：`get_plugin()` 返回嵌入 bmodel、`get_plugin_size()`、`get_desc()`（中文|英文）、
    `get_params()`（ModelAttr）、`get_extra()`（ModelParams：anchors/classes/scores）、
    `get_extern()`（normalize/toTensor/transpose JSON）、`library_unload()`；
    插件自包含，80+ 个 `libalg_plugin_*.so`。
  - 五种算法：head(`head_v10_20251031` 480×832→[8190,5])、crowd(`crowd_20250424`
    384×640→2×[15360,2])、helmet(`hel4cls20250317_20250922` 224×224→4 头[2,3,3,2])、
    behavior(`scv10_102_best` 256×256→[1344,9])、suit ReID 256×128→512。
    desc：头部检测、拥挤度识别、安全帽反光衣长短袖、抽烟打电话玩手机、工服识别。
  - 任务映射：minorId 4=抽烟打电话、5=反光衣、195=安全帽V3、224=人员聚集；
    阈值来自 `table_threshold`：未戴安全帽 0.8、未穿反光背心 0.9、未穿长袖 0.65、
    打电话/抽烟 0.4。
  - 输出格式实测：YOLOv5 `[x1,y1,x2,y2,obj,class_logits...]`，坐标为输入图绝对像素；
    head 在生产 NoHelmet 视频首帧给出 obj=0.83 的头部框。
- 改动：
  - `src/model.hpp`：新增 `ModelType::YoloV5`、`input_w/input_h/class_logits`；
    新增 head/people/behavior 三个生产模型项，指向 `models/BM1684X/plugins/*.bmodel`。
  - `src/task.hpp`：`detect()` 按每个模型自己的输入尺寸做 letterbox；新增
    `postprocess_yolov5()`（xyxy+obj+class logits，sigmoid 类别，NMS，坐标回映射）；
    本地文件网关加 `-re`，否则探针读不到。
  - `tools/model_probe.cpp`：独立模型探针（输入/输出 shape、YOLOv5 解码、分类 softmax），
    用于逐模型验证。
  - `docs/ALGORITHM_PLUGINS.md`：插件 ABI、五模型、阈值、任务映射、优劣评估、待办。
- 验证：
  - `bmrt_test` 逐个加载提取出的 head/people/behavior/helmet/crowd/suit bmodel 成功；
  - 生产 NoHelmet 告警视频跑 head：`model loaded input=1,3,480,832`、
    `detections=2`、告警图两个 Head 框位置正确（`docs/assets/alg_head_alarm.jpg`）；
  - helmet：生产 NoHelmet 视频 `count=1`，告警图正确框出未戴安全帽人员
    （`docs/assets/alg_helmet_alarm.jpg`）；
  - vest：生产 NoVest 视频 `count=1`，告警图正确框出未穿反光衣人员
    （`docs/assets/alg_vest_alarm.jpg`）；
  - people_gather：NoHelmet 视频 `count=2`，按人形检测计数触发；
  - head_count：NoHelmet 视频 `count=2`，按人头数触发；
  - behavior：修正为 0..255 输入、过滤超大误检、头肩扩展（宽 3×/高 2.5×）；
    生产 Smoking 视频 `count=1`，告警标签“抽烟/打电话”正确；
  - 插件机制评估：生产自描述插件优于原硬编码，需吸收“插件自描述 + 注册表”，
    但不必照搬 80 个插件的体量。
  - 插件启动加载器：`ensure_plugin_models()` dlopen `libalg_plugin_*.so`，用
    `get_plugin/get_plugin_size` 提取嵌入 bmodel；删除 head.bmodel 后启动日志
    `plugin model extracted: head 6358120`，文件自动重建；
  - 五算法全部告警验证：head 2 框、helmet 未戴安全帽、vest 未穿反光衣、
    people_gather count=2、smoking_call count=1（`docs/assets/alg_smoking_alarm.jpg`）；
  - 新增 `GET /algorithm/list`，返回 head_count/people_gather/helmet/vest/smoking_call
    及参数定义；容器实测返回 5 条；30/30 running。
  - 新镜像已构建并部署，30/30 任务 running；测试后已恢复，占用约 `cpu=32 mem=15`。
- 遗留：
  - crowd 密度输出解码尚未接入，人员聚集暂用人形计数实现；
  - 前端任务配置页源码不在本仓库（web 是通用模板）；后端已新增
    `GET /algorithm/list` 返回五种算法的参数定义，前端可直接按该结构渲染。
  - 容器测试后已恢复到 30/30 running。
- 下轮：完成 helmet/vest + behavior + crowd 接入与生产视频回归；补前端参数/接口。
### 迭代 7 — 2026-11-05 — 告警视频对齐、ISC 协议逆向、单连接重构

- 目标：逆向生产告警视频/ISC 方案；修复告警图片与视频时间段对不上；解释 multi 组隔离
  问题并评估与生产的一致性。
- 逆向（只读）：
  - 生产告警：`AlarmRecorder` + `libdump4`（`FrameBuffering`/`dump_task`/
    `Mp4V2Writer`），配置 `VideoRecordSec=10`、回溯比例默认 0.5（前 5s/后 5s）、
    `VideoRecordLimitMB=20`；`AlarmRecorder::isSameRectAlarm/lastAlarmTime`。
    生产告警实测：图片 OSD 11:55:49，视频 11:55:43–11:55:54（图片在中间）。
  - 生产 ISC：DB `MediaUrl` 为
    `isc://...?protocol=rtmp&transcode=1&videotype=h264&https=1`；代码按
    `"protocol":"%s","streamType":%d` 请求 Artemis；生产到 `10.10.69.250:1935`
    有大量 RTMP 连接，无相机 554 直连。
- 复现旧问题：旧 ring 实现（20261105_185715）图片 OSD 18:57:24，视频 18:57:10–20，
  **视频比图片早结束 4s**；根因是按 mtime 取最新分片 + `-reset_timestamps` + 分片落盘
  滞后，没有按告警帧 PTS 取窗；异步 `dump()` 还被立即 finalize 导致丢文件。
- 改动：
  - `src/task.hpp`：单模式新增 **单媒体源网关**：每任务一个 ffmpeg 只拉一条上游
    RTSP/ISC，`-c copy` 复制成两路本地 MPEG-TS/UDP；`sail::Decoder` 读一路、
    `AlarmRingRecorder` 读另一路。这样只占用相机/ISC 的一个会话，且解码帧与包环
    共用同一 PTS，没有双连接时钟偏移；断流重连重新 resolve/启动网关并重启包环。
  - `src/task.hpp`：告警包环取触发前后 5s；`save_alarm` 在渲染图片前记录触发时刻；
    `AIDETECT_ALARM_BIAS_MS` 默认 0（网关下无需补偿）；写完后直接 `rename` 成 MP4，
    不再用 ffmpeg `-c copy` 二次封装（会丢帧）。
  - 尝试过 `sail::Decoder::dump(5,5)`：时间对齐，但在 30 路 + 1440p 下触发
    `free(): invalid pointer`（libavutil `av_buffer_unref`）导致容器重启，已放弃。
  - `src/isc.hpp`：解析并转发 `protocol/transcode/videotype/https`，默认按 URL 的
    protocol；`AIDETECT_ISC_PROTOCOL`/`AIDETECT_ISC_RTMP_PROXY`/
    `AIDETECT_ISC_ALLOW_DIRECT_RTMP` 控制 RTMP/RTSP 与转发。
  - `src/alarm_recorder.hpp`（新增）：按 PTS/wall-clock 的时间戳编码包环，预 5s，
    告警后重封装 MP4，不转码。
  - `docs/ALARM_VIDEO.md`、`docs/ISC_STREAM.md`：逆向证据、旧/新对比、网络结论。
- 验证：
  - 告警对齐（6488，2560×1440@25，容器 30 任务）：图片 OSD **19:59:43**，视频
    9.96s/250 帧；第 5 秒帧 OSD **19:59:42**，画面中白衬衫人员位置与告警图一致，
    即图片位于视频正中（±1s）。对比旧实现：图片 18:57:24，视频 18:57:10–20。
  - dump 方案对照：图片 OSD 19:12:22 落在视频 19:12:17–27，但 30 路下崩溃，不采用。
  - 网关预览：6488 单通道 1920×1080/**9.88fps**，79/79 不同帧、重复帧 0。
  - ISC：`t_isc2`（camera 1aae，1280×720）单通道 **9.88fps**、79/79 不同帧、
    重复帧 0；25K（23595aa2）Artemis 解析成功但 RTSP 网关 500（ISC/相机侧）。
  - 30 任务部署：`AIDETECT_DECODE_MODE=single`、`AIDETECT_ALARM_RING=1`、
    `AIDETECT_NO_DUMP=1`、`AIDETECT_REC_RING_MB=16`、
    `AIDETECT_ALARM_BIAS_MS=0`、`AIDETECT_ISC_PROTOCOL=rtsp`；30/30 running，
    6488 网关 1 条上游 + 2 路本地 UDP。
  - 30 路最终部署：**7 路 decoder opened = 6 路 ISC + 1 路直连 RTSP（6488）**；
    ISC 1aae 1280×720/**9.83fps**，6488 1920×1080/**10fps**；其余 23 路为 ISC 相机
    离线/`500`/`missing data.url`。容器无重启。
  - 第二轮告警复验（20:28）：图片 OSD 20:28:53，视频第 5 秒帧 20:28:51，场景一致；
    9.96s/250 帧/2560×1440@25。
  - ISC 告警复验（21:20，fefe86ed）：图片 OSD 21:20:12，视频第 5 秒帧 21:20:12，
    1280×720/249 帧/9.946s，图片居中。
  - 网络：206.68 → 10.10.69.250 的 **83/443/554/1935 直接连接仍 refused**；
    206.25 原有 10443/10444，2026-11-05 21:01 已新增 **10445 → 1935**，.68 可连；
    HLS(83) 仍不可达；生产 207.46 → 1935 大量 ESTAB。
  - 隔离 RTSP 测试：HEVC 3200×1800 相机 02109e 可 `decoder opened`，预览
    1920×1080/4fps；单路 1aae 9.67fps。
  - RTMP：单路经 .25:10445 读到 h264/1280×720/25fps，预览 8.5fps；但 30 路同时
    RTMP 只有 1 路 ISC 出图（ISC RTMP 会话/转码容量），因此最终部署用 **RTSP 为主**。
  - 网关探测从 2×2.5s 放宽到 **3×4s**，失败改指数退避；高分辨率/重编码 ISC 不再被
    误判为无流（这是 6 路 ISC 恢复的关键）。
- 遗留：
  - 206.68 到 ISC 的网络 ACL 仍需运维放行 443/554/1935，或在 .25 增加 1935 转发；
    否则无法切生产同款 RTMP，也无法证明 30 路出图率与生产一致。
  - multi 模式的组隔离仍未修复（KI-020）；multi 未走网关，告警仍走包环/worker 回退。
  - 告警去重（同框 isSameRectAlarm）与 `VideoRecordLimitMB` 尚未实现。
  - 冷启动前 5 秒内没有预录（生产同样需要预热，KI-024）。
  - 包环从非关键帧开始时个别播放器首帧可能花屏；建议后续强制首 GOP IDR。
- 下轮建议：网络放行后切 RTMP 复测；实现 multi 的失败通道隔离；补告警同框去重。
### 迭代 6 — 2026-11-05 — 预览真 10fps/1080p 上限、按需编码、生产方案逆向

- 目标：按 2026-11-05 需求重构实时预览：告警视频保持源帧率/分辨率；单通道与 3×3 合流
  输出**真内容 10fps**；源 >1080p 缩到 1080p，≤1080p 不变；源 >10fps 抽帧，≤10fps 不变；
  同时用 rea/只读逆向生产盒子 `10.10.207.46` 的技术方案。
- 逆向（只读，未改生产任何文件/配置）：
  - 生产 `./app` 单进程 1043 线程、RSS 1.4 GB，输入是 `10.10.69.250:1935` 的 RTMP，
    监听 554/1935/58000/10002/10010/10011/9090；
  - `libEdgeSystem.so` 字符串/RTTI：`JpegEncoderInstance`、`MJpegInstance`、
    `MergeInstance::markJpegVideoOutput`、`DecodeInstance::requireScaled/notifyScaled/
    revokeScaled`、`realtime_scale.width/height`、`Jpeg Stream Session`、
    `QualityOfPreview`、"web page plays videos via JPEG stream"；
  - `libboard_sdk_bm.so`（带 DWARF）：`bm_decoder::set_scaled_size`、
    `base_frame_resize`、`create_jpeg_encode(int,int,int,int)`、`bm_jpeg_encoder::process`；
  - 还原方案：每路只解一次码，预览按观看者请求缩放（`requireScaled`），每任务独立硬件
    JPEG 编码实例，`MergeInstance` 做 3×3 合流 JPEG 输出。
- 改动：
  - `src/server.hpp`：`StreamHub` 增加 `note_subscribe/note_unsubscribe/wanted`；
    `WsSession` 订阅切换/断开时更新需求计数；`Aggregator` 改为**有订阅者才拼图**、
    硬件 `bmcv.imdecode + image_copy_to + imencode`、按内容更新发送（≤10fps，无重复帧）、
    空槽 `no_task.jpg`；`TaskManager` 注入单通道/合流/需求回调。
  - `src/task.hpp`：删除第二套 ffmpeg 预览管线；新增 `preview_target`（1920×1080
    只缩不放）、`preview_due`（令牌桶真 10fps）、`maybe_preview`（单通道/合流/1fps
    area 三种按需路径）、`render_preview_fast`（VPP 缩放 + bmcv 画框 + 中文标签
    plate + JPU JPEG）、`render_tile_fast`（640×360 合流瓦片）；告警视频改为**单/多
    解码模式都优先环形录制 `-c copy`**，失败才回退 dump/worker；源打开失败加指数退避
    （1.5s→3s→…→30s），避免大量失败 ISC 通道持续抢占 VPU、拖慢正常通道解码。
  - 稳定性/性能配套：检测统一走 infer 线程（single 模式不再 inline detect，避免 30 路时
    TPU 争用阻塞解码）；`/task/get_area_frame` 改为请求触发的 full-size 渲染（2s TTL +
    force），平时不再每秒插一次 1080p 渲染；`Aggregator` 增加瓦片解码缓存（状态瓦片不变
    时只做设备拷贝）；源打开失败指数退避（1.5s→30s→2min）。  - `docs/PREVIEW_PIPELINE.md`：逆向证据、方案对比、代码落点、验证。
  - 新增验证工具（工作区 `.work`，不入仓库）：`measure_ws.mjs`（按 JPEG SHA1 统计
    真实内容帧率/重复帧/分辨率）、`tasks_ctl.mjs`、UDP 实时源回放。
- 验证：
  - 构建：`cmake --build build/aidetect -j8` → `BUILD_OK`（2026-11-05 16:23，1.7 MB）。
  - 单通道 2560×1440@25（真实告警视频/6488 摄像机）→ **1920×1080，10.0/9.9fps，
    100/100、99/99 不同帧，重复帧 0**。
  - 单通道 1920×1080@25 → 1920×1080，10.0fps，100/100 不同帧。
  - UDP 实时 11fps / 704×480 → 704×480，10.0fps，100/100；UDP 实时 9fps / 704×576
    → 704×576，9.0fps，90/90（不补帧/不抽帧）。
  - 3×3 合流（3 路活动）→ 1920×1080，9.8fps，98/98 不同帧，重复帧 0。
  - 容器 `aidetect:dev`（single 解码，30 个后端任务，最终镜像）：6488 直连摄像机
    2560×1440 → 1920×1080 / **9.88fps / 79/79 不同帧**；6488 所在 `all_3` 合流
    1920×1080 / **9.75fps / 78/78 不同帧**；ISC 可达时 704×576、1280×720 单通道
    9.88fps；均无重复帧。`/get_occupancy` `cpu=8~11 mem=12 tpu=12~34`。
  - 告警视频：环形分片 `h264 2560×1440 25/1`；`-c copy` 10s 告警片段
    `2560×1440, 24.92fps, 10.03s`，与源一致。
  - 视觉：`docs/assets/preview_single_2560x1440_to_1080p.jpg`（1920×1080 无放大）、
    `preview_single_704x480_label.jpg`（704×480 + 红框 + "未穿救生衣"中文标签）、
    `preview_single_1080p_boxes.jpg`（5 个检测框）、`preview_merge_1920x1080.jpg`；
    `ui_preview_20261105.png` 为 Web 端实时预览页实测（通道1 九宫格：真实通道 +
    状态图 + "任务未配置"），前端无需改动。
  - 生产只读证明：`docs/assets/prod_nochange.txt`（`edge_global.yaml` mtime 仍
    `2025-01-01`，`app`/`libEdgeSystem.so` mtime 仍 `2025-12-15`，关键 md5）。
- 遗留：
  - 30 路部署中只有 6 路源可达（其余 ISC `missing data.url`/`500`，KI-017），
    合流内容帧率受可用源数量限制；多路 ISC 恢复后应复测 4 组合流。
  - `multi` 解码在大量源失败时会把组内解码线程拖死（本次改用 single 部署），
    需要后续做"失败通道隔离/组重建"。
  - 生产 Web 登录凭据不可用，未做生产 UI 端到端采样；逆向证据来自二进制/符号/配置文本。
  - 预览 JPEG 质量目前是 SAIL 默认，1080p 单通道约 4.3 MB/s；后续可加 `QualityOfPreview`
    等价的质量档位。
- 下轮建议：修复 multi 组失败隔离；加预览质量/带宽档位；用恢复的 ISC 通道复测 4 组合流。

### 迭代 5 — 2026-11-02 — 五模型、ISC、告警视频、多实例/36 路、硬件合流、Compose

- 目标：完成第二步（4）（5）剩余六项：Damo 安全帽/救生衣/抽烟/人员、告警 5+5 视频、ISC、模型多实例、36 路压测、硬件加速合流、Compose。
- 改动：
  - `src/model.hpp`：`ModelSpec` 注册表（5 类模型 + 反光衣天空）、`ModelInstance` 多输出、`ModelScheduler` 按 busy 选实例/扩容（`AIDETECT_MAX_INSTANCES`，默认 2）。
  - `src/task.hpp`：多模型循环；YOLOv11 与 DamoYOLO 两套后处理；Damo 分数/框输出解析、逐类 NMS、letterbox 反映射、ROI；每模型独立告警窗口/图片/文案；RTSP `decoder.dump` + 继续读 post 秒 + ffmpeg 封装；中文类别标签。
  - `src/isc.hpp`：ISC URL 解析、HMAC-SHA256 签名、HTTPS POST（verify_none，兼容旧实现）、`data.url` 提取；Task 打开前解析。
  - `src/server.hpp`：`Aggregator` 改硬件链路：`bmcv.imdecode` → `bmcv.resize` → `bmcv.image_copy_to` → `bmcv.imencode`；dirty 标记避免空组合流占用 JPU；`TaskManager` 支持本地 mock 任务 ID；debug 触发接口（仅 `AIDETECT_DEBUG`）。
  - `docker/Dockerfile`：补 `/opt/sophon/libsophon-current` 等软链（bmlib 硬编码路径）；Compose v2.29.7 安装并实跑。
- 涉及：`src/model.hpp`, `src/task.hpp`, `src/isc.hpp`, `src/server.hpp`, `src/main.cpp`, `CMakeLists.txt`, `docker/**`, `README.md`, `docs/**`
- 验证：
  - 编译：`cmake --build build/aidetect -j8` → `BUILD_OK`。
  - Damo：`safetyhelmet` 日志 `detections=7~9`；`person` `3~6`；`cigarette` 在 conf 0.1 下 `1`；`lifejacket` 用告警图裁剪放大后 `1`。真实任务 `6488...` 同时加载反光衣+安全帽，area 54 万字节。
  - 告警视频：RTSP 调试告警生成 `/data/.../6488.../reflectivejacket/video/20261102_194653.mp4`，`ffprobe` 显示 H.264 2560×1440、9.64 s、1.44 MB；后端告警详情 `videoPath` 指向该文件。
  - ISC：本地 HTTPS mock 收到 `x-ca-signature` 校验 `sig_ok=True`，服务日志 `ISC resolved to rtsp`，area 542,296 字节；真实 `10.10.69.250:443` 从盒子拒绝连接（KI-017）。
  - 2026-11-03 复核：8 个可用 ISC 任务（25K/八所/三亚×2/凤凰咀×2/宁波 Y2/龙港）配置均解析到 `10.10.69.250:443`，盒子 TCP 全部 `Connection refused`；另一台相同配置盒子可用，说明是本机到 ISC 的网络路由/VPN 差异。
  - 2026-11-03 救生衣：`reference/video` 三段 `未穿救生衣` 视频，`lifejacket` 分别 `detections=2/4/1`，日志 `docs/assets/lifejacket_ref.log`。
  - 2026-11-03 真实 ISC 打通（经 .25）：开发盒到 `10.10.69.250` 被拒，用 `10.10.206.25` 的 10443/10444 TCP 代理后，8 个通道中 7 个出图（25K/三亚×2/凤凰咀×2/宁波/龙港）；八所预制区 RTSP open 失败；截图 `docs/assets/isc_real_25k.jpg`、`isc_real_museum.jpg`。
  - 2026-11-03 Web UI 验收：Playwright 登录 `testuser`，任务管理 30 条分 3 页全部运行（每页 10 running/0 stopped），AI `/task/list` 30 running/0 error；截图 `ui_tasks_page1/2/3.png`、`ui_home.png`、`ui_preview.png`、`ui_alarm.png`，详见 `docs/UI_ACCEPTANCE.md`。
  - 2026-11-04 前后端源码已放入 `gh-aibox-dev/web`、`gh-aibox-dev/api`；核对前端 `sendKey(taskId)` 确实存在，撤销此前“前端未订阅”的判断。
  - 2026-11-04 发现镜像字体仍是 7KB subset，导致中文显示成点/缺字；已把完整 17MB `wqy-zenhei.ttc` 上传并重建镜像，聚合空槽恢复黑底白字状态，检测标签红底白字且“戴”正常。
  - 2026-11-04 当前部署 `single` + 30 任务 running + 告警视频启用；预览无画面的主因是 ISC `previewURLs` 返回缺少 `data.url`，已串行化 ISC 解析仍复现，需 ISC 侧确认相机预览 URL。
  - 2026-11-04 当前稳定部署为 `multi + AIDETECT_NO_DUMP=1`、30 任务 running；`single` 30 路在解码/推理阶段 double-free，故 30 路与告警视频不能同时满足，需产品选择限路或关闭视频。
  - 2026-11-04 检测标签改为红底白字并放在检测框右下角；完整字体下“未戴安全帽”正常。
  - 2026-11-04 前端源码确认 `sendKey(taskId)`；206.25 的 `params_init.py` 实际硬编码 `rtsp://...207.241`，不是 ISC；206.68 的 `isc://` 仍因 ISC `missing data.url` 无画面。
  - 2026-11-04 C++ ISC `x-ca-nonce` 改为 UUID v4 后，14K 单任务实测 `ISC resolved to rtsp` + `multidecoder opened shape=1,3,720,1280`；其余 `missing data.url` 是 ISC 侧无 URL。
  - 2026-11-04 C++ ISC nonce 改 UUID 后 14K 解析成功；`--dump-only` 子进程在 dump 后继续读 post 窗口，实测 504KB/3.8s/640×360/25fps。
  - 2026-11-04 Task 外层改为重连循环；ISC/网络/解码失败只显示“正在重连”，任务保持 running。当前 30 running/0 error。
  - 2026-11-04 标签交付：主机 Pillow 服务 9070 按 `draw_bmcv_chinese` 绘制红底白字，告警图 181931 实测带白字；C++ 通过 `AIDETECT_LABEL_URL` 调用。
  - 2026-11-05 合流改 CPU OpenCV：Aggregator 用 cv::imdecode/resize/copy/imencode 并行 4 组，去掉 bmcv JPEG 硬件锁；30 路运行稳定，all_1 WS 117 帧/12s，待验证内容刷新。
  - 2026-11-05 单通道预览已由独立 FFmpeg pipeline 提供：14K 96 帧/10s、25K 95 帧/10s；6488 preview 1920×1080、14K 1280×720、25K 704×576。
  - 2026-11-04 标签已改为单一红条白字，无蓝条重复；告警图 194738 验证通过。
  - 2026-11-04 worker 持久化：aibox-label.service、aibox-video.service 已 enable/start；标签用 User=linaro（Pillow 在 linaro 环境）。
  - 2026-11-04 当前部署 30 running，标签/视频主机 worker 运行；下一步补 systemd 持久化和完整 4 worker 拆分。
  - 2026-11-04 合流未分配槽位改为 `no_task.jpg`“任务未配置”，不再纯黑；标签改到检测框左上角红底白字。
  - 2026-11-04 状态心跳：每个 Task 1s 检查无帧则刷新状态图，状态图时钟移到顶部避免被裁；Aggregator 每 500ms 推送。当前 30 running；14K 等可用通道仍受 ISC/远程网络波动影响。
  - 2026-11-04 30 路 + 视频：子进程单任务可生成 504KB/3.8s；接入 30 路后 `av_packet_free_side_data` 崩溃，已回退 `multi + NO_DUMP`，当前 30 running/0 error，告警视频暂关。
  - 2026-11-03 UI 修正：状态图改为黑底白字居中并换行（`ui_status_centered.jpg`）；首页温度接口返回 59/51℃；单通道 1920×1080/2fps、合流 1920×1080（640×360 tile）/2fps、告警图 1920×1080、25K 告警视频 2560×1440/25fps。
  - 2026-11-03 预览定位：浏览器只订阅 `all_1`，任务通道点击没有重新订阅 taskId；数智直连 RTSP 可用，ISC 单通道需前端改走 AI WS 或代理。
  - 2026-11-03 告警图片修复：nginx 容器补 `/data:/data:ro` + `/aibox/data/ -> /data/` alias，告警卡片图片恢复；上报状态失败属于后端外部上报链路。
  - 2026-11-03 网络诊断：`.25` DHCP/可访问、`.68` static/被 RST；本机无 iptables/rp_filter 差异，报告 `docs/NETWORK_REPORT_25_vs_68.md`，需网络/安全运维放行。
  - 2026-11-03 32 路 1080p/10fps：`multi` + 640 预览，32 个任务全部 running、stop 后 `running=[]`，CPU 44%、TPU 6%、内存 888 MB。
  - 2026-11-03 断流状态：坏流任务保持 running，单通道/合流预览输出黑底白字 `监控视频流状态` + `正在连接监控视频流...`，实测 53,000 字节 JPEG（`docs/assets/status_reconnect.jpg`）；重连逻辑每 5 次失败重建 decoder。
  - 2026-11-03 ISC multi：`loop=-1` + 阻塞 read 后，ISC 解析 RTSP 可在 multi 读帧（25K area 285,480，`docs/assets/isc_multi_25k.jpg`）；multi RTSP 告警 `Decoder::dump` 崩溃，ISC 生产仍用 single。
  - 2026-11-03 36×1080：`AIDETECT_DECODE_MODE=multi` + 640 预览，36 个任务全部 running、stop 后 `running=[]`，服务存活；纯解码 4×9 通道 150 帧/通道 8.24 秒、RSS 129 MB。MultiDecoder dump 补丁对本地 640 模式生成 1.07 MB 告警视频；RTSP/ISC 的 multi 视频仍崩溃。
  - 2026-11-03 4 组 MultiDecoder 尝试：新增 `decode_pool.hpp` + 本地 `sail` MultiDecoder dump 补丁，36×640 全部 running/停止正常；36×1080 纯解码压测稳定，接入模型/预览/合流后早期版本在停止阶段触发 `Jpu_GetError`/`libavutil` double free；当前用 640 预览 + multi 模式稳定，生产默认单解码保留视频能力。
  - 36 路：36 个任务全部 running，启动 1 秒；30 秒后 RSS 375 MB、CPU 331%、TPU 24%；日志有 **2 条 `model loaded: safetyhelmet`**；停止后 `running=[]`；`all_1..all_4` 分别 676,112 / 677,760 / 679,280 / 675,128 字节 JPEG。
  - 硬件合流：`all_1_36.jpg` 为完整 3×3 九宫格；不再 CPU `cv::imdecode` 拼图。
  - Docker：镜像 `aidetect:dev` 901 MB；容器内任务/area/WS 通过；Compose v2.29.7 `config`、`up -d`、`ps` 通过，Compose 任务 area 542,152 字节。
  - 运维：多次强杀导致 JPU 编码锁死；重启盒子后恢复（JPU refcount 0），之后测试全通过。
- 证据：`docs/assets/damo_safetyhelmet.jpg`、`damo_safetyhelmet_alarm.jpg`、`service_aggregate.jpg`、`alarm_video_frame.jpg`、`service_video.log`、`service_load.log`、`isc_mock.log`、`docker_final.log`。
- 遗留：
  - 真实 ISC 需经 `10.10.206.25` 的 10443/10444 代理；25K/三亚/博物馆已验证，八所仍失败。
  - 36 路 640×360/1fps/2fps 稳定；36×1080 用 `AIDETECT_DECODE_MODE=multi` + 640 预览 36 路 running/stop，默认 single + HighResGate 12 路。
  - 为降低 JPU 并发崩溃，新增全局 `jpeg_hw_mutex()` 串行化 Task 的 `cv::imencode` 与 Aggregator 的 JPEG decode/encode（ADR-021）。
  - 最终镜像重建并 Compose 部署；最终任务 area 536,920 字节，stop 后 `running=[]`。
  - 多实例调度已补齐空闲回收：`AIDETECT_MODEL_IDLE_SECONDS=5` 测试中 `/debug/scheduler` 从 2 实例变为 1 实例，日志 `model instance reclaimed: safetyhelmet`。
  - 救生衣已用裁剪样本验证 `detections=1`；真实场景视频仍待补。
  - 告警视频只支持 H.264/H.265；mpeg4 本地视频 dump 会失败。
  - HTTP/WS 仍线程/连接；GC/磁盘配额未做。
- 下轮建议：真实 ISC 联调 → 1080p/10fps 容量准入 → 实例回收 → async/线程池 → UI 实测。

### 迭代 4 — 2026-11-02 — C++ 服务 MVP + Docker 部署

- 目标：按第二步（4）（5）开始执行：写 C++ 服务端代码，打通 HTTP/WS、真实后端任务、FP16 反光衣推理、预览/合流/告警图，并构建 Docker 镜像验证。
- 改动：
  - 新增 `CMakeLists.txt`、`src/common.hpp`（JWT/HTTP client/配置/metrics）、`src/model.hpp`（共享 `sail::Engine`）、`src/task.hpp`（解码/预处理/推理/NMS/ROI/告警/预览）、`src/server.hpp`（Beast HTTP/WS、4 组合流、任务管理、接口）、`src/main.cpp`。
  - 新增 `docker/Dockerfile`、`docker/docker-compose.yml`、`docker/lib/libcrypto.so.1.1`/`libssl.so.1.1`、`.dockerignore`。
  - 支持真实后端 `TaskAlgoConfigDetail`、RTSP、本地视频测试、`/get_occupancy`、`/task/start|stop|list`、`/task/get_area_frame`、`WS /ws/frame`、`all_1..4` 合流、告警图片 + 上报。
  - 反光衣 FP16 输入 `/255`；告警图写 `/data/CT/project/ai/inference/save/<task>/reflectivejacket/img/...`；预览/告警标签用 FreeType2 + 中文子集字体（`docker/fonts/wqy-subset.ttf`，7 KB）。
- 涉及：`CMakeLists.txt`, `src/**`, `docker/**`, `.dockerignore`, `README.md`, `docs/**`
- 验证：
  - `cmake --build build/aidetect -j8` → `BUILD_OK`；二进制 `build/aidetect/aidetect` 1.1 MB。
  - 真实任务 `6488bb6c-c3c2-4011-ac65-2b1f27921cc9`（后端配置 + RTSP 2560×1440）：
    - `POST /task/start` → `{"status":"ok","pid":<服务PID>}`；
    - `GET /task/get_area_frame` → `status=ok`，JPEG 533,040 bytes；
    - `WS /ws/frame` 订阅任务 → header `{taskId,imageType,ImageType,dataLength}`，JPEG 533,424 bytes；
    - 订阅 `all_3` → JPEG 140,032 bytes（单路 3×3 合流，其余槽位 NO TASK）；
    - `POST /task/stop` → `status=ok`；`/task/list` → `{"running":[]}`。
  - 本地反光衣测试视频（`/tmp/test_vest.mp4`，由数据集图片生成）：
    - `detections=7`；`ALARM count=3`；告警图 461,432 bytes；
    - `alarm reported` 成功（后端 `ReportAlarmEvent`）；`video` 字段为空（见遗留）。
  - `GET /get_occupancy` → `{"status":"ok","cpu":41,"mem":11,"tpu":2,"vpu_1":0,"vpp_1":0,...}`（已把异常 vpu/vpp 值钳制到 0）。
  - Docker：`docker build -t aidetect:dev -f docker/Dockerfile .` → 成功，镜像 901 MB；容器内加载模型、启动任务、area/WS 均通过；`ffmpeg` 软链到 SDK ffmpeg。
  - 部署：盒子已用 `docker run` 启动 `aidetect`（`--restart unless-stopped`），`GET /get_occupancy` 返回 ok、`/task/list` 为空；盒子没有 compose 插件，`docker-compose.yml` 未实跑（KI-014）。
  - 视觉证据：`docs/assets/service_preview.jpg`（7 框）、`service_alarm.jpg`（告警图）、`service_aggregate.jpg`（all_3 合流）、`docker_area.jpg`/`docker_ws.jpg`（容器内）；日志 `service_video.log`、`service_ws.log`、`docker_build.log`。
- 遗留（重要）：
  - 只支持 `reflectivejacket`；DamoYOLO 的 `safetyhelmet/lifejacket/cigarette/person` 后处理未移植，只含这些模型的任务会失败。
  - 告警视频未生成：`decoder.dump` 在本地测试视频上没有产出文件，当前 `video` 为空；需要在 RTSP 上验证或改硬件 Encoder 环形缓冲。
  - 模型调度目前是单个共享反光衣实例串行推理，没有多实例/动态扩容；36 路未压测。
  - 合流是 CPU `cv::imdecode` 拼图；4 组代码在，但只验证 1 路；36 路性能未知。
  - HTTP/WS 线程/连接（同步 Beast），不是最终异步方案；容器基于 `aibox-api:latest` + OpenSSL 1.1，镜像 901 MB。
  - 仅支持 RTSP/本地文件；ISC 解析未实现。
  - 10fps 限流是“每 100ms 取最新帧”，未做严格 token bucket 统计。
- 下轮建议：先补 DamoYOLO 后处理（安全帽/救生衣/抽烟/人员），再补告警视频和模型多实例调度；最后 36 路压测 + UI 实测。

### 迭代 3 — 2026-11-02 — 按负责人确认修正接口契约与文档目录

- 目标：把迭代 2 里标为"待确认"的接口/路径/入口项按负责人实际运行情况修正；不写业务代码。
- 改动：
  - **Token**：确认前端/后端自己签发 token，AI 只验证；删除 `/get_token`、`/refresh_token` 的需求与设计；AI 出站调后端仍用 `create_jwt("admin")`。
  - **WS**：固定 `9000`、合流 id `all_1..all_4`；header 同时写 `imageType`/`ImageType`，前端不用改。
  - **告警路径**：固定绝对路径 `/data/CT/project/ai/inference/save/...`；`DATA_ROOT` 默认该路径，部署验证成功后再统一改。
  - **线上入口**：确认是 `app.py + main.py + ai_package/`；`task_manager.py`/`package/` 只作旧代码参考。
  - **点 5 澄清**：`/get_occupancy` 只有 `vpu_1..3` + `vpp_1..2`，没有 `vpp_3`；`/task/start` 保留 `pid` 字段，新单进程返回服务 PID（前端只用 status/msg）。
  - **文档目录**：按当前 `重构AI盒子ai检测服务端.md` 的"其他 md 放 docs"，把 `docx/` 迁到 `docs/`，同步 README/AGENTS/所有链接。
  - 更新 `docs/INTERFACES.md`（重写）、`docs/SERVICE_TASKS.md`、`docs/SOLUTION.md`、`docs/REQUIREMENTS.md`、`docs/ARCHITECTURE.md`、`docs/CONVENTIONS.md`、`docs/DECISIONS.md`（ADR-012）、`docs/KNOWN-ISSUES.md`、`docs/DOMAIN.md`、`README.md`、`AGENTS.md`。
- 涉及：`docs/**`, `README.md`, `AGENTS.md`, `tests/yolov11_official_demo/run.sh`（注释路径）
- 验证：
  - `grep -rn "get_token|refresh_token|vpp_3|8000|docx" docs/INTERFACES.md docs/SOLUTION.md docs/REQUIREMENTS.md docs/CONVENTIONS.md README.md AGENTS.md` → 无旧契约残留（只剩"不提供 token/没有 vpp_3/固定 9000"等说明）；`PROGRESS` 迭代 2 保留当时的待确认记录，以迭代 3 为准。
  - `grep` 旧源码路由：`app.py` 6 条（start/stop/list/area/occupancy/ws），`ai_package/server.py` 1 条 ws；与 `docs/INTERFACES.md` 对齐。
  - `pwsh -NoProfile -ExecutionPolicy Bypass -File <skill>/scripts/check-project-memory.ps1 -Target gh-aibox-dev -DocsRoot docs` → `8 通过 / 0 警告 / 0 失败`。
  - 盒子复验仍通过：`bash tests/yolov11_official_demo/verify.sh` → `images=3 detections=14 per_class={0: 11, 1: 3}`，`PASS`。
- 遗留：服务端 C++ 代码仍未开始；`frameInterval`/`cooldownTime` 单位、`Decoder::dump` 行为、36 路解码/编码需在实现阶段实测。
- 下轮建议：直接进入 `SOLUTION.md` M1：工程骨架 + HTTP/WS + JWT 验证 + occupancy + mock 后端。

### 迭代 2 — 2026-11-02 — 旧服务盘点 + 接口/任务/整体构建方案

- 目标：按「源码重构第一步 + 第二步（1）（2）（3）」盘点旧 Python 服务，产出接口清单、服务任务清单、整体 C++ 构建方案；同时验证用户新上传的 FP16 反光衣权重。
- 改动：
  - 从盒子打包/下载旧 `inference/` 源码（仅 .py/.sh/.md，排除 4GB+ 日志），逐文件阅读 `app.py`、`main.py`、`ai_package/`、旧版 `package/`、`task_manager.py`。
  - 新增 `docs/INTERFACES.md`：AI 服务 HTTP/WS、后端配置/告警接口、JWT、数据结构、兼容性缺口。
  - 新增 `docs/SERVICE_TASKS.md`：旧进程/线程清单、单任务流程、配置触发、模型/告警/合流任务、18 条旧缺陷、新任务分解 T-01~T-18。
  - 新增 `docs/SOLUTION.md`：单进程线程流水线、4×9 解码/合流、共享模型调度、FP16、告警、Docker、性能预算、M1~M7 里程碑、风险。
  - 更新 `README`、`REQUIREMENTS`（FR-13/14/15）、`ARCHITECTURE`、`CONVENTIONS`、`DECISIONS`（ADR-007~011）、`DOMAIN`、`KNOWN-ISSUES`。
  - 验证新权重 `yolov11s_fp16_1b_back_reflectivejacket_1.bmodel`（24.7 MB，md5 `13d8c91f...`），并更新测试脚本默认模型。
- 涉及：`docs/INTERFACES.md`(新), `docs/SERVICE_TASKS.md`(新), `docs/SOLUTION.md`(新), `docs/assets/new_fp16_probe.txt`(新), `docs/assets/perf_baseline.txt`(新), `README.md`, `docs/REQUIREMENTS.md`, `docs/ARCHITECTURE.md`, `docs/CONVENTIONS.md`, `docs/DECISIONS.md`, `docs/DOMAIN.md`, `docs/KNOWN-ISSUES.md`, `tests/yolov11_official_demo/run.sh`, `env/test_sail.sh`
- 验证：
  - 新 FP16 `probe_model.py`：`norm=255` → `output_shape=(8400,6) class_max=0.913574 class_nonzero=814 anchors>conf=62`；`norm=1` → `class_max=0.998535 anchors>conf=534`（误检）。证据：`docs/assets/new_fp16_probe.txt`。
  - `bash tests/yolov11_official_demo/verify.sh` → `images=3 detections=14 per_class={0: 11, 1: 3}`，`PASS: demo produced detections`；decode 15.202 ms / preprocess 1.668 ms / inference 5.214 ms / postprocess 0.245 ms。
  - `bash env/test_sail.sh` → `SAIL_OK graph=yolov11s`；`input 1,3,640,640`；`output output0_Concat_f32 1,6,8400`。
  - 人工看图 `docs/assets/step2_yolov11_detection.jpg`：穿反光衣的工人为 `vest`，未穿为 `no_vest`，框落在人身上。
  - 旧源码接口/线程盘点：`app.py` 927 行、`main.py` 91 行、`ai_package` 20 个 py；`grep '@app.(get|post|websocket)'` 得到 6 条路由（task start/stop/list、area frame、occupancy、ws），与 `INTERFACES.md` 第 2/3 节逐条对齐；`params_init.py` 的 `channelAddress/frameInterval/detectThreshold/detectSection/videoDuration/cooldownTime` 与文档字段映射一致。最新文件指向 `app.py + main.py + ai_package`，但 `ai_package` 存在未完成/不一致，`task_manager.py/package` 是早期实现；**实际部署入口待确认**。
  - 证据文件：`docs/assets/step1_sail.log`、`step2_verify.log`、`step2_result.json`、`new_fp16_probe.txt`、`perf_baseline.txt`。
- 遗留 / 待确认：
  - `/get_token`、`/refresh_token` 旧源码完全缺失；用户/密码校验来源未确认。
  - WS 端口 9000 vs 需求 8000；合流 id `all_i` vs `aggregate_i`；header 键 `imageType` vs `ImageType`。
  - 告警图片/视频路径相对 vs 绝对；后端消费方式未确认。
  - 旧配置接口字段与需求文档简化版不一致（实际 `code/data`、`algoCode`、`taskArea/algoConfig`）。
  - `decoder.dump(5,7)` 的阻塞/时长、36 路解码/编码/WS 带宽需 M2/M4/M7 实测。
  - Docker 离线构建/设备权限未验证。
  - 服务端 C++ 代码、接口实现、Docker 均未开始。
- 下轮建议：先确认 3 个阻塞项（token 用户源、WS 端口/合流 id、告警路径），再按 `SOLUTION.md` M1 搭工程骨架；不要先写业务逻辑。

### 迭代 1 — 2026-11-02 — 环境搭建步骤 1/2：C++ Bmodel 环境 + 官方 YOLOv11 验证

- 目标：在 BM1684X 盒子上装好 C++ 跑 Bmodel 的环境（sophon-sail），并用官方 C++ demo + YOLOv11 权重完成端到端验证。
- 改动：
  - 上传并解压 libsophon 0.5.3、sophon-mw 0.15.0、sophon-sail 3.11.0 到盒子 `env/`，自包含安装到 `env/sdk/`，未改 `/opt/sophon`。
  - 新增 `env/env.sh`、`env/setup_sdk.sh`、`env/test_sail.cpp`、`env/test_sail.sh`；安装后修正 `SAILConfig.cmake` 的 `find_library` 路径，使 `find_package(SAIL)` 可用。
  - 新增 `tests/yolov11_official_demo/`：官方 `YOLOv8_plus_det/cpp/yolov8_bmcv` 源码、3 张反光衣测试图、中英文类别名、`build.sh` / `run.sh` / `verify.sh` / `check_results.py`。
  - 建立 `docs/` 项目记忆（README、AGENTS、REQUIREMENTS、ARCHITECTURE、CONVENTIONS、DECISIONS、PROGRESS、DOMAIN、KNOWN-ISSUES）。
- 涉及：`env/**`, `tests/yolov11_official_demo/**`, `docs/**`, `README.md`, `AGENTS.md`
- 验证：
  - `bash env/test_sail.sh` → `SAIL_OK graph=yolov11s`；`input images shape=1,3,640,640`；`output output0_Concat_f32 shape=1,6,8400`。
  - `readelf -d env/build/sail/lib/libsail.so | grep NEEDED` → 含 `libbmcv.so.0`（修复了 native 构建漏链 bmcv 的问题）。
  - 临时 CMake 工程 `find_package(SAIL REQUIRED)` + `test_sail.cpp` → 配置/编译通过，运行输出 `SAIL_OK graph=yolov11s`（验证 `SAILConfig.cmake` 修正有效）。
  - `bash tests/yolov11_official_demo/verify.sh` → `images=3 detections=14 per_class={0: 11, 1: 3}`，`PASS: demo produced detections`。
  - 同次运行耗时（FP16，640×640）：decode 15.02 ms / preprocess 1.67 ms / inference 5.23 ms / postprocess 0.25 ms。
  - 人工看图 `docs/assets/step2_yolov11_detection.jpg`：穿反光衣的工人框为 `vest`，未穿的为 `no_vest`，框落在人身上。
  - 证据文件：`docs/assets/step1_sail.log`、`docs/assets/step2_verify.log`、`docs/assets/step2_result.json`。
- 遗留：
  - **INT8 反光衣 bmodel 分类输出全 0**：`yolov11s_int8_1b_back_reflectivejacket_1.bmodel`（与 `text_1` 项目 `yolov11s_int8_1b_back.bmodel` 同 md5）在 0.5.1+Python 和 0.5.3+C++ 下都是 8400 个 anchor 的分类列全 0；同结构 FP16 正常。详见 `docs/KNOWN-ISSUES.md` KI-001。
  - 官方 demo 的 `cv::putText` 不能画中文，验证时用英文类别名；生产服务需换 FreeType/BM CV 中文绘制。
  - `/proc/jpuinfo: Permission denied` 警告不影响解码（`/dev/jpu` 能打开）；后续 Docker 里要确认设备权限。
  - 官方 demo 只验证了单帧图片，没有验证视频流、36 路并发、合流、告警留存。
  - 服务端 C++ 代码、接口、Docker 均未开始。
- 下轮建议：先确认 INT8 模型是重新导出/量化还是暂用 FP16；然后盘点旧 `inference/` 源码的接口与任务线程，产出"接口清单"和"任务清单"两份 md，再进入服务端技术方案设计。

### 迭代 0 — 2026-11-02 — 初始化项目记忆骨架

- 目标：用 project-memory 建立 README + docs 六件套，使后续 AI 可冷启动接手
- 改动：新增 `AGENTS.md`、`README.md`、`docs/{REQUIREMENTS,ARCHITECTURE,CONVENTIONS,DECISIONS,PROGRESS}.md`
- 涉及：上述 8 个文档文件
- 验证：`pwsh -File <skill>/scripts/check-project-memory.ps1 -Target . -DocsRoot docs` → 通过，退出码 0
- 遗留：README 的定位/技术栈、REQUIREMENTS 的 FR/AC、CONVENTIONS 的命令表仍需按实际项目填写
- 下轮建议：先补 `CONVENTIONS` 的命令表（能跑通才算项目真的存在），再补 `REQUIREMENTS`

### 迭代 118 补充 — 36 任务 44 分钟 soak 与算法扩容小测（2026-12-15 11:39）

- 10:55→11:39 连续 36 任务：35 ok + 1 connecting，无 resource watchdog 重启、无容器重启；解码 567~612fps
  （31~32.6 路 1080p@25 等效），1440p≈16fps、1080p≈19.8fps、720p≈15.6fps、4K≈15.3fps；load 8.6~11.4，
  CPU 48~56%，TPU 18~40%，RSS 1.3~1.4G，dmabuf 983→1087（约 +2/min，仍高于 1000 软限但未触发）。
- 算法扩容：4 个压测任务各加 2 个算法（抽烟打电话检测 + 人员聚集）→ 116 个算法-任务实例，热更新不重启；
  TPU 24%→32~42%，解码基本不变（568~574fps），CPU/温度不变 → 推理侧约 2~3 倍余量，瓶颈仍是 VPU 解码。
- 结论与监测方式见 `docs/STRESS_TEST.md`（第 4 节）；监测 systemd 服务继续每小时 60 行写入。

### 迭代 118 事故修正 — 36 任务 11:55 dmabuf=1850 触发硬限，重启后 VPU 卡死全黑（12:09 已恢复）

- 11:54:48 dmabuf=1454（>recycle 1350，看客在线未回收）；11:55:18 dmabuf=1850 rss=1525 (stalled=0) → 看门狗重启；
  11:56:22 `VPU hung reported by a decoder` 二次退出；重启后 `bmvpu_dec_create failed`/`Failed to open codec`/
  `PPS id out of range` 持续，36 任务全 connecting（黑屏、TPU=0）。
- 处理：26 个压测任务 DB status=2 → sysrq-b 重启；10 个原始任务全部恢复 ok，预览 all_1 9.75fps / 单通道 10.00fps，
  无 decoder 打开失败。**36 任务仅作短时压测；长期稳定 ≤28 任务**（28 任务 dmabuf≈780、1080p≈25fps）。
- 详见 `docs/STRESS_TEST.md` 第 6 节。
