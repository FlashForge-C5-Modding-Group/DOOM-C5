#!/bin/bash
# Builds c5doom for the printer, or for this machine with: build.sh host
# Builds the HappyScreen plugin's doom-<kind> into happyscreen/ with: build.sh happy mips|arm64|arm32|x64
# The compilers are musl ones from toolchains.bootlin.com, in $TOOLCHAINS.
set -e
cd "$(dirname "$0")"
DG=third_party/doomgeneric/doomgeneric
SRC=$(sed -n 's/^SRC_DOOM *= *//p' $DG/Makefile | tr ' ' '\n' | grep '\.o$' | grep -v -E '^doomgeneric_|^i_sdl|^i_allegro' | sed 's/\.o$/.c/')
TOOLCHAINS=${TOOLCHAINS:-$HOME/toolchains}
FRONT=doomgeneric_c5; SIZE="-DDOOMGENERIC_RESX=640 -DDOOMGENERIC_RESY=400"; LINK=-static; KIND=mips
if [ "$1" = host ]; then
    KIND=x64; LINK=""; OUT=build/host; RESULT=$OUT/c5doom
elif [ "$1" = happy ]; then
    # the picture is made larger only once, when it goes to the page
    KIND=${2:-mips}; OUT=build/happy-$KIND; RESULT=happyscreen/doom-$KIND
    FRONT=doomgeneric_happy; SIZE="-DDOOMGENERIC_RESX=320 -DDOOMGENERIC_RESY=200 -Ithird_party/happyapp"
else
    OUT=build/mips; RESULT=$OUT/c5doom
fi
case $KIND in
    mips)  CC=mipsel-buildroot-linux-musl-;     DIR="mips32el--musl--*";    ARCH=-march=mips32r2 ;;
    arm64) CC=aarch64-buildroot-linux-musl-;    DIR="aarch64--musl--*";     ARCH= ;;
    arm32) CC=arm-buildroot-linux-musleabihf-;  DIR="armv7-eabihf--musl--*"; ARCH= ;;
    x64)   CC=;                                 DIR=;                       ARCH=; LINK= ;;
    *) echo "unknown kind $KIND" >&2; exit 1 ;;
esac
if [ -n "$DIR" ]; then
    BIN=$(ls -d "$TOOLCHAINS"/$DIR/bin 2>/dev/null | head -n 1)
    [ -n "$BIN" ] || { echo "no $DIR in $TOOLCHAINS" >&2; exit 1; }
    export PATH="$BIN:/usr/bin:/bin"
fi
mkdir -p "$OUT"
FLAGS="-O2 $ARCH -w -std=gnu99 -D_DEFAULT_SOURCE -DNORMALUNIX -DLINUX -DFEATURE_SOUND $SIZE -I$DG -Isrc -ffunction-sections -fdata-sections"
pids=(); objs=()
for f in $SRC; do
    o="$OUT/${f%.c}.o"; objs+=("$o")
    if [ "$DG/$f" -nt "$o" ]; then
        ${CC}gcc $FLAGS -c "$DG/$f" -o "$o" & pids+=($!)
        if [ ${#pids[@]} -ge 8 ]; then for p in "${pids[@]}"; do wait $p; done; pids=(); fi
    fi
done
for p in "${pids[@]}"; do wait $p; done
[ "$FRONT" != doomgeneric_happy ] || FRONT="$FRONT happy_list"
for f in $FRONT i_c5sound c5_keyboard; do
    ${CC}gcc $FLAGS -c src/$f.c -o "$OUT/$f.o"; objs+=("$OUT/$f.o")
done
${CC}gcc $LINK -Wl,--gc-sections "${objs[@]}" -o "$RESULT" -lm -lpthread
[ "$1" != happy ] || ${CC}strip "$RESULT"
ls -l "$RESULT"
