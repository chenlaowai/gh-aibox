<script setup lang="ts">
// 2026-12-17 (v1.4.76): 「其他配置-阈值配置」重构。
// 原表把所有参数塞进一张表、一律按数值 0~100 编辑，跟新任务页的算法参数（5 类阈值、
// 3 个行为开关、人员底座、持续时长等）已经对不上。现在按「人员底座 + 每个算法一张
// 卡片」展示算法配置目录（algoConfigCatalog.ts）里的全部可配置参数，数值用数字输入、
// 开关用 switch，并编辑 tb_algo_config 的 config_value；新开任务未保存过参数时
// AlgoConfigCards 会直接取这里的值作为初值。
import { computed, onMounted, ref } from 'vue'
import {
  ALGO_CATALOG,
  ALGO_CATALOG_BY_CODE,
  PEOPLE_BASE_CARD,
  type AlgoCardDef,
  type AlgoParam,
} from '@/constants/algoConfigCatalog'
import { inferAlgoCode } from '@/constants/algoCode'

interface ParamState {
  code: string
  label: string
  kind: 'number' | 'switch'
  help: string
  unit: string
  min?: number
  max?: number
  step?: number
  value: number | boolean
  original: number | boolean
  rowIds: string[]
  rowName: string
}

interface AlgoPanel {
  code: string
  id: string
  name: string
  def: AlgoCardDef
  params: ParamState[]
}

interface ChangeItem {
  rowId: string
  code: string
  value: string
  owner: string
}

const loading = ref(true)
const saving = ref(false)
const peopleParams = ref<ParamState[]>([])
const algoPanels = ref<AlgoPanel[]>([])

function boolValue(v: any): boolean {
  return ['1', '1.0', 'true', 'True'].includes(String(v))
}

function parseValue(p: AlgoParam, raw: any): number | boolean {
  if (p.kind === 'switch')
    return boolValue(raw)
  const n = Number(raw)
  return Number.isFinite(n) ? n : Number(p.default)
}

function makeParam(p: AlgoParam, rows: any[]): ParamState {
  const first = rows[0]
  const value = first ? parseValue(p, first.configValue) : p.default
  return {
    code: p.code,
    label: p.label,
    kind: p.kind,
    help: p.help || '',
    unit: (p as any).unit || '',
    min: (p as any).min,
    max: (p as any).max,
    step: (p as any).step,
    value,
    original: value,
    rowIds: rows.map(r => String(r.configId || r.config_id || r.id || '')).filter(Boolean),
    rowName: String(first?.name || p.label),
  }
}

function sameValue(a: number | boolean, b: number | boolean): boolean {
  if (typeof a === 'boolean' || typeof b === 'boolean')
    return Boolean(a) === Boolean(b)
  return Math.abs(Number(a) - Number(b)) < 1e-9
}

function isDirty(p: ParamState): boolean {
  return !sameValue(p.value, p.original)
}

function fmtValue(p: ParamState): string {
  if (p.kind === 'switch')
    return p.value ? '1' : '0'
  return String(p.value)
}

async function load() {
  loading.value = true
  try {
    const [eA, rA]: any = await utils.tryit(api.algoMode.getAlgoModeGetAlgoModeDropdown)()
    const algos: any[] = (!eA && rA?.isSuccess ? (rA.data || []) : [])
    const rowsByAlgo = new Map<string, any[]>()
    await Promise.all(algos.map(async (a: any) => {
      try {
        const [eR, rR]: any = await utils.tryit(api.algoMode.getAlgoModeGetAlgoModelConfig)({ algoId: a.id })
        rowsByAlgo.set(a.id, (!eR && rR?.isSuccess ? (rR.data || []) : []))
      }
      catch {
        rowsByAlgo.set(a.id, [])
      }
    }))

    // 人员底座（所有算法共用）：每个 code 收集所有算法的 rowId，保存时一起更新。
    const baseRows: Record<string, any[]> = {}
    for (const a of algos) {
      for (const r of rowsByAlgo.get(a.id) || []) {
        const code = String(r.code || '')
        if (PEOPLE_BASE_CARD.params.some(p => p.code === code))
          (baseRows[code] ||= []).push(r)
      }
    }
    peopleParams.value = PEOPLE_BASE_CARD.params.map(p => makeParam(p, baseRows[p.code] || []))

    // 算法卡片：按目录顺序，用参数特征反推 code（与任务编辑页同一套逻辑）。
    const byCode = new Map<string, { algo: any, rows: any[] }>()
    for (const a of algos) {
      const rows = rowsByAlgo.get(a.id) || []
      const code = inferAlgoCode(a.name, rows)
      if (code && ALGO_CATALOG_BY_CODE.has(code) && !byCode.has(code))
        byCode.set(code, { algo: a, rows })
    }
    const panels: AlgoPanel[] = []
    for (const def of ALGO_CATALOG) {
      const hit = byCode.get(def.code)
      if (!hit)
        continue
      const map: Record<string, any> = {}
      for (const r of hit.rows) {
        if (r.code)
          map[String(r.code)] = r
      }
      panels.push({
        code: def.code,
        id: String(hit.algo.id),
        name: hit.algo.name,
        def,
        params: def.params.map(p => makeParam(p, map[p.code] ? [map[p.code]] : [])),
      })
    }
    algoPanels.value = panels
  }
  catch (error) {
    console.error('加载阈值配置失败', error)
  }
  finally {
    loading.value = false
  }
}

const changes = computed<ChangeItem[]>(() => {
  const out: ChangeItem[] = []
  const visit = (params: ParamState[], owner: string) => {
    for (const p of params) {
      if (!isDirty(p))
        continue
      for (const rowId of p.rowIds)
        out.push({ rowId, code: p.code, value: fmtValue(p), owner })
    }
  }
  visit(peopleParams.value, '人员底座')
  for (const panel of algoPanels.value)
    visit(panel.params, panel.name)
  return out
})

const missingRows = computed(() => {
  const out: string[] = []
  const visit = (params: ParamState[], owner: string) => {
    for (const p of params) {
      if (!p.rowIds.length)
        out.push(`${owner} / ${p.label}`)
    }
  }
  visit(peopleParams.value, '人员底座')
  for (const panel of algoPanels.value)
    visit(panel.params, panel.name)
  return out
})

function onNumber(p: ParamState, v: number | null) {
  if (v === null || !Number.isFinite(Number(v)))
    return
  let n = Number(v)
  if (p.min !== undefined)
    n = Math.max(Number(p.min), n)
  if (p.max !== undefined)
    n = Math.min(Number(p.max), n)
  p.value = n
}

function onSwitch(p: ParamState, v: boolean) {
  p.value = v
}

function resetPanel(params: ParamState[]) {
  for (const p of params)
    p.value = p.default
}

function undoAll() {
  for (const p of peopleParams.value)
    p.value = p.original
  for (const panel of algoPanels.value) {
    for (const p of panel.params)
      p.value = p.original
  }
}

async function saveAll() {
  if (!changes.value.length || saving.value)
    return
  if (missingRows.value.length) {
    window.$message.warning(`有 ${missingRows.value.length} 个参数在阈值配置表里缺少数据行，无法保存`)
    return
  }
  saving.value = true
  let ok = 0
  let fail = 0
  for (const ch of changes.value) {
    try {
      const [e, r]: any = await utils.tryit(api.algoConfig.putAlgoConfigUpdateAlgoConfig)({
        id: ch.rowId,
        configValue: ch.value,
      })
      if (e || !r?.isSuccess)
        fail++
      else
        ok++
    }
    catch {
      fail++
    }
  }
  saving.value = false
  if (ok)
    window.$message.success(`保存成功 ${ok} 项`)
  if (fail)
    window.$message.error(`保存失败 ${fail} 项`)
  await load()
}

onMounted(() => {
  void load()
})
</script>

<template>
  <div class="threshold-config">
    <div class="th-toolbar">
      <div class="th-tip">
        这里配置每个算法可配置参数的<strong>初始值</strong>（人员底座 + 各算法参数）；新开任务时算法配置会默认取这里的值。修改后点击“保存修改”。
      </div>
      <div class="th-actions">
        <n-button size="small" :disabled="saving || !changes.length" @click="undoAll">
          撤销修改
        </n-button>
        <n-button type="info" size="small" :loading="saving" :disabled="!changes.length" @click="saveAll">
          保存修改（{{ changes.length }}）
        </n-button>
      </div>
    </div>

    <div v-if="missingRows.length" class="th-warn">
      阈值配置表缺少以下参数的数据行（可能被删除）：{{ missingRows.join('、') }}
    </div>

    <div v-if="loading" class="th-empty">
      加载中…
    </div>
    <template v-else>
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
          <n-button size="tiny" quaternary type="primary" @click="resetPanel(peopleParams)">
            恢复默认
          </n-button>
        </header>
        <p class="algo-desc" :title="PEOPLE_BASE_CARD.desc">
          {{ PEOPLE_BASE_CARD.desc }}
        </p>
        <div class="algo-params">
          <div v-for="p in peopleParams" :key="p.code" class="param-row">
            <div class="p-head">
              <span class="p-label">{{ p.label }}</span>
              <span class="p-code">{{ p.code }}</span>
              <span v-if="isDirty(p)" class="p-dirty">已修改</span>
            </div>
            <div class="p-control">
              <template v-if="p.kind === 'number'">
                <n-input-number
                  :value="Number(p.value)"
                  :min="p.min"
                  :max="p.max"
                  :step="p.step"
                  :precision="(p.step ?? 1) < 1 ? 2 : 0"
                  size="small"
                  class="p-num"
                  @update:value="v => onNumber(p, v)"
                />
                <span class="p-unit">{{ p.unit }}</span>
              </template>
              <template v-else>
                <n-switch :value="Boolean(p.value)" size="small" @update:value="v => onSwitch(p, v)" />
              </template>
            </div>
            <div v-if="p.help" class="p-help">
              {{ p.help }}
            </div>
          </div>
        </div>
      </section>

      <div class="algo-card-grid">
        <section v-for="panel in algoPanels" :key="panel.code" class="algo-card">
          <header class="algo-head">
            <div class="algo-title">
              <div class="line1">
                <b>{{ panel.name }}</b>
                <span class="badge">minor {{ panel.def.minor }}</span>
              </div>
              <small>{{ panel.def.note }}</small>
            </div>
            <n-button size="tiny" quaternary type="primary" @click="resetPanel(panel.params)">
              恢复默认
            </n-button>
          </header>
          <p class="algo-desc" :title="panel.def.desc">
            {{ panel.def.desc }}
          </p>
          <div class="algo-params">
            <div v-for="p in panel.params" :key="p.code" class="param-row">
              <div class="p-head">
                <span class="p-label">{{ p.label }}</span>
                <span class="p-code">{{ p.code }}</span>
                <span v-if="isDirty(p)" class="p-dirty">已修改</span>
              </div>
              <div class="p-control">
                <template v-if="p.kind === 'number'">
                  <n-input-number
                    :value="Number(p.value)"
                    :min="p.min"
                    :max="p.max"
                    :step="p.step"
                    :precision="(p.step ?? 1) < 1 ? 2 : 0"
                    size="small"
                    class="p-num"
                    @update:value="v => onNumber(p, v)"
                  />
                  <span class="p-unit">{{ p.unit }}</span>
                </template>
                <template v-else>
                  <n-switch :value="Boolean(p.value)" size="small" @update:value="v => onSwitch(p, v)" />
                </template>
              </div>
              <div v-if="p.help" class="p-help">
                {{ p.help }}
              </div>
            </div>
          </div>
        </section>
      </div>

      <div v-if="!algoPanels.length" class="th-empty">
        暂无可配置算法
      </div>
    </template>
  </div>
</template>

<style scoped lang="scss">
.threshold-config {
  height: 100%;
  overflow-y: auto;
  padding-right: 6px;
  display: flex;
  flex-direction: column;
  gap: 16px;
}

.th-toolbar {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 16px;
}

.th-tip {
  color: rgba(255, 255, 255, 0.6);
  font-size: 12px;
  line-height: 1.6;

  strong {
    color: #00d2ff;
    font-weight: 600;
  }
}

.th-actions {
  display: flex;
  gap: 8px;
  flex-shrink: 0;
}

.th-warn {
  border: 1px solid rgba(240, 160, 32, 0.5);
  border-radius: 8px;
  padding: 8px 12px;
  color: #f0a020;
  font-size: 12px;
  background: rgba(240, 160, 32, 0.08);
}

.th-empty {
  padding: 24px;
  text-align: center;
  color: rgba(255, 255, 255, 0.5);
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

.algo-head {
  display: flex;
  align-items: flex-start;
  justify-content: space-between;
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

.algo-params {
  display: grid;
  grid-template-columns: 1fr;
  gap: 8px;
  padding-top: 6px;
}

.algo-card-grid {
  display: grid;
  grid-template-columns: repeat(auto-fit, minmax(620px, 1fr));
  gap: 16px;
}

.param-row {
  display: grid;
  grid-template-columns: 1fr auto;
  align-items: center;
  gap: 4px 12px;
  padding: 6px 8px;
  border-radius: 6px;
  background: rgba(255, 255, 255, 0.02);
}

.p-head {
  display: flex;
  align-items: center;
  gap: 10px;
  min-width: 0;
}

.p-label {
  color: rgba(255, 255, 255, 0.85);
  font-size: 13px;
  white-space: nowrap;
}

.p-code {
  color: rgba(255, 255, 255, 0.35);
  font-size: 11px;
  font-family: Consolas, Menlo, monospace;
  white-space: nowrap;
  overflow: hidden;
  text-overflow: ellipsis;
}

.p-dirty {
  color: #f0a020;
  font-size: 11px;
  white-space: nowrap;
}

.p-control {
  display: flex;
  align-items: center;
  gap: 6px;
}

.p-num {
  width: 112px;
}

.p-unit {
  color: rgba(255, 255, 255, 0.45);
  font-size: 12px;
  min-width: 18px;
}

.p-help {
  grid-column: 1 / -1;
  color: rgba(255, 255, 255, 0.42);
  font-size: 11px;
  line-height: 1.45;
}

:deep(.n-input-number),
:deep(.n-input) {
  --n-color: rgba(4, 16, 40, 0.8);
}
</style>
