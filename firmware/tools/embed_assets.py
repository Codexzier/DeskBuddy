# PlatformIO-Zusatzskript (pre): bettet die Webseite und die Hinweistöne in die Firmware ein.
#
#   data/www/*     -> gzip-komprimiert, der Webserver liefert sie direkt aus dem Programm-Flash
#   data/sounds/*  -> unverändert, werden beim Start ins LittleFS geschrieben (der MP3-Player liest Dateien)
#
# Damit enthält LittleFS nur noch Nutzerdaten (Bilder, Musik). Ein Firmware-Update über den Web-Flasher
# bringt so auch eine neue Webseite mit, ohne Bilder und Musik zu löschen.
# Ausgabe: $BUILD_DIR/generated/web_assets_gen.h (wird nur neu geschrieben, wenn sich etwas ändert).
Import("env")

import gzip
import os
from os.path import join

MIME = {
    ".html": "text/html",
    ".css": "text/css",
    ".js": "application/javascript",
    ".json": "application/json",
    ".svg": "image/svg+xml",
    ".png": "image/png",
    ".ico": "image/x-icon",
    ".wav": "audio/wav",
    ".mp3": "audio/mpeg",
}

data_dir = join(env.subst("$PROJECT_DIR"), "data")
out_dir = join(env.subst("$BUILD_DIR"), "generated")
out_file = join(out_dir, "web_assets_gen.h")


def collect(sub):
    base = join(data_dir, sub)
    files = []
    for root, _, names in os.walk(base):
        for name in sorted(names):
            full = join(root, name)
            rel = os.path.relpath(full, base).replace(os.sep, "/")
            files.append((rel, full))
    return sorted(files)


def c_array(name, data):
    lines = []
    for i in range(0, len(data), 24):
        lines.append("  " + ",".join(str(b) for b in data[i:i + 24]) + ",")
    return "static const uint8_t %s[] = {\n%s\n};\n" % (name, "\n".join(lines))


def mime_of(path):
    return MIME.get(os.path.splitext(path)[1].lower(), "application/octet-stream")


parts = [
    "// Automatisch erzeugt von tools/embed_assets.py – nicht von Hand ändern.",
    "#pragma once",
    "#include <stddef.h>",
    "#include <stdint.h>",
    "",
]
web, files = [], []

for i, (rel, full) in enumerate(collect("www")):
    with open(full, "rb") as f:
        raw = f.read()
    gz = gzip.compress(raw, compresslevel=9, mtime=0)   # mtime=0: gleicher Inhalt -> gleiche Bytes
    parts.append(c_array("WEB_%d" % i, gz))
    web.append('  {"/%s", "%s", WEB_%d, %d, true},' % (rel, mime_of(rel), i, len(gz)))

for i, (rel, full) in enumerate(collect("sounds")):
    with open(full, "rb") as f:
        raw = f.read()
    parts.append(c_array("FILE_%d" % i, raw))
    files.append('  {"/sounds/%s", "%s", FILE_%d, %d, false},' % (rel, mime_of(rel), i, len(raw)))

parts.append("static const EmbeddedAsset WEB_ASSETS[] = {\n%s\n};" % "\n".join(web or ['  {nullptr, nullptr, nullptr, 0, false},']))
parts.append("static const size_t WEB_ASSET_COUNT = %d;" % len(web))
parts.append("static const EmbeddedAsset FILE_ASSETS[] = {\n%s\n};" % "\n".join(files or ['  {nullptr, nullptr, nullptr, 0, false},']))
parts.append("static const size_t FILE_ASSET_COUNT = %d;" % len(files))
content = "\n".join(parts) + "\n"

os.makedirs(out_dir, exist_ok=True)
old = None
if os.path.exists(out_file):
    with open(out_file) as f:
        old = f.read()
if old != content:
    with open(out_file, "w") as f:
        f.write(content)
    print("Webseite eingebettet: %d Dateien, Töne: %d Dateien" % (len(web), len(files)))

env.Append(CPPPATH=[out_dir])
