#!/usr/bin/env bash
#
# Copyright (c) 2019-2021 The Bitcoin Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.

export LC_ALL=C.UTF-8

export CONTAINER_NAME=ci_native_tidy
case "$(uname -m)" in
  aarch64)
    export HOST=aarch64-linux-gnu
    ;;
  x86_64)
    export HOST=x86_64-pc-linux-gnu
    ;;
  *)
    if command -v dpkg >/dev/null 2>&1; then
      arch="$(dpkg --print-architecture)"
      if [ "${arch}" = "arm64" ]; then
        export HOST=aarch64-linux-gnu
      elif [ "${arch}" = "amd64" ]; then
        export HOST=x86_64-pc-linux-gnu
      fi
    fi
    ;;
esac
export PACKAGES="clang-19 llvm-19 python3-zmq"
export DEP_OPTS=""
export RUN_TIDY=true
export RUN_UNIT_TESTS="false"
export GOAL="install"
# clang-tidy only needs the compile commands and generated files, so build fast instead of optimized
export BITCOIN_CONFIG="--enable-zmq --with-libs=no --enable-reduce-exports --disable-hardening CC=clang-19 CXX=clang++-19 CFLAGS='-O0 -g0' CXXFLAGS='-O0 -g0 -Wno-unused-command-line-argument'"
