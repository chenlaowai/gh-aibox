#pragma once

// 集团安全云平台（安全视频云平台）视频流接入。
//
// 对接手册《安全视频云平台业务对接手册2026015-v1》5.2.2.1.4 播放预览：
//   GET /vic/cms/v1/camera/livestream
//       ?deviceNo=<摄像机编号>   （= 海康监控清单里「集团监控的code」）
//       &streamId=<0 主码流|1 辅码流1|2 辅码流2>
//       &outProtocol=<1 rtmp|2 hls|3 rtsp|...>
//   返回 data.rtspUrl / data.rtmpUrl / data.flvUrl / data.hlsUrl ...
//
// 鉴权（手册 4.2 / 4.5）：
//   X-VIC-APP-ID / X-VIC-TIMESTAMP(ms) / X-VIC-NONCE / X-VIC-SIGNATURE
//   signContent = "GET\n" + <path?query, 参数顺序与发送一致> + "\n" +
//                 timestamp + "\n" + nonce + "\n" + "" + "\n"
//   signature   = Base64(HMAC-SHA256(APPKEY, signContent))
//
// 通道地址（通道管理页只让用户填「视频code」，地址由前端拼成第一种形式）：
//   gcloud://<视频code>                         host/appid/appkey 用环境变量或默认值
//   gcloud://[appid:appkey@]<host>[:port]?code=<视频code>[&streamId=0][&protocol=http|https]
//
// 环境变量（可覆盖内置默认）：
//   AIDETECT_GCLOUD_HOST     默认 117.88.69.250:9193
//   AIDETECT_GCLOUD_SCHEME   默认 http（平台 9193 端口是明文 HTTP；https 也可用）
//   AIDETECT_GCLOUD_APPID    默认 844000673
//   AIDETECT_GCLOUD_APPKEY   默认（见 Impl::default_key，部署时建议用环境变量覆盖）
//   AIDETECT_GCLOUD_STREAM   默认 0（主码流）
//   AIDETECT_GCLOUD_PROTOCOL 默认 3（rtsp）；可设 1 用 rtmp

#include <chrono>
#include <map>
#include <mutex>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

#include "common.hpp"

namespace aidetect {

struct GcloudAddress {
    std::string scheme = "http";
    std::string host;
    std::string port;
    std::string appid;
    std::string appkey;
    std::string code;
    int stream_id = 0;
};

class GcloudResolver {
public:
    static std::string env_or(const char* name, const std::string& fallback) {
        const char* v = std::getenv(name);
        if (v && *v) return std::string(v);
        return fallback;
    }

    static GcloudAddress parse(const std::string& address) {
        GcloudAddress a;
        std::string rest = address;
        if (rest.rfind("gcloud://", 0) == 0) rest = rest.substr(9);
        std::string query;
        size_t q = rest.find('?');
        if (q != std::string::npos) {
            query = rest.substr(q + 1);
            rest = rest.substr(0, q);
        }
        std::map<std::string, std::string> qs;
        size_t pos = 0;
        while (pos < query.size()) {
            size_t amp = query.find('&', pos);
            std::string kv = query.substr(pos, amp == std::string::npos ? std::string::npos : amp - pos);
            size_t eq = kv.find('=');
            if (eq != std::string::npos) qs[kv.substr(0, eq)] = url_decode(kv.substr(eq + 1));
            pos = amp == std::string::npos ? query.size() : amp + 1;
        }
        std::string authority = rest;
        if (authority.rfind("http://", 0) == 0) {
            a.scheme = "http";
            authority = authority.substr(7);
        } else if (authority.rfind("https://", 0) == 0) {
            a.scheme = "https";
            authority = authority.substr(8);
        }
        // [appid:appkey@]host[:port]
        size_t at = authority.rfind('@');
        if (at != std::string::npos) {
            std::string cred = authority.substr(0, at);
            authority = authority.substr(at + 1);
            size_t colon = cred.find(':');
            if (colon != std::string::npos) {
                a.appid = cred.substr(0, colon);
                a.appkey = cred.substr(colon + 1);
            } else {
                a.appid = cred;
            }
        }
        if (qs.count("code")) {
            a.code = qs["code"];
            if (!authority.empty()) parse_host(authority, a);
        } else if (qs.count("deviceNo")) {
            a.code = qs["deviceNo"];
            if (!authority.empty()) parse_host(authority, a);
        } else if (!authority.empty() && authority.find('.') == std::string::npos &&
                   authority.find(':') == std::string::npos) {
            // gcloud://<code>
            a.code = authority;
            authority.clear();
        } else if (!authority.empty()) {
            parse_host(authority, a);
        }
        if (qs.count("appid")) a.appid = qs["appid"];
        if (qs.count("appkey")) a.appkey = qs["appkey"];
        if (qs.count("streamId")) {
            try { a.stream_id = std::stoi(qs["streamId"]); } catch (...) {}
        }
        if (qs.count("protocol")) {
            std::string p = qs["protocol"];
            if (p == "http" || p == "https") a.scheme = p;
        }
        if (a.code.empty()) {
            throw std::runtime_error("gcloud address has no video code: " + address);
        }
        if (a.host.empty()) {
            // Default endpoint (development told us 117.88.69.250:9193).
            std::string def = env_or("AIDETECT_GCLOUD_HOST", "117.88.69.250:9193");
            parse_host(def, a);
        }
        if (a.scheme.empty()) a.scheme = "http";
        std::string env_scheme = env_or("AIDETECT_GCLOUD_SCHEME", "");
        if (!env_scheme.empty() && qs.find("protocol") == qs.end()) a.scheme = env_scheme;
        if (a.scheme != "http" && a.scheme != "https") a.scheme = "http";
        if (a.port.empty()) a.port = (a.scheme == "https") ? "443" : "80";
        if (a.appid.empty()) a.appid = env_or("AIDETECT_GCLOUD_APPID", "844000673");
        if (a.appkey.empty())
            a.appkey = env_or("AIDETECT_GCLOUD_APPKEY",
                              "Ig22QAh2TN$zaxTlR4FyrgXlmO0WryU1");
        std::string env_stream = env_or("AIDETECT_GCLOUD_STREAM", "");
        if (!env_stream.empty() && qs.find("streamId") == qs.end()) {
            try { a.stream_id = std::stoi(env_stream); } catch (...) {}
        }
        return a;
    }

    // Resolve a gcloud:// channel address to a playable stream URL.
    static std::string resolve(const std::string& address) {
        GcloudAddress a = parse(address);
        std::string cache_key = a.scheme + "://" + a.host + ":" + a.port + "|" +
                                a.code + "|" + std::to_string(a.stream_id) + "|" +
                                a.appid;
        long long now = now_ms();
        std::string stale;
        {
            std::lock_guard<std::mutex> lk(cache_mu());
            auto it = cache_.find(cache_key);
            if (it != cache_.end()) {
                if (now - it->second.second < 300000) return it->second.first;
                stale = it->second.first;
            }
        }
        int out_protocol = 3;
        std::string env_proto = env_or("AIDETECT_GCLOUD_PROTOCOL", "");
        if (!env_proto.empty()) {
            try { out_protocol = std::stoi(env_proto); } catch (...) {}
        }
        std::string path = "/vic/cms/v1/camera/livestream?deviceNo=" +
                           url_encode(a.code) + "&streamId=" +
                           std::to_string(a.stream_id) + "&outProtocol=" +
                           std::to_string(out_protocol);
        std::string ts = std::to_string(now);
        std::string nonce = random_nonce(20);
        std::string sign_content = "GET\n" + path + "\n" + ts + "\n" + nonce + "\n\n";
        std::string digest = hmac_sha256(a.appkey, sign_content);
        std::string sig = base64_encode(
            reinterpret_cast<const unsigned char*>(digest.data()), digest.size());
        std::map<std::string, std::string> headers{
            {"X-VIC-APP-ID", a.appid},
            {"X-VIC-TIMESTAMP", ts},
            {"X-VIC-NONCE", nonce},
            {"X-VIC-SIGNATURE", sig}};
        std::string url = a.scheme + "://" + a.host + ":" + a.port + path;
        log_info("GCLOUD resolve host=" + a.host + ":" + a.port + " code=" + a.code +
                 " stream=" + std::to_string(a.stream_id) +
                 " outProtocol=" + std::to_string(out_protocol));
        std::string out;
        try {
            auto resp = HttpClient::get(url, headers, 8000);
            if (resp.status < 200 || resp.status >= 300) {
                throw std::runtime_error("HTTP " + std::to_string(resp.status) +
                                         " " + resp.body.substr(0, 120));
            }
            auto j = Json::parse(resp.body);
            int code = -1;
            if (j.contains("code")) {
                if (j["code"].is_number()) code = j["code"].get<int>();
                else if (j["code"].is_string()) {
                    try { code = std::stoi(j["code"].get<std::string>()); } catch (...) {}
                }
            }
            if (code != 0) {
                std::string msg = j.value("message", std::string("unknown"));
                throw std::runtime_error("code=" + std::to_string(code) + " " + msg);
            }
            if (!j.contains("data") || !j["data"].is_object()) {
                throw std::runtime_error("response missing data");
            }
            const Json& d = j["data"];
            auto pick = [&](const char* k) -> std::string {
                if (d.contains(k) && d[k].is_string()) return d[k].get<std::string>();
                return "";
            };
            // Prefer the protocol we asked for, then the alternatives.
            if (out_protocol == 3) {
                out = pick("rtspUrl");
                if (out.empty()) out = pick("rtmpUrl");
            } else if (out_protocol == 1) {
                out = pick("rtmpUrl");
                if (out.empty()) out = pick("rtspUrl");
            }
            if (out.empty()) out = pick("rtspUrl");
            if (out.empty()) out = pick("rtmpUrl");
            if (out.empty()) out = pick("flvUrl");
            if (out.empty()) out = pick("httpsFlvUrl");
            if (out.empty()) out = pick("hlsUrl");
            if (out.empty()) out = pick("httpsHlsUrl");
            if (out.empty()) throw std::runtime_error("no stream url in response");
        } catch (const std::exception& e) {
            if (!stale.empty()) {
                log_warn(std::string("GCLOUD resolve failed (") + e.what() +
                         "), reusing cached url for " + a.code);
                return stale;
            }
            throw std::runtime_error(std::string("GCLOUD: ") + e.what());
        }
        {
            std::lock_guard<std::mutex> lk(cache_mu());
            cache_[cache_key] = {out, now};
        }
        log_info("GCLOUD resolved " + a.code + " -> " + out.substr(0, out.find('?')));
        return out;
    }

    static void clear_cache() {
        std::lock_guard<std::mutex> lk(cache_mu());
        cache_.clear();
    }

    // Small helper so callers can show the code without the credentials.
    static std::string code_of(const std::string& address) {
        try { return parse(address).code; } catch (...) { return ""; }
    }

private:
    static std::mutex& cache_mu() {
        static std::mutex m;
        return m;
    }
    static long long now_ms() {
        return std::chrono::duration_cast<std::chrono::milliseconds>(
                   std::chrono::system_clock::now().time_since_epoch())
            .count();
    }
    static void parse_host(const std::string& authority, GcloudAddress& a) {
        std::string h = authority;
        std::string port;
        // IPv6 literals are not expected here; keep the simple host:port rule.
        size_t colon = h.rfind(':');
        if (colon != std::string::npos) {
            port = h.substr(colon + 1);
            h = h.substr(0, colon);
        }
        if (!h.empty()) a.host = h;
        if (!port.empty()) a.port = port;
    }
    static std::string url_decode(const std::string& s) {
        std::string out;
        for (size_t i = 0; i < s.size(); ++i) {
            if (s[i] == '%' && i + 2 < s.size()) {
                auto hex = [](char c) -> int {
                    if (c >= '0' && c <= '9') return c - '0';
                    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
                    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
                    return -1;
                };
                int hi = hex(s[i + 1]), lo = hex(s[i + 2]);
                if (hi >= 0 && lo >= 0) {
                    out.push_back(static_cast<char>((hi << 4) | lo));
                    i += 2;
                    continue;
                }
            }
            out.push_back(s[i]);
        }
        return out;
    }
    static std::string random_nonce(size_t n) {
        static const char* chars =
            "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
        std::random_device rd;
        std::mt19937 gen(rd());
        std::uniform_int_distribution<int> dist(0, 61);
        std::string out;
        out.reserve(n);
        for (size_t i = 0; i < n; ++i) out.push_back(chars[dist(gen)]);
        return out;
    }
    inline static std::map<std::string, std::pair<std::string, long long>> cache_ =
        {};
};

}  // namespace aidetect
