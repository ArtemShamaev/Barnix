"""Exercise the maximum UEFI ext2 volume with a sparse host file."""
from pathlib import Path
import subprocess
import tempfile

SECTORS = 3_916_015_625

with tempfile.TemporaryDirectory(prefix="barnix-2tb-") as temporary:
    disk = Path(temporary) / "boundary.img"
    with disk.open("wb") as stream:
        stream.truncate(SECTORS * 512)
    subprocess.run(["stdbuf", "-o0", "./tests/large_fs_test", str(disk), "boundary"], check=True)
    result = subprocess.run(["debugfs", "-R", "cat /end-of-volume", str(disk)],
                            capture_output=True, check=True, text=True)
    assert result.stdout == "2TB", result
    with disk.open("rb") as stream:
        stream.seek(1028)
        assert int.from_bytes(stream.read(4), "little") == SECTORS // 8
