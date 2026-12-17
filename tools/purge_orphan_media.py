#!/usr/bin/env python3
"""AI box alarm-media retention housekeeping (2026-12-17, v1.4.79).

The .NET backend (`AlarmService.DeleteSystemAlarmEventAsync`) deletes `tb_alarm`
rows older than the `RecordKeepAlarmInfo` parameter (days) and then removes each
row's image/video through `FileService.Delete`.  That runs only when a new
alarm is inserted, and it used to fail for every file: the AI reported absolute
host paths (`/data/CT/project/ai/inference/save/...`) while the .NET storage
root is `/app/wwwroot`, so `PathUtils.Combine` threw ArgumentOutOfRangeException
(DB rows were deleted, physical files were never removed).

v1.4.79 makes the AI report paths relative to DATA_ROOT (e.g.
`<task>/<vest>/img/20261217_180233.jpg`), and old `tb_alarm` rows were migrated
to the same form.  This script is the safety net for files that are already
orphaned and for any future failure:

  * reads `RecordKeepAlarmInfo` days from `tb_param_config` (<=0 disables);
  * removes files under --save-root older than N days that are NOT referenced
    by any `tb_alarm.img_path` / `video_path` (legacy absolute paths handled);
  * removes old files under --tmp-root / --log-root;
  * never touches `save/.state/`, referenced media, or newer files.

Layout (2026-12-17): alarm media lives under
/data/CT/project/ai/gh-aibox-src/alarm_events/{save,video_transtation}; the
legacy Python project stays at /data/CT/project/ai/inference (its log/ only).

Usage:
  purge_orphan_media.py [--dry-run] [--days N] [--db PATH]
                        [--save-root DIR] [--tmp-root DIR] [--log-root DIR]

Exit code 0 on success.  Intended to run daily via systemd timer
(tools/aibox-media-retention.service + .timer).
"""
import argparse
import os
import sqlite3
import sys
import time

DEFAULT_DB = "/data/transtation/db_data/data.db"
DEFAULT_BASE = "/data/CT/project/ai/gh-aibox-src/alarm_events"
SAVE_MARKER = "/inference/save/"


def read_days(db, override):
    if override is not None:
        return override
    if not os.path.exists(db):
        print(f"db not found: {db}", file=sys.stderr)
        return None
    try:
        con = sqlite3.connect(f"file:{db}?mode=ro", uri=True, timeout=10)
        row = con.execute(
            "select param_value from tb_param_config where code='RecordKeepAlarmInfo' "
            "and is_delete=0 limit 1").fetchone()
        con.close()
    except sqlite3.Error as e:
        print(f"read param failed: {e}", file=sys.stderr)
        return None
    if not row or row[0] is None:
        return None
    try:
        return int(float(str(row[0]).strip()))
    except ValueError:
        return None


def norm_ref(p, save_root):
    """Normalize an alarm media path from the DB to an absolute host path."""
    if not p:
        return None
    p = str(p).replace("\\", "/")
    marker = p.find(SAVE_MARKER)
    if marker >= 0:  # legacy/absolute path: rebase on the current save root
        rel = p[marker + len(SAVE_MARKER):].lstrip("/")
        return os.path.normpath(os.path.join(save_root, rel))
    if p.startswith("/"):
        return os.path.normpath(p)
    return os.path.normpath(os.path.join(save_root, p.lstrip("/")))


def load_referenced(db, save_root):
    refs = set()
    if not os.path.exists(db):
        return refs
    con = sqlite3.connect(f"file:{db}?mode=ro", uri=True, timeout=10)
    for img, video in con.execute("select img_path, video_path from tb_alarm"):
        for p in (img, video):
            n = norm_ref(p, save_root)
            if n:
                refs.add(n)
    con.close()
    return refs


def purge_tree(root, cutoff, dry_run, referenced=None, skip_state=False):
    removed = 0
    freed = 0
    if not root or not os.path.isdir(root):
        return removed, freed
    for dirpath, dirnames, filenames in os.walk(root):
        if skip_state:
            dirnames[:] = [d for d in dirnames if d != ".state"]
        for name in filenames:
            path = os.path.normpath(os.path.join(dirpath, name))
            try:
                st = os.lstat(path)
            except OSError:
                continue
            if st.st_mtime >= cutoff:
                continue
            if referenced is not None:
                if path in referenced:
                    continue
                if os.path.islink(path):
                    continue
            if dry_run:
                removed += 1
                freed += st.st_size
                continue
            try:
                os.remove(path)
                removed += 1
                freed += st.st_size
            except OSError as e:
                print(f"delete failed {path}: {e}", file=sys.stderr)
    # prune empty directories (never the root itself)
    if not dry_run:
        for dirpath, dirnames, filenames in os.walk(root, topdown=False):
            if os.path.normpath(dirpath) == os.path.normpath(root):
                continue
            if skip_state and os.path.basename(dirpath) == ".state":
                continue
            try:
                if not os.listdir(dirpath):
                    os.rmdir(dirpath)
            except OSError:
                pass
    return removed, freed


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--db", default=DEFAULT_DB)
    ap.add_argument("--save-root", default=DEFAULT_BASE + "/save")
    ap.add_argument("--tmp-root", default=DEFAULT_BASE + "/video_transtation")
    ap.add_argument("--log-root", default="/data/CT/project/ai/inference/log")
    ap.add_argument("--days", type=int, default=None)
    ap.add_argument("--dry-run", action="store_true")
    args = ap.parse_args()

    days = read_days(args.db, args.days)
    if days is None:
        print("RecordKeepAlarmInfo not found/invalid; nothing to do")
        return 0
    if days <= 0:
        print(f"RecordKeepAlarmInfo={days} (<=0: retention disabled); nothing to do")
        return 0

    cutoff = time.time() - days * 86400
    refs = load_referenced(args.db, args.save_root)
    print(f"days={days} cutoff={time.strftime('%Y-%m-%d %H:%M:%S', time.localtime(cutoff))} "
          f"referenced={len(refs)} dry_run={args.dry_run}")

    s_removed, s_freed = purge_tree(args.save_root, cutoff, args.dry_run,
                                    referenced=refs, skip_state=True)
    t_removed, t_freed = purge_tree(args.tmp_root, cutoff, args.dry_run)
    l_removed, l_freed = purge_tree(args.log_root, cutoff, args.dry_run)
    total = s_removed + t_removed + l_removed
    freed = s_freed + t_freed + l_freed
    print(f"save: removed={s_removed} freed={s_freed/1048576:.1f}MB | "
          f"tmp: removed={t_removed} freed={t_freed/1048576:.1f}MB | "
          f"log: removed={l_removed} freed={l_freed/1048576:.1f}MB | "
          f"total removed={total} freed={freed/1048576:.1f}MB")
    return 0


if __name__ == "__main__":
    sys.exit(main())
