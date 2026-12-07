#pragma once

// Optional hardware JPEG encoding for the preview path (single worker thread).
//
// Why not plain `sail::Bmcv::imencode`: it is NOT hardware.  It runs
//   cv::bmcv::toMAT   (whole frame copied device -> CPU)
//   cv::imencode      (libjpeg on the CPU)
// Measured on the box (2026-12-01, tools/jpeg_probe):
//   1080p: 25 ms idle, 110~150 ms while 36 streams decode
//   640x360: 10 ms idle, 100~120 ms loaded
// The production box instead encodes with the board JPEG encoder
// (`board::create_jpeg_encode` / `JpegEncoderInstance`, one instance per task,
// `MJpegInstance::anyWatcher()` gates it) and only falls back to
// `frameToJpegByCpu` for alarm images.
//
// A first attempt to use libbmcv's JPU encoder (`bmcv_image_jpeg_enc`) directly
// from the merge thread AND every task preview thread wedged the VPU/JPU driver
// (2026-12-01: zombie process, 9000 listening with no accept, `docker rm -f`
// hung, box reboot needed).  The JPU is a single shared engine, so this file
// funnels EVERY encode through one dedicated worker thread that owns its own
// sail::Handle/Bmcv and never runs concurrently with itself - the same shape as
// production's per-instance encoder, just shared.
//
// Safety: the worker can be given up on (2.5 s timeout) -> the path disables
// itself and callers fall back to the CPU encoder for the rest of the process
// lifetime.  Source images passed in are long-lived members (merge canvas / task
// preview buffer), so a timed-out worker still reading an old buffer cannot
// crash us - at worst it writes a torn JPEG into a buffer nobody looks at.
//
// Enabled by AIDETECT_HW_JPEG=1 (default off until it has a long soak).

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <thread>
#include <vector>

#include <bmcv_api_ext.h>
#include <opencv2/core.hpp>
#include <opencv2/core/bmcv.hpp>
#include <opencv2/imgcodecs.hpp>
#include <sail/cvwrapper.h>
#include "common.hpp"  // jpeg_hw_mutex()

namespace aidetect {

inline int hw_jpeg_quality() {
    const char* e = std::getenv("AIDETECT_JPEG_QUALITY");
    const int v = e ? std::atoi(e) : 0;
    if (v < 1) return 70;  // production JpegQualityOfAlarm=70 / preview medium
    return v > 100 ? 100 : v;
}

inline bool hw_jpeg_enabled_env() {
    const char* e = std::getenv("AIDETECT_HW_JPEG");
    return e && std::atoi(e) != 0;
}

class HwJpegWorker {
public:
    static HwJpegWorker& instance() {
        static HwJpegWorker w;
        return w;
    }

    bool disabled() const { return disabled_.load(); }

    // Encodes `src` (BGR/NV12 device image) into `out`.  Returns false when the
    // hardware path is unavailable or timed out; the caller must then fall back
    // to Bmcv::imencode (CPU).
    bool encode(sail::BMImage& src, std::vector<unsigned char>& out) {
        if (!hw_jpeg_enabled_env() || disabled_.load()) return false;
        if (src.width() <= 0 || src.height() <= 0) return false;
        std::lock_guard<std::mutex> call(call_m_);
        if (disabled_.load()) return false;
        {
            std::lock_guard<std::mutex> lk(m_);
            if (busy_) return false;  // single outstanding job only
            job_src_ = &src;
            job_out_ = &out;
            job_done_ = false;
            job_ok_ = false;
            busy_ = true;
        }
        cv_.notify_one();
        std::unique_lock<std::mutex> lk(m_);
        const bool finished =
            done_cv_.wait_for(lk, std::chrono::milliseconds(2500),
                              [&] { return job_done_; });
        busy_ = false;
        const bool ok = finished && job_ok_;
        job_src_ = nullptr;
        job_out_ = nullptr;
        if (!finished) {
            disabled_.store(true);
            log_warn("hw jpeg: encode timed out, disabling hardware path");
        }
        return ok;
    }

private:
    HwJpegWorker() {
        if (hw_jpeg_enabled_env()) {
            thread_ = std::thread([this] { loop(); });
        }
    }
    ~HwJpegWorker() {
        stop_.store(true);
        cv_.notify_all();
        if (thread_.joinable()) thread_.join();
    }

    void loop() {
        sail::Handle handle(0);
        sail::Bmcv bmcv(handle);
        sail::BMImage nv12;
        int nw = 0, nh = 0;
        const int quality = hw_jpeg_quality();
        while (!stop_.load()) {
            sail::BMImage* src = nullptr;
            std::vector<unsigned char>* out = nullptr;
            {
                std::unique_lock<std::mutex> lk(m_);
                cv_.wait_for(lk, std::chrono::milliseconds(200),
                             [&] { return stop_.load() || busy_; });
                if (stop_.load()) break;
                if (!busy_) continue;
                src = job_src_;
                out = job_out_;
            }
            bool ok = false;
            try {
                const int w = src->width();
                const int h = src->height();
                if (w > 0 && h > 0) {
                    if (nw != w || nh != h) {
                        nv12 = sail::BMImage(handle, h, w, FORMAT_NV12,
                                             DATA_TYPE_EXT_1N_BYTE);
                        nw = w;
                        nh = h;
                    }
                    if (bmcv.vpp_convert_format(*src, nv12) == 0) {
                        bm_image img = nv12.data();
                        void* data = nullptr;
                        size_t size = 0;
                        if (bmcv_image_jpeg_enc(handle.data(), 1, &img, &data,
                                                &size, quality) == BM_SUCCESS &&
                            data && size > 0) {
                            out->assign(static_cast<unsigned char*>(data),
                                        static_cast<unsigned char*>(data) + size);
                            ok = true;
                        }
                        if (data) free(data);
                    }
                }
            } catch (const std::exception& e) {
                log_warn(std::string("hw jpeg: ") + e.what());
            } catch (...) {
            }
            {
                std::lock_guard<std::mutex> lk(m_);
                job_ok_ = ok;
                job_done_ = true;
            }
            done_cv_.notify_all();
        }
    }

    std::thread thread_;
    std::mutex call_m_;              // one caller at a time (synchronous API)
    std::mutex m_;
    std::condition_variable cv_;      // worker wakeup
    std::condition_variable done_cv_; // caller wakeup
    sail::BMImage* job_src_ = nullptr;
    std::vector<unsigned char>* job_out_ = nullptr;
    bool busy_ = false;
    bool job_done_ = false;
    bool job_ok_ = false;
    std::atomic<bool> disabled_{false};
    std::atomic<bool> stop_{false};
};

// CPU encode with an explicit quality.  sail::Bmcv::imencode always uses
// libjpeg's default (95), which costs ~30% more encode time and ~2x the
// WebSocket bandwidth for a 1080p merge frame.  `toMAT` is the same
// device->CPU copy sail does internally, so this is a drop-in replacement that
// only adds the quality parameter.
inline bool encode_jpeg_cpu(sail::BMImage& img, std::vector<unsigned char>& out,
                            int quality) {
    if (img.width() <= 0 || img.height() <= 0) return false;
    try {
        bm_image bi = img.data();
        cv::Mat mat;
        if (cv::bmcv::toMAT(&bi, mat) != BM_SUCCESS || mat.empty()) return false;
        std::vector<int> params{cv::IMWRITE_JPEG_QUALITY, quality};
        out.clear();
        return cv::imencode(".jpg", mat, out, params) && !out.empty();
    } catch (...) {
        return false;
    }
}

// Convenience: hardware JPEG when enabled/working (single worker thread, see
// above), otherwise CPU libjpeg with AIDETECT_JPEG_QUALITY (default 70).
//
// 2026-12-07: the caller used to hold jpeg_hw_mutex() across this call.  That
// mutex exists because the JPU (sail::Bmcv::imencode / HwJpegWorker) is one
// shared engine, but it was also held during the CPU path's device->CPU copy
// (cv::bmcv::toMAT), which can block for seconds when the VPP queue is deep.
// A single blocked copy then froze EVERY preview (single + merge) while the
// decoders kept running - the "preview spins forever, detection still works"
// incident.  Only the JPU path needs serialising (and HwJpegWorker already
// serialises itself), so take the lock for the hardware attempt only.
inline bool encode_jpeg(sail::Bmcv& bmcv, sail::BMImage& img,
                        std::vector<unsigned char>& out) {
    if (hw_jpeg_enabled_env() && !HwJpegWorker::instance().disabled()) {
        std::lock_guard<std::mutex> lk(jpeg_hw_mutex());
        if (HwJpegWorker::instance().encode(img, out)) return true;
    }
    if (encode_jpeg_cpu(img, out, hw_jpeg_quality())) return true;
    out.clear();
    std::lock_guard<std::mutex> lk(jpeg_hw_mutex());
    std::string ext = ".jpg";
    return bmcv.imencode(ext, img, out) && !out.empty();
}

}  // namespace aidetect
