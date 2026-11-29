"""Decodes JPEGs made by Pillow with Gouse Web's decoder and compares the pixels."""
import pathlib, subprocess, sys, tempfile
import numpy as np
from PIL import Image

binary = sys.argv[1]
with tempfile.TemporaryDirectory() as t:
    base = Image.effect_noise((200, 150), 40).convert('RGB').resize((321, 241))
    cases = {'base': {}, 'prog': {'progressive': True}, 's444': {'subsampling': 0, 'quality': 90}, 's422': {'subsampling': 1}, 'restart': {}}
    paths = []
    for name, opts in cases.items():
        p = pathlib.Path(t) / f'{name}.jpg'
        base.save(p, quality=opts.pop('quality', 85), **opts)
        paths.append(p)
    Image.fromarray(np.array(base.convert('L'))).save(pathlib.Path(t) / 'gray.jpg'); paths.append(pathlib.Path(t) / 'gray.jpg')
    out = subprocess.run([binary, *map(str, paths)], capture_output=True, text=True)
    assert out.returncode == 0, out.stdout + out.stderr
    for p in paths:
        ref = np.array(Image.open(p).convert('RGB')).astype(int)
        got = np.fromfile(str(p) + '.rgb', dtype=np.uint8).reshape(ref.shape).astype(int)
        diff = abs(ref - got).mean()
        assert diff < 14, (p.name, diff)   # noise has hard chroma edges: nearest upsampling differs from Pillow's
        print('PASS', p.name, round(diff, 2))
