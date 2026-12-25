#!/usr/bin/env bash
# usage: build_ffmpeg.sh <ffmpeg-src> <ndk> <arm64|arm> <outdir>   (FFmpeg n7.1.1, LGPL)
set -e
SRC=$(realpath $1); NDK=$(realpath $2); ARCH=$3; OUT=$(realpath -m $4)
BIN=$NDK/toolchains/llvm/prebuilt/linux-x86_64/bin
if [ $ARCH = arm64 ]; then CC=$BIN/aarch64-linux-android23-clang; CPU=armv8-a
else CC=$BIN/armv7a-linux-androideabi23-clang; CPU=armv7-a; fi
mkdir -p build-ff-$ARCH && cd build-ff-$ARCH
$SRC/configure --prefix=$OUT --target-os=android --arch=$ARCH --cpu=$CPU --enable-cross-compile \
  --cc=$CC --cxx=$CC++ --ar=$BIN/llvm-ar --nm=$BIN/llvm-nm --ranlib=$BIN/llvm-ranlib --strip=$BIN/llvm-strip \
  --enable-static --disable-shared --enable-pic --disable-autodetect --disable-programs --disable-doc \
  --disable-avdevice --disable-avfilter --disable-swresample --disable-network --disable-everything \
  --enable-jni --enable-mediacodec --enable-encoder=h264_mediacodec,mpeg4,aac --enable-muxer=mp4 --enable-protocol=file
make -j$(nproc) >/dev/null && make install >/dev/null
