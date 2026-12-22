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

# The port has its own version in scripts/switch/VERSION; releases are
# tagged switch-v<version>. The main menu shows the DXX-Rebirth version,
# the upstream commit the port branches from and the port version.
port_version="$(tr -d '[:space:]' < scripts/switch/VERSION)"
upstream_version="$(sed -n 's/^\tVERSION_\(MAJOR\|MINOR\|MICRO\): typing.Final\[int\] = \([0-9]*\)$/\2/p' SConstruct | paste -sd.)"
nro_version="$port_version"
menu_port_version="$port_version"
fork_point=
if git rev-parse --git-dir >/dev/null 2>&1; then
    if ! git describe --exact-match --match "switch-v$port_version" HEAD >/dev/null 2>&1; then
        nro_version="$port_version-dev"
        menu_port_version="$port_version-$(git rev-parse --short=7 HEAD)"
        git diff --quiet HEAD 2>/dev/null || menu_port_version+='*'
    fi
    upstream_ref="${DXX_UPSTREAM_REF:-}"
    if [[ -z "$upstream_ref" ]]; then
        if git rev-parse --verify --quiet upstream/master >/dev/null; then
            upstream_ref=upstream/master
        elif git fetch --quiet --no-tags https://github.com/dxx-rebirth/dxx-rebirth.git master 2>/dev/null; then
            upstream_ref=FETCH_HEAD
        fi
    fi
    if [[ -n "$upstream_ref" ]]; then
        fork_point="$(git merge-base HEAD "$upstream_ref" 2>/dev/null | cut -c1-7)" || fork_point=
    fi
fi
menu_version="v$upstream_version${fork_point:+-$fork_point} / Switch v$menu_port_version by Cluster"
echo "Switch port version: $menu_version (NRO $nro_version)"

scons -j"${JOBS:-8}" host_platform=switch CHOST=aarch64-none-elf \
    CXX=aarch64-none-elf-g++ "PKG_CONFIG=$(command -v pkg-config) --static" \
    "builddir=$builddir" sdl2=1 opengl=1 opengles=1 use_tracker=0 ipv6=0 words_need_alignment=1 lto=0 \
    register_install_target=0 verbosebuild=0 git_describe_version=0 \
    "extra_version=$menu_version" "switch_nro_version=$nro_version" "$@" \
    ${database_targets[@]+"${database_targets[@]}"} \
    "$builddir/d1x-rebirth.nro" "$builddir/d2x-rebirth.nro"

if [[ ! "$builddir" -ef "$outdir" ]]; then
    cp "$builddir"/{d1x,d2x}-rebirth.nro "$outdir/"
fi
