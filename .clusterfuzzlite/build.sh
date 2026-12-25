#!/bin/bash -eu
# Builds the libFuzzer targets. $CXX, $CXXFLAGS, $LIB_FUZZING_ENGINE and $OUT come from
# ClusterFuzzLite and set up the sanitizers and fuzzing engine. src/core/text.cpp needs Windows, so
# fuzz/text_portable.cpp stands in for it.
cd "$SRC/tapalight"
$CXX $CXXFLAGS -std=c++20 -Isrc $LIB_FUZZING_ENGINE fuzz/fuzz_parsers.cpp fuzz/text_portable.cpp \
    src/core/json.cpp src/core/status.cpp src/core/packets.cpp -o "$OUT/fuzz_parsers"
# A tool's own readers have a target of their own, and words for the fuzzer to try.
$CXX $CXXFLAGS -std=c++20 -Isrc $LIB_FUZZING_ENGINE fuzz/fuzz_codex.cpp fuzz/text_portable.cpp \
    src/tools/codex_trust.cpp src/tools/codex_review.cpp -o "$OUT/fuzz_codex"
cp fuzz/fuzz_codex.dict "$OUT/"
