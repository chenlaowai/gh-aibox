// Preprocess-path probe for the person detector: compares the bmcv paths used
// by aidetect (CSC via convert_format) and by test/aibox-model-web (BGR source,
// CSC = channel swap) on the same JPEG, printing max objectness for each.
// usage: people_path_probe model.bmodel image.jpg [alpha]
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <string>
#include <vector>
#include <opencv2/opencv.hpp>
#include <sail/cvwrapper.h>
#include <sail/engine.h>
#include <sail/tensor.h>

static float run(sail::Engine& engine, const std::string& graph,
                 const std::string& in_name, sail::Tensor& input,
                 std::map<std::string, sail::Tensor*>& outs) {
    std::map<std::string, sail::Tensor*> in_map{{in_name, &input}};
    engine.process(graph, in_map, outs);
    // people output: [1,N,9]; objectness is column 4.
    auto it = outs.begin();
    sail::Tensor* t = it->second;
    t->sync_d2s();
    std::vector<int> shape = engine.get_output_shape(graph, it->first);
    int cols = shape.size() >= 3 ? shape[2] : 9;
    int n = shape.size() >= 2 ? shape[1] : 0;
    const float* p = static_cast<const float*>(t->sys_data());
    float mx = 0.f;
    if (p) {
        for (int i = 0; i < n; ++i) mx = std::max(mx, p[i * cols + 4]);
    }
    return mx;
}

int main(int argc, char** argv) {
    if (argc < 3) {
        printf("usage: %s model.bmodel image.jpg [alpha]\n", argv[0]);
        return 2;
    }
    float alpha = argc > 3 ? atof(argv[3]) : 1.0f / 255.0f;
    cv::Mat img = cv::imread(argv[2], cv::IMREAD_COLOR);
    if (img.empty()) { printf("image read failed\n"); return 3; }
    printf("image=%dx%d alpha=%f\n", img.cols, img.rows, alpha);
    sail::Handle handle(0);
    sail::Bmcv bmcv(handle);
    sail::Engine engine(argv[1], 0, sail::IOMode::SYSIO);
    auto graphs = engine.get_graph_names();
    std::string graph = graphs[0];
    auto in_names = engine.get_input_names(graph);
    std::string in_name = in_names[0];
    auto in_shape = engine.get_input_shape(graph, in_name);
    int nw = in_shape[3], nh = in_shape[2];
    sail::Tensor input(handle, in_shape, engine.get_input_dtype(graph, in_name), true, true);
    std::map<std::string, sail::Tensor*> outs;
    std::vector<sail::Tensor*> storage;
    for (auto& n : engine.get_output_names(graph)) {
        auto t = new sail::Tensor(handle, engine.get_output_shape(graph, n),
                                  engine.get_output_dtype(graph, n), true, true);
        storage.push_back(t);
        outs[n] = t;
    }
    // letterbox 640x384-ish
    float ratio = std::min(static_cast<float>(nw) / img.cols,
                           static_cast<float>(nh) / img.rows);
    int tw = static_cast<int>(std::round(img.cols * ratio));
    int th = static_cast<int>(std::round(img.rows * ratio));
    sail::PaddingAtrr pad;
    pad.set_stx((nw - tw) / 2);
    pad.set_sty((nh - th) / 2);
    pad.set_w(tw);
    pad.set_h(th);
    pad.set_r(114);
    pad.set_g(114);
    pad.set_b(114);
    auto ab = std::make_tuple(std::make_pair(alpha, 0.0f),
                              std::make_pair(alpha, 0.0f),
                              std::make_pair(alpha, 0.0f));

    sail::BMImage src = sail::Bmcv::mat_to_bm_image(img);
    sail::BMImage resized(handle, nh, nw, src.format(), DATA_TYPE_EXT_1N_BYTE);
    bmcv.vpp_crop_and_resize_padding(src, resized, 0, 0, img.cols, img.rows, nw, nh,
                                     pad, bmcv_resize_algorithm::BMCV_INTER_LINEAR);
    sail::BMImage pre(handle, nh, nw, FORMAT_RGB_PLANAR, DATA_TYPE_EXT_FLOAT32);

    // A: C++ aidetect path: convert_format(RGB_PACKED) then convert_to.
    try {
        sail::BMImage rgb = bmcv.convert_format(resized, FORMAT_RGB_PACKED);
        bmcv.convert_to(rgb, pre, ab);
        bmcv.bm_image_to_tensor(pre, input);
        printf("A csc+convert_to max_obj=%.4f\n", run(engine, graph, in_name, input, outs));
    } catch (const std::exception& e) {
        printf("A FAILED: %s\n", e.what());
    }
    // B: direct convert_to (limited range).
    bmcv.convert_to(resized, pre, ab);
    bmcv.bm_image_to_tensor(pre, input);
    printf("B convert_to max_obj=%.4f\n", run(engine, graph, in_name, input, outs));
    // C: CPU R/B swap then direct convert_to (the demo's effective RGB input).
    cv::Mat rgbmat;
    cv::cvtColor(img, rgbmat, cv::COLOR_BGR2RGB);
    sail::BMImage src2 = sail::Bmcv::mat_to_bm_image(rgbmat);
    bmcv.vpp_crop_and_resize_padding(src2, resized, 0, 0, img.cols, img.rows, nw, nh,
                                     pad, bmcv_resize_algorithm::BMCV_INTER_LINEAR);
    bmcv.convert_to(resized, pre, ab);
    bmcv.bm_image_to_tensor(pre, input);
    printf("C swapped_src+convert_to max_obj=%.4f\n", run(engine, graph, in_name, input, outs));
    return 0;
}
