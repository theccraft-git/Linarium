#!/bin/sh
# Build Linarium from the root of the Linarium repository.
#   scripts/build.sh c       C plan tests
#   scripts/build.sh swift   Swift package tests
#   scripts/build.sh all     C tests, and Swift tests when swift is installed
set -eu
cd "$(dirname "$0")/.."
mode="${1:-all}"

c_tests() {
    mkdir -p build
    "${CC:-cc}" -std=c11 -Wall -Wextra -Werror -I CLinarium/include \
        -o build/test_plan \
        CLinarium/test_plan.c CLinarium/linarium_plan.c
    ./build/test_plan
}

swift_tests() {
    swift test
}

case "$mode" in
    c) c_tests ;;
    swift) swift_tests ;;
    all)
        c_tests
        if command -v swift >/dev/null 2>&1; then
            swift_tests
        fi
        ;;
    *)
        echo "usage: scripts/build.sh [c|swift|all]" >&2
        exit 2
        ;;
esac
