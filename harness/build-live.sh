#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright (C) 2026 Interpretica Unipessoal Lda
#
# Build the rbus trees the suite runs, on the host of the Test Agents.
# This is the documented desktop build of rbus (cmake with
# BUILD_FOR_DESKTOP, then install into a prefix), done four times:
#
#   rbus-plain       upstream code, no sanitizer  (client library for dlopen)
#   rbus-asan        upstream code, ASan + UBSan   (the known-bad control)
#   rbus-fixed       the fix branch, no sanitizer
#   rbus-fixed-asan  the fix branch, ASan + UBSan
#
# and rbus-ts-sendfault.so, the fault injection of broker/partial_send.
#
# usage: harness/build-live.sh <upstream-src> <fixed-src> [out]
#   upstream-src  rbus checkout at the revision under test
#   fixed-src     rbus checkout whose HEAD holds the fixes
#   out           where the prefixes land (default $HOME/aob), exported to
#                 the suite as RBUS_TS_BUILD
#
# Needs cmake, gcc, libcjson-dev and libmsgpack-dev. gcc, not clang: the
# rbus tree does not build with clang -Werror.
set -euo pipefail

src_vuln=$(cd "$1" && pwd)
src_fixed=$(cd "$2" && pwd)
out=${3:-$HOME/aob}

build() {
    local src=$1 name=$2 san=$3 flags="-g -O1" ldflags=""

    if [ "$san" = yes ]; then
        flags="-fsanitize=address,undefined -fno-omit-frame-pointer -g -O1"
        ldflags="-fsanitize=address,undefined"
    fi
    rm -rf "$out/rbus-build-$name" "$out/rbus-$name"
    CC=gcc CXX=g++ cmake -S "$src" -B "$out/rbus-build-$name" \
        -DCMAKE_INSTALL_PREFIX="$out/rbus-$name" \
        -DBUILD_FOR_DESKTOP=ON -DCMAKE_BUILD_TYPE=Debug \
        -DCMAKE_C_FLAGS="$flags" -DCMAKE_CXX_FLAGS="$flags" \
        -DCMAKE_EXE_LINKER_FLAGS="$ldflags" \
        -DCMAKE_SHARED_LINKER_FLAGS="$ldflags" > "$out/rbus-cmake-$name.log"
    make -C "$out/rbus-build-$name" -j"$(nproc)" > "$out/rbus-make-$name.log"
    make -C "$out/rbus-build-$name" install >> "$out/rbus-make-$name.log"
    echo "rbus-$name: $(git -C "$src" rev-parse --short HEAD)"
}

mkdir -p "$out"
# fault injection of broker/partial_send (harness/sendfault.c)
gcc -shared -fPIC -O1 -Wall -o "$out/rbus-ts-sendfault.so" \
    "$(dirname "$0")/sendfault.c" -ldl
build "$src_vuln" plain no
build "$src_vuln" asan yes
build "$src_fixed" fixed no
build "$src_fixed" fixed-asan yes

# the tests read conf/rbus.service of each tree
ln -sfn "$src_vuln" "$out/rbus"
ln -sfn "$src_fixed" "$out/rbus-fixed-src"
