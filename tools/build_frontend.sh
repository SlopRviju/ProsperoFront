#!/usr/bin/env bash
# license:BSD-3-Clause
#
# Build ProsperoFront: dist/PPSA99290/, a title of its own.  DIST names another
# folder than dist.
#
# Run ProsperoArcade's tools/build.sh once before (QUICK=1 is enough): it fetches the SDK, MAME and
# Mbed TLS, and makes the converter and the libc.prx every title needs.
#
set -euo pipefail
FRONTEND="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
# the code shared with ProsperoArcade: its submodule, or the folder this one is in
PROJECT="${ARCADE_DIR:-$FRONTEND/ProsperoArcade}"
[[ -d "$PROJECT/src/osd/ps5" ]] || PROJECT="$(dirname "$FRONTEND")"
[[ -d "$PROJECT/src/osd/ps5" ]] || { echo "ProsperoArcade is missing: git submodule update --init" >&2; exit 2; }
PS5_WORK="${PS5_WORK:-$HOME/ps5}"
PS5_PAYLOAD_SDK="${PS5_PAYLOAD_SDK:-$PS5_WORK/ps5-payload-sdk}"
MAME_SRC="${MAME_SRC:-$PS5_WORK/mame}"
export PS5_PAYLOAD_SDK

SHARED="$PROJECT/src/osd/ps5"
RUNTIME="$PROJECT/tools/title"
TITLE_WORK="$PS5_WORK/title"
WORK="$PS5_WORK/frontend/build"
BIN="$PS5_PAYLOAD_SDK/bin"
LIB="$PS5_PAYLOAD_SDK/target/lib"
TLS="$MAME_SRC/3rdparty/mbedtls"
ZLIB="$MAME_SRC/3rdparty/zlib"
MAME_LIB="$MAME_SRC/build/freebsd/bin/x64/Release"
# what reads videos: made here the first time
FFMPEG="$PS5_WORK/ext/ffmpeg"
JOBS="${JOBS:-$(( ($(nproc) + 1) / 2 ))}"
tool="$TITLE_WORK/ps5-native-tool"

for needed in "$BIN/prospero-clang++" "$tool" "$TITLE_WORK/libc.prx" "$TITLE_WORK/emutls.o" "$TLS/library" "$ZLIB/inflate.c" "$MAME_LIB"/lib{utils,7z,flac,zstd,utf8proc}.a; do
	[[ -e "$needed" ]] || { echo "$needed is missing: run ProsperoArcade's tools/build.sh first" >&2; exit 2; }
done
[[ -f "$FFMPEG/ps5/libavcodec/libavcodec.a" ]] || bash "$FRONTEND/tools/build_ffmpeg.sh" ps5
mkdir -p "$WORK/obj"

list="$PS5_WORK/frontend/mame.tsv"
[[ -s "$list" ]] || python3 "$FRONTEND/tools/make_games.py" "$MAME_SRC" "$list"
python3 "$PROJECT/tools/make_font.py" "$MAME_SRC" "$WORK" >/dev/null

echo "==> compiling"
flags="-O2 -ffunction-sections -fdata-sections -femulated-tls -march=znver2"
includes=(-I "$WORK" -I "$FRONTEND/src" -I "$SHARED" -isystem "$TLS/include" -isystem "$TLS/library" -isystem "$ZLIB" -isystem "$MAME_SRC/3rdparty" -isystem "$FFMPEG/source" -isystem "$FFMPEG/ps5")
sources=("$FRONTEND"/src/*.cpp "$SHARED"/{ps5ui,ps5draw,ps5settings,ps5catalog,ps5net,ps5symbol,ps5display}.cpp
	"$RUNTIME/title_runtime.c" "$TLS"/library/*.c
	"$ZLIB"/{adler32,crc32,deflate,inffast,inflate,inftrees,trees,zutil}.c)
objects=()
for source in "${sources[@]}"; do objects+=("$WORK/obj/$(basename "$source").o"); done

one() # <source> <options>
{
	local source="$1" object; shift
	object="$WORK/obj/$(basename "$source").o"
	# newer than its source and every header of ours: nothing to do
	[[ -f "$object" && "$object" -nt "$source" && -z "$(find "$FRONTEND/src" "$SHARED" "$WORK/ps5font.h" -name '*.h' -newer "$object" -print -quit)" ]] && return
	case "$source" in
		# MAME's headers for this one alone: some have the names of others
		*/chd.cpp) "$BIN/prospero-clang++" -std=c++20 -w "${@:1:5}" -DLSB_FIRST -I "$MAME_SRC/src/lib/util" -I "$MAME_SRC/src/osd" -c "$source" -o "$object" ;;
		*.cpp) "$BIN/prospero-clang++" -std=c++20 -Wall -Wextra -Wno-unused-parameter "$@" -c "$source" -o "$object" ;;
		*title_runtime.c) "$BIN/prospero-clang" -std=c11 -O2 -Wall -ffunction-sections -fdata-sections -c "$source" -o "$object" ;;
		*) "$BIN/prospero-clang" -w "$@" -c "$source" -o "$object" ;;
	esac
}
export -f one; export WORK BIN FRONTEND SHARED MAME_SRC
printf '%s\0' "${sources[@]}" | xargs -0 -P "$JOBS" -I{} bash -c 'set -e; one "$@"' _ {} $flags "${includes[@]}"

echo "==> linking the title"
options=(--wrap=FLAC__stream_decoder_process_single)  # see src/chd.cpp
for name in malloc free calloc realloc memalign aligned_alloc posix_memalign malloc_usable_size; do options+=("--wrap=$name"); done
for name in opendir fdopendir readdir closedir rewinddir dirfd; do options+=("--defsym=$name=title_$name"); done
# gmtime from libc.a, as in MAME, rather than an import a title may not get
options+=(-u gmtime_r)
# see tools/make_title.sh for the stubs left out
stubs=()
for stub in "$LIB"/*.so; do
	case "$(basename "$stub")" in
		libScePosixForWebKit.so|libkernel_sys.so|libkernel_web.so|libc_stub_weak.so|libkernel_stub_weak.so) ;;
		*) stubs+=("$stub") ;;
	esac
done
"$BIN/prospero-lld" -T "$RUNTIME/title.ld" --eh-frame-hdr --exclude-libs=ALL --version-script "$RUNTIME/title.map" \
	--gc-sections -e _start -o "$WORK/title.elf" "${options[@]}" "${objects[@]}" \
	--start-group "$LIB/libc++.a" "$LIB/libc++abi.a" "$LIB/libunwind.a" "$TITLE_WORK/emutls.o" "$FFMPEG"/ps5/lib{avformat/libavformat,avcodec/libavcodec,avutil/libavutil}.a "$MAME_LIB"/lib{utils,7z,flac,zstd,utf8proc}.a --end-group \
	-L "$LIB" --as-needed "${stubs[@]}" "$LIB/libc.a"
"$tool" link --in "$WORK/title.elf" --out "$WORK/eboot.elf" --stub-dir "$LIB" --module-sdk 0x02000009 --companion-sdk 0x08050001 --file-name eboot.elf

echo "==> building the service"
"$BIN/prospero-clang++" -std=c++20 -O2 -Wall -Wextra -I "$FRONTEND/src" -I "$SHARED" "$FRONTEND/service/service.cpp" \
	-lSceSystemService -lSceUserService -o "$WORK/service.elf"
"$BIN/prospero-strip" "$WORK/service.elf" 2>/dev/null || true

echo "==> the title's folder"
app="${DIST:-$FRONTEND/dist}/PPSA99290"
rm -rf "$app"
mkdir -p "$app"/{sce_sys,sce_module,emulators,backgrounds,consoles}
"$tool" self --sign --in "$WORK/eboot.elf" --out "$app/eboot.bin" --magic 0x1D3D154F
cp "$TITLE_WORK/libc.prx" "$app/sce_module/"
cp "$FRONTEND"/sce_sys/* "$app/sce_sys/"
cp "$FRONTEND"/emulators/*.ini "$app/emulators/"
cp "$FRONTEND"/backgrounds/*.jpg "$app/backgrounds/"
cp "$FRONTEND"/consoles/*.png "$app/consoles/"
cp -r "$FRONTEND/themes" "$app/"
# the icon to go back to, wherever the console keeps the one in sce_sys
cp "$FRONTEND/sce_sys/icon0.png" "$app/icon0.png"
cp "$list" "$app/mame.tsv"
cp "$WORK/service.elf" "$app/service.elf"
python3 "$PROJECT/tools/collect_licenses.py" "$MAME_SRC" "$FRONTEND" "$app" frontend
cp "$FFMPEG/source/COPYING.LGPLv2.1" "$app/licenses/ffmpeg.txt"
du -sh "$app"
ls -la "$app"
