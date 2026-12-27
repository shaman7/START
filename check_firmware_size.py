import os, sys
limit = 0x1D0000
path = sys.argv[1] if len(sys.argv) > 1 else '.pio/build/esp32-cyd/firmware.bin'
size = os.path.getsize(path)
print(f'CYD firmware: {size} bytes / {limit} bytes ({size/limit*100:.1f}%)')
if size > limit:
    raise SystemExit(f'ERROR: firmware exceeds OTA slot by {size-limit} bytes')
