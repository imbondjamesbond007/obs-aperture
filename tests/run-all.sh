#!/usr/bin/env bash
# Build and run every native test; exit non-zero on the first failure.
set -euo pipefail
cd "$(dirname "$0")/.."
./build.sh native "${1:-}" >/dev/null
for t in build/native/test_*; do "$t" 2>&1 | tail -1; done
