import { onUnmounted, ref, shallowRef } from 'vue'
import { PreviewWebSocket, getPreviewVideoWebSocketUrl } from '@/services/websocket'
import { useAuthStore } from '@/store/auth'
import { ENABLE_REFRESH_TOKEN } from '@/services/axios/config'

// 2026-12-11 (iteration 100): the page used to freeze after a while and only a
// browser refresh brought the picture back.  The backend keeps publishing (the
// 12 tasks never stopped), so the stall is on the page side.  Three ways the
// page could stall forever:
//   1. half-open socket: the TCP link dies silently (WiFi roam / VPN blip) and
//      the browser never fires `onclose`, so `readyState` stays OPEN while no
//      frame ever arrives -> no reconnect, canvas frozen;
//   2. decode never settles: `createImageBitmap()` resolving/never settling
//      leaves `decoding = true`, after which every newer frame is only parked
//      in `pending` and never drawn;
//   3. reconnect gave up: five failed attempts and the client stopped trying.
// The watchdog below heals all three without a page refresh.
const FRAME_TIMEOUT_MS = 5000 // no frame for 5s while OPEN -> reconnect
const DECODE_TIMEOUT_MS = 3000 // one decode stuck for 3s -> reset the pipeline
const MAX_FRAME_AGE_MS = 2000 // drop a frame that is >2s staler than the best one
const BASELINE_MS = 30000 // re-baseline the clock-offset estimate every 30s
const RECONNECT_STEPS_MS = [1000, 2000, 5000, 10000, 15000]

export function usePreviewWebSocket() {
  const authStore = useAuthStore()
  const isConnected = ref(false)
  const error = ref<string | null>(null)

  // 2026-12-08: 单通道"时间流速比现实慢、差距越来越大"定位在渲染端：
  // 每条 WS 消息都换一次 <img src=blobURL>，浏览器对高频替换的图片加载会排队/
  // 取消，画面长期停在旧帧（实测服务端帧龄恒定 ±24ms，而 <img> 版本画面时间
  // 4 分钟落后 16s；同一帧用 canvas + createImageBitmap 绘制则恒定）。合流墙
  // 是每帧一张小图、页面只有一块大图，所以不容易看出来。
  // 现在：解码成 ImageBitmap 后交给页面画 canvas，同一时刻只有一个解码在飞，
  // 解码期间的新帧只保留最新一张。
  const frameBitmap = shallowRef<ImageBitmap | null>(null)
  const frameAgeMs = ref(0)
  const droppedStale = ref(0)
  let pending: { blob: Blob; ts: number } | null = null
  let decoding = false
  let decodeStartedAt = 0
  let minAgeMs = Number.POSITIVE_INFINITY
  let baselineAt = 0
  let staleDrops = 0
  let lastFrameAt = 0
  let framesOnSocket = 0
  let watchdogTimer: number | null = null

  const resetClockBaseline = () => {
    minAgeMs = Number.POSITIVE_INFINITY
    baselineAt = Date.now()
  }

  const pumpFrame = () => {
    if (decoding || !pending)
      return
    const item = pending
    pending = null
    decoding = true
    decodeStartedAt = Date.now()
    createImageBitmap(item.blob).then((bmp) => {
      decoding = false
      const old = frameBitmap.value
      frameBitmap.value = bmp
      if (old && old !== bmp)
        old.close()
      pumpFrame()
    }).catch(() => {
      decoding = false
      pumpFrame()
    })
  }

  const pushFrame = (data: string | Blob, ts?: number) => {
    if (typeof data !== 'string') {
      lastFrameAt = Date.now()
      framesOnSocket++
      const stamp = Number(ts) || 0
      if (stamp > 0) {
        const age = Date.now() - stamp
        // A clock jump (box NTP sync, laptop resume) would otherwise pin the
        // baseline and make every later frame look stale forever - a permanent
        // freeze that only a refresh cleared.
        if (Date.now() - baselineAt > BASELINE_MS)
          resetClockBaseline()
        if (age < minAgeMs)
          minAgeMs = age
        if (Number.isFinite(minAgeMs) && age - minAgeMs > MAX_FRAME_AGE_MS) {
          staleDrops++
          droppedStale.value = staleDrops
          if (staleDrops % 50 === 1)
            console.warn(`drop stale preview frame: age=${age}ms base=${minAgeMs}ms dropped=${staleDrops}`)
          return
        }
      }
      frameAgeMs.value = Number(ts) ? Date.now() - Number(ts) : 0
      pending = { blob: data, ts: stamp } // 旧帧直接覆盖，等于丢弃
      pumpFrame()
    }
  }

  let ws: PreviewWebSocket | null = null
  let currentKey = ''
  let reconnectAttempt = 0
  let reconnectTimer: number | null = null
  let listenersBound = false

  const clearReconnect = () => {
    if (reconnectTimer !== null) {
      window.clearTimeout(reconnectTimer)
      reconnectTimer = null
    }
  }

  const stopSocket = () => {
    const old = ws
    ws = null
    if (old) {
      try {
        old.close()
      }
      catch { /* ignore */ }
    }
    isConnected.value = false
  }

  const openSocket = (key: string) => {
    clearReconnect()
    currentKey = key
    stopSocket()
    resetClockBaseline()
    pending = null
    decoding = false
    lastFrameAt = Date.now()
    framesOnSocket = 0
    try {
      const sock = new PreviewWebSocket({
        // The hook owns reconnection (it re-sends the current channel key and
        // resets the decode pipeline); letting BaseWebSocket also reconnect
        // would open a second socket without a key.
        autoReconnect: false,
        onMessage: (data, ts) => {
          pushFrame(data as string | Blob, ts)
          error.value = null
        },
        onAuthExpired: async (message = '登录已过期，请重新登录') => {
          if (ENABLE_REFRESH_TOKEN) {
            try {
              await authStore.getRefreshToken()
              openSocket(currentKey)
              return
            }
            catch (e) {
              console.error('WebSocket token refresh failed:', e)
            }
          }
          window.$message?.error(message)
          authStore.logout()
        },
        onOpen: () => {
          isConnected.value = true
          error.value = null
          reconnectAttempt = 0
          lastFrameAt = Date.now()
          resetClockBaseline()
          console.log('预览 WebSocket 连接成功')
        },
        onClose: () => {
          // A stale instance (we already replaced it) must not touch the state
          // or start a second reconnect loop.
          if (ws !== sock)
            return
          isConnected.value = false
          scheduleReconnect()
        },
        onError: () => {
          if (ws !== sock)
            return
          error.value = '连接失败'
        },
      })
      ws = sock
      sock.connectWithUrl(getPreviewVideoWebSocketUrl(authStore.rawAccessToken), key || undefined)
    }
    catch (err) {
      error.value = '初始化失败'
      console.error('初始化预览 WebSocket 失败:', err)
      scheduleReconnect()
    }
  }

  const scheduleReconnect = () => {
    if (reconnectTimer !== null || !currentKey)
      return
    const delay = RECONNECT_STEPS_MS[Math.min(reconnectAttempt, RECONNECT_STEPS_MS.length - 1)]
    reconnectAttempt++
    console.warn(`预览 WebSocket 断开，${delay}ms 后第 ${reconnectAttempt} 次重连`)
    reconnectTimer = window.setTimeout(() => {
      reconnectTimer = null
      openSocket(currentKey)
    }, delay)
  }

  // Frame + decode watchdog: heals a half-open socket / stuck decoder.
  const startWatchdog = () => {
    if (watchdogTimer !== null)
      return
    watchdogTimer = window.setInterval(() => {
      const now = Date.now()
      if (decoding && now - decodeStartedAt > DECODE_TIMEOUT_MS) {
        console.warn('预览解码超时，重置解码管线')
        decoding = false
      }
      if (!ws || !isConnected.value || !currentKey)
        return
      // Only treat the silence as a dead link when this connection has already
      // delivered frames.  A channel that legitimately has no picture yet (a
      // task still starting) must not trigger an endless reconnect loop.
      if (framesOnSocket > 0 && now - lastFrameAt > FRAME_TIMEOUT_MS) {
        console.warn(`预览 ${FRAME_TIMEOUT_MS}ms 无帧（已收 ${framesOnSocket} 帧），主动重连`)
        lastFrameAt = now
        openSocket(currentKey)
      }
    }, 1000)
  }

  // Coming back from a hidden tab / sleep / network switch: if the picture is
  // stale, rebuild the connection instead of waiting for the TCP keepalive.
  const onWake = () => {
    if (!currentKey)
      return
    if (!ws || !isConnected.value || Date.now() - lastFrameAt > 2000) {
      reconnectAttempt = 0
      openSocket(currentKey)
    }
  }
  const onVisibility = () => {
    if (document.visibilityState === 'visible')
      onWake()
  }

  const connect = (initialKey?: string) => {
    currentKey = initialKey || currentKey
    reconnectAttempt = 0
    startWatchdog()
    if (!listenersBound) {
      listenersBound = true
      window.addEventListener('online', onWake)
      document.addEventListener('visibilitychange', onVisibility)
      window.addEventListener('pageshow', onWake)
      window.addEventListener('focus', onWake)
    }
    if (currentKey)
      openSocket(currentKey)
  }

  const sendKey = (key: string) => {
    currentKey = key
    if (ws)
      ws.sendKey(key)
  }

  // 切换通道：断开旧连接、用新 key 建新连接（旧 socket 里可能残留缓冲帧）。
  const switchKey = (key: string) => {
    reconnectAttempt = 0
    openSocket(key)
  }

  const disconnect = () => {
    clearReconnect()
    stopSocket()
    pending = null
    decoding = false
    const old = frameBitmap.value
    frameBitmap.value = null
    if (old)
      old.close()
  }

  const reconnect = (key?: string) => {
    disconnect()
    connect(key || currentKey)
  }

  onUnmounted(() => {
    document.removeEventListener('visibilitychange', onVisibility)
    window.removeEventListener('online', onWake)
    window.removeEventListener('pageshow', onWake)
    window.removeEventListener('focus', onWake)
    if (watchdogTimer !== null) {
      window.clearInterval(watchdogTimer)
      watchdogTimer = null
    }
    disconnect()
  })

  return {
    frameBitmap,
    frameAgeMs,
    droppedStale,
    isConnected,
    error,
    connect,
    sendKey,
    switchKey,
    disconnect,
    reconnect,
  }
}
