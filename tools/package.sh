#!/usr/bin/env bash
# Assemble dist/obs-aperture-<ver>-windows-x64/ in the OBS install layout, plus a zip of it.
set -euo pipefail
cd "$(dirname "$0")/.."
VER=$(grep -oE 'APERTURE_VERSION "[0-9.]+"' src/plugin-main.c | grep -oE '[0-9.]+')
NAME="obs-aperture-$VER-windows-x64"
OUT="dist/$NAME"
DATA="$OUT/data/obs-plugins/obs-aperture"
rm -rf "$OUT" "dist/$NAME.zip"
mkdir -p "$OUT/obs-plugins/64bit" "$DATA/effects" "$DATA/locale" "$DATA/models" "$DATA/runtime" "$DATA/LICENSES"

cp build/obs-aperture.dll "$OUT/obs-plugins/64bit/"
cp data/effects/aperture.effect "$DATA/effects/"
cp data/locale/*.ini "$DATA/locale/"
cp deps/models/mediapipe.onnx deps/models/mediapipe.onnx.license "$DATA/models/"
cp deps/models/rvm_mobilenetv3_fp16.onnx "$DATA/models/"
cp deps/models/tcmonodepth_tcsmallnet_192x320.onnx deps/models/tcmonodepth_tcsmallnet_192x320.onnx.license "$DATA/models/"
cp deps/ort/win64/onnxruntime.dll deps/ort/win64/DirectML.dll deps/ort/win64/onnxruntime_providers_shared.dll "$DATA/runtime/"
cp LICENSE "$DATA/LICENSES/obs-aperture-GPL-3.0.txt"
cp deps/models/LICENSE-RVM "$DATA/LICENSES/RobustVideoMatting-GPL-3.0.txt"
cp deps/models/mediapipe.onnx.license "$DATA/LICENSES/MediaPipe-Apache-2.0.txt"
cp deps/models/tcmonodepth_tcsmallnet_192x320.onnx.license "$DATA/LICENSES/TCMonoDepth-MIT.txt"
cp deps/ort/win64/ORT-LICENSE "$DATA/LICENSES/onnxruntime-MIT.txt"
cp deps/ort/win64/ORT-ThirdPartyNotices.txt "$DATA/LICENSES/onnxruntime-ThirdPartyNotices.txt"
cp THIRD_PARTY_NOTICES.md "$DATA/LICENSES/"

(cd dist && python3 -c "
import shutil, sys; shutil.make_archive(sys.argv[1], 'zip', '.', sys.argv[1])" "$NAME")
echo "packaged $OUT and dist/$NAME.zip"
find "$OUT" -type f | sort
