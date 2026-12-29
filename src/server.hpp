#pragma once

#include <algorithm>
#include <condition_variable>
#include <cstdio>
#include <deque>
#include <memory>
#include <mutex>
#include <regex>
#include <set>
#include <string>
#include <thread>
#include <unordered_set>
#include <vector>
#include <cmath>

#include <boost/beast/websocket.hpp>

#include "common.hpp"
#include "task.hpp"
#include <sail/tensor.h>

namespace aidetect {

// ---------------------------------------------------------------------------
// WebSocket session + hub
// ---------------------------------------------------------------------------
class StreamHub;

class WsSession : public std::enable_shared_from_this<WsSession> {
public:
    using SubCallback = std::function<void(const std::string&)>;
    WsSession(beast::websocket::stream<beast::tcp_stream>&& ws, StreamHub& hub,
              SubCallback on_sub, SubCallback on_unsub)
        : ws_(std::move(ws)), hub_(hub), on_sub_(std::move(on_sub)),
          on_unsub_(std::move(on_unsub)) {
        last_client_msg_ms_ = now_ms();
    }
    ~WsSession() {
        stop();
        if (sender_.joinable()) sender_.join();
    }

    void run() {
        sender_ = std::thread([this] { sender_loop(); });
        beast::flat_buffer buffer;
        while (!stopped_) {
            beast::error_code ec;
            ws_.read(buffer, ec);
            if (ec) {
                log_info("ws session read error: " + ec.message());
                break;
            }
            last_client_msg_ms_ = now_ms();
            std::string msg = beast::buffers_to_string(buffer.data());
            buffer.consume(buffer.size());
            if (msg == "heartbeat") continue;
            subscribe(msg);
        }
        stop();
        log_info("ws session closed");
    }

    void send(const std::shared_ptr<std::vector<unsigned char>>& packet) {
        {
            std::lock_guard<std::mutex> lk(q_m_);
            if (stopped_) return;
            // 2026-12-14 (iteration 114): keep only the NEWEST frame.  Holding
            // two made a slow client/sender deliver them back-to-back (measured
            // 43 ms gaps between two frames while the rest sat at 100 ms), which
            // reads as "stutter then fast-forward".  Dropping the older frame is
            // always correct for a live preview.
            while (!q_.empty()) q_.pop_front();
            q_.push_back(packet);
        }
        cv_.notify_one();
    }

    std::string task_id() {
        std::lock_guard<std::mutex> lk(m_);
        return task_id_;
    }


    void stop() {
        std::string old_id;
        {
            std::lock_guard<std::mutex> lk(m_);
            if (subscribed_) {
                old_id = task_id_;
                subscribed_ = false;
                task_id_.clear();
                if (!old_id.empty() && on_unsub_) on_unsub_(old_id);
            }
        }
        {
            std::lock_guard<std::mutex> lk(q_m_);
            stopped_ = true;
        }
        cv_.notify_all();
    }

private:
    void subscribe(const std::string& id) {
        std::string old_id;
        {
            std::lock_guard<std::mutex> lk(m_);
            if (stopped_) return;
            old_id = task_id_;
            task_id_ = id;
            subscribed_ = true;
            if (!old_id.empty() && old_id != id && on_unsub_) on_unsub_(old_id);
            if (old_id != id && on_sub_) on_sub_(id);
        }
        if (old_id != id) log_info("ws subscribe: " + id);
    }

    void sender_loop() {
        while (true) {
            std::shared_ptr<std::vector<unsigned char>> packet;
            {
                std::unique_lock<std::mutex> lk(q_m_);
                cv_.wait_for(lk, std::chrono::seconds(1),
                             [this] { return stopped_ || !q_.empty(); });
                if (stopped_ && q_.empty()) break;
                // 2026-12-11 (iteration 100): reap a session whose client
                // vanished without a FIN/RST (laptop sleep, WiFi roam, page
                // killed).  The page sends "heartbeat" every 30s, so 120s of
                // client silence means nobody is there; the ghost session used
                // to keep its preview demand forever (tasks kept rendering for
                // no viewer) and pinned one server thread.  The check must run
                // even while frames keep flowing (the first version only ran on
                // an empty queue and therefore never fired).
                if (now_ms() - last_client_msg_ms_.load() > 120000) {
                    lk.unlock();
                    log_info("ws session idle (no client message for 120s), closing");
                    stop();
                    break;
                }
                if (q_.empty()) continue;
                packet = q_.front();
                q_.pop_front();
            }
            try {
                ws_.binary(true);
                ws_.write(asio::buffer(*packet));
            } catch (const std::exception& e) {
                log_warn(std::string("ws write: ") + e.what());
                stop();
                break;
            }
        }
    }

    beast::websocket::stream<beast::tcp_stream> ws_;
    StreamHub& hub_;
    SubCallback on_sub_;
    SubCallback on_unsub_;
    std::mutex m_;
    std::string task_id_;
    bool subscribed_ = false;
    std::atomic<int64_t> last_client_msg_ms_{0};
    std::mutex q_m_;
    std::condition_variable cv_;
    std::deque<std::shared_ptr<std::vector<unsigned char>>> q_;
    std::atomic<bool> stopped_{false};
    std::thread sender_;
};

class StreamHub {
public:
    void add(const std::shared_ptr<WsSession>& s) {
        std::lock_guard<std::mutex> lk(m_);
        sessions_.push_back(s);
    }
    void remove(const std::shared_ptr<WsSession>& s) {
        std::lock_guard<std::mutex> lk(m_);
        sessions_.erase(std::remove_if(sessions_.begin(), sessions_.end(),
                                       [&](const std::weak_ptr<WsSession>& w) {
                                           auto p = w.lock();
                                           return !p || p == s;
                                       }),
                        sessions_.end());
    }
    // Preview is produced on demand (same idea as the vendor's
    // DecodeInstance::requireScaled/revokeScaled): a channel is only encoded
    // and sent when a browser actually watches it or its 3x3 merge group.
    void note_subscribe(const std::string& id) {
        std::lock_guard<std::mutex> lk(sub_m_);
        ++subs_[id];
        log_info("preview demand +1: " + id + " -> " + std::to_string(subs_[id]));
    }
    void note_unsubscribe(const std::string& id) {
        std::lock_guard<std::mutex> lk(sub_m_);
        auto it = subs_.find(id);
        if (it == subs_.end()) return;
        if (--it->second <= 0) {
            subs_.erase(it);
            log_info("preview demand -1: " + id + " -> 0");
        }
    }
    bool wanted(const std::string& id) {
        std::lock_guard<std::mutex> lk(sub_m_);
        auto it = subs_.find(id);
        return it != subs_.end() && it->second > 0;
    }
    // Total number of live preview subscriptions (single channels + merge
    // walls).  The resource watchdog uses it to recycle the process only when
    // nobody is watching, so a maintenance restart is invisible.
    int viewer_count() {
        std::lock_guard<std::mutex> lk(sub_m_);
        int n = 0;
        for (auto& kv : subs_) n += kv.second;
        return n;
    }
    void publish(const std::string& task_id, const std::vector<unsigned char>& jpeg) {
        // "ts" is epoch milliseconds (system clock), so the browser can compute
        // the real frame age (Date.now() - ts) and show/act on it.  A steady
        // clock here was useless for that.
        const int64_t ts_epoch_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
        Json header = {{"taskId", task_id},
                       {"imageType", "jpeg"},
                       {"ImageType", "jpeg"},
                       {"ts", ts_epoch_ms},
                       {"dataLength", jpeg.size()}};
        std::string h = header.dump();
        auto packet = std::make_shared<std::vector<unsigned char>>();
        packet->reserve(4 + h.size() + jpeg.size());
        uint32_t n = static_cast<uint32_t>(h.size());
        packet->push_back(static_cast<unsigned char>((n >> 24) & 0xff));
        packet->push_back(static_cast<unsigned char>((n >> 16) & 0xff));
        packet->push_back(static_cast<unsigned char>((n >> 8) & 0xff));
        packet->push_back(static_cast<unsigned char>(n & 0xff));
        packet->insert(packet->end(), h.begin(), h.end());
        packet->insert(packet->end(), jpeg.begin(), jpeg.end());
        std::vector<std::shared_ptr<WsSession>> alive;
        {
            std::lock_guard<std::mutex> lk(m_);
            for (auto it = sessions_.begin(); it != sessions_.end();) {
                auto s = it->lock();
                if (!s) {
                    it = sessions_.erase(it);
                } else {
                    alive.push_back(s);
                    ++it;
                }
            }
        }
        for (auto& s : alive) {
            if (s->task_id() == task_id) s->send(packet);
        }
    }

private:
    std::mutex m_;
    std::vector<std::weak_ptr<WsSession>> sessions_;
    std::mutex sub_m_;
    std::map<std::string, int> subs_;
};

// ---------------------------------------------------------------------------
// 4 x (3x3) aggregate compositor
// ---------------------------------------------------------------------------
class Aggregator {
public:
    explicit Aggregator(StreamHub& hub) : hub_(hub) {
        if (std::getenv("AIDETECT_DISABLE_AGG")) {
            log_warn("aggregator disabled by AIDETECT_DISABLE_AGG");
            return;
        }
        for (int g = 0; g < 4; ++g) {
            // Until a task copies a tile or pushes a status card, the slot
            // shows the production "任务未配置" placeholder.
            groups_[g].is_empty.fill(true);
            groups_[g].thread = std::thread([this, g] { loop(g); });
            groups_[g].send_thread = std::thread([this, g] { send_loop(g); });
        }
    }
    // Age of the last merged frame published to a viewer, or 0 when nothing has
    // been published yet (so the watchdog never fires during startup).
    int64_t lastPublishAgeMs() const {
        const int64_t t = last_pub_ms_.load();
        return t == 0 ? 0 : (now_ms() - t);
    }
    ~Aggregator() {
        stop_ = true;
        for (auto& g : groups_) {
            g.cv.notify_all();
            g.out_cv.notify_all();
        }
        for (auto& g : groups_) {
            if (g.thread.joinable()) g.thread.join();
            if (g.send_thread.joinable()) g.send_thread.join();
        }
    }
    // ---- status card (rare path) -------------------------------------------
    // The reconnect card is still rendered on the CPU (FreeType text +
    // cv::imencode) and arrives as JPEG: it is a once-per-second event for a
    // dead channel, not a per-frame path.  The composer decodes it once per
    // change and keeps showing it until that channel produces a live tile.
    void update(int group, int slot, const std::vector<unsigned char>& jpeg) {
        if (group < 0 || group >= 4 || slot < 0 || slot >= 9) return;
        auto p = std::make_shared<std::vector<unsigned char>>(jpeg);
        Group& g = groups_[group];
        {
            std::lock_guard<std::mutex> lk(g.m);
            g.status_src[slot] = p;
            g.is_status[slot] = true;
            g.is_empty[slot] = false;
            g.dirty = true;
        }
        g.cv.notify_one();
    }

    // ---- live tile: device-to-device --------------------------------------
    // Production MergeInstance::onChannelImageArrived copies each channel's
    // frame into the merge canvas; only the merged canvas is JPEG encoded.
    // Doing the same removes the per-tile JPEG encode + decode round trip.
    // Measured 2026-12-01 with the round trip: nine watched channels produced
    // 18 JPU operations per merged frame on the VPU/JPU that is already busy
    // decoding 36 streams -> tile render 3.0~4.7 s, merge 1.1 fps and 3~10 s
    // video decode gaps (i.e. the "disconnected/reconnecting" the browser
    // showed).  One canvas copy per tile leaves exactly one JPEG encode per
    // merged frame, which is what the production box does.
    bool update_frame(int group, int slot, sail::BMImage& tile, sail::Bmcv& bmcv) {
        if (group < 0 || group >= 4 || slot < 0 || slot >= 9) return false;
        Group& g = groups_[group];
        {
            std::lock_guard<std::mutex> lk(g.canvas_m);
            if (!g.canvas) return false;
            const int x = (slot % 3) * 640;
            const int y = (slot / 3) * 360;
            if (bmcv.image_copy_to(tile, *g.canvas, x, y) != 0) return false;
        }
        {
            std::lock_guard<std::mutex> lk(g.m);
            g.is_status[slot] = false;
            g.is_empty[slot] = false;
            g.tile_ms[slot] = now_ms();
            g.dirty = true;
        }
        g.cv.notify_one();
        return true;
    }

    // Drop a stopped task's last frame so slot reuse cannot show a stale
    // camera/overlay from the previous task.
    void clear(int group, int slot) {
        if (group < 0 || group >= 4 || slot < 0 || slot >= 9) return;
        Group& g = groups_[group];
        {
            std::lock_guard<std::mutex> lk(g.m);
            g.status_src[slot].reset();
            g.is_status[slot] = false;
            g.is_empty[slot] = true;
            g.dirty = true;
        }
        g.cv.notify_one();
    }

private:
    struct Group {
        std::mutex m;
        std::condition_variable cv;
        // Status-card input; the composer decodes it only when the pointer
        // changes, so a dead channel costs one JPEG decode, not one per frame.
        std::array<std::shared_ptr<std::vector<unsigned char>>, 9> status_src;
        std::array<bool, 9> is_status{};
        std::array<bool, 9> is_empty{};  // paint the "no task" placeholder
        // Last live-tile timestamp per slot.  A tile older than the staleness
        // limit is not painted: without this, re-opening the merge wall showed
        // the frozen grid from when the viewer left and then "caught up".
        std::array<int64_t, 9> tile_ms{};
        // Guards the device canvas: task threads copy their tile in, the
        // composer thread encodes it.  Never held together with m.
        std::mutex canvas_m;
        std::unique_ptr<sail::BMImage> canvas;
    // Device copy of the composed canvas used for the JPEG encode outside
    // canvas_m: encoding a 1920x1080 frame (~100 ms) while holding the canvas
    // lock blocked every task's tile copy and, through the shared preview
    // thread, the single-channel render (2026-12-07 "merge smooth, single
    // stutters").
    std::unique_ptr<sail::BMImage> snap;
        std::thread thread;
        std::thread send_thread;
        std::shared_ptr<std::vector<unsigned char>> latest;
        std::mutex out_mu;
        std::condition_variable out_cv;
        bool has_new = false;
        bool dirty = false;
    };

    void loop(int g) {
        sail::Handle handle(0);
        sail::Bmcv bmcv(handle);
        cv::Mat placeholder_cv = cv::imread("/app/no_task.jpg");
        if (placeholder_cv.empty()) {
            placeholder_cv = cv::Mat::zeros(360, 640, CV_8UC3);
        } else {
            cv::resize(placeholder_cv, placeholder_cv, cv::Size(640, 360));
        }
        sail::BMImage placeholder_bm =
            sail::Bmcv::mat_to_bm_image(placeholder_cv);
        {
            std::lock_guard<std::mutex> lk(groups_[g].canvas_m);
            groups_[g].canvas = std::make_unique<sail::BMImage>(
                handle, 1080, 1920, FORMAT_BGR_PACKED, DATA_TYPE_EXT_1N_BYTE);
            groups_[g].snap = std::make_unique<sail::BMImage>(
                handle, 1080, 1920, FORMAT_BGR_PACKED, DATA_TYPE_EXT_1N_BYTE);
        }
        bool was_active = false;
        bool blank_stale_once = false;
        int64_t last_compose = 0;
        int64_t last_keepalive_ms = 0;
        // Compose triage (2026-12-01): "wait" is how long the loop waited for a
        // fresh tile, "compose" the copy/encode pass, "enc" the JPEG encode.
        int64_t stat_n = 0, stat_wait = 0, stat_compose = 0, stat_enc = 0;
        int64_t stat_t0 = now_ms();
        int64_t last_fail_log = 0;

        // Composer-only: the status JPEG we already painted for each slot.
        std::array<std::shared_ptr<std::vector<unsigned char>>, 9> seen_status;
        while (!stop_) {
            const std::string key = "all_" + std::to_string(g + 1);
            if (!hub_.wanted(key)) {
                was_active = false;
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
                continue;
            }
            const int64_t t_loop = now_ms();
            std::array<std::shared_ptr<std::vector<unsigned char>>, 9> st;
            std::array<bool, 9> is_status{}, is_empty{};
            std::array<int64_t, 9> tile_ms_snapshot{};
            {
                std::unique_lock<std::mutex> lk(groups_[g].m);
                if (!was_active) {
                    // A browser just subscribed: compose and send the current
                    // grid once even if all tiles are static.
                    was_active = true;
                    groups_[g].dirty = true;
                    // Only THIS first frame may blank stale tiles (the grid from
                    // when the viewer left must not be shown as if it were
                    // live).  Applying the staleness test on every compose made
                    // a channel whose tile render occasionally takes >2s (4K /
                    // heavy) flicker between the black "任务未配置" placeholder
                    // and its picture (2026-12-13).
                    blank_stale_once = true;
                }
                groups_[g].cv.wait_for(lk, std::chrono::milliseconds(200),
                                       [&] { return stop_ || groups_[g].dirty; });
                if (stop_) break;
                // A merge wall with no tasks (or only stopped tasks) has no
                // tile updates, so nothing would ever mark it dirty again and
                // a late viewer could wait forever for a picture.  Re-publish
                // the all-"任务未配置" grid once a second while it is watched.
                bool all_empty = true;
                for (int i = 0; i < 9; ++i) {
                    if (!groups_[g].is_empty[i]) { all_empty = false; break; }
                }
                const int64_t t_keep = now_ms();
                if (!groups_[g].dirty && all_empty &&
                    t_keep - last_keepalive_ms >= 1000) {
                    groups_[g].dirty = true;
                    last_keepalive_ms = t_keep;
                }
                if (!groups_[g].dirty) continue;
                groups_[g].dirty = false;
                st = groups_[g].status_src;
                is_status = groups_[g].is_status;
                is_empty = groups_[g].is_empty;
                tile_ms_snapshot = groups_[g].tile_ms;
            }
            const int64_t t_got = now_ms();
            int64_t now = now_ms();
            int64_t wait = 100 - (now - last_compose);
            if (wait > 0) {
                std::this_thread::sleep_for(std::chrono::milliseconds(wait));
                now = now_ms();
            }
            // Slot start is recorded after pacing, so encode time cannot make
            // the merge run faster than 10fps.
            last_compose = now;
            std::vector<unsigned char> buf;
            int64_t t_enc0 = now, t_enc1 = now;
            bool encoded = false;
            sail::BMImage* encode_src = nullptr;
            {
                std::lock_guard<std::mutex> lk(groups_[g].canvas_m);
                sail::BMImage& canvas = *groups_[g].canvas;
                for (int i = 0; i < 9; ++i) {
                    const int x = (i % 3) * 640;
                    const int y = (i / 3) * 360;
                    if (is_empty[i]) {
                        bmcv.image_copy_to(placeholder_bm, canvas, x, y);
                        continue;
                    }
                    // A live tile frozen for more than 2s (the viewer left and
                    // the task stopped rendering tiles) must not be shown as if
                    // it were current: paint the placeholder until it refreshes.
                    if (blank_stale_once && !is_status[i] &&
                        tile_ms_snapshot[i] > 0 &&
                        now_ms() - tile_ms_snapshot[i] > 5000) {
                        bmcv.image_copy_to(placeholder_bm, canvas, x, y);
                        continue;
                    }
                    if (!is_status[i]) continue;  // live tile already painted
                    if (!st[i] || st[i]->empty()) continue;
                    if (seen_status[i] == st[i]) continue;  // already painted
                    if (!jpeg_markers_ok(*st[i])) continue;
                    sail::BMImage img =
                        bmcv.imdecode(st[i]->data(), st[i]->size());
                    if (img.width() <= 0 || img.height() <= 0) continue;
                    if (img.width() == 640 && img.height() == 360) {
                        bmcv.image_copy_to(img, canvas, x, y);
                    } else {
                        sail::BMImage r = bmcv.resize(
                            img, 640, 360, bmcv_resize_algorithm::BMCV_INTER_LINEAR);
                        bmcv.image_copy_to(r, canvas, x, y);
                    }
                    seen_status[i] = st[i];
                }
                blank_stale_once = false;
                // Device-to-device copy (~1-3 ms) so the ~100 ms JPEG encode
                // runs OUTSIDE canvas_m; otherwise every tile copy waits a
                // whole encode and the single-channel preview (same thread)
                // stutters.
                encode_src = &canvas;
                if (groups_[g].snap &&
                    bmcv.image_copy_to(canvas, *groups_[g].snap, 0, 0) == 0) {
                    encode_src = groups_[g].snap.get();
                }
            }
            t_enc0 = now_ms();
            {
                // Hardware JPU when AIDETECT_HW_JPEG=1 (one worker thread,
                // see jpeg_hw.hpp), CPU libjpeg otherwise.  CPU imencode is
                // ~110-150 ms for 1080p while 36 streams decode, which caps
                // the merge wall at ~5 fps.
                // 2026-12-07: no outer jpeg_hw_mutex here and no canvas_m;
                // encode_jpeg serialises only the JPU path.
                encoded = encode_jpeg(bmcv, *encode_src, buf);
            }
                t_enc1 = now_ms();
                // Evidence for the recurring "wall frozen but decoding runs"
                // incident: a single encode that takes seconds means the
                // device->CPU copy is queued behind a saturated VPP/CDMA.
                if (t_enc1 - t_enc0 > 2000) {
                    log_warn("aggregate encode slow: group " + std::to_string(g) +
                             " took " + std::to_string(t_enc1 - t_enc0) + "ms");
                }
                encoded = encoded && !buf.empty();
                if (!encoded || buf.empty()) {
                    const int64_t tnow = now_ms();
                    if (tnow - last_fail_log > 10000) {
                        last_fail_log = tnow;
                        log_warn("aggregate encode failed for group " +
                                 std::to_string(g));
                    }
                }
            if (!encoded || buf.empty()) continue;
            {
                std::lock_guard<std::mutex> lk(groups_[g].out_mu);
                groups_[g].latest =
                    std::make_shared<std::vector<unsigned char>>(buf);
                groups_[g].has_new = true;
            }
            groups_[g].out_cv.notify_one();
            {
                const int64_t t_done = now_ms();
                ++stat_n;
                stat_wait += t_got - t_loop;
                stat_compose += t_done - t_got;
                stat_enc += t_enc1 - t_enc0;
                const int64_t span = t_done - stat_t0;
                if (profiling() && span >= 5000 && stat_n > 0) {
                    log_info("agg g=" + std::to_string(g) +
                             " fps=" + std::to_string(stat_n * 1000 / span) +
                             " wait_ms=" + std::to_string(stat_wait / stat_n) +
                             " compose_ms=" +
                             std::to_string(stat_compose / stat_n) +
                             " enc_ms=" + std::to_string(stat_enc / stat_n) +
                             " jpeg_kb=" + std::to_string(buf.size() / 1024));
                    stat_n = stat_wait = stat_compose = stat_enc = 0;
                    stat_t0 = t_done;
                }
            }
        }
    }

    void send_loop(int g) {
        const std::string key = "all_" + std::to_string(g + 1);
        while (!stop_) {
            std::shared_ptr<std::vector<unsigned char>> b;
            {
                std::unique_lock<std::mutex> lk(groups_[g].out_mu);
                groups_[g].out_cv.wait_for(
                    lk, std::chrono::milliseconds(200),
                    [&] { return stop_ || groups_[g].has_new; });
                if (stop_) break;
                if (!groups_[g].has_new || !groups_[g].latest) continue;
                b = groups_[g].latest;
                groups_[g].has_new = false;
            }
            if (b && !b->empty()) {
                hub_.publish(key, *b);
                last_pub_ms_ = now_ms();
            }
        }
    }
    StreamHub& hub_;
    std::array<Group, 4> groups_;
    std::atomic<bool> stop_{false};
    std::atomic<int64_t> last_pub_ms_{0};
};

// ---------------------------------------------------------------------------
// metrics
// ---------------------------------------------------------------------------
inline int read_temp_c(const char* path) {
    std::ifstream f(path);
    long milli = 0;
    if (!(f >> milli)) return 0;
    if (milli > 1000) milli /= 1000;
    if (milli < -40 || milli > 150) return 0;
    return static_cast<int>(milli);
}

inline Json algorithm_catalog() {
    auto p = [](const char* code, const char* name, const char* type, double def,
                const char* desc) {
        return Json{{"code", code}, {"name", name}, {"type", type},
                    {"default", def}, {"desc", desc}};
    };
    Json algs = Json::array();
    // 人数监控（人头）has been removed (2026-12-01, parity with
    // test/aibox-model-web): the head bmodel, its postprocess and this catalog
    // entry are all gone.  Do not re-add.
    // 2026-12-11 (iteration 101): parameter set aligned with the reference
    // (test/aibox-model-web/algorithms.py).  人员聚集 has NO conf/nms of its
    // own - it clusters the people base boxes - and the cluster geometry is
    // controlled by cluster_width_expand_ratio (2.5) / cluster_people_threshold
    // (3), with the usual keep/repeat timing.
    algs.push_back({{"code", "people_gather"}, {"name", "人员聚集"},
                    {"model", "people"}, {"target", "People"},
                    {"params", Json::array({p("cluster_people_threshold", "聚集人数阈值", "int", 3, "同一聚集组内至少几个人才输出聚集框"),
                                            p("cluster_width_expand_ratio", "聚集框扩展比例", "float", 2.5, "每个人形框按“宽×该比例”扩成正方形候选区（x 居中、y 取人形框顶）"),
                                            p("keep_sec", "持续确认", "float", 5.0, "聚集组连续存在多少秒后由蓝框变红框"),
                                            p("repeat_sec", "上报间隔", "float", 30.0, "同一聚集组两次上报的最小间隔")})}});
    // 安全帽检测（旧 4 类）: helmet.bmodel 224x224 4 头分类器, 顶部 70% 裁剪，
    // 低于阈值再用整人框判一次取最大。
    algs.push_back({{"code", "helmet"}, {"name", "安全帽检测（旧 4 类）"},
                    {"model", "helmet"}, {"target", "未戴安全帽"},
                    {"params", Json::array({p("conf_thresh", "未佩戴阈值", "float", 0.8, "out1 class0 未佩戴安全帽概率阈值（生产 0.8）"),
                                            p("nms_thresh", "NMS 阈值", "float", 0.7, "NMS 阈值"),
                                            p("exceed_num", "触发人数", "int", 1, "未戴安全帽人数达到该值才开始计时"),
                                            p("keep_sec", "持续确认", "float", 5.0, "连续未戴多少秒后由蓝框变红框"),
                                            p("repeat_sec", "上报间隔", "float", 30.0, "0 = 每个目标只报一次"),
                                            p("crop_ratio", "裁剪比例", "float", 0.7, "从人形框顶部截取的高度比例；低于阈值再用整人框判一次取最大")})}});
    // 2026-12-29 (iteration 137): 对齐 aibox-model-web v0.5.1 —— 反光衣固定整人框
    // （不做顶部裁剪），因此本算法目录没有 crop_ratio 参数。
    algs.push_back({{"code", "vest"}, {"name", "反光衣检测"},
                    {"model", "helmet"}, {"target", "未穿反光衣"},
                    {"params", Json::array({p("conf_thresh", "置信度", "float", 0.3, "人形基座置信度"),
                                            p("nms_thresh", "NMS", "float", 0.7, "NMS 阈值"),
                                            p("exceed_num", "触发人数", "int", 1, "未穿反光衣人数"),
                                            p("attr_thresh", "告警阈值", "float", 0.7, "未穿阈值（整人框分类，不做顶部裁剪；对齐 aibox-model-web 默认 0.7；alpha=1/255 下未穿 0.88~0.92、穿 0.09~0.15）")})}});
    algs.push_back({{"code", "smoking_call"}, {"name", "抽烟打电话检测"},
                    {"model", "behavior"}, {"target", "抽烟/打电话"},
                    {"params", Json::array({p("conf_thresh", "置信度", "float", 0.4, "生产默认 0.4"),
                                            p("nms_thresh", "NMS", "float", 0.7, "NMS 阈值"),
                                            p("exceed_num", "触发人数", "int", 1, "行为人数")})}});
    return Json{{"status", "ok"}, {"algorithms", algs}};
}
inline Json get_occupancy() {
    Json j;
    try {
        auto s1 = read_cpu_sample();
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        auto s2 = read_cpu_sample();
        auto dt = s2.total - s1.total;
        auto di = s2.idle - s1.idle;
        int cpu = dt > 0 ? static_cast<int>((1.0 - static_cast<double>(di) / dt) * 100) : 0;
        int tpu = sail::get_tpu_util(0);
        auto vpu = sail::get_vpu_util(0);
        auto vpp = sail::get_vpp_util(0);
        auto dev = sail::get_dev_stat(0);
        int mem_pct = read_mem_percent();
        double disk = disk_free_gb("/data");
        int chip = 0, board = 0;
        try { chip = sail::get_chip_temp(0); } catch (...) {}
        try { board = sail::get_board_temp(0); } catch (...) {}
        // The SDK may return 0 when the thermal device is not bound; read the
        // standard Linux hwmon/thermal sysfs as a fallback.
        if (chip <= 0) chip = read_temp_c("/sys/class/hwmon/hwmon0/temp1_input");
        if (board <= 0) board = read_temp_c("/sys/class/thermal/thermal_zone0/temp");
        // 2026-12-17 (v1.4.76): the .NET HomeBasicInfo reports the aibox-api
        // container's bridge MAC (02:42:ac:11:00:02) as 设备标识, which is not
        // the device.  The AI container runs with --network host, so expose the
        // host eth0 MAC here; the home page prefers this value.
        std::string device_mac;
        {
            std::ifstream nf("/sys/class/net/eth0/address");
            std::string raw;
            if (std::getline(nf, raw)) {
                for (char ch : raw) {
                    if (ch == ':') continue;
                    if (ch >= 'a' && ch <= 'f') ch = static_cast<char>(ch - 'a' + 'A');
                    if ((ch >= '0' && ch <= '9') || (ch >= 'A' && ch <= 'F'))
                        device_mac.push_back(ch);
                }
            }
        }
        int dev_used = 0;
        if (dev.size() >= 2 && dev[0] > 0) dev_used = static_cast<int>(dev[1] * 100 / dev[0]);
        auto pct = [](int v) {
            if (v < 0 || v > 100) return 0;
            return v;
        };
        j = {{"status", "ok"},
             {"msg", "返回资源占用率值"},
             {"cpu", pct(cpu)},
             {"mem", pct(mem_pct)},
             {"disk_free", std::round(disk * 100) / 100},
             {"tpu", pct(tpu)},
             {"vpu_1", vpu.size() > 0 ? pct(vpu[0]) : 0},
             {"vpu_2", vpu.size() > 1 ? pct(vpu[1]) : 0},
             {"vpu_3", vpu.size() > 2 ? pct(vpu[2]) : 0},
             {"vpp_1", vpp.size() > 0 ? pct(vpp[0]) : 0},
             {"vpp_2", vpp.size() > 1 ? pct(vpp[1]) : 0},
             {"memory", pct(dev_used)},
             {"chip_temp", chip},
             {"board_temp", board},
             {"device_mac", device_mac}};
    } catch (const std::exception& e) {
        j = {{"status", "error"}, {"msg", std::string("返回资源占用率值失败: ") + e.what()}};
    }
    return j;
}

// ---------------------------------------------------------------------------
// URL / query
// ---------------------------------------------------------------------------
struct RequestTarget {
    std::string path;
    std::map<std::string, std::string> query;
};

inline RequestTarget parse_target(const std::string& target) {
    RequestTarget out;
    size_t q = target.find('?');
    out.path = q == std::string::npos ? target : target.substr(0, q);
    if (q == std::string::npos) return out;
    std::string qs = target.substr(q + 1);
    size_t start = 0;
    while (start <= qs.size()) {
        size_t amp = qs.find('&', start);
        std::string part = qs.substr(start, amp == std::string::npos ? std::string::npos : amp - start);
        size_t eq = part.find('=');
        if (eq != std::string::npos) {
            std::string k = part.substr(0, eq);
            std::string v = part.substr(eq + 1);
            // minimal percent decode
            std::string dv;
            for (size_t i = 0; i < v.size(); ++i) {
                if (v[i] == '%' && i + 2 < v.size()) {
                    auto hex = [](char c) {
                        if (c >= '0' && c <= '9') return c - '0';
                        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
                        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
                        return 0;
                    };
                    dv.push_back(static_cast<char>(hex(v[i + 1]) * 16 + hex(v[i + 2])));
                    i += 2;
                } else {
                    dv.push_back(v[i] == '+' ? ' ' : v[i]);
                }
            }
            out.query[k] = dv;
        }
        if (amp == std::string::npos) break;
        start = amp + 1;
    }
    return out;
}

inline Json parse_json_or_null(const std::string& body) {
    try { return Json::parse(body); } catch (...) { return Json(); }
}

// ---------------------------------------------------------------------------
// task manager + HTTP server
// ---------------------------------------------------------------------------
class TaskManager {
public:
    TaskManager(AppConfig cfg, ModelScheduler& model, DecodePool& decode_pool,
                StreamHub& hub, Aggregator& agg, Jwt jwt)
        : cfg_(std::move(cfg)), model_(model), decode_pool_(decode_pool),
          hub_(hub), agg_(agg), jwt_(std::move(jwt)) {}

    Json start(const std::string& task_id) {
        Json resp;
        if (tasks_.count(task_id)) {
            return {{"status", "ok"}, {"msg", "任务 " + task_id + " 已经在运行中"}};
        }
        TaskConfig tc;
        try {
            tc = fetch_config(task_id);
            cfg_sig_[task_id] = config_signature(tc);
        } catch (const std::exception& e) {
            return {{"status", "error"}, {"msg", std::string("拉取任务配置失败: ") + e.what()}};
        }
        int group = 0, slot = 0;
        if (!assign_slot(task_id, group, slot)) {
            return {{"status", "error"}, {"msg", "没有可用的合流槽位"}};
        }
        auto task = std::make_shared<Task>(
            tc, group, slot, cfg_, model_, decode_pool_,
            [this](const std::string& id, const std::vector<unsigned char>& jpeg) {
                hub_.publish(id, jpeg);
            },
            [this](const std::string& id, int g, int s,
                   const std::vector<unsigned char>& jpeg) {
                agg_.update(g, s, jpeg);
            },
            [this, task_id]() { return hub_.wanted(task_id); },
            [this, group]() {
                return hub_.wanted("all_" + std::to_string(group + 1));
            },
            [this](const std::string& id, const Json& report) { report_alarm(id, report); });
        // Device-to-device merge tiles: the task renders 640x360 BGR and the
        // aggregator copies it into the shared canvas.  Status cards keep using
        // the JPEG tile_cb_ above.
        task->set_tile_frame_cb(
            [this](int g, int s, sail::BMImage& tile, sail::Bmcv& bmcv) {
                agg_.update_frame(g, s, tile, bmcv);
            });
        // Apply the global recording window (参数配置) to the new task.
        task->set_recording_params(rec_duration_s_.load(), rec_ratio_.load());
        {
            std::lock_guard<std::mutex> lk(m_);
            tasks_[task_id] = task;
            started_ms_[task_id] = now_ms();
            stopped_ms_.erase(task_id);
        }
        task->start();
        log_info("task started: " + task_id + " group=" + std::to_string(group) +
                 " slot=" + std::to_string(slot));
        return {{"status", "ok"},
                {"msg", "任务 " + task_id + " 已启动"},
                {"pid", static_cast<int>(getpid())}};
    }

    Json stop(const std::string& task_id) {
        std::shared_ptr<Task> task;
        {
            std::lock_guard<std::mutex> lk(m_);
            auto it = tasks_.find(task_id);
            if (it == tasks_.end()) {
                stopped_ms_[task_id] = now_ms();
                started_ms_.erase(task_id);
                return {{"status", "ok"}, {"msg", "任务 " + task_id + " 已停止"}};
            }
            task = it->second;
        }
        int group = task->group();
        int slot = task->slot();
        task->stop();
        agg_.clear(group, slot);
        // A decoder read can block indefinitely even after the gateway is
        // killed. Do the join in a detached cleanup thread so the HTTP stop
        // request always returns; the Task shared_ptr keeps the object alive.
        std::thread([task]() { task->join(); }).detach();
        bool group_idle = false;
        {
            std::lock_guard<std::mutex> lk(m_);
            used_.erase({group, slot});
            tasks_.erase(task_id);
            stopped_ms_[task_id] = now_ms();
            started_ms_.erase(task_id);
            group_idle = true;
            for (auto& kv : tasks_) {
                if (kv.second->group() == group) {
                    group_idle = false;
                    break;
                }
            }
        }
        const char* mode = std::getenv("AIDETECT_DECODE_MODE");
        if (group_idle && mode && std::string(mode) == "multi")
            decode_pool_.reset_group(group);
        log_info("task stopped: " + task_id);
        return {{"status", "ok"}, {"msg", "任务 " + task_id + " 已停止"}};
    }

    Json list() {
        std::lock_guard<std::mutex> lk(m_);
        Json running = Json::array();
        for (auto& kv : tasks_) running.push_back(kv.second->status());
        return {{"running", running}};
    }

    Json scheduler_stats() { return model_.stats(); }

    // 2026-12-15 (v1.4.72): equipment-load estimate for the Web UI warning.
    // The UI calls this when the user adds algorithms / saves a task / starts
    // a task.  It never limits anything: it reports the current load and (with
    // add_tasks / add_algos) the projected load, each graded ok/warn/critical.
    // Sources: running tasks' status (resolution, fps, models), the SDK
    // occupancy (tpu/cpu/mem), the process's dmabuf fds / RSS and /proc/loadavg.
    // Decode demand is normalized to 1080p@25 equivalents (capacity 32.0);
    // the inference projection scales the current TPU% by the added model
    // instances (the per-instance slope is measured from the running config).
    Json capacity_estimate(const std::map<std::string, std::string>& query) {
        auto qnum = [&](const char* key, double dflt, double lo, double hi) {
            auto it = query.find(key);
            if (it == query.end()) return dflt;
            double v = dflt;
            try {
                v = std::stod(it->second);
            } catch (...) {
                return dflt;
            }
            return std::max(lo, std::min(hi, v));
        };
        auto envnum = [](const char* key, double dflt) {
            const char* e = std::getenv(key);
            if (!e || !*e) return dflt;
            try {
                return std::stod(e);
            } catch (...) {
                return dflt;
            }
        };
        const double add_tasks = qnum("add_tasks", 0, -64, 64);
        const double add_algos = qnum("add_algos", 0, -512, 1024);
        const double detect_ms = qnum("detect_interval_ms", 300, 50, 5000);
        const double add_w = qnum("add_width", 1920, 16, 8192);
        const double add_h = qnum("add_height", 1080, 16, 8192);
        const double add_fps = qnum("add_fps", 25, 1, 60);

        const double cap = envnum("AIDETECT_CAP_DECODE_EQ", 32.0);
        const double pct_warn = envnum("AIDETECT_CAP_DECODE_WARN_PCT", 85.0);
        const double pct_crit = envnum("AIDETECT_CAP_DECODE_CRIT_PCT", 95.0);
        const double ratio_warn = envnum("AIDETECT_CAP_RATIO_WARN", 0.90);
        const double ratio_crit = envnum("AIDETECT_CAP_RATIO_CRIT", 0.80);
        const double tpu_warn = envnum("AIDETECT_CAP_TPU_WARN", 75.0);
        const double tpu_crit = envnum("AIDETECT_CAP_TPU_CRIT", 85.0);
        const double cpu_warn = envnum("AIDETECT_CAP_CPU_WARN", 80.0);
        const double cpu_crit = envnum("AIDETECT_CAP_CPU_CRIT", 90.0);
        const double load_warn = envnum("AIDETECT_CAP_LOAD_WARN", 6.0);
        const double load_crit = envnum("AIDETECT_CAP_LOAD_CRIT", 7.5);
        const double dma_warn = envnum("AIDETECT_CAP_DMABUF_WARN", 1000.0);
        const double dma_crit = envnum("AIDETECT_CAP_DMABUF_CRIT", 1300.0);
        const double rss_warn = envnum("AIDETECT_CAP_RSS_WARN_MB", 1600.0);
        const double rss_crit = envnum("AIDETECT_CAP_RSS_CRIT_MB", 1900.0);
        const double bm_warn = envnum("AIDETECT_CAP_BMEM_WARN", 70.0);
        const double bm_crit = envnum("AIDETECT_CAP_BMEM_CRIT", 85.0);

        double units = 0.0, pix_sum = 0.0, ratio_num = 0.0, decoded_fps = 0.0;
        int tasks_running = 0, tasks_ok = 0, algo_instances = 0;
        std::vector<std::shared_ptr<Task>> ts;
        {
            std::lock_guard<std::mutex> lk(m_);
            for (auto& kv : tasks_) ts.push_back(kv.second);
        }
        for (auto& t : ts) {
            if (!t) continue;
            Json s = t->status();
            ++tasks_running;
            const std::string health = s.value("health", std::string());
            if (health == "ok") ++tasks_ok;
            if (s.contains("models") && s["models"].is_array())
                algo_instances += static_cast<int>(s["models"].size());
            double w = 0.0, h = 0.0;
            const std::string res = s.value("resolution", std::string());
            const size_t x = res.find('x');
            if (x != std::string::npos) {
                try {
                    w = std::stod(res.substr(0, x));
                    h = std::stod(res.substr(x + 1));
                } catch (...) {
                }
            }
            const bool known = w > 0 && h > 0;
            const double fps = s.value("fps", 0.0);
            // Sources that really run at ~10 fps (many group-cloud 720p relays)
            // are not a decode shortfall: a measured fps <= 12 counts as a
            // 10 fps source (0.4 of the 25 fps demand) instead of 25 fps.
            const double src_fps = (health == "ok" && fps > 0.0 && fps <= 12.0) ? 10.0 : 25.0;
            if (known) {
                units += (w * h) / (1920.0 * 1080.0) * (src_fps / 25.0);
                if (health == "ok") {
                    const double ratio =
                        fps > 12.0 ? std::min(1.0, fps / 25.0) : 1.0;
                    pix_sum += w * h;
                    ratio_num += w * h * ratio;
                }
            }
            if (health == "ok") decoded_fps += fps;
        }
        const double decode_ratio = pix_sum > 0.0 ? ratio_num / pix_sum : 1.0;

        Json occ = get_occupancy();
        const double tpu = occ.value("tpu", 0);
        const double cpu = occ.value("cpu", 0);
        const double mem = occ.value("mem", 0);
        const double bm_mem = occ.value("memory", 0);
        int dmabuf = 0;
        try {
            for (auto& e : std::filesystem::directory_iterator("/proc/self/fd")) {
                std::error_code ec;
                auto tgt = std::filesystem::read_symlink(e.path(), ec);
                if (!ec && tgt.string().find("dmabuf") != std::string::npos) ++dmabuf;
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
        double load1 = 0.0;
        {
            std::ifstream lf("/proc/loadavg");
            lf >> load1;
        }

        // Grade one metric set: 0 ok / 1 warn / 2 critical + human reasons.
        auto grade = [&](double units_v, double ratio_v, double tpu_v, double cpu_v,
                         double load_v, double dma_v, double rss_v, double bm_v,
                         Json& reasons) {
            int lvl = 0;
            auto put = [&](int l, const std::string& msg) {
                lvl = std::max(lvl, l);
                reasons.push_back(msg);
            };
            auto one = [](double v) {
                std::ostringstream o;
                o.setf(std::ios::fixed);
                o.precision(1);
                o << v;
                return o.str();
            };
            const double pct = cap > 0 ? units_v / cap * 100.0 : 0.0;
            if (pct >= pct_crit)
                put(2, "解码需求 " + one(units_v) + "/" + one(cap) +
                           " 等效（" + one(pct) + "%），已超过硬件解码能力");
            else if (pct >= pct_warn)
                put(1, "解码需求 " + one(units_v) + "/" + one(cap) +
                           " 等效（" + one(pct) + "%），接近硬件解码上限");
            if (ratio_v <= ratio_crit)
                put(2, "实测解码帧率只有标称源的 " + one(ratio_v * 100.0) +
                           "%，解码已经跟不上");
            else if (ratio_v < ratio_warn)
                put(1, "实测解码帧率只有标称源的 " + one(ratio_v * 100.0) +
                           "%，继续加任务会掉帧");
            if (tpu_v >= tpu_crit)
                put(2, "TPU 占用 " + one(tpu_v) + "%（≥" + one(tpu_crit) +
                           "%），推理算力已接近上限");
            else if (tpu_v >= tpu_warn)
                put(1, "TPU 占用 " + one(tpu_v) + "%（≥" + one(tpu_warn) +
                           "%），推理算力开始紧张");
            if (cpu_v >= cpu_crit)
                put(2, "CPU 占用 " + one(cpu_v) + "%，已接近满载");
            else if (cpu_v >= cpu_warn)
                put(1, "CPU 占用 " + one(cpu_v) + "%，负载偏高");
            if (load_v >= load_crit)
                put(2, "系统负载 " + one(load_v) + "（8 核），已过载");
            else if (load_v >= load_warn)
                put(1, "系统负载 " + one(load_v) + "，接近 8 核满载");
            if (dma_v >= dma_crit)
                put(2, "dmabuf 句柄 " + one(dma_v) + "（≥" + one(dma_crit) +
                           "），看门狗将回收进程并可能卡住 VPU");
            else if (dma_v >= dma_warn)
                put(1, "dmabuf 句柄 " + one(dma_v) + "（软限 " + one(dma_warn) +
                           " / 硬限 1500），长时间运行会触发看门狗");
            if (rss_v >= rss_crit)
                put(2, "进程内存 " + one(rss_v) + "MB（看门狗 2000MB）");
            else if (rss_v >= rss_warn)
                put(1, "进程内存 " + one(rss_v) + "MB，接近看门狗上限");
            if (bm_v >= bm_crit)
                put(2, "BM 内存占用 " + one(bm_v) + "%");
            else if (bm_v >= bm_warn)
                put(1, "BM 内存占用 " + one(bm_v) + "%");
            return lvl;
        };
        auto level_name = [](int l) {
            return l >= 2 ? std::string("critical")
                          : (l >= 1 ? std::string("warn") : std::string("ok"));
        };

        Json now_reasons = Json::array();
        const int now_level = grade(units, decode_ratio, tpu, cpu, load1, dmabuf,
                                    rss_mb, bm_mem, now_reasons);
        Json out;
        out["status"] = "ok";
        out["level"] = level_name(now_level);
        out["reasons"] = now_reasons;
        auto round2 = [](double v) { return std::round(v * 100.0) / 100.0; };
        out["metrics"] = {{"tasks_running", tasks_running},
                          {"tasks_ok", tasks_ok},
                          {"decode_units", round2(units)},
                          {"decode_capacity", cap},
                          {"decode_pct", round2(cap > 0 ? units / cap * 100.0 : 0)},
                          {"decoded_fps", round2(decoded_fps)},
                          {"decode_ratio", round2(decode_ratio)},
                          {"algo_instances", algo_instances},
                          {"tpu", tpu},
                          {"cpu", cpu},
                          {"mem", mem},
                          {"memory", bm_mem},
                          {"load1", round2(load1)},
                          {"dmabuf", dmabuf},
                          {"rss_mb", rss_mb}};
        out["thresholds"] = {{"decode_units", cap},
                             {"decode_pct_warn", pct_warn},
                             {"decode_pct_crit", pct_crit},
                             {"ratio_warn", ratio_warn},
                             {"ratio_crit", ratio_crit},
                             {"tpu_warn", tpu_warn},
                             {"tpu_crit", tpu_crit},
                             {"cpu_warn", cpu_warn},
                             {"cpu_crit", cpu_crit},
                             {"load_warn", load_warn},
                             {"load_crit", load_crit},
                             {"dmabuf_warn", dma_warn},
                             {"dmabuf_crit", dma_crit},
                             {"rss_warn_mb", rss_warn},
                             {"rss_crit_mb", rss_crit},
                             {"bmem_warn", bm_warn},
                             {"bmem_crit", bm_crit}};
        if (add_tasks != 0.0 || add_algos != 0.0) {
            // Decode projection: a new task is assumed to decode at add_w x
            // add_h @ add_fps (the UI cannot probe before saving; 1080p@25 is
            // the default).  decode_ratio is unchanged (no history yet).
            const double p_units =
                std::max(0.0, units + add_tasks *
                                        (add_w * add_h / (1920.0 * 1080.0)) *
                                        (add_fps / 25.0));
            // Inference projection: per-instance TPU slope measured on this box
            // from the running configuration, scaled by the requested cadence.
            double slope = algo_instances > 0 ? tpu / algo_instances : 0.25;
            slope = std::max(0.05, std::min(2.0, slope));
            const double p_tpu =
                std::max(0.0, tpu + add_algos * slope * (300.0 / detect_ms));
            const double per_task_cpu = tasks_running > 0 ? cpu / tasks_running : 6.0;
            const double per_algo_cpu =
                algo_instances > 0 ? cpu / algo_instances * 0.5 : 0.3;
            const double p_cpu =
                std::max(0.0, cpu + add_tasks * per_task_cpu + add_algos * per_algo_cpu);
            const double per_task_load =
                tasks_running > 0 ? load1 / tasks_running : 0.35;
            const double p_load = std::max(0.0, load1 + add_tasks * per_task_load);
            const double per_task_dma =
                tasks_running > 0 ? double(dmabuf) / tasks_running : 28.0;
            const double p_dma = std::max(0.0, dmabuf + add_tasks * per_task_dma);
            Json p_reasons = Json::array();
            const int p_level = grade(p_units, decode_ratio, p_tpu, p_cpu, p_load,
                                      p_dma, rss_mb, bm_mem, p_reasons);
            out["proposal"] = {
                {"add_tasks", add_tasks},
                {"add_algos", add_algos},
                {"detect_interval_ms", detect_ms},
                {"level", level_name(p_level)},
                {"reasons", p_reasons},
                {"metrics",
                 {{"decode_units", round2(p_units)},
                  {"decode_capacity", cap},
                  {"decode_pct", round2(cap > 0 ? p_units / cap * 100.0 : 0)},
                  {"tpu", round2(p_tpu)},
                  {"cpu", round2(p_cpu)},
                  {"load1", round2(p_load)},
                  {"dmabuf", static_cast<int>(std::llround(p_dma))},
                  {"algo_instances",
                   static_cast<int>(std::llround(algo_instances + add_algos))}}}};
        }
        return out;
    }
    // Graceful global teardown (used by the resource watchdog before the
    // process exits).  Closing every decoder sends RTSP TEARDOWN so the
    // upstream ISC session table is released; an abrupt _exit left the stale
    // sessions behind and ISC then answered 500 to every channel until they
    // timed out, which is exactly the "all channels dark" outage.
    void stop_all() {
        std::vector<std::shared_ptr<Task>> all;
        {
            std::lock_guard<std::mutex> lk(m_);
            for (auto& kv : tasks_) all.push_back(kv.second);
            tasks_.clear();
            used_.clear();
        }
        for (auto& t : all) t->stop();
        for (auto& t : all) t->join();
        log_info("stop_all: " + std::to_string(all.size()) + " tasks stopped");
    }

    // After a container/process restart, tasks that the UI still shows as
    // running must be restored. The database is the source of truth.
    static std::string config_signature(const TaskConfig& tc) {
        std::ostringstream s;
        for (auto& m : tc.models) {
            s << m.name << ':' << m.conf << ',' << m.conf_no_helmet << ','
              << m.keep_sec << ',' << m.repeat_sec << ',' << m.attr_thresh
              << ',' << m.people_conf << ',' << (m.people_deep ? 1 : 0)
              << ',' << m.exceed << ',' << m.nms << ',' << m.sensitivity
              << ',' << m.calling_keep_sec << ',' << m.playing_keep_sec
              << ',' << m.smoking_keep_sec << ',' << m.smoking_thresh
              << ',' << m.calling_thresh << ',' << m.phone_thresh
              << ',' << m.cluster_expand << ',' << m.cluster_people
              << ',' << m.crop_ratio << ',' << m.crop_expand
              << ',' << m.max_crop_persons << ',' << m.detect_interval_ms
              << ',' << (m.behavior_enable_smoking ? 1 : 0)
              << ',' << (m.behavior_enable_calling ? 1 : 0)
              << ',' << (m.behavior_enable_playing ? 1 : 0)
              << ';';
            // ROI edits are persisted to tb_task_area by the .NET API but the
            // running Task only reads taskArea at construction.  Include the
            // normalized polygons in the config signature so the existing 10s
            // poll restarts the task and immediately starts drawing the new
            // region line (14K saved an ROI but preview had no green line).
            for (auto& poly : m.polygons) {
                for (auto& p : poly) s << p.first << ',' << p.second << ';';
                s << '|';
            }
        }
        return s.str();
    }

    void reconcile_from_backend() {
        if (!cfg_.config_file.empty()) return;
        try {
            std::string url = cfg_.config_base +
                              "/aibox/api/Task/GetTaskPage?PageIndex=1&PageSize=200";
            std::map<std::string, std::string> headers{
                {"Authorization", "Bearer " + jwt_.create("admin")}};
            auto r = HttpClient::get(url, headers, 5000);
            if (r.status != 200) {
                log_warn("task reconcile: http " + std::to_string(r.status));
                return;
            }
            Json root = Json::parse(r.body);
            if (!root.contains("data") || !root["data"].contains("list")) return;
            int started = 0, failed = 0;
            std::vector<Json> pending;
            // 2026-12-16 (v1.4.75): keep the backend status of every task so
            // the reconcile can also stop tasks that the backend says are no
            // longer running (see drift-stop below).
            std::map<std::string, int> backend_status;
            for (auto& item : root["data"]["list"]) {
                const std::string id = item.value("id", "");
                if (id.empty()) continue;
                const int st = item.value("status", 0);
                backend_status[id] = st;
                if (st == 1) pending.push_back(item);
            }
            // ISC has a limited number of simultaneous preview sessions. Start
            // the five channels the customer watches first so they win a
            // session before the other 25 tasks race for the remaining slots.
            // All channels are equal. Production does not special-case a
            // preferred 7; ISC previewURL reuse is what keeps 36 sessions
            // alive, so do not bias startup order here.
            auto is_priority = [](const std::string&) { return false; };
            std::stable_sort(pending.begin(), pending.end(),
                             [&](const Json& a, const Json& b) {
                                 return is_priority(a.value("code", "")) &&
                                        !is_priority(b.value("code", ""));
                             });
            for (auto& item : pending) {
                std::string id = item.value("id", "");
                // Periodic reconcile re-enters this loop every 10s.  Already
                // running tasks must not pay the 1.2s ISC stagger again, or
                // the config poll interval would stretch to ~40s.
                if (is_running(id)) continue;
                // 2026-12-16 (v1.4.75): a StopTask request reaches the AI a
                // few ms before the backend writes status=2.  If this loop
                // already holds an older GetTaskPage snapshot (status=1) it
                // can start the task right after the stop and resurrect it
                // (13:49:48 数值技术中心_大门, KI-082).  Do not start a task
                // within 30s of a stop request; the backend's own start path
                // calls /task/start directly and is not affected.
                {
                    std::lock_guard<std::mutex> lk(m_);
                    auto sit = stopped_ms_.find(id);
                    if (sit != stopped_ms_.end() && now_ms() - sit->second < 30000)
                        continue;
                }
                auto resp = start(id);
                if (resp.value("status", "") == "ok") ++started; else ++failed;
                // ISC previewURL creation is rate-limited. Starting 30 tasks
                // back-to-back caused a burst of DESCRIBE 500 and only ~11
                // sessions; stagger every task equally.
                std::this_thread::sleep_for(std::chrono::milliseconds(1200));
            }
            if (started || failed)
                log_info("task reconcile: started=" + std::to_string(started) +
                         " failed=" + std::to_string(failed));
            // 2026-12-16 (v1.4.75): backend status is the desired state.  A task
            // still running in the AI while the backend no longer says
            // status=1 must be stopped: before this, a stop that raced with
            // this loop's start resurrected the task and nothing ever stopped
            // it again, so it kept appearing in 实时预览 (KI-082).  Skip tasks
            // started less than 10s ago so a backend StartTask that calls the
            // AI before updating its DB is not cancelled.
            if (!backend_status.empty()) {
                std::vector<std::string> drift;
                {
                    std::lock_guard<std::mutex> lk(m_);
                    const int64_t nowms = now_ms();
                    for (auto& kv : tasks_) {
                        auto it = backend_status.find(kv.first);
                        if (it != backend_status.end() && it->second == 1) continue;
                        auto sit = started_ms_.find(kv.first);
                        if (sit != started_ms_.end() && nowms - sit->second < 10000) continue;
                        drift.push_back(kv.first);
                    }
                }
                for (auto& id : drift) {
                    auto it = backend_status.find(id);
                    log_warn("task reconcile: backend status=" +
                             std::to_string(it == backend_status.end() ? -1 : it->second) +
                             ", stopping " + id);
                    stop(id);
                }
            }
            // Algorithm config edits in the Web UI only update the DB. Poll
            // running tasks every 10s and restart the ones whose parameters
            // changed, otherwise a new threshold never reaches the process.
            std::vector<std::string> ids;
            {
                std::lock_guard<std::mutex> lk(m_);
                for (auto& kv : tasks_) ids.push_back(kv.first);
            }
            std::vector<std::pair<std::string, TaskConfig>> changed;
            for (auto& id : ids) {
                try {
                    auto tc = fetch_config(id);
                    auto sig = config_signature(tc);
                    std::lock_guard<std::mutex> lk(m_);
                    auto it = cfg_sig_.find(id);
                    if (it == cfg_sig_.end()) {
                        cfg_sig_[id] = sig;
                    } else if (it->second != sig) {
                        it->second = sig;
                        changed.emplace_back(id, std::move(tc));
                    }
                } catch (...) {
                }
            }
            for (auto& kv : changed) {
                std::shared_ptr<Task> task;
                {
                    std::lock_guard<std::mutex> lk(m_);
                    auto it = tasks_.find(kv.first);
                    if (it != tasks_.end()) task = it->second;
                }
                if (!task) continue;
                // Production TaskChannel::archiveUpdated applies the new task
                // archive in place (TaskInstance::taskArchiveApply); do the
                // same for ROI/algorithm params.  Only a source/name change
                // still needs a real restart.
                if (task->can_hot_update(kv.second)) {
                    task->update_config(kv.second);
                    log_info("task config changed, hot update: " + kv.first);
                } else {
                    log_info("task source/name changed, restarting: " + kv.first);
                    stop(kv.first);
                    start(kv.first);
                }
            }
        } catch (const std::exception& e) {
            log_warn(std::string("task reconcile failed: ") + e.what());
        }
    }

    bool is_running(const std::string& task_id) {
        std::lock_guard<std::mutex> lk(m_);
        return tasks_.count(task_id) != 0;
    }

    static std::string shell_quote(const std::string& s) {
        std::string q = "'";
        for (char c : s) {
            if (c == '\'') q += "'\\''";
            else q += c;
        }
        q += "'";
        return q;
    }

    // Production MediaChannel owns the video stream independently of a task
    // (mediaChannels map, MediaChannel::startMediaIfStopped/healthy), and the
    // channel page reads stored video status/resolution even when no task is
    // configured.  Do not run a full MediaChannel/decoder per idle channel on
    // this box: probe with ffmpeg -c copy for at most 6s, cache the result,
    // and never touch the BPU.  This gives the same status/resolution display
    // with negligible hardware cost.
    Json upload_media(const std::string& original_name, const std::string& body) {
        if (body.empty())
            return {{"status", "error"}, {"msg", "文件为空"}};
        std::string name = std::filesystem::path(original_name).filename().string();
        if (name.empty()) name = "upload.mp4";
        for (auto& c : name) {
            if (!std::isalnum(static_cast<unsigned char>(c)) &&
                c != '.' && c != '_' && c != '-')
                c = '_';
        }
        std::string ext = std::filesystem::path(name).extension().string();
        if (ext.empty()) name += ".mp4";
        std::string dir = cfg_.data_root + "/media";
        ensure_dir(dir);
        std::string path = dir + "/" + std::to_string(now_ms()) + "_" + name;
        std::ofstream f(path, std::ios::binary);
        if (!f)
            return {{"status", "error"}, {"msg", "无法写入文件"}};
        f.write(body.data(), static_cast<std::streamsize>(body.size()));
        f.close();
        log_info("media uploaded: " + path + " bytes=" + std::to_string(body.size()));
        return {{"status", "ok"}, {"path", path}, {"url", path},
                {"size", static_cast<int64_t>(body.size())}};
    }

    Json probe_channel(const std::string& address) {
        if (address.empty())
            return {{"status", "error"}, {"msg", "address 不能为空"}};
        {
            std::lock_guard<std::mutex> lk(probe_mu_);
            auto it = probe_cache_.find(address);
            if (it != probe_cache_.end() &&
                now_ms() - it->second.ts < 60000)
                return it->second.json;
        }
        std::string url = address;
        std::string err;
        try {
            if (url.rfind("isc://", 0) == 0)
                url = IscResolver::resolve(address);
            else if (url.rfind("gcloud://", 0) == 0)
                url = GcloudResolver::resolve(address);
        } catch (const std::exception& e) {
            err = std::string(url.rfind("gcloud://", 0) == 0 ? "GCLOUD: " : "ISC: ") +
                  e.what();
        }
        std::string resolution;
        if (err.empty()) {
            std::string cmd = "timeout 6 ffmpeg -nostdin -hide_banner -loglevel info ";
            if (url.rfind("rtsp://", 0) == 0)
                cmd += "-rtsp_transport tcp ";
            cmd += "-i " + shell_quote(url) +
                   " -map 0:v:0 -c copy -f null - 2>&1";
            FILE* p = popen(cmd.c_str(), "r");
            std::string out;
            if (p) {
                char buf[2048];
                while (fgets(buf, sizeof(buf), p)) {
                    if (out.size() < 32768) out += buf;
                }
                pclose(p);
            }
            std::smatch m;
            std::regex re(R"(Video:.*?([0-9]{2,5})x([0-9]{2,5}))");
            if (std::regex_search(out, m, re))
                resolution = m[1].str() + "x" + m[2].str();
            if (resolution.empty()) {
                if (out.find("Input/output error") != std::string::npos ||
                    out.find("I/O error") != std::string::npos)
                    err = "Input/output error";
                else if (out.find("404") != std::string::npos ||
                         out.find("not found") != std::string::npos)
                    err = "Camera not found";
                else if (!out.empty())
                    err = out.substr(0, 160);
                else
                    err = "Input/output error";
            }
        }
        Json j;
        if (!resolution.empty()) {
            j = {{"status", "ok"}, {"health", "ok"},
                 {"resolution", resolution}, {"lastError", ""}};
        } else {
            j = {{"status", "error"}, {"health", "error"},
                 {"resolution", ""}, {"lastError", err}};
        }
        {
            std::lock_guard<std::mutex> lk(probe_mu_);
            probe_cache_[address] = {now_ms(), j};
        }
        return j;
    }

    // Global recording window from the 参数配置 page (production
    // VideoRecordSec / VideoRecordPrefix): 视频录制时长 5~30s and 回溯比例
    // 0~1 (default 10s / 0.5 => 5s before + 5s after the alarm image).
    // Polled with the reconcile loop and applied to running tasks without a
    // restart; a task only rebuilds its packet ring when the window changes.
    void refresh_recording_params() {
        if (!cfg_.config_file.empty()) return;
        try {
            std::string url = cfg_.config_base +
                              "/aibox/api/ParamConfig/GetParamConfigPage?PageIndex=1&PageSize=100";
            std::map<std::string, std::string> headers{
                {"Authorization", "Bearer " + jwt_.create("admin")}};
            auto r = HttpClient::get(url, headers, 5000);
            if (r.status != 200) return;
            Json root = Json::parse(r.body);
            if (!root.contains("data") || !root["data"].contains("list")) return;
            int dur = rec_duration_s_.load();
            double ratio = rec_ratio_.load();
            for (auto& item : root["data"]["list"]) {
                const std::string code = item.value("code", "");
                const std::string val = item.value("paramValue", "");
                if (code == "AlarmVideoDurationSeconds") {
                    try {
                        dur = std::stoi(val);
                    } catch (...) {
                    }
                } else if (code == "VideoRecordPrefix") {
                    try {
                        ratio = std::stod(val);
                    } catch (...) {
                    }
                }
            }
            dur = std::max(5, std::min(30, dur));
            if (!(ratio > 0.0)) ratio = 0.5;
            if (ratio > 1.0) ratio = 1.0;
            const bool changed = dur != rec_duration_s_.load() ||
                                 std::fabs(ratio - rec_ratio_.load()) > 1e-6;
            rec_duration_s_ = dur;
            rec_ratio_ = ratio;
            if (!changed) return;
            log_info("recording params from parameter-config: duration=" +
                     std::to_string(dur) + "s ratio=" + std::to_string(ratio));
            std::vector<std::shared_ptr<Task>> tasks;
            {
                std::lock_guard<std::mutex> lk(m_);
                for (auto& kv : tasks_) tasks.push_back(kv.second);
            }
            for (auto& t : tasks)
                if (t) t->set_recording_params(dur, ratio);
        } catch (const std::exception& e) {
            log_warn(std::string("recording params fetch failed: ") + e.what());
        }
    }

    // Number of running tasks whose last decoded frame is older than `secs`.
    // Used by the resource watchdog in main.cpp: a growing dmabuf fd count is
    // only dangerous when channels actually starve (see main.cpp comment).
    int starved_count(int64_t secs) {
        const int64_t age_ms = secs * 1000;
        int n = 0;
        std::lock_guard<std::mutex> lk(m_);
        for (auto& kv : tasks_) {
            auto& t = kv.second;
            if (!t || !t->running() || !t->everFrame()) continue;
            if (t->lastFrameAgeMs() > age_ms) ++n;
        }
        return n;
    }

    // Production TaskChannel/TaskInstance have healthy()/checkRunCondition;
    // sail::Decoder::read() can stay blocked forever after a gateway death,
    // so the in-Task watchdog is not enough.  Recreate the whole task when no
    // frame arrived for 2 minutes, with a 10-minute per-task backoff.  This
    // is the path that recovers the five ISC channels that previously stayed
    // at "已断开 5xxxx s" until a manual stop/start.
    void supervise_stalled_tasks(int64_t threshold_ms = 120000,
                                 int64_t backoff_ms = 600000) {
        const int64_t now = now_ms();
        // 2026-12-12 (iteration 106): self-heal requests from the per-task frame
        // watchdog.  When a task has been dark for 3 minutes the worker asks for
        // a rebuild; a parked decode thread (blocked inside Decoder::read or the
        // Decoder constructor - no udp socket is bound at that point) can only be
        // recovered by stop()+start().  Rate limits: at most one rebuild per 30s
        // globally and per-task escalating cooldowns (5/10/20/40/60 min) so a
        // genuinely dead upstream cannot churn decoders.
        {
            std::string victim;
            {
                std::lock_guard<std::mutex> lk(m_);
                for (auto& kv : tasks_) {
                    if (!kv.second->take_self_restart_request()) continue;
                    if (kv.second->lastFrameAgeMs() < 30000) {
                        self_restart_fails_.erase(kv.first);
                        continue;
                    }
                    auto fit = last_self_restart_task_ms_.find(kv.first);
                    const int fails = self_restart_fails_.count(kv.first)
                                          ? self_restart_fails_[kv.first]
                                          : 0;
                    const int64_t cd = std::min<int64_t>(
                        3600000, 300000LL << std::min(fails, 3));
                    if (fit != last_self_restart_task_ms_.end() &&
                        now - fit->second < cd)
                        continue;
                    if (now - last_self_restart_ms_ < 30000) continue;
                    victim = kv.first;
                    last_self_restart_ms_ = now;
                    last_self_restart_task_ms_[victim] = now;
                    ++self_restart_fails_[victim];
                    break;
                }
            }
            if (!victim.empty()) {
                log_warn("frame watchdog: rebuilding task " + victim +
                         " (decode thread parked, no frames for 3 min)");
                stop(victim);
                auto resp = start(victim);
                if (resp.value("status", "") != "ok")
                    log_warn("frame watchdog rebuild failed: " + victim + " " +
                             resp.value("msg", ""));
            }
        }
        std::pair<std::string, int64_t> worst;
        {
            std::lock_guard<std::mutex> lk(m_);
            // One task at a time, at most once per 30s.  Restarting a whole
            // batch at 75s created an ISC session storm: healthy channels
            // were killed while their gateways were still resolving, and the
            // 500/I-O failures cascaded.  Production's MediaChannel::
            // mediaReconnect is per-channel and rate-limited too.
            if (now - last_supervisor_action_ms_ < 30000) return;
            for (auto& kv : tasks_) {
                // Recover streams that worked before, and also tasks that
                // never framed but stopped making progress (wedged thread).
                // A task that never framed is normally an ISC 500/offline
                const int64_t stuck_ms =
                    std::getenv("AIDETECT_STUCK_TASK_MS")
                        ? std::atoll(std::getenv("AIDETECT_STUCK_TASK_MS"))
                        : 900000;
                // Only a *wedged decode thread* justifies a rebuild.  A stream
                // that simply stops delivering frames is handled by the gateway
                // watchdog + soft reconnect (read() has a 5s timeout, the
                // decoder is kept); rebuilding the task there only leaked a new
                // decoder (~40 dmabuf fds) and never recovered a dead upstream.
                const bool wedged = kv.second->lastProgressAgeMs() > stuck_ms;
                if (!wedged) continue;
                const int64_t age = kv.second->lastProgressAgeMs();
                if (age < threshold_ms) continue;
                auto it = last_supervisor_restart_ms_.find(kv.first);
                // Escalating per-task backoff: 10 min, 20, 40, 80 min ... and
                // after 3 fruitless rebuilds stop rebuilding this channel at
                // all (its gateway watchdog keeps retrying every <=10 min and
                // picks the stream up when it comes back).  A rebuild allocates
                // a new sail::Decoder whose dmabuf fds libsail never returns;
                // 2026-12-05 showed one flaky ISC camera rebuilt every ~20 min
                // was responsible for the whole 2.5/min dmabuf climb.
                int fails = 0;
                auto fit = supervisor_fails_.find(kv.first);
                if (fit != supervisor_fails_.end()) fails = fit->second;
                if (fails >= 1) continue;
                const int64_t task_backoff = backoff_ms << std::min(fails, 3);
                if (it != last_supervisor_restart_ms_.end() &&
                    now - it->second < task_backoff)
                    continue;
                if (age > worst.second) worst = {kv.first, age};
            }
            if (worst.first.empty()) return;
            last_supervisor_action_ms_ = now;
            last_supervisor_restart_ms_[worst.first] = now;
            // Reset the escalation only after a task has been healthy for a
            // sustained 10 minutes.  A flapping channel that shows a few frames
            // and stalls again must NOT reset its counter, otherwise it would be
            // rebuilt forever (each rebuild leaks ~40 dmabuf fds).
            for (auto& kv : tasks_) {
                if (kv.second->lastFrameAgeMs() < 30000) {
                    auto hs = supervisor_healthy_since_.find(kv.first);
                    if (hs == supervisor_healthy_since_.end())
                        supervisor_healthy_since_[kv.first] = now;
                    else if (now - hs->second > 600000)
                        supervisor_fails_.erase(kv.first);
                } else {
                    supervisor_healthy_since_.erase(kv.first);
                }
            }
            ++supervisor_fails_[worst.first];
        }
        log_warn("stream supervisor: " + worst.first + " no frame for " +
                 std::to_string(worst.second) + "ms, restarting task");
        stop(worst.first);
        auto resp = start(worst.first);
        if (resp.value("status", "") != "ok")
            log_warn("stream supervisor restart failed: " + worst.first +
                     " " + resp.value("msg", ""));
    }

    // Event-driven counterpart of the 2s config poll: the Web UI calls this
    // immediately after saving a task/ROI, matching production's
    // handleRemoteMessage -> onTaskArrived -> archiveUpdated path.
    Json reload_config(const std::string& task_id) {
        auto tc = fetch_config(task_id);
        std::shared_ptr<Task> task;
        {
            std::lock_guard<std::mutex> lk(m_);
            auto it = tasks_.find(task_id);
            if (it != tasks_.end()) task = it->second;
        }
        if (!task) return {{"status", "error"}, {"msg", "任务未运行"}};
        if (!task->can_hot_update(tc))
            return {{"status", "error"}, {"msg", "源地址/任务名变化，需要重启任务"}};
        task->update_config(tc);
        {
            std::lock_guard<std::mutex> lk(m_);
            cfg_sig_[task_id] = config_signature(tc);
        }
        log_info("task config changed, direct hot update: " + task_id);
        return {{"status", "ok"}, {"msg", "配置热更新已触发"}};
    }

    Json debug_trigger(const std::string& task_id) {
        std::shared_ptr<Task> task;
        {
            std::lock_guard<std::mutex> lk(m_);
            auto it = tasks_.find(task_id);
            if (it == tasks_.end()) return {{"status", "error"}, {"msg", "任务不存在"}};
            task = it->second;
        }
        task->debug_trigger();
        return {{"status", "ok"}, {"msg", "debug alarm triggered"}};
    }

    Json area_frame(const std::string& task_id) {
        std::shared_ptr<Task> task;
        {
            std::lock_guard<std::mutex> lk(m_);
            auto it = tasks_.find(task_id);
            if (it == tasks_.end()) {
                return {{"status", "error"},
                        {"msg", "任务 " + task_id + " 的配置区域图片不存在"},
                        {"frame_area", nullptr}};
            }
            task = it->second;
        }
        // Ask the decode thread for a fresh full-size frame (it is otherwise
        // skipped when only the merge grid is being watched), then give it a
        // couple of frame periods to land.
        task->mark_area_request();
        std::this_thread::sleep_for(std::chrono::milliseconds(600));
        // Raw camera frame: the ROI editor must not inherit preview boxes,
        // labels, task OSD or status graphics.
        auto jpeg = task->area_jpeg();
        if (!jpeg || jpeg->empty()) {
            return {{"status", "error"},
                    {"msg", "任务 " + task_id + " 的配置区域图片不存在"},
                    {"frame_area", nullptr}};
        }
        std::string b64 = base64_encode(jpeg->data(), jpeg->size());
        return {{"status", "ok"},
                {"msg", "返回任务 " + task_id + " 的配置区域图片"},
                {"frame_area", b64}};
    }

private:
    TaskConfig fetch_config(const std::string& task_id) {
        Json root;
        if (!cfg_.config_file.empty()) {
            auto body = read_file(cfg_.config_file);
            if (body.empty()) throw std::runtime_error("config file empty: " + cfg_.config_file);
            root = Json::parse(body);
            // Test/deployment convenience: a single file may hold several task
            // configs keyed by taskId ({"tasks": {"<id>": {...}}}).
            if (root.contains("tasks") && root["tasks"].is_object() &&
                root["tasks"].contains(task_id)) {
                root = root["tasks"][task_id];
            }
        } else {
            std::string url = cfg_.config_base +
                              "/aibox/api/ai/TaskAlgoConfigDetail?task_id=" + url_encode(task_id);
            std::map<std::string, std::string> headers{
                {"Authorization", "Bearer " + jwt_.create("admin")}};
            auto r = HttpClient::get(url, headers, 5000);
            if (r.status != 200) throw std::runtime_error("http " + std::to_string(r.status));
            root = Json::parse(r.body);
            if (root.contains("code") && root["code"] != 200)
                throw std::runtime_error("backend code " + root["code"].dump());
        }
        auto tc = parse_task_config(root);
        if (tc.task_id.empty() || !cfg_.config_file.empty()) tc.task_id = task_id;
        if (tc.channel_address.empty()) throw std::runtime_error("channelAddress empty");
        return tc;
    }

    bool assign_slot(const std::string& task_id, int& group, int& slot) {
        (void)task_id;
        // Production semantics: the first started task takes the first free
        // cell, then the next one, ...; a stopped task leaves its cell as
        // "任务未配置" and later starts fill that hole.  Never hash-scatter and
        // never compact live tasks when one stops.
        std::lock_guard<std::mutex> lk(m_);
        for (int g = 0; g < 4; ++g) {
            for (int s = 0; s < 9; ++s) {
                if (!used_.count({g, s})) {
                    group = g;
                    slot = s;
                    // Reserve while holding m_ so two concurrent starts cannot
                    // pick the same hole.
                    used_.insert({g, s});
                    return true;
                }
            }
        }
        return false;
    }

    // Has the backend already stored this alarm?  ReportAlarmEvent inserts the
    // row and then throws while cleaning up old files (AlarmService
    // .AddAIAlarmEventAsync -> DeleteSystemAlarmEventAsync), so it answers 500
    // even though the alarm IS stored.  Blindly retrying that 500 inserted a
    // second row for every alarm (the duplicate cards in 告警预览).  Before a
    // retry, look the alarm up by task + image path (the newest rows of that
    // task include the one just reported).
    bool alarm_already_recorded(const std::string& task_id,
                               const std::string& image) {
        if (task_id.empty() || image.empty()) return false;
        std::string url = cfg_.report_base + "/aibox/api/Alarm/QueryAlarmPage";
        std::map<std::string, std::string> headers{
            {"Authorization", "Bearer " + jwt_.create("admin")}};
        Json body = {{"pageIndex", 1}, {"pageSize", 20}, {"taskId", task_id}};
        auto r = HttpClient::post(url, body.dump(), headers, 5000);
        if (r.status < 200 || r.status >= 300) return false;
        try {
            auto j = Json::parse(r.body);
            if (!j.contains("data") || !j["data"].contains("list")) return false;
            const std::string name = image.substr(image.find_last_of('/') + 1);
            for (auto& it : j["data"]["list"]) {
                std::string p = it.value("imgPath", "");
                if (p == image) return true;
                // The API may return a path relative to the media root; the
                // alarm file name (stamp) is unique per alarm.
                if (!name.empty() && p.size() >= name.size() &&
                    p.compare(p.size() - name.size(), name.size(), name) == 0)
                    return true;
            }
        } catch (...) {
        }
        return false;
    }

    void report_alarm(const std::string& task_id, const Json& report) {
        std::string url = cfg_.report_base + "/aibox/api/ai/ReportAlarmEvent";
        std::map<std::string, std::string> headers{
            {"Authorization", "Bearer " + jwt_.create("admin")}};
        const std::string body = report.dump();
        const std::string video = report.value("video", "");
        const std::string image = report.value("image", "");
        auto r = HttpClient::post(url, body, headers, 5000);
        if (r.status >= 200 && r.status < 300) {
            log_info("alarm reported: " + task_id + " video=" +
                     (video.empty() ? std::string("NO") : std::string("yes")));
            return;
        }
        log_warn("alarm report failed: status=" + std::to_string(r.status) +
                 " body=" + r.body.substr(0, 160) + " video=" +
                 (video.empty() ? std::string("NO") : std::string("yes")));
        // 2026-12-14 (iteration 109): the .NET occasionally answers 500 for a
        // perfectly valid report (SQLite write contention while its reporting
        // worker is busy).  The alarm row then loses its video path - the user
        // saw "recent alarms have no alarm video".  Retry in the background so
        // the alarm thread (inference) never blocks on HTTP.
        // 2026-12-14 (iteration 116): the 500 is usually thrown by the .NET's
        // post-insert file cleanup, i.e. the row is already stored; check
        // before retrying so the alarm is not duplicated.
        std::thread([this, url, headers, body, task_id, video, image]() {
            for (int attempt = 2; attempt <= 4; ++attempt) {
                std::this_thread::sleep_for(std::chrono::milliseconds(800 * attempt));
                if (alarm_already_recorded(task_id, image)) {
                    log_info("alarm already recorded after 500 (no duplicate report): " +
                             task_id + " video=" +
                             (video.empty() ? std::string("NO") : std::string("yes")));
                    return;
                }
                auto rr = HttpClient::post(url, body, headers, 5000);
                if (rr.status >= 200 && rr.status < 300) {
                    log_info("alarm reported after retry " + std::to_string(attempt) +
                             ": " + task_id + " video=" +
                             (video.empty() ? std::string("NO") : std::string("yes")));
                    return;
                }
                log_warn("alarm report retry " + std::to_string(attempt) +
                         " failed: status=" + std::to_string(rr.status));
            }
            if (alarm_already_recorded(task_id, image)) {
                log_info("alarm already recorded (gave up retrying): " + task_id);
                return;
            }
            log_error("alarm report gave up after 4 attempts: " + task_id);
        }).detach();
    }

    AppConfig cfg_;
    ModelScheduler& model_;
    DecodePool& decode_pool_;
    StreamHub& hub_;
    Aggregator& agg_;
    Jwt jwt_;
    std::mutex m_;
    std::map<std::string, std::shared_ptr<Task>> tasks_;
    std::set<std::pair<int, int>> used_;
    std::map<std::string, std::string> cfg_sig_;
    // 2026-12-16 (v1.4.75): start/stop timestamps for the backend reconcile
    // race guards (m_ protected).  See reconcile_from_backend().
    std::map<std::string, int64_t> started_ms_;
    std::map<std::string, int64_t> stopped_ms_;
    struct ProbeEntry {
        int64_t ts = 0;
        Json json;
    };
    std::mutex probe_mu_;
    std::map<std::string, ProbeEntry> probe_cache_;
    std::map<std::string, int64_t> last_supervisor_restart_ms_;
    int64_t last_self_restart_ms_ = 0;
    std::map<std::string, int64_t> last_self_restart_task_ms_;
    std::map<std::string, int> self_restart_fails_;
    // Consecutive fruitless stream-supervisor rebuilds per task (see
    // supervise_stalled_tasks): after 3, the task is left alone.
    std::map<std::string, int> supervisor_fails_;
    // When a task started delivering frames continuously (see the 10-minute
    // healthy window that resets supervisor_fails_).
    std::map<std::string, int64_t> supervisor_healthy_since_;
    int64_t last_supervisor_action_ms_ = 0;
    // 参数配置: 视频录制时长 / 回溯比例 (production VideoRecordSec/Prefix).
    std::atomic<int> rec_duration_s_{10};
    std::atomic<double> rec_ratio_{0.5};

};

class HttpServer {
public:
    HttpServer(AppConfig cfg, Jwt jwt, TaskManager& manager, StreamHub& hub)
        : cfg_(std::move(cfg)),
          jwt_(std::move(jwt)),
          manager_(manager),
          hub_(hub),
          ioc_(),
          acceptor_(ioc_, tcp::endpoint(tcp::v4(), cfg_.port)) {
        acceptor_.set_option(asio::socket_base::reuse_address(true));
    }

    void run() {
        log_info("HTTP/WS listening on 0.0.0.0:" + std::to_string(cfg_.port));
        while (true) {
            tcp::socket socket(ioc_);
            beast::error_code ec;
            acceptor_.accept(socket, ec);
            if (ec) {
                log_warn("accept: " + ec.message());
                continue;
            }
            std::thread([this, s = std::move(socket)]() mutable {
                handle_connection(std::move(s));
            }).detach();
        }
    }

private:
    void handle_connection(tcp::socket socket) {
        beast::error_code ec;
        beast::flat_buffer buffer;
        http::request_parser<http::string_body> parser;
        // MP4 tests are uploaded as a raw body; Beast's default 1 MB body
        // limit is far too small for a short clip.
        parser.body_limit(512ull * 1024ull * 1024ull);
        http::read(socket, buffer, parser, ec);
        if (ec) return;
        auto req = parser.release();
        auto target = parse_target(std::string(req.target()));
        if (beast::websocket::is_upgrade(req)) {
            handle_ws(std::move(socket), req, target);
            return;
        }
        if (req.method() == http::verb::options) {
            send_json(socket, 200, {{"status", "ok"}});
            return;
        }
        auto auth = authorize(req);
        if (!auth) {
            send_json(socket, 401, {{"status", "error"}, {"msg", "Token 校验失败"}});
            return;
        }
        Json body_json;
        if (!req.body().empty()) body_json = parse_json_or_null(req.body());
        Json resp;
        int status = 200;
        try {
            if (target.path == "/algorithm/list") {
                resp = algorithm_catalog();
            } else if (target.path == "/get_occupancy") {
                resp = get_occupancy();
            } else if (target.path == "/capacity/estimate") {
                resp = manager_.capacity_estimate(target.query);
            } else if (target.path == "/task/start" && req.method() == http::verb::post) {
                std::string task_id = body_json.value("taskId", "");
                if (task_id.empty()) {
                    status = 400;
                    resp = {{"status", "error"}, {"msg", "taskId 不能为空"}};
                } else {
                    resp = manager_.start(task_id);
                    // The .NET backend only sees a failed StartTaskAsync when
                    // the AI endpoint returns a non-2xx status.  Returning 200
                    // with {"status":"error"} made it mark a 37th task as
                    // Running even though no slot existed.
                    if (resp.value("status", "") != "ok") status = 409;
                }
            } else if (target.path == "/task/stop" && req.method() == http::verb::post) {
                std::string task_id = body_json.value("taskId", "");
                resp = manager_.stop(task_id);
            } else if (target.path == "/task/reload_config" &&
                       req.method() == http::verb::post) {
                std::string task_id = body_json.value("taskId", "");
                if (task_id.empty()) {
                    status = 400;
                    resp = {{"status", "error"}, {"msg", "taskId 不能为空"}};
                } else {
                    resp = manager_.reload_config(task_id);
                    if (resp.value("status", "") != "ok") status = 409;
                }
            } else if (target.path == "/channel/upload" &&
                       req.method() == http::verb::post) {
                std::string name = "upload.mp4";
                auto qit = target.query.find("name");
                if (qit != target.query.end()) name = qit->second;
                resp = manager_.upload_media(name, req.body());
            } else if (target.path == "/channel/probe" &&
                       req.method() == http::verb::post) {
                std::string address = body_json.value("address", "");
                if (address.empty()) {
                    status = 400;
                    resp = {{"status", "error"}, {"msg", "address 不能为空"}};
                } else {
                    resp = manager_.probe_channel(address);
                }
            } else if (target.path == "/task/list") {
                resp = manager_.list();
            } else if (target.path == "/debug/trigger_alarm") {
                if (!std::getenv("AIDETECT_DEBUG")) {
                    status = 404;
                    resp = {{"status", "error"}, {"msg", "not found"}};
                } else {
                    std::string task_id = body_json.value("taskId", "");
                    if (task_id.empty()) {
                        auto qit = target.query.find("taskId");
                        if (qit != target.query.end()) task_id = qit->second;
                    }
                    resp = manager_.debug_trigger(task_id);
                }
            } else if (target.path == "/debug/scheduler") {
                if (!std::getenv("AIDETECT_DEBUG")) {
                    status = 404;
                    resp = {{"status", "error"}, {"msg", "not found"}};
                } else {
                    resp = {{"status", "ok"}, {"instances", manager_.scheduler_stats()}};
                }
            } else if (target.path == "/task/get_area_frame") {
                std::string task_id;
                auto qit = target.query.find("taskId");
                if (qit != target.query.end()) task_id = qit->second;
                resp = manager_.area_frame(task_id);
            } else if (target.path == "/health") {
                resp = {{"status", "ok"}};
            } else {
                status = 404;
                resp = {{"status", "error"}, {"msg", "not found"}};
            }
        } catch (const std::exception& e) {
            status = 500;
            resp = {{"status", "error"}, {"msg", e.what()}};
        }
        send_json(socket, status, resp);
    }

    void handle_ws(tcp::socket socket, http::request<http::string_body>& req,
                   const RequestTarget& target) {
        std::string token;
        auto qit = target.query.find("token");
        if (qit != target.query.end()) token = qit->second;
        auto payload = jwt_.verify(token);
        if (!payload) {
            send_json(socket, 401, {{"status", "error"}, {"msg", "Token 校验失败"}});
            return;
        }
        beast::websocket::stream<beast::tcp_stream> ws(std::move(socket));
        beast::error_code ec;
        ws.accept(req, ec);
        if (ec) return;
        auto session = std::make_shared<WsSession>(
            std::move(ws), hub_,
            [this](const std::string& id) { hub_.note_subscribe(id); },
            [this](const std::string& id) { hub_.note_unsubscribe(id); });
        hub_.add(session);
        session->run();
    }

    bool authorize(const http::request<http::string_body>& req) {
        auto it = req.find(http::field::authorization);
        if (it == req.end()) return false;
        std::string v = std::string(it->value());
        const std::string prefix = "Bearer ";
        if (v.rfind(prefix, 0) != 0) return false;
        return jwt_.verify(v.substr(prefix.size())).has_value();
    }

    void send_json(tcp::socket& socket, int status, const Json& body) {
        http::response<http::string_body> res{static_cast<http::status>(status), 11};
        res.set(http::field::server, "aidetect");
        res.set(http::field::content_type, "application/json");
        // Web UI (port 80) calls the AI control port 9000 directly after a
        // task/ROI save.  Keep the token auth, just allow the cross-origin
        // request from the same box.
        res.set("Access-Control-Allow-Origin", "*");
        res.set("Access-Control-Allow-Headers", "Authorization, Content-Type");
        res.set("Access-Control-Allow-Methods", "GET, POST, OPTIONS");
        res.keep_alive(false);
        res.body() = body.dump();
        res.prepare_payload();
        beast::error_code ec;
        http::write(socket, res, ec);
        socket.shutdown(tcp::socket::shutdown_send, ec);
    }

    AppConfig cfg_;
    Jwt jwt_;
    TaskManager& manager_;
    StreamHub& hub_;
    asio::io_context ioc_;
    tcp::acceptor acceptor_;
};

}  // namespace aidetect
