"""Generate RGBA test frames from scikit-image's 'astronaut' photo (public domain, NASA)."""
import os, numpy as np
from skimage import data, transform
here = os.path.dirname(os.path.abspath(__file__))
img = data.astronaut().astype(np.float32) / 255.0
for w, h in ((256, 144), (640, 360), (320, 192)):
    rgb = transform.resize(img, (h, w), anti_aliasing=True)
    rgba = np.concatenate([rgb, np.ones((h, w, 1))], axis=2)
    (np.clip(rgba * 255.0 + 0.5, 0, 255).astype(np.uint8)).tofile(os.path.join(here, 'data', f'astronaut_{w}x{h}.rgba'))
