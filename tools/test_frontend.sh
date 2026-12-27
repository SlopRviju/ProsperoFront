#!/usr/bin/env bash
# license:BSD-3-Clause
#
# Try the frontend on a PC: tools/test_frontend.sh [<folder for its screens>]
# Needs MAME's sources (for the fonts and the image reader), clang and zlib.
#
set -euo pipefail
FRONTEND="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
# the code shared with ProsperoArcade: its submodule, or the folder this one is in
PROJECT="${ARCADE_DIR:-$FRONTEND/ProsperoArcade}"
[[ -d "$PROJECT/src/osd/ps5" ]] || PROJECT="$(dirname "$FRONTEND")"
[[ -d "$PROJECT/src/osd/ps5" ]] || { echo "ProsperoArcade is missing: git submodule update --init" >&2; exit 2; }
PS5_WORK="${PS5_WORK:-$HOME/ps5}"
MAME_SRC="${MAME_SRC:-$PS5_WORK/mame}"
CXX="${CXX:-$(command -v clang++-18 || command -v clang++)}"
SHARED="$PROJECT/src/osd/ps5"
OUT="$PS5_WORK/frontend/test"
FFMPEG="$PS5_WORK/ext/ffmpeg"
[[ -f "$FFMPEG/pc/libavcodec/libavcodec.a" ]] || bash "$FRONTEND/tools/build_ffmpeg.sh" pc
mkdir -p "$OUT"

[[ -f "$PS5_WORK/frontend/mame.tsv" ]] || python3 "$FRONTEND/tools/make_games.py" "$MAME_SRC" "$PS5_WORK/frontend/mame.tsv"
python3 "$PROJECT/tools/make_font.py" "$MAME_SRC" "$OUT" >/dev/null

# MAME's reader of CHDs, built once and without the checks
MAME_LIB="$OUT/libmamechd.a"
if [[ ! -f "$MAME_LIB" ]]; then
	mkdir -p "$OUT/mame"
	U="$MAME_SRC/src/lib/util" T="$MAME_SRC/3rdparty"
	export CXX OUT U T
	printf '%s\n' "$U"/{chd,chdcodec,cdrom,avhuff,huffman,flac,hashing,md5,corefile,corestr,ioprocs,strformat,path,unicode,vecstream,palette,bitmap}.cpp \
		"$T"/zstd/lib/{common,compress,decompress}/*.c "$T"/lzma/C/{Alloc,CpuArch,LzFind,LzFindOpt,LzmaDec,LzmaEnc}.c "$T"/utf8proc/utf8proc.c \
		"$T"/flac/src/libFLAC/{bitmath,bitreader,bitwriter,cpu,crc,fixed,float,format,lpc,md5,memory,metadata_iterators,metadata_object,stream_decoder,stream_encoder,stream_encoder_framing,window}.c |
	xargs -P 8 -I{} bash -c 'set -e; f="$1"; o="$OUT/mame/$(basename "$(dirname "$f")")_$(basename "$f").o"; case "$f" in
		*.cpp) "$CXX" -std=c++20 -O2 -w -DLSB_FIRST -DCRLF=2 -DFLAC__NO_DLL -DUTF8PROC_STATIC -I "$U" -I "$U/.." -I "$U/../../osd" -I "$T" -I "$T/flac/include" -I "$T/zstd/lib" -I "$T/utf8proc" -c "$f" -o "$o" ;;
		*) "$CXX" -x c -O2 -w -DNDEBUG -DXXH_NAMESPACE=ZSTD_ -DDEBUGLEVEL=0 -DZSTD_DISABLE_ASM -DZ7_ST -DUTF8PROC_STATIC -DFLAC__NO_DLL -DPACKAGE_VERSION="\"0\"" -DFLAC__HAS_OGG=0 -DHAVE_LROUND=1 -DHAVE_FSEEKO -DHAVE_INTTYPES_H -DHAVE_STDINT_H -DHAVE_STDBOOL_H -DHAVE_STDIO_H -DHAVE_STDLIB_H -DHAVE_STRING_H -DCPU_IS_BIG_ENDIAN=0 -DCPU_IS_LITTLE_ENDIAN=1 -DWORDS_BIGENDIAN=0 -D_FILE_OFFSET_BITS=64 -D_LARGEFILE_SOURCE -I "$T/flac/src/libFLAC/include" -I "$T/flac/include" -I "$T/flac/src" -c "$f" -o "$o" ;;
	esac' _ {}
	ar rcs "$MAME_LIB" "$OUT"/mame/*.o
fi

sources=("$FRONTEND"/test/{test,make_chd,make_mp4}.cpp "$FRONTEND"/src/{app,chd,disc,files,image,library,models,pictures,places,scenes,solid,stage,systems,themes,video}.cpp "$SHARED"/{ps5ui,ps5draw,ps5settings,ps5catalog}.cpp)
build() # <name> <options>
{
	local name="$1" objects=() jobs=(); shift
	mkdir -p "$OUT/$name"
	for source in "${sources[@]}"; do
		local object="$OUT/$name/$(basename "$source" .cpp).o"
		objects+=("$object")
		# newer than its source and every header of ours: nothing to do
		[[ ! -f "$object" || "$object" -ot "$source" || -n "$(find "$FRONTEND/src" "$SHARED" "$OUT/ps5font.h" -name '*.h' -newer "$object" -print -quit)" ]] || continue
		local headers=()
		[[ "$object" != *chd.o ]] || headers=(-w -DLSB_FIRST -I "$MAME_SRC/src/lib/util" -I "$MAME_SRC/src/osd")
		"$CXX" -std=c++20 -Wall -Wextra -Wno-unused-parameter "$@" "${headers[@]}" -I "$OUT" -I "$FRONTEND/src" -I "$SHARED" -isystem "$MAME_SRC/3rdparty" -isystem "$FFMPEG/source" -isystem "$FFMPEG/pc" -c "$source" -o "$object" & jobs+=($!)
	done
	for job in ${jobs[@]+"${jobs[@]}"}; do wait "$job"; done
	"$CXX" "$@" "${objects[@]}" "$MAME_LIB" "$FFMPEG"/pc/lib{avformat/libavformat,avcodec/libavcodec,avutil/libavutil}.a -Wl,--wrap=FLAC__stream_decoder_process_single -lz -lpthread -o "$OUT/$name/test"
}

root="$(mktemp -d)"
trap 'rm -rf "$root"' EXIT
mkdir "$root"/{looks,rest}
build "${CHECK:-address}" -O1 -g -fsanitize="${CHECK:-address},undefined"
# the two halves at the same time, each with a console of its own
jobs=() failed=0
for part in looks rest; do
	"$OUT/${CHECK:-address}/test" "$root/$part" "$FRONTEND" "$PS5_WORK/frontend/mame.tsv" "$FRONTEND/backgrounds" "${1:-}" "$part" >"$root/$part.log" 2>&1 & jobs+=($!)
done
for job in "${jobs[@]}"; do wait "$job" || failed=1; done
cat "$root"/{looks,rest}.log
exit "$failed"
