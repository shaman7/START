import gzip
import os
import shutil

from SCons.Script import Import

Import("env")


def gzip_assets(source, target, env):
    data_dir = os.path.join(env.get("PROJECT_DIR"), "data")
    if not os.path.isdir(data_dir):
        return

    extensions = (".html", ".css", ".js", ".svg", ".json")
    for name in os.listdir(data_dir):
        if not name.endswith(extensions):
            continue
        src = os.path.join(data_dir, name)
        if not os.path.isfile(src):
            continue

        # Always rebuild embedded assets. Timestamp checks are unreliable when
        # an archive is extracted over an existing project: an old .gz file can
        # have a newer mtime than the updated source and silently survive.
        dst = src + ".gz"
        print(f"[gzip_assets] обновление {name} -> {name}.gz")
        with open(src, "rb") as f_in, gzip.open(dst, "wb", compresslevel=9) as f_out:
            shutil.copyfileobj(f_in, f_out)


# Generate .gz files before PlatformIO processes embed_txtfiles.
gzip_assets(None, None, env)
env.AddPreAction("buildprog", gzip_assets)
env.AddPreAction("checkprogsize", gzip_assets)
