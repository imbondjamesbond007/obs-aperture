<p align="center">
  <img src="docs/readme/hero.jpg" alt="Aperture for OBS: your webcam, shot like cinema" width="100%">
</p>

<p align="center">
  <img alt="Version 0.3.0" src="https://img.shields.io/badge/version-0.3.0-FF8A3D?style=flat-square&labelColor=111115">
  <img alt="OBS Studio 32.x" src="https://img.shields.io/badge/OBS_Studio-32.x-FFB65C?style=flat-square&logo=obsstudio&logoColor=white&labelColor=111115">
  <img alt="Windows x64" src="https://img.shields.io/badge/Windows-x64-FFB65C?style=flat-square&labelColor=111115">
  <img alt="GPU: DirectML" src="https://img.shields.io/badge/GPU-DirectML-FFB65C?style=flat-square&labelColor=111115">
  <img alt="License: GPL-3.0" src="https://img.shields.io/badge/license-GPL--3.0-FFB65C?style=flat-square&labelColor=111115">
</p>

<p align="center">
  <a href="#see-the-difference"><b>See it</b></a> &nbsp;·&nbsp;
  <a href="#what-you-get"><b>Features</b></a> &nbsp;·&nbsp;
  <a href="#film-look"><b>Film look</b></a> &nbsp;·&nbsp;
  <a href="#quick-start"><b>Quick start</b></a> &nbsp;·&nbsp;
  <a href="#recipes"><b>Recipes</b></a> &nbsp;·&nbsp;
  <a href="#settings"><b>Settings</b></a> &nbsp;·&nbsp;
  <a href="#install"><b>Install</b></a>
</p>

<br>

**Aperture** is one OBS filter that makes a normal webcam look like it was shot on a real camera. It finds you in
the frame, blurs the room behind you the way a lens would, and can give the room a film look: warm lamp glow,
halation, grain and the colour of a film stock. You stay sharp and natural. Everything runs on your own PC: no
cloud, no account, no green screen.

<br>

## See the difference

<p align="center"><img src="docs/screenshot-aperture-off-on.jpg" alt="The same webcam with Aperture off and on, captured live in OBS" width="100%"></p>

<p align="center"><sub>Captured live in OBS: the same camera, the same room, one filter.</sub></p>

### Up close

**Bloom + halation.** Bright lamps glow past their edges, with the warm orange-red fringe that real film gives highlights.

<p align="center"><img src="docs/closeup-bloom-halation.jpg" alt="Close-up of the lamp with Aperture off and on" width="100%"></p>

**Film grain.** Fine, soft grain over the room, so the blur reads as film and not as a flat digital smear.

<p align="center"><img src="docs/closeup-grain.jpg" alt="Close-up of the film grain" width="100%"></p>

**Clean edges.** The room melts away right up to your hair and ears, and you stay crisp.

<p align="center"><img src="docs/closeup-edge.jpg" alt="Close-up of the edge of the head with Aperture off and on" width="100%"></p>

<br>

## What you get

<table>
  <tr>
    <td width="33%" valign="top">
      <img src="docs/readme/icon-lens.png" width="44" alt=""><br>
      <b>Lens blur with an f-stop</b><br>
      <sub>f/1.2 to f/16, round bokeh on bright points, and blur that grows with distance like real glass.</sub>
    </td>
    <td width="33%" valign="top">
      <img src="docs/readme/icon-cutout.png" width="44" alt=""><br>
      <b>No green screen</b><br>
      <sub>Remove the background completely and put any scene behind you. Hair and edges stay clean.</sub>
    </td>
    <td width="33%" valign="top">
      <img src="docs/readme/icon-film.png" width="44" alt=""><br>
      <b>Film look for your room</b><br>
      <sub>Bloom, halation, grain, vignette and a film stock's colour, on the room only. You stay as you are.</sub>
    </td>
  </tr>
  <tr>
    <td valign="top">
      <img src="docs/readme/icon-stocks.png" width="44" alt=""><br>
      <b>12 film stocks + your LUT</b><br>
      <sub>From warm Cinema room to Noir and Neon night, or load any 3D <code>.cube</code> LUT you like.</sub>
    </td>
    <td valign="top">
      <img src="docs/readme/icon-fast.png" width="44" alt=""><br>
      <b>Fast</b><br>
      <sub>A light CPU mode, or High Quality on your GPU through DirectML. 60 fps with room to spare.</sub>
    </td>
    <td valign="top">
      <img src="docs/readme/icon-local.png" width="44" alt=""><br>
      <b>Private and local</b><br>
      <sub>Nothing leaves your PC. No account, no upload, no subscription.</sub>
    </td>
  </tr>
</table>

<br>

<p align="center"><img src="docs/readme/pipeline.jpg" alt="How it works: your camera, finds you, lens blur, film look, out to OBS" width="100%"></p>

<br>

## Film look

The film look grades **only the room**. You stay exactly as the camera sees you, unless you turn up
**Film on you**. Tick the **Film look** box in the filter to turn it on; every slider at 50 % is the stock as
designed, and 0 % turns that part off.

<p align="center"><img src="docs/screenshot-before-after.jpg" alt="Aperture blur only, then with the Film look on the room" width="100%"></p>

### 12 film stocks, plus your own LUT

<p align="center"><img src="docs/screenshot-film-stocks.jpg" alt="Film look off and seven film stocks, captured live in OBS" width="100%"></p>

<table>
  <tr><th align="left">Stock</th><th align="left">Feels like</th><th align="left">Stock</th><th align="left">Feels like</th></tr>
  <tr><td><b>Cinema room</b> <sub>default</sub></td><td>Warm lamp light, gentle fade</td><td><b>Faded 70s</b></td><td>Lifted blacks, soft and warm, heavier grain</td></tr>
  <tr><td><b>Night tungsten</b></td><td>Warm lamps against cool night shadows</td><td><b>Neon night</b></td><td>Saturated, magenta and blue, cyber</td></tr>
  <tr><td><b>Teal & orange</b></td><td>Blockbuster: teal shadows, warm light</td><td><b>Moonlight</b></td><td>Cold blue, quiet, low colour</td></tr>
  <tr><td><b>Noir</b></td><td>Black and white, hard contrast</td><td><b>Dreamy pastel</b></td><td>Soft contrast, lifted, extra glow</td></tr>
  <tr><td><b>Golden hour</b></td><td>Deep amber sunset glow</td><td><b>Sepia</b></td><td>Warm brown monochrome</td></tr>
  <tr><td><b>Bleach bypass</b></td><td>Gritty, low colour, high contrast</td><td><b>Vivid slide</b></td><td>Punchy, saturated slide film</td></tr>
  <tr><td colspan="4"><b>Your own LUT file</b>: any 3D <code>.cube</code> LUT from your editor or colourist, on the room only. The <b>Colour</b> slider sets its strength.</td></tr>
</table>

### Film on you

Put the stock's colour, fade and grain on you too, so you sit inside the scene instead of on top of it. Glow and
halation never touch you.

<p align="center"><img src="docs/screenshot-film-on-you.jpg" alt="Film on you at 0, 50 and 100 percent, in Cinema room and Noir" width="100%"></p>

### Highlight roll-off

Bright lights fade softly into a warm cream, like on film, instead of clipping to a flat yellow-white.

<p align="center"><img src="docs/screenshot-rolloff.jpg" alt="Highlight roll-off on a lamp" width="100%"></p>

### Light wrap

A little of the room's light falls on the edge of your outline, so you look lit by the room you're in. Only the
outline, and only ever brighter.

<p align="center"><img src="docs/screenshot-light-wrap.jpg" alt="Light wrap on the hair edge" width="100%"></p>

### Fades and hotkeys

The look fades in and out, and between stocks, over the **Fade time** you choose. Bind **Film look on** and
**Film look off** in OBS Settings → Hotkeys (under the filter's name) to bring it in on cue.

<p align="center"><img src="docs/screenshot-fade.webp" alt="The film look fading in and out" width="720"></p>

<p align="center"><sub>Film on you, roll-off, light wrap, grain and the fade are rendered from a live OBS frame with the plugin's
reference code (<code>tests/ref_film.py</code>), which the shader mirrors. Everything else is captured live in OBS.</sub></p>

<br>

## Built to stay out of your way

<p align="center"><img src="docs/readme/stats.jpg" alt="60 fps, 1.1 ms OBS render time, 5.5 ms GPU matting and depth, about 5 % total CPU" width="100%"></p>

<br>

## Quick start

1. **Install.** Download the zip from [Releases](../../releases), close OBS, and copy its `obs-plugins` and `data`
   folders into your OBS folder (see [Install](#install)).
2. **Add the filter.** In OBS, right-click your camera → **Filters** → **+** under *Effect Filters* → **Aperture**.
3. **Pick your look.** Choose **Blur background**, set the **Aperture** (try f/2), then tick **Film look** and
   pick a stock. That's it.

<br>

## Recipes

Starting points. Every slider not listed stays at its default.

| Look | Mode | Settings | You get |
|---|---|---|---|
| **Cosy streamer** | Blur background | f/2 · Film look **Cinema room** | A warm, lamp-lit room behind a crisp you |
| **Clean podcast** | Blur background | f/4 · Film look off | Natural depth, nothing stylised |
| **Late-night gaming** | Blur background | f/1.4 · **Neon night** · Light wrap 40 % | Saturated colour that spills onto your outline |
| **Black-and-white interview** | Sharp background | **Noir** · Film on you 100 % | The whole frame in hard black and white |
| **Your channel's grade** | Sharp background | **Your own LUT file** · Colour 50 % | Your editor's look, live on stream |
| **Virtual set** | Remove background | Edge softness to taste | You, cut out, over any scene you add under the camera in OBS |

<br>

## Settings

<details>
<summary><b>Background and quality</b></summary>
<br>

| Setting | What it does |
|---|---|
| Mode | **Blur background**, **Remove background** (transparent, like a green screen without one), or **Sharp background** (no blur, e.g. for the film look alone) |
| Quality | **Fast (CPU)**: small person detector on one CPU core. **High Quality (GPU)**: matting model via DirectML, cleaner hair and edges. Falls back to Fast by itself if the GPU path fails |
| Depth-aware blur | Blur grows with distance from you, like a real lens: things right behind you get slightly soft, the far wall fully blurred. The cutout only keeps your own outline crisp |
| Aperture | f/1.2 (very blurry) to f/16 (barely blurred) |
| Bokeh highlights | How strongly bright background points bloom into round discs |
| Edge softness / Edge offset | Feather and grow or shrink the cutout |
| Stability | Fast engine: smooths the cutout over time (less flicker, slightly slower to follow movement). High Quality is already steady and ignores it, so no ghost hair trails behind you |
| Show mask | Shows what stays sharp (white) |

</details>

<details>
<summary><b>Film look</b></summary>
<br>

| Setting | What it does |
|---|---|
| Film look | A cinema-film look on the **room only**. Lamps and screens glow with a soft bloom and an orange halation; the room gets the stock's colours, fine grain and slightly darker corners. Works with Blur and Sharp background. Tick the group's box to turn it on |
| Film stock | **Cinema room** (the default), Night tungsten, Teal & orange, Noir, Golden hour, Bleach bypass, Faded 70s, Neon night, Moonlight, Dreamy pastel, Sepia, Vivid slide, or **Your own LUT file** (a 3D `.cube` LUT, room only) |
| Glow / Colour / Fade / Grain / Vignette | Strength of each part of the look; 50 % is the stock as designed, 0 % turns that part off. Colour is the LUT's strength on "Your own LUT file". Grain needs bitrate: lower it if your stream looks blotchy |
| Film on you | Puts the stock's colour, fade, grain and vignette on you too (0 % = you stay exactly as the camera sees you, the default). Glow and halation never touch you |
| Highlight roll-off | Bright lights fade softly into a warm cream like on film instead of clipping to flat white |
| Light wrap | A little of the room's light on the edges of your outline (only the outline, only ever brighter); 0 % = off |
| Fade time | The film look fades in and out, and between stocks, over this many seconds. Hotkeys **Film look on / off**: OBS Settings → Hotkeys, under the filter's name |

</details>

<br>

## Install

> [!NOTE]
> Windows x64 and OBS Studio 32.x. High Quality needs a DirectX 12 GPU; Fast runs on any CPU.

1. Download `obs-aperture-<version>-windows-x64.zip` from [Releases](../../releases).
2. Close OBS.
3. Copy the zip's `obs-plugins` and `data` folders into your OBS folder, merging with the ones already there, so
   that `obs-plugins/64bit/obs-aperture.dll` and `data/obs-plugins/obs-aperture/` sit next to OBS's own plugins.
4. Start OBS and add **Aperture** to your camera (see [Quick start](#quick-start)).

<details>
<summary><b>Build from source</b></summary>
<br>

Requirements: Linux, Python 3 with `ziglang`, `onnx`, `onnxruntime`, `numpy`, `scikit-image`, `zstandard`, `pefile`.

```sh
tools/fetch-models.sh models      # official model releases, checksum-verified
tools/fetch-deps.sh models
./build.sh                        # build/obs-aperture.dll
./build.sh native && for t in build/native/test_*; do $t; done   # unit tests
```

The README art is made from HTML in `tools/readme/` (`python3 tools/readme/render.py`).

</details>

<details>
<summary><b>Models and credits</b></summary>
<br>

| File | Source | License |
|---|---|---|
| `mediapipe.onnx` (+ `.license`) | MediaPipe Selfie Segmentation (landscape), as packaged in [obs-backgroundremoval 1.5.0](https://github.com/royshil/obs-backgroundremoval/releases/tag/1.5.0) | Apache-2.0 |
| `tcmonodepth_tcsmallnet_192x320.onnx` (+ `.license`) | TCMonoDepth small net, as packaged in obs-backgroundremoval 1.5.0 | MIT |
| `rvm_mobilenetv3_fp16.onnx`, `rvm_mobilenetv3_fp32.onnx`, `LICENSE-RVM` | [Robust Video Matting v1.0.0](https://github.com/PeterL1n/RobustVideoMatting/releases/tag/v1.0.0) | GPL-3.0 |

</details>

## License

GPL-3.0-or-later. See [`LICENSE`](LICENSE) and [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md).

<br>

<p align="center">
  <img src="docs/readme/icon-lens.png" width="32" alt=""><br>
  <sub><b>Aperture</b> · made for streamers who care how their room looks on camera</sub>
</p>
