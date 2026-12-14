#!/bin/bash
# Calculator: its sums (../calc_core.c), then the app with a stand-in firmware, both under
# the sanitizers: apps/calc/test/run.sh
set -euo pipefail
cd "$(dirname "$0")"
mkdir -p build
CC=${CC:-cc}
FLAGS=(-std=gnu11 -Wall -Wextra -Werror -Wno-unused-parameter -I../../sdk -I.. -g -O1
       -fsanitize=address,undefined -fno-sanitize-recover=undefined)
"$CC" "${FLAGS[@]}" -o build/core_test core_test.c ../calc_core.c
./build/core_test
"$CC" "${FLAGS[@]}" -o build/host_test host.c ../calc_core.c  # host.c includes ../app.c
./build/host_test
