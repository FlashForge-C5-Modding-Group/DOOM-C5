#!/bin/sh
# Downloads the free game file, Freedoom, next to the plugin. oc-plugin runs this at an
# install and an update; without it, run it once by hand.
set -e
cd "$(dirname "$0")"
VERSION=0.13.0
ZIP_SHA256=3f9b264f3e3ce503b4fb7f6bdcb1f419d93c7b546f4df3e874dd878db9688f59
[ ! -s freedoom1.wad ] || exit 0

T=.download
rm -rf "$T"
mkdir "$T"
trap 'rm -rf "$T"' EXIT
CURL=curl
[ ! -x /opt/bin/curl ] || CURL=/opt/bin/curl  # the Creator 5's own has no certificates
echo "Downloading Freedoom $VERSION, 25 MB"
"$CURL" -fsSL -m 800 -o "$T/freedoom.zip" "https://github.com/freedoom/freedoom/releases/download/v$VERSION/freedoom-$VERSION.zip"
echo "$ZIP_SHA256  $T/freedoom.zip" | sha256sum -c - > /dev/null
unzip -q -o "$T/freedoom.zip" "freedoom-$VERSION/freedoom1.wad" "freedoom-$VERSION/COPYING.txt" -d "$T"
mv "$T/freedoom-$VERSION/COPYING.txt" FREEDOOM-COPYING.txt
mv "$T/freedoom-$VERSION/freedoom1.wad" freedoom1.wad  # last: it says that all of it worked
