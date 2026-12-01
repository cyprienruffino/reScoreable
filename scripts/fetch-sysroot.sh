#!/bin/sh
# Copies the tablet's Qt libraries into build-rm/sysroot, for linking the
# backend against the Qt that xochitl uses (6.10, built for the tablet).
#   scripts/fetch-sysroot.sh [ssh host]
set -e
host="${1:-${RM_HOST:-remarkable}}"
dir="$(dirname "$0")/../build-rm/sysroot"
mkdir -p "$dir"
for lib in libQt6Core.so.6 libQt6Gui.so.6 libQt6Svg.so.6 libQt6Network.so.6; do
    scp -q "$host:/usr/lib/$lib" "$dir/$lib"
done
echo "Qt libraries copied to $dir"
