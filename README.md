# Aperture for OBS

Lens-style background blur with a real f-stop control, and background removal without a green screen, as a
single OBS Studio filter. Everything runs locally on your PC.

Status: in development (v0.1.0). Windows x64, OBS 32.x.

## Building

Requirements: Linux, Python 3 with `ziglang`, `onnx`, `onnxruntime`, `numpy`, `scikit-image`, `zstandard`, `pefile`.

```sh
# models: download into one folder first (see "Models" below)
tools/fetch-deps.sh /path/to/models
./build.sh                       # build/obs-aperture.dll
./build.sh native && for t in build/native/test_*; do $t; done   # unit tests
```

## Models

| File | Source | License |
|---|---|---|
| `mediapipe.onnx` (+ `.license`) | MediaPipe Selfie Segmentation (landscape), as packaged in [obs-backgroundremoval 1.5.0](https://github.com/royshil/obs-backgroundremoval/releases/tag/1.5.0) | Apache-2.0 |
| `tcmonodepth_tcsmallnet_192x320.onnx` (+ `.license`) | TCMonoDepth small net, as packaged in obs-backgroundremoval 1.5.0 | MIT |
| `rvm_mobilenetv3_fp16.onnx`, `rvm_mobilenetv3_fp32.onnx`, `LICENSE-RVM` | [Robust Video Matting v1.0.0](https://github.com/PeterL1n/RobustVideoMatting/releases/tag/v1.0.0) | GPL-3.0 |

## License

GPL-3.0-or-later. See `LICENSE` and `THIRD_PARTY_NOTICES.md`.
