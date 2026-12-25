# ClusterFuzzLite build image for the fuzz targets (fuzz/). The base image is pinned by digest.
FROM gcr.io/oss-fuzz-base/base-builder@sha256:036f688603a7b11d4128d130af99beb83f492b791ff874d8567982e6e6b01601
COPY . $SRC/tapalight
WORKDIR $SRC/tapalight
COPY .clusterfuzzlite/build.sh $SRC/
