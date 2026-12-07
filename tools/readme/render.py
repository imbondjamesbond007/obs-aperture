"""Render the README art (hero, how it works, stats, icons) to docs/readme/ with headless Chrome.

Run from anywhere: python3 tools/readme/render.py   (needs: pip install playwright, and Chrome or Chromium)
"""
import os
import sys
from PIL import Image
from playwright.sync_api import sync_playwright

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, '..', '..', 'docs', 'readme')
CHROME = os.environ.get('CHROME', '/usr/bin/google-chrome')
ICONS = ['lens', 'cutout', 'film', 'stocks', 'fast', 'local']


def main(only=None):
    os.makedirs(OUT, exist_ok=True)
    with sync_playwright() as p:
        b = p.chromium.launch(executable_path=CHROME, args=['--allow-file-access-from-files'])
        pg = b.new_page(viewport={'width': 1400, 'height': 900}, device_scale_factor=2)
        for name in ('hero', 'pipeline', 'stats'):
            if only and name not in only:
                continue
            pg.goto('file://' + os.path.join(HERE, name + '.html'))
            pg.wait_for_timeout(500)
            png = os.path.join(OUT, name + '.png')
            pg.locator('#art').screenshot(path=png)
            jpg = os.path.join(OUT, name + '.jpg')
            Image.open(png).convert('RGB').save(jpg, quality=90, optimize=True, progressive=True)
            os.remove(png)
            print(name, Image.open(jpg).size, os.path.getsize(jpg) // 1024, 'KB')
        if not only or 'icons' in only:
            pg.goto('file://' + os.path.join(HERE, 'icons.html'))
            pg.wait_for_timeout(300)
            for n in ICONS:
                path = os.path.join(OUT, f'icon-{n}.png')
                pg.locator(f'#{n}').screenshot(path=path, omit_background=True)
                print('icon', n, Image.open(path).size)
        b.close()


if __name__ == '__main__':
    main(sys.argv[1:] or None)
