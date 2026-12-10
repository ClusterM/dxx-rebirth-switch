#!/usr/bin/env bash
# Build both homebrew executables using devkitPro's Switch portlibs.
set -euo pipefail
cd "$(dirname "$0")/../.."
export DEVKITPRO="${DEVKITPRO:-/opt/devkitpro}"
export PATH="$DEVKITPRO/devkitA64/bin:$DEVKITPRO/tools/bin:$PATH"
export PKG_CONFIG_LIBDIR="$DEVKITPRO/portlibs/switch/lib/pkgconfig"
unset PKG_CONFIG_PATH PKG_CONFIG_SYSROOT_DIR
builddir="${BUILD_DIR:-build/switch}"
outdir="${OUT_DIR:-$builddir}"
mkdir -p "$outdir"

# SCons writes compile_commands.json only when that file is a requested
# target. The NRO targets do not depend on it.
database_targets=()
for arg in "$@"; do
    case "$arg" in
        compilation_database=*)
            database="${arg#compilation_database=}"
            if [[ "$database" == */ || -d "$database" ]]; then
                database="${database%/}/compile_commands.json"
            fi
            database_targets+=("$database")
            ;;
    esac
done

scons -j"${JOBS:-8}" host_platform=switch CHOST=aarch64-none-elf \
    CXX=aarch64-none-elf-g++ "PKG_CONFIG=$(command -v pkg-config) --static" \
    "builddir=$builddir" sdl2=1 opengl=1 opengles=1 use_tracker=0 ipv6=0 words_need_alignment=1 lto=0 \
    register_install_target=0 verbosebuild=0 "$@" \
    ${database_targets[@]+"${database_targets[@]}"} \
    "$builddir/d1x-rebirth.nro" "$builddir/d2x-rebirth.nro"

if [[ ! "$builddir" -ef "$outdir" ]]; then
    cp "$builddir"/{d1x,d2x}-rebirth.nro "$outdir/"
fi
