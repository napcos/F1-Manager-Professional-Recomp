#!/bin/sh
# Makes the files of a release out of the finished launchers:
#   packaging/package.sh <version> <build directory> <output directory>
# An empty version is that of the programs.
# The directory has f1-launcher.exe for the Windows zip, or f1-launcher, built
# with -DF1_STATIC_SDL=ON, for the Linux AppImage. Needs zip, or curl and
# squashfs-tools. recomplauncher.json goes into both.
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
version=${1:-$(sed -n 's/^set(F1_VERSION "*\([^")]*\).*/\1/p' "$root/CMakeLists.txt" | tr ' ' -)} build=$2
mkdir -p "$3"
output=$(cd "$3" && pwd)
name=F1-Manager-Professional-Recomp-$version
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

if [ -f "$build/f1-launcher.exe" ]; then
    cp "$build/f1-launcher.exe" "$build/LICENZE.txt" "$root/recomplauncher.json" "$work"
    rm -f "$output/$name-Windows-x64.zip"
    (cd "$work" && zip -q -9 "$output/$name-Windows-x64.zip" f1-launcher.exe LICENZE.txt recomplauncher.json)
    echo "$output/$name-Windows-x64.zip"
else
    app=$work/app
    mkdir -p "$app/usr/bin"
    install -m 755 "$build/f1-launcher" "$app/usr/bin/f1-launcher"
    ln -s usr/bin/f1-launcher "$app/AppRun"
    cp "$build/LICENZE.txt" "$root/recomplauncher.json" "$root/packaging/f1-manager.desktop" "$root/packaging/f1-manager.svg" "$app"
    ln -s f1-manager.svg "$app/.DirIcon"
    # An AppImage is this small program, which mounts what follows it.
    curl -fsSL -o "$work/runtime" https://github.com/AppImage/type2-runtime/releases/download/20251108/runtime-x86_64
    echo "2fca8b443c92510f1483a883f60061ad09b46b978b2631c807cd873a47ec260d  $work/runtime" | sha256sum -c --quiet
    mksquashfs "$app" "$work/files" -root-owned -noappend -comp zstd -quiet -no-progress
    cat "$work/runtime" "$work/files" > "$output/$name-Linux-x64.AppImage"
    chmod 755 "$output/$name-Linux-x64.AppImage"
    echo "$output/$name-Linux-x64.AppImage"
fi
