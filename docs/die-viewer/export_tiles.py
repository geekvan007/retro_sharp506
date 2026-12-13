"""Export multi-resolution web tile pyramids from iCas .imgs files (TOP.imgs / ST.imgs)
for the LI3301A online die viewer.

Built on the tile index format from D:\\IC_LIBS\\Tools\\icas_image_tiles.py.
Supports:
  --min-level 2  (default, GitHub Pages friendly: 1/64..1/4 scale, up to 11776x10752 px)
  --min-level 0  (full native 47104x43008 px for Cloudflare R2 / Hugging Face / local use)
"""
import argparse
import io
import itertools
import json
import math
import struct
import zlib
from pathlib import Path
from PIL import Image


class IcasPyramid:
    TILE = 1024

    def __init__(self, path: Path):
        self.path = Path(path)
        with self.path.open('rb') as src:
            if src.read(4) != b'IMGS':
                raise ValueError(f'{path} is not an IMGS file')
            src.seek(-4, 2)
            (index_size,) = struct.unpack('<I', src.read(4))
            index_start = src.seek(-4 - index_size, 2)
            index = zlib.decompress(src.read(index_size))
        self.rows, self.columns, self.canvas_w_m1, self.canvas_h_m1 = struct.unpack_from('<IIdd', index)
        sizes = [s for (s,) in struct.iter_unpack('<I', index[24:])]
        self.offsets = list(itertools.accumulate(sizes, initial=12))
        if len(sizes) < self.rows * self.columns or self.offsets[-1] != index_start:
            raise ValueError(f'{path} has an unexpected tile index')

        # Build exact pyramid level table: level 0 = full 1:1, level 6 = 1:64 overview
        self.levels = []
        r, c, off = self.rows, self.columns, 0
        lvl = 0
        while off < len(sizes):
            cnt = r * c
            self.levels.append({
                'imgs_level': lvl,
                'scale_div': 1 << lvl,
                'rows': r,
                'cols': c,
                'offset': off,
                'count': cnt,
            })
            off += cnt
            if r == 1 and c == 1:
                break
            r = math.ceil(r / 2)
            c = math.ceil(c / 2)
            lvl += 1

    def export_layer(self, out_dir: Path, min_imgs_level: int = 2, fmt: str = 'webp', quality: int = 72):
        out_dir.mkdir(parents=True, exist_ok=True)
        selected = [lv for lv in self.levels if lv['imgs_level'] >= min_imgs_level]
        # Order from coarsest (z=0) to finest (z=max)
        selected.sort(key=lambda x: -x['imgs_level'])
        total_bytes = 0
        total_tiles = 0
        z_meta = []

        with self.path.open('rb') as src:
            for z, lv in enumerate(selected):
                z_dir = out_dir / str(z)
                z_dir.mkdir(parents=True, exist_ok=True)
                off = lv['offset']
                for r in range(lv['rows']):
                    for c in range(lv['cols']):
                        idx = off + r * lv['cols'] + c
                        s, e = self.offsets[idx], self.offsets[idx + 1]
                        src.seek(s)
                        raw_jpg = b'\xff\xd8' + src.read(e - s) + b'\xff\xd9'
                        tile_path = z_dir / f'{c}_{r}.{fmt}'
                        if fmt == 'jpg' and quality >= 95:
                            tile_path.write_bytes(raw_jpg)
                        else:
                            with Image.open(io.BytesIO(raw_jpg)) as im:
                                im.save(tile_path, format='WEBP' if fmt == 'webp' else 'JPEG',
                                        quality=quality, method=4)
                        total_bytes += tile_path.stat().st_size
                        total_tiles += 1
                z_meta.append({
                    'z': z,
                    'imgs_level': lv['imgs_level'],
                    'scale_div': lv['scale_div'],
                    'cols': lv['cols'],
                    'rows': lv['rows'],
                })
        return z_meta, total_tiles, total_bytes


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--top', type=Path, default=Path(r'D:\IC_LIBS\LI3310A\LI3301A\TOP.imgs'))
    ap.add_argument('--st',  type=Path, default=Path(r'D:\IC_LIBS\LI3310A\LI3301A\ST.imgs'))
    ap.add_argument('--out', type=Path, default=Path(__file__).resolve().parent / 'tiles')
    ap.add_argument('--min-level', type=int, default=2,
                    help='Finest IMGS pyramid level to export (2=1/4 res GitHub-friendly, 0=full 47K native)')
    ap.add_argument('--format', choices=['webp', 'jpg'], default='webp')
    ap.add_argument('--quality', type=int, default=68)
    args = ap.parse_args()

    top_p = IcasPyramid(args.top)
    st_p  = IcasPyramid(args.st)

    print(f'Exporting TOP (min_level={args.min_level}, {args.format} q={args.quality})...')
    z_top, n_top, b_top = top_p.export_layer(args.out / 'top', args.min_level, args.format, args.quality)
    print(f'  TOP: {n_top} tiles, {b_top / 1048576:.2f} MB')

    print(f'Exporting ST  (min_level={args.min_level}, {args.format} q={args.quality})...')
    z_st, n_st, b_st = st_p.export_layer(args.out / 'st', args.min_level, args.format, args.quality)
    print(f'  ST : {n_st} tiles, {b_st / 1048576:.2f} MB')

    cfg = {
        'chip': 'LI3301A (1985)',
        'tile_size': IcasPyramid.TILE,
        'full_width': top_p.columns * IcasPyramid.TILE,
        'full_height': top_p.rows * IcasPyramid.TILE,
        'um_per_px': 0.1345870941667789,
        'format': args.format,
        'base_url': 'tiles',
        'layers': [
            {'id': 'top', 'name': 'TOP (Metal / Pads)', 'levels': z_top},
            {'id': 'st',  'name': 'ST (Poly / Diffusion)', 'levels': z_st},
        ],
    }
    (args.out / 'config.json').write_text(json.dumps(cfg, indent=2), encoding='utf8')
    print(f'Done! Total size: {(b_top + b_st) / 1048576:.2f} MB -> {args.out / "config.json"}')


if __name__ == '__main__':
    main()
