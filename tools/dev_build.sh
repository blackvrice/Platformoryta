#!/usr/bin/env bash
# 개발용: build.cmd 로 빌드하고 실패한 번역 단위마다 첫 오류만 요약한다.  tools/dev_build.sh <build-preset> [targets...]
set -u
root="$(cd "$(dirname "$0")/.." && pwd)"
preset="$1"; shift
log="$root/build/last-build.log"
mkdir -p "$root/build"
( cd "$root" && cmd //c ".\\build.cmd --build --preset $preset $* -- -k 0" ) > "$log" 2>&1
status=$?
grep -E "error C|error LNK|fatal error|warning C|CMake Error" "$log" | sed -E 's#E:\\source\\Platformoryta\\##; s#C:\\Program Files.*\\include\\##' | awk '{ key=$1; if (!(key in seen) || seen[key] < 3) { print substr($0,1,300); seen[key]++ } }' | head -80
echo "exit=$status"
