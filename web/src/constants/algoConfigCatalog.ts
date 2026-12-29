// 算法配置参数目录 —— 与 test/aibox-model-web 的 algorithms.py 完全对齐
// （默认值 / 范围 / 步进 / 开关都取自参考实现；C++ aidetect 通过 config.code 消费）。
//
// 约定：
// - `code` 写入任务 valueConfig 的 code 字段，aidetect 的 parse_task_config 按 code 取值；
// - 人员底座参数（threshold_for_people / enable_people_deep_mode /
//   max_crop_persons / detect_interval_ms）会复制到每个已选算法的 valueConfig 里，
//   与生产任务的结构一致（每个 model 都带 threshold_for_people）。

export interface NumberParam {
  key: string
  code: string
  label: string
  min: number
  max: number
  step: number
  default: number
  unit?: string
  help?: string
  kind: 'number'
}

export interface SwitchParam {
  key: string
  code: string
  label: string
  default: boolean
  help?: string
  kind: 'switch'
}

export type AlgoParam = NumberParam | SwitchParam

export interface AlgoCardDef {
  code: string
  name: string
  minor: number
  note: string
  desc: string
  params: AlgoParam[]
}

const num = (
  key: string,
  code: string,
  label: string,
  min: number,
  max: number,
  step: number,
  def: number,
  unit = '',
  help = '',
): NumberParam => ({ kind: 'number', key, code, label, min, max, step, default: def, unit, help })

const bool = (key: string, code: string, label: string, def: boolean, help = ''): SwitchParam => ({
  kind: 'switch', key, code, label, default: def, help,
})

export const PEOPLE_BASE_CARD = {
  code: '__people_base__',
  name: '人员底座',
  minor: 1,
  note: '生产 PeopleMethod · people 640×384 / people_big 832×480 · 所有算法共用',
  desc: '人形检测是所有属性/行为算法的底座；该阈值同时用于人形蓝框、裁剪准入和人数统计。',
  params: [
    num('people_conf', 'threshold_for_people', '人员检测阈值', 0.05, 0.95, 0.01, 0.75, '',
      '人形底座基础检出/裁剪阈值；生产任务常配 0.8/0.85，参考实现默认 0.75。'),
    bool('people_deep', 'enable_people_deep_mode', '大分辨率人员检测', true,
      '对应生产 enable_people_deep_mode：画面宽 <2500 时用 people_big 做 2×2 分块；1920~2499 再叠一次整帧。'),
    num('max_crop_persons', 'max_crop_persons', '最多裁剪人数', 1, 12, 1, 4, '人',
      '每轮最多对几个最大的人形框做属性/行为分类，控制算力。'),
    num('detect_interval_ms', 'detect_interval_ms', '检测间隔', 50, 1000, 10, 300, '毫秒',
      '两次算法检测之间的最小间隔；越小越流畅，越吃 TPU。'),
  ] as AlgoParam[],
}

export const ALGO_CATALOG: AlgoCardDef[] = [
  {
    code: 'vest',
    name: '反光衣检测',
    minor: 5,
    note: '生产 minor 5 · helmet 4 头分类器 out0 · 整人框（不做顶部裁剪） · alpha=1/255',
    desc: '检测画面中的人有没有穿反光背心；对整人框分类，未穿的人框会变红报警。',
    // 2026-12-29 (iteration 137): 对齐 aibox-model-web v0.5.1 —— 反光衣固定整人框，
    // 不再暴露 crop_ratio 参数（旧 DB/任务配置值由 C++ 忽略）。
    params: [
      num('conf_thresh', 'helmet_3cls_no_vest_threshold', '未穿阈值', 0.05, 0.99, 0.01, 0.70, '',
        'out0 的“未穿反光衣”概率超过该值判为未穿；alpha=1/255 下未穿 0.88~0.92、穿反光衣 0.09~0.15。'),
      num('nms_thresh', 'nms_thresh', 'NMS 阈值', 0.10, 0.95, 0.01, 0.70),
      num('exceed_num', 'exceed_num', '触发人数', 1, 30, 1, 1, '人'),
      num('keep_sec', 'helmet_3cls_no_vest_sec', '持续确认', 0, 30, 0.5, 5.0, '秒'),
      num('repeat_sec', 'helmet_3cls_no_vest_alarm_sec', '上报间隔', 0, 600, 5, 30.0, '秒'),
    ],
  },
  {
    code: 'helmet_v3',
    name: '安全帽检测 V3',
    minor: 195,
    note: '生产 minor 195 · minor_helmet.bmodel · 256×256 · YOLOv10 · alpha=1/255',
    desc: '先用人形底座找人，再对整个人形框外扩 114% 跑 V3 头检测；跟踪框用人形框，画框用模型输出的人头框。',
    params: [
      num('conf_thresh', 'helmet_det_threshold', '戴帽阈值', 0.05, 0.99, 0.01, 0.50, '',
        'class1=安全帽 的概率达到该值，画蓝色头框；未戴头按 class0 阈值单独判断。'),
      num('conf_no_helmet', 'no_helmet_det_threshold', '未戴阈值', 0.05, 0.99, 0.01, 0.60, '',
        'class0=未戴安全帽 的概率达到该值才判违规；生产配 0.7。'),
      num('crop_expand', 'crop_expand', '裁剪外扩', 1.00, 1.50, 0.01, 1.14, '倍',
        'V3 boxesCropPolicy：把父级人形框整体外扩 114% 再送模型。'),
      num('nms_thresh', 'nms_thresh', 'NMS 阈值', 0.10, 0.95, 0.01, 0.70, '',
        'V3 逐行扫描取最大值，该值只做配置保留（与参考实现一致）。'),
      num('exceed_num', 'exceed_num', '触发人数', 1, 30, 1, 1, '人'),
      num('keep_sec', 'helmet_v3_keep_no_sec', '持续确认', 0, 30, 0.5, 5.0, '秒'),
      num('repeat_sec', 'helmet_v3_repeat_sec', '上报间隔', 0, 600, 5, 0.0, '秒'),
    ],
  },
  {
    code: 'helmet',
    name: '安全帽检测（旧 4 类）',
    minor: 5,
    note: '生产 minor 5 · helmet.bmodel · 224×224 · 4 头分类器 out1 · alpha=1/255',
    desc: '生产 207.46 现有 NoHelmet 告警的实际来源：先由人员检测找人，再截取人形框顶部 70% 分类；低于阈值会用整人框再判一次。',
    // 2026-12-11 (iteration 102): the reference (algorithms.py) exposes exactly
    // these six keys for the old 4-class helmet, so the DB rows and the task
    // valueConfig use the same codes as aibox-model-web (conf_thresh = the
    // 未佩戴阈值, keep_sec / repeat_sec instead of helmet_3cls_*).
    params: [
      num('conf_thresh', 'conf_thresh', '未佩戴阈值', 0.05, 0.99, 0.01, 0.80, '',
        'out1 的 class0“未佩戴安全帽”概率阈值；生产 table_threshold 里是 0.8。'),
      num('nms_thresh', 'nms_thresh', 'NMS 阈值', 0.10, 0.95, 0.01, 0.70),
      num('exceed_num', 'exceed_num', '触发人数', 1, 30, 1, 1, '人'),
      num('keep_sec', 'keep_sec', '持续确认', 0, 30, 0.5, 5.0, '秒'),
      num('repeat_sec', 'repeat_sec', '上报间隔', 0, 600, 5, 30.0, '秒'),
      num('crop_ratio', 'crop_ratio', '裁剪比例', 0.30, 1.00, 0.05, 0.70, '',
        '从人形框顶部截取的高度比例；顶部裁剪低于阈值时用整人框再算一次取最大。'),
    ],
  },
  {
    code: 'smoking_call',
    name: '抽烟打电话检测',
    minor: 4,
    note: '生产 minor 4 · behavior.bmodel · 256×256 · YOLOv10 5 类',
    desc: '在人的上半身裁剪里识别抽烟 / 打电话 / 玩手机三种行为。',
    // 2026-12-12 (iteration 105): five PART-class thresholds (Phone/Hand/Mouth/
    // Call/Smoke) + cigarette size + NMS + the three confirm durations + the
    // three switches, exactly the reference parameter list for minor 4.  The
    // old card exposed conf_thresh / exceed_num (which the behaviour branch
    // does not even use) and only three of the five class thresholds.
    params: [
      num('phone_thresh', 'people_phone_threshold', '玩手机阈值', 0.05, 0.99, 0.01, 0.32, '',
        '模型 class0=Phone 的概率阈值（生产 people_phone_threshold 0.32）。'),
      num('hand_thresh', 'people_hand_threshold', '手部阈值', 0.05, 0.99, 0.01, 0.33, '',
        '模型 class1=Hand 的概率阈值（生产 people_hand_threshold 0.33）。'),
      num('mouth_thresh', 'people_mouth_threshold', '嘴部阈值', 0.05, 0.99, 0.01, 0.34, '',
        '模型 class2=Mouth 的概率阈值（生产 people_mouth_threshold 0.34）。'),
      num('calling_thresh', 'people_call_threshold', '打电话阈值', 0.05, 0.99, 0.01, 0.31, '',
        '模型 class3=Call 的概率阈值（生产 people_call_threshold 0.31）。'),
      num('smoking_thresh', 'people_ciga_threshold', '抽烟阈值', 0.05, 0.99, 0.01, 0.30, '',
        '模型 class4=Smoke(烟头) 的概率阈值（生产 people_ciga_threshold 0.30）。'),
      num('cigarette_size_percent', 'cigarette_size_percent', '烟头尺寸上限', 0.01, 1.00, 0.01, 0.15, '',
        '烟头框对角线 / 画面宽度 > 该值判为误检并过滤（生产 0.15）。'),
      num('nms_thresh', 'nms_thresh', 'NMS 阈值', 0.10, 0.95, 0.01, 0.70, '',
        '同类行为框的 NMS 阈值。'),
      num('smoking_keep_sec', 'smoking_max_sec', '抽烟确认时长', 0, 60, 0.5, 1.0, '秒',
        '持续抽烟多少秒后红框（生产行为算法固定 1 秒）。'),
      num('calling_keep_sec', 'calling_max_sec', '打电话确认时长', 0, 60, 0.5, 10.0, '秒',
        '生产 calling_max_sec=10。'),
      num('playing_keep_sec', 'playing_max_sec', '玩手机确认时长', 0, 60, 0.5, 10.0, '秒',
        '生产 playing_max_sec=10。'),
      num('repeat_sec', 'repeat_sec', '上报间隔', 0, 600, 5, 0.0, '秒',
        '0 = 每个目标只报一次。'),
      bool('enable_smoking', 'behavior_enable_smoking', '启用抽烟检测', true),
      bool('enable_calling', 'behavior_enable_calling', '启用打电话检测', true),
      bool('enable_playing', 'behavior_enable_playing', '启用玩手机检测', true),
    ],
  },
  {
    code: 'boat_life_jacket',
    name: '船舶-救生衣检测',
    minor: 152,
    note: '生产 minor 152 · boat_life_jacket.bmodel · 256×256 · YOLOv8 6 类',
    desc: '判断船上/水边的人有没有穿救生衣；未穿的人框变红报警。',
    params: [
      num('jacket_thresh', 'safety_jacket_threshold', '救生衣检测阈值', 0.01, 0.99, 0.01, 0.05, '',
        '只保留生产的一个阈值：class0/2/4 救生衣类的检出阈值；生产 UI 的“救生衣检测阈值”就是这个语义。'),
      num('exceed_num', 'exceed_num', '触发人数', 1, 30, 1, 1, '人'),
      num('keep_sec', 'safety_jacket_duration_sec', '持续确认', 0, 30, 0.5, 5.0, '秒'),
      num('repeat_sec', 'safety_jacket_alarm_sec', '上报间隔', 0, 600, 5, 30.0, '秒'),
    ],
  },
  {
    code: 'people_gather',
    name: '人员聚集',
    minor: 224,
    note: '生产 PeopleMethod minor 224 · people.bmodel 640×384 · 人形聚类',
    desc: '用人形底座检测人；每个人形框按聚集框扩展比例扩成正方形候选区，候选区互相重叠的人归为一组；一组人数达到聚集人数阈值时，整组只画一个红色聚集框（不再把每个人形框都标成人员聚集）。',
    // 2026-12-11 (iteration 103): the card is rendered from this catalog, not
    // from the .NET rows, so it still showed 置信度/NMS/触发人数/持续确认 3s/
    // 上报间隔 0 while the DB and the reference use the cluster parameter set.
    // aibox-model-web exposes exactly these four keys for minor 224.
    params: [
      num('cluster_people_threshold', 'cluster_people_threshold', '聚集人数阈值', 1, 30, 1, 3, '人',
        '同一聚集组内至少几个人才输出聚集框。'),
      num('cluster_width_expand_ratio', 'cluster_width_expand_ratio', '聚集框扩展比例', 1.0, 5.0, 0.1, 2.5, '倍',
        '每个人形框按“宽×该比例”扩成正方形候选区（x 居中、y 取人形框顶）；候选区重叠即归为一组。'),
      num('keep_sec', 'keep_sec', '持续确认', 0, 30, 0.5, 5.0, '秒',
        '聚集组连续存在多少秒后由蓝框变红框。'),
      num('repeat_sec', 'repeat_sec', '上报间隔', 0, 600, 5, 30.0, '秒',
        '同一聚集组两次上报的最小间隔。'),
    ],
  },
  {
    code: 'crowd_head',
    name: '人员聚集（密度图）',
    minor: 224,
    note: '生产 crowd 插件 · 640×384 · 双热力图头 · 实验',
    desc: '用 crowd 热力图模型估计人群密度，输出人头位置；实验模式。',
    params: [
      num('conf_thresh', 'conf_thresh', '人头热力阈值', 0.05, 0.99, 0.01, 0.50, '',
        '逐点 softmax 后第二类（人头）的概率阈值；盒子用 0.5。'),
      num('nms_thresh', 'nms_thresh', 'NMS 阈值', 0.10, 0.95, 0.01, 0.20),
      num('exceed_num', 'exceed_num', '触发人数', 1, 30, 1, 1, '人'),
      num('keep_sec', 'keep_sec', '持续确认', 0, 30, 0.5, 3.0, '秒'),
      num('repeat_sec', 'repeat_sec', '上报间隔', 0, 600, 5, 0.0, '秒'),
    ],
  },
]

export const ALGO_CATALOG_BY_CODE = new Map(ALGO_CATALOG.map(a => [a.code, a]))

// 人数监控（人头）已从 aidetect 删除，界面也不再展示。
export const REMOVED_ALGO_CODES = new Set(['head_count', 'head'])

export const PEOPLE_BASE_FIELDS = PEOPLE_BASE_CARD.params.map(p => ({ key: p.key, code: p.code }))

export function paramDefault(p: AlgoParam): number | boolean {
  return p.default
}
