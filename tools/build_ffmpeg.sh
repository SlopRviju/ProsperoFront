#!/usr/bin/env bash
# license:BSD-3-Clause
#
# Build what ProsperoFront needs of FFmpeg: the reader of MP4s and the decoder of
# H.264, nothing else and none of its GPL parts.  tools/build_ffmpeg.sh ps5 | pc
#
set -euo pipefail
VERSION=8.1.4
SHA256=8155bdaf6640bfcec206d543a152832d1737a225eb64edf7d9e4f912f0f04bac
PS5_WORK="${PS5_WORK:-$HOME/ps5}"
export PS5_PAYLOAD_SDK="${PS5_PAYLOAD_SDK:-$PS5_WORK/ps5-payload-sdk}"
BIN="$PS5_PAYLOAD_SDK/bin"
WORK="$PS5_WORK/ext/ffmpeg"
mkdir -p "$WORK/$1"
cd "$WORK"

archive="ffmpeg-$VERSION.tar.xz"
[[ -f "$archive" ]] || curl -sSfL -o "$archive" "https://ffmpeg.org/releases/$archive" || wget -q -O "$archive" "https://ffmpeg.org/releases/$archive"
echo "$SHA256  $archive" | sha256sum -c -
[[ -d "ffmpeg-$VERSION" ]] || tar xf "$archive"
ln -sfn "ffmpeg-$VERSION" source

options=(--disable-everything --disable-autodetect --disable-programs --disable-doc --disable-avdevice --disable-avfilter --disable-swscale
	--disable-swresample --disable-network --disable-pthreads --disable-x86asm --disable-debug --disable-iconv --disable-runtime-cpudetect
	--enable-decoder=h264 --enable-parser=h264 --enable-demuxer=mov --enable-static --disable-shared --enable-pic)
case "$1" in
	ps5) options+=(--enable-cross-compile --target-os=freebsd --arch=x86_64 --cpu=znver2 --cc="$BIN/prospero-clang" --ar="$BIN/prospero-ar"
		--ranlib="$BIN/prospero-ranlib" --nm="$BIN/prospero-nm" --strip="$BIN/prospero-strip" --extra-cflags="-femulated-tls -ffunction-sections -fdata-sections -O2") ;;
	pc) options+=(--cc="${CC:-$(command -v clang-18 || command -v clang)}") ;;
	*) echo "ps5 or pc?" >&2; exit 2 ;;
esac
cd "$1"
"../source/configure" "${options[@]}" >configure.log
make -j"${JOBS:-$(( ($(nproc) + 1) / 2 ))}" >make.log 2>&1 || { tail -20 make.log >&2; exit 1; }
