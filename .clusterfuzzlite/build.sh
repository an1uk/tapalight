#!/bin/bash -eu
# Builds the libFuzzer target for the parsers. $CXX, $CXXFLAGS, $LIB_FUZZING_ENGINE and $OUT come from
# ClusterFuzzLite and set up the sanitizers and fuzzing engine. src/core/text.cpp needs Windows, so
# fuzz/text_portable.cpp stands in for it.
cd "$SRC/tapalight"
$CXX $CXXFLAGS -std=c++20 -Isrc $LIB_FUZZING_ENGINE fuzz/fuzz_parsers.cpp fuzz/text_portable.cpp \
    src/core/json.cpp src/core/status.cpp src/core/packets.cpp -o "$OUT/fuzz_parsers"
