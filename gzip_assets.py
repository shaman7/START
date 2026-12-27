import gzip
import os
import secrets
import shutil

from SCons.Script import Import

Import("env")


def ensure_local_secrets(project_dir):
    """Create ignored, per-install credentials before C++ compilation."""
    include_dir = os.path.join(project_dir, "include")
    os.makedirs(include_dir, exist_ok=True)
    secrets_path = os.path.join(include_dir, "project_secrets.h")
    if os.path.exists(secrets_path):
        return

    ap_seed = secrets.token_hex(32)
    auth_user = "start-" + secrets.token_hex(4)
    auth_password = secrets.token_hex(24)
    ota_password = secrets.token_hex(24)
    content = f'''#pragma once
// Generated locally by PlatformIO. Never commit or share this file.
#define START_SECRETS_CONFIGURED 1
#define START_AP_PASSWORD "{ap_seed}"
#define START_AUTH_USER "{auth_user}"
#define START_AUTH_PASSWORD "{auth_password}"
#define START_ARDUINO_OTA_PASSWORD "{ota_password}"
'''
    with open(secrets_path, "w", encoding="utf-8", newline="\\n") as f:
        f.write(content)
    print("[START] Created local include/project_secrets.h with unique random credentials.")
    print("[START] Web UI credentials are stored in include/project_secrets.h; keep this file private.")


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
        dst = src + ".gz"
        if not os.path.exists(dst) or os.path.getmtime(src) > os.path.getmtime(dst):
            print(f"[gzip_assets] {name} -> {name}.gz")
            with open(src, "rb") as f_in, gzip.open(dst, "wb", compresslevel=9) as f_out:
                shutil.copyfileobj(f_in, f_out)


project_dir = env.get("PROJECT_DIR")
ensure_local_secrets(project_dir)

# Generate .gz files immediately so PlatformIO embed_txtfiles always sees them.
gzip_assets(None, None, env)
env.AddPreAction("buildprog", gzip_assets)
env.AddPreAction("checkprogsize", gzip_assets)
