#!/usr/bin/env python3
"""Save the night light's log from USB to a file while showing it on screen.

  python3 -m pip install --user pyserial
  python3 tools/capture_log.py            # Ctrl-C to stop

Writes okw-log-<date-time>.txt in the current folder.
"""
import glob, sys, time
try:
    import serial
except ImportError:
    sys.exit("Install pyserial first:  python3 -m pip install --user pyserial")

ports = sorted(glob.glob("/dev/cu.usbmodem*") + glob.glob("/dev/ttyACM*"))
if not ports:
    sys.exit("No board found. Plug it in with a data cable (not a charge-only one).")
port = ports[0]
name = time.strftime("okw-log-%Y%m%d-%H%M%S.txt")
print(f"Reading {port}, saving to {name}. Ctrl-C to stop.")
with open(name, "w") as out:
    while True:
        try:
            with serial.Serial(port, 115200, timeout=1) as s:
                while True:
                    line = s.readline().decode("utf-8", "replace")
                    if line:
                        sys.stdout.write(line)
                        out.write(line)
                        out.flush()
        except KeyboardInterrupt:
            print(f"\nSaved {name}")
            break
        except (serial.SerialException, OSError):
            out.write(f"--- USB connection dropped at {time.strftime('%H:%M:%S')}, waiting ---\n")
            time.sleep(1)
