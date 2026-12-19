#!/usr/bin/env python3
"""make_web_base.py PDX DATA_ZIP OUT.zip: the bundle without anything made from data.zip, and beside it a single-file page that embeds it."""
import pathlib
import sys
import zipfile

pdx, data_zip, out = pathlib.Path(sys.argv[1]), sys.argv[2], sys.argv[3]
made = {"VVVVVV.png"}
fonts = pathlib.Path(__file__).resolve().parents[2] / "desktop_version" / "fonts"
with zipfile.ZipFile(data_zip) as data:
    for name in data.namelist():
        parts = name.split("/")
        if len(parts) == 2 and (parts[0], name.rsplit(".", 1)[-1]) in (("graphics", "png"), ("levels", "vvvvvv")):
            if not (fonts / parts[1]).is_file():
                made.add(name)
        elif len(parts) == 2 and parts[0] == "sounds" and name.endswith(".wav"):
            made.add(name[:-4] + ".pda")
kept = 0
with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as base:
    for path in sorted(pdx.rglob("*")):
        name = path.relative_to(pdx).as_posix()
        if path.is_file() and name not in made and name.split("/")[0] not in ("music", "mmmmmm") and name != "pdex.so":
            base.write(path, name)
            kept += 1
print(f"{out}: {kept} files, {pathlib.Path(out).stat().st_size} bytes; {len(made)} names left for the injector")

# One file that also works opened from disk: the module inlined and the base archive embedded as base64
import base64
import re
web = pathlib.Path(out).parent
page, module = (web / "index.html").read_text(), (web / "inject.js").read_text()
line = 'import {inject, browserDecode} from "./inject.js";\n'
if page.count(line) != 1:
    sys.exit("web/index.html: import line not found")
inlined = "const {inject, browserDecode} = await (async () => {\n" + re.sub(r"^export ", "", module, flags=re.M) + "\nreturn {inject, browserDecode};\n})();\n"
single = page.replace(line, inlined)
embedded = f'<script type="application/base64" id="base-zip">{base64.b64encode(pathlib.Path(out).read_bytes()).decode()}</script>\n'
single = single.replace('<script type="module">', embedded + '<script type="module">', 1)
(web / "vvvvvv-playdate.html").write_text(single)
print(f"{web / 'vvvvvv-playdate.html'}: {len(single)} bytes, self-contained")
