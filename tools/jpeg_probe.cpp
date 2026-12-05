// Measure the real cost of the JPEG paths available on this box.
//
//   sail::Bmcv::imencode -> cv::bmcv::toMAT (device->CPU copy) + cv::imencode
//                           (CPU libjpeg).  This is what aidetect used for every
//                           preview frame until 2026-12-01.
//   bmcv_image_jpeg_enc  -> hardware JPEG encoder (libbmcv), no CPU copy.
//
// Build: cmake --build build/aidetect --target jpeg_probe
// Run inside the container: /app/jpeg_probe
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include <opencv2/opencv.hpp>
#include <sail/cvwrapper.h>
#include <bmcv_api_ext.h>

static double nowms() {
    using namespace std::chrono;
    return duration<double, std::milli>(steady_clock::now().time_since_epoch()).count();
}

static void bench(int w, int h, const char* tag) {
    sail::Handle handle(0);
    sail::Bmcv bmcv(handle);
    cv::Mat m(h, w, CV_8UC3);
    cv::randu(m, cv::Scalar(0, 0, 0), cv::Scalar(255, 255, 255));
    sail::BMImage bgr = sail::Bmcv::mat_to_bm_image(m);
    std::string ext = ".jpg";

    double cpu_ms = 0;
    size_t cpu_sz = 0;
    for (int i = 0; i < 5; ++i) {
        std::vector<unsigned char> buf;
        const double t = nowms();
        bmcv.imencode(ext, bgr, buf);
        cpu_ms += nowms() - t;
        cpu_sz = buf.size();
        if (i == 0)
            printf("%s cpu_imencode first=%zu bytes markers=%d\n", tag, buf.size(),
                   (buf.size() > 3 && buf[0] == 0xFF && buf[1] == 0xD8) ? 1 : 0);
    }
    printf("%s cpu_imencode avg=%.1f ms bytes=%zu\n", tag, cpu_ms / 5, cpu_sz);

    const double t_conv = nowms();
    sail::BMImage nv12 = bmcv.vpp_convert_format(bgr, FORMAT_NV12);
    printf("%s bgr2nv12=%.1f ms\n", tag, nowms() - t_conv);
    if (nv12.width() <= 0) {
        printf("%s nv12 convert failed\n", tag);
        return;
    }

    double hw_ms = 0;
    size_t hw_sz = 0;
    for (int i = 0; i < 5; ++i) {
        bm_image img = nv12.data();
        void* data = nullptr;
        size_t size = 0;
        const double t = nowms();
        bm_status_t r = bmcv_image_jpeg_enc(handle.data(), 1, &img, &data, &size, 85);
        hw_ms += nowms() - t;
        if (r != BM_SUCCESS || !data || size == 0) {
            printf("%s hw_encode(nv12) FAILED rc=%d\n", tag, (int)r);
            if (data) free(data);
            return;
        }
        hw_sz = size;
        if (i == 0) {
            const unsigned char* p = static_cast<const unsigned char*>(data);
            printf("%s hw first=%zu bytes markers=%d\n", tag, size,
                   (size > 3 && p[0] == 0xFF && p[1] == 0xD8) ? 1 : 0);
            // Colour check: decode the hardware JPEG and compare channel means
            // with the source.  A wrong CSC (e.g. BT.601 vs 709) shows up here.
            std::vector<unsigned char> bytes(p, p + size);
            cv::Mat back = cv::imdecode(bytes, cv::IMREAD_COLOR);
            if (!back.empty()) {
                cv::Scalar a = cv::mean(m);
                cv::Scalar b = cv::mean(back);
                printf("%s colour src=(%.0f,%.0f,%.0f) dec=(%.0f,%.0f,%.0f)\n",
                       tag, a[0], a[1], a[2], b[0], b[1], b[2]);
            }
        }
        free(data);
    }
    printf("%s hw_encode(nv12) avg=%.1f ms bytes=%zu\n", tag, hw_ms / 5, hw_sz);

    // Does the encoder accept BGR directly?
    {
        bm_image img = bgr.data();
        void* data = nullptr;
        size_t size = 0;
        const double t = nowms();
        bm_status_t r = bmcv_image_jpeg_enc(handle.data(), 1, &img, &data, &size, 85);
        printf("%s hw_encode(bgr) rc=%d %.1f ms bytes=%zu\n", tag, (int)r,
               nowms() - t, size);
        if (data) free(data);
    }

    // Pooled NV12 buffer + int vpp_convert_format overload (the path the
    // service will use: one preallocated NV12 image per encoder thread).
    {
        sail::BMImage pool(handle, h, w, FORMAT_NV12, DATA_TYPE_EXT_1N_BYTE);
        int rc = bmcv.vpp_convert_format(bgr, pool);
        void* data = nullptr;
        size_t size = 0;
        const double t = nowms();
        bm_status_t r =
            bmcv_image_jpeg_enc(handle.data(), 1, &pool.data(), &data, &size, 85);
        printf("%s pooled convert rc=%d hw rc=%d %.1f ms bytes=%zu\n", tag, rc,
               (int)r, nowms() - t, size);
        if (data) {
            std::vector<unsigned char> bytes(static_cast<unsigned char*>(data),
                                             static_cast<unsigned char*>(data) + size);
            cv::Mat back = cv::imdecode(bytes, cv::IMREAD_COLOR);
            if (!back.empty()) {
                cv::Scalar a = cv::mean(m);
                cv::Scalar b = cv::mean(back);
                printf("%s pooled colour src=(%.0f,%.0f,%.0f) dec=(%.0f,%.0f,%.0f)\n",
                       tag, a[0], a[1], a[2], b[0], b[1], b[2]);
            }
            free(data);
        }
    }
}

int main() {
    bench(1920, 1080, "1080p");
    bench(1280, 720, "720p");
    bench(640, 360, "tile");
    return 0;
}
