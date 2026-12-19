#!/usr/bin/env python3
"""make_release.py PDX OUT_DIR: the device bundle as one zip to attach to a release, named after pdxinfo's version and build number."""
import hashlib
import pathlib
import sys
import zipfile

pdx, out_dir = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2])
info = dict(line.split("=", 1) for line in (pdx / "pdxinfo").read_text().splitlines() if "=" in line)
if not (pdx / "pdex.bin").is_file():
    sys.exit(f"{pdx} has no device binary: run make pdx")
leftover = [name for name in ("pdtest.txt", "autotest.txt", "tas.txt") if (pdx / name).exists()]
if leftover:
    sys.exit(f"{pdx} holds test files ({', '.join(leftover)}): rebuild it with make pdx")
out_dir.mkdir(parents=True, exist_ok=True)
target = out_dir / f"VVVVVV-playdate-{info['version'].strip()}-build{info['buildNumber'].strip()}.pdx.zip"
count = 0
with zipfile.ZipFile(target, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as archive:
    for path in sorted(pdx.rglob("*")):
        name = path.relative_to(pdx).as_posix()
        # pdex.so is the Simulator's Linux binary; a device does not load it
        if path.is_file() and name != "pdex.so":
            archive.write(path, f"VVVVVV.pdx/{name}")
            count += 1
digest = hashlib.sha256(target.read_bytes()).hexdigest()
(out_dir / "SHA256SUMS").write_text(f"{digest}  {target.name}\n")
print(f"{target}: {count} files, {target.stat().st_size / 1048576:.1f} MB\nsha256 {digest}")
