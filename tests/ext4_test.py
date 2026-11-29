#!/usr/bin/env python3
"""Make ext4 images with mke2fs (several feature sets), run tests/ext4_test on them and check with e2fsck."""
import os, subprocess, sys, tempfile, pathlib

root = pathlib.Path(__file__).resolve().parent.parent
binary = root / 'tests' / 'ext4_test'
def run(*cmd):
    return subprocess.run(cmd, check=True, capture_output=True, text=True)
def pattern(offset, count):
    return bytes(((i * 7) + i // 251) & 255 for i in range(offset, offset + count))

FEATURES = {
    'flex_bg + journal + resize_inode': '^metadata_csum,^64bit,^uninit_bg,flex_bg,has_journal,resize_inode',
    'flex_bg, no journal': '^metadata_csum,^64bit,^uninit_bg,flex_bg,^has_journal,^resize_inode',
    'classic layout': '^metadata_csum,^64bit,^uninit_bg,^flex_bg,^has_journal,^resize_inode',
}
for label, features in FEATURES.items():
    with tempfile.TemporaryDirectory() as tmp:
        tree = pathlib.Path(tmp) / 'tree'
        (tree / 'folder').mkdir(parents=True)
        (tree / 'small').write_bytes(b'hello ext4\n')
        (tree / 'big.bin').write_bytes(pattern(0, 3000000))
        (tree / 'old.bin').write_bytes(pattern(0, 2000000))
        (tree / 'replace.bin').write_bytes(pattern(0, 50000))
        (tree / 'link').symlink_to('small')
        for i in range(250):
            (tree / 'folder' / f'f{i:04d}').write_bytes(b'data')
        with open(tree / 'sparse.bin', 'wb') as f:   # 700 islands: a tree of depth 2
            for k in range(700):
                f.seek(k * 4096); f.write(pattern(k * 4096, 1024))
            f.truncate(2800 * 1024 + 1024)
        image = pathlib.Path(tmp) / 'ext4.img'
        size_mib = 64
        with open(image, 'wb') as f: f.truncate(size_mib << 20)
        run('mke2fs', '-q', '-t', 'ext4', '-F', '-b', '1024', '-I', '256', '-O', features,
            '-d', str(tree), str(image))
        pre = subprocess.run(['e2fsck', '-fn', str(image)], capture_output=True, text=True)
        if pre.returncode: sys.exit('mke2fs image is not clean?\n' + pre.stdout)
        extents = run('debugfs', '-R', 'ex /sparse.bin', str(image)).stdout
        if 'Level' not in extents: sys.exit('no extent tree in the test image')
        done = subprocess.run(['stdbuf', '-o0', str(binary), str(image), str(size_mib << 11)], capture_output=True, text=True)
        if done.returncode: sys.exit(done.stdout + done.stderr + 'ext4_test failed (' + label + ')')
        out = done.stdout
        print(label + ':', out.strip())
        post = subprocess.run(['e2fsck', '-fn', str(image)], capture_output=True, text=True)
        if post.returncode:
            print(post.stdout); sys.exit('e2fsck found errors (' + label + ')')
        assert run('debugfs', '-R', 'cat /small', str(image)).stdout == 'hello ext4\nmore\n'
        assert run('debugfs', '-R', 'cat /renamed', str(image)).stdout == 'data'
print('ext4 tests passed')
