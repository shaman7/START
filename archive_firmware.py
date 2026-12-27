import os
import re
import zipfile

from SCons.Script import Import

Import("env")

SKIP_DIRS = {".pio", ".git", "archive", "__pycache__"}
SKIP_EXTS = (".gz", ".pyc", ".bin", ".elf", ".map")
SKIP_FILES = {"project_secrets.h"}


def get_version(project_dir):
    cfg = os.path.join(project_dir, "include", "project_config.h")
    if os.path.isfile(cfg):
        with open(cfg, "r", encoding="utf-8") as f:
            m = re.search(r'#define\s+START_FIRMWARE_VERSION\s+"([^"]+)"', f.read())
            if m:
                return m.group(1)
    return "unknown"


def archive_project(source, target, env):
    project_dir = env.get("PROJECT_DIR")
    version = get_version(project_dir)
    archive_dir = os.path.join(project_dir, "archive")
    os.makedirs(archive_dir, exist_ok=True)
    zip_path = os.path.join(archive_dir, f"START_v{version}.zip")

    with zipfile.ZipFile(zip_path, "w", compression=zipfile.ZIP_DEFLATED) as zf:
        for root, dirs, files in os.walk(project_dir):
            dirs[:] = [d for d in dirs if d not in SKIP_DIRS]
            for name in files:
                if name.endswith(SKIP_EXTS):
                    continue
                full = os.path.join(root, name)
                rel = os.path.relpath(full, project_dir)
                if os.path.basename(rel) in SKIP_FILES:
                    continue
                zf.write(full, os.path.join(f"START_v{version}", rel))

    print(f"[archive] Saved {os.path.relpath(zip_path, project_dir)}")


env.AddPostAction("$BUILD_DIR/${PROGNAME}.bin", archive_project)
