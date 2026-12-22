# PlatformIO-Zusatzskript für das Sprachmodell (ESP-SR: WakeNet „Hi ESP“ + MultiNet englisch).
#
#   pio run -t uploadmodel   schreibt srmodels.bin aus dem Arduino-Core in die Partition „model“
#
# Nach jedem Build liegt zusätzlich .pio/build/<env>/srmodels.bin neben firmware.bin (für den Web-Flasher).
# Das Modell muss nur einmal aufgespielt werden; normale Uploads lassen die Partition unverändert.
Import("env")

import csv
import shutil
from os.path import join

MODEL = join(env.PioPlatform().get_package_dir("framework-arduinoespressif32-libs"), "esp32s3", "esp_sr", "srmodels.bin")


def model_offset():
    with open(join(env.subst("$PROJECT_DIR"), env.GetProjectOption("board_build.partitions"))) as f:
        for row in csv.reader(f):
            row = [c.strip() for c in row]
            if row and row[0] == "model":
                return row[3]
    raise SystemExit("Partition 'model' fehlt in der Partitionstabelle")


def upload_model(source, target, env):
    if not env.subst("$UPLOAD_PORT"):
        env.AutodetectUploadPort()
    cmd = '$UPLOADER --chip esp32s3 --port "$UPLOAD_PORT" --baud $UPLOAD_SPEED write-flash -z %s "%s"' % (model_offset(), MODEL)
    if env.Execute(cmd):
        env.Exit(1)


def copy_model(source, target, env):
    shutil.copyfile(MODEL, join(env.subst("$BUILD_DIR"), "srmodels.bin"))


env.AddPostAction("$BUILD_DIR/${PROGNAME}.bin", copy_model)
env.AddCustomTarget(
    name="uploadmodel",
    dependencies=None,
    actions=[upload_model],
    title="Upload Speech Model",
    description="Sprachmodell (srmodels.bin) in die Partition 'model' schreiben",
)
