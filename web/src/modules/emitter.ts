import type { GlobalThemeOverrides } from 'naive-ui'
import { createDiscreteApi, darkTheme } from 'naive-ui'
import { biTheme } from '@/store/app/biTheme'
import themeConfig from '@/store/app/theme.json'
// import { router } from '@/router'

export function install() {
    // 2026-12-16 (v1.4.74): 离散 API（window.$dialog / $message / ...）此前没有传主题，
    // 走 naive-ui 默认浅色，与 BI 深色界面不一致（性能提示确认框是白底）。这里传入与
    // IndexView.vue 相同的 darkTheme + 主题覆盖，让确认框/消息框与整站风格一致。
    const { message: $message, dialog: $dialog, loadingBar: $loadingBar, modal: $modal, notification: $notification } = createDiscreteApi(['message', 'dialog', 'loadingBar', 'modal', 'notification'], {
        configProviderProps: {
            theme: darkTheme,
            themeOverrides: { ...biTheme, ...(themeConfig as GlobalThemeOverrides) },
        },
    })

    window.$loadingBar = $loadingBar
    window.$dialog = $dialog
    window.$message = $message
    window.$modal = $modal
    window.$notification = $notification

    //   系统错误提示
    utils.emitter.on('API:SYSTEM_ERROR', (message: string) => $message.error(message))
}