#!/usr/bin/env bash
# Fetch build/test dependencies into deps/.
#   usage: tools/fetch-deps.sh <models-dir>
# <models-dir> must contain mediapipe.onnx (+ .license), rvm_mobilenetv3_fp16.onnx,
# rvm_mobilenetv3_fp32.onnx and LICENSE-RVM (see README for download URLs).
set -euo pipefail
cd "$(dirname "$0")/.."
MODELS_SRC="${1:?usage: tools/fetch-deps.sh <models-dir>}"
DEPS=deps
mkdir -p "$DEPS"/ort/include "$DEPS"/ort/win64 "$DEPS"/ort/linux "$DEPS"/models "$DEPS"/tmp

# libobs headers (OBS 32.2.2)
if [ ! -f "$DEPS/obs-studio/libobs/obs-module.h" ]; then
  git clone -q --depth 1 --branch 32.2.2 https://github.com/obsproject/obs-studio "$DEPS/obs-studio"
fi

# ONNX Runtime 1.24.4 C API headers (conda-forge onnxruntime-cpp package)
if [ ! -f "$DEPS/ort/include/onnxruntime_c_api.h" ]; then
  curl -sSL -o "$DEPS/tmp/ortcpp.conda" \
    https://conda.anaconda.org/conda-forge/win-64/onnxruntime-cpp-1.24.4-h50ebc8d_0_cpu.conda
  python3 - "$DEPS/tmp/ortcpp.conda" "$DEPS/ort/include" <<'EOF'
import io, sys, tarfile, zipfile, zstandard, os
src, dst = sys.argv[1], sys.argv[2]
z = zipfile.ZipFile(src)
for n in z.namelist():
    if n.startswith('pkg-') and n.endswith('.tar.zst'):
        t = tarfile.open(fileobj=io.BytesIO(zstandard.ZstdDecompressor().stream_reader(io.BytesIO(z.read(n))).read()))
        for m in t.getmembers():
            if m.name.startswith('Library/include/onnxruntime/core/session/') and m.name.endswith('.h'):
                open(os.path.join(dst, os.path.basename(m.name)), 'wb').write(t.extractfile(m).read())
EOF
fi

# ONNX Runtime 1.24.4 + DirectML DLLs (Windows runtime)
if [ ! -f "$DEPS/ort/win64/onnxruntime.dll" ]; then
  pip download -q --no-deps --only-binary=:all: --platform win_amd64 --python-version 3.12 \
    onnxruntime-directml==1.24.4 -d "$DEPS/tmp"
  python3 - "$DEPS/tmp" "$DEPS/ort/win64" <<'EOF'
import glob, sys, zipfile, os
whl = glob.glob(os.path.join(sys.argv[1], 'onnxruntime_directml-1.24.4-*.whl'))[0]
z = zipfile.ZipFile(whl)
for n in z.namelist():
    b = os.path.basename(n)
    if b in ('onnxruntime.dll', 'DirectML.dll', 'onnxruntime_providers_shared.dll'):
        open(os.path.join(sys.argv[2], b), 'wb').write(z.read(n))
    elif n in ('onnxruntime/LICENSE', 'onnxruntime/ThirdPartyNotices.txt'):
        open(os.path.join(sys.argv[2], 'ORT-' + b), 'wb').write(z.read(n))
EOF
fi

# Linux libonnxruntime for native tests (from the installed onnxruntime wheel)
if ! ls "$DEPS"/ort/linux/libonnxruntime.so* >/dev/null 2>&1; then
  ORT_PY=$(python3 -c "import onnxruntime, os; print(os.path.join(os.path.dirname(onnxruntime.__file__), 'capi'))")
  cp "$ORT_PY"/libonnxruntime.so.* "$DEPS/ort/linux/"
  (cd "$DEPS/ort/linux" && ln -sf libonnxruntime.so.* libonnxruntime.so)
fi

# Models
for f in mediapipe.onnx mediapipe.onnx.license rvm_mobilenetv3_fp16.onnx rvm_mobilenetv3_fp32.onnx LICENSE-RVM \
         tcmonodepth_tcsmallnet_192x320.onnx tcmonodepth_tcsmallnet_192x320.onnx.license; do
  cp "$MODELS_SRC/$f" "$DEPS/models/$f"
done
echo "deps OK"
