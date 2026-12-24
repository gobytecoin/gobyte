#!/usr/bin/env bash
#
# Copyright (c) 2019-2021 The Bitcoin Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.

export LC_ALL=C.UTF-8

export CONTAINER_NAME=ci_native_asan
export HOST=x86_64-pc-linux-gnu
export PACKAGES="clang-19 llvm-19 libclang-rt-19-dev python3-zmq"
# Uses the linux64 depends, only the source is built with clang. The linux64_ubsan job covers undefined behaviour.
export DEP_OPTS=""
export GOAL="install"
# depends passes -static-libstdc++ when compiling too. Clang warns about it, and --enable-werror needs a
# compiler that has no warnings.
export BITCOIN_CONFIG="--enable-zmq --with-sanitizers=address CC=clang-19 CXX=clang++-19 CXXFLAGS='-Wno-unused-command-line-argument'"
export CPPFLAGS="-DARENA_DEBUG -DDEBUG_LOCKORDER"
export PYZMQ=true
