#!/usr/bin/env bash
# Copyright (c) 2027 The GoByte Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
#
# This script runs the programs that were built on another system: it starts each of them, and runs the unit tests and a
# few functional tests. It runs directly on a runner of the target system, not in a container. Call bundle-artifacts.sh
# before, which unpacks the build.

export LC_ALL=C.UTF-8

set -e -o pipefail

BUILD_DIR="$PWD/build-ci/gobytecore-$BUILD_TARGET"
cd "$BUILD_DIR"

case "$BUILD_TARGET" in
  aarch64-linux)
    QT_PROGRAM="src/qt/gobyte-qt"
    # gobyte-qt needs a screen, even for -version
    RUN_QT="xvfb-run --auto-servernum"
    TESTS="wallet_basic feature_block rpc_blockchain p2p_invalid_block feature_llmq_signing"
    JOBS=4
    ;;
  mac)
    QT_PROGRAM="dist/GoByte-Qt.app/Contents/MacOS/GoByte-Qt"
    RUN_QT=""
    # This build can't mine (--disable-miner), so only tests that don't need the node to mine can run. They must run one
    # by one: with more jobs, test_runner.py first mines a chain that the tests share. feature_block would need OpenSSL,
    # which macOS doesn't let Python load.
    TESTS="p2p_invalid_messages p2p_ibd_stalling p2p_initial_headers_sync p2p_dos_header_tree interface_rpc \
           interface_bitcoin_cli wallet_encryption rpc_signrawtransaction rpc_signmessage rpc_net rpc_zmq \
           feature_config_args feature_shutdown"
    JOBS=1
    ;;
  *)
    echo "No tests defined for '$BUILD_TARGET'"
    exit 1
    ;;
esac

VERSION="$(sed -n 's/^#define PACKAGE_VERSION "\(.*\)"$/\1/p' src/config/gobyte-config.h)"
[ -n "$VERSION" ] || { echo "No version found in gobyte-config.h"; exit 1; }

# Start a program and check the version that it prints
check_version() {
  echo "Starting $*"
  OUTPUT="$("$@")"
  grep -F "version v$VERSION" <<< "$OUTPUT" || { echo "Expected version v$VERSION, got: $OUTPUT"; exit 1; }
}

check_version ./src/gobyted -version
check_version ./src/gobyte-cli -version
# gobyte-tx doesn't know -version, but its help shows it
check_version ./src/gobyte-tx "-?"
# shellcheck disable=SC2086
check_version $RUN_QT "./$QT_PROGRAM" -version

echo "Running unit tests"
./src/test/test_gobyte

echo "Running functional tests"
# The build has the paths of the container where it was made
sed "s#=/.*/build-ci/gobytecore-$BUILD_TARGET#=$BUILD_DIR#" test/config.ini > test/config.ini.new
mv test/config.ini.new test/config.ini
TEST_DIR="$(mktemp -d)"
# shellcheck disable=SC2086
python3 test/functional/test_runner.py --jobs=$JOBS --combinedlogslen=4000 --tmpdirprefix="$TEST_DIR" --timeoutscale=4 $TESTS
