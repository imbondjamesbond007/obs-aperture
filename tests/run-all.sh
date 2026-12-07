#!/usr/bin/env bash
# Build and run every native test; exit non-zero on the first failure.
set -euo pipefail
cd "$(dirname "$0")/.."
./build.sh native "${1:-}" >/dev/null
python3 tests/ref_engine.py
python3 tests/ref_film.py
python3 tests/check_pass_params.py
export LSAN_OPTIONS="suppressions=$PWD/tests/lsan.supp"
for t in build/native/test_*; do "$t" 2>&1 | grep -E "all passed|failure|FAIL" ; done
