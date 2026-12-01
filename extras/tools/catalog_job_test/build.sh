#!/bin/sh
# SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
#
# SPDX-License-Identifier: MIT

# rm_catalog_job's test, twice: ASan + UBSan, and ThreadSanitizer.
#   ./build.sh && ./catalog_job_test /Volumes/<card> && ./catalog_job_test_tsan /Volumes/<card>
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
SRC="$HERE/../../../src"
c++ -O1 -g -std=c++17 -Wall -Wextra -fsanitize=address,undefined -I"$SRC" \
    "$SRC/catalog"/*.cpp "$HERE/main.cpp" -o "$HERE/catalog_job_test"
c++ -O1 -g -std=c++17 -Wall -Wextra -fsanitize=thread -I"$SRC" \
    "$SRC/catalog"/*.cpp "$HERE/main.cpp" -o "$HERE/catalog_job_test_tsan"
echo "built: $HERE/catalog_job_test, $HERE/catalog_job_test_tsan"
