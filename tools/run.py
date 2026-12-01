#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport)
# SPDX-License-Identifier: GPL-3.0-or-later
"""Host side of the hardware tests: talk to the apps of this project over the serial port.

Run it with the Python of PlatformIO (has pyserial):
    ~/.platformio/penv/Scripts/python tools/run.py <command> [options]

Commands
  bringup                 reset the board, wait for "BRINGUP RESULT", exit 0 on PASS
  hil                     reset, run the HIL suite, relay the operator questions, exit 0 on PASS
  console CMD [CMD ...]   send console commands (app "console"), each waits for OK / ERR
  monitor --seconds N     record the monitor app for N s, fail on link errors or failed starts
  ring                    reset, run the guided cable test of the dual ring (app "ring"); the
                          operator unplugs / plugs each cable when asked, exit 0 on PASS

Every run is logged to logs/<command>-<time>.log (raw serial text).

Operator questions of the HIL suite (">>> seen? [y/n]") and of the ring test
(">>> done? [y/n]") are asked on the terminal. With
--answers-file PATH the script instead waits until PATH contains y or n (and empties it):
that lets another program or person answer while the script runs in the background.
"""
import argparse
import datetime
import os
import re
import sys
import time

try:
    import serial
    import serial.tools.list_ports
except ImportError:
    sys.exit("pyserial missing: use PlatformIO's Python (~/.platformio/penv/Scripts/python)")

# USB-UART bridges and Espressif USB of common ESP32 boards
KNOWN_VIDS = {0x10C4: "CP210x", 0x1A86: "CH34x", 0x0403: "FTDI", 0x303A: "Espressif USB"}


def find_port():
    ports = [p for p in serial.tools.list_ports.comports() if p.vid in KNOWN_VIDS]
    if len(ports) == 1:
        return ports[0].device
    if not ports:
        sys.exit("no ESP32 serial port found; connect the board (UART port) or pass --port")
    sys.exit("several candidates, pass --port: " + ", ".join(f"{p.device} ({KNOWN_VIDS[p.vid]})" for p in ports))


class Link:
    def __init__(self, port, baud, log_path, reset):
        self.ser = serial.Serial()
        self.ser.port = port
        self.ser.baudrate = baud
        self.ser.timeout = 0.1
        # keep EN and IO0 released while opening (no reset, no download mode)
        self.ser.dtr = False
        self.ser.rts = False
        self.ser.open()
        os.makedirs(os.path.dirname(log_path), exist_ok=True)
        self.log = open(log_path, "w", encoding="utf-8", newline="\n")
        self.buf = ""
        if reset:
            self.ser.rts = True  # EN low
            time.sleep(0.1)
            self.ser.rts = False
            time.sleep(0.05)
            self.ser.reset_input_buffer()

    def lines(self, timeout):
        """Yield complete lines until timeout (seconds) passes without a new line."""
        deadline = time.time() + timeout
        while time.time() < deadline:
            data = self.ser.read(256)
            if data:
                text = data.decode("utf-8", errors="replace")
                self.log.write(text)
                self.log.flush()
                self.buf += text
                while "\n" in self.buf:
                    line, self.buf = self.buf.split("\n", 1)
                    line = line.rstrip("\r")
                    print(line, flush=True)
                    deadline = time.time() + timeout
                    yield line
            elif self.buf.endswith("[y/n]"):
                # question without line end
                line, self.buf = self.buf, ""
                print(line, flush=True)
                yield line

    def send(self, text):
        self.log.write(f"\n<<< {text}\n")
        self.ser.write(text.encode() + b"\n")

    def close(self):
        self.log.close()
        self.ser.close()


def ask(question, answers_file):
    if answers_file is None:
        while True:
            a = input(f"{question} -> y/n: ").strip().lower()
            if a in ("y", "n"):
                return a
    print(f"waiting for y/n in {answers_file}", flush=True)
    while True:
        if os.path.exists(answers_file):
            with open(answers_file, encoding="utf-8") as f:
                a = f.read().strip().lower()
            if a in ("y", "n"):
                open(answers_file, "w").close()
                return a
        time.sleep(0.5)


def cmd_bringup(link, args):
    link.ser.write(b"r")  # in case the board did not reset (native USB)
    for line in link.lines(args.timeout):
        m = re.match(r"BRINGUP RESULT: (PASS|FAIL)", line)
        if m:
            return 0 if m.group(1) == "PASS" else 1
    print("timeout: no BRINGUP RESULT (wrong app flashed? env bringup)")
    return 2


def cmd_hil(link, args):
    link.ser.write(b"r")
    context = []
    for line in link.lines(args.timeout):
        context.append(line)
        if line.strip().endswith("seen? [y/n]"):
            question = " | ".join(l.strip() for l in context[-6:-1] if l.strip())
            link.ser.write(ask(question, args.answers_file).encode())
        m = re.match(r"HIL RESULT: (PASS|FAIL)", line)
        if m:
            return 0 if m.group(1) == "PASS" else 1
    print("timeout: no HIL RESULT (wrong app flashed? env hil)")
    return 2


def cmd_ring(link, args):
    for line in link.lines(6):  # banner after the reset
        if line.startswith("READY"):
            break
    link.ser.write(b"t")
    context = []
    for line in link.lines(args.timeout):
        context.append(line)
        if line.strip().endswith("done? [y/n]"):
            question = " | ".join(l.strip() for l in context[-3:-1] if l.strip())
            link.ser.write(ask(question, args.answers_file).encode())
        m = re.match(r"RINGTEST RESULT: (PASS|FAIL)", line)
        if m:
            return 0 if m.group(1) == "PASS" else 1
    print("timeout: no RINGTEST RESULT (wrong app flashed? env ring)")
    return 2


def cmd_console(link, args):
    # wait for the banner after a reset, or just for the line to settle
    for line in link.lines(3 if not args.reset else 6):
        if line.startswith("READY"):
            break
    worst = 0
    for c in args.commands:
        link.send(c)
        result = None
        for line in link.lines(args.timeout):
            if line == "OK" or line.startswith("ERR"):
                result = line
                break
        if result is None:
            print(f"timeout waiting for OK/ERR after '{c}'")
            return 2
        if result != "OK":
            worst = 1
    return worst


def cmd_monitor(link, args):
    end = time.time() + args.seconds
    bad = 0
    starts = 0
    for line in link.lines(10):
        if line.startswith("chain ready"):
            starts += 1
        if "start failed" in line or "conversion failed" in line or "init failed" in line:
            bad += 1
        m = re.search(r"crc (\d+), echo (\d+), timeout (\d+), rolling (\d+)", line)
        if m and any(int(x) for x in m.groups()):
            bad += 1
        if time.time() > end:
            break
    print(f"monitor: {starts} start(s), {bad} bad line(s)")
    return 0 if starts >= 1 and bad == 0 else 1


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--port", help="serial port (default: the only ESP32 found)")
    ap.add_argument("--baud", type=int, default=115200)
    ap.add_argument("--timeout", type=float, default=300, help="seconds without output before giving up")
    sub = ap.add_subparsers(dest="cmd", required=True)
    sub.add_parser("bringup")
    h = sub.add_parser("hil")
    h.add_argument("--answers-file", help="read operator answers (y/n) from this file instead of the terminal")
    c = sub.add_parser("console")
    c.add_argument("commands", nargs="+", help='e.g. start "cells 1" "bench 500"')
    c.add_argument("--reset", action="store_true", help="reset the board first")
    m = sub.add_parser("monitor")
    m.add_argument("--seconds", type=float, default=60)
    r = sub.add_parser("ring")
    r.add_argument("--answers-file", help="read operator answers (y/n) from this file instead of the terminal")
    args = ap.parse_args()

    port = args.port or find_port()
    stamp = datetime.datetime.now().strftime("%Y%m%d-%H%M%S")
    log_path = os.path.join("logs", f"{args.cmd}-{stamp}.log")
    reset = args.cmd in ("bringup", "hil", "monitor", "ring") or getattr(args, "reset", False)
    link = Link(port, args.baud, log_path, reset)
    try:
        rc = {"bringup": cmd_bringup, "hil": cmd_hil, "console": cmd_console, "monitor": cmd_monitor, "ring": cmd_ring}[
            args.cmd
        ](
            link, args
        )
    except KeyboardInterrupt:
        rc = 130
    finally:
        link.close()
    print(f"[{port}] exit {rc}, log {log_path}")
    return rc


if __name__ == "__main__":
    sys.exit(main())
