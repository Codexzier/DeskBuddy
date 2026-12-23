# PlatformIO-Zusatzskript (post): Dateien für den Web-Flasher (ESP Web Tools) zusammenstellen.
#
#   pio run -t webexport
#
# Ergebnis in .pio/build/<env>/web/ – der Release-Workflow kopiert den Ordner nach docs/:
#   manifest.json          Neuinstallation: Bootloader, Partitionen, boot_app0, Programm, Sprachmodell
#   manifest-update.json   Update: Bootloader, Partitionen, boot_app0, Programm (Bilder, Musik, Modell bleiben)
#   firmware/*.bin         die einzelnen Teile
#   deskbuddy.merged.bin   Bootloader bis Programm ab 0x0, für manuelles Flashen (esptool), nicht für die Seite
#
# Offsets kommen aus der Partitionstabelle, damit Manifest und Firmware immer zusammenpassen.
# LittleFS wird nicht geflasht: Die Webseite steckt in der Firmware (tools/embed_assets.py), und
# die Firmware formatiert ein leeres LittleFS beim ersten Start selbst.
Import("env")

import csv
import json
import os
import shutil
from os.path import join

NAME = "Deskbuddy"
CHIP_FAMILY = "ESP32-S3"


def partition_offset(name):
    path = join(env.subst("$PROJECT_DIR"), env.GetProjectOption("board_build.partitions"))
    with open(path) as f:
        for row in csv.reader(f):
            row = [c.strip() for c in row]
            if row and not row[0].startswith("#") and row[0] == name:
                return int(row[3], 0)
    raise SystemExit("Partition '%s' fehlt in %s" % (name, path))


def version():
    v = os.environ.get("DESKBUDDY_VERSION", "").strip().lstrip("vV")
    if v:
        return v
    for d in env.get("CPPDEFINES", []):
        if isinstance(d, (tuple, list)) and d[0] == "FIRMWARE_VERSION":
            return str(d[1]).strip('\\"')
    # Rückfall: Wert aus config.h
    with open(join(env.subst("$PROJECT_SRC_DIR"), "config.h")) as f:
        for line in f:
            if line.strip().startswith("#define FIRMWARE_VERSION"):
                return line.split('"')[1]
    return "dev"


def manifest(parts, ver):
    return {
        "name": NAME,
        "version": ver,
        # Ohne Improv löscht ESP Web Tools sonst immer alles. So fragt der Dialog nach („Erase device“).
        "new_install_prompt_erase": True,
        "new_install_improv_wait_time": 0,
        "builds": [{
            "chipFamily": CHIP_FAMILY,
            "parts": [{"path": "firmware/" + name, "offset": off} for off, name, _ in parts],
        }],
    }


def web_export(source, target, env):
    build = env.subst("$BUILD_DIR")
    out = join(build, "web")
    fw_dir = join(out, "firmware")
    if os.path.isdir(out):
        shutil.rmtree(out)
    os.makedirs(fw_dir)

    # FLASH_EXTRA_IMAGES: [(Offset, Pfad)] für Bootloader, Partitionstabelle und boot_app0
    names = {0x0: "bootloader.bin", 0x8000: "partitions.bin", partition_offset("otadata"): "boot_app0.bin"}
    base = []
    for off, path in env.get("FLASH_EXTRA_IMAGES", []):
        off = int(env.subst(off), 0)
        base.append((off, names.get(off, os.path.basename(env.subst(path))), env.subst(path)))
    base.append((partition_offset("app0"), "deskbuddy.bin", env.subst("$BUILD_DIR/${PROGNAME}.bin")))
    base.sort()

    model = (partition_offset("model"), "srmodels.bin", join(build, "srmodels.bin"))
    if not os.path.exists(model[2]):
        raise SystemExit("srmodels.bin fehlt – wird von tools/sr_model.py beim Build kopiert")

    for _, name, src in base + [model]:
        shutil.copyfile(src, join(fw_dir, name))

    ver = version()
    with open(join(out, "manifest.json"), "w") as f:
        json.dump(manifest(base + [model], ver), f, indent=2)
        f.write("\n")
    with open(join(out, "manifest-update.json"), "w") as f:
        json.dump(manifest(base, ver), f, indent=2)
        f.write("\n")

    merged = join(out, "deskbuddy.merged.bin")
    args = ["--chip", "esp32s3", "merge-bin", "-o", merged,
            "--flash-mode", env.subst("${__get_board_flash_mode(__env__)}"),
            "--flash-freq", env.subst("${__get_board_f_image(__env__)}"),
            "--flash-size", env.BoardConfig().get("upload.flash_size", "16MB")]
    for off, _, src in base:
        args += [hex(off), src]
    cmd = " ".join(['"$PYTHONEXE"', '"$OBJCOPY"'] + ['"%s"' % a for a in args])
    if env.Execute(cmd):
        env.Exit(1)

    print("Web-Flasher-Dateien (Version %s) in %s" % (ver, out))
    for off, name, _ in base + [model]:
        print("  0x%06X  %s" % (off, name))


env.AddCustomTarget(
    name="webexport",
    dependencies="$BUILD_DIR/${PROGNAME}.bin",
    actions=[web_export],
    title="Web Flasher Export",
    description="Manifeste und Firmware-Teile für den Web-Flasher erzeugen",
)
