#!/usr/bin/env bash
# mayhem/build.sh — build the libsm64 fuzz harnesses (+ standalone reproducers) and the known-answer
# selftest. Runs in /mayhem as `mayhem`; offline and re-runnable.
set -euo pipefail
[ -n "${SOURCE_DATE_EPOCH:-}" ] || unset SOURCE_DATE_EPOCH
: "${SANITIZER_FLAGS=-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer}"
: "${DEBUG_FLAGS:=-g -gdwarf-3}"
: "${CC:=clang}" ; : "${CXX:=clang++}" ; : "${LIB_FUZZING_ENGINE:=-fsanitize=fuzzer}"
: "${MAYHEM_JOBS:=$(nproc)}"
: "${COVERAGE_FLAGS=}"
: "${STANDALONE_FUZZ_MAIN:=/opt/mayhem/StandaloneFuzzTargetMain.c}"
: "${SM64_MARIO_CACHE:=/opt/toolchains/deps/sm64-mario-06ec56df/src}"
export SANITIZER_FLAGS DEBUG_FLAGS CC CXX LIB_FUZZING_ENGINE MAYHEM_JOBS

cd "$SRC"

# 1) src/decomp/mario/{geo,model}.inc.{c,h}: upstream's Makefile generates these with
#    import-mario-geo.py, which downloads two decomp files. Run that same script against the
#    in-image copy of those files (gitignored output, so regenerate on every build).
python3 mayhem/import_mario_geo_offline.py "$SM64_MARIO_CACHE"

# 2) The library, compiled as upstream's Makefile does (its CFLAGS/defines, every .c under its
#    SRC_DIRS) but into a static archive, twice: sanitized+debug for the fuzzers, plain for the selftest.
DEFS="-fno-strict-aliasing -DSM64_LIB_EXPORT -DGBI_FLOATS -DVERSION_US -DNO_SEGMENTED_MEMORY -w -Isrc/decomp/include"
SRCS=$(ls src/*.c src/decomp/*.c src/decomp/engine/*.c src/decomp/game/*.c src/decomp/pc/*.c \
          src/decomp/mario/*.c src/decomp/tools/*.c src/decomp/audio/*.c)
build_lib() { # <out dir> <flags...>
  local out="$1"; shift
  rm -rf "$out"; mkdir -p "$out"
  printf '%s\n' $SRCS | xargs -P "$MAYHEM_JOBS" -I{} sh -c \
    'o="$0/$(echo "$1" | tr / _).o"; exec $CC -c $2 $3 "$1" -o "$o"' "$out" {} "$DEFS" "$*"
  ar rcs "$out/libsm64.a" "$out"/*.o
}
# FUZZ_FLAGS: SanCov on the library itself (fuzzer-no-link, unconditionally), and UBSan's
# `function` check relaxed: the decomp calls every geo-layout callback (Gfx *(*)(s32, struct
# GraphNode *, void *)) through a pointer cast from its real prototype, so that check fires on the
# first frame of every input. `shift-base` is relaxed too: the N64-era code left-shifts negative
# values and into the sign bit (geo layout command decoding, the big-endian readers in
# tools/convUtils.c) on every input; `shift-exponent` stays on. `pointer-overflow` is relaxed
# because libsm64 never allocates an N64 display list: gDisplayListHead stays NULL and the gSP*
# macros in rendering_graph_node.c only advance it (never dereference it) every frame. ASan (which
# still catches any real NULL/wild access) and every other UBSan check stay on and halting.
FUZZ_FLAGS="$SANITIZER_FLAGS -fno-sanitize=function,shift-base,pointer-overflow $DEBUG_FLAGS -fsanitize=fuzzer-no-link"
# The fuzz library alone is compiled with mayhem/state_section.h force-included: it puts the
# library's writable globals in their own sections so fuzz_audio can restore a fresh-process state
# before each input (mayhem/harnesses/sm64_state.h). Placement only; no code changes.
build_lib build/mayhem-fuzz $FUZZ_FLAGS -O1 -include mayhem/state_section.h
build_lib build/mayhem-test -O2 $COVERAGE_FLAGS

# 3) Harnesses: libFuzzer binary + standalone reproducer each, LSan disabled at build time.
$CXX $SANITIZER_FLAGS $DEBUG_FLAGS -c mayhem/lsan_off.cc -o build/mayhem-fuzz/lsan_off.o
$CC $SANITIZER_FLAGS $DEBUG_FLAGS -c "$STANDALONE_FUZZ_MAIN" -o build/mayhem-fuzz/standalone_main.o
for h in fuzz_mario fuzz_surfaces fuzz_rom_assets fuzz_audio; do
  $CC $FUZZ_FLAGS -O1 -Isrc -Isrc/decomp/include -c "mayhem/harnesses/$h.c" -o "build/mayhem-fuzz/$h.harness.o"
  $CXX $FUZZ_FLAGS $LIB_FUZZING_ENGINE "build/mayhem-fuzz/$h.harness.o" \
    build/mayhem-fuzz/libsm64.a build/mayhem-fuzz/lsan_off.o -lm -o "/mayhem/$h"
  $CXX $FUZZ_FLAGS build/mayhem-fuzz/standalone_main.o "build/mayhem-fuzz/$h.harness.o" \
    build/mayhem-fuzz/libsm64.a build/mayhem-fuzz/lsan_off.o -lm -o "/mayhem/$h-standalone"
done

# 4) Known-answer selftest (normal flags) for mayhem/test.sh.
$CC -O2 $COVERAGE_FLAGS -Isrc -Isrc/decomp/include mayhem/sm64_selftest.c build/mayhem-test/libsm64.a -lm \
  -o build/mayhem-test/sm64_selftest
