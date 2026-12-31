#!/bin/bash
# Swap the nginx-served web bundle with the freshly built dist (with backup).
# 2026-12-31 (iteration 141): keep previously served hashed assets in the live
# dist so an open tab or cached old index.html referencing old chunk names does
# not 404 after a deploy (stale index-B3emaOcl.js incident). Hashed names are
# content-unique, so old files can coexist with the new build.
# Usage: put the new dist tar at /tmp/webdist.tgz (contents at tar root), then
#        bash deploy_web.sh
set -e
ROOT=/data/transtation/nginx/project/aibox
cd "$ROOT"
TS=$(date +%Y%m%d_%H%M%S)
cp -a dist "dist.bak_iter99_$TS"
rm -rf dist.new
mkdir -p dist.new
tar xzf /tmp/webdist.tgz -C dist.new
# Union of previously served assets: live dist + all kept backups.
if [ -d dist/assets ]; then
  cp -an dist/assets/. dist.new/assets/ 2>/dev/null || true
fi
for b in dist.bak_iter99_*; do
  [ -d "$b/assets" ] || continue
  cp -an "$b/assets/." dist.new/assets/ 2>/dev/null || true
done
# atomic-ish swap
mv dist dist.old_tmp
mv dist.new dist
rm -rf dist.old_tmp
echo "backup: $ROOT/dist.bak_iter99_$TS"
echo "assets: $(ls dist/assets | wc -l) files, $(du -sh dist/assets | cut -f1)"
ls -l dist/index.html
grep -o "drop stale preview frame" dist/assets/*.js | head -2 || true
curl -s -o /dev/null -w "web=%{http_code}\n" http://127.0.0.1/bi/current-preview || true
