# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Trevor792221
"""Makes the launcher pictures from artwork/icon.svg. Needs cairosvg and Pillow."""
import io, os
import cairosvg
from PIL import Image, ImageDraw
def outline(px): return Image.open(io.BytesIO(cairosvg.svg2png(url='artwork/icon.svg', output_width=px, output_height=px))).convert('RGBA')
os.makedirs('ART', exist_ok=True)
outline(64).save('ART/MDSREMOTE.ELF_ICO.png', optimize=True)          # small one in the list
tile = Image.new('RGBA', (1024, 1024), (13, 14, 26, 255))              # large one beside it
tile.alpha_composite(outline(720), (152, 152))
tile.resize((256, 256), Image.LANCZOS).save('ART/MDSREMOTE.ELF_COV.png', optimize=True)
tile.convert('RGB').resize((512, 512), Image.LANCZOS).save('artwork/icon.png', optimize=True)
