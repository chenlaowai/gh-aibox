// .NET 的算法下拉 DTO 只有 Id/Name/Sort，没有 code。这里用「DB 参数特征」反推
// aidetect 使用的算法 code（比按中文名匹配稳），历史算法再用名称兜底。
// 任务编辑页 AlgoConfigCards 与「其他配置-阈值配置」共用这一份推断逻辑。
const LEGACY_NAME_CODE: Record<string, string> = {
  '人员检测_our': 'person',
  '反光衣检测(常规)_our': 'reflectivejacket',
  '反光衣检测（常规）_our': 'reflectivejacket',
  '安全帽检测_our': 'safetyhelmet',
  '抽烟检测_our': 'cigarette',
  '救生衣检测_our': 'lifejacket',
  '反光衣检测(空对地)_our': 'reflectivejacket_sky',
  '反光衣检测（空对地）_our': 'reflectivejacket_sky',
  '人数监控（人头）': 'head_count',
  '人数监控(人头)': 'head_count',
  // 2026-12-11: the old 4-class helmet now uses the reference parameter codes
  // (conf_thresh / keep_sec / repeat_sec), so the helmet_3cls_no_helmet* probe
  // below no longer matches and the card vanished from 编辑任务.  Match by the
  // .NET name (the dropdown has no code field) as a stable fallback.
  '安全帽检测': 'helmet',
}

export function inferAlgoCode(name: string, rows: any[]): string {
  const codes = (rows || []).map(r => String(r.code || ''))
  const has = (re: RegExp) => codes.some(c => re.test(c))
  if (has(/^safety_jacket_/)) return 'boat_life_jacket'
  if (has(/^helmet_v3/) || codes.includes('no_helmet_det_threshold') || codes.includes('helmet_det_threshold')) return 'helmet_v3'
  if (has(/^helmet_3cls_no_vest/)) return 'vest'
  if (has(/^helmet_3cls_no_helmet/)) return 'helmet'
  // Old 4-class helmet with the reference codes: conf/nms/exceed + keep_sec +
  // repeat_sec + crop_ratio (vest carries helmet_3cls_no_vest_* and is matched
  // above, helmet_v3 carries helmet_v3_* / *_det_threshold and is matched
  // earlier as well).
  if (codes.includes('crop_ratio') && codes.includes('conf_thresh') &&
      !has(/^helmet_v3/) && !has(/^safety_jacket_/))
    return 'helmet'
  if (has(/^behavior_enable/) || has(/^people_ciga/) || codes.includes('calling_max_sec')) return 'smoking_call'
  if (has(/^cluster_/)) return 'people_gather'
  if (has(/^crowd_/)) return 'crowd_head'
  if (codes.includes('threshold_for_people') && codes.includes('exceed_num') && codes.includes('conf_thresh') && codes.length <= 3) {
    // 仅 people 底座参数的老算法不单独成卡（由人员底座卡片承载）。
    return ''
  }
  return LEGACY_NAME_CODE[name] || ''
}
