#!/usr/bin/env bash
# mayhem/build.sh — build seasocks' fuzz harnesses (sanitized) and its Catch2 suite (normal flags).
# Runs in /mayhem as `mayhem`; offline-safe and re-runnable (Catch2 comes from the in-image deps cache).
set -euo pipefail
[ -n "${SOURCE_DATE_EPOCH:-}" ] || unset SOURCE_DATE_EPOCH

: "${SANITIZER_FLAGS=-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer}"
: "${DEBUG_FLAGS:=-g -gdwarf-3}"
: "${CC:=clang}" ; : "${CXX:=clang++}" ; : "${LIB_FUZZING_ENGINE:=-fsanitize=fuzzer}"
: "${MAYHEM_JOBS:=$(nproc)}"
: "${COVERAGE_FLAGS=}"
: "${SRC:=/mayhem}"
: "${CATCH2_SRC:=/opt/toolchains/deps/catch2-3.14.0/src}"
export SANITIZER_FLAGS DEBUG_FLAGS CC CXX LIB_FUZZING_ENGINE MAYHEM_JOBS COVERAGE_FLAGS

cd "$SRC"
COMMON=(-DUNITTESTS=OFF -DSEASOCKS_EXAMPLE_APP=OFF -DDEFLATE_SUPPORT=ON -DSEASOCKS_SHARED=OFF -DCMAKE_BUILD_TYPE=)

# 1) The library, sanitized. Two copies: with SanCov (-fsanitize=fuzzer-no-link) for the libFuzzer
#    binaries, and without for the run-once -standalone reproducers (which have no SanCov runtime when
#    SANITIZER_FLAGS is empty). The build-* dirs are covered by upstream's `build*` .gitignore entry.
cmake -S . -B build-fuzz "${COMMON[@]}" \
  -DCMAKE_C_FLAGS="$SANITIZER_FLAGS -fsanitize=fuzzer-no-link $DEBUG_FLAGS" \
  -DCMAKE_CXX_FLAGS="$SANITIZER_FLAGS -fsanitize=fuzzer-no-link $DEBUG_FLAGS"
cmake --build build-fuzz -j"$MAYHEM_JOBS" --target seasocks
cmake -S . -B build-standalone "${COMMON[@]}" \
  -DCMAKE_C_FLAGS="$SANITIZER_FLAGS $DEBUG_FLAGS" \
  -DCMAKE_CXX_FLAGS="$SANITIZER_FLAGS $DEBUG_FLAGS"
cmake --build build-standalone -j"$MAYHEM_JOBS" --target seasocks

# 2) Harnesses: libFuzzer binary + standalone reproducer each.
mkdir -p build-harness
$CXX $SANITIZER_FLAGS $DEBUG_FLAGS -c mayhem/lsan_off.cc -o build-harness/lsan_off.o
$CC $SANITIZER_FLAGS $DEBUG_FLAGS -c "$STANDALONE_FUZZ_MAIN" -o build-harness/standalone_main.o
for h in fuzz_http fuzz_hybi fuzz_hixie fuzz_crackeduri; do
  for kind in fuzz standalone; do
    if [ "$kind" = fuzz ]; then
      lib=build-fuzz; extra=("$LIB_FUZZING_ENGINE"); out="$SRC/$h"
    else
      lib=build-standalone; extra=(build-harness/standalone_main.o); out="$SRC/$h-standalone"
    fi
    $CXX -std=c++17 $SANITIZER_FLAGS $DEBUG_FLAGS -I src/main/c -I "$lib" \
      "mayhem/harnesses/$h.cpp" build-harness/lsan_off.o "${extra[@]}" \
      "$lib/src/main/c/libseasocks.a" -lz -lpthread -o "$out"
  done
done

# 3) Upstream's Catch2 suite (AllTests) with the project's normal flags, Catch2 from the deps cache.
cmake -S . -B build-tests -DUNITTESTS=ON -DSEASOCKS_EXAMPLE_APP=OFF -DDEFLATE_SUPPORT=ON \
  -DCMAKE_BUILD_TYPE=Release \
  -DFETCHCONTENT_SOURCE_DIR_CATCH2="$CATCH2_SRC" -DFETCHCONTENT_FULLY_DISCONNECTED=ON \
  -DCMAKE_C_FLAGS="$COVERAGE_FLAGS" -DCMAKE_CXX_FLAGS="$COVERAGE_FLAGS" \
  -DCMAKE_EXE_LINKER_FLAGS="$COVERAGE_FLAGS"
cmake --build build-tests -j"$MAYHEM_JOBS" --target AllTests
