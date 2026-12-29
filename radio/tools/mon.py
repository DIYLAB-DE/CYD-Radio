#!/usr/bin/env python3
"""Serial capture for the radio that does not restart the board when opening the port.

  tools/mon.py 5                      read for 5 seconds
  tools/mon.py 8 --reset              restart the board and read for 8 seconds
  tools/mon.py 4 s "seite menü" s     send commands (1 s apart), then read for 4 seconds
Needs pyserial.
"""
import glob
import os
import sys
import time
import serial


def find_port():
    """Port from CYD_PORT, otherwise the only CH340 converter."""
    if os.environ.get("CYD_PORT"):
        return os.environ["CYD_PORT"]
    found = sorted(glob.glob("/dev/serial/by-id/usb-1a86_USB_Serial-*"))
    if not found:
        sys.exit("Kein Board gefunden - Port in der Umgebungsvariable CYD_PORT angeben.")
    # The CH340 has no serial number, a command must not reach the wrong board
    if len(found) > 1:
        sys.exit("Mehrere Boards gefunden - Port in der Umgebungsvariable CYD_PORT angeben:\n" + "\n".join(found))
    return found[0]


def open_port():
    """Opens the port. DTR and RTS both stay active (the default): in this state the reset circuit of the board leaves the ESP32 alone. Releasing only DTR triggers a reset."""
    s = serial.Serial()
    s.port, s.baudrate, s.timeout = find_port(), 115200, 0.1
    s.open()
    return s


def reset_board(s):
    """Restarts the board, the port stays open."""
    s.dtr = False
    time.sleep(0.15)
    s.dtr = True


def main():
    args = sys.argv[1:]
    secs = float(args[0]) if args else 5
    cmds = [a for a in args[1:] if a != "--reset"]
    s = open_port()
    if "--reset" in args:
        reset_board(s)
    out = bytearray()

    def pump(t):
        end = time.time() + t
        while time.time() < end:
            out.extend(s.read(4096))

    if cmds:
        pump(0.3)
        for c in cmds:
            s.write((c + "\n").encode())
            pump(1.0)
    pump(secs)
    s.close()
    sys.stdout.write(out.decode("utf-8", "replace"))


if __name__ == "__main__":
    main()
