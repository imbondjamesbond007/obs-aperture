# Third-party components

| Component | Used for | License |
|---|---|---|
| [ONNX Runtime](https://github.com/microsoft/onnxruntime) 1.24.4 (`onnxruntime.dll`, `onnxruntime_providers_shared.dll`) | running the detection models | MIT (`onnxruntime-MIT.txt`, `onnxruntime-ThirdPartyNotices.txt`) |
| [DirectML](https://github.com/microsoft/DirectML) (`DirectML.dll`, redistributed with ONNX Runtime's DirectML build) | GPU execution for High Quality | Microsoft DirectML redistributable license: https://www.nuget.org/packages/Microsoft.AI.DirectML/ (License) |
| [MediaPipe Selfie Segmentation](https://github.com/google-ai-edge/mediapipe) (landscape), ONNX conversion as packaged by [obs-backgroundremoval](https://github.com/royshil/obs-backgroundremoval) | Fast engine model | Apache-2.0 (`MediaPipe-Apache-2.0.txt`) |
| [TCMonoDepth](https://github.com/yu-li/TCMonoDepth) small net (192×320), ONNX conversion as packaged by obs-backgroundremoval | depth-aware blur | MIT (`TCMonoDepth-MIT.txt`) |
| [Robust Video Matting](https://github.com/PeterL1n/RobustVideoMatting) MobileNetV3 | High Quality engine model | GPL-3.0 (`RobustVideoMatting-GPL-3.0.txt`) |
| [OBS Studio](https://github.com/obsproject/obs-studio) libobs headers | plugin API | GPL-2.0-or-later |

The lens blur, mask refinement and compositing are original work of this project (GPL-3.0-or-later).
