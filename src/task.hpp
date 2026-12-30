#pragma once
#include <atomic>
#include <algorithm>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <tuple>
#include <vector>
#include <fcntl.h>
#include <signal.h>
#include <cerrno>
#include <cstring>
#include <opencv2/opencv.hpp>
#include <opencv2/freetype.hpp>
#include "common.hpp"
#include "alarm_recorder.hpp"
#include "decode_pool.hpp"
#include "isc.hpp"
#include "gcloud.hpp"
#include "jpeg_hw.hpp"
#include "model.hpp"
#include <sail/cvwrapper.h>
#include <spawn.h>
#include <sys/wait.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
extern char** environ;
namespace aidetect {
struct Detection {
    float x1 = 0, y1 = 0, x2 = 0, y2 = 0;
    float score = 0;
    int class_id = -1;
    bool target = false;
    bool pending = false;  // target detected, not yet confirmed -> blue box
    bool confirmed = false; // per-target countdown passed -> red box
    bool suppress_label = false; // confirmed but inside report interval
    float vx = 0, vy = 0;  // px/s, extrapolate between detections
    int countdown_s = 0;    // pending: seconds the target has been present
    // Optional per-detection confirmation window (behaviour: 抽烟 1s, 打电话 /
    // 玩手机 10s).  Zero means "use the algorithm's keep_sec".
    float keep_sec_override = 0.0f;
    // Base person / head box from the person detector: production draws these
    // as blue "target detection" boxes even before any algorithm fires.
    bool base_person = false;
    // Optional box to DRAW instead of (x1..y2).  V3 reports/alarms the parent
    // person box (RelativeBox semantics) but draws the model's head box; the
    // reference implementation does exactly the same.
    bool has_draw_box = false;
    float db_x1 = 0, db_y1 = 0, db_x2 = 0, db_y2 = 0;
    std::string label;
};
// Bounds actually used for drawing (draw_box when present, else the box).
inline void det_draw_bounds(const Detection& d, float& x1, float& y1, float& x2,
                            float& y2) {
    if (d.has_draw_box) {
        x1 = d.db_x1; y1 = d.db_y1; x2 = d.db_x2; y2 = d.db_y2;
    } else {
        x1 = d.x1; y1 = d.y1; x2 = d.x2; y2 = d.y2;
    }
}
// IoU between two boxes; used to hide the blue base person box underneath the
// red attribute box of the same person (production draws one box per person).
inline float det_iou(const Detection& a, const Detection& b) {
    float x1 = std::max(a.x1, b.x1), y1 = std::max(a.y1, b.y1);
    float x2 = std::min(a.x2, b.x2), y2 = std::min(a.y2, b.y2);
    float w = std::max(0.f, x2 - x1), h = std::max(0.f, y2 - y1);
    float inter = w * h;
    float ua = (a.x2 - a.x1) * (a.y2 - a.y1) + (b.x2 - b.x1) * (b.y2 - b.y1) - inter;
    return ua > 0 ? inter / ua : 0.f;
}
// IoU between `a` and the box `b` is actually drawn as.  Base-person
// suppression must compare against the drawn head box for V3, otherwise the
// blue person box hides itself under its own red head box.
inline float det_draw_iou(const Detection& a, const Detection& b) {
    Detection bb = b;
    det_draw_bounds(b, bb.x1, bb.y1, bb.x2, bb.y2);
    return det_iou(a, bb);
}
using PreviewCallback = std::function<void(const std::string& task_id, int group, int slot,
                                           const std::vector<unsigned char>& jpeg)>;
using SinglePreviewCallback = std::function<void(const std::string& task_id,
                                                 const std::vector<unsigned char>& jpeg)>;
using DemandCallback = std::function<bool()>;
using AlarmCallback = std::function<void(const std::string& task_id,
                                         const Json& report)>;
// Device tile callback for the merge wall: the task renders its 640x360 BGR
// tile and the merge copies it into the shared canvas (no JPEG round trip).
using TileFrameCallback =
    std::function<void(int group, int slot, sail::BMImage& tile, sail::Bmcv& bmcv)>;

// 反光衣（vest）固定整人框：对齐 test/aibox-model-web v0.5.1（2026-12-29）及
// 生产 libEdgeSystem.so PeopleAttributeMethod::boxesCropPolicy 位 5 的整框拷贝。
// 旧安全帽（helmet）仍默认顶部 70%，低于阈值时再用整人框回退。
inline float effective_attr_crop_ratio(const std::string& spec_name, float configured) {
    if (spec_name == "vest") return 1.0f;
    if (configured > 0.0f) return configured;
    return spec_name == "helmet" ? 0.70f : 0.50f;
}

class Task {
public:
    Task(TaskConfig cfg, int group, int slot, AppConfig app, ModelScheduler& scheduler,
         DecodePool& decode_pool, SinglePreviewCallback single_cb,
         PreviewCallback tile_cb, DemandCallback want_single,
         DemandCallback want_tile, AlarmCallback alarm_cb)
        : cfg_(std::move(cfg)),
          group_(group),
          slot_(slot),
          app_(std::move(app)),
          scheduler_(scheduler),
          decode_pool_(decode_pool),
          single_cb_(std::move(single_cb)),
          tile_cb_(std::move(tile_cb)),
          want_single_(std::move(want_single)),
          want_tile_(std::move(want_tile)),
          alarm_cb_(std::move(alarm_cb)) {
        if (cfg_.task_name.empty())
            cfg_.task_name = cfg_.task_id.substr(0, std::min<size_t>(8, cfg_.task_id.size()));
        if (cfg_.channel_address.rfind("file://", 0) == 0)
            cfg_.channel_address = cfg_.channel_address.substr(7);
        file_source_ = !is_stream_source(cfg_.channel_address) &&
                       std::filesystem::exists(cfg_.channel_address);
        // 2026-12-04: RTSP now also goes through the ffmpeg gateway so the
        // alarm packet ring gets the encoded stream (5s pre-roll + PTS rebased
        // to 0).  Before this, a directly-decoded RTSP channel had no ring, so
        // every alarm fell back to the --dump-only child, which aborts
        // (rc=134 = SIGABRT), leaves no video, and only ever records the
        // post-alarm window.  Local files keep direct decode (they never
        // raise alarms) and ISC already used the gateway.
        use_gateway_ = !file_source_ &&
                       (cfg_.channel_address.rfind("isc://", 0) == 0 ||
                        cfg_.channel_address.rfind("gcloud://", 0) == 0 ||
                        cfg_.channel_address.rfind("rtsp://", 0) == 0);
        // A local file decoded directly runs as fast as the VPU allows (a 9s
        // clip finishes in under a second), so playback is paced to the file's
        // own frame rate below.
        if (file_source_) {
            file_fps_ = probe_file_fps(cfg_.channel_address);
            if (file_fps_ <= 0) file_fps_ = 15;
            log_info(cfg_.task_id + " file playback fps=" + std::to_string(file_fps_));
        }
        for (auto& m : cfg_.models) {
            const ModelSpec* spec = scheduler_.spec(m.name);
            if (!spec) {
                log_warn(cfg_.task_id + " unsupported model: " + m.name);
                continue;
            }
            auto rt = std::make_unique<ModelRuntime>();
            rt->config = m;
            rt->spec = spec;
            rt->display_label = display_label_for(*rt);
            rt->min_interval_ms = algorithm_interval_ms(rt->spec);
            max_alg_interval_ms_ = std::max(max_alg_interval_ms_, rt->min_interval_ms);
            person_grace_ms_ = std::max<int64_t>(600, max_alg_interval_ms_ * 3 / 2);
            models_.push_back(std::move(rt));
        }
        // AttrClassifier needs the production people detector; the behaviour
        // crop model uses our Damo person detector as its base.
        // 2026-12-12: the rule set lives in models_need_people() so this
        // constructor and the hot-config path can never drift apart again - the
        // hot path was missing the people_gather rule, so saving a gather task
        // dropped its base and the channel showed no boxes at all.
        bool need_people = models_need_people(models_);
        auto add_base = [&](const std::string& name) {
            bool has = false;
            for (auto& rt : models_)
                if (rt->spec && (rt->spec->name == name ||
                                 (name == "people" && rt->spec->name == "people_big")))
                    has = true;
            if (has) return;
            const ModelSpec* ps = scheduler_.spec(name);
            if (!ps) return;
            auto rt = std::make_unique<ModelRuntime>();
            rt->config.name = name;
            rt->config.conf = 0.3f;
            rt->config.nms = 0.7f;
            rt->config.exceed = 999;
            rt->spec = ps;
            rt->display_label = ps->report_content;
            rt->base_only = true;
            models_.push_back(std::move(rt));
        };
        bool people_deep = false;
        for (auto& rt : models_)
            if (rt->spec && rt->config.people_deep) people_deep = true;
        // test/aibox-model-web parity (iteration 97): the person底座 is ALWAYS
        // people.bmodel (640x384).  Production's PeopleMethod only ever loads
        // alg_plugin_people; "大分辨率人员检测" is 2x2 tiling of the same model,
        // not the people_big 832x480 plugin.  Using people_big for deep mode
        // made every 704x576 channel score differently from the reference.
        if (need_people) add_base("people");
        // Defensive: any people/people_big runtime is the BASE detector no
        // matter where it came from (task JSON, old hot-update, ...).  When it
        // stayed base_only=false its detections were treated as an alarm
        // algorithm and the crop algorithms received zero persons, so vest /
        // V3 / boat never fired on 2560 tasks.
        for (auto& rt : models_) {
            if (!rt->spec) continue;
            if ((rt->spec->name == "people" || rt->spec->name == "people_big") &&
                !rt->base_only) {
                rt->base_only = true;
                rt->display_label.clear();
                log_info(cfg_.task_id + " coerced " + rt->spec->name +
                         " to base_only (person detector)");
            }
            // Reference parity: the base detector must be people.bmodel even
            // when an old task JSON still lists people_big.
            if (rt->base_only && rt->spec->name == "people_big") {
                if (const ModelSpec* ps = scheduler_.spec("people")) {
                    rt->spec = ps;
                    rt->config.name = "people";
                    log_info(cfg_.task_id + " base people_big -> people");
                }
            }
        }
        // test/aibox-model-web parity defaults: The task JSON normally carries
        // keep_sec/alarm_sec, but when a code is absent the reference uses:
        // vest/helmet/V3/boat 5 s, gather 3 s, smoking 1 s, calling/playing
        // 10 s.  (The old code fell back to a flat 3 s for everything.)
        for (auto& rt : models_) {
            if (!rt->spec) continue;
            const std::string& n = rt->spec->name;
            if (rt->config.keep_sec <= 0.0f) {
                if (n == "vest" || n == "helmet" || n == "helmet_v3" ||
                    n == "boat_life_jacket")
                    rt->config.keep_sec = 5.0f;
                else if (n == "people_gather")
                    rt->config.keep_sec = 5.0f;  // reference default (5 s)
                else
                    rt->config.keep_sec = 3.0f;
            }
            if (n == "smoking_call") {
                if (rt->config.smoking_keep_sec <= 0.0f) rt->config.smoking_keep_sec = 1.0f;
                if (rt->config.calling_keep_sec <= 0.0f) rt->config.calling_keep_sec = 10.0f;
                if (rt->config.playing_keep_sec <= 0.0f) rt->config.playing_keep_sec = 10.0f;
            }
        }
        // Production "人员检测基础配置": the people detector uses the
        // task-level threshold_for_people (14K: 0.85), not the old hardcoded
        // 0.3. enable_people_deep_mode is stored/logged for parity; the
        // current people model input is fixed, so it does not resize yet.
        for (auto& rt : models_) {
            if (!rt->spec ||
                (rt->spec->name != "people" && rt->spec->name != "people_big"))
                continue;
            float pc = rt->config.people_conf;
            bool deep = rt->config.people_deep;
            for (auto& o : models_) {
                if (o.get() == rt.get() || !o->spec) continue;
                pc = std::max(pc, o->config.people_conf);
                deep = deep || o->config.people_deep;
            }
            // test/aibox-model-web parity: the person detector has exactly ONE
            // threshold (people_conf / threshold_for_people).  It is used for
            // the blue box, for the crop gate and for the report count.  The
            // old draw_conf split (0.8) + shape gate hid small workers and made
            // the C++ output differ from the reference on the same frame.
            rt->config.people_deep = deep;
            rt->report_conf = pc;
            rt->config.conf = pc;
            if (const char* pcv = std::getenv("AIDETECT_PEOPLE_CONF"))
                rt->config.conf = std::max(0.05f, static_cast<float>(std::atof(pcv)));
            rt->report_conf = rt->config.conf;
            log_info(cfg_.task_id + " people base conf=" +
                     std::to_string(rt->config.conf) +
                     " deep=" + (deep ? "1" : "0"));
        }
        // 人员聚集 uses the same people detector and therefore the same single
        // threshold in the reference implementation; it only adds the >=3
        // person count trigger on top.  Without this the gather runtime kept
        // the model default 0.25 and counted different people than the base.
        for (auto& rt : models_) {
            if (!rt->spec || rt->spec->name != "people_gather") continue;
            float pc = rt->config.people_conf;
            for (auto& o : models_)
                if (o->spec && (o->spec->name == "people" ||
                                o->spec->name == "people_big"))
                    pc = std::max(pc, o->config.conf);
            rt->config.conf = pc;
            rt->report_conf = pc;
        }
        // 人数监控（head 底座）已删除：不再有 add_base("head")。人形底座是
        // 唯一的 person 来源（对齐 test/aibox-model-web）。
        for (auto& rt : models_) {
            for (auto& poly : rt->config.polygons) {
                if (poly.size() < 3) continue;
                bool dup = false;
                for (auto& have : roi_polygons_) {
                    if (have.size() != poly.size()) continue;
                    float d = 0.0f;
                    for (size_t i = 0; i < poly.size(); ++i) {
                        d = std::max(d, std::abs(have[i].first - poly[i].first));
                        d = std::max(d, std::abs(have[i].second - poly[i].second));
                    }
                    if (d < 0.002f) { dup = true; break; }
                }
                if (!dup) roi_polygons_.push_back(poly);
            }
        }
        if (!roi_polygons_.empty())
            log_info(cfg_.task_id + " roi polygons=" +
                     std::to_string(roi_polygons_.size()));
        for (auto& rt : models_) {
            if (!rt->spec || rt->base_only) continue;
            log_info(cfg_.task_id + " report gate model=" + rt->config.name +
                     " algo_sec=" + std::to_string(rt->config.repeat_sec) +
                     " task_sec=" + std::to_string(cfg_.cooldown_seconds) +
                     " explicit=" + (rt->config.has_repeat_param ? "1" : "0"));
        }
        if (const char* pw = std::getenv("AIDETECT_PREVIEW_WIDTH")) preview_w_ = std::max(320, std::atoi(pw));
        if (const char* ph = std::getenv("AIDETECT_PREVIEW_HEIGHT")) preview_h_ = std::max(180, std::atoi(ph));
        if (const char* pi = std::getenv("AIDETECT_PREVIEW_INTERVAL_MS"))
            preview_interval_ms_ = std::max(50, std::atoi(pi));
        if (const char* ti = std::getenv("AIDETECT_TILE_INTERVAL_MS"))
            tile_interval_ms_ = std::max<int64_t>(50, std::atoi(ti));
        // Inference demand controls.  Production never runs every algorithm on
        // every frame of every task; it skips algorithms when the pipeline is
        // behind.  These knobs give the same bounded demand so 15+ tasks can
        // share one TPU without starving a 4K, five-algorithm task.
        if (const char* dm = std::getenv("AIDETECT_DETECT_INTERVAL_MS"))
            detect_min_interval_ms_ = std::max(50, std::atoi(dm));
        if (const char* pd = std::getenv("AIDETECT_PEOPLE_DEEP_INTERVAL_MS"))
            people_deep_interval_ms_ = std::max(100, std::atoi(pd));
        if (const char* am = std::getenv("AIDETECT_ATTR_MODELS_PER_ROUND"))
            attr_models_per_round_ = std::max(1, std::atoi(am));
        if (const char* tt = std::getenv("AIDETECT_TARGET_TTL_MS"))
            target_ttl_ms_ = std::max(500, std::atoi(tt));
        if (const char* ap = std::getenv("AIDETECT_CROP_PERSONS"))
            max_crop_persons_ = std::max(1, std::atoi(ap));
        // 任务级参数（界面“人员底座”专栏）优先于环境变量默认值。
        if (cfg_.max_crop_persons > 0)
            max_crop_persons_ = std::max(1, cfg_.max_crop_persons);
        if (cfg_.detect_interval_ms > 0)
            detect_min_interval_ms_ = std::max(50, cfg_.detect_interval_ms);
        // 可观测性：界面“人员底座”参数与各算法裁剪参数在构造时落日志，便于核对。
        {
            std::string line = "ui base max_crop=" + std::to_string(max_crop_persons_) +
                               " detect_ms=" + std::to_string(detect_min_interval_ms_);
            for (auto& rt : models_) {
                if (!rt->spec) continue;
                if (rt->spec->name == "people" || rt->spec->name == "people_big")
                    line += " | " + rt->spec->name + " conf=" +
                            std::to_string(rt->config.conf) + " deep=" +
                            (rt->config.people_deep ? "1" : "0");
                const bool is_attr = rt->spec->type == ModelType::AttrClassifier;
                if (is_attr || rt->config.crop_ratio > 0 || rt->config.crop_expand > 0) {
                    const float eff = is_attr
                        ? effective_attr_crop_ratio(rt->spec->name, rt->config.crop_ratio)
                        : rt->config.crop_ratio;
                    line += " | " + rt->spec->name + " crop=" + std::to_string(eff) +
                            (rt->spec->name == "vest" ? "(whole-person)" : "") +
                            " expand=" + std::to_string(rt->config.crop_expand);
                }
            }
            log_info(cfg_.task_id + " " + line);
        }
        if (const char* aw = std::getenv("AIDETECT_ATTR_MIN_CROP_W"))
            attr_min_crop_w_ = std::max(8, std::atoi(aw));
        if (const char* ah = std::getenv("AIDETECT_ATTR_MIN_CROP_H"))
            attr_min_crop_h_ = std::max(8, std::atoi(ah));
        if (const char* pcv = std::getenv("AIDETECT_PEOPLE_DRAW_CONF"))
            people_draw_conf_ = std::max(0.05f, static_cast<float>(std::atof(pcv)));
        if (const char* tw = std::getenv("AIDETECT_TILE_WIDTH")) tile_w_ = std::max(160, std::atoi(tw));
        if (const char* th = std::getenv("AIDETECT_TILE_HEIGHT")) tile_h_ = std::max(90, std::atoi(th));
        if (std::getenv("AIDETECT_NO_PREVIEW")) no_preview_ = true;
        try {
            ft2_ = cv::freetype::createFreeType2();
            ft2_->loadFontData(app_.font_path, 0);
            font_ok_ = true;
            log_info("font loaded: " + app_.font_path);
        } catch (const std::exception& e) {
            log_warn("font load failed: " + app_.font_path + " " + e.what());
        }
        const char* mode = std::getenv("AIDETECT_DECODE_MODE");
        use_multi_ = mode && std::string(mode) == "multi";
        if (use_multi_) log_info(cfg_.task_id + " decode mode=multi");
        const char* label_dir_env = std::getenv("AIDETECT_LABEL_DIR");
        std::string label_dir = label_dir_env ? label_dir_env : "/app/labels";
        // Production ships label plates together with the algorithm assets; we
        // do the same: docker/labels/labels.json maps every label string to a
        // pre-rendered PNG (generated once by tools/gen_label_plates.cpp), so
        // a task only loads files instead of rendering text on startup.
        bool loaded_manifest = false;
        std::ifstream manifest(label_dir + "/labels.json");
        if (manifest.good()) {
            try {
                Json arr = Json::parse(manifest);
                for (auto& e : arr) {
                    std::string text = e.value("text", "");
                    std::string file = e.value("file", "");
                    if (text.empty() || file.empty()) continue;
                    cv::Mat m = cv::imread(label_dir + "/" + file);
                    if (!m.empty()) label_plates_[text] = m;
                }
                loaded_manifest = !label_plates_.empty();
                log_info(cfg_.task_id + " label plates from manifest=" +
                         std::to_string(label_plates_.size()));
            } catch (const std::exception& e) {
                log_warn(cfg_.task_id + " labels.json: " + std::string(e.what()));
            }
        }
        if (!loaded_manifest) {
            // Legacy layout: six hard-coded PNG names.
            std::vector<std::string> names = {"未戴安全帽", "未穿反光衣", "未穿救生衣",
                                              "未穿安全帽", "抽烟", "人员"};
            for (size_t i = 0; i < names.size(); ++i) {
                cv::Mat m = cv::imread(label_dir + "/label_" + std::to_string(i) + ".png");
                if (!m.empty()) label_plates_[names[i]] = m;
            }
        }
        // Safety net for a label that is not in the manifest yet (e.g. a new
        // algorithm): render it once and warn so the manifest gets regenerated.
        for (auto& rt : models_) {
            if (!rt->spec) continue;
            const std::string text = rt->display_label.empty()
                                         ? rt->spec->report_content
                                         : rt->display_label;
            if (!text.empty() && !label_plates_.count(text)) {
                log_warn(cfg_.task_id + " label not pre-rendered: " + text);
                ensure_label_plate(text);
            }
        }
        // Behaviour part labels are drawn as small blue plates (reference
        // renderer): 手拿烟 / 嘴叼烟 / 烟头 / 手机 / 拨打.  They are not in the
        // shipped labels.json (generated before iteration 97), so render them
        // once at startup instead of silently dropping the part label.
        for (auto& rt : models_) {
            if (!rt->spec || rt->spec->name != "smoking_call") continue;
            for (const char* t : {"抽烟", "打电话", "玩手机", "手拿烟",
                                  "嘴叼烟", "烟头", "手机", "拨打"})
                ensure_label_plate(t);
        }
        log_info(cfg_.task_id + " label plates=" + std::to_string(label_plates_.size()));
    }
    // Render a red plate with white Chinese text for a label that has no PNG.
    // Same look as the production-style plates: red background, white glyphs,
    // bottom edge sits on the box top.  Cached in label_plates_ for the fast
    // preview path (no per-frame CPU text drawing).
    void ensure_label_plate(const std::string& text) {
        if (text.empty() || label_plates_.count(text)) return;
        if (!font_ok_ || !ft2_) return;
        try {
            // Draw on a generous canvas and crop to the pixels that actually
            // became non-red.  getTextSize under-reports the rendered advance
            // for some glyphs (the last character of 抽烟/打电话 was clipped
            // even with a 22px right pad), so measure the drawn result instead
            // of trusting the metric.
            const int font = 30;
            cv::Mat canvas(96, 640, CV_8UC3, cv::Scalar(0, 0, 255));
            ft2_->putText(canvas, text, cv::Point(12, 8), font,
                          cv::Scalar(255, 255, 255), 1, cv::LINE_AA, false);
            cv::Mat mask;
            cv::inRange(canvas, cv::Scalar(200, 200, 200),
                        cv::Scalar(255, 255, 255), mask);
            cv::Rect bb = cv::boundingRect(mask);
            if (bb.width <= 0 || bb.height <= 0) return;
            const int pad_x = 8, pad_y = 4;
            int x0 = std::max(0, bb.x - pad_x);
            int y0 = std::max(0, bb.y - pad_y);
            int x1 = std::min(canvas.cols, bb.x + bb.width + pad_x);
            int y1 = std::min(canvas.rows, bb.y + bb.height + pad_y);
            cv::Mat m = canvas(cv::Rect(x0, y0, x1 - x0, y1 - y0)).clone();
            label_plates_[text] = m;
            log_info(cfg_.task_id + " label plate rendered: " + text + " " +
                     std::to_string(m.cols) + "x" + std::to_string(m.rows));
        } catch (const std::exception& e) {
            log_warn(cfg_.task_id + " label plate: " + std::string(e.what()));
        }
    }
    ~Task() {
        stop();
        join();
    }
    const TaskConfig& config() const { return cfg_; }
    int group() const { return group_; }
    int slot() const { return slot_; }
    bool everFrame() const { return ever_frame_.load(); }
    // The last failure came from the upstream itself (ISC 500 / camera missing /
    // no video), not from a wedged decoder.  Restarting the whole task cannot
    // fix that: the gateway already retries with backoff, while every rebuild
    // allocates a fresh sail::Decoder (tens of dmabuf fds that libsail does not
    // fully return).  The stream supervisor skips such channels.
    bool upstream_dead() const {
        const std::string s = short_stream_error();
        return s == "Input/output error" || s == "Camera not found";
    }
    void set_stream_error(const std::string& s) {
        std::lock_guard<std::mutex> lk(stream_err_mu_);
        last_stream_error_ = s.substr(0, 240);
    }
    std::string stream_error() const {
        std::lock_guard<std::mutex> lk(stream_err_mu_);
        return last_stream_error_;
    }
    std::string short_stream_error() const {
        std::string e = stream_error();
        if (e.find("missing data.url") != std::string::npos ||
            e.find("Camera not found") != std::string::npos ||
            e.find("cameraIndexCode") != std::string::npos)
            return "Camera not found";
        if (e.find("Input/output") != std::string::npos ||
            e.find("I/O error") != std::string::npos ||
            e.find("DESCRIBE failed") != std::string::npos ||
            e.find("5XX") != std::string::npos ||
            e.find("gateway exited") != std::string::npos ||
            e.find("upstream no video") != std::string::npos)
            return "Input/output error";
        return "";
    }
    // Bumped whenever the run loop makes progress (candidate attempt, gateway
    // start, frame).  A task that stops bumping this is wedged inside a
    // blocking call and must be rebuilt by the supervisor.
    int64_t lastProgressAgeMs() const {
        const int64_t p = last_progress_ms_.load();
        return p > 0 ? now_ms() - p : 0;
    }
    int64_t lastFrameAgeMs() const {
        int64_t base = ever_frame_.load() ? last_frame_ms_.load() : started_ms_.load();
        if (base <= 0) return 0;
        return std::max<int64_t>(0, now_ms() - base);
    }
    bool running() const { return running_; }
    bool failed() const { return failed_; }
    std::string error() const { return error_; }
    void start() {
        if (running_) return;
        if (models_.empty()) {
            failed_ = true;
            error_ = "no supported model in task config";
            return;
        }
        running_ = true;
        task_start_ms_.store(now_ms());
        finalize_thread_ = std::thread([this] { finalize_loop(); });
        infer_thread_ = std::thread([this] { infer_loop(); });
        preview_thread_ = std::thread([this] { preview_loop(); });
        pub_thread_ = std::thread([this] { pub_loop(); });
        thread_ = std::thread([this] { run(); });
        status_thread_ = std::thread([this] {
            int last_heartbeat_s = -1;
            while (!stop_) {
                std::this_thread::sleep_for(std::chrono::milliseconds(500));
                int64_t now = now_ms();
                // A stalled/never-connected channel must keep producing a
                // *fresh* status image, otherwise the browser shows one frozen
                // clock forever and cannot tell "reconnecting" from "dead".
                const int64_t last = ever_frame_.load() ? last_frame_ms_.load()
                                                        : started_ms_.load();
                // 3 s was far too tight for a box that decodes 36 streams on
                // one VPU: a normal load spike (CPU/VPU contention while the
                // merge is being watched) parks a decode thread for seconds and
                // the UI painted the black "已断开" card over a healthy
                // channel, then "监控视频流已恢复" over the next frame - which
                // is exactly the "disconnect/reconnect loop" the user saw.
                // Production holds the last frame and only reports a channel
                // after a real outage, so the threshold is configurable and
                // defaults to 10 s.
                const bool stale = last > 0 && now - last > stream_stale_ms_;
                // Frames are flowing again: undo the watchdog backoff so the
                // next real stall restarts quickly.
                if (last > 0 && now - last < 5000) stall_restart_count_ = 0;
                if (stale) need_recover_status_ = true;
                if (stale && now / 1000 != last_heartbeat_s) {
                    last_heartbeat_s = static_cast<int>(now / 1000);
                    std::string text;
                    {
                        std::lock_guard<std::mutex> lk(status_text_mu_);
                        text = stream_status_;
                    }
                    std::string serr = short_stream_error();
                    if (!serr.empty())
                        text = serr;
                    if (text.empty())
                        text = ever_frame_.load() ? "视频流卡住，正在重连..."
                                                  : "正在连接监控视频流...";
                    int64_t down_s = std::max<int64_t>(0, (now - last) / 1000);
                    if (serr.empty() && down_s > 0)
                        text += " 已断开 " + std::to_string(down_s) + "s";
                    // Do not store the rendered "已断开 Ns" suffix as the next
                    // base status, otherwise it repeats every heartbeat.
                    publish_status(text, true, false);
                }
                if (!ever_frame_.load() && now - started_ms_ > 2500) {
                    std::string serr = short_stream_error();
                    set_stream_status(serr.empty() ? "正在连接监控视频流..." : serr);
                }
                // A sail Decoder::read() can block forever when the ISC/RTMP
                // stream stalls (the UI then shows a frozen last frame and
                // "decoder opened" is the only log). Kill the gateway to make
                // read() return so the existing reconnect path runs.
                // Do not kill the gateway after only 15s: the packet ring
                // still holds the pre-alarm clip, and killing it loses the
                // only source of the alarm video. 45s still recovers a truly
                // dead stream without destroying an imminent clip.
                bool stalled = ever_frame_.load() && (now - last > 45000);
                bool never = (!ever_frame_.load() && now - started_ms_ > 60000);
                // 2026-12-12 (iteration 106): ask the manager to rebuild this
                // task when it has been dark for a while.  The decode thread can
                // be parked inside Decoder::read()/the Decoder constructor (no
                // udp socket is even bound then), and nothing inside the task can
                // un-park it; only stop()+start() recovers the channel.
                // Only a channel that HAS delivered frames and then parked can be
                // recovered by a rebuild.  A task that never framed is a dead
                // upstream (ISC 500 / camera offline): its gateway retry loop
                // already backs off, and rebuilding it would only churn decoders.
                if (stalled) {
                    const int64_t since = stall_since_ms_.load();
                    if (since == 0) stall_since_ms_ = now;
                    else if (now - since > 180000 && !self_restart_request_.load() &&
                             !self_restart_request_.exchange(true))
                        log_warn(cfg_.task_id +
                                 " dark for " + std::to_string((now - since) / 1000) +
                                 "s and the decode thread is parked, requesting task rebuild");
                } else {
                    stall_since_ms_ = 0;
                }
                // 2026-12-12 (iteration 106): the watchdog below used to
                // require a live gateway pid.  When the upstream refuses the
                // RTSP session (the media server allows a limited number of
                // concurrent sessions and the production box holds one) ffmpeg
                // exits, stop_gateway() clears the pid, Decoder::read() keeps
                // blocking forever and no later watchdog tick could start a new
                // gateway -> the channel stayed frozen until the container was
                // restarted.  Treat "gateway gone" as the restart trigger too.
                const bool gateway_gone = use_gateway_ && gateway_pid_.empty();
                // Escalating restart interval: a channel whose upstream is
                // genuinely dead (ISC 500 / camera offline) used to restart its
                // gateway every 60s forever.  Each restart re-opens a decoder and
                // leaks dmabuf, which is what drove the 2026-12-05 morning
                // recycle loop (dmabuf 635 -> 1366 in ~50 min).  Back off to
                // 2/4/8/10 minutes when restarts keep not producing frames; a
                // single delivered frame resets it to 60s.
                const int64_t stall_interval_ms =
                    std::min<int64_t>(600000, 60000LL << std::min(stall_restart_count_.load(), 3));
                if ((stalled || never) &&
                    now - last_stall_restart_ms_ > stall_interval_ms) {
                    const std::string gw_state =
                        gateway_pid_.empty() ? "gateway missing" : "restart gateway";
                    last_stall_restart_ms_ = now;
                    if (stall_restart_count_ < 60) ++stall_restart_count_;
                    log_warn(cfg_.task_id + (ever_frame_.load()
                                                 ? " frame watchdog: no frame for 45s, "
                                                 : " frame watchdog: no first frame for 30s, ") +
                             gw_state +
                             " (backoff " + std::to_string(stall_interval_ms / 1000) + "s)");
                    publish_status("视频流卡住，正在重连...");
                    // Keep the port reservation: the decoder is bound to the
                    // same udp:// URL and the reconnect path may reuse it.
                    stop_gateway(true);
                    // Decoder::read() blocks on an empty UDP socket and SAIL
                    // ignores the udp:// timeout, so garbage packets rarely make
                    // it return.  Only real MPEG-TS data unblocks it, therefore
                    // bring the gateway back from here when it is gone instead of
                    // waiting for a decode thread that is parked in read().
                    wake_decoder_udp();
                    if (gateway_pid_.empty() && use_gateway_ && !stop_) {
                        last_progress_ms_ = now;
                        const bool isc_src =
                            cfg_.channel_address.rfind("isc://", 0) == 0;
                        const bool gcloud_src =
                            is_gcloud_source(cfg_.channel_address);
                        bool ok = isc_src ? start_isc_gateway()
                                          : gcloud_src ? start_gcloud_gateway()
                                                       : start_gateway(cfg_.channel_address);
                        log_info(cfg_.task_id + " frame watchdog: gateway " +
                                 (ok ? "started to unblock decoder"
                                     : "start failed (upstream refused?), will retry") +
                                 " udp " + std::to_string(port_dec_) + "/" +
                                 std::to_string(port_rec_));
                        // The watchdog path bypasses the normal gateway-start
                        // path in run_single(), which is where start_recorder()
                        // is called.  Without this flag an ISC gate that was
                        // initially unreachable (e.g. repeated DESCRIBE 500)
                        // and later recovered by the watchdog keeps ring=off:
                        // alarms then fall back to the one-shot ISC openUrl,
                        // which returns 500 on the second open and forces
                        // no-video.mp4.  Ask the decode thread to rebuild the
                        // recorder once it receives the first frame.
                        if (ok)
                            recorder_restart_pending_.store(true, std::memory_order_release);
                    }
                }
            }
        });
    }
    void release_high_res() {
        if (high_res_held_.exchange(false)) high_res_gate().release();
    }
    struct HighResGuard {
        Task* task = nullptr;
        bool held = false;
        ~HighResGuard() { if (held) task->release_high_res(); }
    };
    void stop() {
        stop_ = true;
        // Kill the local gateway first: a blocked decoder read on the UDP
        // input can otherwise keep thread_.join() waiting forever.
        stop_gateway();
        // A blocked read never reaches the local guard destructor.  Release
        // the high-res slot here so an automatic/manual restart can acquire
        // it again.
        release_high_res();
    }
    void debug_trigger() { debug_alarm_ = true; }
    // Manager hook: the frame watchdog asks for a whole-task rebuild when the
    // decode thread is parked (see the stall tracking in start()).
    bool take_self_restart_request() { return self_restart_request_.exchange(false); }
    // Wired by TaskManager right after construction: the merge canvas lives in
    // the Aggregator, which owns the 1920x1080 device buffer.
    void set_tile_frame_cb(TileFrameCallback cb) { tile_bm_cb_ = std::move(cb); }
    // Global recording window, driven by the 参数配置 page (production
    // VideoRecordSec / VideoRecordPrefix).  duration 5~30s, ratio 0~1;
    // pre = round(duration*ratio), post = duration - pre.
    void set_recording_params(int duration_s, double backtrack_ratio) {
        duration_s = std::max(5, std::min(30, duration_s));
        if (!(backtrack_ratio > 0.0)) backtrack_ratio = 0.5;
        if (backtrack_ratio > 1.0) backtrack_ratio = 1.0;
        int pre = static_cast<int>(std::lround(duration_s * backtrack_ratio));
        if (pre < 1) pre = 1;
        if (pre > duration_s - 1) pre = std::max(1, duration_s - 1);
        const int post = std::max(1, duration_s - pre);
        const bool changed = pre != pre_alarm_seconds_.load() ||
                             post != post_alarm_seconds_.load();
        pre_alarm_seconds_ = pre;
        post_alarm_seconds_ = post;
        if (!changed) return;
        log_info(cfg_.task_id + " recording window: duration=" +
                 std::to_string(duration_s) + "s ratio=" +
                 std::to_string(backtrack_ratio) + " pre=" +
                 std::to_string(pre) + " post=" + std::to_string(post));
        // The ring must hold the new pre-roll; rebuild it unless an alarm clip
        // is already in flight (that one keeps the old window).
        bool clip_in_flight = false;
        {
            std::lock_guard<std::mutex> lk(pending_mu_);
            clip_in_flight = pending_.active;
        }
        if (!clip_in_flight && recorder_ && recorder_->running())
            restart_recorder();
    }
    // Hot config update: the infer thread rebuilds models/ROI between frames,
    // matching production's TaskChannel::archiveUpdated -> taskArchiveApply
    // path (no task restart).  A source/name change still needs a restart.
    bool can_hot_update(const TaskConfig& tc) const {
        return tc.channel_address == cfg_.channel_address &&
               tc.task_name == cfg_.task_name;
    }
    void update_config(const TaskConfig& tc) {
        std::lock_guard<std::mutex> lk(pending_cfg_mu_);
        pending_cfg_ = tc;
        has_pending_cfg_ = true;
    }
    void join() {
        stop_gateway();
        if (thread_.joinable()) thread_.join();
        stop_recorder();
        stop_gateway();
        preview_cv_.notify_all();
        if (pub_thread_.joinable()) pub_thread_.join();
        if (preview_thread_.joinable()) preview_thread_.join();
        infer_cv_.notify_all();
        if (infer_thread_.joinable()) infer_thread_.join();
        {
            std::lock_guard<std::mutex> lk(finalize_mu_);
            finalize_quit_ = true;
        }
        finalize_cv_.notify_all();
        if (finalize_thread_.joinable()) finalize_thread_.join();
        if (status_thread_.joinable()) status_thread_.join();
        running_ = false;
    }
    std::shared_ptr<std::vector<unsigned char>> latest_jpeg() {
        std::lock_guard<std::mutex> lk(jpeg_mutex_);
        return latest_jpeg_;
    }
    // Configuration page must show the raw camera frame: no boxes, labels or
    // task OSD.  Production uses the clean frame as the ROI background.
    std::shared_ptr<std::vector<unsigned char>> area_jpeg() {
        std::lock_guard<std::mutex> lk(area_jpeg_mutex_);
        return latest_area_jpeg_;
    }
    // /task/get_area_frame sets this so we only pay for a full-size area render
    // while the configuration page is actually open (2s TTL) or right after a
    // request (force_area_ makes the next decoded frame render immediately).
    void mark_area_request() {
        area_request_ms_ = now_ms();
        force_area_ = true;
    }
    Json status() const {
        Json j;
        j["taskId"] = cfg_.task_id;
        j["state"] = failed_ ? "error" : (running_ ? "running" : "stopped");
        j["group"] = group_;
        j["slot"] = slot_;
        j["error"] = error_;
        j["taskName"] = cfg_.task_name;
        j["channelAddress"] = cfg_.channel_address;
        if (frame_w_ > 0 && frame_h_ > 0)
            j["resolution"] = std::to_string(frame_w_) + "x" + std::to_string(frame_h_);
        else
            j["resolution"] = "";
        std::string health = "stopped";
        if (running_) {
            if (failed_ || !error_.empty()) health = "error";
            else if (!ever_frame_.load()) health = "connecting";
            else if (lastFrameAgeMs() > 5000) health = "stalled";
            else health = "ok";
        }
        j["health"] = health;
        std::string last_error = error_;
        if (last_error.empty()) last_error = stream_error();
        j["lastError"] = last_error;
        Json ms = Json::array();
        {
            std::lock_guard<std::mutex> lk(models_mu_);
            for (auto& rt : models_) ms.push_back(rt->spec->name);
        }
        j["models"] = ms;
        j["lastFrameAgeMs"] = lastFrameAgeMs();
        j["lastProgressAgeMs"] = lastProgressAgeMs();
        j["everFrame"] = ever_frame_.load();
        // Cumulative counters (2026-12-01): preview instability triage needs
        // to know whether a channel is slow at decode, at tile render or at
        // status-card generation.  Rates are computed by the caller from two
        // samples.
        j["frames"] = frames_total_.load();
        j["statusCards"] = status_cards_.load();
        j["tileRenders"] = tile_renders_.load();
        j["singleRenders"] = single_renders_.load();
        j["tileMs"] = dbg_tile_ms_.load();
        j["singleMs"] = dbg_single_ms_.load();
        j["trackMs"] = dbg_track_ms_.load();
        j["gapMs"] = dbg_gap_ms_.load();
        // 2026-12-15 (v1.4.72): capacity estimation for the Web UI warning.
        // Average decoded fps since the Task started and the effective detect
        // cadence; the capacity endpoint normalizes fps against the 25 fps
        // source and reports the cadence of the new algorithms.
        {
            const int64_t elapsed = now_ms() - task_start_ms_.load();
            const double fps_avg = elapsed > 500
                ? static_cast<double>(frames_total_.load()) * 1000.0 / elapsed
                : 0.0;
            const double recent = fps_recent_.load();
            j["fps"] = std::round((recent > 0.0 ? recent : fps_avg) * 100.0) / 100.0;
            j["detectMs"] = detect_min_interval_ms_;
        }
        return j;
    }
private:
    struct ModelRuntime {
        ModelConfig config;
        const ModelSpec* spec = nullptr;
        std::deque<bool> window;
        bool base_only = false;  // internal person detector feeding classifiers
        // Label drawn on preview/alarm images.  Behaviour models compose it
        // from the enabled behaviours (抽烟/打电话/玩手机 joined with "/").
        std::string display_label;
        // Per-algorithm cadence: production runs each algorithm as its own
        // pipeline and skips frames it cannot keep up with.  A crop
        // algorithm only needs to refresh a few times per second; running
        // all of them on every round is what multiplied the VPP work.
        int64_t min_interval_ms = 0;
        int64_t last_run_ms = 0;
        bool confirmed = false;  // blue countdown passed -> red until target gone
        float report_conf = 0.0f;  // production threshold_for_people for this task
        // Deep people mode: last merged 4-tile detections + their timestamp, so
        // the 4 VPP/TPU passes run at a bounded cadence instead of every frame.
        std::vector<Detection> deep_dets;
        int64_t deep_ms = 0;
        int64_t first_seen_ms = 0;
        int64_t last_seen_ms = 0;
        int64_t last_alarm_ms = 0;
        // Next allowed upload for this algorithm.  Kept separately from the
        // per-target `alarmed` flag so a 86400s minimum interval survives
        // target churn and preview/inference hiccups.
        int64_t next_report_ms = 0;
        int64_t last_log_ms = 0;
        struct TargetState {
            bool confirmed = false;
            bool alarmed = false;
            int64_t first_seen_ms = 0;
            int64_t last_seen_ms = 0;
            int64_t last_alarm_ms = 0;
            // test/aibox-model-web TargetTracker requires >=2 hits inside the
            // sliding window before a target can be confirmed; one noisy frame
            // must not start a countdown.
            int hits = 0;
            cv::Rect2f rect;
        };
        std::vector<TargetState> targets;  // independent per-target countdown state
    };
    // Compose the visible label from the *enabled* behaviours so a task that
    // only enables smoking shows 抽烟, not 抽烟/打电话.  Multiple enabled
    // behaviours are joined with "/" into one label (production style).
    // Per-algorithm refresh interval.  Production pipelines each algorithm
    // and drops frames when behind (onAllAlgoSkipped); we bound how often
    // a crop algorithm runs instead of running all of them every round.
    static int64_t algorithm_interval_ms(const ModelSpec* spec) {
        if (!spec) return 0;
        int64_t base = 400;
        if (const char* e = std::getenv("AIDETECT_ALG_INTERVAL_MS"))
            base = std::max<int64_t>(0, std::atoi(e));
        if (base <= 0) return 0;
        switch (spec->type) {
            case ModelType::AttrClassifier:
            case ModelType::YoloV10Crop:
                return base;
            case ModelType::BoatLifeJacket:
                return base * 5 / 4;
            case ModelType::YoloV5Crop:
                return base * 3 / 2;
            default:
                return 0;  // base person detector runs every round
        }
    }
    static std::string display_label_for(const ModelRuntime& rt) {
        // 2026-12-11 (iteration 101): only the behaviour crop model composes
        // its label from the enabled behaviours.  ModelType::YoloV5 also covers
        // people/people_gather, and matching on the type alone labelled the
        // gather box "抽烟/打电话/玩手机" instead of "人员聚集".
        const bool behaviour =
            rt.spec && (rt.spec->type == ModelType::YoloV5Crop ||
                         rt.spec->name == "behavior" ||
                         rt.spec->name == "smoking_call");
        if (behaviour) {
            std::vector<std::string> parts;
            if (rt.config.behavior_enable_smoking) parts.push_back("抽烟");
            if (rt.config.behavior_enable_calling) parts.push_back("打电话");
            if (rt.config.behavior_enable_playing) parts.push_back("玩手机");
            if (!parts.empty()) {
                std::string s;
                for (size_t i = 0; i < parts.size(); ++i) {
                    if (i) s += "/";
                    s += parts[i];
                }
                return s;
            }
        }
        return rt.spec ? rt.spec->report_content : std::string();
    }
    struct PendingVideo {
        bool active = false;
        // True while one thread owns the finalize (rename + HEVC transcode +
        // report).  detect() runs on the infer thread, so save_alarm()'s
        // finalize_video() and the decode loop's finalize_video(false) used to
        // run concurrently on the same clip: both renamed, both started the
        // HEVC->H.264 transcode into the same .h264.tmp.mp4 and both reported
        // the alarm.  That corrupted the MP4 (0:00 in the Web UI) and created
        // duplicate alarm rows.  Only the owner may touch pending_.
        bool finalizing = false;
        // True when the clip is produced asynchronously by sail::Decoder::dump
        // and therefore has to be finalized by the decode loop's periodic
        // finalize_video(false).  Ring/worker clips are finalized by the thread
        // inside save_alarm; the decode loop must never take those over.
        bool async_pending = false;
        uint64_t gen = 0;
        std::string tmp_path;
        std::string final_path;
        Json report;
        int64_t ready_ms = 0;
    };
    std::mutex pending_mu_;
    std::mutex save_alarm_mu_;
    uint64_t pending_gen_ = 0;
    void run() {
        started_ms_ = now_ms();
        last_frame_ms_ = 0;
        ever_frame_ = false;
        while (!stop_) {
            failed_ = false;
            error_.clear();
            running_ = true;
            publish_status("正在连接监控视频流...");
            try {
                if (use_multi_) {
                    run_multi();
                } else {
                    run_single();
                }
            } catch (const std::exception& e) {
                log_warn(cfg_.task_id + " stream loop: " + e.what());
            }
            if (stop_) break;
            publish_status("视频流连接中断，正在重连...");
            std::this_thread::sleep_for(std::chrono::milliseconds(2000));
        }
    }
    static bool is_stream_source(const std::string& s) {
        return s.rfind("rtsp://", 0) == 0 || s.rfind("udp://", 0) == 0 ||
               s.rfind("rtmp://", 0) == 0 || s.rfind("http://", 0) == 0 ||
               s.rfind("https://", 0) == 0;
    }
    static bool is_gcloud_source(const std::string& s) {
        return s.rfind("gcloud://", 0) == 0;
    }
    // Resolve a platform address (ISC / 集团安全云平台) to a stream URL.  Raw
    // stream addresses are returned unchanged.
    static std::string resolve_platform_source(const std::string& address) {
        if (address.rfind("isc://", 0) == 0) return IscResolver::resolve(address);
        if (is_gcloud_source(address)) return GcloudResolver::resolve(address);
        return address;
    }
    // Gateway start for a 集团安全云平台 channel: the platform hands back an
    // RTSP URL (with a short-lived token) and the gateway/ring path is the
    // same as a plain RTSP channel.
    bool start_gcloud_gateway() {
        for (int attempt = 0; attempt < 2; ++attempt) {
            last_progress_ms_ = now_ms();
            try {
                gateway_bsf_hevc_ = (attempt == 1);
                std::string url = GcloudResolver::resolve(cfg_.channel_address);
                log_info(cfg_.task_id + " GCLOUD candidate url=" +
                         url.substr(0, url.find('?')));
                if (start_gateway(url)) {
                    upstream_url_ = url;
                    return true;
                }
                if (upstream_hevc_ != 1) break;
            } catch (const std::exception& e) {
                log_warn(cfg_.task_id + " GCLOUD resolve failed: " + e.what());
                set_stream_error(std::string("GCLOUD: ") + e.what());
                break;
            }
        }
        gateway_bsf_hevc_ = false;
        return false;
    }
    // 1.5s, 3s, 6s, 12s, 24s, 30s for the first failures, then a 2-minute
    // probe: a permanently dead ISC channel must not keep re-initialising the
    // VPU and stealing decode time from healthy channels. Recovery is still
    // automatic within two minutes.
    int open_backoff_ms() const {
        if (open_fail_count_ >= 6) return 120000;
        int n = std::min(open_fail_count_, 4);
        return std::min(30000, 1500 * (1 << n));
    }
    void run_multi() {
        try {
            sail::Handle handle(0);
            sail::Bmcv bmcv(handle);
            std::string source = cfg_.channel_address;
            if (source.rfind("isc://", 0) == 0 || is_gcloud_source(source)) {
                const bool isc = source.rfind("isc://", 0) == 0;
                int isc_retry = 0;
                while (!stop_) {
                    try {
                        source = resolve_platform_source(source);
                        isc_retry = 0;
                        log_info(cfg_.task_id + (isc ? " ISC resolved to rtsp"
                                                     : " GCLOUD resolved to rtsp"));
                        break;
                    } catch (const std::exception& e) {
                        log_warn(cfg_.task_id + (isc ? " ISC retry: " : " GCLOUD retry: ") +
                                 e.what());
                        publish_status(isc ? "ISC 地址解析失败，正在重试..."
                                           : "集团安全云平台地址解析失败，正在重试...");
                        int wait = std::min(30000, 2000 << std::min(4, isc_retry));
                        wait += (isc_retry % 5) * 300;
                        ++isc_retry;
                        std::this_thread::sleep_for(std::chrono::milliseconds(wait));
                    }
                }
                if (stop_) {
                    running_ = false;
                    return;
                }
            }
            if (!is_stream_source(source) && !std::filesystem::exists(source)) {
                failed_ = true;
                error_ = "unsupported channel address: " + source;
                log_error(cfg_.task_id + " " + error_);
                running_ = false;
                return;
            }
            source_url_ = source;
            start_recorder();
            int ch = -1;
            while (!stop_) {
                ch = decode_pool_.add(group_, slot_, source);
                if (ch >= 0) {
                    open_fail_count_ = 0;
                    break;
                }
                ++open_fail_count_;
                publish_status("正在连接监控视频流...");
                std::this_thread::sleep_for(std::chrono::milliseconds(open_backoff_ms()));
            }
            if (stop_ || ch < 0) {
                running_ = false;
                return;
            }
            std::vector<int> shape;
            for (int i = 0; i < 100; ++i) {
                shape = decode_pool_.shape(group_, slot_);
                if (shape.size() >= 4 && shape[2] > 0 && shape[3] > 0) break;
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
            }
            while (!stop_ &&
                   !(shape.size() >= 4 && shape[2] > 0 && shape[3] > 0)) {
                publish_status("视频流未就绪，正在重试...");
                std::this_thread::sleep_for(std::chrono::milliseconds(2000));
                shape = decode_pool_.shape(group_, slot_);
            }
            if (stop_) {
                running_ = false;
                return;
            }
            frame_w_ = shape[3];
            frame_h_ = shape[2];
            log_info(cfg_.task_id + " multidecoder opened shape=" +
                     ModelInstance::shape_to_string(shape));
            HighResGuard high_res_lease{this};
            if (frame_h_ >= 1000) {
                if (!high_res_gate().acquire()) {
                    failed_ = true;
                    error_ = "high-resolution task capacity reached (max " +
                             std::to_string(high_res_gate().max()) + ")";
                    log_error(cfg_.task_id + " " + error_);
                    running_ = false;
                    return;
                }
                high_res_lease.held = true;
                high_res_held_ = true;
            }
            const char* grace_env = std::getenv("AIDETECT_TASK_START_GRACE_MS");
            int grace_ms = grace_env ? std::max(0, std::atoi(grace_env)) : 0;
            if (grace_ms > 0 && !stop_)
                std::this_thread::sleep_for(std::chrono::milliseconds(grace_ms));
            if (!std::getenv("AIDETECT_NO_DUMP")) {
                // Must be enabled before the first read(); enabling after a
                // frame has already been decoded can crash in SAIL dump.
                decode_pool_.enable_dump(
                    group_, slot_, std::max(12, cfg_.video_duration + 2));
            }
                        int frame_id = 0;
            while (!stop_) {
                sail::BMImage frame;
                int ret = decode_pool_.read(group_, slot_, frame);
                finalize_video(false);
                if (ret != 0) {
                    publish_status("正在重连监控视频流...");
                    // MultiDecoder reconnects internally in a tight loop that
                    // floods the log and burns a core (observed: channel 3
                    // spinning at 5003).  Remove the channel instead, back off,
                    // then re-add with a freshly resolved URL on the next loop.
                    if (!stop_) {
                        decode_pool_.remove(group_, slot_);
                        ++open_fail_count_;
                        std::this_thread::sleep_for(std::chrono::milliseconds(
                            open_backoff_ms()));
                        if (cfg_.channel_address.rfind("isc://", 0) == 0) {
                            try {
                                source = IscResolver::resolve(cfg_.channel_address);
                                source_url_ = source;
                            } catch (const std::exception& e) {
                                log_warn(cfg_.task_id + " ISC re-resolve: " + e.what());
                            }
                        }
                        int re = decode_pool_.add(group_, slot_, source);
                        if (re >= 0) {
                            open_fail_count_ = 0;
                            // Do not paint a black "已恢复" card over the live
                            // picture: the next real frame replaces it anyway
                            // and the flash reads as another disconnect.
                            set_stream_status("");
                            log_info(cfg_.task_id + " multidecoder reconnected");
                        }
                    }
                    std::this_thread::sleep_for(std::chrono::milliseconds(100));
                    continue;
                }
                process_frame(frame, handle, bmcv, frame_id);
            }
            if (pending_.active) {
                int64_t wait_ms = pending_.ready_ms + 1500 - now_ms();
                if (wait_ms > 0)
                    std::this_thread::sleep_for(std::chrono::milliseconds(wait_ms));
            }
            finalize_video(true);
            log_info(cfg_.task_id + " multidecoder task stopped");
        } catch (const std::exception& e) {
            failed_ = true;
            error_ = e.what();
            log_error(cfg_.task_id + " multidecoder exception: " + error_);
        }
    }
    void run_single() {
        std::unique_ptr<sail::Decoder> decoder_holder;
        try {
            sail::Handle handle(0);
            sail::Bmcv bmcv(handle);
            std::string source = cfg_.channel_address;
            const bool isc_source = source.rfind("isc://", 0) == 0;
            const bool gcloud_source = is_gcloud_source(source);
            if (!isc_source && !gcloud_source && !is_stream_source(source) &&
                !std::filesystem::exists(source)) {
                failed_ = true;
                error_ = "unsupported channel address: " + source;
                log_error(cfg_.task_id + " " + error_);
                running_ = false;
                return;
            }
            upstream_url_ = source;
            // Open (or reopen) our own decoder.  Centralised because both the
            // file-loop reopen and the reconnect path used to hand-roll it and
            // left decoder_ dangling when the open failed: the next
            // decoder_->read() then dereferenced freed memory and crashed
            // inside libsail (2026-11-22 crash -> zombie process stuck in the
            // VPU driver -> port 9000 listening with no accept -> preview
            // spinner forever).  Never call read() unless this returned true.
            auto open_decoder = [&]() -> bool {
                try {
                    std::lock_guard<std::mutex> hw(decode_hw_mutex());
                    decoder_holder = std::make_unique<sail::Decoder>(source_url_, true, 0);
                    if (!decoder_holder->is_opened()) {
                        decoder_holder.reset();
                        decoder_ = nullptr;
                        return false;
                    }
                    decoder_ = decoder_holder.get();
                    if (!std::getenv("AIDETECT_NO_DUMP"))
                        decoder_->enable_dump(std::max(12, cfg_.video_duration + 2));
                    return true;
                } catch (const std::exception& e) {
                    decoder_holder.reset();
                    decoder_ = nullptr;
                    set_stream_error(std::string("decoder open: ") + e.what());
                    log_warn(cfg_.task_id + " decoder open failed: " + e.what());
                    return false;
                }
            };
            while (!stop_) {
                if (gateway_pid_.empty()) {
                    bool gateway_ok = true;
                    // ISC URLs are single-use: resolve() is called on every attempt and
                    // isc_rot_ rotates the candidate when an open or read fails.
                    // ISC keeps the gateway: 36 direct sail::Decoder objects exhaust the
                    // VPU on this box (verified: whole box stalls, reboot
                    // needed).  Non-ISC sources decode in-process.
                    if (direct_decode_enabled() && !use_gateway_) {
                        source_url_ = direct_decode_url();
                        gateway_ok = !source_url_.empty();
                    } else {
                        gateway_ok = isc_source ? start_isc_gateway()
                                               : gcloud_source ? start_gcloud_gateway()
                                                               : start_gateway(source);
                    }
                    if (!gateway_ok) {
                        ++open_fail_count_;
                        publish_status("正在连接监控视频流...");
                        std::this_thread::sleep_for(std::chrono::milliseconds(open_backoff_ms()));
                        continue;
                    }
                    // start_recorder() is a no-op unless a gateway fan-out
                    // exists (see its guard): alarm clips then come from the
                    // local MPEG-TS ring, and other channels keep the
                    // --dump-only worker fallback.
                    start_recorder();
                }
                try {
                    std::lock_guard<std::mutex> hw(decode_hw_mutex());
                    decoder_holder = std::make_unique<sail::Decoder>(source_url_, true, 0);
                    decoder_ = decoder_holder.get();
                    if (decoder_->is_opened()) {
                        open_fail_count_ = 0;
                        break;
                    }
                } catch (const std::exception& e) {
                    log_warn(cfg_.task_id + " decoder open: " + e.what());
                    if (cfg_.channel_address.rfind("isc://", 0) == 0) {
                        // Codec open failed although the gateway has data:
                        // force the next ISC candidate (other streamType or
                        // protocol) instead of retrying the same stream.
                        ++isc_rot_;
                        stop_gateway();
                        ++open_fail_count_;
                        std::this_thread::sleep_for(
                            std::chrono::milliseconds(open_backoff_ms()));
                    }
                    set_stream_error(std::string("decoder open: ") + e.what());
                    decoder_holder.reset();
                    decoder_ = nullptr;
                }
                ++open_fail_count_;
                publish_status("正在连接监控视频流...");
                // Persistent failures must not hammer the VPU: 24 unreachable
                // ISC channels retrying every 1.5s starved the live decoders.
                std::this_thread::sleep_for(std::chrono::milliseconds(open_backoff_ms()));
            }
            if (stop_ || !decoder_ || !decoder_->is_opened()) {
                running_ = false;
                return;
            }
            auto frame_shape = decoder_->get_frame_shape();
            while (!stop_ &&
                   !(frame_shape.size() >= 4 && frame_shape[2] > 0 &&
                     frame_shape[3] > 0)) {
                publish_status("视频流未就绪，正在重试...");
                std::this_thread::sleep_for(std::chrono::milliseconds(2000));
                if (decoder_) frame_shape = decoder_->get_frame_shape();
            }
            if (stop_) {
                running_ = false;
                return;
            }
            frame_w_ = frame_shape[3];
            frame_h_ = frame_shape[2];
            log_info(cfg_.task_id + " decoder opened shape=" +
                     ModelInstance::shape_to_string(frame_shape));
            HighResGuard high_res_lease{this};
            if (frame_h_ >= 1000) {
                if (!high_res_gate().acquire()) {
                    failed_ = true;
                    error_ = "high-resolution task capacity reached (max " +
                             std::to_string(high_res_gate().max()) + ")";
                    log_error(cfg_.task_id + " " + error_);
                    running_ = false;
                    return;
                }
                high_res_lease.held = true;
                high_res_held_ = true;
                log_info(cfg_.task_id + " high-res slot=" +
                         std::to_string(high_res_gate().active()) + "/" +
                         std::to_string(high_res_gate().max()));
            }
            if (!std::getenv("AIDETECT_NO_DUMP"))
                decoder_->enable_dump(std::max(12, cfg_.video_duration + 2));
                        int frame_id = 0;
            int fail_count = 0;
            while (!stop_) {
                if (!decoder_) {
                    // A failed loop reopen/reconnect drops the decoder; retry
                    // the open here with backoff instead of dereferencing a
                    // null pointer on the next line.
                    if (!open_decoder()) {
                        ++open_fail_count_;
                        publish_status("视频源打开失败，正在重试...");
                        std::this_thread::sleep_for(
                            std::chrono::milliseconds(open_backoff_ms()));
                        continue;
                    }
                    open_fail_count_ = 0;
                    fail_count = 0;
                }
                sail::BMImage frame;
                int ret = decoder_->read(handle, frame);
                if (ret == 0 &&
                    recorder_restart_pending_.exchange(false, std::memory_order_acq_rel))
                    restart_recorder();
                finalize_video(false);
                if (ret != 0) {
                    ++fail_count;
                    // The thread is alive (read returned, just no data), so this
                    // is NOT a wedged task: bump progress so the stream
                    // supervisor does not rebuild the whole task (and leak a new
                    // decoder) for a channel that is merely offline.  The
                    // gateway watchdog + soft reconnect handle recovery.
                    last_progress_ms_ = now_ms();
                    // Playing a local file to the end is a loop point, not a
                    // stream failure.  Reopen at once and keep the last frame
                    // on screen; the old path counted five read failures,
                    // painted the black "正在重连" card and only then reopened,
                    // which is exactly the mp4 flicker the user saw.
                    if (file_source_) {
                        if (decoder_holder) decoder_holder.reset();
                        decoder_ = nullptr;
                        pace_t0_ms_ = 0;
                        paced_frames_ = 0;
                        if (!open_decoder()) {
                            ++open_fail_count_;
                            // Back off instead of hammering the VPU: the old
                            // 50 ms tight retry created/destroyed decoders
                            // faster than the VPU could recycle channels and
                            // was a main contributor to bmvpu_dec_create
                            // failures (VPU decoder exhaustion).
                            log_warn(cfg_.task_id + " file loop reopen failed, retry in " +
                                     std::to_string(open_backoff_ms()) + "ms");
                            publish_status("视频源打开失败，正在重试...");
                            std::this_thread::sleep_for(
                                std::chrono::milliseconds(open_backoff_ms()));
                        } else {
                            open_fail_count_ = 0;
                            fail_count = 0;
                        }
                        std::this_thread::sleep_for(std::chrono::milliseconds(50));
                        continue;
                    }
                    // One dropped frame must not replace the picture with the
                    // black "reconnecting" card: keep the last decoded frame
                    // on screen (production holds the previous frame) until
                    // the stream has really been silent for ~0.6s.
                    if (fail_count >= 3)
                        publish_status("正在重连监控视频流...");
                    if (fail_count >= 5) {
                        // Two reconnect modes:
                        //  - soft: keep the decoder (and its dmabuf set) and only
                        //    re-fork the gateway on the SAME local UDP ports.
                        //    Every full rebuild allocates a fresh sail::Decoder
                        //    whose buffers libsail never fully returns, which is
                        //    the main dmabuf growth source (2026-12-05:
                        //    ~2.5/min, ~+40 per rebuild).
                        //  - hard: destroy the decoder and rebuild it (needed
                        //    when the decoder itself is wedged, after two soft
                        //    attempts, or for direct-decode sources).
                        const bool soft = use_gateway_ && decoder_holder &&
                                          !decoder_dump_used_ && soft_reconnects_ < 2;
                        if (soft) {
                            reuse_gateway_ports_ = true;
                        } else {
                            // Only leak when sail's asynchronous dump really owns
                            // the decoder.  The old code leaked on every stop that
                            // followed any alarm (ring/worker clip included), which
                            // permanently consumed one VPU decoder channel per
                            // restart and drove the box into decoder exhaustion.
                            if (decoder_dump_used_ && decoder_holder) {
                                decoder_holder.release();
                                log_warn(cfg_.task_id + " decoder kept alive for async dump");
                            } else if (decoder_holder) {
                                decoder_holder.reset();
                            }
                            decoder_ = nullptr;
                            soft_reconnects_ = 0;
                        }
                        std::this_thread::sleep_for(std::chrono::milliseconds(1200));
                        bool gateway_ok = true;
                        // ISC URLs are single-use: resolve() is called on every attempt and
                        // isc_rot_ rotates the candidate when an open or read fails.
                        // ISC keeps the gateway: 36 direct sail::Decoder objects exhaust the
                    // VPU on this box (verified: whole box stalls, reboot
                    // needed).  Non-ISC sources decode in-process.
                    if (direct_decode_enabled() && !use_gateway_) {
                            source_url_ = direct_decode_url();
                            gateway_ok = !source_url_.empty();
                        } else {
                            gateway_ok = isc_source ? start_isc_gateway()
                                                   : gcloud_source ? start_gcloud_gateway()
                                                                   : start_gateway(source);
                        }
                        reuse_gateway_ports_ = false;
                        if (!gateway_ok) {
                            ++open_fail_count_;
                            std::this_thread::sleep_for(std::chrono::milliseconds(open_backoff_ms()));
                            continue;
                        }
                        restart_recorder();
                        if (soft) {
                            ++soft_reconnects_;
                            decoder_dump_used_ = false;
                            fail_count = 0;
                            log_info(cfg_.task_id +
                                     " decoder kept, gateway restarted on same udp ports");
                            set_stream_status("");
                        } else if (open_decoder()) {
                            soft_reconnects_ = 0;
                            decoder_dump_used_ = false;
                            fail_count = 0;
                            log_info(cfg_.task_id + " decoder reconnected");
                            // Reset the status text instead of pushing a black
                            // "已恢复" card; the next frame overwrites nothing.
                            set_stream_status("");
                        } else {
                            if (isc_source) ++isc_rot_;
                            publish_status("重连失败，继续重试");
                        }
                    }
                    std::this_thread::sleep_for(std::chrono::milliseconds(200));
                    continue;
                }
                fail_count = 0;
                soft_reconnects_ = 0;
                process_frame(frame, handle, bmcv, frame_id);
                // Real-time pacing for local files: decode alone is much
                // faster than playback, and an unpaced clip reopens every
                // couple of seconds.  Keep the loop at the source's own rate.
                // AIDETECT_FILE_MAX_FPS optionally slows playback further: a
                // 4K test clip at 25 fps costs ~200 Mpix/s of VPU decoding,
                // while detection only runs at ~3 Hz, so the knob trades
                // playback speed for box headroom (0 = source rate).
                if (file_source_ && file_fps_ > 0) {
                    double play_fps = file_fps_;
                    if (file_max_fps_ > 0) {
                        if (file_max_fps_ < play_fps) play_fps = file_max_fps_;
                    } else if (file_hicap_fps_ > 0 && frame_w_ > 1920 &&
                               play_fps > file_hicap_fps_) {
                        // 0 = real time, but keep 4K/2.5K test clips at 20 fps
                        // so a 25 fps 4K source cannot overrun the VPU.
                        play_fps = file_hicap_fps_;
                    }
                    const int64_t now = now_ms();
                    if (pace_t0_ms_ <= 0) pace_t0_ms_ = now;
                    ++paced_frames_;
                    const double due =
                        pace_t0_ms_ + paced_frames_ * 1000.0 / play_fps;
                    const double wait = due - now;
                    if (wait > 0 && wait < 1000)
                        std::this_thread::sleep_for(
                            std::chrono::milliseconds(static_cast<int>(wait)));
                }
            }
            if (pending_.active) {
                int64_t wait_ms = pending_.ready_ms + 1500 - now_ms();
                if (wait_ms > 0) {
                    log_info(cfg_.task_id + " waiting for video dump before stop");
                    std::this_thread::sleep_for(std::chrono::milliseconds(wait_ms));
                }
            }
            finalize_video(true);
            // Normal destruction: finalize_video already waited out the
            // post-seconds window, so nothing is using the decoder any more.
            // (Decoders were previously leaked here whenever any alarm clip
            // had been produced, exhausting the VPU decoder channels.)
            if (decoder_dump_used_ && decoder_holder) {
                decoder_holder.release();
            } else if (decoder_holder) {
                decoder_holder.reset();
            }
            decoder_ = nullptr;
            log_info(cfg_.task_id + " task stopped");
        } catch (const std::exception& e) {
            failed_ = true;
            error_ = e.what();
            if (decoder_dump_used_ && decoder_holder) {
                decoder_holder.release();
            } else if (decoder_holder) {
                decoder_holder.reset();
            }
            decoder_ = nullptr;
            log_error(cfg_.task_id + " task exception: " + error_);
            // A hung VPU poisons every later decoder open; the watchdog has to
            // recycle the process (only a fresh bm_dev init clears it).
            if (error_.find("VPU is hung") != std::string::npos)
                vpu_hung_flag() = true;
        }
        running_ = false;
    }
    // Production keeps per-channel pooled frames (dmabuf stayed at 133 over
    // 39 h) while allocating one image per resize grew ours to 1359 in 15 h.
    // Cache the VPP/model input images per (format,size) and reuse them; the
    // inference thread is the only user, so no locking is needed here.
    std::map<uint64_t, sail::BMImage> infer_pool_;
    sail::BMImage* pooled_frame(sail::Handle& handle, bm_image_format_ext fmt,
                                bm_image_data_format_ext dtype, int w, int h) {
        const uint64_t key = (static_cast<uint64_t>(fmt) << 48) |
                             (static_cast<uint64_t>(w) << 20) |
                             static_cast<uint64_t>(h);
        auto it = infer_pool_.find(key);
        if (it != infer_pool_.end()) return &it->second;
        try {
            auto res = infer_pool_.emplace(
                key, sail::BMImage(handle, h, w, fmt, dtype));
            if (res.second) return &res.first->second;
        } catch (const std::exception& e) {
            log_warn(cfg_.task_id + " pool alloc: " + e.what());
        }
        return nullptr;
    }

    // Run one detection model on a sub-rect of the frame and return boxes in
    // frame coordinates.  Production's deep mode (get_deep_mode_board_boxes_
    // from_any_detection) uses exactly this: crop with padding, infer, then map
    // the boxes back by the crop origin.
    std::vector<Detection> infer_detection_rect(ModelRuntime& rt, sail::BMImage& frame,
                                                sail::Handle& handle, sail::Bmcv& bmcv,
                                                int rx, int ry, int rw, int rh) {
        int net_w = rt.spec->input_w > 0 ? rt.spec->input_w : 640;
        int net_h = rt.spec->input_h > 0 ? rt.spec->input_h : 640;
        if (rw <= 0 || rh <= 0) return {};
        float r = std::min(static_cast<float>(net_w) / rw,
                           static_cast<float>(net_h) / rh);
        int tw = static_cast<int>(std::round(rw * r));
        int th = static_cast<int>(std::round(rh * r));
        int tx = (net_w - tw) / 2;
        int ty = (net_h - th) / 2;
        sail::PaddingAtrr pad;
        pad.set_stx(tx);
        pad.set_sty(ty);
        pad.set_w(tw);
        pad.set_h(th);
        pad.set_r(114);
        pad.set_g(114);
        pad.set_b(114);
        sail::BMImage* resized = pooled_frame(
            handle, frame.format(), DATA_TYPE_EXT_1N_BYTE, net_w, net_h);
        sail::BMImage* pre = pooled_frame(
            handle, FORMAT_RGB_PLANAR, DATA_TYPE_EXT_FLOAT32, net_w, net_h);
        if (!resized || !pre) return {};
        if (bmcv.vpp_crop_and_resize_padding(frame, *resized, rx, ry, rw, rh,
                                             net_w, net_h, pad,
                                             bmcv_resize_algorithm::BMCV_INTER_LINEAR) != 0)
            return {};
        // NV12(limited range) -> RGB must go through convert_format: the direct
        // convert_to path keeps studio-swing RGB (16..235) and made every person
        // score ~0.2 lower than the same frame normalised from a full-range
        // JPEG (测试_17: runtime 0.35~0.43 vs offline 0.57).  convert_format is
        // the same CSC the preview uses, so the model now sees full-range RGB
        // like production does.
        bool used_csc = false;
        if (!std::getenv("AIDETECT_INPUT_LEGACY_CSC")) {
            try {
                sail::BMImage rgb = bmcv.convert_format(*resized, FORMAT_RGB_PACKED);
                if (rgb.width() == net_w && rgb.height() == net_h) {
                    bmcv.convert_to(rgb, *pre,
                                    std::make_tuple(
                                        std::make_pair(rt.spec->alpha, rt.spec->beta),
                                        std::make_pair(rt.spec->alpha, rt.spec->beta),
                                        std::make_pair(rt.spec->alpha, rt.spec->beta)));
                    used_csc = true;
                }
            } catch (const std::exception& e) {
                log_warn(cfg_.task_id + " csc rgb: " + e.what());
            }
        }
        if (!used_csc) {
            bmcv.convert_to(*resized, *pre,
                            std::make_tuple(
                                std::make_pair(rt.spec->alpha, rt.spec->beta),
                                std::make_pair(rt.spec->alpha, rt.spec->beta),
                                std::make_pair(rt.spec->alpha, rt.spec->beta)));
        }
        InferOutput out = scheduler_.infer(*rt.spec, *pre, handle, bmcv);
        std::vector<Detection> dets;
        if (rt.spec->type == ModelType::Damo) {
            dets = postprocess_damo(out, rt, rw, rh, r, tx, ty);
        } else if (rt.spec->type == ModelType::YoloV5) {
            dets = postprocess_yolov5(out, rt, rw, rh, r, tx, ty);
        } else if (rt.spec->type == ModelType::YoloV8) {
            dets = postprocess_yolov8(out, rt, rw, rh, r, tx, ty);
        } else if (rt.spec->type == ModelType::YoloV10) {
            dets = postprocess_yolov10(out, rt, rw, rh, r, tx, ty);
        } else if (rt.spec->type == ModelType::CrowdHead) {
            dets = postprocess_crowd(out, rt, rw, rh, r, tx, ty);
        } else {
            dets = postprocess_yolo(out, rt, rw, rh, r, tx, ty);
        }
        if (rx != 0 || ry != 0) {
            for (auto& d : dets) {
                d.x1 += rx;
                d.y1 += ry;
                d.x2 += rx;
                d.y2 += ry;
            }
        }
        return dets;
    }
    // Base person detection.  Production's `enable_people_deep_mode` runs the
    // person detector (people.bmodel, 640x384) on four 0.6-scale tiles (20%
    // overlap) instead of the whole frame: a 4K channel letterboxed into
    // 640x384 loses small workers entirely, while the same person in a
    // 2304x1296 tile scores >0.6.
    //
    // test/aibox-model-web parity (iteration 97, 2026-12-09):
    //  - deep mode is decided ONLY by the switch; there is no "wide frames use
    //    one full-frame pass" special case (that rule came from the older
    //    reference copy and was the reason 测试_2/测试_9 saw almost no boxes);
    //  - deep mode always uses people.bmodel, never people_big;
    //  - the four tiles are merged with the containment dedup then NMS 0.3
    //    (production `apply_nms_rect(boxes, 0.3)`), and the final result is
    //    de-duplicated again after the geometry filter, which is what stops
    //    the "人框里还有一个蓝框" (upper-body duplicate) artifact.
    std::vector<Detection> run_detection(ModelRuntime& rt, sail::BMImage& frame,
                                         sail::Handle& handle, sail::Bmcv& bmcv,
                                         int w, int h) {
        const bool base = rt.base_only;
        const bool deep = base && rt.config.people_deep;
        // The base detector is people.bmodel in both modes.
        ModelRuntime alt = rt;
        if (base) {
            if (const ModelSpec* ps = scheduler_.spec("people")) alt.spec = ps;
        }
        const int64_t now = now_ms();
        if (base && now - rt.last_log_ms >= 10000) {
            rt.last_log_ms = now;
            log_info(cfg_.task_id + " base run spec=" + alt.spec->name +
                     " frame=" + std::to_string(w) + "x" + std::to_string(h) +
                     " deep=" + (deep ? "1" : "0") +
                     " conf=" + std::to_string(rt.config.conf) +
                     " people_deep_cfg=" + (rt.config.people_deep ? "1" : "0"));
        }
        std::vector<Detection> dets;
        if (!deep) {
            dets = infer_detection_rect(alt, frame, handle, bmcv, 0, 0, w, h);
        } else {
            // 0.6 tile with the second tile anchored at w-tile_w: 4 rects, 20%
            // overlap, exactly the geometry production builds in
            // get_deep_mode_board_boxes_from_any_detection.
            const float k = 0.6f;
            const int tw = std::max(1, static_cast<int>(w * k));
            const int th = std::max(1, static_cast<int>(h * k));
            const int xs[2] = {0, std::max(0, w - tw)};
            const int ys[2] = {0, std::max(0, h - th)};
            int tile_hits[4] = {0, 0, 0, 0};
            for (int yi = 0; yi < 2; ++yi) {
                for (int xi = 0; xi < 2; ++xi) {
                    auto part = infer_detection_rect(alt, frame, handle, bmcv,
                                                     xs[xi], ys[yi], tw, th);
                    tile_hits[yi * 2 + xi] = static_cast<int>(part.size());
                    dets.insert(dets.end(), part.begin(), part.end());
                }
            }
            dets = dedup_persons(std::move(dets));
            dets = nms(dets, 0.3f);
            rt.deep_dets = dets;
            rt.deep_ms = now;
            if (dets.empty() && now - rt.last_log_ms >= 10000) {
                rt.last_log_ms = now;
                log_info(cfg_.task_id + " deep diag frame=" + std::to_string(w) + "x" +
                         std::to_string(h) + " tile=" + std::to_string(tw) + "x" +
                         std::to_string(th) + " hits=" + std::to_string(tile_hits[0]) +
                         "/" + std::to_string(tile_hits[1]) + "/" +
                         std::to_string(tile_hits[2]) + "/" +
                         std::to_string(tile_hits[3]) +
                         " conf=" + std::to_string(rt.config.conf));
            }
        }
        if (!base) return dets;
        // Geometry filter (reference `_plausible_person`) then the containment
        // dedup: deep tiles hand back both a full-body and an upper-body box for
        // the same worker, and drawing both is the nested blue box users saw.
        std::vector<Detection> plausible;
        plausible.reserve(dets.size());
        for (auto& d : dets)
            if (plausible_person(d, w, h)) plausible.push_back(d);
        dets = dedup_persons(std::move(plausible));
        if (!dets.empty() && now - rt.last_log_ms >= 5000) {
            rt.last_log_ms = now;
            float best = 0.f;
            for (auto& d : dets) best = std::max(best, d.score);
            log_info(cfg_.task_id + " base people deep=" + std::to_string(deep ? 1 : 0) +
                     " boxes=" + std::to_string(dets.size()) + " best=" +
                     std::to_string(best));
        }
        return dets;
    }
    // Reference `_dedup_persons`: keep the highest-score box, and when one box
    // is (almost) contained in another (intersection / smaller area > 0.75)
    // merge them into the union instead of drawing both.  Containment is what
    // deep tiles produce for the same person (full body + upper body).
    std::vector<Detection> dedup_persons(std::vector<Detection> dets) {
        std::sort(dets.begin(), dets.end(),
                  [](const Detection& a, const Detection& b) {
                      return a.score > b.score;
                  });
        std::vector<Detection> kept;
        for (auto& det : dets) {
            float area = std::max(1.0f, (det.x2 - det.x1) * (det.y2 - det.y1));
            Detection* dup = nullptr;
            for (auto& other : kept) {
                float ix1 = std::max(det.x1, other.x1);
                float iy1 = std::max(det.y1, other.y1);
                float ix2 = std::min(det.x2, other.x2);
                float iy2 = std::min(det.y2, other.y2);
                float inter = std::max(0.0f, ix2 - ix1) * std::max(0.0f, iy2 - iy1);
                if (inter <= 0) continue;
                float oarea = std::max(1.0f, (other.x2 - other.x1) * (other.y2 - other.y1));
                if (inter / std::min(area, oarea) > 0.75f) {
                    other.x1 = std::min(other.x1, det.x1);
                    other.y1 = std::min(other.y1, det.y1);
                    other.x2 = std::max(other.x2, det.x2);
                    other.y2 = std::max(other.y2, det.y2);
                    other.score = std::max(other.score, det.score);
                    dup = &other;
                    break;
                }
                if (det_iou(det, other) > 0.45f) { dup = &other; break; }
            }
            if (!dup) kept.push_back(det);
        }
        return kept;
    }
    // Reference `_plausible_person` (production onInferFinished geometry gate).
    bool plausible_person(const Detection& d, int w, int h) {
        float bw = d.x2 - d.x1, bh = d.y2 - d.y1;
        if (bw < 20 || bh < 20) return false;
        float aspect = bw / std::max(1.0f, bh);
        if (aspect < 0.12f || aspect > 1.60f) return false;
        if (bh > h * 0.92f || bw > w * 0.80f) return false;
        if (bw * bh > 0.30f * w * h) return false;
        return true;
    }
    void detect(sail::BMImage& frame, sail::Handle& handle, sail::Bmcv& bmcv,
                int64_t frame_ts) {
        const int64_t prof_t0 = now_ms();
        current_frame_ms_ = frame_ts;
        int w = frame.width();
        int h = frame.height();
        if (w <= 0 || h <= 0) return;
        if (frame_w_ <= 0) {
            frame_w_ = w;
            frame_h_ = h;
        }
        std::vector<Detection> all;
        std::vector<Detection> base;
        // Full-frame person boxes from the base detector.  These are not
        // drawn, but they are the stable anchor that tells the preview
        // tracker whether an attribute box (vest/boat/helmet) is still on a
        // real person or has become a ghost after the person left.
        std::vector<Detection> persons;
        // Production gives every algorithm its own pipeline and simply skips
        // algorithms on frames it cannot keep up with
        // (`TaskInstance::onAllAlgoSkipped`).  Running all four crop
        // algorithms over every person on every frame is what made a 4K task
        // need ~33 TPU passes per round and starve under 15 tasks.  Rotate a
        // bounded number of crop algorithms per round instead: each algorithm
        // still refreshes at a few Hz, the total demand stays flat.
        std::vector<std::string> crop_names;
        for (auto& rt : models_) {
            if (!rt->spec) continue;
            auto t = rt->spec->type;
            if (t == ModelType::YoloV10Crop || t == ModelType::YoloV5Crop ||
                t == ModelType::BoatLifeJacket || t == ModelType::AttrClassifier)
                crop_names.push_back(rt->spec->name);
        }
        std::vector<std::string> enabled;
        if (!crop_names.empty()) {
            size_t k = std::min(attr_models_per_round_, crop_names.size());
            for (size_t i = 0; i < k; ++i)
                enabled.push_back(crop_names[(attr_turn_ + i) % crop_names.size()]);
            ++attr_turn_;
        }
        auto crop_enabled = [&](const std::string& name) {
            for (auto& e : enabled)
                if (e == name) return true;
            return false;
        };
        for (auto& rt : models_) {
            if (rt->spec->type == ModelType::AttrClassifier) continue;
            // 人员聚集 is computed from the base person boxes (production
            // PeopleMethod minor 224), not by a separate full-frame inference.
            if (rt->spec->name == "people_gather") continue;
            // Crop models (helmet V3, behaviour) run only on person crops
            // below; a full-frame inference here wastes a TPU pass and its
            // 256x256 output is meaningless for a 4K frame.
            if (rt->spec->type == ModelType::YoloV10Crop ||
                rt->spec->type == ModelType::YoloV5Crop ||
                rt->spec->type == ModelType::BoatLifeJacket)
                continue;
            std::vector<Detection> dets = run_detection(*rt, frame, handle, bmcv, w, h);
            dets = filter_roi(dets, *rt, w, h);
            // Reference label parity: the alarm text comes from the algorithm
            // definition (人员聚集 etc.), never from the model's English class
            // name.  The base-only pass keeps an empty label.
            if (!rt->base_only) {
                for (auto& d : dets)
                    d.label = rt->display_label.empty() ? rt->spec->report_content
                                                        : rt->display_label;
            }
            if (rt->base_only && !dets.empty()) {
                // run_detection already applied the reference geometry filter
                // and containment dedup; only log a compact summary (the old
                // per-box INFO line flooded the log at 3 Hz per channel).
                if (now_ms() - rt->last_log_ms >= 5000) {
                    rt->last_log_ms = now_ms();
                    const auto& d = dets.front();
                    log_info(cfg_.task_id + " base " + rt->spec->name +
                             " boxes=" + std::to_string(dets.size()) +
                             " first=" + std::to_string((int)d.x1) + "," +
                             std::to_string((int)d.y1) + "," +
                             std::to_string((int)d.x2) + "," +
                             std::to_string((int)d.y2) +
                             " score=" + std::to_string(d.score));
                }
            }
            bool fired = false;
            if (!rt->base_only) {
                if (!dets.empty() && now_ms() - rt->last_log_ms >= 5000) {
                    rt->last_log_ms = now_ms();
                    log_info(cfg_.task_id + " model=" + rt->spec->name +
                             " detections=" + std::to_string(dets.size()));
                }
                fired = update_alarm(*rt, dets, frame, bmcv);
            }
            for (auto& d : dets) {
                if (rt->base_only) {
                    base.push_back(d);
                    persons.push_back(d);
                    continue;
                }
                base.push_back(d);
                all.push_back(d);
            }
        }
        const int64_t base_done_ms = now_ms();
        // Crop algorithms run on at most `max_crop_persons_` persons, largest
        // first.  A 4K construction feed can produce eight low-confidence
        // person boxes; classifying every one of them four times per round is
        // what multiplied the TPU demand.  Production's people threshold is
        // 0.85 and it skips frames per algorithm, so it never reaches that
        // fan-out.
        // Only persons at/above the production people threshold are classified;
        // lower-confidence persons still get their blue box.
        float people_report_conf = 0.0f;
        for (auto& rt : models_)
            if (rt->spec && (rt->spec->name == "people" || rt->spec->name == "people_big"))
                people_report_conf = std::max(people_report_conf, rt->report_conf);
        std::vector<Detection> crop_persons;
        for (auto& d : base)
            if (d.score >= people_report_conf) crop_persons.push_back(d);
        std::sort(crop_persons.begin(), crop_persons.end(),
                  [](const Detection& a, const Detection& b) {
                      return (a.x2 - a.x1) * (a.y2 - a.y1) >
                             (b.x2 - b.x1) * (b.y2 - b.y1);
                  });
        if (static_cast<int>(crop_persons.size()) > max_crop_persons_)
            crop_persons.resize(static_cast<size_t>(max_crop_persons_));
        // 2026-12-18 (v1.4.80): expire alarm-target state every round, even when
        // an algorithm has no detections this round.  update_alarm() returns
        // early on empty dets and several crop branches only call it when they
        // have detections; without this loop a confirmed/pending target could
        // survive any long gap without detections.  A later re-appearance then
        // matched the stale target and alarmed immediately (repeat branch / old
        // first_seen), bypassing the per-algorithm 持续确认 (task_19 16:55:40).
        {
            const int64_t prune_now = now_ms();
            for (auto& rt : models_) {
                if (!rt->spec || rt->base_only) continue;
                prune_alarm_targets(*rt, prune_now);
            }
        }
        // ---- 人员聚集 (production PeopleMethod minor 224, reference
        // `_run_people_gather`) ----
        // Each person box is expanded into a SQUARE candidate of width
        // ratio*w (x centred, y = person top, height also = ratio*w).  A
        // candidate that strictly intersects a candidate of an existing group
        // joins the FIRST such group; a group with >= cluster_people_threshold
        // candidates emits ONE box: the union of its candidates.
        for (auto& rt : models_) {
            if (!rt->spec || rt->spec->name != "people_gather") continue;
            float ratio = rt->config.cluster_expand > 0 ? rt->config.cluster_expand : 2.5f;
            ratio = std::max(1.0f, ratio);
            int min_people = rt->config.cluster_people > 0 ? rt->config.cluster_people : 3;
            struct Cand { float x1, y1, x2, y2; };
            struct Group { std::vector<Cand> items; };
            std::vector<Group> groups;
            for (auto& p : persons) {
                float pw = p.x2 - p.x1;
                if (pw <= 0) continue;
                int ex = static_cast<int>(ratio * pw);
                int nx = static_cast<int>(p.x1 - (ratio - 1.0f) * pw * 0.5f);
                int ny = static_cast<int>(p.y1);
                if (nx < 0) nx = 0;
                if (ny < 0) ny = 0;
                int nw = std::min(ex, w - nx);
                int nh = std::min(ex, h - ny);
                if (nw <= 0 || nh <= 0) continue;
                Cand c{static_cast<float>(nx), static_cast<float>(ny),
                       static_cast<float>(nx + nw), static_cast<float>(ny + nh)};
                int hit = -1;
                for (size_t g = 0; g < groups.size(); ++g) {
                    for (auto& o : groups[g].items) {
                        if (c.x1 < o.x2 && o.x1 < c.x2 && c.y1 < o.y2 && o.y1 < c.y2) {
                            hit = static_cast<int>(g);
                            break;
                        }
                    }
                    if (hit >= 0) break;
                }
                if (hit < 0) groups.push_back({{c}});
                else groups[hit].items.push_back(c);
            }
            std::vector<Detection> gdets;
            for (auto& g : groups) {
                if (static_cast<int>(g.items.size()) < min_people) continue;
                float gx1 = g.items.front().x1, gy1 = g.items.front().y1;
                float gx2 = g.items.front().x2, gy2 = g.items.front().y2;
                for (auto& c : g.items) {
                    gx1 = std::min(gx1, c.x1);
                    gy1 = std::min(gy1, c.y1);
                    gx2 = std::max(gx2, c.x2);
                    gy2 = std::max(gy2, c.y2);
                }
                Detection d;
                d.x1 = gx1; d.y1 = gy1; d.x2 = gx2; d.y2 = gy2;
                d.score = 1.0f;
                d.class_id = rt->spec->target_id;
                d.target = true;
                d.label = rt->display_label.empty() ? rt->spec->report_content
                                                    : rt->display_label;
                gdets.push_back(std::move(d));
            }
            // The cluster threshold already enforces the ">= N people" rule,
            // so each emitted box is a complete target.
            rt->config.exceed = 1;
            gdets = dedup_dets(std::move(gdets));
            bool fired = update_alarm(*rt, gdets, frame, bmcv);
            (void)fired;
            for (auto& d : gdets) all.push_back(d);
            if (!gdets.empty() && now_ms() - rt->last_log_ms >= 5000) {
                rt->last_log_ms = now_ms();
                log_info(cfg_.task_id + " people_gather groups=" +
                         std::to_string(groups.size()) + " boxes=" +
                         std::to_string(gdets.size()) + " min=" +
                         std::to_string(min_people) + " ratio=" +
                         std::to_string(ratio));
            }
        }
        // Attribute classifiers: vest classifies the whole person box (fixed
        // 1.0, reference v0.5.1); old-4-class helmet takes the top 70% and
        // falls back to the whole person below threshold.
        for (auto& rt : models_) {
            if (rt->spec->type == ModelType::YoloV10Crop) {
                if (!crop_enabled(rt->spec->name)) continue;
                // Per-algorithm cadence: skip this algorithm on rounds that are too
                // soon (production skips frames instead of queueing them).
                if (rt->min_interval_ms > 0 &&
                    now_ms() - rt->last_run_ms < rt->min_interval_ms)
                    continue;
                rt->last_run_ms = now_ms();
                int nw = rt->spec->input_w > 0 ? rt->spec->input_w : 256;
                int nh = rt->spec->input_h > 0 ? rt->spec->input_h : 256;
                std::vector<Detection> attrs;
                // test/aibox-model-web helmet_v3 parity:
                //  - alpha 1/255 (model.hpp), no CSC, 256x256 letterbox
                //  - TWO crops per person: 114% expand and head/shoulder
                //    (x-18%w, y-8%h, 1.36w x 0.85h)
                //  - rows are [x1,y1,x2,y2, p_no_helmet, p_helmet, p_person];
                //    no per-row argmax, no NMS, only IoU>0.45 head dedup
                //  - tracking/alarm box = parent person box; drawn box = the
                //    model's head box (class 0/1 only); one head per person,
                //    no-helmet wins over compliant.
                float helmet_th = rt->config.conf > 0 ? rt->config.conf : 0.5f;
                // ModelConfig.conf defaults to 0.25 when the task JSON has no
                // conf_thresh; the reference V3 default is 0.50 (戴帽阈值).
                if (helmet_th <= 0.25f) helmet_th = 0.5f;
                float no_helmet_th = rt->config.conf_no_helmet > 0
                                         ? rt->config.conf_no_helmet
                                         : 0.6f;
                auto prop = [](float v) {
                    if (v >= 0.0f && v <= 1.0f) return v;
                    return 1.0f / (1.0f + std::exp(-v));
                };
                struct HeadCand {
                    float x1 = 0, y1 = 0, x2 = 0, y2 = 0;
                    float s_no = 0, s_helmet = 0;
                };
                for (auto& p : crop_persons) {
                    if (p.class_id != 0 || p.x2 <= p.x1 || p.y2 <= p.y1) continue;
                    if (p.x2 - p.x1 < 8 || p.y2 - p.y1 < 8) continue;
                    float pw = p.x2 - p.x1, ph = p.y2 - p.y1;
                    std::vector<HeadCand> heads;
                    auto run_crop = [&](int cx, int cy, int cw, int ch) {
                        if (cx < 0) { cw += cx; cx = 0; }
                        if (cy < 0) { ch += cy; cy = 0; }
                        if (cx >= w || cy >= h) return;
                        cw = std::min(cw, w - cx);
                        ch = std::min(ch, h - cy);
                        if (cw <= 8 || ch <= 8) return;
                        float r = std::min(static_cast<float>(nw) / cw,
                                           static_cast<float>(nh) / ch);
                        int tw = static_cast<int>(std::round(cw * r));
                        int th = static_cast<int>(std::round(ch * r));
                        int tx = (nw - tw) / 2;
                        int ty = (nh - th) / 2;
                        sail::PaddingAtrr pad;
                        pad.set_stx(tx);
                        pad.set_sty(ty);
                        pad.set_w(tw);
                        pad.set_h(th);
                        pad.set_r(114);
                        pad.set_g(114);
                        pad.set_b(114);
                        sail::BMImage* crop = pooled_frame(
                            handle, frame.format(), DATA_TYPE_EXT_1N_BYTE, nw, nh);
                        sail::BMImage* pre = pooled_frame(
                            handle, FORMAT_RGB_PLANAR, DATA_TYPE_EXT_FLOAT32, nw, nh);
                        if (!crop || !pre) return;
                        if (bmcv.vpp_crop_and_resize_padding(
                                frame, *crop, cx, cy, cw, ch, nw, nh, pad,
                                bmcv_resize_algorithm::BMCV_INTER_LINEAR) != 0)
                            return;
                        bmcv.convert_to(*crop, *pre,
                                        std::make_tuple(
                                            std::make_pair(rt->spec->alpha, rt->spec->beta),
                                            std::make_pair(rt->spec->alpha, rt->spec->beta),
                                            std::make_pair(rt->spec->alpha, rt->spec->beta)));
                        InferOutput out = scheduler_.infer(*rt->spec, *pre, handle, bmcv);
                        if (out.tensors.empty() || out.tensors[0].data.empty()) return;
                        auto& t = out.tensors[0];
                        int cols = t.shape.size() >= 3 ? static_cast<int>(t.shape[2]) : 7;
                        if (cols < 7) return;
                        const size_t rows = t.data.size() / cols;
                        for (size_t i = 0; i < rows; ++i) {
                            const float* q = t.data.data() + i * cols;
                            // prop() keeps values already in 0..1 unchanged and
                            // applies sigmoid only to raw logits (the reference
                            // `sigmoid`); strict sigmoid here shifted scores.
                            float s_no = prop(q[4]);
                            float s_helmet = prop(q[5]);
                            if (s_no < no_helmet_th && s_helmet < helmet_th) continue;
                            HeadCand hc;
                            hc.x1 = (q[0] - tx) / r + cx;
                            hc.y1 = (q[1] - ty) / r + cy;
                            hc.x2 = (q[2] - tx) / r + cx;
                            hc.y2 = (q[3] - ty) / r + cy;
                            if (hc.x2 <= hc.x1 || hc.y2 <= hc.y1) continue;
                            hc.x1 = std::max(0.f, std::min(hc.x1, static_cast<float>(w - 1)));
                            hc.y1 = std::max(0.f, std::min(hc.y1, static_cast<float>(h - 1)));
                            hc.x2 = std::max(0.f, std::min(hc.x2, static_cast<float>(w - 1)));
                            hc.y2 = std::max(0.f, std::min(hc.y2, static_cast<float>(h - 1)));
                            hc.s_no = s_no;
                            hc.s_helmet = s_helmet;
                            // Reference dedup: same head from the two crops,
                            // IoU > 0.45 keeps the higher class score.
                            bool merged = false;
                            for (auto& e : heads) {
                                float ix1 = std::max(hc.x1, e.x1), iy1 = std::max(hc.y1, e.y1);
                                float ix2 = std::min(hc.x2, e.x2), iy2 = std::min(hc.y2, e.y2);
                                float iw = std::max(0.f, ix2 - ix1), ih = std::max(0.f, iy2 - iy1);
                                float inter = iw * ih;
                                float uni = (hc.x2 - hc.x1) * (hc.y2 - hc.y1) +
                                            (e.x2 - e.x1) * (e.y2 - e.y1) - inter;
                                if (uni > 0 && inter / uni > 0.45f) {
                                    if (std::max(hc.s_no, hc.s_helmet) >
                                        std::max(e.s_no, e.s_helmet))
                                        e = hc;
                                    merged = true;
                                    break;
                                }
                            }
                            if (!merged) heads.push_back(hc);
                        }
                    };
                    // ① production boxesCropPolicy: 114% of the person box
                    // (界面“裁剪外扩”可调，默认 1.14).
                    const float expand = rt->config.crop_expand > 0
                                             ? rt->config.crop_expand
                                             : 1.14f;
                    run_crop(static_cast<int>(p.x1 - pw * (expand - 1.0f) * 0.5f),
                             static_cast<int>(p.y1 - ph * (expand - 1.0f) * 0.5f),
                             static_cast<int>(pw * expand),
                             static_cast<int>(ph * expand));
                    // ② head/shoulder crop (heads sit above the person box top).
                    run_crop(static_cast<int>(p.x1 - pw * 0.18f),
                             static_cast<int>(p.y1 - ph * 0.08f),
                             static_cast<int>(pw * 1.36f),
                             static_cast<int>(ph * 0.85f));
                    // Head -> person ownership window (±20% width, -35%..+10%
                    // height); per person keep the best no-helmet and the best
                    // compliant head.
                    const HeadCand* best_no = nullptr;
                    const HeadCand* best_hel = nullptr;
                    for (auto& h : heads) {
                        float hcx = (h.x1 + h.x2) * 0.5f;
                        float hcy = (h.y1 + h.y2) * 0.5f;
                        if (hcx < p.x1 - 0.20f * pw || hcx > p.x2 + 0.20f * pw) continue;
                        if (hcy < p.y1 - 0.35f * ph || hcy > p.y2 + 0.10f * ph) continue;
                        if (h.s_no >= no_helmet_th && h.s_no > h.s_helmet) {
                            if (!best_no || h.s_no > best_no->s_no) best_no = &h;
                        }
                        if (h.s_helmet >= helmet_th && h.s_helmet >= h.s_no) {
                            if (!best_hel || h.s_helmet > best_hel->s_helmet)
                                best_hel = &h;
                        }
                    }
                    auto set_draw = [](Detection& d, const HeadCand& h) {
                        d.has_draw_box = true;
                        d.db_x1 = h.x1;
                        d.db_y1 = h.y1;
                        d.db_x2 = h.x2;
                        d.db_y2 = h.y2;
                    };
                    if (best_no) {
                        // Violation: alarm/track box = person box, draw = head.
                        Detection d = p;
                        d.score = best_no->s_no;
                        d.class_id = rt->spec->target_id;
                        d.target = true;
                        d.label = rt->display_label.empty() ? rt->spec->report_content
                                                            : rt->display_label;
                        set_draw(d, *best_no);
                        attrs.push_back(d);
                    } else if (best_hel) {
                        // Compliant: blue head box only, no alarm.
                        Detection hb = p;
                        hb.base_person = true;
                        hb.class_id = -1;
                        hb.label.clear();
                        set_draw(hb, *best_hel);
                        all.push_back(std::move(hb));
                    } else {
                        // Visual fallback only (never alarms): a 55% x 22%
                        // geometric head box at the top of the person.
                        HeadCand h;
                        float hw = std::max(6.f, 0.55f * pw);
                        float hh = std::max(8.f, 0.22f * ph);
                        h.x1 = p.x1 + (pw - hw) * 0.5f;
                        h.y1 = p.y1;
                        h.x2 = h.x1 + hw;
                        h.y2 = h.y1 + hh;
                        Detection hb = p;
                        hb.base_person = true;
                        hb.class_id = -1;
                        hb.label.clear();
                        set_draw(hb, h);
                        all.push_back(std::move(hb));
                    }
                    if (now_ms() - rt->last_log_ms >= 5000) {
                        rt->last_log_ms = now_ms();
                        log_info(cfg_.task_id + " helmet_v3 heads=" +
                                 std::to_string(heads.size()) + " no=" +
                                 (best_no ? std::to_string(best_no->s_no) : std::string("-")) +
                                 " helmet=" +
                                 (best_hel ? std::to_string(best_hel->s_helmet) : std::string("-")));
                    }
                }
                attrs = dedup_dets(std::move(attrs));
                if (!attrs.empty()) {
                    bool fired = update_alarm(*rt, attrs, frame, bmcv);
                    (void)fired;
                    for (auto& d : attrs) all.push_back(d);
                }
                continue;
            }
            if (rt->spec->type == ModelType::BoatLifeJacket) {
                if (!crop_enabled(rt->spec->name)) continue;
                if (rt->min_interval_ms > 0 &&
                    now_ms() - rt->last_run_ms < rt->min_interval_ms)
                    continue;
                rt->last_run_ms = now_ms();
                // test/aibox-model-web parity (iteration 98): the reference
                // `_run_boat` uses ONE rule set for every resolution:
                //   crop = 114% of the person box, alpha from the spec (1.0);
                //   scores = boat_class_scores(): a cell counts only when its
                //            centre is inside the real content (letterbox padding
                //            dropped) and its best class reaches the threshold;
                //   未穿 = 1 - scores[5] >= threshold   (class5 = 已穿概率).
                // The old code kept the class3/alpha=1.0 branch, the R/B swap
                // and the 0.15 "lifejacket class" rule from the previous
                // reference copy; on the 已穿救生衣 clips that produced false
                // "未穿戴救生衣" alarms.
                int nw = rt->spec->input_w > 0 ? rt->spec->input_w : 256;
                int nh = rt->spec->input_h > 0 ? rt->spec->input_h : 256;
                const float threshold = rt->config.attr_thresh > 0
                                            ? rt->config.attr_thresh
                                            : (rt->spec->attr_thresh > 0
                                                   ? rt->spec->attr_thresh
                                                   : 0.30f);
                const float expand = rt->config.crop_expand > 0
                                         ? rt->config.crop_expand
                                         : 1.14f;
                auto prop = [](float v) {
                    if (v >= 0.0f && v <= 1.0f) return v;
                    return 1.0f / (1.0f + std::exp(-v));
                };
                // Per-class maximum over valid cells (reference
                // `boat_class_scores`).
                auto class_scores = [&](const TensorData& t, float r, int tx, int ty,
                                        int cw, int ch, float out6[6]) {
                    for (int c = 0; c < 6; ++c) out6[c] = 0.0f;
                    if (t.shape.size() < 3) return;
                    int cols = static_cast<int>(t.shape[2]);
                    if (cols < 10) return;
                    const int grids[3] = {32, 16, 8};
                    const int strides[3] = {8, 16, 32};
                    size_t row_index = 0;
                    for (int s = 0; s < 3; ++s) {
                        for (int gy = 0; gy < grids[s]; ++gy) {
                            for (int gx = 0; gx < grids[s]; ++gx, ++row_index) {
                                if (row_index >= t.data.size() / cols) return;
                                const float* q = t.data.data() + row_index * cols;
                                float cxp = (prop(q[0]) * 2.0f - 0.5f + gx) * strides[s];
                                float cyp = (prop(q[1]) * 2.0f - 0.5f + gy) * strides[s];
                                float mx = (cxp - tx) / r;
                                float my = (cyp - ty) / r;
                                if (mx < 0.0f || my < 0.0f || mx > cw || my > ch) continue;
                                float cls[6];
                                float best = 0.0f;
                                for (int c = 0; c < 6; ++c) {
                                    cls[c] = prop(q[4 + c]);
                                    best = std::max(best, cls[c]);
                                }
                                if (threshold > 0.0f && best < threshold) continue;
                                for (int c = 0; c < 6; ++c)
                                    out6[c] = std::max(out6[c], cls[c]);
                            }
                        }
                    }
                };
                std::vector<Detection> attrs;
                std::vector<Detection> wear_boxes;
                for (auto& p : crop_persons) {
                    if (p.class_id != 0 || p.x2 <= p.x1 || p.y2 <= p.y1) continue;
                    float pw = p.x2 - p.x1, ph = p.y2 - p.y1;
                    if (pw < 8 || ph < 8) continue;
                    int cx = std::max(0, static_cast<int>(p.x1 - pw * (expand - 1.0f) * 0.5f));
                    int cy = std::max(0, static_cast<int>(p.y1 - ph * (expand - 1.0f) * 0.5f));
                    int cw = std::min(w - cx, static_cast<int>(pw * expand));
                    int ch = std::min(h - cy, static_cast<int>(ph * expand));
                    if (cw <= 8 || ch <= 8) continue;
                    float r = std::min(static_cast<float>(nw) / cw,
                                       static_cast<float>(nh) / ch);
                    int tw = static_cast<int>(std::round(cw * r));
                    int th = static_cast<int>(std::round(ch * r));
                    int tx = (nw - tw) / 2;
                    int ty = (nh - th) / 2;
                    sail::PaddingAtrr pad;
                    pad.set_stx(tx);
                    pad.set_sty(ty);
                    pad.set_w(tw);
                    pad.set_h(th);
                    pad.set_r(114);
                    pad.set_g(114);
                    pad.set_b(114);
                    sail::BMImage* crop = pooled_frame(
                        handle, frame.format(), DATA_TYPE_EXT_1N_BYTE, nw, nh);
                    sail::BMImage* pre = pooled_frame(
                        handle, FORMAT_RGB_PLANAR, DATA_TYPE_EXT_FLOAT32, nw, nh);
                    if (!crop || !pre) continue;
                    if (bmcv.vpp_crop_and_resize_padding(frame, *crop, cx, cy, cw, ch,
                                                         nw, nh, pad,
                                                         bmcv_resize_algorithm::BMCV_INTER_LINEAR) != 0)
                        continue;
                    bmcv.convert_to(*crop, *pre,
                                    std::make_tuple(
                                        std::make_pair(rt->spec->alpha, rt->spec->beta),
                                        std::make_pair(rt->spec->alpha, rt->spec->beta),
                                        std::make_pair(rt->spec->alpha, rt->spec->beta)));
                    InferOutput io = scheduler_.infer(*rt->spec, *pre, handle, bmcv);
                    if (io.tensors.empty()) continue;
                    float scores[6];
                    class_scores(io.tensors[0], r, tx, ty, cw, ch, scores);
                    float no_jacket = 1.0f - scores[5];
                    if (no_jacket < threshold) {
                        // 已穿: blue jacket box (production preview shows one).
                        float aspect = ph / std::max(1.0f, pw);
                        float tt = (aspect - 1.38f) / (2.24f - 1.38f);
                        tt = std::max(0.0f, std::min(1.0f, tt));
                        float x1r = 0.105f + (0.150f - 0.105f) * tt;
                        float x2r = 0.850f + (0.630f - 0.850f) * tt;
                        float y1r = 0.300f + (0.190f - 0.300f) * tt;
                        float y2r = 0.920f + (0.390f - 0.920f) * tt;
                        Detection jb;
                        jb.x1 = std::max(0.0f, std::min(static_cast<float>(w - 1), cx + cw * x1r));
                        jb.y1 = std::max(0.0f, std::min(static_cast<float>(h - 1), cy + ch * y1r));
                        jb.x2 = std::max(0.0f, std::min(static_cast<float>(w - 1), cx + cw * x2r));
                        jb.y2 = std::max(0.0f, std::min(static_cast<float>(h - 1), cy + ch * y2r));
                        jb.score = scores[5];
                        jb.base_person = true;
                        jb.class_id = -1;
                        wear_boxes.push_back(std::move(jb));
                        continue;
                    }
                    Detection d = p;
                    d.score = no_jacket;
                    d.class_id = rt->spec->target_id;
                    d.target = true;
                    d.label = rt->display_label.empty() ? rt->spec->report_content
                                                        : rt->display_label;
                    attrs.push_back(d);
                }
                attrs = dedup_dets(std::move(attrs));
                if (!attrs.empty()) {
                    bool fired = update_alarm(*rt, attrs, frame, bmcv);
                    (void)fired;
                    for (auto& d : attrs) all.push_back(d);
                }
                for (auto& d : wear_boxes) all.push_back(d);
                if (now_ms() - rt->last_log_ms >= 5000) {
                    rt->last_log_ms = now_ms();
                    log_info(cfg_.task_id + " boat_life_jacket threshold=" +
                             std::to_string(threshold) + " wear=" +
                             std::to_string(wear_boxes.size()) + " no=" +
                             std::to_string(attrs.size()));
                }
                continue;
            }

            if (rt->spec->type != ModelType::AttrClassifier) continue;
            if (!crop_enabled(rt->spec->name)) continue;
            // Per-algorithm cadence: skip this algorithm on rounds that are too
            // soon (production skips frames instead of queueing them).
            if (rt->min_interval_ms > 0 &&
                now_ms() - rt->last_run_ms < rt->min_interval_ms)
                continue;
            rt->last_run_ms = now_ms();
            int net_w = rt->spec->input_w > 0 ? rt->spec->input_w : 224;
            int net_h = rt->spec->input_h > 0 ? rt->spec->input_h : 224;
            std::vector<Detection> attrs;
            for (auto& p : crop_persons) {
                if (p.class_id != 0 || p.x2 <= p.x1 || p.y2 <= p.y1) continue;
                // No absolute minimum-crop gate: the reference only requires
                // cw/ch > 4 inside classify_person (and ch >= 16).  The old
                // 48x96 gate silently skipped 704x576 workers.
                int cx = std::max(0, static_cast<int>(p.x1));
                int cy = std::max(0, static_cast<int>(p.y1));
                int cw = std::min(w - cx, static_cast<int>(p.x2 - p.x1));
                auto classify = [&](float crop_ratio) -> float {
                    int ch = std::max(16, static_cast<int>((p.y2 - p.y1) * crop_ratio));
                    ch = std::min(h - cy, ch);
                    if (cw <= 4 || ch <= 4) return -1;
                    float r = std::min(static_cast<float>(net_w) / cw,
                                       static_cast<float>(net_h) / ch);
                    int tw = static_cast<int>(std::round(cw * r));
                    int th = static_cast<int>(std::round(ch * r));
                    int tx = (net_w - tw) / 2;
                    int ty = (net_h - th) / 2;
                    sail::PaddingAtrr pad;
                    pad.set_stx(tx);
                    pad.set_sty(ty);
                    pad.set_w(tw);
                    pad.set_h(th);
                    pad.set_r(114);
                    pad.set_g(114);
                    pad.set_b(114);
                    sail::BMImage* crop = pooled_frame(
                        handle, frame.format(), DATA_TYPE_EXT_1N_BYTE, net_w, net_h);
                    sail::BMImage* pre = pooled_frame(
                        handle, FORMAT_RGB_PLANAR, DATA_TYPE_EXT_FLOAT32, net_w, net_h);
                    if (!crop || !pre) return -1;
                    if (bmcv.vpp_crop_and_resize_padding(frame, *crop, cx, cy, cw, ch,
                                                         net_w, net_h, pad,
                                                         bmcv_resize_algorithm::BMCV_INTER_LINEAR) != 0)
                        return -1;
                    bmcv.convert_to(*crop, *pre,
                                    std::make_tuple(
                                        std::make_pair(rt->spec->alpha, rt->spec->beta),
                                        std::make_pair(rt->spec->alpha, rt->spec->beta),
                                        std::make_pair(rt->spec->alpha, rt->spec->beta)));
                    InferOutput out = scheduler_.infer(*rt->spec, *pre, handle, bmcv);
                    if (static_cast<int>(out.tensors.size()) <= rt->spec->attr_head) return -1;
                    auto& t = out.tensors[rt->spec->attr_head];
                    if (t.data.empty()) return -1;
                    int n = static_cast<int>(t.data.size());
                    float sum = 0;
                    for (int i = 0; i < n; ++i) sum += std::exp(t.data[i]);
                    int ac = std::min(rt->spec->attr_class, n - 1);
                    return std::exp(t.data[std::max(0, ac)]) / (sum + 1e-9f);
                };
                float need = rt->config.attr_thresh > 0 ? rt->config.attr_thresh : rt->spec->attr_thresh;
                // 2026-12-11 (iteration 101): the reference exposes the old
                // 4-class helmet threshold as `conf_thresh` (未佩戴阈值, 0.80).
                // Accept that key for this classifier only; vest keeps its own
                // helmet_3cls_no_vest_threshold -> attr_thresh.
                if (rt->spec->name == "helmet" && rt->config.attr_thresh <= 0 &&
                    rt->config.conf > 0.05f)
                    need = rt->config.conf;
                // test/aibox-model-web parity: the threshold comes straight
                // from the config (vest default 0.70, helmet default 0.80).
                // The old 0.95/0.99 floors overrode the user/task value and
                // made vest alarms impossible at the calibrated 0.7.
                const float crop_ratio =
                    effective_attr_crop_ratio(rt->spec->name, rt->config.crop_ratio);
                float prob = classify(crop_ratio);
                // Helmet: a second full-person crop recovers heads clipped by
                // the top-70% box, but only runs for uncertain cases.
                if (prob >= 0 && prob < need && rt->spec->name == "helmet") {
                    float alt = classify(1.0f);
                    if (alt > prob) prob = alt;
                }
                if (prob < need) continue;
                Detection d = p;
                d.score = prob;
                d.class_id = 0;
                d.target = true;
                d.label = rt->display_label.empty() ? rt->spec->report_content : rt->display_label;
                attrs.push_back(d);
            }
            attrs = dedup_dets(std::move(attrs));
            if (!attrs.empty() && now_ms() - rt->last_log_ms >= 5000) {
                rt->last_log_ms = now_ms();
                const auto& ad = attrs.front();
                log_info(cfg_.task_id + " model=" + rt->spec->name +
                         " detections=" + std::to_string(attrs.size()) +
                         " box=" + std::to_string(static_cast<int>(ad.x1)) + "," +
                         std::to_string(static_cast<int>(ad.y1)) + "," +
                         std::to_string(static_cast<int>(ad.x2)) + "," +
                         std::to_string(static_cast<int>(ad.y2)) +
                         " frame=" + std::to_string(frame.width()) + "x" +
                         std::to_string(frame.height()) +
                         " fw=" + std::to_string(frame_w_) + " fh=" +
                         std::to_string(frame_h_));
            }
            bool fired = update_alarm(*rt, attrs, frame, bmcv);
            for (auto& d : attrs) {
                all.push_back(d);
            }
        }
        // Behaviour model (smoking/calling/phone) runs on the full person crop.
        for (auto& rt : models_) {
            if (rt->spec->type != ModelType::YoloV5Crop) continue;
            if (!crop_enabled(rt->spec->name)) continue;
            // Per-algorithm cadence: skip this algorithm on rounds that are too
            // soon (production skips frames instead of queueing them).
            if (rt->min_interval_ms > 0 &&
                now_ms() - rt->last_run_ms < rt->min_interval_ms)
                continue;
            rt->last_run_ms = now_ms();
            int net_w = rt->spec->input_w > 0 ? rt->spec->input_w : 256;
            int net_h = rt->spec->input_h > 0 ? rt->spec->input_h : 256;
            std::vector<Detection> beh;
            std::vector<Detection> attr_boxes;
            // test/aibox-model-web parity (iteration 97): FIVE part classes,
            // each with its own threshold -- 0=Phone 1=Hand 2=Mouth 3=Call
            // 4=Smoke.  The old 3-class mapping reported class0 (Phone) as
            // "抽烟", which is why the smoking alarms were mostly wrong.
            float cls_th[5] = {rt->config.phone_thresh, rt->config.hand_thresh,
                               rt->config.mouth_thresh, rt->config.calling_thresh,
                               rt->config.smoking_thresh};
            bool en[5] = {rt->config.behavior_enable_playing ||
                              rt->config.behavior_enable_calling ||
                              rt->config.behavior_enable_smoking,
                          true, true,
                          rt->config.behavior_enable_calling,
                          rt->config.behavior_enable_smoking};
            const float cig_percent = rt->config.cigarette_size_percent > 0
                                          ? rt->config.cigarette_size_percent
                                          : 0.15f;
            const float frame_w_f = static_cast<float>(w);
            // Diagnostics: highest raw probability of each part class in this
            // round (Phone/Hand/Mouth/Call/Smoke), printed with the 5 s log.
            float dbg_max[5] = {0, 0, 0, 0, 0};
            float dbg_crop[4] = {0, 0, 0, 0};
            for (auto& p : crop_persons) {
                if (p.class_id != 0 || p.x2 <= p.x1 || p.y2 <= p.y1) continue;
                // No absolute minimum-crop gate: the reference only requires
                // cw/ch > 4 inside classify_person (and ch >= 16).  The old
                // 48x96 gate silently skipped 704x576 workers.
                int cx = std::max(0, static_cast<int>(p.x1));
                int cy = std::max(0, static_cast<int>(p.y1));
                int cw = std::min(w - cx, static_cast<int>(p.x2 - p.x1));
                // Production CropPolicy: full width + upper 50% of the person
                // box, no expand/shrink.  The old 1.10w x 0.60h crop with a 5%
                // grow shifted every part box and diluted the smoke scores.
                int ch = std::max(8, static_cast<int>((p.y2 - p.y1) * 0.5f));
                ch = std::min(h - cy, ch);
                if (cw < 16 || ch < 16) continue;
                float r = std::min(static_cast<float>(net_w) / cw,
                                   static_cast<float>(net_h) / ch);
                int tw = static_cast<int>(std::round(cw * r));
                int th = static_cast<int>(std::round(ch * r));
                int tx = (net_w - tw) / 2;
                int ty = (net_h - th) / 2;
                sail::PaddingAtrr pad;
                pad.set_stx(tx);
                pad.set_sty(ty);
                pad.set_w(tw);
                pad.set_h(th);
                pad.set_r(114);
                pad.set_g(114);
                pad.set_b(114);
                sail::BMImage* crop = pooled_frame(
                    handle, frame.format(), DATA_TYPE_EXT_1N_BYTE, net_w, net_h);
                sail::BMImage* pre = pooled_frame(
                    handle, FORMAT_RGB_PLANAR, DATA_TYPE_EXT_FLOAT32, net_w, net_h);
                if (!crop || !pre) continue;
                if (bmcv.vpp_crop_and_resize_padding(frame, *crop, cx, cy, cw, ch,
                                                     net_w, net_h, pad,
                                                     bmcv_resize_algorithm::BMCV_INTER_LINEAR) != 0)
                    continue;
                bmcv.convert_to(*crop, *pre,
                                std::make_tuple(
                                    std::make_pair(rt->spec->alpha, rt->spec->beta),
                                    std::make_pair(rt->spec->alpha, rt->spec->beta),
                                    std::make_pair(rt->spec->alpha, rt->spec->beta)));
                InferOutput out = scheduler_.infer(*rt->spec, *pre, handle, bmcv);
                auto ds = postprocess_behavior(out, *rt, cw, ch, r, tx, ty,
                                               cls_th, en);
                // Raw probabilities before the per-class thresholds, so the
                // log can be compared 1:1 with the reference implementation.
                if (now_ms() - rt->last_log_ms >= 5000 && !out.tensors.empty() &&
                    !out.tensors[0].data.empty()) {
                    auto& tt = out.tensors[0];
                    int cols = tt.shape.size() >= 3 ? static_cast<int>(tt.shape[2]) : 9;
                    if (cols >= 9) {
                        const size_t rows = tt.data.size() / cols;
                        for (size_t i = 0; i < rows; ++i) {
                            const float* q = tt.data.data() + i * cols;
                            for (int c = 0; c < 5; ++c) {
                                float v = q[4 + c];
                                if (v > dbg_max[c]) dbg_max[c] = v;
                            }
                        }
                        dbg_crop[0] = cx; dbg_crop[1] = cy;
                        dbg_crop[2] = cw; dbg_crop[3] = ch;
                    }
                }
                if (ds.empty()) continue;
                // Part coordinates are crop-local; add the crop origin.
                for (auto& d : ds) {
                    d.x1 += cx;
                    d.x2 += cx;
                    d.y1 += cy;
                    d.y2 += cy;
                }
                std::vector<Detection> by_class[5];
                for (auto& d : ds)
                    if (d.class_id >= 0 && d.class_id < 5)
                        by_class[d.class_id].push_back(d);
                // 烟头尺寸过滤: diagonal / frame width > cigarette_size_percent
                // is a false positive (production "烟头太大！过滤").
                std::vector<Detection> cigs;
                for (auto& d : by_class[4]) {
                    if (frame_w_f > 0 &&
                        std::hypot(d.x2 - d.x1, d.y2 - d.y1) / frame_w_f > cig_percent)
                        continue;
                    cigs.push_back(d);
                }
                const bool smoking = !cigs.empty();
                const bool calling = !by_class[3].empty();
                std::vector<Detection> rest_phones;
                for (auto& d : by_class[0]) {
                    bool overlaps_call = false;
                    for (auto& c : by_class[3])
                        if (det_iou(d, c) > 0.0f) { overlaps_call = true; break; }
                    if (!overlaps_call) rest_phones.push_back(d);
                }
                const bool playing = !rest_phones.empty();
                // 2026-12-17 (v1.4.76): honour the three per-behaviour enable
                // switches.  This crop loop used to mark every detected
                // behaviour as a target regardless of behavior_enable_*; task_08
                // had only smoking enabled yet still alarmed on a 玩手机 box and
                // reported the category as 抽烟 (KI-083).  Pick the highest
                // priority ENABLED behaviour.
                const bool en_smoking = rt->config.behavior_enable_smoking;
                const bool en_calling = rt->config.behavior_enable_calling;
                const bool en_playing = rt->config.behavior_enable_playing;
                const bool use_smoking = en_smoking && smoking;
                const bool use_calling = !use_smoking && en_calling && calling;
                const bool use_playing = !use_smoking && !use_calling && en_playing && playing;
                if (!use_smoking && !use_calling && !use_playing) continue;
                // One person box carries one behaviour: 抽烟 > 打电话 > 玩手机。
                Detection d = p;
                d.target = true;
                if (use_smoking) {
                    d.class_id = 4;
                    d.label = "抽烟";
                    d.score = 0.0f;
                    for (auto& c : cigs) d.score = std::max(d.score, c.score);
                    d.keep_sec_override = rt->config.smoking_keep_sec;
                } else if (use_calling) {
                    d.class_id = 3;
                    d.label = "打电话";
                    d.score = 0.0f;
                    for (auto& c : by_class[3]) d.score = std::max(d.score, c.score);
                    d.keep_sec_override = rt->config.calling_keep_sec;
                } else {
                    d.class_id = 0;
                    d.label = "玩手机";
                    d.score = 0.0f;
                    for (auto& c : rest_phones) d.score = std::max(d.score, c.score);
                    d.keep_sec_override = rt->config.playing_keep_sec;
                }
                beh.push_back(d);
                // ---- Part boxes (visual only, blue like production) ----
                auto best_of = [](std::vector<Detection>& v) -> Detection* {
                    Detection* best = nullptr;
                    for (auto& e : v)
                        if (!best || e.score > best->score) best = &e;
                    return best;
                };
                Detection* best_hand = best_of(by_class[1]);
                Detection* best_cig = best_of(cigs);
                Detection* best_phone = best_of(by_class[0]);
                Detection* best_call = best_of(by_class[3]);
                std::string cig_label;
                if (best_cig) {
                    cig_label = "烟头";
                    for (auto& m : by_class[2])
                        if (det_iou(*best_cig, m) > 0.0f) { cig_label = "嘴叼烟"; break; }
                    if (cig_label == "烟头")
                        for (auto& hh : by_class[1])
                            if (det_iou(*best_cig, hh) > 0.0f) { cig_label = "手拿烟"; break; }
                }
                auto add_attr = [&](const Detection& src, const std::string& text) {
                    Detection ab = src;
                    ab.base_person = true;
                    ab.target = false;
                    ab.pending = false;
                    ab.confirmed = false;
                    ab.class_id = -1;
                    ab.has_draw_box = false;
                    ab.label = text;
                    attr_boxes.push_back(std::move(ab));
                };
                if (use_smoking && !cig_label.empty()) {
                    if (best_hand) {
                        add_attr(*best_hand, cig_label);
                        if (best_cig && det_iou(*best_hand, *best_cig) <= 0.6f)
                            add_attr(*best_cig, "");
                    } else if (best_cig) {
                        add_attr(*best_cig, cig_label);
                    }
                }
                if (use_playing && best_phone) add_attr(*best_phone, "手机");
                if (use_calling && best_call) add_attr(*best_call, "拨打");
            }
            beh = dedup_dets(std::move(beh));
            // Smoking/calling is a per-person event. The behaviour classifier
            // also fires on background workers whose crop happens to contain a
            // hand near the face. Keep the most plausible foreground target
            // (score weighted by crop area) instead of alarming every head.
            if (beh.size() > 1) {
                size_t best_i = 0;
                float best_w = -1.0f;
                for (size_t i = 0; i < beh.size(); ++i) {
                    float area = std::max(1.0f, (beh[i].x2 - beh[i].x1) *
                                                     (beh[i].y2 - beh[i].y1));
                    float w = beh[i].score * std::sqrt(area);
                    if (w > best_w) { best_w = w; best_i = i; }
                }
                Detection keep = beh[best_i];
                beh.clear();
                beh.push_back(keep);
            }
            if (!beh.empty() && now_ms() - rt->last_log_ms >= 5000) {
                rt->last_log_ms = now_ms();
                char buf[256];
                std::snprintf(buf, sizeof(buf),
                              " max[P/H/M/C/S]=%.3f/%.3f/%.3f/%.3f/%.3f crop=%d,%d,%d,%d",
                              dbg_max[0], dbg_max[1], dbg_max[2], dbg_max[3], dbg_max[4],
                              (int)dbg_crop[0], (int)dbg_crop[1], (int)dbg_crop[2],
                              (int)dbg_crop[3]);
                log_info(cfg_.task_id + " model=" + rt->spec->name +
                         " detections=" + std::to_string(beh.size()) +
                         " label=" + beh.front().label + " score=" +
                         std::to_string(beh.front().score) + " parts=" +
                         std::to_string(attr_boxes.size()) + buf +
                         [&] {
                             std::string s;
                             int n = 0;
                             for (auto& ab : attr_boxes) {
                                 if (n++ >= 3) break;
                                 s += " [" + ab.label + " " +
                                      std::to_string((int)ab.x1) + "," +
                                      std::to_string((int)ab.y1) + "," +
                                      std::to_string((int)ab.x2) + "," +
                                      std::to_string((int)ab.y2) + "]";
                             }
                             return s;
                         }());
            }
            bool fired = update_alarm(*rt, beh, frame, bmcv);
            (void)fired;
            for (auto& d : beh) all.push_back(d);
            // Reference `_dedup_attr_boxes`: same label + IoU>0.6 keeps only
            // the highest-score part box.  Without it a person can end up with
            // a cluster of overlapping "小蓝框" (the reported artifact).
            std::sort(attr_boxes.begin(), attr_boxes.end(),
                      [](const Detection& a, const Detection& b) {
                          return a.score > b.score;
                      });
            std::vector<Detection> kept_attr;
            for (auto& b : attr_boxes) {
                bool dup = false;
                for (auto& k : kept_attr) {
                    if (k.label != b.label) continue;
                    if (det_iou(k, b) > 0.6f) { dup = true; break; }
                }
                if (!dup) kept_attr.push_back(b);
            }
            for (auto& d : kept_attr) all.push_back(d);
        }
        const int64_t crop_done_ms = now_ms();
        size_t dets_ms_prof = 0, persons_ms_prof = 0;
        {
            std::vector<Detection> prev;
            int64_t prev_ms = 0;
            {
                std::lock_guard<std::mutex> lk(det_mutex_);
                prev = dets_;
                prev_ms = dets_ms_;
            }
            // Boxes belong to the frame that was actually inferred, not to
            // "now" when inference finished.  Using completion time made the
            // preview extrapolate from a timestamp newer than the box, so the
            // drawn box lagged the person (merge was worst under load).
            const int64_t tnow = frame_ts;
            float dt = std::max(0.05f, (tnow - prev_ms) / 1000.0f);
            for (auto& d : all) {
                float best = 0.15f;
                const Detection* match = nullptr;
                for (auto& p : prev) {
                    if (p.class_id != d.class_id || p.label != d.label) continue;
                    float ix1 = std::max(d.x1, p.x1), iy1 = std::max(d.y1, p.y1);
                    float ix2 = std::min(d.x2, p.x2), iy2 = std::min(d.y2, p.y2);
                    if (ix2 <= ix1 || iy2 <= iy1) continue;
                    float inter = (ix2 - ix1) * (iy2 - iy1);
                    float uni = (d.x2 - d.x1) * (d.y2 - d.y1) +
                                (p.x2 - p.x1) * (p.y2 - p.y1) - inter;
                    float iou = uni > 0 ? inter / uni : 0;
                    if (iou > best) { best = iou; match = &p; }
                }
                if (match) {
                    d.vx = (((d.x1 + d.x2) - (match->x1 + match->x2)) * 0.5f) / dt;
                    d.vy = (((d.y1 + d.y2) - (match->y1 + match->y2)) * 0.5f) / dt;
                }
            }
            // No cross-frame "active" rescue: a box/label is drawn only for
            // the detection snapshot that actually contains it.  Keeping the
            // last confirmed box for a TTL is exactly what left a ghost on the
            // ROI edge after the person had already walked away.
            // Final safety net: every algorithm's box must have its center
            // inside the task ROI.
            all = filter_roi_polys(roi_polygons_, all, w, h);
            dets_ms_prof = all.size();
            persons_ms_prof = persons.size();
            std::lock_guard<std::mutex> lk(det_mutex_);            dets_ = std::move(all);
            dets_persons_ = std::move(persons);
            dets_ms_ = tnow;
            dets_history_.push_back({tnow, dets_, dets_persons_});
            while (dets_history_.size() > 20) dets_history_.pop_front();
        }
        if (profiling()) {
            const int64_t t = now_ms();
            if (t - last_prof_ms_ >= 2000) {
                last_prof_ms_ = t;
                log_info(cfg_.task_id + " detect round ms=" +
                         std::to_string(t - prof_t0) + " models=" +
                         std::to_string(models_.size()) + " base=" +
                         std::to_string(persons_ms_prof) + " all=" +
                         std::to_string(dets_ms_prof) + " res=" +
                         std::to_string(w) + "x" + std::to_string(h) +
                         " base_ms=" + std::to_string(base_done_ms - prof_t0) +
                         " crop_ms=" + std::to_string(crop_done_ms - base_done_ms) +
                         " post_ms=" + std::to_string(now_ms() - crop_done_ms));
            }
        }
    }
    std::vector<Detection> postprocess_yolo(const InferOutput& out, ModelRuntime& rt,
                                            int w, int h, float ratio, int tx, int ty) {
        if (out.tensors.empty()) return {};
        auto& t = out.tensors[0];
        auto& shape = t.shape;
        if (shape.size() != 3 || t.data.empty()) return {};
        bool transposed = shape[1] < shape[2];
        int box_num = transposed ? shape[2] : shape[1];
        int nout = transposed ? shape[1] : shape[2];
        int nc = nout - 4;
        if (nc <= 0) return {};
        auto at = [&](int i, int c) -> float {
            return transposed ? t.data[static_cast<size_t>(c) * box_num + i]
                              : t.data[static_cast<size_t>(i) * nout + c];
        };
        std::vector<Detection> raw;
        for (int i = 0; i < box_num; ++i) {
            float x = at(i, 0), y = at(i, 1), bw = at(i, 2), bh = at(i, 3);
            for (int c = 0; c < nc; ++c) {
                float s = at(i, 4 + c);
                if (s < rt.config.conf) continue;
                Detection d;
                d.score = s;
                d.class_id = c;
                d.target = (c == rt.spec->target_id || c == rt.spec->target_id2);
                d.label = class_label(*rt.spec, c);
                d.x1 = (x - bw / 2 - tx) / ratio;
                d.y1 = (y - bh / 2 - ty) / ratio;
                d.x2 = (x + bw / 2 - tx) / ratio;
                d.y2 = (y + bh / 2 - ty) / ratio;
                clip_box(d, w, h);
                if (d.x2 > d.x1 && d.y2 > d.y1) raw.push_back(d);
            }
        }
        return nms(raw, rt.config.nms);
    }
    std::vector<Detection> postprocess_yolov5(const InferOutput& out, ModelRuntime& rt,
                                              int w, int h, float ratio, int tx, int ty) {
        if (out.tensors.empty()) return {};
        auto& t = out.tensors[0];
        auto& shape = t.shape;
        if (shape.size() != 3 || shape[2] < 5 || t.data.empty()) return {};
        int n = shape[1];
        int cols = shape[2];
        bool no_class = (cols == 5);
        // people/people_big carry a zeroed class head: the box score is the
        // objectness column (production threshold 0.8 applies to it directly).
        const bool obj_only = no_class || rt.spec->obj_only;
        int nc = obj_only ? 1 : cols - 5;
        auto sig = [](float v) { return 1.0f / (1.0f + std::exp(-v)); };
        std::vector<Detection> raw;
        if (rt.base_only && now_ms() - rt.last_log_ms >= 10000) {
            rt.last_log_ms = now_ms();
            float max_obj = 0.f;
            for (int i = 0; i < n; ++i)
                max_obj = std::max(max_obj, t.data[static_cast<size_t>(i) * cols + 4]);
            log_info(cfg_.task_id + " base raw max_obj=" + std::to_string(max_obj) +
                     " conf=" + std::to_string(rt.config.conf) +
                     " spec=" + rt.spec->name);
        }
        for (int i = 0; i < n; ++i) {
            const float* q = t.data.data() + static_cast<size_t>(i) * cols;
            float obj = q[4];
            if (obj < rt.config.conf) continue;
            float x1 = q[0], y1 = q[1], x2 = q[2], y2 = q[3];
            if (x2 < x1) std::swap(x1, x2);
            if (y2 < y1) std::swap(y1, y2);
            for (int c = 0; c < nc; ++c) {
                float s = obj_only ? obj : obj * sig(q[5 + c]);
                if (s < rt.config.conf) continue;
                Detection d;
                d.score = s;
                d.class_id = c;
                d.target = (c == rt.spec->target_id || c == rt.spec->target_id2);
                if (rt.spec->name == "smoking_call") {
                    d.target = (c == 0 && rt.config.behavior_enable_smoking) ||
                               (c == 1 && rt.config.behavior_enable_calling) ||
                               (c == 2 && rt.config.behavior_enable_playing);
                }
                d.label = class_label(*rt.spec, c);
                d.x1 = (x1 - tx) / ratio;
                d.y1 = (y1 - ty) / ratio;
                d.x2 = (x2 - tx) / ratio;
                d.y2 = (y2 - ty) / ratio;
                clip_box(d, w, h);
                if (d.x2 > d.x1 && d.y2 > d.y1) raw.push_back(d);
            }
        }
        return nms(raw, rt.config.nms);
    }
    // Behaviour model (production behavior.bmodel) is YOLOv10-style: 4 box
    // columns + FIVE part-class probabilities: 0=Phone 1=Hand 2=Mouth 3=Call
    // 4=Smoke.  The last five columns are already 0..1 probabilities (no
    // sigmoid), each class has its own threshold, and NMS is PER CLASS
    // (Hand/Mouth/Smoke overlap on purpose).  Parsing it as YOLOv5 with three
    // behaviours shifted every class and made a phone look like a cigarette.
    std::vector<Detection> postprocess_behavior(const InferOutput& out, ModelRuntime& rt,
                                                int w, int h, float ratio, int tx, int ty,
                                                const float (&thresholds)[5],
                                                const bool (&enabled)[5]) {
        if (out.tensors.empty()) return {};
        auto& t = out.tensors[0];
        auto& shape = t.shape;
        if (shape.size() != 3 || shape[2] < 9 || t.data.empty()) return {};
        int n = shape[1], cols = shape[2];
        int nc = std::min(5, cols - 4);
        auto prop = [](float v) {
            if (v >= 0.0f && v <= 1.0f) return v;
            return 1.0f / (1.0f + std::exp(-v));
        };
        std::vector<Detection> raw;
        for (int i = 0; i < n; ++i) {
            const float* q = t.data.data() + static_cast<size_t>(i) * cols;
            float x1 = q[0], y1 = q[1], x2 = q[2], y2 = q[3];
            if (x2 < x1) std::swap(x1, x2);
            if (y2 < y1) std::swap(y1, y2);
            for (int c = 0; c < nc; ++c) {
                if (!enabled[c]) continue;
                float s = prop(q[4 + c]);
                if (s < thresholds[c]) continue;
                Detection d;
                d.score = s;
                d.class_id = c;
                d.target = true;
                d.label = class_label(*rt.spec, c);
                d.x1 = (x1 - tx) / ratio;
                d.y1 = (y1 - ty) / ratio;
                d.x2 = (x2 - tx) / ratio;
                d.y2 = (y2 - ty) / ratio;
                clip_box(d, w, h);
                if (d.x2 > d.x1 && d.y2 > d.y1) raw.push_back(d);
            }
        }
        // Per-class NMS (production does one NMS per part class).
        std::vector<Detection> out_dets;
        for (int c = 0; c < nc; ++c) {
            std::vector<Detection> one;
            for (auto& d : raw)
                if (d.class_id == c) one.push_back(d);
            if (one.empty()) continue;
            auto kept = nms(one, rt.config.nms);
            out_dets.insert(out_dets.end(), kept.begin(), kept.end());
        }
        return out_dets;
    }
    // YOLOv8 anchor-free head: 4 box logits + N class logits, grid 32/16/8.
    std::vector<Detection> postprocess_yolov8(const InferOutput& out, ModelRuntime& rt,
                                               int w, int h, float ratio, int tx, int ty) {
        if (out.tensors.empty()) return {};
        auto& t = out.tensors[0];
        auto& shape = t.shape;
        if (shape.size() != 3 || shape[2] < 6 || t.data.empty()) return {};
        int n = shape[1], cols = shape[2];
        int nc = cols - 4;
        auto sig = [](float v) { return 1.0f / (1.0f + std::exp(-v)); };
        struct S { int gw, gh, stride; };
        S scales[3] = {{32, 32, 8}, {16, 16, 16}, {8, 8, 32}};
        std::vector<Detection> raw;
        int start = 0;
        for (int s = 0; s < 3; ++s) {
            int cells = scales[s].gw * scales[s].gh;
            for (int idx = 0; idx < cells; ++idx) {
                const float* q = t.data.data() + static_cast<size_t>(start + idx) * cols;
                float cx = (sig(q[0]) * 2.0f - 0.5f + (idx % scales[s].gw)) * scales[s].stride;
                float cy = (sig(q[1]) * 2.0f - 0.5f + (idx / scales[s].gw)) * scales[s].stride;
                float bw = std::pow(sig(q[2]) * 2.0f, 2.0f) * scales[s].stride;
                float bh = std::pow(sig(q[3]) * 2.0f, 2.0f) * scales[s].stride;
                float best = 0;
                int bc = 0;
                for (int c = 0; c < nc && c < 32; ++c) {
                    float v = sig(q[4 + c]);
                    if (v > best) { best = v; bc = c; }
                }
                if (best < rt.config.conf) continue;
                if (bc != rt.spec->target_id && bc != rt.spec->target_id2) continue;
                Detection d;
                d.score = best;
                d.class_id = bc;
                d.target = true;
                d.label = class_label(*rt.spec, bc);
                d.x1 = (cx - bw / 2 - tx) / ratio;
                d.y1 = (cy - bh / 2 - ty) / ratio;
                d.x2 = (cx + bw / 2 - tx) / ratio;
                d.y2 = (cy + bh / 2 - ty) / ratio;
                clip_box(d, w, h);
                if (d.x2 > d.x1 && d.y2 > d.y1) raw.push_back(d);
            }
            start += cells;
        }
        return nms(raw, rt.config.nms);
    }
    // YOLOv10 helmet V3 head: 4 box + 3 class columns, boxes are usually
    // expressed in a 4x input-grid; normalize when values exceed input size.
    std::vector<Detection> postprocess_yolov10(const InferOutput& out, ModelRuntime& rt,
                                                int w, int h, float ratio, int tx, int ty) {
        if (out.tensors.empty()) return {};
        auto& t = out.tensors[0];
        if (t.shape.size() != 3 || t.shape[2] < 7 || t.data.empty()) return {};
        int n = t.shape[1], cols = t.shape[2];
        auto sig = [](float v) { return 1.0f / (1.0f + std::exp(-v)); };
        std::vector<Detection> raw;
        for (int i = 0; i < n; ++i) {
            const float* q = t.data.data() + static_cast<size_t>(i) * cols;
            float x1 = q[0], y1 = q[1], x2 = q[2], y2 = q[3];
            if (x2 < x1) std::swap(x1, x2);
            if (y2 < y1) std::swap(y1, y2);
            // Keep the exported V10 box coordinates as-is; the model emits
            // coordinates in the source-image scale (not 256-grid units).
            float best = 0;
            int bc = 0;
            for (int c = 0; c < cols - 4 && c < 8; ++c) {
                float v = sig(q[4 + c]);
                if (v > best) { best = v; bc = c; }
            }
            if (best < rt.config.conf) continue;
            if (bc != rt.spec->target_id && bc != rt.spec->target_id2) continue;
            Detection d;
            d.score = best;
            d.class_id = bc;
            d.target = true;
            d.label = class_label(*rt.spec, bc);
            d.x1 = (x1 - tx) / ratio;
            d.y1 = (y1 - ty) / ratio;
            d.x2 = (x2 - tx) / ratio;
            d.y2 = (y2 - ty) / ratio;
            clip_box(d, w, h);
            if (d.x2 > d.x1 && d.y2 > d.y1) raw.push_back(d);
        }
        return nms(raw, rt.config.nms);
    }
    // Crowd/head heatmap: output0 is 96x160x2 class logits, output1 is offsets.
    std::vector<Detection> postprocess_crowd(const InferOutput& out, ModelRuntime& rt,
                                              int w, int h, float ratio, int tx, int ty) {
        if (out.tensors.size() < 1 || out.tensors[0].shape.size() != 3) return {};
        auto& t0 = out.tensors[0];
        int n = t0.shape[1], cols = t0.shape[2];
        if (cols < 2 || n < 16) return {};
        int gw = 160, gh = (n + gw - 1) / gw;
        auto sig = [](float v) { return 1.0f / (1.0f + std::exp(-v)); };
        std::vector<Detection> raw;
        for (int i = 0; i < n; ++i) {
            const float* q = t0.data.data() + static_cast<size_t>(i) * cols;
            float s = sig(q[1] - q[0]);
            if (s < rt.config.conf) continue;
            int px = i % gw, py = i / gw;
            float ox = 0.5f, oy = 0.5f;
            if (out.tensors.size() > 1 && out.tensors[1].data.size() >= static_cast<size_t>(i * 2 + 2)) {
                ox += out.tensors[1].data[i * 2];
                oy += out.tensors[1].data[i * 2 + 1];
            }
            float cx = (px + ox) * (static_cast<float>(rt.spec->input_w) / gw);
            float cy = (py + oy) * (static_cast<float>(rt.spec->input_h) / gh);
            Detection d;
            d.score = s;
            d.class_id = 1;
            d.target = true;
            d.label = class_label(*rt.spec, 1);
            d.x1 = (cx - 8 - tx) / ratio;
            d.y1 = (cy - 8 - ty) / ratio;
            d.x2 = (cx + 8 - tx) / ratio;
            d.y2 = (cy + 8 - ty) / ratio;
            clip_box(d, w, h);
            if (d.x2 > d.x1 && d.y2 > d.y1) raw.push_back(d);
        }
        return nms(raw, 0.2f);
    }
    std::vector<Detection> postprocess_damo(const InferOutput& out, ModelRuntime& rt,
                                            int w, int h, float ratio, int tx, int ty) {
        const TensorData* scores = nullptr;
        const TensorData* boxes = nullptr;
        for (auto& t : out.tensors) {
            if (t.shape.size() == 3 && t.shape[2] == 4) boxes = &t;
            else if (t.shape.size() == 3) scores = &t;
        }
        if (!scores || !boxes || boxes->data.empty() || scores->data.empty()) return {};
        int n = scores->shape[1];
        int nc = scores->shape[2];
        if (n <= 0 || nc <= 0) return {};
        std::vector<Detection> raw;
        for (int i = 0; i < n; ++i) {
            float bx1 = boxes->data[i * 4 + 0];
            float by1 = boxes->data[i * 4 + 1];
            float bx2 = boxes->data[i * 4 + 2];
            float by2 = boxes->data[i * 4 + 3];
            for (int c = 0; c < nc; ++c) {
                float s = scores->data[static_cast<size_t>(i) * nc + c];
                if (s < rt.config.conf) continue;
                Detection d;
                d.score = s;
                d.class_id = c;
                d.target = (c == rt.spec->target_id || c == rt.spec->target_id2);
                d.label = class_label(*rt.spec, c);
                d.x1 = (bx1 - tx) / ratio;
                d.y1 = (by1 - ty) / ratio;
                d.x2 = (bx2 - tx) / ratio;
                d.y2 = (by2 - ty) / ratio;
                clip_box(d, w, h);
                if (d.x2 > d.x1 && d.y2 > d.y1) raw.push_back(d);
            }
        }
        return nms(raw, rt.config.nms);
    }
    static std::string class_label(const ModelSpec& spec, int c) {
        if (c >= 0 && c < static_cast<int>(spec.class_names.size()))
            return spec.class_names[c];
        return spec.name;
    }
    static void clip_box(Detection& d, int w, int h) {
        d.x1 = std::max(0.0f, std::min(d.x1, static_cast<float>(w - 1)));
        d.y1 = std::max(0.0f, std::min(d.y1, static_cast<float>(h - 1)));
        d.x2 = std::max(0.0f, std::min(d.x2, static_cast<float>(w - 1)));
        d.y2 = std::max(0.0f, std::min(d.y2, static_cast<float>(h - 1)));
    }
    std::vector<Detection> nms(std::vector<Detection>& raw, float nms_thresh) {
        std::sort(raw.begin(), raw.end(), [](const Detection& a, const Detection& b) {
            return a.score > b.score;
        });
        std::vector<Detection> keep;
        std::vector<bool> removed(raw.size(), false);
        for (size_t i = 0; i < raw.size(); ++i) {
            if (removed[i]) continue;
            keep.push_back(raw[i]);
            for (size_t j = i + 1; j < raw.size(); ++j) {
                if (removed[j] || raw[i].class_id != raw[j].class_id) continue;
                float xx1 = std::max(raw[i].x1, raw[j].x1);
                float yy1 = std::max(raw[i].y1, raw[j].y1);
                float xx2 = std::min(raw[i].x2, raw[j].x2);
                float yy2 = std::min(raw[i].y2, raw[j].y2);
                float inter = std::max(0.0f, xx2 - xx1) * std::max(0.0f, yy2 - yy1);
                float a1 = (raw[i].x2 - raw[i].x1) * (raw[i].y2 - raw[i].y1);
                float a2 = (raw[j].x2 - raw[j].x1) * (raw[j].y2 - raw[j].y1);
                float iou = inter / (a1 + a2 - inter + 1e-6f);
                if (iou > nms_thresh) removed[j] = true;
            }
        }
        return keep;
    }
    static bool point_in_poly(const std::vector<std::pair<float, float>>& poly,
                              float x, float y) {
        bool inside = false;
        for (size_t i = 0, j = poly.size() - 1; i < poly.size(); j = i++) {
            float xi = poly[i].first, yi = poly[i].second;
            float xj = poly[j].first, yj = poly[j].second;
            bool intersect = ((yi > y) != (yj > y)) &&
                             (x < (xj - xi) * (y - yi) / (yj - yi + 1e-9f) + xi);
            if (intersect) inside = !inside;
        }
        return inside;
    }
    std::vector<Detection> filter_roi_polys(
        const std::vector<std::vector<std::pair<float, float>>>& polys,
        const std::vector<Detection>& dets, int w, int h) {
        if (polys.empty()) return dets;
        std::vector<Detection> out;
        for (auto& d : dets) {
            float cx = (d.x1 + d.x2) * 0.5f / std::max(1, w);
            float cy = (d.y1 + d.y2) * 0.5f / std::max(1, h);
            for (auto& poly : polys) {
                if (point_in_poly(poly, cx, cy)) {
                    out.push_back(d);
                    break;
                }
            }
        }
        return out;
    }
    std::vector<Detection> filter_roi(const std::vector<Detection>& dets, ModelRuntime& rt,
                                      int w, int h) {
        // Production's SystemAlarmFilter checks the box center against the
        // task regions (isBoxCenterInRegions / BoxInRoiRegion).  Crop
        // algorithms (V3/vest/boat/behavior) used to skip this check and only
        // the base person detector was filtered, so targets outside the green
        // ROI still got boxes/labels/alarms.
        const auto& polys = !rt.config.polygons.empty() ? rt.config.polygons
                                                        : roi_polygons_;
        return filter_roi_polys(polys, dets, w, h);
    }
    std::vector<Detection> dedup_dets(std::vector<Detection> in, float thr = 0.5f) {
        std::sort(in.begin(), in.end(),
                  [](const Detection& a, const Detection& b) { return a.score > b.score; });
        std::vector<Detection> out;
        for (auto& d : in) {
            bool keep = true;
            for (auto& k : out) {
                if (k.class_id != d.class_id || k.label != d.label) continue;
                float ix1 = std::max(d.x1, k.x1), iy1 = std::max(d.y1, k.y1);
                float ix2 = std::min(d.x2, k.x2), iy2 = std::min(d.y2, k.y2);
                if (ix2 <= ix1 || iy2 <= iy1) continue;
                float inter = (ix2 - ix1) * (iy2 - iy1);
                float uni = (d.x2 - d.x1) * (d.y2 - d.y1) +
                            (k.x2 - k.x1) * (k.y2 - k.y1) - inter;
                if (uni > 0 && inter / uni > thr) { keep = false; break; }
            }
            if (keep) out.push_back(d);
        }
        return out;
    }    cv::Mat to_mat(sail::BMImage& frame, sail::Bmcv& bmcv) {
        sail::BMImage bgr = bmcv.convert_format(frame, FORMAT_BGR_PLANAR);
        cv::Mat mat;
        sail::Bmcv::bm_image_to_mat(bgr, mat);
        return mat.clone();
    }
    void draw_roi_cv(cv::Mat& canvas) {
        std::vector<std::vector<std::pair<float, float>>> rois;
        {
            std::lock_guard<std::mutex> lk(roi_mu_);
            rois = roi_polygons_;
        }
        if (rois.empty() || canvas.empty()) return;
        std::vector<std::vector<cv::Point>> polys;
        for (auto& roi : rois) {
            std::vector<cv::Point> pts;
            for (auto& p : roi) {
                int x = static_cast<int>(std::lround(
                    std::max(0.0f, std::min(1.0f, p.first)) * (canvas.cols - 1)));
                int y = static_cast<int>(std::lround(
                    std::max(0.0f, std::min(1.0f, p.second)) * (canvas.rows - 1)));
                pts.emplace_back(x, y);
            }
            if (pts.size() >= 3) polys.push_back(std::move(pts));
        }
        if (polys.empty()) return;
        int thickness = std::max(2, std::min(6, canvas.cols / 320));
        cv::polylines(canvas, polys, true, cv::Scalar(0, 255, 0), thickness,
                      cv::LINE_AA);
    }
    void draw_roi_bm(sail::Bmcv& bmcv, sail::BMImage& img, int w, int h) {
        std::vector<std::vector<std::pair<float, float>>> rois;
        {
            std::lock_guard<std::mutex> lk(roi_mu_);
            rois = roi_polygons_;
        }
        if (rois.empty() || w <= 1 || h <= 1) return;
        std::vector<std::vector<std::pair<int, int>>> polys;
        for (auto& roi : rois) {
            std::vector<std::pair<int, int>> pts;
            for (auto& p : roi) {
                int x = static_cast<int>(std::lround(
                    std::max(0.0f, std::min(1.0f, p.first)) * (w - 1)));
                int y = static_cast<int>(std::lround(
                    std::max(0.0f, std::min(1.0f, p.second)) * (h - 1)));
                pts.emplace_back(x, y);
            }
            if (pts.size() >= 3) polys.push_back(std::move(pts));
        }
        if (polys.empty()) return;
        int thickness = std::max(2, std::min(6, w / 320));
        try {
            bmcv.polylines(img, polys, true, std::make_tuple(0, 255, 0),
                           thickness);
        } catch (const std::exception& e) {
            log_warn(cfg_.task_id + " roi draw: " + e.what());
        }
    }
    std::vector<unsigned char> render_jpeg(sail::BMImage& frame, sail::Bmcv& bmcv, int out_w,
                                           int out_h, const std::vector<Detection>& dets,
                                           const std::string& alarm_out = "") {
        cv::Mat mat = to_mat(frame, bmcv);
        if (mat.empty()) return {};
        std::lock_guard<std::mutex> font_lock(font_mutex());
        cv::Mat canvas;
        if (mat.cols != out_w || mat.rows != out_h) {
            cv::resize(mat, canvas, cv::Size(out_w, out_h));
        } else {
            canvas = mat;
        }
        draw_roi_cv(canvas);
        // Scale from the frame we were actually handed, not from frame_w_:
        // the preview thread passes the already-scaled preview image, and
        // scaling again by out_w/frame_w_ shrank 4K labels/boxes to the
        // top-left quarter of the picture.
        float sx = static_cast<float>(out_w) / std::max(1, frame.width());
        float sy = static_cast<float>(out_h) / std::max(1, frame.height());
        std::vector<std::pair<std::string, cv::Point>> label_draws;
        std::vector<std::pair<cv::Mat, cv::Point>> plate_draws;
        std::vector<cv::Rect> label_rects;
        // Blue plate + white text for pending targets and behaviour part
        // labels (reference draws those with a blue background, confirmed
        // targets with a red one).
        auto draw_blue_plate = [&](const std::string& text, int plx, int ply,
                                   int box_bottom) {
            if (text.empty()) return;
            int pbase = 0;
            cv::Size pts(0, 0);
            if (font_ok_ && ft2_) {
                try {
                    pts = ft2_->getTextSize(text, 28, 1, &pbase);
                } catch (...) {
                    font_ok_ = false;
                }
            }
            if (!font_ok_ || pts.width <= 0) {
                pts = cv::getTextSize(text, cv::FONT_HERSHEY_SIMPLEX, 0.55, 1,
                                      &pbase);
            }
            int plw = pts.width + 12;
            int plh = pts.height + 8;
            if (ply < 0) ply = box_bottom + 2;
            if (plx + plw > canvas.cols) plx = std::max(0, canvas.cols - plw);
            if (ply + plh > canvas.rows) ply = std::max(0, canvas.rows - plh);
            for (int guard = 0; guard < 12; ++guard) {
                cv::Rect lr(plx, ply, plw, plh);
                bool hit = false;
                for (auto& r : label_rects)
                    if ((lr & r).area() > 0) { hit = true; break; }
                if (!hit) break;
                ply -= plh;
                if (ply < 0) { ply = box_bottom + 2; break; }
            }
            label_rects.emplace_back(plx, ply, plw, plh);
            cv::rectangle(canvas, cv::Rect(plx, ply, plw, plh),
                          cv::Scalar(255, 0, 0), cv::FILLED);
            label_draws.emplace_back(text, cv::Point(plx + 6, ply + 4));
        };
        for (auto& d : dets) {
            // Production draws the base person/head detection box in blue even
            // when no algorithm fires; attribute results then attach a label
            // to that same box (blue while the countdown runs, red once the
            // alarm is confirmed).
            if (!d.target && !d.pending && !d.confirmed && !d.base_person) continue;
            if (d.base_person) {
                bool covered = false;
                for (auto& o : dets) {
                    if (o.base_person) continue;
                    if (!o.pending && !o.confirmed && !o.target) continue;
                    if (det_draw_iou(d, o) > 0.4f) { covered = true; break; }
                }
                if (covered) continue;
                float bdx1, bdy1, bdx2, bdy2;
                det_draw_bounds(d, bdx1, bdy1, bdx2, bdy2);
                // Reference widths: plain person base 1px, V3 head base and
                // behaviour part boxes 2px.
                const int thick = (d.has_draw_box || !d.label.empty()) ? 2 : 1;
                cv::rectangle(canvas,
                              cv::Rect(static_cast<int>(bdx1 * sx), static_cast<int>(bdy1 * sy),
                                       static_cast<int>((bdx2 - bdx1) * sx),
                                       static_cast<int>((bdy2 - bdy1) * sy)),
                              cv::Scalar(255, 0, 0), thick);
                if (!d.label.empty())
                    draw_blue_plate(d.label, static_cast<int>(bdx1 * sx),
                                    static_cast<int>(bdy1 * sy) - 26,
                                    static_cast<int>(bdy2 * sy));
                continue;
            }
            // Blue while pending (alarm target present, elapsed time running),
            // red once confirmed.
            cv::Scalar color = (d.pending || !d.confirmed) ? cv::Scalar(255, 0, 0)
                                                           : cv::Scalar(0, 0, 255);
            // A V3 target is a HEAD-level algorithm: reference keeps the person
            // box blue and only the head box turns red when confirmed.
            if (d.has_draw_box) {
                cv::rectangle(canvas,
                              cv::Rect(static_cast<int>(d.x1 * sx), static_cast<int>(d.y1 * sy),
                                       static_cast<int>((d.x2 - d.x1) * sx),
                                       static_cast<int>((d.y2 - d.y1) * sy)),
                              cv::Scalar(255, 0, 0), 2);
                cv::rectangle(canvas,
                              cv::Rect(static_cast<int>(d.db_x1 * sx), static_cast<int>(d.db_y1 * sy),
                                       static_cast<int>((d.db_x2 - d.db_x1) * sx),
                                       static_cast<int>((d.db_y2 - d.db_y1) * sy)),
                              color, 3);
            } else {
                cv::rectangle(canvas,
                              cv::Rect(static_cast<int>(d.x1 * sx), static_cast<int>(d.y1 * sy),
                                       static_cast<int>((d.x2 - d.x1) * sx),
                                       static_cast<int>((d.y2 - d.y1) * sy)),
                              color, 2);
            }
            float ddx1, ddy1, ddx2, ddy2;
            det_draw_bounds(d, ddx1, ddy1, ddx2, ddy2);
            if (d.pending || !d.confirmed) {
                std::string text = d.label;
                if (d.pending && d.countdown_s > 0)
                    text += " " + std::to_string(d.countdown_s) + "s";
                draw_blue_plate(text, static_cast<int>(ddx1 * sx),
                                static_cast<int>(ddy1 * sy) - 26,
                                static_cast<int>(ddy2 * sy));
                continue;
            }
            // Keep the label visible for confirmed targets even when the
            // upload interval suppresses a new alarm; hiding it made preview
            // show bare red boxes.
            // Draw labels on-device. Relying on the optional Pillow worker
            // made alarm images show a red box with no label whenever the
            // worker was unavailable.
            // Preview/alarm labels never show a confidence score.
            std::string label = d.label;
            int bx = static_cast<int>(ddx1 * sx);
            int by = static_cast<int>(ddy1 * sy);
            int bw = static_cast<int>((ddx2 - ddx1) * sx);
            int bh = static_cast<int>((ddy2 - ddy1) * sy);
            auto plate_it = label_plates_.find(d.label);
            if (plate_it != label_plates_.end()) {
                cv::Mat cls = plate_it->second;
                int bw = cls.cols;
                int bh = cls.rows;
                cv::Mat badge = cls;
                int lx = bx;
                // Production-style vertical stack: first label bottom touches
                // the red box top, subsequent labels stack directly above it.
                int ly = by - bh;
                for (int guard = 0; guard < 12; ++guard) {
                    cv::Rect lr(lx, ly, bw, bh);
                    bool hit = false;
                    for (auto& r : label_rects)
                        if ((lr & r).area() > 0) { hit = true; break; }
                    if (!hit) break;
                    ly -= bh;
                }
                if (ly < 0) ly = by + bh + 2;
                if (lx + bw > canvas.cols) lx = std::max(0, canvas.cols - bw);
                if (ly + bh > canvas.rows) ly = std::max(0, canvas.rows - bh);
                label_rects.emplace_back(lx, ly, bw, bh);
                plate_draws.emplace_back(badge, cv::Point(lx, ly));
                continue;
            }
            int label_h = 26, label_w = 0, baseline = 0;
            if (font_ok_ && ft2_) {
                try {
                    auto ts = ft2_->getTextSize(label, 30, 1, &baseline);
                    label_w = ts.width + 12;
                    label_h = ts.height + 8;
                } catch (...) {
                    font_ok_ = false;
                }
            }
            if (!font_ok_) {
                auto ts = cv::getTextSize(label, cv::FONT_HERSHEY_SIMPLEX, 0.55, 1,
                                          &baseline);
                label_w = ts.width + 10;
                label_h = ts.height + 8;
            }
            int lx = bx;
            int ly = by - label_h;
            for (int guard = 0; guard < 12; ++guard) {
                cv::Rect lr(lx, ly, label_w, label_h);
                bool hit = false;
                for (auto& r : label_rects)
                    if ((lr & r).area() > 0) { hit = true; break; }
                if (!hit) break;
                ly -= label_h;
            }
            if (ly < 0) ly = by + bh + 2;
            if (ly + label_h > canvas.rows) ly = std::max(0, canvas.rows - label_h);
            if (lx + label_w > canvas.cols) lx = std::max(0, canvas.cols - label_w);
            label_rects.emplace_back(lx, ly, label_w, label_h);
            cv::rectangle(canvas, cv::Rect(lx, ly, label_w, label_h),
                          cv::Scalar(0, 0, 255), cv::FILLED);
            if (font_ok_ && ft2_) {
                try {
                    label_draws.emplace_back(label, cv::Point(lx + 6, ly + 4));
                } catch (const std::exception& e) {
                    log_warn(cfg_.task_id + " label getTextSize: " + e.what());
                }
            }
            if (!font_ok_) {
                label_draws.emplace_back(label, cv::Point(lx + 5, ly + 6));
            }
            // Temporary visual probe: if this is visible but the FreeType text
            // above is not, the issue is in the FreeType label path.
            // label_draws.emplace_back("TEST", cv::Point(lx + 4, ly + 20));
        }
        // Draw all label text after all boxes/plates so a later detection's
        // plate cannot cover an earlier label's white text.  The plate itself
        // was already filled above; here we only stamp the glyphs.
        for (auto& pd : plate_draws) {
            pd.first.copyTo(canvas(cv::Rect(pd.second.x, pd.second.y,
                                            pd.first.cols, pd.first.rows)));
        }
        if (!plate_draws.empty()) {
            log_info(cfg_.task_id + " plate_draws=" + std::to_string(plate_draws.size()));
        }
        for (auto& ld : label_draws) {
            if (font_ok_ && ft2_) {
                try {
                    // FreeType2 putText uses the TOP-LEFT corner as its origin.
                    ft2_->putText(canvas, ld.first, ld.second, 28,
                                  cv::Scalar(255, 255, 255), 1, cv::LINE_AA, false);
                } catch (const std::exception& e) {
                    log_warn(cfg_.task_id + " label badge: " + e.what());
                }
            } else {
                cv::putText(canvas, ld.first,
                            cv::Point(ld.second.x, ld.second.y + 22),
                            cv::FONT_HERSHEY_SIMPLEX, 0.55,
                            cv::Scalar(255, 255, 255), 1);
            }
        }
        std::vector<unsigned char> buf;
        {
            std::lock_guard<std::mutex> lk(jpeg_hw_mutex());
            sail::BMImage canvas_bm = sail::Bmcv::mat_to_bm_image(canvas);
            std::string ext = ".jpg";
            bmcv.imencode(ext, canvas_bm, buf);
        }
        {
            // Live previews skip the Pillow HTTP worker (it costs hundreds of
            // ms per frame and blocks the 10fps path). Alarm evidence still
            // gets the full label overlay via alarm_out.
            bool want_label = false;  // CV/FreeType already drew the labels
            if (!want_label) return buf;
            last_label_ms_ = now_ms();
            const char* url_env = std::getenv("AIDETECT_LABEL_URL");
            std::string url = url_env ? url_env : "10.10.206.68:9070";
            size_t colon = url.rfind(':');
            if (colon != std::string::npos) {
                std::string host = url.substr(0, colon);
                std::string port = url.substr(colon + 1);
                Json req;
                req["image"] = base64_encode(buf.data(), buf.size());
                req["out"] = alarm_out;
                req["boxes"] = Json::array();
                for (auto& d : dets) {
                    req["boxes"].push_back({{"x1", d.x1 * sx},
                                            {"y1", d.y1 * sy},
                                            {"label", d.label}});
                }
                auto reply = http_post_raw(host, port, "/draw", req.dump(), 2000);
                log_warn(cfg_.task_id + " label reply=" + std::to_string(reply.size()));
                if (reply.size() > 1024 &&
                    static_cast<unsigned char>(reply[0]) == 0xff &&
                    static_cast<unsigned char>(reply[1]) == 0xd8) {
                    buf.assign(reply.begin(), reply.end());
                }
            }
        }
        if (alarm_render_) {
            std::ofstream df("/tmp/render_final.jpg", std::ios::binary);
            df.write(reinterpret_cast<const char*>(buf.data()), buf.size());
        }
        return buf;    }
    // 2026-12-18 (v1.4.80): shared TTL aging for alarm targets.  Confirmed
    // targets are forgotten after 2 s without hits; pending targets survive
    // max(3 s, keep + grace + 1 s).  Must run before matching (and on frames
    // without detections), otherwise a stale target matches a re-appearing
    // person and fires without satisfying 持续确认.
    static void prune_alarm_targets(ModelRuntime& rt, int64_t now) {
        const int64_t base_keep_ms = static_cast<int64_t>(
            (rt.config.keep_sec > 0 ? rt.config.keep_sec : 3.0f) * 1000.0f);
        const int64_t grace_ms = std::max<int64_t>(2500, base_keep_ms);
        const int64_t plain_ttl_ms =
            std::max<int64_t>(3000, base_keep_ms + grace_ms + 1000);
        bool any_confirmed = false;
        for (size_t i = 0; i < rt.targets.size();) {
            const int64_t ttl = rt.targets[i].confirmed ? 2000 : plain_ttl_ms;
            if (now - rt.targets[i].last_seen_ms > ttl) {
                rt.targets.erase(rt.targets.begin() + static_cast<long>(i));
                continue;
            }
            if (rt.targets[i].confirmed) any_confirmed = true;
            ++i;
        }
        rt.confirmed = any_confirmed;
    }
    bool update_alarm(ModelRuntime& rt, std::vector<Detection>& dets,
                      sail::BMImage& frame, sail::Bmcv& bmcv) {
        // Filter before alarm state/count/labels so a target outside the ROI
        // neither alarms nor remains in the preview vector.
        dets = filter_roi(dets, rt, frame.width(), frame.height());
        prune_alarm_targets(rt, now_ms());
        if (dets.empty()) return false;
        int count = 0;
        for (auto& d : dets)
            if (d.target || d.class_id == rt.spec->target_id) ++count;
        int exceed = rt.config.exceed > 0 ? rt.config.exceed : rt.spec->default_exceed;
        bool enough = count >= std::max(1, exceed);
        int64_t now = now_ms();
        std::vector<char> used(rt.targets.size(), 0);
        bool any_confirmed = false;
        auto iou_of = [](const cv::Rect2f& a, const cv::Rect2f& b) {
            float x1 = std::max(a.x, b.x), y1 = std::max(a.y, b.y);
            float x2 = std::min(a.x + a.width, b.x + b.width);
            float y2 = std::min(a.y + a.height, b.y + b.height);
            float iw = std::max(0.f, x2 - x1), ih = std::max(0.f, y2 - y1);
            float inter = iw * ih;
            float uni = a.width * a.height + b.width * b.height - inter;
            return uni > 0 ? inter / uni : 0.f;
        };
        float keep_s = rt.config.keep_sec > 0 ? rt.config.keep_sec : 3.0f;
        for (auto& d : dets) {
            if (!d.target && d.class_id != rt.spec->target_id &&
                d.class_id != rt.spec->target_id2)
                continue;
            float det_keep_s = keep_s;
            if (d.keep_sec_override > 0.0f) det_keep_s = d.keep_sec_override;
            else if (rt.spec->name == "smoking_call") {
                if (d.class_id == 0) det_keep_s = rt.config.smoking_keep_sec;
                else if (d.class_id == 1 && rt.config.calling_keep_sec > 0)
                    det_keep_s = rt.config.calling_keep_sec;
                else if (d.class_id == 2 && rt.config.playing_keep_sec > 0)
                    det_keep_s = rt.config.playing_keep_sec;
            }
            int64_t keep_ms = static_cast<int64_t>(det_keep_s * 1000.0f);
            cv::Rect2f rect(d.x1, d.y1, std::max(1.f, d.x2 - d.x1), std::max(1.f, d.y2 - d.y1));
            int best = -1;
            float best_iou = 0.12f;
            for (size_t i = 0; i < rt.targets.size(); ++i) {
                if (used[i]) continue;
                float v = iou_of(rect, rt.targets[i].rect);
                if (v > best_iou) { best_iou = v; best = static_cast<int>(i); }
            }
            // Reference tracker fallback: when IoU is too small, match by
            // centre distance < 0.75 * max(width,height).  This keeps a walking
            // person's countdown alive between two adjacent boxes; it must not
            // be used for far-away strangers (that is why the threshold is
            // relative to the box size, not absolute).
            if (best < 0) {
                float dcx = rect.x + rect.width * 0.5f;
                float dcy = rect.y + rect.height * 0.5f;
                float best_dist = 1e9f;
                for (size_t i = 0; i < rt.targets.size(); ++i) {
                    if (used[i]) continue;
                    auto& t = rt.targets[i];
                    float tcx = t.rect.x + t.rect.width * 0.5f;
                    float tcy = t.rect.y + t.rect.height * 0.5f;
                    float dist = std::hypot(dcx - tcx, dcy - tcy);
                    float lim = 0.75f * std::max({rect.width, rect.height,
                                                  t.rect.width, t.rect.height});
                    if (dist < lim && dist < best_dist) {
                        best_dist = dist;
                        best = static_cast<int>(i);
                    }
                }
            }
            if (best < 0) {
                ModelRuntime::TargetState st;
                st.rect = rect;
                st.last_seen_ms = now;
                st.hits = 1;
                rt.targets.push_back(st);
                used.push_back(1);
                best = static_cast<int>(rt.targets.size() - 1);
            } else {
                used[best] = 1;
            }
            auto& st = rt.targets[best];
            st.last_seen_ms = now;
            st.rect = rect;
            ++st.hits;
            // Production semantics: `最小上报间隔(秒，默认0不重复上报)`.
            // 0 = report once for this target, >0 = repeat after that interval.
            // The old global cooldown alone produced one alarm per frame when a
            // task set cooldownTime=0 (e.g. the V3 reference test).
            // A positive repeat interval is a per-algorithm rate limit across
            // all targets; otherwise noisy detectors (boat_life_jacket emits
            // 70+ boxes) create new target ids every frame and alarm non-stop.
            // The task-level "告警上报间隔(分钟)" is a hard floor; a
            // per-algorithm minimum interval can only make it longer. This
            // stops vest (30s parameter) from reporting 3 times inside the
            // task's configured 3 minutes.
            int64_t task_gap = cfg_.cooldown_seconds * 1000LL;
            int64_t algo_gap = static_cast<int64_t>(rt.config.repeat_sec * 1000.0f);
            // Hard floor: the task-level "告警上报间隔(分钟)" can never make
            // the algorithm's "最小上报间隔(秒)" shorter.  A positive
            // algorithm interval (e.g. 86400) wins for every target, not just
            // the first one; explicit 0 keeps production's "report once per
            // target, then wait for the task interval" semantics.
            int64_t report_gap = std::max(task_gap, algo_gap);
            if (report_gap <= 0) report_gap = task_gap;
            const bool gate_open =
                rt.next_report_ms == 0 || now >= rt.next_report_ms;
            // `now` is steady_clock (ms since boot), so last_alarm_ms == 0 means
            // "never alarmed in this process", NOT "alarmed at boot time".
            // Comparing `now - 0 >= report_gap` suppressed every alarm whose
            // report interval is longer than the current uptime: after a reboot
            // a task with 最小上报间隔=86400s produced red boxes but no alarm
            // event for 24 hours (user report 2026-12-15, v1.4.68).  Treat the
            // sentinel explicitly.
            const int64_t since_alarm =
                rt.last_alarm_ms == 0 ? std::numeric_limits<int64_t>::max()
                                      : now - rt.last_alarm_ms;
            bool alarm_due = false;
            if (rt.config.has_repeat_param && rt.config.repeat_sec <= 0) {
                alarm_due = gate_open && !st.alarmed && since_alarm >= task_gap;
            } else {
                alarm_due = gate_open && since_alarm >= report_gap;
            }
            if (!alarm_due && rt.confirmed && now - rt.last_log_ms > 5000) {
                rt.last_log_ms = now;
                log_info(cfg_.task_id + " alarm gate model=" + rt.spec->name +
                         " gap_ms=" + std::to_string(report_gap) +
                         " left_ms=" +
                         std::to_string(std::max<int64_t>(0, rt.next_report_ms - now)));
            }
            if (enough && !st.confirmed) {
                if (st.first_seen_ms == 0) st.first_seen_ms = now;
                if (now - st.first_seen_ms >= keep_ms && st.hits >= 2) {
                    st.confirmed = true;
                    if (alarm_due) {
                        st.alarmed = true;
                        st.last_alarm_ms = now;
                        rt.last_alarm_ms = now;
                        rt.next_report_ms = now + report_gap;
                        last_alarm_ms_ = now;
                        log_info(cfg_.task_id + " alarm gate open model=" +
                                 rt.spec->name + " gap_ms=" +
                                 std::to_string(report_gap));
                        // 2026-12-14: the confirmed/pending flags used to be
                        // assigned AFTER this call, so the just-confirmed target
                        // was still pending in the alarm picture and every alarm
                        // image drew a BLUE box instead of the red one (user
                        // report: "告警图片怎么都变成蓝色了").
                        d.confirmed = true;
                        d.pending = false;
                        if (!file_source_)
                            save_alarm(rt, dets, count, frame, bmcv,
                                       rt.spec->name == "smoking_call" && !d.label.empty()
                                           ? d.label : std::string());
                    }
                }
            } else if (st.confirmed && alarm_due) {
                st.alarmed = true;
                st.last_alarm_ms = now;
                rt.last_alarm_ms = now;
                rt.next_report_ms = now + report_gap;
                last_alarm_ms_ = now;
                log_info(cfg_.task_id + " alarm gate open model=" + rt.spec->name +
                         " gap_ms=" + std::to_string(report_gap));
                // 2026-12-16 (v1.4.74): d.confirmed/d.pending used to be set
                // only after this branch, so a periodic re-report of an
                // already-confirmed target saved the alarm picture with the
                // default flags and drew every box BLUE (user report: "some
                // alarm images still have blue boxes").  Mark it before rendering;
                // sync_alarm_flags() also syncs the other detections.
                d.confirmed = true;
                d.pending = false;
                if (!file_source_)
                    save_alarm(rt, dets, count, frame, bmcv,
                               rt.spec->name == "smoking_call" && !d.label.empty()
                                   ? d.label : std::string());
            }
            d.confirmed = st.confirmed;
            d.pending = !st.confirmed;
            // Inside the report interval keep the red box but hide the alarm
            // label, otherwise the UI looks like it is alarming every frame.
            if (st.confirmed && !alarm_due) d.suppress_label = true;
            // Reference (iteration 27): the pending label shows the seconds the
            // target has already been present (1s, 2s, ...), not a countdown.
            if (d.pending && st.first_seen_ms > 0) {
                int elapsed = static_cast<int>((now - st.first_seen_ms) / 1000);
                d.countdown_s = std::min(static_cast<int>(det_keep_s),
                                         std::max(0, elapsed));
            }
            if (st.confirmed) any_confirmed = true;
        }
        // A target that disappears for longer than the TTL loses its confirmed
        // state; a later re-appearance starts a new countdown.  Reference
        // semantics: confirmed targets are forgotten after 2 s of no hits,
        // others survive max(3000, keep + grace + 1000) with grace=max(2500,
        // keep).  Keeping the old flat 2 s TTL erased intermittently-detected
        // classifiers before their keep time.
        const int64_t base_keep_ms = static_cast<int64_t>(
            (rt.config.keep_sec > 0 ? rt.config.keep_sec : 3.0f) * 1000.0f);
        const int64_t grace_ms = std::max<int64_t>(2500, base_keep_ms);
        const int64_t plain_ttl_ms =
            std::max<int64_t>(3000, base_keep_ms + grace_ms + 1000);
        for (size_t i = 0; i < rt.targets.size();) {
            const int64_t ttl = rt.targets[i].confirmed ? 2000 : plain_ttl_ms;
            if (now - rt.targets[i].last_seen_ms > ttl) {
                rt.targets.erase(rt.targets.begin() + static_cast<long>(i));
                continue;
            }
            ++i;
        }
        rt.confirmed = any_confirmed;
        return any_confirmed;
    }
    // Production's MergeInstance draws `AlgTaskSession` as OSD in the
    // top-right corner of every tile that belongs to a task.  Keep the same
    // black plate + white text, including on reconnect/status tiles.
    cv::Mat task_bar_mat(int target_w, int target_h) {
        if (!font_ok_ || !ft2_ || cfg_.task_name.empty() || target_w < 80)
            return {};
        const int font = target_h >= 720 ? 28 : 16;
        const int pad_x = target_h >= 720 ? 14 : 8;
        const int pad_y = target_h >= 720 ? 8 : 4;
        const int max_w = std::max(120, static_cast<int>(target_w * 0.62));
        int base = 0;
        std::string label = cfg_.task_name;
        cv::Size ts = ft2_->getTextSize(label, font, 1, &base);
        if (ts.width + 2 * pad_x > max_w) {
            // Trim whole UTF-8 code points and keep an ASCII ellipsis.
            std::string cut = label;
            while (!cut.empty()) {
                size_t p = cut.size() - 1;
                while (p > 0 && (static_cast<unsigned char>(cut[p]) & 0xC0) == 0x80)
                    --p;
                cut.erase(p);
                ts = ft2_->getTextSize(cut + "...", font, 1, &base);
                if (ts.width + 2 * pad_x <= max_w) {
                    label = cut + "...";
                    break;
                }
            }
        }
        int bw = std::min(target_w, ts.width + 2 * pad_x);
        int bh = std::min(target_h, ts.height + 2 * pad_y);
        if (bw < 8 || bh < 8) return {};
        cv::Mat bar(bh, bw, CV_8UC3, cv::Scalar(0, 0, 0));
        // OpenCV FreeType2 uses the top-left corner as the text origin here;
        // using ts.height + pad_y pushed every glyph below the plate and left
        // a solid black bar.
        ft2_->putText(bar, label, cv::Point(pad_x, std::min(bh - 1, pad_y)),
                      font, cv::Scalar(255, 255, 255), 1, cv::LINE_AA, false);
        return bar;
    }
    void draw_task_bar(cv::Mat& canvas) {
        cv::Mat bar = task_bar_mat(canvas.cols, canvas.rows);
        if (bar.empty()) return;
        int x = std::max(0, canvas.cols - bar.cols);
        bar.copyTo(canvas(cv::Rect(x, 0, bar.cols, bar.rows)));
    }
    std::shared_ptr<sail::BMImage> task_bar_bm(int target_w, int target_h) {
        if (!font_ok_ || !ft2_ || cfg_.task_name.empty()) return nullptr;
        std::string key = std::to_string(target_w) + "x" + std::to_string(target_h);
        {
            std::lock_guard<std::mutex> lk(bar_bm_mu_);
            auto it = bar_bm_cache_.find(key);
            if (it != bar_bm_cache_.end()) return it->second;
        }
        cv::Mat bar = task_bar_mat(target_w, target_h);
        if (bar.empty()) return nullptr;
        auto bm = std::make_shared<sail::BMImage>(sail::Bmcv::mat_to_bm_image(bar));
        std::lock_guard<std::mutex> lk(bar_bm_mu_);
        bar_bm_cache_[key] = bm;
        return bm;
    }
    void set_stream_status(const std::string& text) {
        std::lock_guard<std::mutex> lk(status_text_mu_);
        stream_status_ = text;
    }
    void publish_status(const std::string& text, bool force = false,
                        bool remember = true) {
        if (stop_) return;
        if (remember) set_stream_status(text);
        // Nobody is watching this channel or its merge group: rendering the card
        // costs a FreeType pass and a JPEG encode per second per dead channel
        // (up to 36) and would be pushed into the merge slots for nothing.
        // Production only opens the JPEG encoder when a watcher exists
        // (MJpegInstance::anyWatcher()).
        const bool watched = (want_single_ && want_single_()) ||
                             (want_tile_ && want_tile_());
        if (!watched) return;
        int64_t now = now_ms();
        if (!force && now - last_status_ms_ < 400) return;
        last_status_ms_ = now;
        // A single-channel viewer scales the JPEG to full width; 640x360 made
        // the reconnect text very blurry.  Render 720p only while somebody is
        // watching that one channel, otherwise keep the cheap 640x360 tile.
        const bool hd = want_single_ && want_single_();
        const int sw = hd ? 1280 : 640;
        const int sh = hd ? 720 : 360;
        const double ui_scale = sw / 640.0;
        cv::Mat canvas(sh, sw, CV_8UC3, cv::Scalar(0, 0, 0));
        std::string line1 = "监控视频流状态";
        time_t now_sec = time(nullptr);
        struct tm tmv;
        localtime_r(&now_sec, &tmv);
        char clock[32];
        std::strftime(clock, sizeof(clock), "%H:%M:%S", &tmv);
        std::string clock_line = clock;
        std::lock_guard<std::mutex> font_lock(font_mutex());
        std::vector<std::string> lines;
        std::string rest = text;
        const size_t max_bytes = 24;
        while (!rest.empty() && lines.size() < 3) {
            size_t n = std::min(max_bytes, rest.size());
            while (n < rest.size() &&
                   (static_cast<unsigned char>(rest[n]) & 0xC0) == 0x80)
                --n;
            if (n == 0) n = std::min(max_bytes, rest.size());
            lines.push_back(rest.substr(0, n));
            rest.erase(0, n);
        }
        if (!font_ok_ || !ft2_) {
            int baseline = 0;
            auto sz = cv::getTextSize("STREAM STATUS", cv::FONT_HERSHEY_SIMPLEX,
                                      1.0, 2, &baseline);
            cv::putText(canvas, "STREAM STATUS",
                        cv::Point((sw - sz.width) / 2, sh / 2 - 30),
                        cv::FONT_HERSHEY_SIMPLEX, 1.0, cv::Scalar(255, 255, 255), 2);
        } else {
            try {
                const int title_font = static_cast<int>(30 * ui_scale);
                const int line_font = static_cast<int>(22 * ui_scale);
                int base = 0;
                auto ts = ft2_->getTextSize(line1, title_font, 1, &base);
                int y = sh / 2 - static_cast<int>(lines.size()) * line_font / 2 - 12;
                ft2_->putText(canvas, line1,
                              cv::Point((sw - ts.width) / 2, y), title_font,
                              cv::Scalar(255, 255, 255), 1, cv::LINE_AA, false);
                for (size_t i = 0; i < lines.size(); ++i) {
                    auto ls = ft2_->getTextSize(lines[i], line_font, 1, &base);
                    ft2_->putText(canvas, lines[i],
                                  cv::Point((sw - ls.width) / 2,
                                            y + title_font + 14 +
                                                static_cast<int>(i) * (line_font + 8)),
                                  line_font, cv::Scalar(255, 255, 255), 1, cv::LINE_AA,
                                  false);
                }
                const int clock_font = static_cast<int>(20 * ui_scale);
                auto cs = ft2_->getTextSize(clock_line, clock_font, 1, &base);
                ft2_->putText(canvas, clock_line,
                              cv::Point((sw - cs.width) / 2,
                                        static_cast<int>(30 * ui_scale)),
                              clock_font, cv::Scalar(200, 200, 200), 1,
                              cv::LINE_AA, false);
                // Production renders the task session/编号 as OSD on every
                // live or reconnecting tile; the no-task placeholder is
                // generated by MergeInstance and deliberately has no bar.
                draw_task_bar(canvas);
            } catch (...) {
                font_ok_ = false;
            }
        }
        std::vector<unsigned char> buf;
        {
            // CPU-only encode: no shared JPU, so it must not wait on the global
            // jpeg lock (a blocked JPU/copy holder used to freeze this too).
            cv::imencode(".jpg", canvas, buf);
        }
        if (buf.empty()) return;        {
            std::lock_guard<std::mutex> lk(jpeg_mutex_);
            latest_jpeg_ = std::make_shared<std::vector<unsigned char>>(buf);
        }
        ++status_cards_;
        if (single_cb_) single_cb_(cfg_.task_id, buf);
        if (tile_cb_) tile_cb_(cfg_.task_id, group_, slot_, buf);
    }
    void infer_loop() {
        sail::Handle handle(0);
        sail::Bmcv bmcv(handle);
        while (!stop_) {
            apply_pending_config();
            InferJob job;
            {
                std::unique_lock<std::mutex> lk(infer_mu_);
                infer_cv_.wait_for(lk, std::chrono::milliseconds(200),
                                   [this] { return stop_ || !infer_q_.empty(); });
                if (stop_) break;
                if (infer_q_.empty()) continue;
                job = std::move(infer_q_.front());
                infer_q_.pop_front();
            }
            apply_pending_config();
            try {
                if (job.img) detect(*job.img, handle, bmcv, job.ts);
            } catch (const std::exception& e) {
                log_error(cfg_.task_id + " async detect: " + e.what());
            }
            if (job.release) job.release();
        }
    }
    // Which runtime set requires the production person detector as its base?
    // Shared by the constructor and apply_pending_config(): an algorithm that
    // consumes person boxes (crop classifiers) OR clusters them (人员聚集, which
    // has no model of its own in the reference) needs it.
    static bool models_need_people(
        const std::vector<std::unique_ptr<ModelRuntime>>& ms) {
        for (auto& rt : ms) {
            if (!rt->spec) continue;
            const auto t = rt->spec->type;
            if (t == ModelType::AttrClassifier || t == ModelType::YoloV10Crop ||
                t == ModelType::BoatLifeJacket || t == ModelType::YoloV5Crop)
                return true;
            if (rt->spec->name == "people_gather") return true;
        }
        return false;
    }
    void apply_pending_config() {
        TaskConfig tc;
        {
            std::lock_guard<std::mutex> lk(pending_cfg_mu_);
            if (!has_pending_cfg_) return;
            tc = pending_cfg_;
            has_pending_cfg_ = false;
        }
        // 界面改人员底座参数后热更新立即生效。
        if (tc.max_crop_persons > 0)
            max_crop_persons_ = std::max(1, tc.max_crop_persons);
        if (tc.detect_interval_ms > 0)
            detect_min_interval_ms_ = std::max(50, tc.detect_interval_ms);
        std::vector<std::unique_ptr<ModelRuntime>> fresh;
        for (auto& m : tc.models) {
            const ModelSpec* spec = scheduler_.spec(m.name);
            if (!spec) {
                log_warn(tc.task_id + " hot config unsupported model: " + m.name);
                continue;
            }
            auto rt = std::make_unique<ModelRuntime>();
            rt->config = m;
            rt->spec = spec;
            rt->display_label = display_label_for(*rt);
            rt->min_interval_ms = algorithm_interval_ms(rt->spec);
            max_alg_interval_ms_ = std::max(max_alg_interval_ms_, rt->min_interval_ms);
            person_grace_ms_ = std::max<int64_t>(600, max_alg_interval_ms_ * 3 / 2);
            fresh.push_back(std::move(rt));
        }
        bool need_people = models_need_people(fresh);
        auto add_base = [&](const std::string& name) {
            for (auto& rt : fresh)
                if (rt->spec && (rt->spec->name == name ||
                                 (name == "people" && rt->spec->name == "people_big")))
                    return;
            const ModelSpec* ps = scheduler_.spec(name);
            if (!ps) return;
            auto rt = std::make_unique<ModelRuntime>();
            rt->config.name = name;
            rt->config.conf = 0.3f;
            rt->config.nms = 0.7f;
            rt->config.exceed = 999;
            rt->spec = ps;
            rt->display_label = ps->report_content;
            rt->base_only = true;
            fresh.push_back(std::move(rt));
        };
        bool people_deep = false;
        for (auto& rt : fresh)
            if (rt->spec && rt->config.people_deep) people_deep = true;
        if (need_people) add_base("people");
        // Same defensive coercion as the constructor (see comment there).
        for (auto& rt : fresh) {
            if (!rt->spec) continue;
            if ((rt->spec->name == "people" || rt->spec->name == "people_big") &&
                !rt->base_only) {
                rt->base_only = true;
                rt->display_label.clear();
                log_info(tc.task_id + " hot config coerced " + rt->spec->name +
                         " to base_only");
            }
            if (rt->base_only && rt->spec->name == "people_big") {
                if (const ModelSpec* ps = scheduler_.spec("people")) {
                    rt->spec = ps;
                    rt->config.name = "people";
                }
            }
        }
        for (auto& rt : fresh) {
            if (!rt->spec ||
                (rt->spec->name != "people" && rt->spec->name != "people_big"))
                continue;
            float pc = rt->config.people_conf;
            bool deep = rt->config.people_deep;
            for (auto& o : fresh) {
                if (o.get() == rt.get() || !o->spec) continue;
                pc = std::max(pc, o->config.people_conf);
                deep = deep || o->config.people_deep;
            }
            rt->config.people_deep = deep;
            rt->report_conf = pc;
            // Single people threshold (parity with the reference): draw, crop
            // and report all use threshold_for_people.
            rt->config.conf = pc;
            if (const char* pcv = std::getenv("AIDETECT_PEOPLE_CONF"))
                rt->config.conf = std::max(0.05f, static_cast<float>(std::atof(pcv)));
            rt->report_conf = rt->config.conf;
            log_info(tc.task_id + " people base conf=" +
                     std::to_string(rt->config.conf) +
                     " deep=" + (deep ? "1" : "0"));
        }
        std::vector<std::vector<std::pair<float, float>>> new_rois;
        for (auto& rt : fresh) {
            for (auto& poly : rt->config.polygons) {
                if (poly.size() < 3) continue;
                bool dup = false;
                for (auto& have : new_rois) {
                    if (have.size() != poly.size()) continue;
                    float d = 0.0f;
                    for (size_t i = 0; i < poly.size(); ++i) {
                        d = std::max(d, std::abs(have[i].first - poly[i].first));
                        d = std::max(d, std::abs(have[i].second - poly[i].second));
                    }
                    if (d < 0.002f) { dup = true; break; }
                }
                if (!dup) new_rois.push_back(poly);
            }
        }
        const size_t nmodels = fresh.size();
        const size_t nrois = new_rois.size();
        {
            std::lock_guard<std::mutex> lk(models_mu_);
            models_.swap(fresh);
        }
        {
            std::lock_guard<std::mutex> lk(roi_mu_);
            roi_polygons_.swap(new_rois);
        }
        cfg_.models = tc.models;
        cfg_.cooldown_seconds = tc.cooldown_seconds;
        cfg_.video_duration = tc.video_duration;
        {
            std::lock_guard<std::mutex> lk(det_mutex_);
            dets_.clear();
            dets_persons_.clear();
            dets_history_.clear();
            dets_ms_ = 0;
        }
        for (auto& rt : fresh)
            if (rt->spec) ensure_label_plate(rt->spec->report_content);
        log_info(tc.task_id + " hot config applied models=" +
                 std::to_string(nmodels) + " rois=" +
                 std::to_string(nrois) + " max_crop=" +
                 std::to_string(max_crop_persons_) + " detect_ms=" +
                 std::to_string(detect_min_interval_ms_));
    }
    void process_frame(sail::BMImage& frame, sail::Handle& handle,
                       sail::Bmcv& bmcv, int& frame_id) {
        const int64_t frame_ts = now_ms();
        {
            const int64_t prev = last_frame_ms_.load();
            if (prev > 0) {
                const int64_t gap = frame_ts - prev;
                dbg_gap_ms_ = gap;
                // A gap this large is what makes the browser see "disconnected"
                // even though the task never restarted: log it once per gap so
                // the decode cadence can be attributed (VPU contention vs
                // preview blocking the decode thread).
                if (gap > 2000) {
                    log_warn(cfg_.task_id + " decode gap " +
                             std::to_string(gap) + "ms (frames=" +
                             std::to_string(frames_total_.load()) + ")");
                }
            }
        }
        ++frames_total_;
        last_frame_ms_ = frame_ts;
        queued_frame_ms_ = frame_ts;
        current_frame_ms_ = frame_ts;
        // 2026-12-15 (v1.4.72): rolling decoded-fps window (2 s) for the
        // capacity estimate.  The average since start is skewed by connection
        // time and made the UI show a false "decode shortfall" right after a
        // restart; the rolling value reflects the current decode rate.
        {
            const int64_t w0 = fps_win_ts_.load();
            if (w0 == 0) {
                fps_win_ts_.store(frame_ts);
                fps_win_frames_.store(frames_total_.load());
            } else if (frame_ts - w0 >= 2000) {
                const uint64_t f = frames_total_.load();
                fps_recent_.store(
                    static_cast<double>(f - fps_win_frames_.load()) * 1000.0 /
                    static_cast<double>(frame_ts - w0));
                fps_win_ts_.store(frame_ts);
                fps_win_frames_.store(f);
            }
        }
        if (need_recover_status_.exchange(false)) {
            // Frames are flowing again.  Production resumes the picture without
            // an OSD card; drawing "监控视频流已恢复" here produced the black
            // flash the user reported as "reconnecting".  Clear the sticky
            // status text so a later stall renders "视频流卡住/已断开 Ns"
            // instead of "已恢复 已断开 Ns".
            set_stream_status("");
            log_info(cfg_.task_id + " stream recovered after stall");
        }
        if (!ever_frame_.exchange(true)) set_stream_error("");
            last_progress_ms_ = now_ms();
        if (debug_alarm_.exchange(false) && !models_.empty()) {
            std::vector<Detection> dd;
            {
                std::lock_guard<std::mutex> lk(det_mutex_);
                dd = dets_;
            }
            // Under AIDETECT_DEBUG the explicit /debug/trigger_alarm call is
            // enough; requiring a second env var made live video verification
            // impossible on the deployed container.
            if (dd.empty() && std::getenv("AIDETECT_DEBUG")) {
                // Verification aid: /debug/trigger_alarm must work on a scene
                // where the model currently has no detections.
                Detection d;
                d.x1 = frame.width() * 0.35f;
                d.y1 = frame.height() * 0.30f;
                d.x2 = frame.width() * 0.55f;
                d.y2 = frame.height() * 0.75f;
                d.score = 0.90f;
                d.target = true;
                // Draw it as a CONFIRMED target so the debug alarm image matches
                // what a real alarm produces (red box + class label).
                d.confirmed = true;
                d.pending = false;
                d.class_id = 1;
                if (!models_[0]->spec->class_names.empty())
                    d.label = models_[0]->spec->class_names.back();
                dd.push_back(d);
                log_info(cfg_.task_id + " debug forced detection");
            }
            if (!dd.empty()) {
                try {
                    if (!file_source_)
                        save_alarm(*models_[0], dd, static_cast<int>(dd.size()), frame, bmcv);
                } catch (const std::exception& e) {
                    log_error(cfg_.task_id + " debug alarm: " + e.what());
                }
            } else {
                log_info(cfg_.task_id + " debug alarm ignored (no detections yet)");
            }
        }
        ++frame_id;
        int64_t now = now_ms();
        // Preview is generated on demand from the same decoded frame: no second
        // ffmpeg decode, no hard 1920x1080 upscale. The vendor does the same via
        // DecodeInstance::requireScaled()/revokeScaled() and a per-task JPEG
        // encoder that only runs while a browser watches the channel.
        maybe_preview(frame, handle, bmcv, now);
        // 4K sources pay ~4x the VPP cost per full-frame resize and per crop.
        // Slowing only their detection cadence keeps the shared JPU/VPU free
        // for the preview path; boxes between detections are advanced by the
        // preview tracker on every frame, so 2 Hz is still smooth.
        int64_t detect_iv = std::max(50, detect_min_interval_ms_);
        if (static_cast<int64_t>(frame.width()) * frame.height() > 4000000)
            detect_iv = detect_iv * 3 / 2;
        // Adaptive skip: when the shared inference pipeline is deeper than 2x
        // its admission limit, slow this task down (production skips frames
        // instead of queueing them).  Capped at 3x so detection never dies.
        {
            const double load = scheduler_.load();
            if (load > 2.0) {
                const double f = std::min(3.0, load / 2.0);
                detect_iv = static_cast<int64_t>(detect_iv * f);
            }
        }
        if (frame_id == 1 || now - last_detect_ms_ >= detect_iv) {
            last_detect_ms_ = now;
            if (std::getenv("AIDETECT_NO_INFER")) {
                // Diagnostic mode: measure pure decode/render throughput.
            } else {
                // Inference always runs on the dedicated infer thread, even in
                // single-decoder mode. Running detect() inline used to stall the
                // decode loop for hundreds of ms under 30 tasks, which capped
                // the live preview at 2~5fps even though encoding was fast.
                //
                // Production pools these buffers.  Allocating a fresh BMImage
                // every round leaked dmabuf handles (20h: 130 -> 1003, which
                // tripped the resource watchdog).  Use a per-task double buffer
                // instead; a buffer is only reused after the infer thread has
                // finished with it.
                const int fw = frame.width(), fh = frame.height();
                if (!infer_buf_[0] || infer_buf_w_ != fw || infer_buf_h_ != fh ||
                    infer_buf_fmt_ != frame.format()) {
                    for (int i = 0; i < 2; ++i) {
                        infer_buf_busy_[i] = false;
                        infer_buf_[i] = std::make_shared<sail::BMImage>(
                            handle, fh, fw, frame.format(), DATA_TYPE_EXT_1N_BYTE);
                    }
                    infer_buf_w_ = fw;
                    infer_buf_h_ = fh;
                    infer_buf_fmt_ = frame.format();
                    infer_buf_idx_ = 0;
                }
                int slot = -1;
                for (int k = 0; k < 2; ++k) {
                    const int i = (infer_buf_idx_ + k) % 2;
                    if (!infer_buf_busy_[i].exchange(true)) {
                        slot = i;
                        break;
                    }
                }
                if (slot >= 0) {
                    infer_buf_idx_ = (slot + 1) % 2;
                    if (bmcv.image_copy_to(frame, *infer_buf_[slot], 0, 0) == 0) {
                        InferJob job;
                        job.img = infer_buf_[slot];
                        job.ts = frame_ts;
                        job.release = [this, slot] {
                            infer_buf_busy_[slot].store(false);
                        };
                        std::lock_guard<std::mutex> lk(infer_mu_);
                        // Keep only the newest frame: a two-deep FIFO made the
                        // detector work on an older image while preview showed
                        // the current one, which is the other half of the box lag.
                        while (!infer_q_.empty()) {
                            if (infer_q_.front().release) infer_q_.front().release();
                            infer_q_.pop_front();
                        }
                        infer_q_.push_back(std::move(job));
                        infer_cv_.notify_one();
                    } else {
                        infer_buf_busy_[slot].store(false);
                    }
                }
            }
        }
    }
    // 10fps content gate. For sources at or below 10fps every decoded frame is
    // forwarded (no duplicated, no dropped frames); above 10fps a token bucket
    // keeps the average at exactly 10fps while always emitting fresh frames.
    // Merge tiles use a second bucket at `tile_interval_ms_`.
    bool preview_due(int64_t now, bool tile, int64_t interval_override = 0) {
        // 2026-12-14 (iteration 111): deadline scheduler instead of a token
        // bucket.  The bucket quantised to decoded-frame arrivals and measured
        // 8.8-8.9 fps for a 100 ms (=10 fps) target; a deadline slots each
        // render on a fixed grid, so a >=10 fps source renders at exactly
        // 10 fps and a slower source is still followed frame by frame (no
        // frame is invented; a late deadline simply fires on the next frame).
        int64_t& next = tile ? tile_next_due_ms_ : next_due_ms_;
        int64_t interval = interval_override > 0
                               ? interval_override
                               : (tile ? tile_interval_ms_ : preview_interval_ms_);
        interval = std::max<int64_t>(1, interval);
        if (next == 0) {
            next = now + interval;
            return true;
        }
        if (now + 5 < next) return false;  // 5 ms early tolerance
        next += interval;
        // Fell behind (burst/stall): re-anchor instead of firing a burst.
        if (next < now) next = now + interval;
        return true;
    }
    struct Size2 {
        int w = 0;
        int h = 0;
    };
    // Resolution rule: only downscale, never upscale. Anything above 1080p is
    // fitted inside 1920x1080 (aspect kept); 1080p and below stays untouched.
    Size2 preview_target(int w, int h) {
        if (preview_w_ > 0 && preview_h_ > 0) return {preview_w_, preview_h_};
        if (w <= 0 || h <= 0) return {1920, 1080};
        if (w <= 1920 && h <= 1080) return {w, h};
        // bmcv.vpp_resize is only pixel-correct for an integer divisor, so
        // pick the smallest k that brings the frame under 1920x1080 while
        // keeping both dimensions divisible (2560x1440 -> 1280x720,
        // 3840x2160 -> 1920x1080, 4096x2160 -> 1024x540, 3200x1800 ->
        // 1600x900).  This keeps the whole preview path on VPP/JPU instead
        // of falling back to a CPU resize.
        for (int k = 2; k <= 8; ++k) {
            if (w % k != 0 || h % k != 0) continue;
            if (w / k > 1920 || h / k > 1080) continue;
            return {w / k, h / k};
        }
        return {w, h};
    }
    // Preview encoding used to run inline on the decode thread.  With nine
    // merge tiles this made the decode loop wait for the serialized JPU mutex;
    // the decoder kept delivering older packets and the merged wall clock ran
    // slower and slower.  Decode now only copies the latest frame when the
    // preview worker is idle, and the worker drops stale frames instead of
    // queueing them, so merge output stays wall-clock realtime.
    // One preview track = one detection target that is continuously bound to
    // the frames it was seen on.  Production stores boxes per frame in
    // `FramePackage::setBoxes(frameId, boxes)` and keeps target identity via
    // `board::track::IoUTracker`; the preview never re-applies a box from an
    // older frame to a newer one.  We mirror that contract:
    //   - the box is advanced on every preview frame (LK + motion model),
    //   - a new detection is associated against the track's *historical* box
    //     at the detection frame's timestamp (not against "now"),
    //   - only the position/size delta is applied to the current box, so the
    //     box never snaps back to where the person was one second ago,
    //   - a track whose target is absent from the newest detection snapshot,
    //     or whose centre leaves the task ROI, is removed immediately.
    struct PreviewTrack {
        Detection proto;                 // score/state/label from last detection
        cv::Rect2f box;                  // current box, in tracking-frame pixels
        std::vector<cv::Point2f> pts;    // LK points on the current frame
        std::deque<std::pair<int64_t, cv::Rect2f>> hist;  // (ts, box)
        int64_t last_match_ms = 0;
        int64_t last_det_ts = 0;
        int64_t last_person_ms = 0;  // last snapshot that still had a person anchor
        float vx = 0, vy = 0;            // tracking px / second
        bool dead = false;               // person anchor disappeared
    };
    std::vector<Detection> track_preview_boxes(sail::BMImage& frame,
                                               sail::BMImage& scratch,
                                               sail::Bmcv& bmcv,
                                               std::vector<Detection> dets,
                                               std::vector<Detection> persons,
                                               int64_t dets_ts,
                                               int64_t now) {
        if (frame.width() <= 0 || frame.height() <= 0) return dets;
        // 960 px is enough for a 20x100 px person at the far end of a 4K
        // camera.  Resize/convert on the VPU first: converting a 2560x1440
        // frame to CPU BGR on the decode thread at 10 fps was itself eating
        // the preview budget and dropped single-channel output to ~4 fps.
        // Same VPP limitation as the preview scaler: only integral factors
        // are correct, so halve until <=1280 instead of resizing to 960
        // (2560 -> 960 is x0.375 and came back with corrupted rows).
        int tw = frame.width();
        while (tw > 1280 && tw % 2 == 0) tw /= 2;
        int th = static_cast<int>(std::lround(
            frame.height() * static_cast<double>(tw) / frame.width()));
        tw &= ~1;
        th &= ~1;
        if (tw < 2) tw = 2;
        if (th < 2) th = 2;
        const double sx = static_cast<double>(tw) / frame.width();
        const double sy = static_cast<double>(th) / frame.height();
        cv::Mat mat;
        {
            if (bmcv.vpp_resize(frame, scratch, tw, th,
                                bmcv_resize_algorithm::BMCV_INTER_LINEAR) != 0)
                return {};
            sail::BMImage bgr = bmcv.vpp_convert_format(scratch, FORMAT_BGR_PACKED);
            cv::Mat view;
            sail::Bmcv::bm_image_to_mat(bgr, view);
            mat = view.clone();
        }
        if (mat.empty()) return dets;
        cv::Mat gray;
        cv::cvtColor(mat, gray, cv::COLOR_BGR2GRAY);
        const float fw = static_cast<float>(gray.cols);
        const float fh = static_cast<float>(gray.rows);
        auto median = [](std::vector<float> v) -> float {
            if (v.empty()) return 0.0f;
            std::nth_element(v.begin(), v.begin() + v.size() / 2, v.end());
            return v[v.size() / 2];
        };
        auto make_points = [&](const cv::Rect2f& b) {
            std::vector<cv::Point2f> pts;
            // Sample the inner torso/legs, not the box border.  A detection
            // box almost always includes some floor/ROI line at its edges; LK
            // on those static pixels dominates the median and makes the box
            // lag behind a walking person.
            for (int gy = 0; gy < 5; ++gy) {
                for (int gx = 0; gx < 5; ++gx) {
                    pts.emplace_back(b.x + b.width * (0.20f + 0.60f * gx / 4.0f),
                                     b.y + b.height * (0.22f + 0.66f * gy / 4.0f));
                }
            }
            return pts;
        };
        auto clamp_box = [&](cv::Rect2f& b) {
            b.width = std::max(2.0f, b.width);
            b.height = std::max(2.0f, b.height);
            if (b.x < 0) b.x = 0;
            if (b.y < 0) b.y = 0;
            if (b.x + b.width > fw) b.width = std::max(2.0f, fw - b.x);
            if (b.y + b.height > fh) b.height = std::max(2.0f, fh - b.y);
        };
        std::vector<std::vector<std::pair<float, float>>> rois;
        {
            std::lock_guard<std::mutex> lk(roi_mu_);
            rois = roi_polygons_;
        }
        auto center_in_roi = [&](const cv::Rect2f& b) {
            if (rois.empty()) return true;
            float cx = (b.x + b.width * 0.5f) / fw;
            float cy = (b.y + b.height * 0.5f) / fh;
            for (auto& poly : rois)
                if (poly.size() >= 3 && point_in_poly(poly, cx, cy)) return true;
            return false;
        };
        auto hist_at = [](const PreviewTrack& t, int64_t ts,
                          cv::Rect2f& out) -> bool {
            int64_t best = INT64_MAX;
            for (auto& h : t.hist) {
                int64_t d = h.first > ts ? h.first - ts : ts - h.first;
                if (d < best) {
                    best = d;
                    out = h.second;
                }
            }
            return best <= 350;
        };
        const int64_t dt_ms =
            preview_prev_ts_ > 0 ? std::max<int64_t>(1, now - preview_prev_ts_) : 0;
        // A viewer can close the page and reopen minutes later.  Flowing
        // between those two unrelated frames would put every box on garbage;
        // start fresh instead.
        if (preview_prev_ts_ > 0 && now - preview_prev_ts_ > 1500) {
            preview_tracks_.clear();
            preview_prev_gray_.release();
        }
        // A confirmed label may miss one classifier pass; keep it while the
        // tracked box stays in the ROI, but never longer than two detection
        // intervals.  The ROI test below removes a person who actually left on
        // the frame they cross the line, not after this TTL.
        int64_t stale_limit = std::max<int64_t>(1500, preview_det_interval_ms_ * 2);
        {
            std::vector<PreviewTrack> live;
            live.reserve(preview_tracks_.size());
            for (auto& t : preview_tracks_) {
                if (now - t.last_match_ms > stale_limit) continue;
                live.push_back(std::move(t));
            }
            preview_tracks_ = std::move(live);
        }
        const bool prev_ok =
            !preview_prev_gray_.empty() && preview_prev_gray_.size() == gray.size();
        std::vector<PreviewTrack> next;
        next.reserve(preview_tracks_.size());
        for (auto& t : preview_tracks_) {
            float dx = 0.0f, dy = 0.0f, scale = 1.0f;
            bool flowed = false;
            // Local MP4 test channels skip only the optical-flow maths: the
            // tracker still associates / holds / expires boxes (that is what
            // keeps a 3 Hz V3 label visible between detection rounds), but the
            // two pyramid LK passes cost ~130 ms per tick on a 704x576 clip and
            // capped MP4 previews at ~5 fps.  The reference implementation has
            // no optical flow at all, so the snapshot box (plus the motion
            // model below) is the parity behaviour.
            if (prev_ok && t.pts.size() >= 6 && !file_source_) {
                std::vector<cv::Point2f> np, back;
                std::vector<uchar> st, bst;
                std::vector<float> er, ber;
                cv::calcOpticalFlowPyrLK(
                    preview_prev_gray_, gray, t.pts, np, st, er, cv::Size(31, 31), 4,
                    cv::TermCriteria(cv::TermCriteria::COUNT | cv::TermCriteria::EPS,
                                     20, 0.03));
                cv::calcOpticalFlowPyrLK(
                    gray, preview_prev_gray_, np, back, bst, ber, cv::Size(31, 31), 4,
                    cv::TermCriteria(cv::TermCriteria::COUNT | cv::TermCriteria::EPS,
                                     20, 0.03));
                std::vector<float> dxs, dys;
                std::vector<cv::Point2f> oldp, newp;
                for (size_t i = 0; i < np.size(); ++i) {
                    if (!st[i] || !bst[i] || er[i] > 40.0f || ber[i] > 40.0f) continue;
                    if (cv::norm(back[i] - t.pts[i]) > 1.5f) continue;
                    dxs.push_back(np[i].x - t.pts[i].x);
                    dys.push_back(np[i].y - t.pts[i].y);
                    oldp.push_back(t.pts[i]);
                    newp.push_back(np[i]);
                }
                // A translation estimated from at least 6 stable points is
                // accepted; the median rejects points on the moving floor or
                // on a passing background object.
                if (oldp.size() >= 6) {
                    dx = median(dxs);
                    dy = median(dys);
                    float span = std::max(1.0f, std::max(t.box.width, t.box.height));
                    if (std::sqrt(dx * dx + dy * dy) <= span * 0.6f) {
                        cv::Point2f c0(0, 0), c1(0, 0);
                        for (auto& p : oldp) c0 += p;
                        for (auto& p : newp) c1 += p;
                        c0 *= 1.0f / oldp.size();
                        c1 *= 1.0f / newp.size();
                        std::vector<float> r0, r1;
                        for (auto& p : oldp) r0.push_back(cv::norm(p - c0));
                        for (auto& p : newp) r1.push_back(cv::norm(p - c1));
                        float m0 = median(r0), m1 = median(r1);
                        if (m0 > 1.0f && m1 > 1.0f)
                            scale = std::max(0.90f, std::min(1.10f, m1 / m0));
                        flowed = true;
                    }
                }
            }
            if (!flowed && prev_ok && t.box.width >= 8 && t.box.height >= 12) {
                // LK can lose a dark, texture-poor torso for a frame.  A
                // template match of the inner box is a cheap second opinion
                // and still finds the person after a large sideways step.
                cv::Rect tmpl_rect(
                    static_cast<int>(t.box.x + t.box.width * 0.15f),
                    static_cast<int>(t.box.y + t.box.height * 0.15f),
                    std::max(4, static_cast<int>(t.box.width * 0.70f)),
                    std::max(6, static_cast<int>(t.box.height * 0.70f)));
                tmpl_rect &= cv::Rect(0, 0, preview_prev_gray_.cols,
                                      preview_prev_gray_.rows);
                int mx = std::max(8, static_cast<int>(t.box.width * 0.85f));
                int my = std::max(8, static_cast<int>(t.box.height * 0.85f));
                cv::Rect search(
                    std::max(0, tmpl_rect.x - mx),
                    std::max(0, tmpl_rect.y - my),
                    std::min(gray.cols, tmpl_rect.x + tmpl_rect.width + mx) -
                        std::max(0, tmpl_rect.x - mx),
                    std::min(gray.rows, tmpl_rect.y + tmpl_rect.height + my) -
                        std::max(0, tmpl_rect.y - my));
                if (tmpl_rect.width >= 6 && tmpl_rect.height >= 8 &&
                    search.width >= tmpl_rect.width + 2 &&
                    search.height >= tmpl_rect.height + 2) {
                    cv::Mat res;
                    cv::matchTemplate(gray(search), preview_prev_gray_(tmpl_rect),
                                      res, cv::TM_CCOEFF_NORMED);
                    double best = 0;
                    cv::Point best_pt;
                    cv::minMaxLoc(res, nullptr, &best, nullptr, &best_pt);
                    if (best >= 0.45) {
                        dx = static_cast<float>(search.x + best_pt.x - tmpl_rect.x);
                        dy = static_cast<float>(search.y + best_pt.y - tmpl_rect.y);
                        float span = std::max(1.0f, std::max(t.box.width, t.box.height));
                        if (std::sqrt(dx * dx + dy * dy) <= span * 0.9f) {
                            flowed = true;
                            scale = 1.0f;
                            t.vx = dx * 1000.0f / std::max<int64_t>(1, dt_ms);
                            t.vy = dy * 1000.0f / std::max<int64_t>(1, dt_ms);
                        }
                    }
                }
            }
            if (flowed) {
                cv::Point2f c(t.box.x + t.box.width * 0.5f,
                              t.box.y + t.box.height * 0.5f);
                c.x += dx;
                c.y += dy;
                float nw = std::max(2.0f, t.box.width * scale);
                float nh = std::max(2.0f, t.box.height * scale);
                t.box = cv::Rect2f(c.x - nw * 0.5f, c.y - nh * 0.5f, nw, nh);
                if (dt_ms > 0) {
                    t.vx = 0.5f * t.vx + 0.5f * (dx * 1000.0f / dt_ms);
                    t.vy = 0.5f * t.vy + 0.5f * (dy * 1000.0f / dt_ms);
                    t.vx = std::max(-2000.0f, std::min(2000.0f, t.vx));
                    t.vy = std::max(-2000.0f, std::min(2000.0f, t.vy));
                }
            } else if (dt_ms > 0) {
                // Short flow dropouts fall back to the last measured velocity;
                // this is still anchored to the previous frame, unlike the old
                // code which re-applied an old detection box.
                t.box.x += t.vx * dt_ms / 1000.0f;
                t.box.y += t.vy * dt_ms / 1000.0f;
            }
            clamp_box(t.box);
            // Frame-level ROI binding: as soon as the tracked person crosses
            // the green line the track is gone on that same preview frame.
            if (!center_in_roi(t.box)) continue;
            t.pts = make_points(t.box);
            t.hist.emplace_back(now, t.box);
            while (!t.hist.empty() && now - t.hist.front().first > 3000)
                t.hist.pop_front();
            next.push_back(std::move(t));
        }
        preview_tracks_ = std::move(next);
        if (dets_ts > 0 && dets_ts != preview_last_det_ts_) {
            if (preview_last_det_ts_ > 0) {
                int64_t d = dets_ts - preview_last_det_ts_;
                preview_det_interval_ms_ =
                    preview_det_interval_ms_ > 0
                        ? static_cast<int64_t>(0.7 * preview_det_interval_ms_ + 0.3 * d)
                        : d;
            }
            std::vector<char> used(preview_tracks_.size(), 0);
            std::vector<cv::Rect2f> det_boxes(dets.size());
            for (size_t k = 0; k < dets.size(); ++k) {
                auto& d = dets[k];
                det_boxes[k] = cv::Rect2f(d.x1 * sx, d.y1 * sy,
                                          (d.x2 - d.x1) * sx, (d.y2 - d.y1) * sy);
            }
            std::vector<cv::Rect2f> person_boxes;
            person_boxes.reserve(persons.size());
            for (auto& p : persons) {
                person_boxes.emplace_back(p.x1 * sx, p.y1 * sy,
                                          (p.x2 - p.x1) * sx, (p.y2 - p.y1) * sy);
            }
            for (size_t k = 0; k < dets.size(); ++k) {
                auto& d = dets[k];
                cv::Rect2f db = det_boxes[k];
                if (db.width < 2 || db.height < 2) continue;
                int best = -1;
                float best_score = -1e9f;
                cv::Rect2f best_ref;
                for (size_t i = 0; i < preview_tracks_.size(); ++i) {
                    if (used[i]) continue;
                    auto& t = preview_tracks_[i];
                    // Keep the association on the label, not class_id: the
                    // behaviour model flips between 吸烟/打电话/玩手机 on the
                    // same person, so class_id changes every round and a
                    // class-based match created a new track each time (the
                    // smoking box never survived long enough to show).
                    if (t.proto.label != d.label) continue;
                    cv::Rect2f ref = t.box;
                    hist_at(t, dets_ts, ref);
                    float ix1 = std::max(db.x, ref.x);
                    float iy1 = std::max(db.y, ref.y);
                    float ix2 = std::min(db.x + db.width, ref.x + ref.width);
                    float iy2 = std::min(db.y + db.height, ref.y + ref.height);
                    float inter = std::max(0.0f, ix2 - ix1) * std::max(0.0f, iy2 - iy1);
                    float uni = db.width * db.height + ref.width * ref.height - inter;
                    float iou = uni > 0 ? inter / uni : 0.0f;
                    float dcx = (db.x + db.width * 0.5f) - (ref.x + ref.width * 0.5f);
                    float dcy = (db.y + db.height * 0.5f) - (ref.y + ref.height * 0.5f);
                    float diag = std::sqrt(ref.width * ref.width + ref.height * ref.height);
                    float cdist = diag > 1.0f ? std::sqrt(dcx * dcx + dcy * dcy) / diag
                                              : 0.0f;
                    // IoU is the primary gate.  A centre-distance fallback
                    // rescues a fast walker whose box drifted slightly during
                    // a long inference delay, but requires the same label.
                    if (iou < 0.20f && cdist > 0.30f) continue;
                    float score = iou - 0.05f * cdist;
                    if (score > best_score) {
                        best_score = score;
                        best = static_cast<int>(i);
                        best_ref = ref;
                    }
                }
                if (best >= 0) {
                    auto& t = preview_tracks_[best];
                    cv::Point2f c(t.box.x + t.box.width * 0.5f,
                                  t.box.y + t.box.height * 0.5f);
                    // Delta between the detection frame and the track's pose
                    // on that same frame.  Apply that delta to the *current*
                    // pose: the box moves forward with the person instead of
                    // snapping back to the detection frame.
                    c.x += (db.x + db.width * 0.5f) -
                           (best_ref.x + best_ref.width * 0.5f);
                    c.y += (db.y + db.height * 0.5f) -
                           (best_ref.y + best_ref.height * 0.5f);
                    // Correct size by the ratio between the detection frame
                    // and the track pose on that same frame, not by the old
                    // absolute size: the person may have walked closer during
                    // the inference delay.
                    float area_ref = std::max(1.0f, best_ref.width * best_ref.height);
                    float area_det = std::max(1.0f, db.width * db.height);
                    float rs = std::sqrt(area_det / area_ref);
                    rs = std::max(0.85f, std::min(1.18f, 0.5f * (1.0f + rs)));
                    float nw = std::max(2.0f, t.box.width * rs);
                    float nh = std::max(2.0f, t.box.height * rs);
                    t.box = cv::Rect2f(c.x - nw * 0.5f, c.y - nh * 0.5f, nw, nh);
                    clamp_box(t.box);
                    t.proto = d;
                    t.last_match_ms = now;
                    t.last_det_ts = dets_ts;
                    t.pts = make_points(t.box);
                    t.hist.emplace_back(dets_ts, db);
                    used[best] = 1;
                } else {
                    // New target.  The detection frame is older than `now`;
                    // shift the box by the median motion of already tracked
                    // targets over the same interval so it does not appear at
                    // a stale position.
                    cv::Point2f shift(0, 0);
                    {
                        std::vector<float> sxv, syv;
                        for (auto& t : preview_tracks_) {
                            cv::Rect2f ref;
                            if (!hist_at(t, dets_ts, ref)) continue;
                            sxv.push_back((t.box.x + t.box.width * 0.5f) -
                                          (ref.x + ref.width * 0.5f));
                            syv.push_back((t.box.y + t.box.height * 0.5f) -
                                          (ref.y + ref.height * 0.5f));
                        }
                        if (!sxv.empty()) {
                            shift.x = median(sxv);
                            shift.y = median(syv);
                        }
                    }
                    PreviewTrack nt;
                    nt.box = cv::Rect2f(db.x + shift.x, db.y + shift.y,
                                        db.width, db.height);
                    clamp_box(nt.box);
                    nt.proto = d;
                    nt.last_match_ms = now;
                    nt.last_det_ts = dets_ts;
                    nt.pts = make_points(nt.box);
                    nt.hist.emplace_back(dets_ts, db);
                    nt.hist.emplace_back(now, nt.box);
                    preview_tracks_.push_back(std::move(nt));
                    used.push_back(1);
                }
            }
            // The attribute classifier can miss one pass on a far/small
            // person while the person is still walking inside the ROI.  Use
            // the stable full-frame person boxes as an anchor: keep the label
            // track if a person still overlaps it (classifier miss), and kill
            // it on this very snapshot if no person is there (the person left
            // the scene, so the box would otherwise become the edge ghost).
            {
                for (size_t i = 0; i < preview_tracks_.size(); ++i) {
                    if (used[i]) continue;
                    auto& t = preview_tracks_[i];
                    // An empty snapshot (no attribute hit and no person) is not
                    // evidence that the person left; only the time-based grace
                    // above may retire the track.
                    if (person_boxes.empty()) continue;
                    cv::Rect2f ref = t.box;
                    hist_at(t, dets_ts, ref);
                    int best_pb = -1;
                    float best_score = -1e9f;
                    for (size_t pi = 0; pi < person_boxes.size(); ++pi) {
                        auto& pb = person_boxes[pi];
                        float ix1 = std::max(pb.x, ref.x);
                        float iy1 = std::max(pb.y, ref.y);
                        float ix2 = std::min(pb.x + pb.width, ref.x + ref.width);
                        float iy2 = std::min(pb.y + pb.height, ref.y + ref.height);
                        float inter = std::max(0.0f, ix2 - ix1) * std::max(0.0f, iy2 - iy1);
                        float uni = pb.width * pb.height + ref.width * ref.height - inter;
                        float iou = uni > 0 ? inter / uni : 0.0f;
                        float dcx = (pb.x + pb.width * 0.5f) -
                                    (ref.x + ref.width * 0.5f);
                        float dcy = (pb.y + pb.height * 0.5f) -
                                    (ref.y + ref.height * 0.5f);
                        float diag = std::sqrt(ref.width * ref.width +
                                               ref.height * ref.height);
                        float cdist = diag > 1.0f
                                          ? std::sqrt(dcx * dcx + dcy * dcy) / diag
                                          : 0.0f;
                        if (iou < 0.15f && cdist > 0.55f) continue;
                        float score = iou - 0.1f * cdist;
                        if (score > best_score) {
                            best_score = score;
                            best_pb = static_cast<int>(pi);
                        }
                    }
                    if (best_pb < 0) {
                        // No person overlaps this label box in this snapshot.
                        // One empty/false-negative pass must not blank the
                        // box (that is what made labels blink at 1~2 Hz once
                        // detection ran at 5 Hz); give the anchor a short
                        // grace, then drop it so a person who really left does
                        // not leave an edge ghost behind.
                        int64_t base = t.last_person_ms > 0 ? t.last_person_ms
                                                            : t.last_match_ms;
                        if (dets_ts - base > person_grace_ms_) t.dead = true;
                        continue;
                    }
                    t.last_person_ms = dets_ts;
                    // The attribute classifier missed this snapshot, but a
                    // full-frame person is still there.  Snap the label onto
                    // that person's pose on the detection frame.  Applying a
                    // delta from the historical pose would preserve any drift
                    // that happened after that frame (the old box would stay
                    // on the empty aisle while the person walked right).
                    auto& pb = person_boxes[best_pb];
                    t.box = pb;
                    clamp_box(t.box);
                    t.pts = make_points(t.box);
                }
                size_t w = 0;
                for (size_t i = 0; i < preview_tracks_.size(); ++i) {
                    if (preview_tracks_[i].dead) continue;
                    if (w != i) preview_tracks_[w] = std::move(preview_tracks_[i]);
                    ++w;
                }
                preview_tracks_.resize(w);
            }
            preview_last_det_ts_ = dets_ts;
        }
        // Output one Detection per live track.  The ROI test is applied to the
        // *current* tracked centre on every preview frame, so a person who
        // crosses the green line loses the box on that frame (not 1s later).
        // Several algorithms can hit the same person (helmet + vest + life
        // jacket).  Production stacks those labels on ONE box; without merging
        // the tracks, each algorithm drew its own slightly different rectangle
        // and the preview showed nested/offset boxes ("标签乱飞").
        struct Cluster {
            cv::Rect2f box;
            std::vector<size_t> members;
        };
        std::vector<Cluster> clusters;
        for (size_t i = 0; i < preview_tracks_.size(); ++i) {
            auto& t = preview_tracks_[i];
            if (now - t.last_match_ms > stale_limit) continue;
            if (!center_in_roi(t.box)) continue;
            int hit = -1;
            for (size_t c = 0; c < clusters.size(); ++c) {
                auto& a = clusters[c].box;
                auto& b = t.box;
                float ix1 = std::max(a.x, b.x), iy1 = std::max(a.y, b.y);
                float ix2 = std::min(a.x + a.width, b.x + b.width);
                float iy2 = std::min(a.y + a.height, b.y + b.height);
                float inter = std::max(0.0f, ix2 - ix1) * std::max(0.0f, iy2 - iy1);
                float uni = a.width * a.height + b.width * b.height - inter;
                if (uni > 0 && inter / uni >= 0.45f) { hit = static_cast<int>(c); break; }
            }
            if (hit < 0) {
                clusters.push_back({t.box, {i}});
            } else {
                auto& c = clusters[hit];
                c.members.push_back(i);
                // Keep the largest rectangle: the person box covers every
                // algorithm's crop, so the stacked labels sit on one full box.
                if (t.box.width * t.box.height > c.box.width * c.box.height)
                    c.box = t.box;
            }
        }
        std::vector<Detection> out;
        for (auto& c : clusters) {
            bool any_confirmed = false;
            for (size_t idx : c.members)
                if (preview_tracks_[idx].proto.confirmed) any_confirmed = true;
            // One box, one state: if any algorithm confirmed the target, draw
            // the confirmed labels only.  Otherwise draw a single blue
            // countdown (the most advanced one), not one per algorithm — the
            // overlapping "3s"/"5s" digits came from emitting every member.
            size_t pending_pick = c.members.front();
            for (size_t idx : c.members) {
                auto& t = preview_tracks_[idx];
                if (t.proto.countdown_s < preview_tracks_[pending_pick].proto.countdown_s)
                    pending_pick = idx;
            }
            auto emit = [&](size_t idx) {
                auto& t = preview_tracks_[idx];
                Detection d = t.proto;
                d.x1 = c.box.x / sx;
                d.y1 = c.box.y / sy;
                d.x2 = std::min(static_cast<float>(frame.width()),
                                static_cast<float>((c.box.x + c.box.width) / sx));
                d.y2 = std::min(static_cast<float>(frame.height()),
                                static_cast<float>((c.box.y + c.box.height) / sy));
                out.push_back(std::move(d));
            };
            if (!any_confirmed) {
                emit(pending_pick);
                continue;
            }
            for (size_t idx : c.members)
                if (preview_tracks_[idx].proto.confirmed) emit(idx);
        }
        preview_prev_gray_ = gray;
        preview_prev_ts_ = now;
        return out;
    }
    void maybe_preview(sail::BMImage& frame, sail::Handle& handle,
                       sail::Bmcv& bmcv, int64_t now) {
        if (no_preview_) return;
        bool want_single = want_single_ ? want_single_() : true;
        bool want_tile = want_tile_ ? want_tile_() : false;
        ++pv_calls_;
        if (want_single) ++pv_want_single_;
        if (profiling() && want_single && now - last_pv_stats_ms_ >= 5000) {
            last_pv_stats_ms_ = now;
            log_info(cfg_.task_id + " pv stats calls=" +
                     std::to_string(pv_calls_) + " want_single=" +
                     std::to_string(pv_want_single_) + " due=" +
                     std::to_string(pv_due_) + " busy_skip=" +
                     std::to_string(pv_busy_skip_) + " rendered=" +
                     std::to_string(pv_rendered_) + " tokens=" +
                     std::to_string(tokens_) + " (5s window)");
            pv_calls_ = pv_want_single_ = pv_due_ = pv_busy_skip_ = pv_rendered_ = 0;
        }
        bool forced_area = force_area_.exchange(false);
        if (forced_area) {
            try {
                Size2 sz = preview_target(frame.width(), frame.height());
                auto raw = render_preview_fast(frame, bmcv, handle, sz.w, sz.h, {}, false, false);
                if (!raw.empty()) {
                    std::lock_guard<std::mutex> lk(area_jpeg_mutex_);
                    latest_area_jpeg_ =
                        std::make_shared<std::vector<unsigned char>>(raw);
                    last_area_ms_ = now;
                }
            } catch (const std::exception& e) {
                log_warn(cfg_.task_id + " area raw render: " + e.what());
            }
        }
        if (!want_single && !want_tile) return;
        // The decode thread no longer takes a "busy" gate: it writes a free
        // buffer (see the three-buffer coalescing block below) and publishes it
        // as pending.  That way a burst of camera frames is coalesced into the
        // newest one instead of being dropped while the worker renders.
        // Single-channel and merge tiles have separate budgets: a 3x3 merge
        // asks nine tasks for a tile on every frame, and those tile encodes
        // compete with inference for the single shared JPU/VPU.  Rendering
        // tiles at a slightly lower rate keeps the merge wall clock realtime
        // without touching the single-channel 10fps path.
        bool due_single = want_single && preview_due(now, false);
        if (want_single) last_single_want_ms_ = now;
        // While this task is watched in the single-channel view, keep its merge
        // tile alive but at a much lower rate.  The tile render (VPP resize +
        // convert + draw, ~20-90ms) and the single render (convert + draw +
        // JPEG ~40-220ms) share ONE preview worker; rendering the tile every
        // 100ms starved the single channel to ~2.5fps (measured 2026-12-11)
        // whenever the same task was also on an open merge wall.
        // 2026-12-14 (iteration 111): the merge tile is capped at 10 fps like the
        // single view.  The old 400 ms compromise kept the single channel smooth
        // while both views were open, but the product requirement is a 10 fps
        // merge wall.  The token buckets below still split the preview worker
        // fairly (each render instance is one bucket slot).
        const int64_t tile_budget = 0;
        bool due_tile = want_tile && preview_due(now, true, tile_budget);
        // Do NOT drop the tile just because the single is due.  With the single
        // budget capped at 15fps and the worker rendering ~13fps, the token
        // bucket stays full and the single is due on almost every frame; the
        // old "single wins" rule therefore froze this task's merge tile for as
        // long as anyone watched its single channel (observed: tile 10s stale
        // after switching back, 2026-12-11).  The throttled tile budget above
        // (<=2.5fps) already keeps the tile's share of the worker small.
        if (!due_single && !due_tile) {
            preview_busy_ = false;
            return;
        }
        if (due_single) ++pv_due_;
        want_single = due_single;
        want_tile = due_tile;
        std::vector<Detection> dets;
        std::vector<Detection> persons;
        int64_t selected_ts = 0;
        size_t pv_dets = 0, pv_persons = 0;
        int64_t pv_age = 0;
        {
            std::lock_guard<std::mutex> lk(det_mutex_);
            // Render boxes that belong to a frame no newer than the preview
            // frame.  The inference thread can finish a newer frame first;
            // applying its boxes to an older preview frame makes the boxes
            // jump/lead the person.  Prefer the newest snapshot at/before the
            // preview timestamp, then extrapolate to `now`.
            dets = dets_;
            persons = dets_persons_;
            selected_ts = dets_ms_;
            for (auto it = dets_history_.rbegin(); it != dets_history_.rend(); ++it) {
                if (it->ts <= now + 30) {
                    dets = it->dets;
                    persons = it->persons;
                    selected_ts = it->ts;
                    break;
                }
            }
            int64_t age = now - selected_ts;
            // If inference has completely stalled there is no frame-bound
            // evidence left for these boxes; hide them instead of drawing a
            // stale ghost.  Normal gaps are bridged by the frame tracker.
            // The cutoff must cover a full inference round: a 2560 task with
            // V3 (two crops/person) + vest + boat + behaviour takes ~4 s per
            // round, and the old 1500 ms limit hid EVERY box on those channels.
            if (age > 5000) {
                dets.clear();
                persons.clear();
            }
            pv_age = age;
            pv_dets = dets.size();
            pv_persons = persons.size();
            if (now - last_pvlog_ms_ >= 10000) {
                last_pvlog_ms_ = now;
                std::string first;
                for (auto& d : dets) {
                    first = " det=" + std::to_string((int)d.x1) + "," +
                            std::to_string((int)d.y1) + "," +
                            std::to_string((int)d.x2) + "," +
                            std::to_string((int)d.y2) +
                            " lbl=" + d.label +
                            " pend=" + (d.pending ? "1" : "0") +
                            " conf=" + (d.confirmed ? "1" : "0");
                    break;
                }
                log_info(cfg_.task_id + " preview dets=" + std::to_string(pv_dets) +
                         " persons=" + std::to_string(pv_persons) + " age=" +
                         std::to_string(pv_age) + first);
            }
        }
        if (profiling()) {
            const int64_t t = now_ms();
            if (t - last_prof_ms_ >= 2000) {
                last_prof_ms_ = t;
                log_info(cfg_.task_id + " preview dets=" + std::to_string(pv_dets) +
                         " persons=" + std::to_string(pv_persons) + " age=" +
                         std::to_string(pv_age) + " tracks=" +
                         std::to_string(preview_tracks_.size()));
            }
        }
        const int64_t pv_t0 = now_ms();
        // One scaled frame per preview tick: tracking, single preview and the
        // merge tile all work on it.  Production keeps a scaled frame per task
        // (DecodeInstance::requireScaled) for the same reason — resizing a 4K
        // frame three times per tick cost ~110ms for tracking + 30~270ms for
        // the render, which capped the preview at 2~3fps with 33 tasks.
        Size2 pvsz = preview_target(frame.width(), frame.height());
        // 2026-12-14 (iteration 114): a merge-only viewer needs just a 640x360
        // tile.  Scaling the 4K source to 1080p on the decode thread and then
        // again to 640x360 in the worker spent two VPP passes per tick (the
        // first one alone is 8.3 MP) and starved decoding, which is what made
        // 测试_3 stall for seconds and then replay in a burst.  Go straight to
        // the tile size when it is an integral divisor of the source.
        // Use the *demand* (is a single viewer connected at all), not this
        // tick's due flag: when the single render was not due on this tick the
        // hand-off was shrunk to the tile size and the single JPEG could only be
        // 640x360 afterwards (render never upscales) - measured on 测试_3 / 14K /
        // 25K while the merge wall was also open.
        const bool single_demand = want_single_ ? want_single_() : false;
        if (want_tile && !single_demand && tile_w_ > 0 && tile_h_ > 0 &&
            frame.width() % tile_w_ == 0 && frame.height() % tile_h_ == 0 &&
            (frame.width() != tile_w_ || frame.height() != tile_h_)) {
            pvsz = Size2{tile_w_, tile_h_};
        }
        // bmcv.vpp_resize on this SDK only produces correct pixels for an
        // integer downscale factor.  2560x1440 -> 1920x1080 (x0.75) came back
        // with a corrupted bottom band, while 2560x1440 -> 1280x720 and
        // 3840x2160 -> 1920x1080 were clean.  Scale with VPP only when the
        // ratio is integral; otherwise keep the source frame and let the CPU
        // resize inside render_jpeg / render_preview_fast do the scaling.
        const bool need_scale =
            (frame.width() != pvsz.w || frame.height() != pvsz.h);
        const bool integral_scale =
            pvsz.w > 0 && pvsz.h > 0 && frame.width() % pvsz.w == 0 &&
            frame.height() % pvsz.h == 0;
        const bool vpp_scale = need_scale && integral_scale;
        const float pv_scale =
            vpp_scale ? static_cast<float>(pvsz.w) / std::max(1, frame.width())
                      : 1.0f;
        // Local MP4 channels: hold the last target detections for a short while
        // when the newest snapshot has none.  V3 / behaviour run on their own
        // cadence (every 2nd-3rd base round), so without a hold the red/blue
        // label blinks off between rounds.  This is a pure box hold (no BM copy,
        // no optical flow) - the reference renders its 3 Hz boxes the same way.
        if (want_single) {
            bool has_target = false;
            for (auto& d : dets)
                if (d.target || d.pending || d.confirmed) has_target = true;
            bool held_target = false;
            for (auto& d : last_file_dets_)
                if (d.target || d.pending || d.confirmed) held_target = true;
            if (!has_target && held_target && now - last_file_dets_ms_ < 1500) {
                for (auto& d : last_file_dets_)
                    if (d.target || d.pending || d.confirmed) dets.push_back(d);
            } else if (has_target) {
                last_file_dets_ = dets;
                last_file_dets_ms_ = now;
            }
        }
        for (auto& d : dets) {
            d.x1 *= pv_scale;
            d.y1 *= pv_scale;
            d.x2 *= pv_scale;
            d.y2 *= pv_scale;
            // The optional V3 draw box must be scaled with the detection,
            // otherwise it is drawn in source-frame coordinates on the
            // half-size preview (2x offset -> outside the picture).
            if (d.has_draw_box) {
                d.db_x1 *= pv_scale;
                d.db_y1 *= pv_scale;
                d.db_x2 *= pv_scale;
                d.db_y2 *= pv_scale;
            }
        }
        for (auto& d : persons) {
            d.x1 *= pv_scale;
            d.y1 *= pv_scale;
            d.x2 *= pv_scale;
            d.y2 *= pv_scale;
        }
        // Reuse one preview frame per task: production keeps pooled frames and
        // a fresh BMImage per tick churned the BM allocator.
        const int pw = vpp_scale ? pvsz.w : frame.width();
        const int ph = vpp_scale ? pvsz.h : frame.height();
        int hand_idx = -1;
        try {
            if (preview_img_w_ != pw || preview_img_h_ != ph) {
                for (int i = 0; i < 3; ++i)
                    preview_buf_[i] = sail::BMImage(handle, ph, pw, frame.format(),
                                                    DATA_TYPE_EXT_1N_BYTE);
                preview_img_w_ = pw;
                preview_img_h_ = ph;
                preview_write_idx_ = 0;
            }
            // THREE-BUFFER COALESCING (iteration 99).  The decode thread must
            // not drop a frame just because the worker is busy: an RTSP camera
            // delivers frames in bursts (e.g. 10 frames in ~40 ms, then a
            // pause), and the old "busy -> return" gate rendered at most one
            // frame per burst (~4 fps) although the worker only needs ~35 ms
            // per frame.  Now:
            //   - a buffer that is neither being rendered nor pending is free;
            //   - the pending pointer is published only after the VPP write,
            //     so the worker never reads a half-written frame;
            //   - no free buffer -> this frame is dropped (worst case = old
            //     behaviour).
            int fi = -1;
            {
                std::lock_guard<std::mutex> lk(preview_mu_);
                for (int k = 0; k < 3; ++k) {
                    const int i = (preview_write_idx_ + k) % 3;
                    if (i == preview_reading_idx_ || i == preview_pending_idx_) continue;
                    fi = i;
                    break;
                }
            }
            if (fi < 0) {
                ++pv_busy_skip_;  // no free preview buffer
                return;
            }
            sail::BMImage& write_buf = preview_buf_[fi];
            if (vpp_scale) {
                if (bmcv.vpp_resize(frame, write_buf, pvsz.w, pvsz.h,
                                    bmcv_resize_algorithm::BMCV_INTER_LINEAR) != 0)
                    return;
            } else if (bmcv.image_copy_to(frame, write_buf, 0, 0) != 0) {
                return;
            }
            preview_write_idx_ = (fi + 1) % 3;
            preview_hand_ptr_ = &write_buf;
            hand_idx = fi;
        } catch (const std::exception& e) {
            log_warn(cfg_.task_id + " preview scale: " + std::string(e.what()));
            return;
        }
        // LK tracking only pays off on the large single-channel picture.  A
        // merge tile is 640x360 (about 426x240 on screen): the boxes from the
        // latest detection snapshot are within a few pixels of the tracked
        // position, the difference is invisible, and tracking costs a VPP
        // resize + BGR convert + two LK passes per task per tick (27~51 ms
        // measured) competing with decoding and JPEG for the same VPU/VPP.
        // Merge-only viewers therefore draw the raw snapshot boxes; the
        // single-channel viewer keeps the frame-accurate tracker.
        if (!want_single && !preview_tracks_.empty()) preview_tracks_.clear();
        std::vector<Detection> base_persons = persons;
        // Tracking costs 100+ ms per tick with many boxes, so it is only run
        // for the single-channel view; merge tiles rely on the short target-box
        // hold below (raw 3 Hz snapshots made their boxes flip red<->blue,
        // 2026-12-07).
        //
        // 2026-12-09: for local MP4 channels the tracker still runs (it holds a
        // 3 Hz V3 label between rounds) but its LK flow passes are skipped
        // inside track_preview_boxes - see the note there.
        // 2026-12-11: LK optical flow on the decode thread measured 236~264 ms
        // per frame for a 2560x1440 live camera (VPP resize 2560->1280 + BGR
        // convert + full-frame clone to CPU + cvtColor + LK), which throttled
        // the decode loop from 25 fps to 4 fps as soon as a browser watched the
        // single channel - the "切到任务通道就卡顿" report.  The reference
        // (aibox-model-web) has no optical flow at all: it draws the 3 Hz
        // detection boxes and holds them.  Keep LK behind an env flag for
        // experiments and default to the reference behaviour.
        const bool preview_lk = std::getenv("AIDETECT_PREVIEW_LK") != nullptr;
        if (preview_lk && want_single && !file_source_ &&
            (!dets.empty() || !persons.empty() || !preview_tracks_.empty())) {
            // Match the halving rule inside track_preview_boxes so the pooled
            // scratch image is exactly the size it will resize into.
            const int fw0 = preview_hand_ptr_ ? preview_hand_ptr_->width() : pvsz.w;
            const int fh0 = preview_hand_ptr_ ? preview_hand_ptr_->height() : pvsz.h;
            int tw0 = fw0;
            while (tw0 > 1280 && tw0 % 2 == 0) tw0 /= 2;
            int th0 = static_cast<int>(std::lround(
                fh0 * static_cast<double>(tw0) / std::max(1, fw0)));
            tw0 &= ~1;
            th0 &= ~1;
            if (tw0 < 2) tw0 = 2;
            if (th0 < 2) th0 = 2;
            if (track_img_w_ != tw0 || track_img_h_ != th0) {
                track_img_ = sail::BMImage(handle, th0, tw0, preview_hand_ptr_ ? preview_hand_ptr_->format() : frame.format(),
                                           DATA_TYPE_EXT_1N_BYTE);
                track_img_w_ = tw0;
                track_img_h_ = th0;
            }
            // LK costs up to ~85 ms on a busy scene; run it at most every
            // 120 ms and reuse the last tracked set in between (detection is
            // only ~3 Hz).  Running it on every 15 fps tick is what kept the
            // single view at ~7 fps while the merge wall stayed smooth.
            if (tracked_out_.empty() || now - tracked_ms_ >= 120) {
                dets = track_preview_boxes(*preview_hand_ptr_, track_img_, bmcv,
                                           std::move(dets), std::move(persons),
                                           selected_ts, now);
                tracked_out_ = dets;
                tracked_ms_ = now;
            } else {
                dets = tracked_out_;
            }
        }
        {
            // Draw the base person/head boxes as blue target boxes, like the
            // production live view (single channel and merge tiles both).  They
            // are appended after tracking so they never take part in the
            // alarm-label association, and inserted at the front so a confirmed
            // (red) attribute box is drawn on top.
            std::vector<Detection> base_boxes;
            base_boxes.reserve(base_persons.size());
            for (auto& p : base_persons) {
                // No extra shape gate: the reference draws every person above
                // people_conf (it already applied the 20x20/aspect/area filter
                // to the detector output).  The old 0.8-score gate hid the very
                // workers the aligned threshold now admits.
                Detection b = p;
                b.base_person = true;
                b.target = false;
                b.pending = false;
                b.confirmed = false;
                b.countdown_s = 0;
                b.label.clear();
                base_boxes.push_back(std::move(b));
            }
            dets.insert(dets.begin(), base_boxes.begin(), base_boxes.end());
        }
        // Keep the last target box set for a short hold so a missing target
        // snapshot does not drop the red box (the base-person detection only
        // gives a blue box, so the same person flipped red<->blue between
        // snapshots).  Only the merge tiles need this; the single view has its
        // own tracker.
        if (want_tile) {
            bool has_target = false;
            for (auto& d : dets)
                if (d.target || d.pending || d.confirmed) has_target = true;
            bool held_target = false;
            for (auto& d : last_tile_dets_)
                if (d.target || d.pending || d.confirmed) held_target = true;
            if (!has_target && held_target && now - last_tile_dets_ms_ < 2000) {
                for (auto& d : last_tile_dets_)
                    if (d.target || d.pending || d.confirmed) dets.push_back(d);
            } else if (has_target) {
                last_tile_dets_ = dets;
                last_tile_dets_ms_ = now;
            }
        }
        const int64_t pv_t_track = now_ms();
        try {
            {
                std::lock_guard<std::mutex> lk(preview_mu_);
                preview_frame_ptr_ = preview_hand_ptr_;
                preview_pending_idx_ = hand_idx;
                preview_dets_ = std::move(dets);
                preview_want_single_ = want_single;
                preview_want_tile_ = want_tile;
                preview_has_work_ = true;
            }
            preview_cv_.notify_one();
            dbg_track_ms_ = pv_t_track - pv_t0;
            if (profiling() && pv_t_track - last_pvprof_ms_ >= 2000) {
                last_pvprof_ms_ = pv_t_track;
                log_info(cfg_.task_id + " preview path track_ms=" +
                         std::to_string(pv_t_track - pv_t0) + " out=" +
                         std::to_string(pvsz.w) + "x" + std::to_string(pvsz.h) +
                         " src=" + std::to_string(frame.width()) + "x" +
                         std::to_string(frame.height()));
            }
        } catch (const std::exception& e) {
            preview_busy_ = false;
            log_error(cfg_.task_id + " preview queue: " + e.what());
        }
    }
    // 2026-12-14 (iteration 114): fixed-rate preview publisher.  The decode /
    // render side may stall (4K HEVC decodes at ~5 fps and the VPU is shared by
    // 12 tasks); the browser must still receive frames on a constant 100 ms
    // clock, exactly like the production box (its 4K channel is 2.0 fps with
    // p50=463 ms / p90=649 ms and no bursts).  The pacer always sends the newest
    // rendered JPEG, so a stall shows as a held frame, never as "stop then
    // fast-forward".
    void pub_loop() {
        int interval = 100;
        if (const char* v = std::getenv("AIDETECT_PUB_INTERVAL_MS"))
            interval = std::max(20, std::atoi(v));
        while (!stop_) {
            // Match a slow channel: 4K HEVC decodes at ~4 fps here, so repeating
            // its frame 10x/s would be "fake 10 fps".  Pacing at the measured
            // render interval keeps the stream even AND honest (source < 10 fps
            // -> follow the source).
            // Quantise to 50 ms steps with hysteresis: the measured render gap
            // wobbles (4K frames vary 100-400 ms), and re-deriving the interval on
            // every tick made the cadence alternate between 100 and 250 ms.
            const double dt = render_dt_ms_;
            if (dt > 0.0) {
                const double target = std::min(1000.0, std::max<double>(interval, dt));
                if (pub_interval_ms_ <= 0.0 ||
                    target > pub_interval_ms_ * 1.4 || target < pub_interval_ms_ * 0.7) {
                    pub_interval_ms_ =
                        std::round(target / 50.0) * 50.0;
                }
            }
            const int eff = pub_interval_ms_ > 0.0
                                ? static_cast<int>(pub_interval_ms_)
                                : interval;
            std::this_thread::sleep_for(std::chrono::milliseconds(eff));
            if (stop_) break;
            const int64_t now = now_ms();
            // Ask the hub whether a single-channel viewer is actually connected
            // (the decode-side flag goes stale as soon as a 4K channel stalls
            // for a few seconds, which stopped the pacer exactly when it was
            // needed most).
            if (want_single_ && !want_single_()) continue;
            std::shared_ptr<std::vector<unsigned char>> jpeg;
            {
                std::lock_guard<std::mutex> lk(jpeg_mutex_);
                jpeg = latest_jpeg_;
            }
            if (!jpeg || jpeg->empty()) continue;
            if (single_cb_) single_cb_(cfg_.task_id, *jpeg);
            last_single_pub_ms_ = now;
            ++pub_sends_;
        }
    }
    void preview_loop() {
        sail::Handle handle(0);
        sail::Bmcv bmcv(handle);
        while (!stop_) {
            sail::BMImage* frame = nullptr;
            std::vector<Detection> dets;
            bool want_single = false, want_tile = false;
            {
                std::unique_lock<std::mutex> lk(preview_mu_);
                preview_cv_.wait_for(lk, std::chrono::milliseconds(500),
                                     [this] { return stop_ || preview_has_work_; });
                if (stop_) break;
                if (!preview_has_work_ || !preview_frame_ptr_) continue;
                frame = preview_frame_ptr_;
                dets = preview_dets_;
                preview_dets_.clear();
                want_single = preview_want_single_;
                want_tile = preview_want_tile_;
                preview_has_work_ = false;
                preview_reading_idx_ = preview_pending_idx_;
                preview_pending_idx_ = -1;
            }
            const int64_t w_take = now_ms();
            pv_w_tile_ = 0;
            pv_w_single_ = 0;
            try {
            if (!frame) continue;
                if (want_tile) {
                    ++pv_w_tile_;
                    const int64_t t_tile0 = now_ms();
                    if (tile_bm_cb_) {
                        // Production path: hand the BGR tile to the merge so it
                        // can be copied on the device; no JPEG encode/decode.
                        sail::BMImage* bm =
                            render_tile_bm(*frame, bmcv, handle, dets);
                        dbg_tile_ms_ = now_ms() - t_tile0;
                        if (bm) {
                            ++tile_renders_;
                            tile_bm_cb_(group_, slot_, *bm, bmcv);
                        }
                    } else {
                        auto jpeg = render_tile_fast(*frame, bmcv, handle, dets);
                        dbg_tile_ms_ = now_ms() - t_tile0;
                        if (!jpeg.empty() && tile_cb_) {
                            ++tile_renders_;
                            tile_cb_(cfg_.task_id, group_, slot_, jpeg);
                        }
                    }
                }
                if (want_single) {
                    ++pv_w_single_;
                    const int64_t pv_render_t0 = now_ms();
                    Size2 sz = preview_target(frame->width(), frame->height());
                    // Always the device path: it draws pending (blue) and
                    // confirmed (red) plates on the VPU/JPU.  The old rule sent
                    // every "pending" frame through render_jpeg (CPU toMAT +
                    // libjpeg at quality 95), which increased the JS payload
                    // ~40% and cut the preview rate for the whole 5 s
                    // countdown - the "mp4 卡顿" symptom.
                    auto jpeg = render_preview_fast(*frame, bmcv, handle, sz.w, sz.h, dets);
                    if (!jpeg.empty()) {
                        {
                            std::lock_guard<std::mutex> lk(jpeg_mutex_);
                            latest_jpeg_ = std::make_shared<std::vector<unsigned char>>(jpeg);
                        }
                        last_area_ms_ = now_ms();
                        dbg_single_ms_ = now_ms() - pv_render_t0;
                        ++single_renders_;
                        ++pv_rendered_;
                        // 2026-12-14 (iteration 114): publishing is done by the
                        // 100 ms pacer (pub_loop) so the frame cadence the
                        // browser sees stays constant even when a 4K channel
                        // decodes slower than the timer.  Publishing here as well
                        // made two frames leave within one tick.
                        last_single_pub_ms_ = 0;
                        // Track how often this channel can actually render so the
                        // pacer can match a slow source instead of repeating the
                        // same picture (production's 4K channel runs at ~2 fps).
                        {
                            const int64_t nowr = now_ms();
                            if (last_render_ms_ > 0 && nowr > last_render_ms_) {
                                const double dt = static_cast<double>(nowr - last_render_ms_);
                                render_dt_ms_ = render_dt_ms_ > 0
                                                    ? render_dt_ms_ * 0.9 + dt * 0.1
                                                    : dt;
                            }
                            last_render_ms_ = nowr;
                        }
                        if (profiling() && now_ms() - pv_render_t0 > 0) {
                            log_info(cfg_.task_id + " preview render_ms=" +
                                     std::to_string(now_ms() - pv_render_t0) +
                                     " out=" + std::to_string(sz.w) + "x" +
                                     std::to_string(sz.h));
                        }
                    }
                }
            } catch (const std::exception& e) {
                log_error(cfg_.task_id + " preview worker: " + e.what());
            }
            {
                const int64_t w_done = now_ms();
                {
                    std::lock_guard<std::mutex> lk(preview_mu_);
                    preview_reading_idx_ = -1;
                }
                pv_w_items_++;
                pv_w_busy_ms_ += w_done - w_take;
                pv_w_tile_n_ += pv_w_tile_;
                pv_w_single_n_ += pv_w_single_;
                if (profiling() && want_single && w_done - last_pv_w_stats_ >= 5000) {
                    last_pv_w_stats_ = w_done;
                    log_info(cfg_.task_id + " pv worker items=" +
                             std::to_string(pv_w_items_) + " busy_ms=" +
                             std::to_string(pv_w_busy_ms_) + " tile=" +
                             std::to_string(pv_w_tile_n_) + " single=" +
                             std::to_string(pv_w_single_n_));
                    pv_w_items_ = 0; pv_w_busy_ms_ = 0;
                    pv_w_tile_n_ = 0; pv_w_single_n_ = 0;
                }
            }
            preview_busy_ = false;
        }
        preview_busy_ = false;
    }
    // Low-resolution merge tile rendered directly on the device: VPP resize,
    // bmcv rectangles and the task OSD plate, with NO JPEG encode.  The caller
    // copies the returned BGR tile straight into the merge canvas
    // (Aggregator::update_frame), which mirrors production's
    // MergeInstance::onChannelImageArrived and is why a merged frame now costs
    // one JPEG encode instead of nine decodes + nine encodes.  Measured before
    // the change (2026-12-01): tile render 3.0~4.7 s, merge 1.1 fps.
    sail::BMImage* render_tile_bm(sail::BMImage& frame, sail::Bmcv& bmcv,
                                  sail::Handle& handle,
                                  const std::vector<Detection>& dets) {
        const int tw = tile_w_, th = tile_h_;
        if (frame.width() <= 0 || frame.height() <= 0) return nullptr;
        const float sx = static_cast<float>(tw) / frame.width();
        const float sy = static_cast<float>(th) / frame.height();
        try {
            if (tile_img_w_ != tw || tile_img_h_ != th) {
                tile_img_ = sail::BMImage(handle, th, tw, frame.format(),
                                          DATA_TYPE_EXT_1N_BYTE);
                tile_img_w_ = tw;
                tile_img_h_ = th;
            }
            if (bmcv.vpp_resize(frame, tile_img_, tw, th,
                                bmcv_resize_algorithm::BMCV_INTER_LINEAR) != 0)
                return nullptr;
            // Reuse one BGR tile buffer: a fresh BMImage per tile churned the
            // dma-buf allocator and this runs at ~8 Hz per watched task.
            if (tile_bgr_w_ != tw || tile_bgr_h_ != th) {
                tile_bgr_ = sail::BMImage(handle, th, tw, FORMAT_BGR_PACKED,
                                          DATA_TYPE_EXT_1N_BYTE);
                tile_bgr_w_ = tw;
                tile_bgr_h_ = th;
            }
            if (bmcv.vpp_convert_format(tile_img_, tile_bgr_) != 0) {
                // Older SDK builds only support the allocating overload.
                tile_bgr_ = bmcv.vpp_convert_format(tile_img_, FORMAT_BGR_PACKED);
                if (tile_bgr_.width() <= 0 || tile_bgr_.height() <= 0)
                    return nullptr;
                tile_bgr_w_ = tw;
                tile_bgr_h_ = th;
            }
            draw_roi_bm(bmcv, tile_bgr_, tw, th);
            for (auto& d : dets) {
                if (!d.target && !d.pending && !d.confirmed && !d.base_person) continue;
                if (d.base_person) {
                    bool covered = false;
                    for (auto& o : dets) {
                        if (o.base_person) continue;
                        if (!o.pending && !o.confirmed && !o.target) continue;
                        if (det_draw_iou(d, o) > 0.4f) { covered = true; break; }
                    }
                    if (covered) continue;
                }
                float rdx1, rdy1, rdx2, rdy2;
                det_draw_bounds(d, rdx1, rdy1, rdx2, rdy2);
                int x = static_cast<int>(rdx1 * sx);
                int y = static_cast<int>(rdy1 * sy);
                int w = static_cast<int>((rdx2 - rdx1) * sx);
                int h = static_cast<int>((rdy2 - rdy1) * sy);
                if (w < 1) w = 1;
                if (h < 1) h = 1;
                if (x < 0) x = 0;
                if (y < 0) y = 0;
                if (x >= tw) x = tw - 1;
                if (y >= th) y = th - 1;
                if (x + w > tw) w = tw - x;
                if (y + h > th) h = th - y;
                std::tuple<int, int, int> color =
                    (d.base_person || d.pending)
                        ? std::make_tuple(255, 0, 0)
                        : (d.target ? std::make_tuple(0, 0, 255) : std::make_tuple(0, 255, 0));
                bmcv.rectangle(tile_bgr_, x, y, w, h, color, 2);
            }
            {
                std::lock_guard<std::mutex> font_lock(font_mutex());
                auto bar = task_bar_bm(tw, th);
                if (bar && bar->width() > 0 && bar->height() > 0)
                    bmcv.image_copy_to(*bar, tile_bgr_, tw - bar->width(), 0);
            }
            return &tile_bgr_;
        } catch (const std::exception& e) {
            log_warn(cfg_.task_id + " tile render: " + std::string(e.what()));
        }
        return nullptr;
    }
    // JPEG fallback, used only when no canvas consumer is wired.
    std::vector<unsigned char> render_tile_fast(sail::BMImage& frame, sail::Bmcv& bmcv,
                                                sail::Handle& handle,
                                                const std::vector<Detection>& dets) {
        sail::BMImage* bm = render_tile_bm(frame, bmcv, handle, dets);
        if (!bm) return render_jpeg(frame, bmcv, tile_w_, tile_h_, dets);
        std::vector<unsigned char> buf;
        {
            std::lock_guard<std::mutex> lk(jpeg_hw_mutex());
            std::string ext = ".jpg";
            if (!bmcv.imencode(ext, *bm, buf)) buf.clear();
        }
        if (!buf.empty() && jpeg_markers_ok(buf)) return buf;
        if (!buf.empty()) {
            log_warn(cfg_.task_id + " jpeg truncated, keep previous frame");
            buf.clear();
        }
        return buf;
    }
    // Single-channel preview: VPP downscale (never upscale) + JPU JPEG. Labels
    // reuse the same pre-rendered Chinese plates as the alarm images, copied on
    // the device, so no CPU Mat round-trip is needed at 10fps.
    std::shared_ptr<sail::BMImage> plate_bm(const std::string& label, int target_h) {
        auto src = label_plates_.find(label);
        if (src == label_plates_.end() || src->second.empty()) return nullptr;
        std::string key = label + "#" + std::to_string(target_h);
        auto it = plate_cache_.find(key);
        if (it != plate_cache_.end()) return it->second;
        double s = std::min(1.0, static_cast<double>(target_h) / 1080.0);
        cv::Mat m;
        if (s < 0.999) {
            int w = std::max(8, static_cast<int>(src->second.cols * s));
            int h = std::max(8, static_cast<int>(src->second.rows * s));
            cv::resize(src->second, m, cv::Size(w, h));
        } else {
            m = src->second;
        }
        auto bm = std::make_shared<sail::BMImage>(sail::Bmcv::mat_to_bm_image(m));
        plate_cache_[key] = bm;
        return bm;
    }
    // Blue variant of a pre-rendered plate: the reference draws pending labels
    // and behaviour part labels (手拿烟/手机/拨打) with a blue background, and
    // only confirmed labels with a red one.  Recolour once per label+size.
    std::shared_ptr<sail::BMImage> blue_plate_bm(const std::string& label, int target_h) {
        auto src = label_plates_.find(label);
        if (src == label_plates_.end() || src->second.empty()) return nullptr;
        std::string key = "B#" + label + "#" + std::to_string(target_h);
        auto it = plate_cache_.find(key);
        if (it != plate_cache_.end()) return it->second;
        double s = std::min(1.0, static_cast<double>(target_h) / 1080.0);
        cv::Mat m = src->second;
        if (s < 0.999) {
            cv::Mat r;
            cv::resize(m, r, cv::Size(std::max(8, static_cast<int>(m.cols * s)),
                                      std::max(8, static_cast<int>(m.rows * s))));
            m = r;
        }
        cv::Mat blue = m.clone();
        for (int y = 0; y < blue.rows; ++y) {
            auto* row = blue.ptr<cv::Vec3b>(y);
            for (int x = 0; x < blue.cols; ++x) {
                cv::Vec3b& px = row[x];
                // BGR red background -> blue; keep the white glyphs.
                if (px[2] > 120 && px[1] < 120 && px[0] < 120) {
                    px[0] = 255;
                    px[1] = 0;
                    px[2] = 0;
                }
            }
        }
        auto bm = std::make_shared<sail::BMImage>(sail::Bmcv::mat_to_bm_image(blue));
        plate_cache_[key] = bm;
        return bm;
    }
    std::vector<unsigned char> render_preview_fast(sail::BMImage& frame, sail::Bmcv& bmcv,
                                                   sail::Handle& handle,
                                                   int tw, int th,
                                                   const std::vector<Detection>& dets,
                                                   bool with_task_bar = true,
                                                   bool with_roi = true) {
        if (frame.width() <= 0 || frame.height() <= 0) return {};
        float sx = static_cast<float>(tw) / frame.width();
        float sy = static_cast<float>(th) / frame.height();
        try {
            // maybe_preview already scaled the frame to preview_target(), so
            // resizing it to the same size again was one redundant VPP resize
            // per preview frame (~30-50 ms while 36 streams run).  Buffers are
            // pooled too: the old code allocated two BMImages (dma-buf) per
            // frame.  The ROI-editor area render (with_task_bar == false) runs
            // on the decode thread and keeps the allocating path so it cannot
            // race the preview worker over a pooled buffer.
            const bool pooled = with_task_bar;
            sail::BMImage local_scaled, local_bgr;
            sail::BMImage* bgr = nullptr;
            if (pooled) {
                const uint64_t pkey = (static_cast<uint64_t>(frame.format()) << 40) |
                                      (static_cast<uint64_t>(tw) << 20) |
                                      static_cast<uint64_t>(th);
                auto bit = pv_bgr_pool_.find(pkey);
                if (bit == pv_bgr_pool_.end()) {
                    bit = pv_bgr_pool_
                              .emplace(pkey, sail::BMImage(handle, th, tw,
                                                           FORMAT_BGR_PACKED,
                                                           DATA_TYPE_EXT_1N_BYTE))
                              .first;
                }
                sail::BMImage& bgr_img = bit->second;
                if (frame.width() == tw && frame.height() == th) {
                    if (bmcv.vpp_convert_format(frame, bgr_img) != 0) return {};
                } else {
                    auto sit = pv_scaled_pool_.find(pkey);
                    if (sit == pv_scaled_pool_.end()) {
                        sit = pv_scaled_pool_
                                  .emplace(pkey, sail::BMImage(handle, th, tw,
                                                               frame.format(),
                                                               DATA_TYPE_EXT_1N_BYTE))
                                  .first;
                    }
                    if (bmcv.vpp_resize(frame, sit->second, tw, th,
                                        bmcv_resize_algorithm::BMCV_INTER_LINEAR) != 0)
                        return {};
                    if (bmcv.vpp_convert_format(sit->second, bgr_img) != 0) return {};
                }
                bgr = &bgr_img;
            } else {
                if (frame.width() == tw && frame.height() == th) {
                    local_bgr = bmcv.vpp_convert_format(frame, FORMAT_BGR_PACKED);
                    bgr = &local_bgr;
                } else {
                    local_scaled = bmcv.vpp_resize(
                        frame, tw, th, bmcv_resize_algorithm::BMCV_INTER_LINEAR);
                    local_bgr = bmcv.vpp_convert_format(local_scaled, FORMAT_BGR_PACKED);
                    bgr = &local_bgr;
                }
            }
            if (with_roi) draw_roi_bm(bmcv, *bgr, tw, th);
            std::vector<std::tuple<int, int, int, int>> label_rects;
            auto draw_rect = [&](float bx1, float by1, float bx2, float by2,
                                 std::tuple<int, int, int> color, int thick) {
                int x = static_cast<int>(bx1 * sx);
                int y = static_cast<int>(by1 * sy);
                int w = static_cast<int>((bx2 - bx1) * sx);
                int h = static_cast<int>((by2 - by1) * sy);
                if (w < 1) w = 1;
                if (h < 1) h = 1;
                if (x < 0) x = 0;
                if (y < 0) y = 0;
                if (x >= tw) x = tw - 1;
                if (y >= th) y = th - 1;
                if (x + w > tw) w = tw - x;
                if (y + h > th) h = th - y;
                int rrc = bmcv.rectangle(*bgr, x, y, w, h, color, thick);
                if (rrc != 0 && !rect_warned_) {
                    log_warn(cfg_.task_id + " bmcv.rectangle rc=" + std::to_string(rrc));
                    rect_warned_ = true;
                }
            };
            auto draw_plate = [&](const std::string& text, int x, int y, bool blue) {
                auto plate = blue ? blue_plate_bm(text, th) : plate_bm(text, th);
                if (!plate) {
                    // Dynamic label ("未戴安全帽 3s") is not in labels.json:
                    // render it once and cache it, same as the static plates.
                    {
                        std::lock_guard<std::mutex> font_lock(font_mutex());
                        ensure_label_plate(text);
                    }
                    plate = blue ? blue_plate_bm(text, th) : plate_bm(text, th);
                }
                if (!plate) return;
                int px = std::max(0, std::min(x, tw - plate->width()));
                // First label bottom touches the box top; extra labels
                // stack vertically upward, matching production.
                int py = y - plate->height();
                for (int guard = 0; guard < 12; ++guard) {
                    bool hit = false;
                    for (auto& r : label_rects) {
                        int rx = std::get<0>(r), ry = std::get<1>(r);
                        int rw = std::get<2>(r), rh = std::get<3>(r);
                        if (px < rx + rw && px + plate->width() > rx &&
                            py < ry + rh && py + plate->height() > ry) {
                            hit = true;
                            break;
                        }
                    }
                    if (!hit) break;
                    py -= plate->height();
                }
                py = std::max(0, std::min(py, th - plate->height()));
                label_rects.emplace_back(px, py, plate->width(), plate->height());
                int crc = bmcv.image_copy_to(*plate, *bgr, px, py);
                if (crc != 0 && !plate_warned_) {
                    log_warn(cfg_.task_id + " plate copy rc=" + std::to_string(crc));
                    plate_warned_ = true;
                }
            };
            const std::tuple<int, int, int> kBlue(255, 0, 0);
            const std::tuple<int, int, int> kRed(0, 0, 255);
            for (auto& d : dets) {
                if (!d.target && !d.pending && !d.confirmed && !d.base_person) continue;
                if (d.base_person) {
                    bool covered = false;
                    for (auto& o : dets) {
                        if (o.base_person) continue;
                        if (!o.pending && !o.confirmed && !o.target) continue;
                        if (det_draw_iou(d, o) > 0.4f) { covered = true; break; }
                    }
                    if (covered) continue;
                    // Reference widths: plain person base = 1px, V3 head base
                    // and behaviour part boxes = 2px.  Part boxes carry a blue
                    // plate label (手拿烟 / 手机 / 拨打), everything else has
                    // no plate.
                    float bdx1, bdy1, bdx2, bdy2;
                    det_draw_bounds(d, bdx1, bdy1, bdx2, bdy2);
                    const int thick = (d.has_draw_box || !d.label.empty()) ? 2 : 1;
                    draw_rect(bdx1, bdy1, bdx2, bdy2, kBlue, thick);
                    if (!d.label.empty())
                        draw_plate(d.label, static_cast<int>(bdx1 * sx),
                                   static_cast<int>(bdy1 * sy), true);
                    continue;
                }
                // Confirmed target = red, pending = blue.  A V3 target is a
                // HEAD-level algorithm: the reference keeps the person box blue
                // and only turns the model head box red, so draw the person box
                // blue (1 px) and the head box in the target state (3 px).
                auto color = d.confirmed ? kRed : kBlue;
                if (d.has_draw_box) {
                    draw_rect(d.x1, d.y1, d.x2, d.y2, kBlue, 2);
                    draw_rect(d.db_x1, d.db_y1, d.db_x2, d.db_y2, color, 3);
                } else {
                    draw_rect(d.x1, d.y1, d.x2, d.y2, color, 2);
                }
                // The reference keeps the confirmed label visible even when the
                // report interval suppresses a new alarm; hiding it showed a
                // bare red head box with no text.
                std::string text = d.label;
                if (d.pending && d.countdown_s > 0)
                    text += " " + std::to_string(d.countdown_s) + "s";
                if (text.empty()) continue;
                draw_plate(text, static_cast<int>(d.x1 * sx),
                           static_cast<int>(d.y1 * sy), !d.confirmed);
            }
            if (with_task_bar) {
                std::lock_guard<std::mutex> font_lock(font_mutex());
                auto bar = task_bar_bm(tw, th);
                if (bar && bar->width() > 0 && bar->height() > 0)
                    bmcv.image_copy_to(*bar, *bgr, tw - bar->width(), 0);
            }
            std::vector<unsigned char> buf;
            {
                // encode_jpeg takes the global jpeg lock only for the JPU path
                // (see jpeg_hw.hpp).  The CPU path must not sit on that lock:
                // its device->CPU copy can block behind the VPP queue and used
                // to stall every preview in the process (2026-12-07).
                if (!encode_jpeg(bmcv, *bgr, buf)) buf.clear();
            }
            // A truncated JPEG (encoder interrupted / frame recycled mid-encode)
            // would decode into colour noise.  Drop it here: single preview
            // keeps its previous frame, the merge keeps the previous tile.
            if (!buf.empty() && jpeg_markers_ok(buf)) return buf;
            if (!buf.empty()) {
                log_warn(cfg_.task_id + " jpeg truncated, keep previous frame");
                buf.clear();
            }
            return buf;
        } catch (const std::exception& e) {
            log_warn(cfg_.task_id + " fast preview: " + std::string(e.what()));
        }
        return render_jpeg(frame, bmcv, tw, th, dets);
    }
    int dump_in_worker(const std::string& url, int pre, int post,
                       const std::string& out) {
        char exe[PATH_MAX] = {0};
        ssize_t n = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
        if (n <= 0) return -1;
        auto quote = [](const std::string& s) {
            std::string q = "'";
            for (char c : s) {
                if (c == '\'') q += "'\\''";
                else q += c;
            }
            q += "'";
            return q;
        };
        std::string cmd = quote(exe) + " --dump-only --url " + quote(url) +
                          " --out " + quote(out) + " --pre " +
                          std::to_string(std::max(1, pre)) + " --post " +
                          std::to_string(std::max(1, post)) + " >/tmp/aidetect-dump.log 2>&1";
        int status = std::system(cmd.c_str());
        if (status == -1) return -1;
        if (!WIFEXITED(status)) return -1;
        return WEXITSTATUS(status);
    }
    std::string probe_codec(const std::string& url) {
        std::string cmd = "ffprobe -v error -select_streams v:0 "
                          "-show_entries stream=codec_name "
                          "-of default=nw=1:nk=1 '" + url + "' 2>/dev/null";
        FILE* p = popen(cmd.c_str(), "r");
        if (!p) return "";
        char line[64] = {0};
        std::string codec;
        if (fgets(line, sizeof(line), p)) {
            codec = line;
            while (!codec.empty() &&
                   (codec.back() == '\n' || codec.back() == '\r'))
                codec.pop_back();
        }
        pclose(p);
        return codec;
    }
    double probe_fps(const std::string& url) {
        std::string cmd = "ffprobe -v error -select_streams v:0 "
                          "-show_entries stream=avg_frame_rate "
                          "-of default=nw=1:nk=1 '" + url + "' 2>/dev/null";
        FILE* p = popen(cmd.c_str(), "r");
        if (!p) return 0;
        char line[64] = {0};
        double fps = 0;
        if (fgets(line, sizeof(line), p)) {
            int n = 0, d = 0;
            if (sscanf(line, "%d/%d", &n, &d) == 2 && d > 0) fps = double(n) / d;
            else {
                try { fps = std::stod(line); } catch (...) {}
            }
        }
        pclose(p);
        return fps;
    }
    // Source frame rate drives the preview policy: <=10fps passes every frame
    // through untouched, >10fps is decimated to 10fps by the token bucket.
    void probe_source_fps() {
        if (source_url_.empty()) return;
        src_fps_ = probe_fps(source_url_);
        log_info(cfg_.task_id + " source fps=" + std::to_string(src_fps_));
    }
    // One timestamped encoded-packet ring per task (production: libdump4's
    // FrameBuffering + Mp4V2Writer).  The decoder and this recorder each pull
    // the stream, so ISC gets a fresh previewURL for the recorder (separate
    // session) instead of sharing the decoder's one-shot openUrl.
    // One upstream connection per channel (production's media-source model):
    // ffmpeg pulls the camera/ISC RTSP once and fans out two local MPEG-TS
    // streams. The decoder reads one, the alarm packet ring reads the other.
    // This removes ISC one-session conflicts and the 2s skew between a separate
    // decoder connection and recorder connection.
    static bool udp_has_data(int port, int timeout_ms) {
        int fd = ::socket(AF_INET, SOCK_DGRAM, 0);
        if (fd < 0) return false;
        timeval tv{timeout_ms / 1000, (timeout_ms % 1000) * 1000};
        ::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
        int one = 1;
        ::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_port = htons(static_cast<uint16_t>(port));
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        bool ok = false;
        if (::bind(fd, reinterpret_cast<sockaddr*>(&a), sizeof(a)) == 0) {
            char buf[2048];
            ok = ::recv(fd, buf, sizeof(buf), 0) > 0;
        }
        ::close(fd);
        return ok;
    }
    static bool udp_port_free(int port) {
        int fd = ::socket(AF_INET, SOCK_DGRAM, 0);
        if (fd < 0) return false;
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_port = htons(static_cast<uint16_t>(port));
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        bool ok = ::bind(fd, reinterpret_cast<sockaddr*>(&a), sizeof(a)) == 0;
        ::close(fd);
        return ok;
    }
    static std::mutex& gateway_ports_mutex() {
        static std::mutex m;
        return m;
    }
    static std::set<int>& gateway_ports() {
        static std::set<int> s;
        return s;
    }
    // Allocate a unique local UDP port pair. Deriving the port from group/slot
    // collided with orphan gateways left over from a previous process, which
    // then made the decoder fail with "Address already in use".
    void wake_decoder_udp() {
        if (port_dec_ <= 0) return;
        int fd = ::socket(AF_INET, SOCK_DGRAM, 0);
        if (fd < 0) return;
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_port = htons(static_cast<uint16_t>(port_dec_));
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        unsigned char pkt[188];
        std::memset(pkt, 0xff, sizeof(pkt));
        pkt[0] = 0x47;
        for (int i = 0; i < 6; ++i)
            (void)::sendto(fd, pkt, sizeof(pkt), 0,
                           reinterpret_cast<sockaddr*>(&addr), sizeof(addr));
        ::close(fd);
    }
    bool alloc_gateway_ports(int& p_dec, int& p_rec) {
        std::lock_guard<std::mutex> lk(gateway_ports_mutex());
        auto& used = gateway_ports();
        for (int p = 22000; p < 23000; p += 2) {
            if (used.count(p) || used.count(p + 1)) continue;
            if (!udp_port_free(p) || !udp_port_free(p + 1)) continue;
            used.insert(p);
            used.insert(p + 1);
            p_dec = p;
            p_rec = p + 1;
            return true;
        }
        return false;
    }
    void release_gateway_ports() {
        if (port_dec_ <= 0 && port_rec_ <= 0) return;
        std::lock_guard<std::mutex> lk(gateway_ports_mutex());
        auto& used = gateway_ports();
        used.erase(port_dec_);
        used.erase(port_rec_);
        port_dec_ = 0;
        port_rec_ = 0;
    }
    static std::string tail_file(const std::string& path, size_t max_bytes) {
        std::ifstream f(path, std::ios::binary);
        if (!f) return {};
        f.seekg(0, std::ios::end);
        auto len = static_cast<size_t>(f.tellg());
        size_t start = len > max_bytes ? len - max_bytes : 0;
        f.seekg(static_cast<std::streamoff>(start));
        std::string out((std::istreambuf_iterator<char>(f)),
                        std::istreambuf_iterator<char>());
        while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) out.pop_back();
        return out;
    }
        // Production decodes the channel's configured stream and its pipeline
        // handles H.265.  Our gateway muxes with -c copy into MPEG-TS, which
        // needs Annex-B NALs for HEVC (sophon ffmpeg 0.15 does not insert
        // hevc_mp4toannexb itself).  The codec is learned from the gateway log
        // on the first attempt, then the gateway retries with the filter.
    bool start_gateway(const std::string& upstream) {
        last_progress_ms_ = now_ms();
        stop_gateway(reuse_gateway_ports_);
        int p_dec = 0, p_rec = 0;
        if (reuse_gateway_ports_ && port_dec_ > 0 && port_rec_ > 0) {
            // Soft reconnect: reuse the previous pair so the surviving decoder's
            // udp:// URL still matches (see the reconnect path in run_single).
            p_dec = port_dec_;
            p_rec = port_rec_;
        } else if (!alloc_gateway_ports(p_dec, p_rec)) {
            log_warn(cfg_.task_id + " no free local UDP port for gateway");
            return false;
        }
        port_dec_ = p_dec;
        port_rec_ = p_rec;
        upstream_url_ = upstream;
        // 2026-12-08: the decoder receive buffer is deliberately SMALL (2 MB,
        // ~2-3 s of a 2.5K stream).  With the old 8 MB buffer a decode/preview
        // shortfall turned into up to ~15 s of invisible backlog: the picture
        // kept playing but its content time fell further behind the camera
        // every minute ("single channel time flow slower than reality"), while
        // a quiet camera stayed in sync.  A small buffer converts a shortfall
        // into dropped packets (torn frame for one tick) instead of growing
        // latency.  The alarm ring keeps the big buffer because it must not
        // lose pre-alarm packets.
        // timeout=5s makes read() return when the gateway is gone instead of
        // blocking forever: that is what lets the decode thread run the soft
        // reconnect (keep the decoder, restart the gateway on the same ports)
        // within seconds instead of waiting for the 120s stream supervisor to
        // rebuild the whole task (and leak a new decoder).
        // 2026-12-14 (iteration 114): 2 MB held ~1.5-2 s of a 4K stream; the
        // decoder (which cannot keep up with 25 fps at 4K) then worked through
        // stale data, the socket overflowed, and the gap until the next IDR
        // showed up as the "stop ~3 s then burst" pattern.  512 KB keeps the
        // latency low and converts the shortfall into dropped packets.
        const char* dec_buf_env = std::getenv("AIDETECT_GW_DEC_BUFFER");
        const long dec_buf = dec_buf_env && *dec_buf_env
                                 ? std::max(131072L, std::atol(dec_buf_env))
                                 : 2097152L;
        std::string dec = "udp://127.0.0.1:" + std::to_string(p_dec) +
                          "?pkt_size=1316&buffer_size=" + std::to_string(dec_buf) +
                          "&overrun_nonfatal=1&timeout=5000000";
        std::string rec = "udp://127.0.0.1:" + std::to_string(p_rec) +
                          "?pkt_size=1316&buffer_size=8388608&overrun_nonfatal=1";
        std::string dir = app_.tmp_root + "/" + cfg_.task_id;
        ensure_dir(dir);
        std::string pid_file = dir + "/gateway.pid";
        std::string log_file = "/tmp/" + cfg_.task_id + "-gateway.log";
        bool rtsp = upstream.rfind("rtsp://", 0) == 0;
        bool paced = upstream.rfind("rtsp://", 0) == 0 ||
                     upstream.rfind("rtmp://", 0) == 0 ||
                     upstream.rfind("udp://", 0) == 0;
        std::vector<std::string> args{"ffmpeg", "-y", "-nostdin", "-hide_banner", "-loglevel",
                                      upstream_hevc_ < 0 ? "info" : "error"};
        if (rtsp) {
            args.push_back("-rtsp_transport");
            args.push_back("tcp");
        }
        if (!paced) args.push_back("-re");
        if (file_source_) {
            // MP4 test mode: loop forever at the source, so decoder/process/
            // preview/detect all stay identical to a live stream.
            args.push_back("-stream_loop");
            args.push_back("-1");
        }
        args.push_back("-i");
        args.push_back(upstream);
        if (gateway_bsf_hevc_ && upstream_hevc_ == 1) {
            // Output option: HEVC must be Annex-B inside MPEG-TS.
            args.push_back("-bsf:v");
            args.push_back("hevc_mp4toannexb");
        }
        args.insert(args.end(), {"-map", "0:v", "-c", "copy", "-f", "mpegts", dec,
                                 "-map", "0:v", "-c", "copy", "-f", "mpegts", rec});
        std::vector<char*> argv;
        argv.reserve(args.size() + 1);
        for (auto& a : args) argv.push_back(const_cast<char*>(a.c_str()));
        argv.push_back(nullptr);
        // Fork/exec instead of posix_spawn: the child must close every
        // inherited AI socket. Otherwise a gateway keeps a previous task's
        // UDP decoder port bound (EADDRINUSE) and only a few channels work.
        pid_t pid = fork();
        if (pid == 0) {
            setsid();
            int devnull = ::open("/dev/null", O_RDONLY);
            if (devnull >= 0) { ::dup2(devnull, 0); if (devnull > 2) ::close(devnull); }
            int logfd = ::open(log_file.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
            if (logfd >= 0) {
                ::dup2(logfd, 1);
                ::dup2(logfd, 2);
                if (logfd > 2) ::close(logfd);
            }
            for (int fd = 3; fd < 1024; ++fd) ::close(fd);
            ::execvp("ffmpeg", argv.data());
            _exit(127);
        }
        if (pid < 0) {
            log_warn(cfg_.task_id + " gateway fork failed: " + std::string(std::strerror(errno)));
            set_stream_error("gateway fork failed: " + std::string(std::strerror(errno)));
            release_gateway_ports();
            return false;
        }
        gateway_pid_num_ = pid;
        gateway_pid_ = std::to_string(pid);
        started_ms_ = now_ms();
        {
            std::ofstream pf(pid_file);
            pf << gateway_pid_;
        }
        source_url_ = dec;
        ring_url_ = rec;
        // UDP has no connect timeout: wait for the first local datagram instead
        // of letting sail::Decoder block forever. RTMP transcode setup can be
        // slower than RTSP, so give it more time before falling back.
        bool got = false;
        if (reuse_gateway_ports_) {
            // Soft reconnect: the surviving decoder owns p_dec, so a probe bind
            // would fail (EADDRINUSE) even when the gateway is fine.  Treat a
            // live gateway process as success; the reconnect path falls back to
            // a hard rebuild when no frame arrives.
            for (int i = 0; i < 6; ++i) {
                std::this_thread::sleep_for(std::chrono::milliseconds(300));
                int status = 0;
                if (waitpid(pid, &status, WNOHANG) == pid) {
                    std::string ge = tail_file(log_file, 600);
                    log_warn(cfg_.task_id + " gateway exited before video: " + ge);
                    set_stream_error(ge.empty() ? "gateway exited before video" : ge);
                    break;
                }
                if (i == 5) got = true;
            }
        } else {
        int attempts = upstream_hevc_ < 0 ? 2 : (rtsp ? 7 : 10);
        for (int i = 0; i < attempts && !got; ++i) {
            got = udp_has_data(p_dec, 4000);
            int status = 0;
            pid_t w = waitpid(pid, &status, WNOHANG);
            if (w == pid) {
                std::string ge = tail_file(log_file, 600);
                log_warn(cfg_.task_id + " gateway exited before video: " + ge);
                set_stream_error(ge.empty() ? "gateway exited before video" : ge);
                break;
            }
            if (!got) std::this_thread::sleep_for(std::chrono::milliseconds(500));
        }
        }
        if (!got) {
            if (upstream_hevc_ < 0) {
                const std::string ge = tail_file(log_file, 4000);
                // Only classify when the probe actually printed a codec line;
                // an RTMP/DESCRIBE failure says nothing about the codec.
                if (ge.find("Video: hevc") != std::string::npos ||
                    ge.find("Video: h265") != std::string::npos)
                    upstream_hevc_ = 1;
                else if (ge.find("Video: h264") != std::string::npos)
                    upstream_hevc_ = 0;
            }
            log_warn(cfg_.task_id + " gateway no video stream: " + upstream);
            set_stream_error("upstream no video: " + upstream);
            stop_gateway(reuse_gateway_ports_);
            return false;
        }
        // Frames arrived without the HEVC filter, so this source does not need it.
        if (upstream_hevc_ < 0) upstream_hevc_ = 0;
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        log_info(cfg_.task_id + " gateway pid=" + gateway_pid_ + " udp " +
                 std::to_string(p_dec) + "/" + std::to_string(p_rec));
        set_stream_error("");
        return true;
    }
    // ISC preview URLs are single-use and camera streams differ: some cameras
    // only work on the main stream, others on the sub stream; RTMP is the
    // vendor's protocol but a few boxes/ports only allow RTSP. Try a short,
    // ordered candidate list instead of retrying the same URL forever.
    // Single-process ingest: sail::Decoder can open an rtsp:// URL or a local
    // file directly (verified on this box), so the external ffmpeg gateway is
    // optional.  Production keeps one decode instance per channel in-process;
    // this is the same model and removes 30+ helper processes + the UDP hop.
    bool direct_decode_enabled() const {
        static const bool on = [] {
            const char* v = std::getenv("AIDETECT_DIRECT_DECODE");
            return !v || std::string(v) != "0";
        }();
        return on;
    }
    std::string direct_decode_url() {
        if (cfg_.channel_address.rfind("isc://", 0) != 0)
            return cfg_.channel_address;
        // ISC: walk the same candidate list and hand the first resolvable URL
        // to the decoder instead of spawning a gateway.
        int base_st = IscResolver::stream_type_of(cfg_.channel_address);
        std::string base_proto =
            cfg_.channel_address.find("protocol=rtmp") != std::string::npos ? "rtmp" : "rtsp";
        std::vector<std::pair<std::string, int>> cands;
        auto add = [&](const std::string& proto, int st) {
            std::string p = (proto == "rtmp") ? "rtmp" : "rtsp";
            int s = st == 1 ? 1 : 0;
            for (auto& c : cands)
                if (c.first == p && c.second == s) return;
            cands.push_back({p, s});
        };
        add(base_proto, base_st);
        add(base_proto == "rtsp" ? "rtmp" : "rtsp", base_st);
        add(base_proto, base_st == 0 ? 1 : 0);
        add(base_proto == "rtsp" ? "rtmp" : "rtsp", base_st == 0 ? 1 : 0);
        if (isc_rot_ > 0 && !cands.empty()) {
            const size_t k = static_cast<size_t>(isc_rot_) % cands.size();
            std::rotate(cands.begin(), cands.begin() + k, cands.end());
        }
        for (auto& c : cands) {
            last_progress_ms_ = now_ms();
            try {
                std::string url =
                    IscResolver::resolve(cfg_.channel_address, c.first, c.second);
                if (!url.empty()) {
                    log_info(cfg_.task_id + " direct decode " + c.first +
                             " streamType=" + std::to_string(c.second));
                    return url;
                }
            } catch (const std::exception& e) {
                log_warn(cfg_.task_id + " ISC direct " + c.first + "/" +
                         std::to_string(c.second) + " failed: " + e.what());
            }
        }
        ++isc_rot_;
        return {};
    }

    bool start_isc_gateway() {
        int base_st = IscResolver::stream_type_of(cfg_.channel_address);
        // Production MediaUrl uses protocol=rtmp&transcode=1. Prefer the
        // channel's protocol; the old environment override forced rtsp first
        // and hit the ISC 500/session limit on many cameras.
        std::string base_proto =
            cfg_.channel_address.find("protocol=rtmp") != std::string::npos ? "rtmp" : "rtsp";
        // The production box streams every ISC channel over RTMP
        // (rtmp://10.10.69.250:1935/live/openUrl/...); the platform's gateway
        // answers RTSP DESCRIBE with 500, which left channels dark.  When the
        // operator forces a protocol, it must win over the per-task address
        // (the synced task config still carries protocol=rtsp).
        if (const char* p = std::getenv("AIDETECT_ISC_PROTOCOL"); p && *p)
            base_proto = p;
        if (base_proto != "rtsp" && base_proto != "rtmp") base_proto = "rtsp";
        std::vector<std::pair<std::string, int>> cands;
        auto add = [&](const std::string& proto, int st) {
            std::string p = (proto == "rtmp") ? "rtmp" : "rtsp";
            int s = st == 1 ? 1 : 0;
            for (auto& c : cands)
                if (c.first == p && c.second == s) return;
            cands.push_back({p, s});
        };
        // Production keeps one decoded stream per channel and uses the
        // streamType stored in the media record (verified in the production
        // DB: some ISC cameras are streamType=0, e.g. 25K is 1 = main).
        // Order: configured streamType first, then the other one as a
        // fallback, over the configured protocol first.
        cands.clear();
        add(base_proto, base_st);
        add(base_proto == "rtsp" ? "rtmp" : "rtsp", base_st);
        // 2026-12-14 (iteration 110): 清晰度优先时固定用配置的那一路码流。
        // 以前这里还会回退到另一路 streamType：测试_3 的 4K HEVC 偶尔缺参数集
        // 打不开，就静默退到 streamType=1 的 704x576，于是同一路一会儿 4K
        // （卡顿）一会儿 704x576（流畅），清晰度忽高忽低。默认不再跨码流回退；
        // 需要旧行为时设 AIDETECT_ISC_STREAM_FALLBACK=1。
        const char* fb_env = std::getenv("AIDETECT_ISC_STREAM_FALLBACK");
        const bool allow_stream_fallback = fb_env && *fb_env && std::atoi(fb_env) != 0;
        if (allow_stream_fallback) {
            add(base_proto, base_st == 0 ? 1 : 0);
            add(base_proto == "rtsp" ? "rtmp" : "rtsp", base_st == 0 ? 1 : 0);
        }
        if (isc_rot_ > 0 && !cands.empty()) {
            // A streamType whose codec this decoder cannot open would otherwise
            // be retried forever: rotate so the next attempt starts elsewhere.
            const size_t k = static_cast<size_t>(isc_rot_) % cands.size();
            std::rotate(cands.begin(), cands.begin() + k, cands.end());
        }
        for (auto& c : cands) {
            last_progress_ms_ = now_ms();
            // A HEVC attempt must not force the bitstream filter onto the
            // next (possibly H.264) candidate: that makes ffmpeg exit at once,
            // which is what kept several ISC channels dark.
            gateway_bsf_hevc_ = false;
            try {
                std::string url = IscResolver::resolve(cfg_.channel_address, c.first, c.second);
                log_info(cfg_.task_id + " ISC candidate " + c.first +
                         " streamType=" + std::to_string(c.second));
                if (start_gateway(url)) {
                    upstream_url_ = url;
                    return true;
                }
                if (upstream_hevc_ == 1 && !gateway_bsf_hevc_) {
                    gateway_bsf_hevc_ = true;
                    log_info(cfg_.task_id +
                             " HEVC source, retry with hevc_mp4toannexb");
                    std::string url2 =
                        IscResolver::resolve(cfg_.channel_address, c.first, c.second);
                    if (start_gateway(url2)) {
                        upstream_url_ = url2;
                        return true;
                    }
                gateway_bsf_hevc_ = false;
                }
            } catch (const std::exception& e) {
                log_warn(cfg_.task_id + " ISC " + c.first + "/" +
                         std::to_string(c.second) + " failed: " + e.what());
                set_stream_error(std::string("ISC: ") + e.what());
            }
        }
        return false;
    }
    void stop_gateway(bool keep_ports = false) {
        if (gateway_pid_num_ > 0) {
            ::kill(-gateway_pid_num_, SIGKILL);
            ::kill(gateway_pid_num_, SIGKILL);
            int status = 0;
            for (int i = 0; i < 40; ++i) {
                pid_t w = waitpid(gateway_pid_num_, &status, WNOHANG);
                if (w == gateway_pid_num_ || (w < 0 && errno == ECHILD)) break;
                std::this_thread::sleep_for(std::chrono::milliseconds(25));
            }
        }
        gateway_pid_num_ = 0;
        gateway_pid_.clear();
        // Soft reconnect: keep the port reservation so the decoder (which is
        // bound to the same udp:// URL) can keep its socket and resume reading
        // when the new gateway starts pushing on the same ports.
        if (!keep_ports) release_gateway_ports();
        source_url_.clear();
        ring_url_.clear();
    }
    void start_recorder() {
        // MP4 playback must never upload alarm events or write alarm clips.
        if (file_source_) return;
        if (std::getenv("AIDETECT_NO_RECORDER")) return;
        if (source_url_.empty()) return;
        // The packet ring is the alarm-video source (production: libdump4).
        // Reuse the gateway's second local MPEG-TS fan-out: pulling a camera a
        // second time (decoder + recorder) exhausted these cameras' RTSP
        // session budget and broke both sides.  A task without a local fan-out
        // keeps the decoder-dump / worker fallback instead.
        bool want_ring = !ring_url_.empty();
        if (const char* v = std::getenv("AIDETECT_ALARM_RING"))
            want_ring = std::atoi(v) != 0;
        if (!want_ring) return;
        ring_dir_ = app_.data_root + "/" + cfg_.task_id + "/ring";
        ensure_dir(ring_dir_);
        std::string rec_url = ring_url_.empty() ? source_url_ : ring_url_;
        if (ring_url_.empty() && cfg_.channel_address.rfind("isc://", 0) == 0) {
            try {
                rec_url = IscResolver::resolve(cfg_.channel_address);
                log_info(cfg_.task_id + " recorder ISC url refreshed");
            } catch (const std::exception& e) {
                log_warn(cfg_.task_id + " recorder ISC resolve failed: " + e.what());
            }
        }
        const int pre = pre_alarm_seconds_.load();
        const int post = post_alarm_seconds_.load();
        int ring_mb = 32;
        if (const char* v = std::getenv("AIDETECT_REC_RING_MB"))
            ring_mb = std::max(8, std::atoi(v));
        recorder_ = std::make_unique<AlarmRingRecorder>();
        // keep = pre + margin.  The clip is written only after the post window
        // has arrived, so the ring must additionally hold `post` seconds or the
        // pre-roll gets trimmed away while waiting (seen 2026-12-04 with
        // ratio=0.3: 8s ring, 7s post => only 1s of pre-roll left and the clip
        // came out 8s instead of 10s).  v1.4.81: the start snaps to the
        // nearest keyframe and the post-roll is scaled to keep the configured
        // pre:post ratio, so keep extra headroom for the keyframe snap and the
        // longer post (keep = pre + post + 6s).  A cold/short ring yields a
        // proportionally shorter clip around the image instead of dropping the
        // pre-roll.
        const int margin = post + 6;
        recorder_->start(rec_url, pre, post, margin, ring_mb);
        log_info(cfg_.task_id + " alarm packet ring started pre=" +
                 std::to_string(pre) + " post=" + std::to_string(post) +
                 " keep=" + std::to_string(pre + margin) + "s ring_mb=" +
                 std::to_string(ring_mb));
    }
    void stop_recorder() {
        if (!recorder_) return;
        recorder_->stop();
        recorder_.reset();
    }
    void restart_recorder() {
        stop_recorder();
        start_recorder();
    }
    int clip_recorder(int64_t alarm_ms, int post, const std::string& out) {
        if (!recorder_ || !recorder_->running()) return -1;
        // Both the decoder and the ring read the gateway's local MPEG-TS
        // outputs, so their media timelines are identical and no skew
        // compensation is needed by default. Keep a tunable bias for setups
        // that bypass the gateway.
        int bias_ms = 0;
        if (const char* v = std::getenv("AIDETECT_ALARM_BIAS_MS"))
            bias_ms = std::atoi(v);  // may be negative (window later)
        auto r = recorder_->request_clip(
            alarm_ms - bias_ms, out, (pre_alarm_seconds_.load() + post + 20) * 1000);
        if (!r.ok) {
            log_warn(cfg_.task_id + " packet ring clip failed: " + r.error);
            return -1;
        }
        log_info(cfg_.task_id + " packet ring clip frames=" +
                 std::to_string(r.frames) + " duration_ms=" +
                 std::to_string(r.duration_ms) +
                 " keyframe=" + std::to_string(r.started_keyframe));
        const int64_t want_ms =
            static_cast<int64_t>(pre_alarm_seconds_.load() + post) * 1000;
        if (r.duration_ms * 10 < want_ms * 8) {
            log_warn(cfg_.task_id + " packet ring clip shorter than configured: " +
                     std::to_string(r.duration_ms) + "ms of " +
                     std::to_string(want_ms) +
                     "ms (keyframe-snapped pre/post kept the ratio; or cold "
                     "start / short ring)");
        }
        std::error_code ec;
        if (!std::filesystem::exists(out) ||
            std::filesystem::file_size(out, ec) < 1024) {
            log_warn(cfg_.task_id + " packet ring produced no file: " + out);
            return -1;
        }
        return 0;
    }
    // 2026-12-16 (v1.4.74): save_alarm() is called from inside update_alarm()'s
    // per-detection loop, so detections that come later in the vector still
    // carry default flags (pending=false, confirmed=false) and the repeated-
    // alarm branch (st.confirmed && alarm_due) did not set d.confirmed before
    // calling save_alarm() either -> every target box in those alarm images was
    // drawn BLUE.  Re-sync all target detections from the live target states
    // right before rendering so the alarm picture matches the preview (red =
    // confirmed, blue = pending).
    void sync_alarm_flags(ModelRuntime& rt, std::vector<Detection>& dets) {
        auto iou = [](const cv::Rect2f& a, const cv::Rect2f& b) {
            float x1 = std::max(a.x, b.x), y1 = std::max(a.y, b.y);
            float x2 = std::min(a.x + a.width, b.x + b.width);
            float y2 = std::min(a.y + a.height, b.y + b.height);
            float iw = std::max(0.f, x2 - x1), ih = std::max(0.f, y2 - y1);
            float inter = iw * ih;
            float uni = a.width * a.height + b.width * b.height - inter;
            return uni > 0 ? inter / uni : 0.f;
        };
        std::vector<char> used(rt.targets.size(), 0);
        for (auto& d : dets) {
            if (!d.target && d.class_id != rt.spec->target_id &&
                d.class_id != rt.spec->target_id2)
                continue;
            cv::Rect2f rect(d.x1, d.y1, std::max(1.f, d.x2 - d.x1),
                            std::max(1.f, d.y2 - d.y1));
            int best = -1;
            float best_iou = 0.12f;
            for (size_t i = 0; i < rt.targets.size(); ++i) {
                if (used[i]) continue;
                float v = iou(rect, rt.targets[i].rect);
                if (v > best_iou) {
                    best_iou = v;
                    best = static_cast<int>(i);
                }
            }
            if (best < 0) {
                float dcx = rect.x + rect.width * 0.5f;
                float dcy = rect.y + rect.height * 0.5f;
                float best_dist = 1e9f;
                for (size_t i = 0; i < rt.targets.size(); ++i) {
                    if (used[i]) continue;
                    auto& t = rt.targets[i];
                    float tcx = t.rect.x + t.rect.width * 0.5f;
                    float tcy = t.rect.y + t.rect.height * 0.5f;
                    float dist = std::hypot(dcx - tcx, dcy - tcy);
                    float lim = 0.75f * std::max({rect.width, rect.height,
                                                  t.rect.width, t.rect.height});
                    if (dist < lim && dist < best_dist) {
                        best_dist = dist;
                        best = static_cast<int>(i);
                    }
                }
            }
            if (best >= 0) {
                used[best] = 1;
                d.confirmed = rt.targets[best].confirmed;
                d.pending = !d.confirmed;
            }
        }
    }
    // 2026-12-17 (v1.4.79): the .NET API resolves alarm media paths relative
    // to its Storage root (/app/wwwroot, bind-mounted from DATA_ROOT):
    //   * AlarmService.DeleteSystemAlarmEventAsync deletes the files named in
    //     tb_alarm after RecordKeepAlarmInfo days;
    //   * AlarmReportingWorker.GetPhysicalPath combines relative paths with
    //     WebRootPath.
    // Reporting absolute host paths (the old behavior) made LocalDrive.Exists
    // throw ArgumentOutOfRangeException in PathUtils.Combine, so the alarm
    // image/video files were never deleted and platform reporting had no
    // media.  Report "<task>/<model>/img|video/<file>" instead.
    std::string report_media_path(const std::string& p) const {
        const std::string& root = app_.data_root;
        if (p.size() > root.size() && p.compare(0, root.size(), root) == 0) {
            std::string rel = p.substr(root.size());
            const size_t first = rel.find_first_not_of("/\\");
            if (first != std::string::npos) return rel.substr(first);
        }
        return p;
    }
    void save_alarm(ModelRuntime& rt, const std::vector<Detection>& dets, int count,
                    sail::BMImage& frame, sail::Bmcv& bmcv,
                    const std::string& alarm_type = std::string()) {
        // One alarm at a time per task.  detect() runs on the infer thread while
        // /debug/trigger_alarm is handled on the decode thread; both call
        // save_alarm, so pending_ / the packet-ring request / the shared stamp
        // must not be touched concurrently.
        std::lock_guard<std::mutex> alarm_lk(save_alarm_mu_);
        // Capture the trigger instant before image rendering/label HTTP: the
        // alarm image is this frame, so the video window must be centred here
        // (production's 50% backtracking ratio).
        // now_ms() is steady_clock (monotonic), so using the raw frame instant
        // produced 19700101_* alarm file names and a packet-ring window that
        // could never match.  Convert the frame instant to wall clock:
        // wall_now - (steady_now - frame_steady).
        const int64_t steady_now = now_ms();
        const int64_t frame_steady =
            current_frame_ms_.load() > 0 ? current_frame_ms_.load() : steady_now;
        const int64_t alarm_wall_ms =
            std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::system_clock::now().time_since_epoch()).count() -
            (steady_now - frame_steady);
        std::string model_name = rt.spec->name;
        std::string stamp = stamp_at_ms(alarm_wall_ms);
        std::string img_dir = app_.data_root + "/" + cfg_.task_id + "/" + model_name + "/img";
        std::string vid_dir = app_.data_root + "/" + cfg_.task_id + "/" + model_name + "/video";
        ensure_dir(img_dir);
        ensure_dir(vid_dir);
        std::string img_path = img_dir + "/" + stamp + ".jpg";
        std::string vid_path = vid_dir + "/" + stamp + ".mp4";
        // Alarms are stamped to the second.  Two alarms in the same second
        // (the gate can retrigger, and a second report used to reuse the same
        // stamp) wrote the same image/clip path; the second clip overwrote the
        // first while it was still being transcoded, leaving a 0:00 MP4.
        // Keep the operator-visible stamp but add a suffix on collision.
        for (int n = 2; n < 100; ++n) {
            if (!std::filesystem::exists(img_path) &&
                !std::filesystem::exists(vid_path))
                break;
            stamp = stamp_at_ms(alarm_wall_ms) + "_" + std::to_string(n);
            img_path = img_dir + "/" + stamp + ".jpg";
            vid_path = vid_dir + "/" + stamp + ".mp4";
        }
        alarm_render_ = true;
        alarm_image_path_ = img_path;
        // Alarm images follow the source resolution, not the preview cap:
        // production encodes the alarm frame itself (frameToJpegByCpu) at its
        // native size, and the alarm video is a -c copy of the source.
        Size2 alarm_sz = {frame_w_ > 0 ? frame_w_ : frame.width(),
                          frame_h_ > 0 ? frame_h_ : frame.height()};
        std::vector<Detection> alarm_dets = dets;
        sync_alarm_flags(rt, alarm_dets);
        auto jpeg = render_jpeg(frame, bmcv, alarm_sz.w, alarm_sz.h, alarm_dets, img_path);
        alarm_render_ = false;
        std::vector<unsigned char> image_bytes = jpeg;
        {
            std::ifstream rf(img_path, std::ios::binary);
            if (rf) {
                std::vector<unsigned char> tmp((std::istreambuf_iterator<char>(rf)),
                                              std::istreambuf_iterator<char>());
                if (tmp.size() > 1024) image_bytes.swap(tmp);
            }
        }
        alarm_image_path_.clear();
        if (!image_bytes.empty() && !std::filesystem::exists(img_path)) {
            std::ofstream f(img_path, std::ios::binary);
            f.write(reinterpret_cast<const char*>(image_bytes.data()),
                    image_bytes.size());
            std::ofstream df("/tmp/alarm_jpeg.jpg", std::ios::binary);
            df.write(reinterpret_cast<const char*>(image_bytes.data()),
                     image_bytes.size());
        }
        Json report;
        report["task_id"] = cfg_.task_id;
        report["model_name"] = model_name;
        // 2026-12-17 (v1.4.76): the behaviour algorithm has three alarm
        // categories (抽烟/打电话/玩手机); report the behaviour that actually
        // triggered this alarm instead of always the spec default "抽烟".
        report["report_content"] =
            alarm_type.empty() ? rt.spec->report_content : alarm_type;
        report["report_num"] = std::to_string(count);
        report["time"] = now_readable();
        report["image"] = report_media_path(img_path);
        // 2026-12-17 (v1.4.79): never report an empty video path.  The .NET
        // AlarmService cleanup calls FileService.Delete(VideoPath) for every
        // expired row, and LocalDrive.Exists("") throws ArgumentOutOfRangeException
        // inside PathUtils.Combine (aborting the cleanup loop -> image/video
        // files were never reclaimed).  "no-video.mp4" is a relative marker
        // that cannot exist under DATA_ROOT; the UI treats it as "no video".
        report["video"] = "no-video.mp4";
        log_warn(cfg_.task_id + " ALARM model=" + model_name + " count=" +
                 std::to_string(count) + " img=" + img_path);
        // Global recording window (参数配置: 视频录制时长 / 回溯比例), production
        // VideoRecordSec / VideoRecordPrefix.  pre + post == duration.
        const int pre = pre_alarm_seconds_.load();
        const int post = post_alarm_seconds_.load();
        bool prev_pending = false;
        {
            std::lock_guard<std::mutex> lk(pending_mu_);
            prev_pending = pending_.active && !pending_.finalizing;
        }
        if (prev_pending) {
            // Finalize the previous clip instead of dropping this alarm's
            // video. Rapid multi-algorithm alarms used to get video="" here.
            finalize_video(true);
        }
        std::string tmp_dir = app_.tmp_root + "/" + cfg_.task_id;
        ensure_dir(tmp_dir);
        std::string tmp_path = tmp_dir + "/" + stamp + ".mp4";
        {
            std::lock_guard<std::mutex> lk(pending_mu_);
            pending_ = PendingVideo{};
            pending_.gen = ++pending_gen_;
            pending_.tmp_path = tmp_path;
            pending_.final_path = vid_path;
            pending_.report = report;
            pending_.ready_ms = now_ms() + (post + 1) * 1000LL;
        }
        int rc = -1;
        bool async_dump = false;
        // Preferred path: timestamped packet ring (libdump4-like). It keeps the
        // original H.264/H.265 packets and centres the clip on the alarm image.
        if (recorder_ && recorder_->running()) {
            rc = clip_recorder(alarm_wall_ms, post, tmp_path);
        }
        // Multi mode: MultiDecoder carries its own per-channel dump ring, so
        // the alarm clip is produced in-process (production has the same
        // in-process recorder).  No helper process and no HTTP video service.
        if (rc != 0 && use_multi_)
            rc = decode_pool_.dump(group_, slot_, pre, post, tmp_path);
        // The box runs with AIDETECT_NO_DUMP=1 to avoid SAIL dump crashes;
        // use the external video service when the packet ring could not
        // produce a file, otherwise HEVC/ISC tasks keep video_path empty.
        if (rc != 0 && std::getenv("AIDETECT_NO_DUMP")) {
            rc = dump_in_worker(upstream_url_.empty() ? source_url_ : upstream_url_,
                                pre, post, tmp_path);
        }
        if (rc != 0 && !std::getenv("AIDETECT_NO_DUMP")) {
            if (use_multi_) {
                const char* vurl_env = std::getenv("AIDETECT_VIDEO_URL");
                std::string vurl = vurl_env ? vurl_env : "10.10.206.68:9071";
                size_t colon = vurl.rfind(':');
                if (colon != std::string::npos) {
                    Json req = {{"url", upstream_url_.empty() ? source_url_ : upstream_url_}, {"out", tmp_path},
                                {"pre", pre}, {"post", post}};
                    auto reply = http_post_raw(vurl.substr(0, colon),
                                               vurl.substr(colon + 1),
                                               "/dump", req.dump(), 30000);
                    try {
                        auto j = Json::parse(reply);
                        rc = j.value("rc", -1);
                    } catch (...) {
                        rc = -1;
                    }
                }
                if (rc != 0) {
                    rc = dump_in_worker(upstream_url_.empty() ? source_url_ : upstream_url_, pre, post, tmp_path);
                }
            } else if (decoder_) {
                rc = decoder_->dump(pre, post, tmp_path);
                // sail::Decoder::dump() starts writing and needs the caller to
                // keep reading for the post seconds; finalize later, not now.
                async_dump = (rc == 0);
            }
        }
        log_info(cfg_.task_id + " alarm clip rc=" + std::to_string(rc) +
                 " ring=" + std::string(recorder_ && recorder_->running() ? "on" : "off") +
                 " multi=" + std::string(use_multi_ ? "1" : "0") +
                 " nodump=" + std::string(std::getenv("AIDETECT_NO_DUMP") ? "1" : "0"));
        if (rc != 0) {
            log_warn(cfg_.task_id + " alarm video failed rc=" + std::to_string(rc));
            // Drop only this clip's pending entry (the infer thread's current
            // one); a debug-triggered clip may already have replaced it.
            {
                std::lock_guard<std::mutex> lk(pending_mu_);
                pending_ = PendingVideo{};
            }
            if (alarm_cb_) alarm_cb_(cfg_.task_id, report);
            return;
        }
        {
            std::lock_guard<std::mutex> lk(pending_mu_);
            pending_.active = true;
            pending_.async_pending = async_dump;
            if (async_dump)
                pending_.ready_ms = now_ms() + (post + 1) * 1000LL;
        }
        // Only a sail decoder dump is asynchronous and keeps owning the
        // decoder after this call returns; ring/worker clips do not.
        decoder_dump_used_ = async_dump;
        if (!async_dump) {
            // Ring clip / worker output is already complete.  Do NOT transcode
            // and report on the inference thread: a 4K HEVC clip takes ~110 s
            // (software HEVC decode + h264_bm) on this box, which blocked
            // detection for that whole time and hid every preview box
            // (KI-079, 2026-12-15).  Hand the clip to the background
            // finalizer and let the inference thread continue immediately.
            PendingVideo pv;
            {
                std::lock_guard<std::mutex> lk(pending_mu_);
                pv = pending_;
                pending_ = PendingVideo{};
            }
            enqueue_finalize(std::move(pv));
        } else {
            log_info(cfg_.task_id + " decoder dump started, post=" +
                     std::to_string(post) + "s");
        }
    }
    // Average frame rate of a local file, read with libavformat (already linked
    // for the alarm ring).  Returns 0 when unknown.
    static int probe_file_fps(const std::string& path) {
        AVFormatContext* fmt = nullptr;
        if (avformat_open_input(&fmt, path.c_str(), nullptr, nullptr) != 0)
            return 0;
        int fps = 0;
        if (avformat_find_stream_info(fmt, nullptr) >= 0) {
            for (unsigned i = 0; i < fmt->nb_streams; ++i) {
                AVStream* st = fmt->streams[i];
                if (!st || !st->codecpar ||
                    st->codecpar->codec_type != AVMEDIA_TYPE_VIDEO)
                    continue;
                AVRational r = st->avg_frame_rate;
                if (r.num > 0 && r.den > 0)
                    fps = std::max(1, static_cast<int>(r.num / r.den + 0.5));
                break;
            }
        }
        avformat_close_input(&fmt);
        return fps;
    }
    static bool mp4_is_hevc(const std::string& path) {
        std::ifstream f(path, std::ios::binary);
        if (!f) return false;
        // The packet ring may put the moov box (and hvcC) at the end of the
        // file, so scan the whole clip; alarm clips are tens of MB at most.
        std::string s((std::istreambuf_iterator<char>(f)),
                      std::istreambuf_iterator<char>());
        return s.find("hvcC") != std::string::npos ||
               s.find("hev1") != std::string::npos ||
               s.find("hvc1") != std::string::npos;
    }
    // Chrome/Edge cannot play HEVC in <video> on most Windows machines. The
    // packet ring copies the camera codec, so HEVC channels produced alarm
    // videos that downloaded fine but showed "format error" in the Web UI.
    // Re-encode only HEVC clips to H.264 with the on-board encoder.
    // A clip is only usable when libavformat can open it and finds a video
    // stream with a positive duration.  The concurrent-finalize bug left files
    // on disk whose moov was garbage (ffmpeg showed Duration 00:00:00, the Web
    // UI showed 0:00) while the report still carried the path.  Verify before
    // reporting so a corrupt file is never advertised as the alarm video.
    static bool mp4_playable(const std::string& path, std::string* why = nullptr) {
        AVFormatContext* fmt = nullptr;
        if (avformat_open_input(&fmt, path.c_str(), nullptr, nullptr) != 0) {
            if (why) *why = "open failed";
            return false;
        }
        bool ok = false;
        if (avformat_find_stream_info(fmt, nullptr) >= 0) {
            bool has_video = false;
            for (unsigned i = 0; i < fmt->nb_streams; ++i) {
                AVStream* st = fmt->streams[i];
                if (st && st->codecpar &&
                    st->codecpar->codec_type == AVMEDIA_TYPE_VIDEO &&
                    st->codecpar->width > 0 && st->codecpar->height > 0) {
                    has_video = true;
                    break;
                }
            }
            const double dur = fmt->duration != AV_NOPTS_VALUE
                                   ? static_cast<double>(fmt->duration) / AV_TIME_BASE
                                   : 0.0;
            ok = has_video && dur > 0.05;
            if (!ok && why) {
                *why = std::string(has_video ? "duration=0" : "no video stream") +
                       " dur=" + std::to_string(dur);
            }
        } else if (why) {
            *why = "stream info failed";
        }
        avformat_close_input(&fmt);
        return ok;
    }
    bool ensure_browser_mp4(const std::string& path) {
        if (!std::filesystem::exists(path) || !mp4_is_hevc(path)) return true;
        // Per-call temp name: a second finalize (debug + infer, or a retry)
        // must never write the same .h264.tmp.mp4 concurrently.
        static std::atomic<uint64_t> seq{0};
        std::string tmp = path + ".h264." + std::to_string(++seq) + ".tmp.mp4";
        std::string log = "/tmp/" + cfg_.task_id + "-transcode.log";
        // Force the software HEVC decoder. With 30 concurrent stream decoders
        // the VPU has no free decode core, and letting ffmpeg pick a BK
        // decoder produced "VPU_DecIssueSeqInit"/empty output for 4K HEVC.
        // Software HEVC decode + h264_bm encode works on the same box.
        std::string cmd = "ffmpeg -y -nostdin -hide_banner -loglevel error -c:v hevc -i '" +
                          path + "' -c:v h264_bm -is_dma_buffer 0 -pix_fmt nv12 "
                          "-movflags +faststart -an '" + tmp + "' >" + log + " 2>&1";
        int rc = std::system(cmd.c_str());
        std::error_code ec;
        auto sz = std::filesystem::exists(tmp)
                      ? std::filesystem::file_size(tmp, ec)
                      : 0;
        if (rc == 0 && !ec && sz > 1024) {
            std::error_code ec2;
            std::filesystem::rename(tmp, path, ec2);
            if (!ec2) {
                log_info(cfg_.task_id + " alarm video transcoded hevc->h264");
                return true;
            }
            ec = ec2;
        }
        std::filesystem::remove(tmp, ec);
        log_warn(cfg_.task_id + " alarm video h264 transcode failed rc=" +
                 std::to_string(rc) + " " + tail_file(log, 400));
        return false;
    }
    void finalize_video(bool force) {
        PendingVideo pv;
        {
            std::lock_guard<std::mutex> lk(pending_mu_);
            if (!pending_.active) return;
            // One owner per clip.  The decode loop calls this after every read
            // (force=false) while the infer thread is inside save_alarm
            // (force=true); without this guard both threads renamed, transcoded
            // and reported the same clip (corrupt 0:00 MP4 + duplicate alarm
            // rows, the "no alarm video" seen in the Web UI).
            if (pending_.finalizing) return;
            if (!force && (!pending_.async_pending ||
                           now_ms() < pending_.ready_ms))
                return;
            pending_.finalizing = true;
            pv = pending_;
        }
        run_finalize(std::move(pv));
    }
    // Background finalize queue (KI-079): ring/worker clips are complete when
    // save_alarm() returns, so their rename + HEVC->H.264 transcode + report
    // runs here, one clip at a time per task, without blocking detection.
    // Async sail-decoder dumps stay on the decode-thread path (they own the
    // decoder until pending_.ready_ms).
    void enqueue_finalize(PendingVideo pv) {
        {
            std::lock_guard<std::mutex> lk(finalize_mu_);
            finalize_q_.push_back(std::move(pv));
        }
        finalize_cv_.notify_one();
    }
    void finalize_loop() {
        while (true) {
            PendingVideo pv;
            {
                std::unique_lock<std::mutex> lk(finalize_mu_);
                finalize_cv_.wait(lk, [this] {
                    return finalize_quit_ || !finalize_q_.empty();
                });
                if (finalize_q_.empty()) {
                    if (finalize_quit_) break;
                    continue;
                }
                pv = std::move(finalize_q_.front());
                finalize_q_.pop_front();
            }
            try {
                run_finalize(std::move(pv));
            } catch (const std::exception& e) {
                log_error(cfg_.task_id + " finalize worker: " + e.what());
            }
        }
    }
    void run_finalize(PendingVideo pv) {
        auto finish = [&](const std::string& video) {
            if (!video.empty()) pv.report["video"] = report_media_path(video);
            if (alarm_cb_) alarm_cb_(cfg_.task_id, pv.report);
            std::lock_guard<std::mutex> lk(pending_mu_);
            // Only clear the entry this call owns; a newer alarm may already
            // have replaced pending_ while this clip was transcoding.
            if (pending_.gen == pv.gen) pending_ = PendingVideo{};
        };
        bool ok = false;
        {
            std::error_code dec;
            const auto tsz = std::filesystem::exists(pv.tmp_path)
                                 ? static_cast<long long>(std::filesystem::file_size(pv.tmp_path, dec))
                                 : -1LL;
            log_info(cfg_.task_id + " finalize: tmp=" + pv.tmp_path +
                     " size=" + std::to_string(tsz) + " final=" + pv.final_path);
        }
        // The ring writer can publish the file just after request_clip()
        // returns on a busy box; retry briefly before declaring it missing.
        for (int i = 0; i < 30; ++i) {
            if (std::filesystem::exists(pv.tmp_path) &&
                std::filesystem::file_size(pv.tmp_path) > 1024)
                break;
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        if (std::filesystem::exists(pv.tmp_path) &&
            std::filesystem::file_size(pv.tmp_path) > 1024) {
            // The packet ring already wrote a valid MP4; remuxing it with
            // ffmpeg -c copy can drop packets whose PTS/DTS were rebased, so
            // move/copy the bytes unchanged.
            std::error_code ec;
            std::filesystem::rename(pv.tmp_path, pv.final_path, ec);
            if (ec) {
                ec.clear();
                std::filesystem::copy_file(pv.tmp_path, pv.final_path,
                                           std::filesystem::copy_options::overwrite_existing,
                                           ec);
                if (!ec) std::filesystem::remove(pv.tmp_path, ec);
            }
            ok = !ec && std::filesystem::exists(pv.final_path) &&
                 std::filesystem::file_size(pv.final_path) > 1024;
            if (!ok) log_warn(cfg_.task_id + " alarm clip move failed: " + ec.message());
        } else if (std::filesystem::exists(pv.final_path) &&
                   std::filesystem::file_size(pv.final_path) > 1024) {
            // 2026-12-14: the clip was already moved to its final path (a second
            // finalize for the same alarm, e.g. the next save_alarm finalizing a
            // still-pending entry).  The tmp file is gone but the video exists;
            // reporting NO video here is what made other channels lose their
            // alarm videos while the file sat on disk.
            ok = true;
            log_info(cfg_.task_id + " alarm clip already at " + pv.final_path);
        } else {
            log_warn(cfg_.task_id + " dump file missing: " + pv.tmp_path);
        }
        std::string reported;
        if (ok) {
            ensure_browser_mp4(pv.final_path);
            std::string why;
            bool playable = mp4_playable(pv.final_path, &why);
            if (!playable && mp4_is_hevc(pv.final_path)) {
                // A failed/partial transcode leaves the HEVC source in place;
                // try once more before giving up.
                log_warn(cfg_.task_id + " alarm clip not playable (" + why +
                         "), retrying transcode");
                ensure_browser_mp4(pv.final_path);
                playable = mp4_playable(pv.final_path, &why);
            }
            std::error_code sec;
            if (playable) {
                reported = pv.final_path;
                log_info(cfg_.task_id + " alarm clip ready " + pv.final_path +
                         " bytes=" + std::to_string(std::filesystem::file_size(
                                       pv.final_path, sec)));
            } else {
                // Never advertise a file the browser cannot play (the old
                // 0:00 clips).  Keep the file for diagnosis and tell the
                // operator through the log.
                log_warn(cfg_.task_id + " alarm clip unplayable " + pv.final_path +
                         " (" + why + "), reporting without video");
            }
        }
        finish(reported);
    }
    struct InferJob {
        std::shared_ptr<sail::BMImage> img;
        int64_t ts = 0;
        // Returns the pooled input buffer to the producer; called by the infer
        // thread once detect() is done with this frame.
        std::function<void()> release;
    };
    TaskConfig cfg_;
    std::mutex pending_cfg_mu_;
    TaskConfig pending_cfg_;
    bool has_pending_cfg_ = false;
    mutable std::mutex models_mu_;
    std::mutex roi_mu_;
    int group_ = 0;
    int slot_ = 0;
    AppConfig app_;
    ModelScheduler& scheduler_;
    DecodePool& decode_pool_;
    bool use_multi_ = false;
    // true when this task's source must go through the ffmpeg gateway (ISC and,
    // since 2026-12-04, RTSP) so the alarm packet ring sees the encoded stream.
    bool use_gateway_ = false;
    int open_fail_count_ = 0;
    SinglePreviewCallback single_cb_;
    PreviewCallback tile_cb_;
    TileFrameCallback tile_bm_cb_;
    DemandCallback want_single_;
    DemandCallback want_tile_;
    AlarmCallback alarm_cb_;
    bool no_preview_ = false;
    std::vector<std::unique_ptr<ModelRuntime>> models_;
    std::thread thread_;
    std::thread finalize_thread_;
    std::thread infer_thread_;
    std::mutex finalize_mu_;
    std::condition_variable finalize_cv_;
    std::deque<PendingVideo> finalize_q_;
    bool finalize_quit_ = false;
    std::mutex infer_mu_;
    std::condition_variable infer_cv_;
    // Pooled inference input buffers (see process_frame).  A fresh BMImage per
    // detect round leaked dmabuf handles (20h: 130 -> 1003), so two buffers are
    // allocated once and recycled after the infer thread releases them.
    std::shared_ptr<sail::BMImage> infer_buf_[2];
    std::atomic<bool> infer_buf_busy_[2]{{false}, {false}};
    int infer_buf_idx_ = 0;
    int infer_buf_w_ = 0, infer_buf_h_ = 0;
    int infer_buf_fmt_ = -1;
    std::deque<InferJob> infer_q_;
    std::atomic<bool> stop_{false};
    std::atomic<bool> debug_alarm_{false};
    std::atomic<bool> running_{false};
    std::atomic<bool> failed_{false};
    std::string error_;
    std::mutex jpeg_mutex_;
    std::shared_ptr<std::vector<unsigned char>> latest_jpeg_;
    std::mutex area_jpeg_mutex_;
    std::shared_ptr<std::vector<unsigned char>> latest_area_jpeg_;
    std::atomic<int64_t> area_request_ms_{0};
    std::atomic<bool> force_area_{false};
    std::mutex det_mutex_;
    struct DetSnapshot {
        int64_t ts = 0;
        std::vector<Detection> dets;
        std::vector<Detection> persons;
    };
    std::vector<Detection> dets_;
    std::vector<Detection> dets_persons_;
    std::deque<DetSnapshot> dets_history_;
    int64_t dets_ms_ = 0;
    int64_t last_alarm_ms_ = 0;
    int frame_w_ = 0;
    int frame_h_ = 0;
    int preview_w_ = 0;   // 0 => derive from source, cap 1920x1080 (downscale only)
    int preview_h_ = 0;
    int tile_w_ = 640;
    int tile_h_ = 360;
    // 2026-12-07: 100ms capped the single view at ~8 fps in practice (the
    // preview thread also renders the merge tile and the frame is scaled
    // first), which the user perceives as stutter.  The render itself costs
    // ~17 ms (singleMs), so a 66 ms budget is safe and gives ~15 fps.
    // 2026-12-14 (iteration 111): single-channel preview is capped at exactly
    // 10 fps (100 ms).  Sources slower than 10 fps are followed frame by frame
    // (the token bucket never invents frames).

    // Slightly ahead of the 10 fps target: the preview worker renders ~86% of
    // the due frames (measured 43/50 per 5 s), so an 85 ms slot lands on 10 fps.
    int preview_interval_ms_ = 85;
    // Diagnostics for the "single channel renders 3fps" investigation.
    uint64_t pv_calls_ = 0, pv_calls_prev_ = 0, pv_want_single_ = 0, pv_due_ = 0;
    uint64_t pv_busy_skip_ = 0, pv_rendered_ = 0;
    uint64_t pv_w_items_ = 0, pv_w_busy_ms_ = 0, pv_w_tile_n_ = 0, pv_w_single_n_ = 0;
    int pv_w_tile_ = 0, pv_w_single_ = 0;
    int64_t last_pv_w_stats_ = 0;
    int64_t last_pv_stats_ms_ = 0;
    int64_t next_due_ms_ = 0;
    int64_t tile_next_due_ms_ = 0;
    double src_fps_ = 0;
    double tokens_ = 1.0;
    // Merge wall is capped at 10 fps as well; when every channel in the group
    // is slower than 10 fps the wall simply follows the fastest tile.
    int64_t tile_interval_ms_ = 100;
    double tile_tokens_ = 1.0;
    int64_t tile_last_token_ms_ = 0;
    int64_t last_token_ms_ = 0;
    int64_t last_area_ms_ = 0;
    std::string upstream_url_;
    std::string ring_url_;
    std::string gateway_pid_;
    pid_t gateway_pid_num_ = 0;
    int port_dec_ = 0;
    int port_rec_ = 0;
    // Soft reconnect (decoder kept across a gateway restart, see run_single).
    // reuse_gateway_ports_ makes start_gateway keep the previous udp pair so the
    // decoder's URL still matches; soft_reconnects_ caps consecutive soft tries
    // before a full decoder rebuild (2), so a wedged decoder still recovers.
    bool reuse_gateway_ports_ = false;
    int soft_reconnects_ = 0;
    std::string source_url_;
    std::string ring_dir_;
    std::unique_ptr<AlarmRingRecorder> recorder_;
    // Set by the frame-watchdog thread when it had to start the gateway, so
    // the decode thread rebuilds the alarm packet ring before processing the
    // first recovered frame (see the watchdog block in start()).
    std::atomic<bool> recorder_restart_pending_{false};
    std::atomic<int> pre_alarm_seconds_{5};
    std::atomic<int> post_alarm_seconds_{5};
    std::thread preview_thread_;
    std::thread pub_thread_;
    int64_t last_single_pub_ms_ = 0;
    uint64_t pub_sends_ = 0;
    int64_t last_render_ms_ = 0;
    double render_dt_ms_ = 0.0;
    double pub_interval_ms_ = 0.0;
    std::atomic<int64_t> last_single_want_ms_{0};
    std::mutex preview_mu_;
    std::condition_variable preview_cv_;
    sail::BMImage preview_buf_[3];      // coalescing scaled preview buffers
    int preview_write_idx_ = 0;         // next buffer the decode thread prefers
    int preview_pending_idx_ = -1;      // guarded by preview_mu_
    int preview_reading_idx_ = -1;      // guarded by preview_mu_
    sail::BMImage* preview_hand_ptr_ = nullptr;  // buffer to publish as pending
    int preview_img_w_ = 0;             // size of preview_img_
    int preview_img_h_ = 0;
    sail::BMImage* preview_frame_ptr_ = nullptr;  // borrowed under preview_mu_
    sail::BMImage track_img_;           // pooled resize target for preview tracking
    int track_img_w_ = 0;
    int track_img_h_ = 0;
    sail::BMImage tile_img_;            // pooled merge tile (640x360)
    int tile_img_w_ = 0;
    int tile_img_h_ = 0;
    sail::BMImage tile_bgr_;            // pooled BGR tile handed to the merge
    int tile_bgr_w_ = 0;
    int tile_bgr_h_ = 0;
    // Pooled single-preview buffers (see render_preview_fast), keyed by
    // (format,size) so switching between the merge tile (640x360), 720p and
    // 1080p single views reuses the same dma-buf instead of allocating a new
    // BMImage on every mode switch (each alloc/free pair churns the BM heap).
    std::map<uint64_t, sail::BMImage> pv_scaled_pool_;
    std::map<uint64_t, sail::BMImage> pv_bgr_pool_;
    std::vector<Detection> preview_dets_;
    // Last non-empty merge-tile box set (short hold against 3 Hz snapshots).
    std::vector<Detection> last_tile_dets_;
    // Last non-empty target set for a local MP4 single view (box hold only, no
    // optical flow: see maybe_preview's file_source_ branch).
    std::vector<Detection> last_file_dets_;
    int64_t last_file_dets_ms_ = 0;
    // Last tracked single-view box set (LK runs at most every 120 ms).
    std::vector<Detection> tracked_out_;
    int64_t tracked_ms_ = 0;
    int64_t last_tile_dets_ms_ = 0;
    std::vector<PreviewTrack> preview_tracks_;
    cv::Mat preview_prev_gray_;
    int64_t preview_prev_ts_ = 0;
    int64_t preview_last_det_ts_ = 0;
    int64_t preview_det_interval_ms_ = 0;
    bool preview_want_single_ = false;
    bool preview_want_tile_ = false;
    bool preview_has_work_ = false;
    std::atomic<bool> preview_busy_{false};
    // Preview triage counters (2026-12-01): exposed through /task/list so a
    // slow channel can be attributed to decode cadence, tile render, single
    // render or status-card generation without attaching a profiler.
    std::atomic<uint64_t> frames_total_{0};
    std::atomic<int64_t> task_start_ms_{0};  // capacity: average decoded fps base
    std::atomic<int64_t> fps_win_ts_{0};     // capacity: rolling fps window start
    std::atomic<uint64_t> fps_win_frames_{0};
    std::atomic<double> fps_recent_{0.0};
    std::atomic<uint64_t> status_cards_{0};
    std::atomic<uint64_t> tile_renders_{0};
    std::atomic<uint64_t> single_renders_{0};
    std::atomic<int64_t> dbg_gap_ms_{0};
    std::atomic<int64_t> dbg_tile_ms_{0};
    std::atomic<int64_t> dbg_single_ms_{0};
    std::atomic<int64_t> dbg_track_ms_{0};
    // Inference demand controls (see constructor).
    // Draw-only person threshold.  Kept at the production 0.8: the runtime
    // deep pass reports no box at all on 测试_17 even at 0.5 while the offline
    // tile_probe finds 0.55 on the same frames, so lowering it only re-enabled
    // the 4K junk boxes without gaining the distant worker.  Next: instrument
    // the deep pass (tile rects + counts) to explain that discrepancy.
    float people_draw_conf_ = 0.8f;
    int detect_min_interval_ms_ = 350;   // per-task detect cadence cap (2.9 Hz)
    int people_deep_interval_ms_ = 1200;  // 4-tile deep people pass cadence
    size_t attr_models_per_round_ = 1000;  // 1000 = every crop algorithm each round
    size_t attr_turn_ = 0;               // round-robin cursor
    int max_crop_persons_ = 4;           // persons classified per round
    // A 4-head attribute classifier on a 30-40px-wide person crop is pure
    // noise (every worker comes back "no vest").  Production runs these on 4K
    // streams where a person is 200+ px; skip crops too small to classify.
    // Below ~48 px wide the 4-head vest head cannot separate "wearing" from
    // "not wearing" (测试_18: a 40 px worker in a yellow vest scores >=0.99
    // "no vest"), so those crops are skipped instead of being mislabelled.
    int attr_min_crop_w_ = 48;
    int attr_min_crop_h_ = 96;
    int64_t max_alg_interval_ms_ = 0;    // largest per-algorithm interval
    int64_t person_grace_ms_ = 900;      // keep a label while its algo skips
    int64_t last_pvprof_ms_ = 0;         // preview path profiling throttle
    int isc_rot_ = 0;                    // rotate ISC candidates after codec failures
    int upstream_hevc_ = -1;             // -1 unknown, 1 hevc, 0 other
    bool gateway_bsf_hevc_ = false;       // pass hevc_mp4toannexb to the gateway
    int64_t target_ttl_ms_ = 2000;       // alarm target survives this gap
    std::string last_badge_label_;
    int64_t last_badge_ms_ = 0;
    // AIDETECT_PROFILE: periodic detection/preview counters used to attribute
    // multi-task lag (detect round time, snapshot age, drawn boxes).
    int64_t last_prof_ms_ = 0;
    int64_t last_pvlog_ms_ = 0;
    std::map<std::string, cv::Mat> label_plates_;
    std::map<std::string, std::shared_ptr<sail::BMImage>> plate_cache_;
    // Normalized 0..1 ROI polygons from TaskAlgoConfigDetail (taskArea),
    // deduplicated across algorithms.  Production draws them as green lines
    // on single preview, merge tiles and alarm images.
    std::vector<std::vector<std::pair<float, float>>> roi_polygons_;
    std::mutex bar_bm_mu_;
    std::map<std::string, std::shared_ptr<sail::BMImage>> bar_bm_cache_;
    std::mutex status_text_mu_;
    std::string stream_status_ = "正在连接监控视频流...";
    // How long without a decoded frame before the channel is treated as really
    // down (status card).  See start()/status_thread_: 3 s painted cards over
    // healthy channels whenever the box was busy.
    std::atomic<int64_t> stall_since_ms_{0};
    std::atomic<bool> self_restart_request_{false};
    int64_t stream_stale_ms_ = [] {
        const char* e = std::getenv("AIDETECT_STREAM_STALE_MS");
        const long long v = e ? std::atoll(e) : 0;
        return v > 0 ? v : 10000LL;
    }();
    bool rect_warned_ = false;
    bool plate_warned_ = false;
    sail::Decoder* decoder_ = nullptr;
    // True only while sail's asynchronous decoder.dump() owns the decoder.
    // Ring/worker alarm clips must NOT set this: leaking the decoder on every
    // task stop drained the VPU decoder channels (bmvpu_dec_create failed).
    bool decoder_dump_used_ = false;
    int64_t last_status_ms_ = 0;
    std::atomic<int64_t> last_frame_ms_{0};
    std::atomic<int64_t> queued_frame_ms_{0};
    std::atomic<int64_t> current_frame_ms_{0};
    std::atomic<int64_t> started_ms_{0};
    std::atomic<int64_t> last_stall_restart_ms_{0};
    std::atomic<int> stall_restart_count_{0};
    std::atomic<bool> high_res_held_{false};
    bool file_source_ = false;
    int file_fps_ = -1;         // local file playback rate (paced decode)
    // AIDETECT_FILE_MAX_FPS: playback cap for local test files.  Default 0 =
    // SOURCE rate: a 25 fps clip must advance 25 frames per wall second, else
    // the content runs in slow motion (0.6x at 15 fps), which is exactly the
    // "MP4 通道时间比现实慢" report.  The preview layer decimates to 10~15 fps
    // on its own, so a high decode rate does not cost extra JPEG work.  The
    // 2026-12-05 VPU incident (2.5 Gpix/s) is still bounded by the per-source
    // cap below: files wider than 1920 are capped to 20 fps unless the env
    // overrides it.
    double file_max_fps_ = [] {
        const char* e = std::getenv("AIDETECT_FILE_MAX_FPS");
        return e ? std::atof(e) : 0.0;
    }();
    // Optional per-resolution cap used only when file_max_fps_ == 0.
    // 0 = no extra cap: a 25 fps clip really advances 25 frames per wall
    // second (real time).  Set AIDETECT_FILE_MAX_FPS if the VPU needs relief.
    double file_hicap_fps_ = 0.0;
    int64_t pace_t0_ms_ = 0;    // pacing anchor for local files
    int64_t paced_frames_ = 0;
    mutable std::mutex stream_err_mu_;
    std::string last_stream_error_;
    std::atomic<bool> ever_frame_{false};
    std::atomic<int64_t> last_progress_ms_{0};
    std::atomic<bool> need_recover_status_{false};
    std::atomic<bool> alarm_render_{false};
    std::atomic<int64_t> last_label_ms_{0};
    int64_t last_detect_ms_ = 0;
    std::string alarm_image_path_;
    std::thread status_thread_;
    PendingVideo pending_;
    cv::Ptr<cv::freetype::FreeType2> ft2_;
    std::atomic<bool> font_ok_{false};
};
}  // namespace aidetect













