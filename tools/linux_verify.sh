#!/bin/sh
# Linux 검증 빌드 (CMake 가 없는 컨테이너용). Axiontela (읽기 전용) + Platformoryta + 테스트를 clang++ 로 직접 컴파일하고
# 비 root 사용자로 테스트를 실행한다. CMake 빌드를 대신하지 않는다 — 소스가 Linux 에서 컴파일 · 동작하는지 확인하는 도구.
#
#   docker run --rm -v <Platformoryta>:/src:ro -v <Axiontela>:/axiontela:ro -v <out>:/out IMAGE sh /src/tools/linux_verify.sh [build|test|all]
#
# 환경: CXX (기본 /usr/lib/llvm-21/bin/clang++), JOBS (기본 nproc), WERROR=1 이면 경고를 오류로.
set -eu
MODE="${1:-all}"
SRC=/src
AX=/axiontela
OUT=/out
CXX="${CXX:-/usr/lib/llvm-21/bin/clang++}"
JOBS="${JOBS:-$(nproc)}"
GEN="$OUT/generated"
mkdir -p "$GEN/platformoryta" "$GEN/axiontela/base" "$OUT/obj" "$OUT/bin"

AXVER=$(sed -n 's/.*"version"[^"]*"\([0-9.]*\)".*/\1/p' "$SRC/axiontela.lock.json" | head -1)
AXMAJ=$(echo "$AXVER" | cut -d. -f1); AXMIN=$(echo "$AXVER" | cut -d. -f2); AXPAT=$(echo "$AXVER" | cut -d. -f3)
VER=$(cat "$SRC/VERSION" | tr -d ' \r\n')
MAJ=$(echo "$VER" | cut -d. -f1); MIN=$(echo "$VER" | cut -d. -f2); PAT=$(echo "$VER" | cut -d. -f3)

gen() { # in out sed-expr...
    in=$1; out=$2; shift 2
    sed "$@" "$in" > "$out.tmp"
    if ! cmp -s "$out.tmp" "$out" 2>/dev/null; then mv "$out.tmp" "$out"; else rm -f "$out.tmp"; fi
}
gen "$AX/cmake/Version.hpp.in" "$GEN/axiontela/base/Version.hpp" \
    -e "s/@PROJECT_VERSION_MAJOR@/$AXMAJ/g" -e "s/@PROJECT_VERSION_MINOR@/$AXMIN/g" -e "s/@PROJECT_VERSION_PATCH@/$AXPAT/g" \
    -e "s/@PROJECT_VERSION@/$AXVER/g" -e "s/@AXIONTELA_GIT_COMMIT@/unknown/g"
gen "$SRC/cmake/Version.hpp.in" "$GEN/platformoryta/Version.hpp" \
    -e "s/@PROJECT_VERSION_MAJOR@/$MAJ/g" -e "s/@PROJECT_VERSION_MINOR@/$MIN/g" -e "s/@PROJECT_VERSION_PATCH@/$PAT/g" \
    -e "s/@PROJECT_VERSION@/$VER/g" -e "s/@PLATFORMORYTA_GIT_COMMIT@/unknown/g" \
    -e "s/@PLATFORMORYTA_AXIONTELA_VERSION@/$AXVER/g" -e "s/@[A-Z_]*AXIONTELA[A-Z_]*@/$AXVER/g"
gen "$SRC/cmake/Config.hpp.in" "$GEN/platformoryta/Config.hpp" \
    -e "s/@PLATFORMORYTA_HAS_DIALOG@/1/g" -e "s/@PLATFORMORYTA_HAS_CLIPBOARD@/1/g" -e "s/@PLATFORMORYTA_HAS_INTEGRATION@/1/g" \
    -e "s/@PLATFORMORYTA_SHARED@/0/g" -e 's/#cmakedefine01 \([A-Z_]*\)/#define \1 1/'

WARN="-Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wsign-conversion -Wnon-virtual-dtor -Wold-style-cast -Woverloaded-virtual"
[ "${WERROR:-0}" = 1 ] && WARN="$WARN -Werror"
BASE="-std=c++23 -g -O1 -fPIC -pthread -fvisibility=hidden -fvisibility-inlines-hidden"
AXINC="-I$AX/include -I$GEN"
PINC="-I$SRC/include -I$GEN $AXINC"

# 컴파일 목록: "출력|플래그|소스"
LIST="$OUT/compile.list"
: > "$LIST"
for f in "$AX"/src/base/*.cpp "$AX"/src/text/*.cpp "$AX"/src/platform/*.cpp "$AX"/src/platform/posix/*.cpp \
         "$AX"/src/threading/*.cpp "$AX"/src/threading/posix/*.cpp "$AX"/src/system/linux/*.cpp; do
    [ -f "$f" ] || continue
    echo "$OUT/obj/ax_$(echo "${f#$AX/src/}" | tr '/' '_').o|$BASE $AXINC -I$AX/src|$f" >> "$LIST"
done
for f in "$SRC"/src/common/*.cpp "$SRC"/src/backends/posix/*.cpp "$SRC"/src/backends/linux/*.cpp; do
    echo "$OUT/obj/p_$(echo "${f#$SRC/src/}" | tr '/' '_').o|$BASE $WARN $PINC -I$SRC/src -DPLATFORMORYTA_BUILDING=1|$f" >> "$LIST"
done
TINC="$PINC -I$SRC/src -I$SRC/tests/support -isystem $SRC/tests/third_party -DDOCTEST_CONFIG_USE_STD_HEADERS \
 -DPLATFORMORYTA_TEST_CHILD=\"$OUT/bin/platformoryta_test_child\" -DPLATFORMORYTA_TEST_LIBRARY=\"$OUT/bin/platformoryta_test_library.so\""
for f in "$SRC"/tests/main.cpp "$SRC"/tests/support/TestSupport.cpp "$SRC"/tests/unit/*.cpp "$SRC"/tests/integration/*.cpp "$SRC"/tests/platform/*.cpp; do
    echo "$OUT/obj/t_$(echo "${f#$SRC/tests/}" | tr '/' '_').o|$BASE $WARN $TINC|$f" >> "$LIST"
done

build() {
    # 헤더가 바뀌었으면 모두 다시 (의존성 추적 없음 — 단순함 우선)
    STAMP="$OUT/headers.stamp"
    if [ -f "$STAMP" ] && [ -n "$(find "$SRC/include" "$SRC/src" "$SRC/tests" "$AX/include" -name '*.h*' -newer "$STAMP" -o -name '*.inl' -newer "$STAMP" | head -1)" ]; then
        rm -f "$OUT"/obj/*.o
    fi
    : > "$OUT/build.log"
    export CXX OUT
    # shellcheck disable=SC2016
    tr '\n' '\0' < "$LIST" | xargs -0 -P "$JOBS" -n 1 sh -c '
        line=$1; o=${line%%|*}; rest=${line#*|}; flags=${rest%%|*}; s=${rest#*|}
        if [ ! -f "$o" ] || [ "$s" -nt "$o" ]; then
            if ! $CXX $flags -c "$s" -o "$o" > "$o.log" 2>&1; then echo "FAILED $s"; rm -f "$o"; fi
            cat "$o.log" >> "$OUT/build.log"; rm -f "$o.log"
        fi' _ || true
    touch "$STAMP"
    if grep -q "error:" "$OUT/build.log"; then
        grep -E "error:|warning:" "$OUT/build.log" | sort | uniq | head -80
        echo "BUILD FAILED"; exit 1
    fi
    nw=$(grep -c "warning:" "$OUT/build.log" || true)
    echo "compile ok ($nw warnings)"
    grep "warning:" "$OUT/build.log" | sort | uniq | head -60 || true
    rm -f "$OUT/libPlatformoryta.a"
    ar rcs "$OUT/libPlatformoryta.a" "$OUT"/obj/p_*.o "$OUT"/obj/ax_*.o
    $CXX $BASE "$SRC/tests/support/TestChild.cpp" -o "$OUT/bin/platformoryta_test_child"
    $CXX $BASE -shared "$SRC/tests/support/TestLibrary.cpp" -o "$OUT/bin/platformoryta_test_library.so"
    for k in unit integration platform; do
        $CXX $BASE -o "$OUT/bin/tests_$k" "$OUT"/obj/t_main.cpp.o "$OUT"/obj/t_support_TestSupport.cpp.o "$OUT"/obj/t_${k}_*.o \
            "$OUT/libPlatformoryta.a" -ldl
    done
    echo "link ok"
}

runtests() {
    id tester >/dev/null 2>&1 || useradd -m -s /bin/sh tester
    chmod -R a+rX "$OUT/bin"
    rc=0
    for k in unit integration platform; do
        echo "=== $k ==="
        su tester -c "cd /tmp && $OUT/bin/tests_$k --no-intro=true ${TEST_ARGS:-}" || rc=1
    done
    return $rc
}

case "$MODE" in
build) build ;;
test) runtests ;;
all) build && runtests ;;
esac
