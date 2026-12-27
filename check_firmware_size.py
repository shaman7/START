import os
import sys

OTA_SLOT_SIZE = 0x1D0000
RESERVED_MARGIN = 64 * 1024
path = sys.argv[1] if len(sys.argv) > 1 else ".pio/build/esp32-cyd/firmware.bin"
size = os.path.getsize(path)
usable = OTA_SLOT_SIZE - RESERVED_MARGIN
print(
    f"CYD firmware: {size} bytes; OTA slot: {OTA_SLOT_SIZE} bytes; "
    f"reserved margin: {RESERVED_MARGIN} bytes"
)
if size > usable:
    raise SystemExit(
        f"ERROR: firmware exceeds safe limit by {size - usable} bytes"
    )
