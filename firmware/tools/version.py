# PlatformIO-Zusatzskript (pre): Firmware-Version aus der Umgebungsvariable DESKBUDDY_VERSION.
# Der Release-Workflow setzt sie aus dem Tag (v0.2.0 -> 0.2.0). Ohne Variable gilt der Wert aus config.h.
Import("env")

import os

version = os.environ.get("DESKBUDDY_VERSION", "").strip().lstrip("vV")
if version:
    env.Append(CPPDEFINES=[("FIRMWARE_VERSION", env.StringifyMacro(version))])
    print("Firmware-Version: %s" % version)
