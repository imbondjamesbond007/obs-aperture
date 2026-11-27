Lens-style background blur with a real f-stop control, depth-aware focus, and background removal without a green
screen, as one OBS Studio filter. Everything runs locally on your PC.

**Requirements:** Windows 10/11 x64, OBS Studio 32.x. High Quality mode needs a DirectX 12 GPU.

**Install**
1. Close OBS.
2. Download `obs-aperture-<version>-windows-x64.zip` below and unzip it.
3. Copy the `obs-plugins` and `data` folders inside it into your OBS folder (for a default install,
   `C:\Program Files\obs-studio`), merging with the folders already there.
4. Start OBS, right-click your camera → **Filters** → **+** → **Aperture**.

**Settings:** Mode (blur / remove), Quality (Fast CPU / High Quality GPU), Depth-aware blur, Aperture f/1.2–f/16,
Bokeh highlights, Edge softness, Edge offset, Stability, Show mask. See the README for details.

Built from this tag by GitHub Actions. Third-party components and their licenses are listed in
`data/obs-plugins/obs-aperture/LICENSES/`.
