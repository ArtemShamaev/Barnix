#!/usr/bin/env python3
"""Run tests/fat_test on FAT32 images made by mkfs.fat and check them with fsck.fat and mtools."""
import os, subprocess, sys, tempfile

root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
binary = os.path.join(root, "tests", "fat_test")
def run(*cmd, **kw):
    return subprocess.run(cmd, check=True, capture_output=True, text=True, **kw)

for label, size_mib, mkfs_args in (("512-byte clusters", 64, ["-s", "1"]),
                                   ("4 KiB clusters", 600, ["-s", "8"]),
                                   ("32 KiB clusters", 1100, [])):
    with tempfile.TemporaryDirectory() as tmp:
        image = os.path.join(tmp, "fat.img")
        with open(image, "wb") as f: f.truncate(size_mib << 20)
        run("mkfs.fat", "-F", "32", *mkfs_args, image)
        out = run(binary, image, str(size_mib << 11)).stdout
        print(label + ":", out.strip())
        check = subprocess.run(["fsck.fat", "-n", "-v", image], capture_output=True, text=True)
        if check.returncode:
            print(check.stdout, check.stderr); sys.exit("fsck.fat found errors (" + label + ")")
        listing = run("mdir", "-/", "-b", "-i", image, "::").stdout
        for name in ("renamed-with-a-long-name.txt", "Long File Name.Text", "many-files-with-long-names-001"):
            if name.lower() not in listing.lower(): sys.exit("mtools does not see " + name)
        got = run("mtype", "-i", image, "::/renamed-with-a-long-name.txt").stdout
        if got != "hi": sys.exit("wrong content: %r" % got)
print("FAT32 tests passed")
