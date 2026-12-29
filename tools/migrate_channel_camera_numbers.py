#!/usr/bin/env python3
"""把 tb_channel.code（相机编号）按生产盒子 MediaName 逻辑重新配置。

规则（与生产盒子 MediaName / 接收端 tb_video_device.code 对齐）：
- ISC 地址：取 cameraIndexCode（或 cameraIndexCode）
- gcloud://<code>：取 code
- RTSP 本地转流 /live/<设备码>_<流号>：设备码为 >=16 位纯数字且流号为纯数字时取设备码
- 其它 RTSP / 本地 MP4：没有可推导的平台设备码，保留当前 code

默认只预览（dry-run）；加 --apply 才写库。脚本会打印变更和重复的相机编号。
"""
import argparse
import datetime
import re
import sqlite3
from urllib.parse import parse_qs, unquote, urlsplit

DEFAULT_DB = "/data/transtation/db_data/data.db"


def resolve_camera_number(address, current_code):
    address = address or ""
    try:
        query = urlsplit(address).query
        if query:
            for key, values in parse_qs(query, keep_blank_values=True).items():
                if key.lower() == "cameraindexcode" and values and values[0].strip():
                    return values[0].strip(), "isc-cameraIndexCode"
    except Exception:
        pass

    if address.lower().startswith("gcloud://"):
        code = address[len("gcloud://"):]
        code = re.split(r"[/?#]", code, 1)[0]
        code = unquote(code.strip())
        if code:
            return code, "gcloud"

    try:
        parsed = urlsplit(address)
        if parsed.scheme.lower() == "rtsp":
            match = re.search(r"/live/([^/]+)$", parsed.path or "", re.I)
            if match:
                tail = match.group(1).strip("/")
                underscore = tail.rfind("_")
                if underscore > 0:
                    device_code = tail[:underscore]
                    stream_no = tail[underscore + 1:]
                    if (len(device_code) >= 16 and device_code.isdigit() and
                            stream_no.isdigit() and len(stream_no) > 0):
                        return device_code, "rtsp-live"
    except Exception:
        pass

    return current_code, "fallback-keep"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--db", default=DEFAULT_DB, help="SQLite data.db path")
    parser.add_argument("--apply", action="store_true", help="write changes (default dry-run)")
    args = parser.parse_args()

    conn = sqlite3.connect(args.db, timeout=30)
    conn.row_factory = sqlite3.Row
    rows = list(conn.execute(
        "select id, address, code, name from tb_channel where is_delete = 0 order by name"))

    changes = []
    kept = []
    by_code = {}
    for row in rows:
        new_code, rule = resolve_camera_number(row["address"], row["code"])
        new_code = (new_code or "").strip()
        by_code.setdefault(new_code, []).append(row)
        if new_code and new_code != (row["code"] or "").strip():
            changes.append((row, new_code, rule))
        else:
            kept.append((row, rule))

    print("channels={} changes={} kept={}".format(len(rows), len(changes), len(kept)))
    for row, new_code, rule in changes:
        print("CHANGE [{}] {}: {} -> {}".format(rule, row["name"], row["code"], new_code))
    print("duplicates of resulting camera numbers:")
    for code, items in by_code.items():
        if code and len(items) > 1:
            print("  DUP {} -> {}".format(code, [x["name"] for x in items]))
    kept_fallback = [x for x, rule in kept if rule == "fallback-keep"]
    print("fallback-keep (no derivable platform code): {}".format(len(kept_fallback)))
    for row in kept_fallback:
        print("  KEEP {}: {}".format(row["name"], row["code"]))

    if args.apply:
        now = datetime.datetime.now().strftime("%Y-%m-%d %H:%M:%S")
        with conn:
            for row, new_code, _rule in changes:
                conn.execute(
                    "update tb_channel set code = ?, modified = ? where id = ?",
                    (new_code, now, row["id"]))
        print("APPLIED {} channel code updates".format(len(changes)))
    else:
        print("DRY-RUN only; pass --apply to write")

    conn.close()


if __name__ == "__main__":
    main()
