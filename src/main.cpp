#include "server.hpp"

#include <csignal>
#include <cstdlib>
#include <execinfo.h>
#include <unistd.h>

static void crash_handler(int sig) {
    void* frames[48];
    int n = backtrace(frames, 48);
    const char* msg = "\n=== FATAL SIGNAL, backtrace ===\n";
    write(STDERR_FILENO, msg, strlen(msg));
    backtrace_symbols_fd(frames, n, STDERR_FILENO);
    _exit(128 + sig);
}

int main(int argc, char** argv) {
    using namespace aidetect;
    if (argc >= 2 && std::string(argv[1]) == "--dump-only") {
        std::string url, out;
        int pre = 5, post = 5;
        for (int i = 2; i + 1 < argc; ++i) {
            std::string k = argv[i];
            if (k == "--url") url = argv[++i];
            else if (k == "--out") out = argv[++i];
            else if (k == "--pre") pre = std::atoi(argv[++i]);
            else if (k == "--post") post = std::atoi(argv[++i]);
        }
        if (url.empty() || out.empty()) return 2;
        try {
    // In-process decode (single-process architecture): the sail decoder opens
    // rtsp:// URLs directly, but it needs TCP transport for the ISC gateway -
    // without it every ISC URL fails with AVERROR_INVALIDDATA.  This must run
    // before the first Decoder is constructed.
    sail::set_decoder_env("rtsp_transport", "tcp");
    // Socket timeout so a stale (single-use) ISC URL cannot block read()
    // forever; 10s is longer than any inter-frame gap we serve.
    sail::set_decoder_env("stimeout", "10000000");
            sail::Handle handle(0);
            sail::Decoder decoder(url, true, 0);
            if (!decoder.is_opened()) return 3;
            // dump() dumps the decoder's buffered GOP. Prime the decoder with
            // a few frames first; a freshly constructed decoder has no packets.
            decoder.enable_dump(std::max(10, pre + post + 2));
            sail::BMImage frame;
            for (int i = 0; i < 30; ++i) {
                int rr = decoder.read(handle, frame);
                if (rr != 0) break;
            }
            int rc = decoder.dump(std::max(1, pre), std::max(1, post), out);
            // dump() keeps writing while decoding continues; keep feeding the
            // decoder for the post window before closing the process.
            for (int i = 0; i < (std::max(1, post) + 2) * 25; ++i) {
                int rr = decoder.read(handle, frame);
                if (rr != 0) break;
            }
            // dump writes asynchronously in libsail; keep the process and
            // decoder alive briefly so the MP4 trailer is flushed.
            sleep(3);
            return rc == 0 ? 0 : 4;
        } catch (...) {
            return 5;
        }
    }
    signal(SIGSEGV, crash_handler);
    signal(SIGABRT, crash_handler);
    signal(SIGBUS, crash_handler);
    AppConfig cfg = AppConfig::from_env();
    if (cfg.jwt_secret.empty()) {
        log_warn("AIDETECT_JWT_SECRET is empty; all authenticated requests will be rejected");
    }
    // A previous process may have left ffmpeg gateway children behind (they
    // were spawned through a shell and got reparented to init). They hold the
    // local UDP ports and ISC preview sessions, which is why a restarted AI
    // service could only open a handful of channels. Clean only our gateway
    // command line, never the label/video workers.
    if (!std::getenv("AIDETECT_NO_GATEWAY_CLEANUP")) {
        int rc = std::system(
            "pkill -f 'ffmpeg .*udp://127.0.0.1:22' 2>/dev/null");
        if (rc == 0) log_info("cleaned stale ffmpeg gateway processes");
    }
    try {
        ModelScheduler model(cfg);
        DecodePool decode_pool;
        StreamHub hub;
        Aggregator aggregator(hub);
        Jwt jwt(cfg.jwt_secret);
        TaskManager manager(cfg, model, decode_pool, hub, aggregator, jwt);
        std::thread([&manager]() {
            std::this_thread::sleep_for(std::chrono::seconds(2));
            while (true) {
                // Startup reconcile also starts status=1 tasks; subsequent
                // calls only re-check running-task configs.  Without this
                // loop ROI/algorithm edits in the Web UI never reached a
                // running Task (reconcile used to be one-shot).
                manager.reconcile_from_backend();
                manager.supervise_stalled_tasks();
                // 参数配置 (视频录制时长 / 回溯比例) is global like production's
                // VideoRecordSec/VideoRecordPrefix; poll it less often than the
                // task configs (the UI edit only needs to land within 30s).
                static int64_t last_params_ms = 0;
                const int64_t nowms = now_ms();
                if (nowms - last_params_ms > 30000) {
                    last_params_ms = nowms;
                    manager.refresh_recording_params();
                }
                // 2s keeps a saved ROI/algorithm edit visually "live" while
                // still being cheap (the backend query is local and only
                // 36 task configs are compared).
                std::this_thread::sleep_for(std::chrono::seconds(2));
            }
        }).detach();
    // Resource watchdog.  Long preview sessions slowly accumulate BM (dmabuf)
    // buffers; when the BM heap runs dry the decoders stop getting frames and
    // tasks stay dark until the process restarts (seen 2026-11-13: 925 dmabuf
    // handles vs 117 at start, 19 of 32 tasks dark).  Restart the process
    // before that happens: docker `--restart unless-stopped` brings it back in
    // seconds and the tasks are reconciled from the backend.
    std::thread([&manager, &hub, &aggregator]() {
        const int max_dmabuf =
            std::getenv("AIDETECT_WATCHDOG_DMABUF")
                ? std::atoi(std::getenv("AIDETECT_WATCHDOG_DMABUF"))
                : 1000;
        const int max_rss_mb =
            std::getenv("AIDETECT_WATCHDOG_RSS_MB")
                ? std::atoi(std::getenv("AIDETECT_WATCHDOG_RSS_MB"))
                : 2000;
        if (max_dmabuf <= 0 && max_rss_mb <= 0) return;
        while (true) {
            std::this_thread::sleep_for(std::chrono::seconds(30));
            // A hung VPU is unrecoverable in-process: decoders keep failing with
            // "Failed to open codec", every task retries, dmabuf climbs and the
            // box sits in a reconnect loop.  Recycle as soon as any task reports
            // it (this is what the 2026-12-05 09:59 incident needed).
            if (vpu_hung_flag().exchange(false)) {
                log_warn("VPU hung reported by a decoder; recycling process to "
                         "free VPU channels");
                std::thread([&manager]() {
                    try {
                        manager.stop_all();
                    } catch (...) {
                    }
                    std::this_thread::sleep_for(std::chrono::seconds(3));
                    _exit(1);
                }).detach();
            }
            // 2026-12-07: the wall can freeze while decoders keep running (a
            // device->CPU copy queued behind a saturated VPP never returns).
            // Nothing inside the process can unblock that ioctl, so recycle when
            // somebody is watching a merge group and no merged frame has been
            // published for 2 minutes.  Idle boxes (no group viewers) are left
            // alone so this never turns into a restart loop.
            {
                // 2026-12-17 (v1.4.78): only recycle when viewers were already
                // present at the previous 30s tick.  A viewer reconnecting after
                // >2 min with no preview made lastPublishAgeMs stale and recycled
                // a perfectly healthy process (seen 11:23:27 on v1.4.77).
                static bool prev_group_wanted = false;
                bool group_wanted = false;
                for (int gi = 1; gi <= 4; ++gi)
                    if (hub.wanted("all_" + std::to_string(gi))) group_wanted = true;
                const int64_t pub_age = aggregator.lastPublishAgeMs();
                if (group_wanted && prev_group_wanted && pub_age > 120000) {
                    log_warn("preview stalled: no merged frame for " +
                             std::to_string(pub_age / 1000) +
                             "s with viewers; recycling process");
                    std::thread([&manager]() {
                        try {
                            manager.stop_all();
                        } catch (...) {
                        }
                        std::this_thread::sleep_for(std::chrono::seconds(3));
                        _exit(1);
                    }).detach();
                }
                prev_group_wanted = group_wanted;
            }
            int dmabuf = 0;
            try {
                for (auto& e : std::filesystem::directory_iterator("/proc/self/fd")) {
                    std::error_code ec;
                    auto tgt = std::filesystem::read_symlink(e.path(), ec);
                    if (!ec && tgt.string().find("dmabuf") != std::string::npos)
                        ++dmabuf;
                }
            } catch (...) {
            }
            long rss_mb = 0;
            {
                std::ifstream st("/proc/self/status");
                std::string line;
                while (std::getline(st, line)) {
                    if (line.rfind("VmRSS:", 0) == 0) {
                        rss_mb = std::atol(line.c_str() + 6) / 1024;
                        break;
                    }
                }
            }
            static int sample = 0;
            if (++sample % 20 == 0)
                log_info("resource: dmabuf=" + std::to_string(dmabuf) +
                         " rss_mb=" + std::to_string(rss_mb));
            const bool over_dmabuf = max_dmabuf > 0 && dmabuf > max_dmabuf;
            const bool over_rss = max_rss_mb > 0 && rss_mb > max_rss_mb;
            // 2026-12-01: 36 decoders now keep ~950-1000 dmabuf fds in steady
            // state (all streams actually decoding after the preview fix), which
            // sat right on the old hard limit of 1000.  Restarting the process on
            // a healthy box disconnects every channel - the exact "everything
            // reconnects" symptom users report - so only restart when the fd
            // count is far above the baseline (hard limit = 1.5x) or when tasks
            // are actually starving.  Below the hard limit the watchdog only
            // warns, which keeps the "BM heap exhausted -> black channels"
            // protection without periodic self-inflicted reconnects.
            const int hard_dmabuf = max_dmabuf > 0 ? max_dmabuf * 3 / 2 : 0;
            const bool dmabuf_hard = hard_dmabuf > 0 && dmabuf > hard_dmabuf;
            bool starving = false;
            if (over_dmabuf && !dmabuf_hard) {
                try {
                    starving = manager.starved_count(60) >= 3;
                } catch (...) {
                }
            }
            // 2026-12-02: dmabuf settles around 950~1000 within ~10 min of every
            // start (36 decoders + pooled preview frames), then creeps up with
            // decoder churn (~27/h overnight, faster while a merge wall is
            // watched) and never comes back down.  Recycle the process before it
            // walks into the danger zone, but only when nobody is watching: a
            // viewer-free restart is invisible and docker brings the process
            // back in a few seconds.  The threshold has to sit well above the
            // startup plateau (0.9 x hard = 1350) or the box would restart in a
            // loop right after every start.
            const int recycle_dmabuf = std::getenv("AIDETECT_RECYCLE_DMABUF")
                                           ? std::atoi(std::getenv("AIDETECT_RECYCLE_DMABUF"))
                                           : (hard_dmabuf > 0 ? hard_dmabuf * 9 / 10 : 0);
            const bool dmabuf_recycle =
                recycle_dmabuf > max_dmabuf && dmabuf > recycle_dmabuf;
            if (dmabuf_recycle && !dmabuf_hard && !starving) {
                if (hub.viewer_count() == 0) {
                    log_warn("resource: dmabuf=" + std::to_string(dmabuf) +
                             " above recycle threshold " +
                             std::to_string(recycle_dmabuf) +
                             " with no viewers; recycling process");
                    std::thread([&manager]() {
                        try {
                            manager.stop_all();
                        } catch (...) {
                        }
                    }).detach();
                    std::this_thread::sleep_for(std::chrono::milliseconds(3000));
                    ::_exit(1);
                }
                static int64_t last_soft_log = 0;
                const int64_t nowms = now_ms();
                if (nowms - last_soft_log > 300000) {
                    last_soft_log = nowms;
                    log_warn("resource: dmabuf=" + std::to_string(dmabuf) +
                             " above recycle threshold " +
                             std::to_string(recycle_dmabuf) +
                             " but viewers are active; waiting for idle");
                }
            } else if (over_dmabuf && !dmabuf_hard && !starving) {
                static int64_t last_soft_log2 = 0;
                const int64_t nowms = now_ms();
                if (nowms - last_soft_log2 > 900000) {
                    last_soft_log2 = nowms;
                    log_info("resource: dmabuf=" + std::to_string(dmabuf) +
                             " (soft " + std::to_string(max_dmabuf) +
                             ", recycle " + std::to_string(recycle_dmabuf) +
                             ", hard " + std::to_string(hard_dmabuf) + ")");
                }
            }
            if (over_rss || dmabuf_hard || (over_dmabuf && starving)) {
                log_warn("resource watchdog: dmabuf=" + std::to_string(dmabuf) +
                         " rss_mb=" + std::to_string(rss_mb) +
                         " (stalled=" + std::to_string(starving ? 1 : 0) +
                         "), restarting process");
                // 2026-12-02: the old path called manager.stop_all() inline.
                // With decoders stuck in the VPU driver that call blocked
                // forever, :: _exit(0) never ran, every task had already been
                // stopped and the process kept the 9000 socket open: all
                // channels black until someone restarted the container by
                // hand.  Ask for the graceful stop (RTSP TEARDOWN / ISC session
                // release) on a helper thread, wait a short grace, then exit
                // non-zero so `--restart unless-stopped` brings us back in
                // seconds.  The watchdog must never block on task teardown.
                std::thread([&manager]() {
                    try {
                        manager.stop_all();
                    } catch (...) {
                    }
                }).detach();
                std::this_thread::sleep_for(std::chrono::milliseconds(3000));
                log_warn("resource watchdog: hard exit (container restart)");
                ::_exit(1);
            }
        }
    }).detach();

        HttpServer server(cfg, jwt, manager, hub);
        server.run();
    } catch (const std::exception& e) {
        log_error(std::string("fatal: ") + e.what());
        return 1;
    }
    return 0;
}
