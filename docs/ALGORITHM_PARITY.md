# 生产算法逆向与前后处理对照

> 本文只记录从生产盒子逆向出的算法调用/前后处理逻辑，以及 206.25 当前实现
> 的差异。生产盒子全程只读，未修改任何文件/配置。
> 最后更新：2026-12-29（迭代 137）

## 1. 通用调度

生产 `libEdgeSystem.so` 的算法框架是：

```text
Decode -> 人形/人头/船舶等 base detector
      -> MinorXxx 裁剪（people/head/boat/container）
      -> 分类/检测模型
      -> onInferFinished 生成 Box/属性
      -> AlarmEngine 滑动窗口/冷却
      -> 预览 Box + 告警图/视频
```

206.25 对应实现：

```text
Task::run -> gateway ffmpeg -> sail::Decoder
          -> Task::detect
          -> models_ 顺序推理
          -> update_alarm
          -> render_jpeg / render_preview_fast
          -> save_alarm
```

差异重点：

1. 生产有“人员检测基础配置”：`enable_people_deep_mode`、`threshold_for_people`；
   206.25 的 people base 目前固定 `conf=0.3`，没有大分辨率模式开关。
2. 生产任务配置把这两个值放在 `UserData`，不是每个 minor 算法的
   `algoConfig`；206.25 任务模型没有这两个字段。
3. 生产 AlarmEngine 是每算法滑动窗口；206.25 用每目标 `TargetState`
   倒计时 + 全局上报间隔。

## 2. 算法清单

### 2.1 安全帽检测 V3（minor 195，major 1）

- 模型：`minor_helmet.bmodel`，input `1×3×256×256`，output `1×1344×7`
- 类别：**0=未戴安全帽、1=安全帽、2=人员**
- 生产裁剪：PeopleMethod 人形框顶部 70%（宽 1.05×）
- 阈值：`helmet_det_threshold=0.5`、`no_helmet_det_threshold=0.7`
- 持续：`helmet_v3_keep_no_sec=5`、`helmet_v3_repeat_sec=0`
- 206.25：`YoloV10Crop` + people 基座顶部 70%；class0/1 独立阈值；
  生产型任务保持 0.7/5s；6488 数智技术中心演示任务因办公室白衬衫人员
  在 0.7 下完全不出告警，保留 0.0/1s + people 0.3 的演示覆盖，属于
  任务级特例，不是全局默认。
- 差异：`enable_people_deep_mode` 只解析/记录，people 模型输入固定，
  尚未真正放大分辨率；`threshold_for_people` 已生效为 0.85。

### 2.2 反光衣检测（minor 5）

- 模型：`helmet.bmodel`，input `1×3×224×224`，4 个分类头
- 类别头：out0=反光衣、out1=安全帽
- 生产裁剪：**整人框（不做顶部裁剪）** → 224×224 → out0（2026-12-29 平台 v0.5.1 RE 实证：`libEdgeSystem.so` `PeopleAttributeMethod::boxesCropPolicy` 位 5 直接拷贝源框；旧“顶部 30%”记录已作废）
- 阈值：`helmet_3cls_no_vest_threshold=0.7`
- 持续/间隔：`helmet_3cls_no_vest_sec=5`、`..._alarm_sec=30`
- 206.25（v1.4.86 起）：`AttrClassifier` + people 整人框，`effective_attr_crop_ratio("vest", ...)` 固定 `1.0`（忽略旧任务/DB 的 crop_ratio）；`vest_thresh`/`attr_thresh` 映射；`helmet_3cls_no_vest_*` 映射 keep/repeat；alpha=1/255；无 48×96 最小裁剪。
- 旧安全帽（helmet）不受影响：仍默认顶部 70%，低于阈值再用整人框取最大。

### 2.3 安全帽检测（旧 4 类，minor 195 之前/兼容）

- 模型：`helmet.bmodel`，out1 未戴安全帽
- 生产：人形框顶部 70%；阈值 0.8；回退整人框
- 206.25：`helmet` 模式保留，30 个任务已切到 V3；旧任务仍可用。

### 2.4 船舶-救生衣（minor 152）

- 模型：`boat_life_jacket.bmodel`，input `1×3×256×256`，output `1×1344×10`
- 类别：救生衣1/人员1/救生衣2/未穿救生衣/救生衣3/人员2
- 生产父级：`majorId=1`，`MinorBoatLifeJacket` 走 `MinorContainer::boxesCropPolicy`
  （人形框），不是独立 `boat.bmodel` 船框链路。
- 参数：`safety_jacket_threshold=0.3`、`safety_jacket_duration_sec=5`、
  `safety_jacket_alarm_sec=30`
- 206.25：`BoatLifeJacket` 只吃 people 框，外扩 10%，256×256；
  class3 最大概率 ≥ 阈值且大于三个救生衣类最大概率才报警。
- 差异：没有 `enable_people_deep_mode`/`threshold_for_people`；
  预测仍依赖 people 框。

### 2.5 抽烟/打电话（minor 4）

- 模型：`behavior.bmodel`，input `1×3×256×256`，output `1×1344×9`
- 格式：**YOLOv10 4 box + 5 class，无 objectness**
- 类别：0=吸烟、1=打电话、2=玩手机、3=正常、4=其他
- 生产父级：majorId=1 人形框；裁剪 people 框
- 阈值：`people_ciga_threshold`/`people_call_threshold`/`people_phone_threshold=0.5`
- 持续：吸烟 1s、打电话/玩手机 10s（`calling_max_sec`/`playing_max_sec`）
- 206.25：`postprocess_behavior` 5 类解析 + people 框；5s active 合成。
- 差异：生产 `PeopleAttributeMethod` 还有 hand/mouth/cigarette 几何特征；
  生产没有独立 cigarette/hand/mouth bmodel，206.25 无法完全复刻该几何逻辑。

### 2.6 人员聚集 / 人数（people_gather、head_count、crowd_head）

- `people_gather`：`people.bmodel`，people 框计数，`exceed_num`
- `head_count`：`head.bmodel`，人头计数
- `crowd_head`：`crowd.bmodel` 人头热力图，实验模式
- 生产 224 人员聚集是 majorId=1 + people 计数；crowd 密度图另有
  `CrowdMethod::process_people_head`/`CowCntMethod`。
- 206.25：`people_gather`/`head_count`/`crowd_head` 三种模式；
  `crowd_head` 已改名为“人员聚集（密度图）”，避免与“人员聚集”重名。

## 3. 生产 vs 206.25 参数差异

| 参数 | 生产 | 206.25 |
|---|---|---|
| `threshold_for_people` | 0.85（14K） | 已接；生产型任务 0.85，6488 演示任务 0.3 |
| `enable_people_deep_mode` | true（14K） | 已接：deep=1 时加载生产 `people_big`，输入 832×480、输出 [1,8190,9] |
| `helmet_det_threshold` | 0.5 | 已接 |
| `no_helmet_det_threshold` | 0.7 | 已接；6488 演示特例 0.0 |
| `helmet_v3_keep_no_sec` | 5 | 已接；6488 演示 1.0 |
| `helmet_v3_repeat_sec` | 0 | 已接 |
| `helmet_3cls_no_vest_threshold` | 0.7 | 已接 |
| `safety_jacket_threshold` | 0.3 | 已接 |
| `people_ciga/call/phone` | 0.5 | 已接 |

## 4. 生产二进制逆向补充

### 4.1 people_big（大分辨率模式）

生产 `/data/app/plugins/libalg_plugin_people_big.so` 内嵌 bmodel，已只读
提取并接入：

```text
NetName: people__20250410best_big
Input:  images [1,3,480,832] FLOAT32
Output: output0_Transpose_f32 [1,8190,9]
```

206.25 的 `enable_people_deep_mode=1` 现在直接加载 `people_big.bmodel`，
不是 2×2 tiling；`models` 列表可见 `people_big`，日志
`people base conf=0.5 deep=1`，检测框由 832×480 大模型产生。

### 4.2 抽烟/打电话

对生产 `libEdgeSystem.so` 的 `PeopleAttributeMethod::handleSmokingResult`
反汇编后确认：

```text
getUserData("people_call_threshold")
getUserData("people_ciga_threshold")
getUserData("people_phone_threshold")
getUserData("people_hand_threshold")
getUserData("people_mouth_threshold")
get_boxes_from_any_detection(...)
```

- 这些键是**分类阈值**，不是 hand/mouth/cigarette 几何公式；
- 生产没有独立 `cigarette/hand/mouth.bmodel`，`/data/app` 下只有
  `feature_cigarette.db`（人脸特征库）；
- `CigaretteBoxMethod`/`MinorCigaretteFeature` 属于“Cigarette Butt”
  路面烟头检测，不是抽烟行为几何；
- 因此之前文档里“hand/mouth/cigarette 几何特征”判断不成立，已更正。

## 5. 已知差异/待办

1. 人员检测基础配置已按任务接入；6488 演示任务 people 0.3、V3 0.0/1s，
   生产型任务保持 0.7/5s；deep=1 时加载 `people_big`。
2. 抽烟/打电话按生产阈值调度，无额外几何模型需要复刻。
3. 生产 AlarmEngine 滑动窗口/多事件显示与 206.25 的 TargetState 不完全相同；
   206.25 已用 5s active 合成 + 标签碰撞贴框接近。
4. 告警视频：生产用 libdump 持续录制回溯；206.25 用 packet ring +
   worker fallback，优势是不额外占 ISC 会话，劣势是网关重启会丢片段。

## 6. 2026-12-01 与 test/aibox-model-web 对齐后的口径（迭代 84，v1.4.6）

> 第 1~5 节是生产逆向记录；本节是当前代码的**权威口径**。参考实现：
> `test/aibox-model-web`（Python，权重/逻辑/参数已对齐 207.46）。

| 算法 | 模型/输入 | 预处理 | 裁剪 | 阈值/逻辑 | 画框 |
|---|---|---|---|---|---|
| people / people_big | 640×384 / 832×480，obj_only | alpha 1/255 + CSC | deep 仅 `w<2500`（0.6 瓦片×4，NMS0.5）；1920~2499 再叠整帧；≥2500 用 people 整帧 | 单阈值 `threshold_for_people`；20×20、aspect0.12~1.6、h≤0.92H、w≤0.80W、area≤30%；最多 3/4 人裁剪 | 蓝人形框 |
| vest | helmet.bmodel out0，224 | alpha **1/255** | 整人框（固定 `crop_ratio=1.0`，不做顶部裁剪；无 48×96 门槛） | out0 softmax class0 ≥ attr_thresh（默认 0.7） | 红/蓝人形框，`未穿反光衣` |
| helmet_v3 | minor_helmet 256 | alpha **1/255** | ①114% 外扩 ②头肩 x-18%w,y-8%h,1.36w×0.85h | 行=4box+3class，`s_no=q4`/`s_helmet=q5`(prop)；头框 IoU0.45 去重；归属窗 ±20%w/−35%..+10%h；未戴优先；0.5 戴帽 / 0.6 未戴；5s、≥2 hits | 人形框跟踪/告警，**模型头框**绘制（红/蓝，粗 3） |
| helmet（旧） | helmet.bmodel out1，224 | alpha **1/255** | 顶部 70% → 不足再整人框取 max | out1 class0 ≥ 0.8 | 人形框，`未佩戴安全帽` |
| smoking_call | behavior 256 | alpha 1.0 | 上半身 x-5%w,y-5%h,110%w×60%h | 5 类 prop；conf 0.4 过滤 → 每类 0.5 → 取最高；全局只留 score×√area 最大 1 个；抽烟 1s / 打电话 10s / 玩手机 10s | 人形框，`抽烟/打电话/玩手机` |
| boat_life_jacket | 256，YOLOv8 [1,1344,10] | 宽度分支：2500~2999 alpha **1/255**，其余 1.0 | 114% 外扩（2500~2999 另跑顶部 70%） | 分支 A：class3≥0.30；分支 B：class1/5≥0.15 或 class0/2/4，未检出救生衣框且 h≥1.2w 判未穿 | 人形框，`未穿戴救生衣`；救生衣框蓝框 |
| people_gather | people 640×384 | 同 people | 复用底座计数 | 阈值同 people，exceed≥3，keep 3s | 人形框，`人员聚集` |
| ~~head_count~~ | ~~head 832×480~~ | — | — | **已删除**（源码/模型提取/目录/底板/文案） | — |

- 跟踪/确认统一：IoU 0.12 + 中心距 0.75×max(w,h) 兜底；≥2 次命中才确认；
  confirmed 2s TTL，普通目标 max(3000, keep+grace+1000)。
- 可视化：V3 确认只红头框、人形框仍蓝；vest/旧 helmet/boat/gather 红人形框；
  base 蓝框与组代表框 IoU>0.4 抑制；标签按框顶向上堆叠、pending 带倒计时。
- 已知偏差：boat 2560 的 R/B 交换变体未实现（KI-055）；2560 的 people 全帧分数
  受软/硬解码差异影响（KI-056）。

## 7. 2026-12-09 与盒子迭代 29 版重新对齐（迭代 97，v1.4.44/45）

> 权威参考改为**盒子上部署的** `test/aibox-model-web`（迭代 29，10000 端口）。
> workspace 里的旧副本已同步成该版本；第 6 节里与本轮冲突的条目以本节为准。

| 项 | 迭代 29（盒子参考） | 本轮 C++（已对齐） |
|---|---|---|
| 底座模型 | **始终 people.bmodel 640×384**；deep 不换 people_big | 同（people_big 只保留兼容，任务里出现会被换成 people） |
| deep 分块 | **只看 `enable_people_deep_mode`**，任意分辨率 4 块 0.6、20% 重叠；分块后 `dedup_persons` + `nms(0.3)`；无 `w<2500` 门限、无整帧兜底 | 同 |
| 人形去重 | 分数优先；交集/较小框 >0.75 取并集；IoU>0.45 丢弃 | 同（`dedup_persons`） |
| 几何过滤 | 20×20、aspect 0.12~1.6、h≤0.92H、w≤0.80W、area≤30% | 同（`plausible_person`） |
| behavior 类 | **5 个部件类**：0=Phone 1=Hand 2=Mouth 3=Call 4=Smoke；后 5 列已是 0..1 概率 | 同 |
| behavior 阈值 | 每类独立：Phone 0.32 / Hand 0.33 / Mouth 0.34 / Call 0.31 / Smoke 0.30（生产 people_*_threshold，任务未配默认 0.5） | 同（新增 hand/mouth/cigarette_size_percent 解析） |
| behavior 裁剪 | 人形**整宽 + 上半 50%**（不外扩） | 同 |
| behavior 判定 | 烟头对角线/画面宽 > `cigarette_size_percent`(0.15) 过滤；抽烟=有烟头框；打电话=有 Call 框；玩手机=Phone 且不与 Call 重叠；优先级 抽烟>打电话>玩手机，keep 1/10/10s | 同 |
| behavior 画框 | 人形框 + 部件小蓝框（手拿烟/嘴叼烟/烟头/手机/拨打） | 同 |
| people_gather | 人形框宽×`cluster_width_expand_ratio`(2.5) 扩成正方形（y 取人形框顶）；严格相交贪心归组；组内≥`cluster_people_threshold`(3) 输出组内并集一个框 | 同（不再给每个人贴“人员聚集”） |
| 可视化 | 底座人形 1px；V3 头框 2/3px；V3 confirmed 只红头框、人形框仍蓝；pending 蓝底板 + **已持续 Ns**（正数）；confirmed 红底板常显（不受上报间隔抑制）；部件框蓝底 | 同 |
| 待确认标签 | 蓝底板 + 已持续秒数 | 同（`countdown_s` 语义改为已持续秒，动态底板现渲染并缓存） |
| 单通道渲染 | 无 LK 光流，3Hz 检测框直接画 | 文件通道同（无 LK，保留跟踪状态机 + 1.5s 框保持）；实时相机保留 LK |

- 仍是旧的：`boat_life_jacket` 未按迭代 29 的 `class5` 语义重写（下轮）。
- 仍未覆盖：近景抽烟正例端到端回归（测试_1 只验证到 Phone/Call 不串类）。

## 8. 2026-12-10 迭代 98：behavior 与 boat 的最终口径

| 项 | 迭代 29 参考（盒子 10000） | 本轮 C++ |
|---|---|---|
| behavior 预处理 | **alpha = 1/255**（插件归一化），256×256，csc=False | 同（此前误写 1.0，导致五类全饱和、部件框乱画） |
| behavior 类 | 0=Phone 1=Hand 2=Mouth 3=Call 4=Smoke，后 5 列是 0..1 概率 | 同 |
| behavior 阈值 | phone 0.32 / hand 0.33 / mouth 0.34 / call 0.31 / ciga 0.30；`cigarette_size_percent` 0.15 | 同（.NET `tb_algo_config` + 27 条任务 valueConfig 已从 0.5 改成这些值） |
| behavior 裁剪 | 人形框整宽 + 上半 50%，不外扩 | 同 |
| 部件框 | 手拿烟/嘴叼烟（手框）+ 烟头（未并手/嘴时）+ 手机 + 拨打；**同标签 IoU>0.6 只留最高分** | 同（新增 `_dedup_attr_boxes` 等价实现） |
| boat | alpha=1.0，114% 外扩；`boat_class_scores` 只统计“框中心在有效内容区且该格最高类≥阈值”的格；`未穿 = 1 - class5 ≥ 阈值`；已穿画蓝色救生衣框 | 同（删掉 class3/alpha=1/255 旧分支、R/B 交换、0.15 规则） |
| 文件播放 | 源帧率（25fps 片 = 25fps） | 同（`AIDETECT_FILE_MAX_FPS=0`）；预览层自己抽到 10~15fps |
| 预览缩放 | ffmpeg 解码时缩到预览宽 | 同效果（VPP 缩到 1280×720/1920×1080，双缓冲乒乓） |

- 已知：`已穿救生衣_1..5` 这批素材上，参考实现同样输出大量 `未穿戴救生衣`（模型误报），
  我们与参考一致，不是逻辑偏差。
- 仅剩的小差异：`people_gather` 在任务配置**缺少 keep_sec** 时我们回落到 3s（参考默认 5s）；
  任务配置里有 keep_sec 时按配置走（`.NET` 会下发）。当前没有任务启用 gather，故未为此单独重启部署。
## 9. 2026-12-11 迭代 99：预览链路与参考实现对齐

| 项 | aibox-model-web（参考） | C++（迭代 99 后） |
|---|---|---|
| 预览框来源 | 只画 3Hz 检测结果，帧间保持 | 同（LK 光流默认关闭，`AIDETECT_PREVIEW_LK=1` 才启用） |
| 框保持 | 目标框保持到下一轮检测 | 同（1500ms 保持，所有通道） |
| 单通道预览帧率 | 由解码/编码能力决定（参考约 10~15fps） | 安全帽检测（RTSP 2.5K）12.9fps，MP4 2.5K 13~15fps |
| 合流墙 | 10fps 合成 | 同（10fps） |
| 解码线程负担 | 预览编码在独立线程 | 同（预览 worker 线程；解码线程只做 1 次 VPP 缩放，track_ms 0~6ms） |
| 帧积压 | 不排队，只留最新 | 同（服务端每会话 2 帧 drop-old；前端 2s 相对帧龄闸门 + 切通道重建连接） |
## 10. 2026-12-11 迭代 101：人员聚集 / 安全帽（旧 4 类）参数对齐

| 项 | aibox-model-web（参考） | C++（迭代 101 后） |
|---|---|---|
| 人员聚集模型 | 无自己的模型，`base: people`（人形底座） | 同（`need_people` 含 people_gather，自动挂底座） |
| 人形底座 | people.bmodel 640×384，deep=2×2 分块（60%，20% 重叠），conf 0.5 | 同（deep/conf 来自任务 `enable_people_deep_mode` / `threshold_for_people`） |
| 聚集候选区 | 宽×`cluster_width_expand_ratio`(2.5) 正方形，x 居中、y 取人形框顶 | 同 |
| 聚类 | 与组内任一候选区严格相交并入第一个命中组 | 同 |
| 输出 | 组内人数 ≥ `cluster_people_threshold`(3) 才输出一个框（并集），标签「人员聚集」 | 同（此前标签误为"抽烟/打电话/玩手机"） |
| 持续确认/上报 | keep_sec 5 / repeat_sec 30（蓝框→红框） | 同（配置页与任务 valueConfig 均已改为 5/30） |
| 配置页参数 | cluster_people_threshold / cluster_width_expand_ratio / keep_sec / repeat_sec | 同（此前是 1.2 聚集系数 + conf/nms） |
| 安全帽（旧 4 类） | conf_thresh 0.80（未佩戴阈值）/ nms 0.70 / exceed 1 / keep 5 / repeat 30 / crop_ratio 0.70；顶部 70% 裁剪，低于阈值再用整人框取最大 | 同（DB 参数改名 conf_thresh/keep_sec/repeat_sec 并对齐值；crop_ratio 新增；C++ 在 attr_thresh 未配置时用 conf_thresh） |