#!/usr/bin/env python3
"""chip-bridge: keyboard + Adafruit Joy Bonnet -> UDP -> cydintosh

Runs on `chip` (Pi Zero 2W). Reads:
  - any evdev keyboard (USB or BT) via /dev/input/event*
  - Adafruit Joy Bonnet:
      * 12 buttons on direct GPIO pins
      * analog joystick on ADS1015 ADC at I2C 0x48 (AIN0=X, AIN1=Y)

Forwards as Mac Plus scancodes + mouse deltas via UDP to the cydintosh
on port 5005. Protocol:
  K D <hex>    keyboard down (Mac scancode in hex)
  K U <hex>    keyboard up
  M D <dx> <dy>  mouse delta
  M B 0|1      mouse button up/down
"""

import argparse
import os
import socket
import sys
import threading
import time

# Mac Plus scancodes — see external/umac/src/main.c
LINUX_TO_MAC_SCANCODE = {
    "KEY_A": 0x00, "KEY_S": 0x01, "KEY_D": 0x02, "KEY_F": 0x03,
    "KEY_H": 0x04, "KEY_G": 0x05, "KEY_Z": 0x06, "KEY_X": 0x07,
    "KEY_C": 0x08, "KEY_V": 0x09, "KEY_B": 0x0B,
    "KEY_Q": 0x0C, "KEY_W": 0x0D, "KEY_E": 0x0E, "KEY_R": 0x0F,
    "KEY_Y": 0x10, "KEY_T": 0x11, "KEY_O": 0x1F, "KEY_U": 0x20,
    "KEY_I": 0x22, "KEY_P": 0x23, "KEY_L": 0x25, "KEY_J": 0x26,
    "KEY_K": 0x28, "KEY_N": 0x2D, "KEY_M": 0x2E,
    "KEY_1": 0x12, "KEY_2": 0x13, "KEY_3": 0x14, "KEY_4": 0x15,
    "KEY_5": 0x17, "KEY_6": 0x16, "KEY_7": 0x1A, "KEY_8": 0x1C,
    "KEY_9": 0x19, "KEY_0": 0x1D,
    "KEY_MINUS": 0x1B, "KEY_EQUAL": 0x18, "KEY_LEFTBRACE": 0x21,
    "KEY_RIGHTBRACE": 0x1E, "KEY_SEMICOLON": 0x29, "KEY_APOSTROPHE": 0x27,
    "KEY_GRAVE": 0x32, "KEY_BACKSLASH": 0x2A, "KEY_COMMA": 0x2B,
    "KEY_DOT": 0x2F, "KEY_SLASH": 0x2C,
    "KEY_SPACE": 0x31, "KEY_ENTER": 0x24, "KEY_TAB": 0x30,
    "KEY_BACKSPACE": 0x33, "KEY_ESC": 0x35,
    "KEY_LEFTSHIFT": 0x38, "KEY_RIGHTSHIFT": 0x38,
    "KEY_LEFTALT": 0x3A, "KEY_RIGHTALT": 0x3A,
    "KEY_LEFTCTRL": 0x37, "KEY_RIGHTCTRL": 0x37,
    "KEY_LEFTMETA": 0x37, "KEY_RIGHTMETA": 0x37,
    # Caps Lock remapped to Cmd — Rii Mini's Ctrl is in an awkward spot.
    # Real Caps Lock would be 0x39 but we don't need it on a Mac Plus.
    "KEY_CAPSLOCK": 0x37,
    "KEY_LEFT": 0x3B, "KEY_RIGHT": 0x3C, "KEY_DOWN": 0x3D, "KEY_UP": 0x3E,
}

# Joy Bonnet GPIO pinout (BCM numbering) — from Adafruit pinout
JOY_BUTTONS_GPIO = {
    "A":      12,
    "B":      6,
    "X":      16,
    "Y":      13,
    "SELECT": 20,
    "START":  26,
    "UP":     4,
    "DOWN":   17,
    "LEFT":   27,
    "RIGHT":  23,
    "PLAYER1": 5,
    "PLAYER2": 22,
}

# Button -> Mac action
JOY_ACTIONS = {
    "A":       ("mouse_button",),
    "B":       ("key", 0x31),  # space
    "X":       ("key", 0x38),  # shift
    "Y":       ("key", 0x3A),  # option
    "SELECT":  ("key", 0x35),  # esc
    "START":   ("key", 0x37),  # command
    "UP":      ("key", 0x3E),
    "DOWN":    ("key", 0x3D),
    "LEFT":    ("key", 0x3B),
    "RIGHT":   ("key", 0x3C),
    "PLAYER1": ("key", 0x0C),  # Q
    "PLAYER2": ("key", 0x0D),  # W
}

# Analog joystick deadzone + speed. ADS1015 returns ~-32768..32767 (16-bit
# signed) but only 12 bits of resolution. The Joy Bonnet stick rests near
# center (~0) and goes to ±15000 at the extremes (varies per unit).
STICK_DEADZONE = 4000
STICK_MAX = 15000
STICK_SPEED_MAX = 8  # max mouse pixels per poll (was 12)
STICK_CURVE = 2.5    # exponent: >1 = slow near center, fast at edges

# Fleet hosts are discovered live from `tailscale status --json`. Anything
# seen in the last FLEET_RECENT_DAYS days is candidate; we cap at
# FLEET_MAX_HOSTS so the CYD UI stays tidy and packets fit in 256B.
FLEET_POLL_SECS = 30
FLEET_PROBE_TIMEOUT = 1.5
FLEET_RECENT_DAYS = 14
FLEET_MAX_HOSTS = 8

# Writer file server — Mac apps via the firmware send UDP commands here,
# we store files as plain text under ~/cyd-writer/ so they're easy to
# read/edit over ssh. Wire protocol (one line per command):
#   LIST                 -> "L name1\nname2\n..."
#   READ <name> <off>    -> "D <bytes>" raw chunk (up to FILE_CHUNK bytes)
#   WRITE <name> <off>\n<body>  -> "OK"  (off==0 truncates; subsequent appends)
#   SIZE <name>          -> "S <bytes>" or "E notfound"
FILE_PORT = 5006
# Where Writer / Scratch notes are stored on the chip-side Pi. Override
# with CYD_FILE_DIR env var. Bridge runs as root via systemd-run, so an
# explicit absolute path keeps things predictable regardless of $HOME.
FILE_DIR = os.environ.get("CYD_FILE_DIR", "/home/pi/cyd-writer")
FILE_CHUNK = 1400  # one UDP packet
# Friendly names — keep <= 12 chars. Use to map raw tailscale hostnames
# to something readable on the Fleet display. Edit for your own fleet.
FLEET_NAME_OVERRIDES = {
    # "ubuntu-homelab": "homelab",
    # "Your Long Mac Hostname": "shortname",
}


CYD_HOSTNAME = "cydintosh"
LEASES_PATH = "/var/lib/misc/dnsmasq.leases"


def _lookup_cyd_ip():
    """Read dnsmasq leases for the CYD's current IP. Returns None if not
    yet associated. CYD identifies itself via DHCP hostname 'cydintosh'."""
    try:
        with open(LEASES_PATH) as f:
            for line in f:
                parts = line.split()
                if len(parts) >= 4 and parts[3] == CYD_HOSTNAME:
                    return parts[2]
    except FileNotFoundError:
        return None
    return None


# CYD-associated cache. We can't fork `iw` per packet (would crush CPU at
# 20-30 Hz), so we cache for 2s. If the CYD drops, sender pauses briefly
# until the next check confirms — that's the right trade.
_assoc_state = {"ok": True, "checked": 0.0}

def _cyd_associated():
    now = time.time()
    if now - _assoc_state["checked"] < 2.0:
        return _assoc_state["ok"]
    _assoc_state["checked"] = now
    try:
        import subprocess
        out = subprocess.check_output(
            ["sudo", "iw", "dev", "ap0", "station", "dump"],
            timeout=1, stderr=subprocess.DEVNULL
        )
        _assoc_state["ok"] = b"Station " in out
    except Exception:
        _assoc_state["ok"] = True  # fail-open so we don't deafen on iw hiccups
    return _assoc_state["ok"]


class Sender:
    def __init__(self, host, port):
        # CYD has a static IP (10.42.0.50) — send unicast. Broadcast was
        # causing "spotty" cursor because ESP32 power-save skips DTIM
        # buffered multicast/broadcast frames intermittently. Unicast is
        # delivered immediately and isn't subject to DTIM buffering.
        self.port = port
        self.target = (host, port)
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.sock.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
        self._lock = threading.Lock()

    def _send(self, msg):
        with self._lock:
            self.sock.sendto(msg, self.target)

    def kbd(self, scancode, down):
        self._send(f"K {'D' if down else 'U'} {scancode:02x}\n".encode())

    def mouse_delta(self, dx, dy):
        self._send(f"M D {dx} {dy}\n".encode())

    def mouse_button(self, down):
        self._send(f"M B {1 if down else 0}\n".encode())

    def fleet(self, statuses):
        # statuses: list of (name, 'U'|'D')
        msg = "F " + " ".join(f"{n}={s}" for n, s in statuses) + "\n"
        self._send(msg.encode())


# ---------- keyboard ----------

def find_keyboard_device():
    try:
        from evdev import list_devices, InputDevice, ecodes
    except ImportError:
        return None
    for path in list_devices():
        try:
            dev = InputDevice(path)
            caps = dev.capabilities()
            keys = caps.get(ecodes.EV_KEY, [])
            if ecodes.KEY_A in keys and ecodes.KEY_SPACE in keys:
                return path
        except Exception:
            continue
    return None


def keyboard_thread(sender, device_path):
    try:
        from evdev import InputDevice, categorize, ecodes, KeyEvent
    except ImportError:
        print("evdev unavailable, kbd disabled", file=sys.stderr)
        return

    while True:
        path = device_path or find_keyboard_device()
        if not path:
            time.sleep(3)
            continue
        try:
            dev = InputDevice(path)
            print(f"[kbd] {dev.name} @ {path}", file=sys.stderr, flush=True)
            dev.grab()
            for event in dev.read_loop():
                if event.type != ecodes.EV_KEY:
                    continue
                ke = categorize(event)
                key_name = ke.keycode if isinstance(ke.keycode, str) else ke.keycode[0]
                scancode = LINUX_TO_MAC_SCANCODE.get(key_name)
                if scancode is None:
                    continue
                if ke.keystate == KeyEvent.key_down:
                    sender.kbd(scancode, True)
                elif ke.keystate == KeyEvent.key_up:
                    sender.kbd(scancode, False)
        except (FileNotFoundError, OSError) as e:
            print(f"[kbd] {e}; retry 3s", file=sys.stderr)
            time.sleep(3)


# ---------- Joy Bonnet buttons (direct GPIO) ----------

def joy_buttons_thread(sender):
    try:
        import RPi.GPIO as GPIO
    except ImportError:
        print("[joy-btn] RPi.GPIO unavailable, disabled", file=sys.stderr)
        return

    GPIO.setmode(GPIO.BCM)
    GPIO.setwarnings(False)
    for name, pin in JOY_BUTTONS_GPIO.items():
        GPIO.setup(pin, GPIO.IN, pull_up_down=GPIO.PUD_UP)
    print(f"[joy-btn] {len(JOY_BUTTONS_GPIO)} buttons on GPIO", file=sys.stderr)

    last = {name: True for name in JOY_BUTTONS_GPIO}  # True = unpressed (pulled high)
    try:
        while True:
            for name, pin in JOY_BUTTONS_GPIO.items():
                v = bool(GPIO.input(pin))
                if v != last[name]:
                    pressed = (v is False)
                    action = JOY_ACTIONS.get(name)
                    if action:
                        if action[0] == "mouse_button":
                            sender.mouse_button(pressed)
                        elif action[0] == "key":
                            sender.kbd(action[1], pressed)
                    last[name] = v
            time.sleep(0.01)
    finally:
        GPIO.cleanup()


# ---------- Joy Bonnet analog stick (ADS1015) ----------

def joy_stick_thread(sender):
    try:
        import board, busio
        from adafruit_ads1x15.ads1015 import ADS1015
        from adafruit_ads1x15.analog_in import AnalogIn
    except ImportError:
        print("[joy-stk] ADS1015 lib unavailable, disabled. apt install python3-pip + "
              "pip install adafruit-circuitpython-ads1x15", file=sys.stderr)
        return

    try:
        i2c = busio.I2C(board.SCL, board.SDA)
        ads = ADS1015(i2c, address=0x48)
        # Empirically on Willy's Joy Bonnet, the stick's physical X axis is on
        # AIN1 (not AIN0 as docs suggest), and Y on AIN0. Swapped here.
        x_chan = AnalogIn(ads, 1)
        y_chan = AnalogIn(ads, 0)
    except Exception as e:
        print(f"[joy-stk] init failed: {e}", file=sys.stderr)
        return

    # Calibrate center from first 5 reads
    cx = cy = 0
    for _ in range(5):
        cx += x_chan.value
        cy += y_chan.value
        time.sleep(0.05)
    cx //= 5
    cy //= 5
    print(f"[joy-stk] center calibrated: x={cx} y={cy}", file=sys.stderr)

    while True:
        try:
            rx = x_chan.value - cx
            ry = y_chan.value - cy
        except Exception:
            time.sleep(0.5)
            continue

        dx = scale_stick_axis(rx)
        dy = scale_stick_axis(-ry)  # Y axis inverted on Willy's unit
        # Joy Bonnet stick: positive Y is DOWN, positive X is RIGHT. Adjust signs.
        # Send at full poll rate (~33 Hz). With hostapd beacon=50ms +
        # dtim=1 the AP no longer buffers enough to cause pileup, and
        # gating by station-associated avoids sending into a dead link.
        if (dx or dy) and _cyd_associated():
            sender.mouse_delta(dx, dy)
        time.sleep(0.03)


def _friendly(name):
    name = FLEET_NAME_OVERRIDES.get(name, name)
    name = name.replace(" ", "_").replace("'", "").replace("’", "")
    return name[:12]


def discover_fleet_hosts():
    """Return [(friendly_name, tailscale_ip, online_hint)] from `tailscale
    status --json`. Filters to peers seen in the last FLEET_RECENT_DAYS
    days; sorts online-first; caps at FLEET_MAX_HOSTS."""
    import json
    import datetime
    import subprocess
    try:
        out = subprocess.check_output(["sudo", "tailscale", "status", "--json"],
                                      timeout=5, stderr=subprocess.DEVNULL)
        d = json.loads(out)
    except Exception as e:
        print(f"[fleet] tailscale status failed: {e}", file=sys.stderr)
        return []

    now = datetime.datetime.now(datetime.timezone.utc)
    cutoff = now - datetime.timedelta(days=FLEET_RECENT_DAYS)
    candidates = []  # (name, ip, online, last_seen_dt)
    # Self first
    me = d.get("Self", {})
    if me:
        candidates.append((_friendly(me.get("HostName", "self")),
                           (me.get("TailscaleIPs") or ["?"])[0],
                           True, now))
    for _, p in (d.get("Peer") or {}).items():
        name = p.get("HostName", "")
        ips = p.get("TailscaleIPs") or []
        if not name or not ips:
            continue
        # Mobile devices (iPhone/iPad) sign in as "localhost". Useless for
        # fleet display; filter out.
        if name == "localhost":
            continue
        online = bool(p.get("Online"))
        last = p.get("LastSeen", "")
        when = now
        if last and not last.startswith("0001"):
            try:
                when = datetime.datetime.fromisoformat(last.replace("Z", "+00:00"))
            except Exception:
                when = cutoff  # parse fail → treat as old
        if not online and when < cutoff:
            continue
        candidates.append((_friendly(name), ips[0], online, when))
    # Online-first, then most-recently-seen first
    candidates.sort(key=lambda x: (not x[2], -x[3].timestamp()))
    return [(n, ip, o) for n, ip, o, _ in candidates[:FLEET_MAX_HOSTS]]


def file_server_thread():
    """UDP file server on FILE_PORT. ESP32 firmware proxies Writer's IPC
    file commands to here. Files live in FILE_DIR as plain text — `ssh
    chip; ls ~/cyd-writer/` and you can manage them with normal tools."""
    os.makedirs(FILE_DIR, exist_ok=True)
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.bind(("", FILE_PORT))
    print(f"[file] listening on :{FILE_PORT}  dir={FILE_DIR}",
          file=sys.stderr, flush=True)

    def safe_path(name):
        # name must be a single filename, no path traversal
        if not name or "/" in name or "\0" in name or name.startswith("."):
            return None
        return os.path.join(FILE_DIR, name)

    while True:
        try:
            data, addr = sock.recvfrom(8192)
        except Exception:
            continue
        try:
            head, _, body = data.partition(b"\n")
            parts = head.decode("utf-8", "replace").split()
            cmd = parts[0] if parts else ""
            print(f"[file] {addr[0]} {cmd} {parts[1:3]} body={len(body)}",
                  file=sys.stderr, flush=True)
            if cmd == "TIME":
                # Return current wall-clock as Unix seconds. Mac side
                # converts to Mac epoch (1904-based) by adding 2082844800.
                sock.sendto(f"T {int(time.time())}".encode(), addr)
                continue
            if cmd == "LIST":
                names = sorted(os.listdir(FILE_DIR))
                out = b"L " + ("\n".join(names)).encode()
                sock.sendto(out, addr)
            elif cmd == "SIZE" and len(parts) == 2:
                p = safe_path(parts[1])
                if p and os.path.isfile(p):
                    sock.sendto(f"S {os.path.getsize(p)}".encode(), addr)
                else:
                    sock.sendto(b"E notfound", addr)
            elif cmd == "READ" and len(parts) == 3:
                p = safe_path(parts[1])
                off = int(parts[2])
                if not p or not os.path.isfile(p):
                    sock.sendto(b"E notfound", addr); continue
                with open(p, "rb") as f:
                    f.seek(off)
                    chunk = f.read(FILE_CHUNK)
                sock.sendto(b"D " + chunk, addr)
            elif cmd == "WRITE" and len(parts) == 3:
                p = safe_path(parts[1])
                off = int(parts[2])
                if not p:
                    sock.sendto(b"E badname", addr); continue
                mode = "wb" if off == 0 else "r+b"
                try:
                    f = open(p, mode)
                except FileNotFoundError:
                    f = open(p, "wb")
                with f:
                    f.seek(off)
                    f.write(body)
                sock.sendto(b"OK", addr)
            elif cmd == "DELETE" and len(parts) == 2:
                p = safe_path(parts[1])
                if p and os.path.exists(p):
                    os.remove(p)
                    sock.sendto(b"OK", addr)
                else:
                    sock.sendto(b"E notfound", addr)
            else:
                sock.sendto(b"E unknown", addr)
        except Exception as e:
            sock.sendto(f"E {e!r}".encode()[:200], addr)


def ota_http_thread():
    """Serve files from CYD_OTA_DIR (default /home/pi/cyd-ota-staging/) on
    port 8000. CYD's /ota/pull endpoint fetches from here on trigger."""
    import http.server
    import socketserver
    staging = os.environ.get("CYD_OTA_DIR", "/home/pi/cyd-ota-staging")
    os.makedirs(staging, exist_ok=True)

    class Handler(http.server.SimpleHTTPRequestHandler):
        def __init__(self, *a, **kw):
            super().__init__(*a, directory=staging, **kw)
        def log_message(self, fmt, *args):
            sys.stderr.write(f"[ota-http] {self.address_string()} {fmt % args}\n")
            sys.stderr.flush()

    # ThreadingTCPServer so multiple requests don't queue.
    class TS(socketserver.ThreadingTCPServer):
        allow_reuse_address = True
    srv = TS(("", 8000), Handler)
    print(f"[ota-http] listening on :8000  dir={staging}",
          file=sys.stderr, flush=True)
    srv.serve_forever()


def fleet_thread(sender):
    """Discover + probe each Tailscale host every FLEET_POLL_SECS,
    push status to CYD. Re-discovers each cycle so newly-joined / departed
    machines surface without restart."""
    while True:
        hosts = discover_fleet_hosts()
        statuses = []
        for name, ip, _ in hosts:
            try:
                s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
                s.settimeout(FLEET_PROBE_TIMEOUT)
                s.connect((ip, 22))
                s.close()
                statuses.append((name, "U"))
            except Exception:
                statuses.append((name, "D"))
        try:
            sender.fleet(statuses)
            up = sum(1 for _, s in statuses if s == "U")
            print(f"[fleet] {up}/{len(statuses)} up: " +
                  " ".join(f"{n}={s}" for n, s in statuses),
                  file=sys.stderr, flush=True)
        except Exception as e:
            print(f"[fleet] send failed: {e}", file=sys.stderr)
        time.sleep(FLEET_POLL_SECS)


def scale_stick_axis(v):
    """Map raw ADC delta to mouse pixels with deadzone + curve.

    Linear scaling makes small adjustments hard — even 1px/poll requires
    crossing the deadzone, and the smallest non-zero output is already a
    chunky integer. Curve (>1) flattens the low end so tiny stick
    deflections yield sub-pixel speeds (rounded down to 0 or 1).
    """
    if abs(v) < STICK_DEADZONE:
        return 0
    sign = 1 if v > 0 else -1
    magnitude = (abs(v) - STICK_DEADZONE) / max(1, STICK_MAX - STICK_DEADZONE)
    magnitude = min(magnitude, 1.0) ** STICK_CURVE
    return int(sign * magnitude * STICK_SPEED_MAX)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--host", default=os.environ.get("CYD_HOST", "10.42.0.50"))
    ap.add_argument("--port", type=int, default=5005)
    ap.add_argument("--keyboard", default=None)
    ap.add_argument("--no-keyboard", action="store_true")
    ap.add_argument("--no-joybtn", action="store_true")
    ap.add_argument("--no-joystk", action="store_true")
    ap.add_argument("--no-fleet", action="store_true")
    args = ap.parse_args()

    sender = Sender(args.host, args.port)
    print(f"chip-bridge -> {args.host}:{args.port}", file=sys.stderr)

    threads = []
    if not args.no_keyboard:
        threads.append(threading.Thread(target=keyboard_thread,
                                        args=(sender, args.keyboard), daemon=True))

    if not args.no_joybtn:
        threads.append(threading.Thread(target=joy_buttons_thread,
                                        args=(sender,), daemon=True))

    if not args.no_joystk:
        threads.append(threading.Thread(target=joy_stick_thread,
                                        args=(sender,), daemon=True))

    if not args.no_fleet:
        threads.append(threading.Thread(target=fleet_thread,
                                        args=(sender,), daemon=True))

    threads.append(threading.Thread(target=file_server_thread, daemon=True))
    threads.append(threading.Thread(target=ota_http_thread, daemon=True))

    for t in threads:
        t.start()

    if not threads:
        print("no input sources", file=sys.stderr)
        sys.exit(1)

    try:
        while True:
            time.sleep(60)
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
