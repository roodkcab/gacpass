#!/bin/bash
set -euo pipefail
build=$1
stage="$build/package"
cmake --install "$build" --strip --prefix "$stage"
# The locally installed desktop entry has an absolute Exec path.
rm "$stage/share/applications/GacPass.desktop"
cp -R Chrome "$stage/"
cp LICENSE.md Packaging/liburing.txt "$stage/share/doc/gacpass/"
tar -C "$stage" -czf "$2" bin Chrome share/doc share/gacpass share/icons
