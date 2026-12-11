<script setup lang="ts">
// 算法配置卡片面板 —— 对齐 test/aibox-model-web 的“一个算法一个专栏 + 人员底座”
// 布局：顶部人员底座参数，下面每个算法一张卡片（启用开关 / 参数折叠 / 滑杆+数字输入）。
// 参数目录见 constants/algoConfigCatalog.ts；保存时按 aidetect 的 code 生成 valueConfig。
import { computed, reactive, ref, watch } from 'vue'
import {
  ALGO_CATALOG,
  ALGO_CATALOG_BY_CODE,
  PEOPLE_BASE_CARD,
  REMOVED_ALGO_CODES,
  type AlgoCardDef,
  type AlgoParam,
} from '@/constants/algoConfigCatalog'

interface AlgoOption {
  id: string
  name: string
  authorizationStatus?: number
}

interface SavedAlgo {
  algoId: string
  algoName?: string
  valueConfig?: any[]
}

interface CardState {
  def: AlgoCardDef
  id: string
  enabled: boolean
  values: Record<string, number | boolean>
  /** DB 行：code -> {configId,name,valueType,remark} */
  dbRows: Record<string, any>
}

interface LegacyCardState {
  id: string
  name: string
  enabled: boolean
  rows: any[]
  values: Record<string, string>
}

const props = defineProps<{
  algos: AlgoOption[]
  taskAlgo?: SavedAlgo[] | null
}>()

const selected = defineModel<string[]>('selected', { default: () => [] })

const cards = ref<CardState[]>([])
const legacyCards = ref<LegacyCardState[]>([])
const people = reactive<Record<string, number | boolean>>({})
const peopleDbRows = ref<Record<string, any>>({})
const dbCache = new Map<string, any[]>()
const loadedDb = ref(false)
const dirty = ref(false)

const visibleAlgos = computed(() => (props.algos || []).filter(a => a.id))

const selectedSet = computed(() => new Set(selected.value || []))

// Dropdown DTO 只有 Id/Name/Sort，没有 code。这里用「DB 参数特征」反推算法 code
// （比按中文名匹配稳），历史算法再用名称兜底。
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

function inferAlgoCode(name: string, rows: any[]): string {
  const codes = rows.map(r => String(r.code || ''))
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

function savedRowsFor(algoId: string): any[] {
  const t = props.taskAlgo || []
  const hit = t.find(x => x.algoId === algoId)
  return (hit?.valueConfig as any[]) || []
}

function savedByCode(rows: any[]): Map<string, any> {
  return new Map(rows.map(r => [String(r.code || ''), r]))
}

function defaultValueOf(p: AlgoParam): number | boolean {
  return p.default
}

function numberValue(v: any, p: AlgoParam): number {
  const n = Number(v)
  if (!Number.isFinite(n)) return Number(p.default)
  return Math.min(Number((p as any).max), Math.max(Number((p as any).min), n))
}

function fmt(value: number | boolean): string {
  if (typeof value === 'boolean') return value ? '1' : '0'
  return String(value)
}

function normalizeDbRow(c: any): any {
  let meta: any = {}
  if (c?.remark && typeof c.remark === 'string' && c.remark.trim().startsWith('{')) {
    try {
      meta = JSON.parse(c.remark)
    }
    catch {}
  }
  return { ...c, ...meta }
}

async function loadDbRows(algoId: string): Promise<any[]> {
  if (dbCache.has(algoId)) return dbCache.get(algoId)!
  try {
    const [error, res]: any = await utils.tryit(api.algoMode.getAlgoModeGetAlgoModelConfig)({ algoId })
    if (error || !res?.isSuccess) throw error
    const rows = (res.data || []).map(normalizeDbRow)
    dbCache.set(algoId, rows)
    return rows
  }
  catch (e) {
    console.warn('加载算法默认参数失败', algoId, e)
    dbCache.set(algoId, [])
    return []
  }
}

async function rebuild() {
  if (dirty.value && cards.value.length) {
    // 用户已经改过参数，只同步启用状态，不覆盖输入。
    syncEnabled()
    return
  }
  const list = visibleAlgos.value
  const savedAll = props.taskAlgo || []

  // 并行拉取每个算法的 DB 参数行；用参数特征反推 code。
  const rowsById = new Map<string, any[]>()
  await Promise.all(list.map(async (a: any) => {
    rowsById.set(a.id, await loadDbRows(a.id))
  }))
  const byCode = new Map<string, { algo: AlgoOption, id: string, rows: any[] }>()
  const removedIds = new Set<string>()
  list.forEach((a: any) => {
    const rows = rowsById.get(a.id) || []
    const code = inferAlgoCode(a.name, rows)
    if (REMOVED_ALGO_CODES.has(code)) removedIds.add(a.id)
    if (code && !byCode.has(code)) byCode.set(code, { algo: a, id: a.id, rows })
  })
  // 人数监控已删除：历史任务里即使勾选也立刻从选择中移除。
  if (selected.value.some(id => removedIds.has(id)))
    selected.value = selected.value.filter(id => !removedIds.has(id))

  const nextCards: CardState[] = []
  const nextLegacy: LegacyCardState[] = []

  // 人员底座：任务里任一算法的 threshold_for_people 等即为当前值。
  let peopleSaved = new Map<string, any>()
  for (const s of savedAll) {
    const m = savedByCode(s.valueConfig || [])
    if (m.has('threshold_for_people')) {
      peopleSaved = m
      break
    }
  }
  for (const p of PEOPLE_BASE_CARD.params) {
    const s = peopleSaved.get(p.code)
    if (s) people[p.key] = p.kind === 'switch' ? (String(s.configValue) === '1' || String(s.configValue) === 'true') : numberValue(s.configValue, p)
    else people[p.key] = defaultValueOf(p)
  }

  // 算法卡片：按目录顺序 + 后端可用性。
  const peopleDb: Record<string, any> = {}
  for (const def of ALGO_CATALOG) {
    const hit = byCode.get(def.code)
    if (!hit) continue
    const dbMap: Record<string, any> = {}
    hit.rows.forEach((r: any) => { if (r.code) dbMap[String(r.code)] = r })
    // 人员底座 configId 从任一算法里取（code 相同）。
    for (const p of PEOPLE_BASE_CARD.params) {
      if (!peopleDb[p.code] && dbMap[p.code]) peopleDb[p.code] = dbMap[p.code]
    }
    const saved = savedByCode(savedRowsFor(hit.id))
    const values: Record<string, number | boolean> = {}
    for (const p of def.params) {
      const s = saved.get(p.code)
      if (s) values[p.key] = p.kind === 'switch' ? (String(s.configValue) === '1' || String(s.configValue) === 'true') : numberValue(s.configValue, p)
      else values[p.key] = defaultValueOf(p)
    }
    nextCards.push({ def, id: hit.id, enabled: selectedSet.value.has(hit.id), values, dbRows: dbMap })
  }
  peopleDbRows.value = peopleDb
  cards.value = nextCards

  // 已选中的旧算法（不在目录里，例如历史 reflectivejacket）用 DB 参数兜底渲染。
  for (const id of selected.value) {
    if (nextCards.some(c => c.id === id)) continue
    const algo = list.find((a: any) => a.id === id)
    if (!algo) continue
    const rows = await loadDbRows(id)
    const saved = savedByCode(savedRowsFor(id))
    const values: Record<string, string> = {}
    rows.forEach((r: any) => {
      const s = saved.get(String(r.code))
      values[String(r.code)] = String(s?.configValue ?? r.configValue ?? '')
    })
    // DB 有但任务里保存了的额外 code 也保留，避免保存时丢参数。
    saved.forEach((v: any, code: string) => {
      if (!(code in values)) values[code] = String(v.configValue ?? '')
    })
    nextLegacy.push({ id, name: algo.name, enabled: true, rows, values })
  }
  legacyCards.value = nextLegacy
  loadedDb.value = true
  syncEnabled()
}

function syncEnabled() {
  const set = selectedSet.value
  cards.value.forEach((c) => { c.enabled = set.has(c.id) })
  legacyCards.value.forEach((c) => { c.enabled = set.has(c.id) })
}

watch(() => props.algos, () => { rebuild() }, { deep: false })
watch(() => props.taskAlgo, () => { rebuild() }, { deep: false })
watch(selected, () => { syncEnabled() }, { deep: true })
rebuild()

function onToggle(id: string, enabled: boolean) {
  dirty.value = true
  const set = new Set(selected.value || [])
  if (enabled) set.add(id)
  else set.delete(id)
  selected.value = Array.from(set)
  syncEnabled()
}

function markDirty() {
  dirty.value = true
}

function setNumber(card: CardState, p: AlgoParam, v: number | null) {
  if (v === null || !Number.isFinite(Number(v))) return
  card.values[p.key] = numberValue(v, p)
  markDirty()
}

function setNumberPeople(p: AlgoParam, v: number | null) {
  if (v === null || !Number.isFinite(Number(v))) return
  people[p.key] = numberValue(v, p)
  markDirty()
}

function configRow(p: AlgoParam, value: number | boolean, db: Record<string, any>, fallbackName: string) {
  const row = db[p.code] || {}
  return {
    configId: row.configId || row.config_id || '',
    name: row.name || fallbackName,
    remark: typeof row.remark === 'string' ? row.remark : null,
    code: p.code,
    configValue: fmt(value),
    valueType: p.kind === 'switch' ? 'switch' : 'input-number',
  }
}

function collect(): { algoId: string, valueConfig: any[] }[] {
  const out: { algoId: string, valueConfig: any[] }[] = []
  for (const id of selected.value) {
    const card = cards.value.find(c => c.id === id)
    if (card) {
      const valueConfig: any[] = []
      // 人员底座参数复制到每个算法（生产任务结构如此，aidetect 取全任务最大值）。
      for (const p of PEOPLE_BASE_CARD.params)
        valueConfig.push(configRow(p, people[p.key] as any, peopleDbRows.value, p.label))
      for (const p of card.def.params)
        valueConfig.push(configRow(p, card.values[p.key] as any, card.dbRows, p.label))
      out.push({ algoId: id, valueConfig })
      continue
    }
    const legacy = legacyCards.value.find(c => c.id === id)
    if (legacy) {
      out.push({
        algoId: id,
        valueConfig: legacy.rows.map((r: any) => ({
          configId: r.configId || '',
          name: r.name || r.code,
          remark: typeof r.remark === 'string' ? r.remark : null,
          code: r.code,
          configValue: String(legacy.values[String(r.code)] ?? r.configValue ?? ''),
          valueType: r.valueType || 'input-number',
        })),
      })
    }
  }
  return out
}

defineExpose({ collect, rebuild })

const cardGridClass = 'algo-card-grid'
</script>

<template>
  <div class="algo-config-wrap">
    <!-- 人员底座：所有算法共用，固定在最上方 -->
    <section class="algo-base-card">
      <header class="algo-head">
        <div class="algo-title">
          <div class="line1">
            <b>{{ PEOPLE_BASE_CARD.name }}</b>
            <span class="badge">minor {{ PEOPLE_BASE_CARD.minor }}</span>
            <span class="base-tag">所有算法共用</span>
          </div>
          <small>{{ PEOPLE_BASE_CARD.note }}</small>
        </div>
      </header>
      <p class="algo-desc">
        {{ PEOPLE_BASE_CARD.desc }}
      </p>
      <div class="algo-params base-params">
        <div
          v-for="p in PEOPLE_BASE_CARD.params"
          :key="p.key"
          class="param-row"
          :title="p.help || ''"
        >
          <span class="p-label">{{ p.label }}</span>
          <template v-if="p.kind === 'number'">
            <n-slider
              :value="Number(people[p.key])"
              :min="p.min"
              :max="p.max"
              :step="p.step"
              :tooltip="false"
              class="p-slider"
              @update:value="v => setNumberPeople(p, v)"
            />
            <n-input-number
              :value="Number(people[p.key])"
              :min="p.min"
              :max="p.max"
              :step="p.step"
              :precision="p.step < 1 ? 2 : 0"
              size="small"
              class="p-num"
              @update:value="v => setNumberPeople(p, v)"
            />
            <span class="p-unit">{{ p.unit }}</span>
          </template>
          <template v-else>
            <div class="p-switch">
              <n-switch
                :value="Boolean(people[p.key])"
                @update:value="v => { people[p.key] = v; markDirty() }"
              />
            </div>
          </template>
        </div>
      </div>
    </section>

    <!-- 每个算法一个专栏 -->
    <div :class="cardGridClass">
      <section
        v-for="card in cards"
        :key="card.id"
        class="algo-card"
        :class="{ disabled: !card.enabled }"
      >
        <header class="algo-head">
          <n-switch
            :value="card.enabled"
            size="small"
            @update:value="v => onToggle(card.id, v)"
          />
          <div class="algo-title">
            <div class="line1">
              <b>{{ card.def.name }}</b>
              <span class="badge">minor {{ card.def.minor }}</span>
            </div>
            <small>{{ card.def.note }}</small>
          </div>
        </header>
        <p class="algo-desc" :title="card.def.desc">
          {{ card.def.desc }}
        </p>
        <details class="algo-details" :open="card.enabled">
          <summary>参数</summary>
          <div class="algo-params">
            <div
              v-for="p in card.def.params"
              :key="p.key"
              class="param-row"
              :title="p.help || ''"
            >
              <span class="p-label">{{ p.label }}</span>
              <template v-if="p.kind === 'number'">
                <n-slider
                  :value="Number(card.values[p.key])"
                  :min="p.min"
                  :max="p.max"
                  :step="p.step"
                  :tooltip="false"
                  class="p-slider"
                  @update:value="v => setNumber(card, p, v)"
                />
                <n-input-number
                  :value="Number(card.values[p.key])"
                  :min="p.min"
                  :max="p.max"
                  :step="p.step"
                  :precision="p.step < 1 ? 2 : 0"
                  size="small"
                  class="p-num"
                  @update:value="v => setNumber(card, p, v)"
                />
                <span class="p-unit">{{ p.unit }}</span>
              </template>
              <template v-else>
                <div class="p-switch">
                  <n-switch
                    :value="Boolean(card.values[p.key])"
                    @update:value="v => { card.values[p.key] = v; markDirty() }"
                  />
                </div>
              </template>
            </div>
          </div>
        </details>
      </section>

      <!-- 历史算法（不在对齐目录里）仍可编辑，避免老任务丢参数 -->
      <section
        v-for="card in legacyCards"
        :key="card.id"
        class="algo-card"
        :class="{ disabled: !card.enabled }"
      >
        <header class="algo-head">
          <n-switch
            :value="card.enabled"
            size="small"
            @update:value="v => onToggle(card.id, v)"
          />
          <div class="algo-title">
            <div class="line1">
              <b>{{ card.name }}</b>
              <span class="badge">历史算法</span>
            </div>
            <small>不在 aibox-model-web 对齐目录中；参数按数据库定义渲染</small>
          </div>
        </header>
        <details class="algo-details" :open="card.enabled">
          <summary>参数</summary>
          <div class="algo-params">
            <div
              v-for="row in card.rows"
              :key="row.code"
              class="param-row"
              :title="row.remark || ''"
            >
              <span class="p-label">{{ row.name || row.code }}</span>
              <template v-if="row.valueType === 'switch'">
                <div class="p-switch">
                  <n-switch
                    v-model:value="card.values[String(row.code)]"
                    :checked-value="'1'"
                    :unchecked-value="'0'"
                    @update:value="markDirty"
                  />
                </div>
              </template>
              <template v-else>
                <n-input
                  v-model:value="card.values[String(row.code)]"
                  size="small"
                  class="p-num"
                  @update:value="markDirty"
                />
              </template>
            </div>
          </div>
        </details>
      </section>
    </div>

    <div v-if="!cards.length && !legacyCards.length" class="algo-empty">
      暂无可配置算法
    </div>
  </div>
</template>

<style scoped lang="scss">
.algo-config-wrap {
  display: flex;
  flex-direction: column;
  gap: 16px;
}

.algo-base-card,
.algo-card {
  border: 1px solid rgba(64, 158, 255, 0.25);
  border-radius: 10px;
  background: rgba(8, 22, 52, 0.72);
  padding: 14px 18px 12px;
  box-shadow: inset 0 0 24px rgba(20, 70, 160, 0.12);
}

.algo-base-card {
  border-color: rgba(0, 210, 255, 0.45);
  background: linear-gradient(180deg, rgba(9, 40, 86, 0.85), rgba(8, 22, 52, 0.72));
}

.algo-card.disabled {
  opacity: 0.55;
}

.algo-head {
  display: flex;
  align-items: flex-start;
  gap: 12px;
}

.base-tag {
  margin-left: 8px;
  padding: 1px 8px;
  border-radius: 10px;
  font-size: 12px;
  color: #00d2ff;
  border: 1px solid rgba(0, 210, 255, 0.5);
}

.algo-title .line1 {
  display: flex;
  align-items: center;
  gap: 8px;
}

.algo-title b {
  font-size: 16px;
  color: #fff;
  font-weight: 600;
}

.algo-title small {
  display: block;
  margin-top: 2px;
  color: rgba(255, 255, 255, 0.55);
  font-size: 12px;
}

.badge {
  padding: 1px 8px;
  border-radius: 10px;
  font-size: 12px;
  color: #7ecbff;
  background: rgba(64, 158, 255, 0.14);
  border: 1px solid rgba(64, 158, 255, 0.25);
}

.algo-desc {
  margin: 8px 0 2px;
  color: rgba(255, 255, 255, 0.6);
  font-size: 12px;
  line-height: 1.5;
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
}

.algo-details {
  margin-top: 6px;

  summary {
    cursor: pointer;
    color: #7ecbff;
    font-size: 12px;
    user-select: none;
    padding: 4px 0;
  }
}

.algo-params {
  display: grid;
  grid-template-columns: 1fr;
  gap: 6px;
  padding-top: 4px;
}

.algo-card-grid {
  display: grid;
  grid-template-columns: repeat(auto-fit, minmax(680px, 1fr));
  gap: 16px;
}

.param-row {
  display: grid;
  grid-template-columns: 92px 1fr 104px 34px;
  align-items: center;
  gap: 10px;
  min-height: 34px;
}

.base-params .param-row {
  grid-template-columns: 122px 1fr 104px 34px;
}

.p-label {
  color: rgba(255, 255, 255, 0.82);
  font-size: 13px;
  white-space: nowrap;
  overflow: hidden;
  text-overflow: ellipsis;
}

.p-slider {
  min-width: 120px;
}

.p-num {
  width: 104px;
}

.p-unit {
  color: rgba(255, 255, 255, 0.45);
  font-size: 12px;
}

.p-switch {
  grid-column: 2 / span 3;
  display: flex;
  justify-content: flex-start;
}

.algo-empty {
  padding: 24px;
  text-align: center;
  color: rgba(255, 255, 255, 0.5);
}

:deep(.n-slider) {
  --n-rail-color: rgba(255, 255, 255, 0.16);
  --n-fill-color: #00b8ff;
}

:deep(.n-input-number),
:deep(.n-input) {
  --n-color: rgba(4, 16, 40, 0.8);
}
</style>
