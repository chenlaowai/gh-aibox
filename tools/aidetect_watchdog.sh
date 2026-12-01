#!/bin/bash
# aidetect 健康看门狗（宿主侧，systemd 定时触发）
#
# 背景（2026-11-22 事故）：aidetect 在 VPU 解码器耗尽时 sail::Decoder::read
# 段错误，崩溃线程此时占着 VPU/JPU 驱动锁，进程退出卡在 D 状态 -> 进程变成
# 僵尸但 9000 监听 socket 一直没关。内核继续完成 TCP 握手，所以浏览器 WebSocket
# 连得上却永远收不到一帧（预览一直转圈），而 docker 的 restart=unless-stopped
# 因为容器 PID1 还活着而不会重启它。8 天都没恢复，最后只能重启盒子。
#
# 本脚本用 HTTP 探活来发现这种"端口在、服务死"的状态：
#   1) curl /health 超时/连接失败          -> 记一次失败
#   2) 连续 3 次失败                        -> docker restart aidetect
#   3) 重启后 2 分钟仍失败                  -> 记录并重启整机（驱动锁只能靠重启清）
#
# 说明：/health 需要 JWT，未带 token 时返回 401 也算"服务活着"，所以判断标准是
# "在超时内拿到任何 HTTP 状态码"，不是 200。
set -u

HTTP_URL="${AIDETECT_HEALTH_URL:-http://127.0.0.1:9000/health}"
STATE_DIR="${AIDETECT_WATCHDOG_STATE:-/var/lib/aidetect-watchdog}"
LOG="${AIDETECT_WATCHDOG_LOG:-/var/log/aidetect-watchdog.log}"
CONTAINER="${AIDETECT_CONTAINER:-aidetect}"
MAX_FAILS="${AIDETECT_WATCHDOG_MAX_FAILS:-3}"
PROBE_TIMEOUT="${AIDETECT_WATCHDOG_TIMEOUT:-5}"
RESTART_TIMEOUT="${AIDETECT_WATCHDOG_RESTART_TIMEOUT:-120}"
BOOT_GUARD_SEC="${AIDETECT_WATCHDOG_BOOT_GUARD:-900}"
mkdir -p "$STATE_DIR"

log() {
    printf '%s %s\n' "$(date '+%Y-%m-%d %H:%M:%S')" "$*" >>"$LOG"
}

# 返回 HTTP 状态码；连接失败/超时返回 000。
probe() {
    curl -s -o /dev/null -m "$PROBE_TIMEOUT" -w '%{http_code}' "$HTTP_URL" 2>/dev/null || true
}

code="$(probe)"
if [ -n "$code" ] && [ "$code" != "000" ]; then
    if [ -f "$STATE_DIR/fails" ] && [ "$(cat "$STATE_DIR/fails")" != "0" ]; then
        log "health recovered (http $code), reset failure counter"
    fi
    echo 0 >"$STATE_DIR/fails"
    exit 0
fi

fails=$(( $(cat "$STATE_DIR/fails" 2>/dev/null || echo 0) + 1 ))
echo "$fails" >"$STATE_DIR/fails"
log "health probe failed ($fails/$MAX_FAILS) url=$HTTP_URL"

if [ "$fails" -lt "$MAX_FAILS" ]; then
    exit 0
fi

# 连续失败达到阈值：容器还"Up"但服务不应答，先尝试重启容器。
log "restarting container $CONTAINER after $fails failed probes"
if timeout "$RESTART_TIMEOUT" docker restart -t 10 "$CONTAINER" >>"$LOG" 2>&1; then
    log "docker restart returned, waiting for service"
else
    log "docker restart timed out/failed (rc=$?), falling through"
fi

deadline=$(( $(date +%s) + RESTART_TIMEOUT ))
while [ "$(date +%s)" -lt "$deadline" ]; do
    sleep 5
    code="$(probe)"
    if [ -n "$code" ] && [ "$code" != "000" ]; then
        log "service recovered after restart (http $code)"
        echo 0 >"$STATE_DIR/fails"
        exit 0
    fi
done

# 容器重启也救不回来，通常是进程卡在 VPU/JPU 驱动里（D 状态）。这种进程连
# SIGKILL 都杀不掉，`docker restart`/`reboot` 都会卡在"等待进程退出"上
# （2026-12-01 实测：docker restart 挂 14 分钟、普通 reboot 也不生效）。
# 唯一可靠的恢复是内核直接重启：sync 后走 sysrq-b，跳过 systemd 停服务。
uptime_sec=$(cut -d. -f1 /proc/uptime)
if [ "$uptime_sec" -lt "$BOOT_GUARD_SEC" ]; then
    log "still unhealthy but uptime ${uptime_sec}s < guard ${BOOT_GUARD_SEC}s; not rebooting"
    exit 1
fi

log "service still unhealthy after container restart; forcing kernel reboot (sysrq-b) to clear VPU/JPU driver state"
sync
echo 1 >/proc/sys/kernel/sysrq 2>/dev/null || true
echo s >/proc/sysrq-trigger 2>/dev/null || true
sleep 1
echo b >/proc/sysrq-trigger 2>/dev/null || /sbin/reboot -f
