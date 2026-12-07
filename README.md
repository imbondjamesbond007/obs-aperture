# Aperture for OBS

Lens-style background blur with a real f-stop control, background removal without a green screen, and a film
look for your room, as a single OBS Studio filter. Everything runs locally on your PC.

Status: v0.2.0. Windows x64, OBS 32.x.

## Using it

Right-click your camera source, choose **Filters**, click **+** under Effect Filters and pick **Aperture**.

| Setting | What it does |
|---|---|
| Mode | **Blur background**, **Remove background** (transparent, like a green screen without one), or **Sharp background** (no blur, e.g. for the film look alone) |
| Quality | **Fast (CPU)**: small person detector on one CPU core. **High Quality (GPU)**: matting model via DirectML, cleaner hair and edges. Falls back to Fast by itself if the GPU path fails. |
| Depth-aware blur | Blur grows with distance from you, like a real lens: things right behind you get slightly soft, the far wall fully blurred. The cutout only keeps your own outline crisp. |
| Aperture | f/1.2 (very blurry) to f/16 (barely blurred) |
| Bokeh highlights | How strongly bright background points bloom into round discs |
| Edge softness / Edge offset | Feather and grow/shrink the cutout |
| Stability | Fast engine: smooths the cutout over time (less flicker, slightly slower to follow movement). High Quality is already steady and ignores it, so no ghost hair trails behind you |
| Show mask | Shows what stays sharp (white) |
| Film look | A cinema-film look on the **room only**: you stay exactly as the camera sees you. Lamps and screens glow with a soft bloom and an orange halation, the room gets the stock's colours, fine grain, slightly darker corners. Works with Blur and Sharp background. Tick the group's box to turn it on |
| Film stock | **Cinema room** (warm, the default), Night tungsten, Teal & orange, Noir, Golden hour, Bleach bypass, Faded 70s, Neon night, Moonlight, Dreamy pastel, Sepia, Vivid slide, or **Your own LUT file** (a 3D `.cube` LUT, room only) |
| Glow / Colour / Fade / Grain / Vignette | Strength of each part of the look; 50 % is the stock as designed, 0 % turns that part off. Colour is the LUT's strength on "Your own LUT file". Grain needs bitrate: lower it if your stream looks blotchy |
| Film on you | Puts the stock's colour, fade, grain and vignette on you too (0 % = you stay exactly as the camera sees you, the default). Glow and halation never touch you |
| Highlight roll-off | Bright lights fade softly into a warm cream like on film instead of clipping to flat white |
| Light wrap | A little of the room's light on the edges of your outline (only the outline, only ever brighter); 0 % = off |
| Fade time | Film look fades in and out, and between stocks, over this many seconds. Hotkeys **Film look on / off**: OBS Settings → Hotkeys, under the filter's name |

Measured on a Ryzen 7 7800X3D + Radeon RX 9070 XT with a 4K/30 webcam on a 1440p/60 canvas: Fast + depth
13.5 ms per camera frame on one CPU core; High Quality + depth 5.5 ms on the GPU; OBS at 60/60 FPS, 3.7–5.8% total CPU.

## Installing

Download `obs-aperture-<version>-windows-x64.zip` from [Releases](https://github.com/riteshnaik007/obs-aperture/releases),
close OBS, and copy its `obs-plugins` and `data` folders into your OBS folder (merging with the existing ones), so that
`obs-plugins/64bit/obs-aperture.dll` and `data/obs-plugins/obs-aperture/` sit next to OBS's own plugins.

## Building

Requirements: Linux, Python 3 with `ziglang`, `onnx`, `onnxruntime`, `numpy`, `scikit-image`, `zstandard`, `pefile`.

```sh
tools/fetch-models.sh models      # official model releases, checksum-verified
tools/fetch-deps.sh models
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
