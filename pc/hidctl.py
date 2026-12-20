#!/usr/bin/env python3
"""hidctl.py - control the ESP32 BLE HID bridge (keyboard + mouse) over USB serial.

Examples:
    hidctl.py status
    hidctl.py --url http://192.168.1.50 --token 482913 text "hello"
    hidctl.py text "hello world"
    hidctl.py key ctrl+c
    hidctl.py key ctrl+shift+t
    hidctl.py key --action down ctrl
    hidctl.py click left
    hidctl.py click left -n 2
    hidctl.py move 200 -50
    hidctl.py scroll 3
    hidctl.py release
"""

import argparse
import glob
import json
import os
import select
import struct
import sys
import time
import urllib.error
import urllib.request

if os.name != "nt":
    import fcntl
    import termios

DEFAULT_TIMEOUT = 5.0
TEXT_CHUNK = 200

# Names accepted by the firmware's "mods" / modifier-only key combos.
MODIFIER_NAMES = {
    "ctrl", "control", "lctrl", "leftctrl",
    "shift", "lshift", "leftshift",
    "alt", "option", "opt", "lalt", "leftalt",
    "gui", "win", "cmd", "command", "super", "meta", "lgui",
    "rctrl", "rightctrl", "rshift", "rightshift",
    "ralt", "roption", "rightalt", "rgui", "rwin", "rcmd", "rightgui",
}

# Characters the firmware's US-layout text map supports (besides printable ASCII).
SUPPORTED_EXTRA = {"\n", "\t", "\b", "\x1b"}

BUTTONS = ("left", "right", "middle", "back", "forward")


# --------------------------------------------------------------------------- transport


class PosixSerial:
    """Minimal raw-mode serial port using only the standard library (macOS/Linux)."""

    def __init__(self, path):
        self.path = path
        self._buf = b""
        self.fd = os.open(path, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
        try:
            attrs = termios.tcgetattr(self.fd)
            iflag, oflag, cflag, lflag, ispeed, ospeed, cc = attrs
            iflag &= ~(
                termios.IGNBRK | termios.BRKINT | termios.PARMRK | termios.ISTRIP
                | termios.INLCR | termios.IGNCR | termios.ICRNL
                | termios.IXON | termios.IXOFF | termios.IXANY
            )
            oflag &= ~termios.OPOST
            lflag &= ~(termios.ECHO | termios.ECHONL | termios.ICANON | termios.ISIG | termios.IEXTEN)
            cflag &= ~(termios.CSIZE | termios.PARENB | termios.CSTOPB)
            cflag |= termios.CS8 | termios.CREAD | termios.CLOCAL
            cc[termios.VMIN] = 0
            cc[termios.VTIME] = 0
            termios.tcsetattr(self.fd, termios.TCSANOW, [iflag, oflag, cflag, lflag, ispeed, ospeed, cc])
            try:
                # Keep DTR/RTS deasserted so USB-Serial/JTAG boards are not reset/boot-strapped by open().
                bits = getattr(termios, "TIOCM_DTR", 0x002) | getattr(termios, "TIOCM_RTS", 0x004)
                fcntl.ioctl(self.fd, termios.TIOCMBIC, struct.pack("I", bits))
            except OSError:
                pass
            termios.tcflush(self.fd, termios.TCIOFLUSH)
        except Exception:
            os.close(self.fd)
            raise

    def write(self, data):
        view = memoryview(data)
        sent = 0
        deadline = time.monotonic() + 2.0
        while sent < len(data):
            try:
                sent += os.write(self.fd, view[sent:])
            except BlockingIOError:
                remaining = deadline - time.monotonic()
                if remaining <= 0:
                    raise TimeoutError("serial write timed out")
                select.select([], [self.fd], [], remaining)

    def read_line(self, deadline):
        while True:
            idx = self._buf.find(b"\n")
            if idx >= 0:
                line, self._buf = self._buf[:idx], self._buf[idx + 1:]
                return line.rstrip(b"\r")
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                return None
            ready, _, _ = select.select([self.fd], [], [], remaining)
            if not ready:
                return None
            try:
                chunk = os.read(self.fd, 4096)
            except BlockingIOError:
                continue
            except OSError:
                return None
            if not chunk:
                time.sleep(0.01)
                continue
            self._buf += chunk

    def close(self):
        try:
            os.close(self.fd)
        except OSError:
            pass


class PyserialPort:
    """Fallback transport (used on Windows) based on pyserial."""

    def __init__(self, path):
        import serial  # noqa: F401  (ImportError handled by caller)

        self.path = path
        self.ser = serial.Serial(path, 115200, timeout=0)
        try:
            self.ser.dtr = False
            self.ser.rts = False
        except Exception:
            pass
        self.ser.reset_input_buffer()
        self._buf = b""

    def write(self, data):
        self.ser.write(data)
        self.ser.flush()

    def read_line(self, deadline):
        while True:
            idx = self._buf.find(b"\n")
            if idx >= 0:
                line, self._buf = self._buf[:idx], self._buf[idx + 1:]
                return line.rstrip(b"\r")
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                return None
            self.ser.timeout = min(remaining, 0.2)
            chunk = self.ser.read(4096)
            if chunk:
                self._buf += chunk
            elif time.monotonic() >= deadline:
                return None

    def close(self):
        try:
            self.ser.close()
        except Exception:
            pass


def find_port(explicit=None):
    if explicit:
        return explicit
    env = os.environ.get("HIDCTL_PORT")
    if env:
        return env
    cands = []
    if os.name == "nt":
        try:
            from serial.tools import list_ports
        except ImportError as exc:
            raise RuntimeError("no --port given and pyserial is not installed") from exc
        ports = list(list_ports.comports())
        cands = [p.device for p in ports if getattr(p, "vid", None) == 0x303A]
        if not cands:
            cands = [p.device for p in ports]
    else:
        patterns = ["/dev/cu.usbmodem*"] if sys.platform == "darwin" else ["/dev/ttyACM*", "/dev/ttyUSB*"]
        cands = sorted(p for pat in patterns for p in glob.glob(pat))
    if len(cands) == 1:
        return cands[0]
    if not cands:
        raise RuntimeError("no serial port found; is the board plugged in? (use --port to specify)")
    raise RuntimeError("multiple serial ports found (" + ", ".join(cands) + "); use --port to pick one")


def open_port(path):
    if os.name == "nt":
        try:
            return PyserialPort(path)
        except ImportError as exc:
            raise RuntimeError("on Windows, install pyserial first: pip install pyserial") from exc
    return PosixSerial(path)


class HidBridge:
    def __init__(self, port, verbose=False):
        self.ser = open_port(port)
        self.verbose = verbose
        self._id = 0

    def close(self):
        self.ser.close()

    def request(self, payload, timeout=DEFAULT_TIMEOUT):
        self._id += 1
        req_id = self._id
        msg = dict(payload)
        msg["id"] = req_id
        data = (json.dumps(msg, ensure_ascii=False, separators=(",", ":")) + "\n").encode("utf-8")
        self.ser.write(data)
        deadline = time.monotonic() + timeout
        while True:
            line = self.ser.read_line(deadline)
            if line is None:
                raise TimeoutError(
                    f"no response within {timeout:.1f}s on {self.ser.path} "
                    "(wrong port, or firmware not running?)"
                )
            text = line.decode("utf-8", "replace").strip()
            if not text:
                continue
            if text.startswith("{"):
                try:
                    resp = json.loads(text)
                except json.JSONDecodeError:
                    continue
                if isinstance(resp, dict) and resp.get("id", req_id) == req_id:
                    return resp
                continue
            if self.verbose:
                print(text, file=sys.stderr)


class HttpBridge:
    """Client for the board's Wi-Fi HTTP API (POST /cmd with X-API-Token)."""

    def __init__(self, base_url, token=None):
        self.base = base_url.rstrip("/")
        self.token = token
        self.path = self.base

    def close(self):
        pass

    def request(self, payload, timeout=DEFAULT_TIMEOUT):
        msg = dict(payload)
        data = json.dumps(msg, ensure_ascii=False, separators=(",", ":")).encode("utf-8")
        req = urllib.request.Request(self.base + "/cmd", data=data, method="POST")
        req.add_header("Content-Type", "application/json")
        if self.token:
            req.add_header("X-API-Token", self.token)
        try:
            with urllib.request.urlopen(req, timeout=timeout) as resp:
                body = resp.read().decode("utf-8", "replace")
        except urllib.error.HTTPError as exc:
            body = exc.read().decode("utf-8", "replace")
            if exc.code == 401:
                raise RuntimeError(
                    "unauthorized: pass --token/-t (or set HIDCTL_TOKEN) with the CODE shown on the device Wi-Fi screen"
                ) from exc
            try:
                return json.loads(body)
            except json.JSONDecodeError:
                raise RuntimeError(f"HTTP {exc.code}: {body[:200]}") from exc
        except urllib.error.URLError as exc:
            raise RuntimeError(f"cannot reach {self.base}: {exc.reason}") from exc
        try:
            return json.loads(body)
        except json.JSONDecodeError as exc:
            raise RuntimeError(f"bad response from device: {body[:200]!r}") from exc


# --------------------------------------------------------------------------- helpers


def parse_combo(combo):
    """'ctrl+shift+t' -> (['ctrl', 'shift'], 't'); 'ctrl' -> (['ctrl'], None); '+' -> ([], '+')."""
    if combo == "+":
        return [], "+"
    parts = combo.split("+")
    if len(parts) == 1:
        if parts[0].lower() in MODIFIER_NAMES:
            return [parts[0]], None
        return [], parts[0]
    if parts[-1] == "":
        # "ctrl++" -> trailing '+' is the key itself
        parts = parts[:-2] + ["+"]
    parts = [p for p in parts if p]
    if parts and all(p.lower() in MODIFIER_NAMES for p in parts):
        return parts, None
    return parts[:-1], parts[-1]


def validate_text(text):
    for i, ch in enumerate(text):
        code = ord(ch)
        if ch in SUPPORTED_EXTRA:
            continue
        if 0x20 <= code <= 0x7E:
            continue
        if ch == "\r":
            continue
        if code > 0x7E:
            return f"non-ASCII character {ch!r} at index {i} (the bridge types US-layout ASCII only)"
        return f"unsupported character {ch!r} (0x{code:02X}) at index {i}"
    return None


def text_chunks(text):
    """Split text into pieces whose JSON encoding comfortably fits the firmware line buffer."""
    chunks, cur, cur_len = [], [], 0
    for ch in text:
        # worst-case JSON escaping: 6 bytes (\uXXXX) for control chars, 2 for quote/backslash
        esc = 6 if ord(ch) < 0x20 else (2 if ch in '"\\' else 1)
        if cur and (len(cur) >= TEXT_CHUNK or cur_len + esc > 500):
            chunks.append("".join(cur))
            cur, cur_len = [], 0
        cur.append(ch)
        cur_len += esc
    chunks.append("".join(cur))
    return chunks


def build_requests(args):
    """Return a list of (payload, timeout) pairs for the chosen subcommand."""
    cmd = args.command
    if cmd == "status":
        return [({"cmd": "status"}, 3.0)]
    if cmd == "text":
        text = " ".join(args.text)
        err = validate_text(text)
        if err:
            raise ValueError(err)
        delay = max(0, min(1000, args.delay))
        reqs = []
        for chunk in text_chunks(text):
            payload = {"cmd": "text", "text": chunk}
            if delay != 8:
                payload["delay_ms"] = delay
            # ~10ms hold + inter-key delay + BLE round trips per character
            timeout = 10.0 + len(chunk) * (delay + 60) / 1000.0
            reqs.append((payload, timeout))
        return reqs
    if cmd == "key":
        reqs = []
        for combo in args.keys:
            mods, key = parse_combo(combo)
            payload = {"cmd": "key", "action": args.action, "hold_ms": args.hold}
            if mods:
                payload["mods"] = mods
            if key is not None:
                payload["key"] = key
            reqs.append((payload, 8.0))
        return reqs
    if cmd == "move":
        steps = max(abs(args.dx), abs(args.dy) + 126) // 127
        return [({"cmd": "mouse", "action": "move", "dx": args.dx, "dy": args.dy}, 5.0 + steps * 0.02)]
    if cmd == "click":
        return [({
            "cmd": "mouse", "action": "click", "button": args.button,
            "count": args.count, "hold_ms": args.hold,
        }, 5.0 + args.count * (args.hold + 50) / 1000.0)]
    if cmd in ("down", "up"):
        return [({"cmd": "mouse", "action": cmd, "button": args.button}, 5.0)]
    if cmd == "scroll":
        steps = (abs(args.dy) + 126) // 127
        return [({"cmd": "mouse", "action": "scroll", "dy": args.dy}, 5.0 + steps * 0.02)]
    if cmd == "release":
        return [({"cmd": "release"}, 5.0)]
    if cmd == "disconnect":
        return [({"cmd": "disconnect"}, 5.0)]
    if cmd == "clear-bonds":
        return [({"cmd": "clear_bonds"}, 6.0)]
    raise ValueError(f"unknown command {cmd}")


def build_parser():
    p = argparse.ArgumentParser(
        description="Send keyboard/mouse commands to the ESP32 BLE HID bridge over USB serial.",
        epilog="Key combos: 'a', 'enter', 'f1', 'ctrl+c', 'ctrl+shift+t', 'alt+f4', 'gui+r'. "
               "'gui' = Command on macOS / Win key on Windows; 'alt' = Option on macOS / Alt on Windows.",
    )
    p.add_argument("-p", "--port", help="serial port (default: auto-detect, or $HIDCTL_PORT)")
    p.add_argument("-u", "--url", help="use the board's Wi-Fi HTTP API instead of USB serial, e.g. http://192.168.1.50 (or $HIDCTL_URL)")
    p.add_argument("-t", "--token", help="one-time CODE shown on the device Wi-Fi screen (for --url; or $HIDCTL_TOKEN)")
    p.add_argument("-v", "--verbose", action="store_true", help="print firmware log lines to stderr")
    p.add_argument("--json", action="store_true", help="print raw JSON responses")
    sub = p.add_subparsers(dest="command", required=True)
    sub.add_parser("status", help="show BLE connection state and device info")

    t = sub.add_parser("text", help="type a string (US layout, ASCII only)")
    t.add_argument("text", nargs="+", help="text to type (multiple args are joined with spaces)")
    t.add_argument("--delay", type=int, default=8, metavar="MS", help="delay between characters (default 8)")

    k = sub.add_parser("key", help="press keys, e.g. 'enter', 'a', 'ctrl+c', 'ctrl+shift+t'")
    k.add_argument("keys", nargs="+", metavar="COMBO", help="key or modifier+key combo")
    k.add_argument("--action", choices=["tap", "down", "up"], default="tap", help="tap (default), hold down, or release")
    k.add_argument("--hold", type=int, default=12, metavar="MS", help="how long to hold a tapped key (default 12)")

    m = sub.add_parser("move", help="move the mouse pointer relatively (dx>0 right, dy>0 down)")
    m.add_argument("dx", type=int)
    m.add_argument("dy", type=int)

    c = sub.add_parser("click", help="click a mouse button")
    c.add_argument("button", nargs="?", default="left", choices=list(BUTTONS))
    c.add_argument("-n", "--count", type=int, default=1, help="number of clicks (default 1)")
    c.add_argument("--hold", type=int, default=30, metavar="MS", help="press duration (default 30)")

    for name in ("down", "up"):
        b = sub.add_parser(name, help=f"hold/release a mouse button ({name})")
        b.add_argument("button", nargs="?", default="left", choices=list(BUTTONS))

    s = sub.add_parser("scroll", help="scroll the mouse wheel (positive = up, negative = down)")
    s.add_argument("dy", type=int)

    sub.add_parser("release", help="release all held keys and mouse buttons")
    sub.add_parser("disconnect", help="disconnect the currently connected Bluetooth host")
    sub.add_parser("clear-bonds", help="delete all BLE bonds and restart advertising")
    return p


def main(argv=None):
    args = build_parser().parse_args(argv)
    try:
        reqs = build_requests(args)
    except ValueError as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 1

    try:
        url = args.url or os.environ.get("HIDCTL_URL")
        if url:
            bridge = HttpBridge(url, token=args.token or os.environ.get("HIDCTL_TOKEN"))
        else:
            bridge = HidBridge(find_port(args.port), verbose=args.verbose)
    except Exception as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 1

    rc = 0
    try:
        last = None
        for payload, timeout in reqs:
            resp = bridge.request(payload, timeout=timeout)
            last = resp
            if args.json:
                print(json.dumps(resp, ensure_ascii=False))
            if not resp.get("ok"):
                print(f"error: {resp.get('err', 'unknown error')}", file=sys.stderr)
                rc = 1
                break
        if rc == 0 and not args.json:
            if args.command == "status":
                print(f"name:        {last.get('name')}")
                print(f"version:     {last.get('version')}")
                print(f"connected:   {'yes' if last.get('connected') else 'no'}")
                print(f"advertising: {'yes' if last.get('advertising') else 'no'}")
                if last.get("wifi_connected"):
                    print(f"wifi:        yes ({last.get('ssid')}, {last.get('ip')})")
                else:
                    print("wifi:        no")
                if last.get("code"):
                    print(f"code:        {last.get('code')}")
                if last.get("heap") is not None:
                    print(f"heap:        {last.get('heap')} bytes free")
            else:
                print("ok")
    except Exception as exc:
        print(f"error: {exc}", file=sys.stderr)
        rc = 1
    finally:
        bridge.close()
    return rc


if __name__ == "__main__":
    sys.exit(main())
