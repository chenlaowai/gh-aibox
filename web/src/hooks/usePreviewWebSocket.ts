import { onUnmounted, ref, shallowRef } from 'vue'
import { PreviewWebSocket, getPreviewVideoWebSocketUrl } from '@/services/websocket'
import { useAuthStore } from '@/store/auth'
import { ENABLE_REFRESH_TOKEN } from '@/services/axios/config'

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
  let pendingBlob: Blob | null = null
  let pendingTs = 0
  let decoding = false
  const pumpFrame = () => {
    if (decoding || !pendingBlob)
      return
    const blob = pendingBlob
    pendingBlob = null
    decoding = true
    createImageBitmap(blob).then((bmp) => {
      decoding = false
      if (pendingTs) frameAgeMs.value = Date.now() - pendingTs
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
      pendingBlob = data // 旧帧直接覆盖，等于丢弃
      pendingTs = ts || 0
      pumpFrame()
    }
  }

  let ws: PreviewWebSocket | null = null

  /**
   * 连接 WebSocket
   */
  const connect = (initialKey?: string) => {
    try {
      ws = new PreviewWebSocket({
        onMessage: (data, ts) => {
          pushFrame(data as string | Blob, ts)
          error.value = null
        },
        onAuthExpired: async (message = '登录已过期，请重新登录') => {
          if (ENABLE_REFRESH_TOKEN) {
            try {
              // 尝试刷新token
              await authStore.getRefreshToken()
              // 刷新成功后重连
              console.log('Token refreshed, reconnecting WebSocket...')
              const currentKey = ws?.currentKeyValue || initialKey
              // 断开旧连接（如果未断开）
              if (ws) {
                ws.close()
                ws = null
              }
              // 重新连接
              connect(currentKey)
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
          console.log('预览 WebSocket 连接成功')
        },
        onClose: () => {
          isConnected.value = false
          console.log('预览 WebSocket 连接关闭')
        },
        onError: (err) => {
          error.value = '连接失败'
          console.error('预览 WebSocket 错误:', err)
        },
      })

      const wsUrl = getPreviewVideoWebSocketUrl(authStore.rawAccessToken)
      ws.connectWithUrl(wsUrl, initialKey)
    }
    catch (err) {
      error.value = '初始化失败'
      console.error('初始化预览 WebSocket 失败:', err)
    }
  }

  /**
   * 发送 key 切换视频流
   */
  const sendKey = (key: string) => {
    if (ws) {
      ws.sendKey(key)
    }
    else {
      console.warn('WebSocket 未初始化')
    }
  }

  /**
   * 断开连接
   */
  const disconnect = () => {
    if (ws) {
      ws.close()
      ws = null
    }
    isConnected.value = false
    pendingBlob = null
    const old = frameBitmap.value
    frameBitmap.value = null
    if (old)
      old.close()
  }

  /**
   * 重新连接
   */
  const reconnect = (initialKey?: string) => {
    disconnect()
    connect(initialKey)
  }

  // 组件卸载时自动断开
  onUnmounted(() => {
    disconnect()
  })

  return {
    frameBitmap,
    frameAgeMs,
    isConnected,
    error,
    connect,
    sendKey,
    disconnect,
    reconnect,
  }
}
