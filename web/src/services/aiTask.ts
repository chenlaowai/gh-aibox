/**
 * 直连 AI 控制端口（9000）的任务热更新触发。
 *
 * 生产盒子的保存请求会通过 handleRemoteMessage -> onTaskArrived ->
 * archiveUpdated 立即把新 TaskArchive 推给运行中的任务。我们保留 2s 轮询
 * 作为兜底，但保存成功后主动调用一次，避免用户等轮询。
 */
export function getAiHttpBase(): string {
  if (import.meta.env.PROD) {
    const protocol = window.location.protocol === 'https:' ? 'https:' : 'http:'
    return `${protocol}//${window.location.hostname}:9000`
  }
  const ws = import.meta.env.VITE_WS_API || 'ws://127.0.0.1:9000'
  return ws.replace(/^ws/, 'http').replace(/\/$/, '')
}

export function compactStreamError(err?: string): string {
  if (!err)
    return ''
  const s = String(err).replace(/\s+/g, ' ').trim()
  // 2026-12-16 (v1.4.74): 状态列只放短文本（长错误会溢出覆盖操作列按钮）。
  // 集团安全云平台错误常带重复前缀，如 "GCLOUD: GCLOUD: code=801 设备不在线"。
  if (/GCLOUD/i.test(s)) {
    const t = s.replace(/^(GCLOUD:\s*)+/i, '')
    if (/不在线|offline|not online|ont online/i.test(t))
      return '设备不在线'
    if (/不存在|not found|not exist/i.test(t))
      return '设备不存在'
    if (/鉴权|签名|token|signature|appkey|unauthor/i.test(t))
      return '平台鉴权失败'
    const m = t.match(/code=(\d+)/)
    return m ? `平台错误${m[1]}` : '平台取流失败'
  }
  if (/device stream is ont online/i.test(s))
    return '设备不在线'
  if (/Input\/output|I\/O error|upstream no video|gateway exited|DESCRIBE failed|5XX|Server returned 5/i.test(s))
    return 'Input/output error'
  if (/missing data\.url|Camera not found|ISC/i.test(s))
    return 'Camera not found'
  if (/decoder open/i.test(s))
    return '打开解码器失败'
  if (/KEEP_RTSP_TIME|rtsp @|Connection refused|timed out|No such file|Broken pipe/i.test(s))
    return '取流失败'
  return s.length > 16 ? `${s.slice(0, 16)}…` : s
}

export async function uploadAiMedia(file: File, token: string): Promise<string> {
  const controller = new AbortController()
  const timer = setTimeout(() => controller.abort(), 120000)
  try {
    const res = await fetch(`${getAiHttpBase()}/channel/upload?name=${encodeURIComponent(file.name)}`, {
      method: 'POST',
      headers: { 'Authorization': `Bearer ${token}` },
      body: file,
      signal: controller.signal,
    })
    const data = await res.json()
    if (!res.ok || data.status !== 'ok' || !data.path)
      throw new Error(data.msg || '上传失败')
    return data.path
  }
  finally {
    clearTimeout(timer)
  }
}

export interface AiChannelProbe {
  status: 'ok' | 'error' | string
  health?: string
  resolution?: string
  lastError?: string
}

export async function probeAiChannel(address: string, token: string): Promise<AiChannelProbe | null> {
  if (!address || !token)
    return null
  const controller = new AbortController()
  const timer = setTimeout(() => controller.abort(), 9000)
  try {
    const res = await fetch(`${getAiHttpBase()}/channel/probe`, {
      method: 'POST',
      headers: {
        'Authorization': `Bearer ${token}`,
        'Content-Type': 'application/json',
      },
      body: JSON.stringify({ address }),
      signal: controller.signal,
    })
    if (!res.ok)
      return null
    return await res.json()
  }
  catch {
    return null
  }
  finally {
    clearTimeout(timer)
  }
}

export interface AiTaskHealth {
  taskId: string
  taskName?: string
  channelAddress?: string
  resolution?: string
  health?: 'ok' | 'connecting' | 'stalled' | 'error' | 'stopped' | string
  lastFrameAgeMs?: number
  everFrame?: boolean
  error?: string
  lastError?: string
}

export async function fetchAiTaskHealth(token: string): Promise<AiTaskHealth[]> {
  if (!token)
    return []
  const controller = new AbortController()
  const timer = setTimeout(() => controller.abort(), 3000)
  try {
    const res = await fetch(`${getAiHttpBase()}/task/list`, {
      headers: { 'Authorization': `Bearer ${token}` },
      signal: controller.signal,
    })
    if (!res.ok)
      return []
    const data = await res.json()
    return Array.isArray(data?.running) ? data.running : []
  }
  catch {
    return []
  }
  finally {
    clearTimeout(timer)
  }
}

export async function triggerAiTaskReload(taskId: string, token: string): Promise<void> {
  if (!taskId || !token)
    return
  const controller = new AbortController()
  const timer = setTimeout(() => controller.abort(), 2500)
  try {
    await fetch(`${getAiHttpBase()}/task/reload_config`, {
      method: 'POST',
      headers: {
        'Authorization': `Bearer ${token}`,
        'Content-Type': 'application/json',
      },
      body: JSON.stringify({ taskId }),
      signal: controller.signal,
    })
  }
  catch (e) {
    // 轮询兜底仍会在 2s 内生效；不要让 AI 直连失败影响保存流程。
    console.warn('AI 任务热更新触发失败，等待轮询兜底:', e)
  }
  finally {
    clearTimeout(timer)
  }
}

// ---------------------------------------------------------------------------
// 2026-12-15 (v1.4.72) 设备负载/性能瓶颈提示（不走 .NET，直连 AI 9000 端口）。
// 只在用户新增/编辑任务、启动任务时读取；不限制配置，只做告警提示。
// ---------------------------------------------------------------------------
export interface AiCapacityMetrics {
  tasks_running?: number
  tasks_ok?: number
  decode_units?: number
  decode_capacity?: number
  decode_pct?: number
  decoded_fps?: number
  decode_ratio?: number
  algo_instances?: number
  tpu?: number
  cpu?: number
  mem?: number
  memory?: number
  load1?: number
  dmabuf?: number
  rss_mb?: number
}

export interface AiCapacityProposal {
  add_tasks?: number
  add_algos?: number
  detect_interval_ms?: number
  level?: string
  reasons?: string[]
  metrics?: AiCapacityMetrics
}

export interface AiCapacity {
  status?: string
  level?: string
  reasons?: string[]
  metrics?: AiCapacityMetrics
  proposal?: AiCapacityProposal
  thresholds?: Record<string, number>
}

export interface AiCapacityQuery {
  add_tasks?: number
  add_algos?: number
  detect_interval_ms?: number
  add_width?: number
  add_height?: number
  add_fps?: number
}

export async function fetchAiCapacity(token: string, params: AiCapacityQuery = {}): Promise<AiCapacity | null> {
  if (!token)
    return null
  const q = new URLSearchParams()
  for (const [k, v] of Object.entries(params)) {
    if (v === undefined || v === null)
      continue
    const n = Number(v)
    if (Number.isNaN(n) || n === 0)
      continue
    q.set(k, String(n))
  }
  const qs = q.toString()
  const controller = new AbortController()
  const timer = setTimeout(() => controller.abort(), 4000)
  try {
    const res = await fetch(`${getAiHttpBase()}/capacity/estimate${qs ? `?${qs}` : ''}`, {
      headers: { 'Authorization': `Bearer ${token}` },
      signal: controller.signal,
    })
    if (!res.ok)
      return null
    const data = await res.json()
    return data?.status === 'ok' ? data : null
  }
  catch {
    return null
  }
  finally {
    clearTimeout(timer)
  }
}

/** 取“变更后”的等级与原因；没有 proposal 时回落到当前负载。 */
export function capacityWarning(cap: AiCapacity | null | undefined): { level: 'ok' | 'warn' | 'critical', reasons: string[] } {
  if (!cap)
    return { level: 'ok', reasons: [] }
  const p = cap.proposal
  const level = (p?.level || cap.level || 'ok') as 'ok' | 'warn' | 'critical'
  const reasons = (p?.reasons?.length ? p.reasons : (cap.reasons || [])) as string[]
  return { level: level === 'warn' || level === 'critical' ? level : 'ok', reasons }
}

/** 顶部状态灯文案：当前负载摘要。 */
export function capacitySummary(cap: AiCapacity | null | undefined): string {
  const m = cap?.metrics
  if (!m)
    return ''
  const cap0 = Number(m.decode_capacity || 32)
  return `解码 ${Number(m.decode_units || 0).toFixed(1)}/${cap0} 等效 · 算法实例 ${m.algo_instances ?? 0} · TPU ${m.tpu ?? 0}% · 内存 ${m.rss_mb ?? 0}MB · dmabuf ${m.dmabuf ?? 0}`
}
