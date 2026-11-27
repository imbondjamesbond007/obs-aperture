#!/usr/bin/env bash
# Build the plugin DLL (default) or native Linux test binaries.
#   ./build.sh                 -> build/obs-aperture.dll (x86_64-windows-gnu via zig)
#   ./build.sh native [asan|tsan] -> build/native/test_* binaries
set -euo pipefail
cd "$(dirname "$0")"
ZIG="python3 -m ziglang"
WARN="-Wall -Wextra -Werror -Wno-unused-parameter"
INC="-Isrc -Ideps/ort/include"

# Sources that are pure logic (built for tests too); OBS glue is Windows/OBS-only.
CORE=$(ls src/*.c | grep -vE 'src/(plugin-main|aperture-filter)\.c$' || true)

if [ "${1:-}" = "native" ]; then
  SAN=""
  case "${2:-}" in
    asan) SAN="-fsanitize=address,undefined -fno-omit-frame-pointer" ;;
    tsan) SAN="-fsanitize=thread" ;;
  esac
  mkdir -p build/native
  for t in tests/test_*.c; do
    [ -e "$t" ] || continue
    name=$(basename "$t" .c)
    gcc -std=c11 -D_GNU_SOURCE -g -O1 $WARN $SAN $INC $CORE "$t" -o "build/native/$name" -ldl -lpthread -lm
  done
  echo "native build OK"
  exit 0
fi

mkdir -p build
$ZIG dlltool -d tools/obs-32.2.2.def -l build/libobs.a -m i386:x86-64
$ZIG cc -target x86_64-windows-gnu -O2 -shared -std=c11 $WARN \
  -Ideps/obs-studio/libobs -Isrc/compat $INC \
  src/*.c build/libobs.a -o build/obs-aperture.dll
echo "built build/obs-aperture.dll"
