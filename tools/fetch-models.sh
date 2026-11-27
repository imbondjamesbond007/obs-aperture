#!/usr/bin/env bash
# Download the detection models from their official releases into a folder.
#   usage: tools/fetch-models.sh <models-dir>
set -euo pipefail
OUT="${1:?usage: tools/fetch-models.sh <models-dir>}"
mkdir -p "$OUT"
cd "$OUT"

RVM=https://github.com/PeterL1n/RobustVideoMatting/releases/download/v1.0.0
curl -fsSL -o rvm_mobilenetv3_fp16.onnx "$RVM/rvm_mobilenetv3_fp16.onnx"
curl -fsSL -o rvm_mobilenetv3_fp32.onnx "$RVM/rvm_mobilenetv3_fp32.onnx"
curl -fsSL -o LICENSE-RVM https://raw.githubusercontent.com/PeterL1n/RobustVideoMatting/master/LICENSE

# MediaPipe Selfie Segmentation and TCMonoDepth, as packaged (ONNX + license files) in obs-backgroundremoval 1.5.0
curl -fsSL -o obs-backgroundremoval.zip \
  https://github.com/royshil/obs-backgroundremoval/releases/download/1.5.0/obs-backgroundremoval-1.5.0-windows-x64.zip
python3 - <<'EOF'
import zipfile
z = zipfile.ZipFile('obs-backgroundremoval.zip')
base = 'obs-studio/plugins/obs-backgroundremoval/data/models/'
for name in ('mediapipe.onnx', 'mediapipe.onnx.license',
             'tcmonodepth_tcsmallnet_192x320.onnx', 'tcmonodepth_tcsmallnet_192x320.onnx.license'):
    open(name, 'wb').write(z.read(base + name))
EOF
rm -f obs-backgroundremoval.zip

sha256sum -c - <<'EOF'
6a0d5ce6cc17702613be548559879b4521ed424cfe14ddc48d1acaa44d616f64  rvm_mobilenetv3_fp16.onnx
88d4531297118f595bf2fd60f6f566aec2e559393802d1f436c380f0cbbd2828  rvm_mobilenetv3_fp32.onnx
8b1ba204bb69a0ade2bfcf65ef294a920f6bb361b317dba43c7ef29d96332b9b  LICENSE-RVM
7f785cf032261a07af7b845f891cab30da3f0757c7b362310e089e3aa8e8860a  mediapipe.onnx
d1c2d7d8e760a1c513e96129fc72e0c30b43a0ffd7d2e3f45542a8e55a29c335  mediapipe.onnx.license
902b886beaebd3f68deb40bab2fd636a0c112c1ef1cbdd15fa26e5c55b389b4d  tcmonodepth_tcsmallnet_192x320.onnx
9750165f02fba0a1712ab4730ca6b5e0dbaf7717a22ad08fcbf203d04f701162  tcmonodepth_tcsmallnet_192x320.onnx.license
EOF
ls -l
