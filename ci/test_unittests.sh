#!/usr/bin/env bash

# This script is executed inside the builder image

set -e

source ./ci/matrix.sh

if [ "$RUN_UNITTESTS" != "true" ]; then
  echo "Skipping unit tests"
  exit 0
fi

# TODO this is not Travis agnostic
export BOOST_TEST_RANDOM=1$TRAVIS_BUILD_ID
export LD_LIBRARY_PATH=$BUILD_DIR/depends/$HOST/lib

export WINEDEBUG=fixme-all
export BOOST_TEST_LOG_LEVEL=test_suite

cd build-ci/gobytecore-$BUILD_TARGET

if [ "$DIRECT_WINE_EXEC_TESTS" = "true" ]; then
  # Inside Docker, binfmt isn't working so we can't trust in make invoking windows binaries correctly
  wine ./src/test/test_gobyte.exe
else
  # Run every suite in a process of its own, so that a crash or a hang in one of them doesn't hide the others
  run_suite() {
    if timeout 900 ./src/test/test_gobyte --run_test="$1" > "src/test/$1.log" 2>&1; then
      echo "PASS $1"
    else
      echo "FAIL $1 (exit code $?)"
      # Show the end of the output, without the lines about every test case that is entered and left
      grep -vE "(Entering|Leaving) test" "src/test/$1.log" | tail -n 40
      return 1
    fi
  }
  export -f run_suite

  SUITES=$(./src/test/test_gobyte --list_content 2>&1 | grep -oE '^[A-Za-z0-9_]+')
  RESULT=0
  # shellcheck disable=SC2086
  printf '%s\n' $SUITES | xargs -P "$(nproc)" -I{} bash -c 'run_suite {}' || RESULT=1

  if [ -x ./src/qt/test/test_gobyte-qt ]; then
    if QT_QPA_PLATFORM=minimal timeout 900 ./src/qt/test/test_gobyte-qt; then echo "PASS test_gobyte-qt"; else echo "FAIL test_gobyte-qt"; RESULT=1; fi
  fi

  # The tests of gobyte-tx, secp256k1 and UniValue
  make $MAKEJOBS -C src check-local || RESULT=1
  exit $RESULT
fi
