#!/bin/zsh
# Builds and runs the plug-in checks on the built VST3s (macOS). See README.md.
# Usage: plugin-check.sh <folder with the VST3s> <JUCE source folder> [previous version's .pkg]
# Exit status: 0 all pass, 1 a check fails, 2 the checks could not be set up.
# PLUGIN_CHECK_BUILD_DIR: CMake build folder to use (default ~/Library/Caches/valongo-plugin-check).
set -u

cannot_run() { print -u2 -- "plugin-check: $1"; exit 2 }

(( $# == 2 || $# == 3 )) || cannot_run "usage: plugin-check.sh <folder with the VST3s> <JUCE source folder> [previous .pkg]"
repository=${0:A:h:h:h}
plugins=${1:A}
juce=${2:A}
package=${3:-}
build=${PLUGIN_CHECK_BUILD_DIR:-$HOME/Library/Caches/valongo-plugin-check}
[[ -f $juce/CMakeLists.txt ]] || cannot_run "no JUCE sources in $juce"
[[ -z $package || -f $package ]] || cannot_run "previous version's package not found: $package"

mkdir -p $build || cannot_run "cannot create $build"
build=${build:A}

# The previous version's plug-ins, taken out of its installer. Kept in the build folder, so that ctest can run again.
previous=""
if [[ -n $package ]]; then
    expanded=$build/previous-package
    previous=$build/previous-plugins
    rm -rf $expanded $previous
    pkgutil --expand-full ${package:A} $expanded || cannot_run "cannot expand $package"
    mkdir $previous || cannot_run "cannot create $previous"
    for name in Trado Casal Reza; do
        found=($expanded/*/Payload/Library/Audio/Plug-Ins/VST3/$name.vst3(N))
        (( $#found == 1 )) || cannot_run "expected one $name.vst3 in $package, found $#found"
        mv $found $previous/ || cannot_run "cannot move $name.vst3 to $previous"
    done
    rm -rf $expanded
fi

# A new build folder targets this machine's architecture; an existing one keeps its own.
new_build=()
[[ -f $build/CMakeCache.txt ]] || new_build=(-DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES=$(uname -m))

log=$build/plugin-check-build.log
{
    cmake -S $repository -B $build -G Ninja $new_build -DTRADO_BUILD_PLUGIN_CHECK=ON \
        -DFETCHCONTENT_SOURCE_DIR_JUCE=$juce -DPLUGIN_CHECK_VST3_DIR=$plugins -DPLUGIN_CHECK_PREVIOUS_DIR=$previous &&
    cmake --build $build --target plugin_check plugin_check_isolate
} > $log 2>&1 || { tail -30 $log; cannot_run "the checker did not build (full log: $log)" }

ctest --test-dir $build -L plugin_check --no-tests=error --parallel 4 --verbose && exit 0
exit 1
