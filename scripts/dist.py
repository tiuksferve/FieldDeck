# Depois de compilar, copia os binários para dist/:
#  MeshDeck-TDeck.bin       → para o Launcher (cartão SD) ou OTA
#  MeshDeck-TDeck-full.bin  → imagem completa para gravar em 0x0 (esptool/web flasher)
import os
import shutil

Import("env")  # noqa: F821


def make_dist(source, target, env):
    build = env.subst("$BUILD_DIR")
    proj = env.subst("$PROJECT_DIR")
    dist = os.path.join(proj, "dist")
    os.makedirs(dist, exist_ok=True)
    app = os.path.join(build, "firmware.bin")
    shutil.copy(app, os.path.join(dist, "MeshDeck-TDeck.bin"))
    images = [("0x0", os.path.join(build, "bootloader.bin")),
              ("0x8000", os.path.join(build, "partitions.bin"))]
    boot_app0 = os.path.join(env.PioPlatform().get_package_dir("framework-arduinoespressif32"),
                             "tools", "partitions", "boot_app0.bin")
    if os.path.exists(boot_app0):
        images.append(("0xe000", boot_app0))
    images.append(("0x10000", app))
    args = []
    for off, path in images:
        args += [off, path]
    cmd = ('"$PYTHONEXE" "$OBJCOPY" --chip esp32s3 merge_bin -o "%s" --flash_mode qio --flash_freq 80m '
           '--flash_size 16MB %s' % (os.path.join(dist, "MeshDeck-TDeck-full.bin"),
                                     " ".join('"%s"' % a for a in args)))
    env.Execute(env.subst(cmd))
    print("dist/: MeshDeck-TDeck.bin (Launcher) e MeshDeck-TDeck-full.bin (0x0)")


env.AddPostAction("$BUILD_DIR/firmware.bin", make_dist)  # noqa: F821
