"""Runs the desktop simulator on a virtual screen and operates it like a person would: touches, buttons and the web UI.

Every Simulator has its own virtual screen, web port and data folder, so tests can run at the same time.
"""

import ctypes as C
import json
import os
import re
import shutil
import socket
import subprocess
import tempfile
import time
import urllib.error
import urllib.parse
import urllib.request

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "../.."))
BUILD_DIR = os.path.join(ROOT, os.environ.get("PLATFORMIO_BUILD_DIR", ".pio/build"))
ENV = os.environ.get("SIM_ENV", "display-sim-amoled")
AMOLED = "amoled" in ENV
SIZE = 466 if AMOLED else 480

STANDBY, BREW, STEAM, WATER, GRIND = 0, 1, 2, 3, 4
CENTER = (0.5, 0.5)
START_BUTTON = (0.5, 0.785)  # on the brew screen

X = C.CDLL("libX11.so.6")
XT = C.CDLL("libXtst.so.6")
X.XInitThreads()
X.XOpenDisplay.restype = C.c_void_p
X.XDefaultRootWindow.restype = C.c_ulong
X.XDefaultRootWindow.argtypes = [C.c_void_p]
X.XGetImage.restype = C.c_void_p
X.XGetImage.argtypes = [C.c_void_p, C.c_ulong, C.c_int, C.c_int, C.c_uint, C.c_uint, C.c_ulong, C.c_int]
X.XGetPixel.restype = C.c_ulong
X.XGetPixel.argtypes = [C.c_void_p, C.c_int, C.c_int]
X.XDestroyImage.argtypes = [C.c_void_p]
X.XKeysymToKeycode.argtypes = [C.c_void_p, C.c_ulong]
X.XKeysymToKeycode.restype = C.c_ubyte
X.XFlush.argtypes = [C.c_void_p]
X.XCloseDisplay.argtypes = [C.c_void_p]
XT.XTestFakeMotionEvent.argtypes = [C.c_void_p, C.c_int, C.c_int, C.c_int, C.c_ulong]
XT.XTestFakeButtonEvent.argtypes = [C.c_void_p, C.c_uint, C.c_int, C.c_ulong]
XT.XTestFakeKeyEvent.argtypes = [C.c_void_p, C.c_uint, C.c_int, C.c_ulong]

# Prints the machine state as soon as it is complete. With an argument it sends that message first.
WS_SCRIPT = """
const [url, message] = process.argv.slice(1);
const ws = new WebSocket(url), state = {phases: []};
const done = () => { console.log(JSON.stringify(state)); process.exit(0); };
ws.onopen = () => { if (message) { ws.send(message); setTimeout(done, 400); } };
ws.onmessage = event => {
  const m = JSON.parse(event.data);
  if ('process' in m) state.active = !!(m.process && m.process.a);
  if ('m' in m) state.mode = m.m;
  if ('tt' in m) state.target = m.tt;
  if ('tw' in m) state.weight = m.tw;
  if ('ct' in m) state.temperature = m.ct;
  if (m.sys) state.system = m.sys;
  if ('fc' in m) state.flushCools = m.fc;
  if ('wh' in m) state.tooHot = m.wh;
  if ('wu' in m) state.warmupMinutes = m.wu;
  if (m.process) state.process = m.process;
  if ('phase' in m) state.phases.push(m.phase);
  if (!message && 'active' in state && 'mode' in state) done();
};
setTimeout(done, 5000);
"""

# Sends a request and prints its answer.
REQUEST_SCRIPT = """
const [url, request] = process.argv.slice(1);
const ws = new WebSocket(url);
ws.onopen = () => ws.send(request);
ws.onmessage = event => {
  if (JSON.parse(event.data).rid === 'test') { console.log(event.data); process.exit(0); }
};
setTimeout(() => process.exit(1), 5000);
"""


def wait_for(condition, timeout=8.0):
    """The first truthy result of condition(), or its last result when time is up."""
    end = time.time() + timeout
    while True:
        result = condition()
        if result or time.time() > end:
            return result
        time.sleep(0.1)


class Simulator:
    def __init__(self, settings=None, **env):
        self.folder = tempfile.mkdtemp(prefix="gaggimate-sim-")
        self.process = None
        read, write = os.pipe()
        self.xvfb = subprocess.Popen(
            ["Xvfb", "-displayfd", str(write), "-screen", "0", f"{SIZE}x{SIZE}x24", "-nolisten", "tcp"],
            pass_fds=[write],
            stderr=subprocess.DEVNULL,
        )
        os.close(write)
        with os.fdopen(read) as pipe:
            self.display_name = ":" + pipe.readline().strip()
        self.display = X.XOpenDisplay(self.display_name.encode())
        with socket.socket() as free:
            free.bind(("127.0.0.1", 0))
            self.port = free.getsockname()[1]
        # Settings are read at start, so save them in a first run.
        self.start()
        self.post(setupDone="true", **(settings or {}))
        time.sleep(2.5)  # settings are written to disk every 2 seconds
        self.stop()
        self.start(**env)

    def start(self, **env):
        self.log = open(os.path.join(self.folder, "log.txt"), "w")
        self.process = subprocess.Popen(
            [os.path.join(BUILD_DIR, ENV, "program")],
            cwd=self.folder,
            env={
                **os.environ,
                "DISPLAY": self.display_name,
                "SDL_VIDEODRIVER": "x11",
                "SDL_RENDER_DRIVER": "software",
                "GAGGIMATE_SIM_PORT": str(self.port),
                **env,
            },
            stdout=self.log,
            stderr=subprocess.STDOUT,
        )
        if not wait_for(self.answers, 40):
            raise RuntimeError("The simulator did not start: " + self.output()[-500:])
        time.sleep(1)  # the web server answers before the screen reacts to touches

    def stop(self):
        if self.running():
            self.process.terminate()  # quits normally, which also writes the coverage data
            try:
                self.process.wait(15)
            except subprocess.TimeoutExpired:
                self.process.kill()
                self.process.wait()
        self.log.close()

    def cut_power(self):
        self.process.kill()
        self.process.wait()
        self.log.close()
        self.start()

    def close(self):
        if self.process:
            self.stop()
        X.XCloseDisplay(self.display)
        self.xvfb.terminate()
        self.xvfb.wait()
        shutil.rmtree(self.folder, ignore_errors=True)

    def restart(self):
        time.sleep(2.5)  # settings are written to disk every 2 seconds
        self.stop()
        self.start()

    def running(self):
        return self.process.poll() is None

    def output(self):
        with open(os.path.join(self.folder, "log.txt"), errors="replace") as log:
            return log.read()

    # --- web UI ---

    def answers(self):
        try:
            return bool(self.settings())
        except OSError:
            return False

    def settings(self):
        with urllib.request.urlopen(f"http://127.0.0.1:{self.port}/api/settings", timeout=5) as response:
            return json.load(response)

    def post(self, **values):
        """Saves settings and returns the HTTP status; 0 when the simulator quit instead of answering."""
        data = urllib.parse.urlencode(values).encode()
        try:
            with urllib.request.urlopen(f"http://127.0.0.1:{self.port}/api/settings", data=data, timeout=5) as response:
                response.read()
                return response.status
        except urllib.error.HTTPError as error:
            return error.code
        except OSError:
            return 0

    def get(self, path):
        """The content of a page or file; None when there is none."""
        try:
            with urllib.request.urlopen(f"http://127.0.0.1:{self.port}{path}", timeout=5) as response:
                return response.read()
        except urllib.error.HTTPError as error:
            if error.code == 404:
                return None
            raise

    def request(self, name, **values):
        """Sends a request like the web UI does and returns the answer."""
        message = json.dumps({"tp": "req:" + name, "rid": "test", **values})
        command = ["node", "-e", REQUEST_SCRIPT, f"ws://127.0.0.1:{self.port}/ws", message]
        return json.loads(subprocess.run(command, capture_output=True, text=True, timeout=15, check=True).stdout)

    def state(self, message=None):
        command = ["node", "-e", WS_SCRIPT, f"ws://127.0.0.1:{self.port}/ws"]
        if message:
            command.append(json.dumps(message))
        return json.loads(subprocess.run(command, capture_output=True, text=True, timeout=15).stdout)

    def mode(self):
        return self.state().get("mode")

    def active(self):
        return self.state().get("active")

    # --- the machine itself ---

    def tap(self, position=CENTER):
        XT.XTestFakeMotionEvent(self.display, -1, int(SIZE * position[0]), int(SIZE * position[1]), 0)
        X.XFlush(self.display)
        time.sleep(0.1)
        for down in (1, 0):
            XT.XTestFakeButtonEvent(self.display, 1, down, 0)
            X.XFlush(self.display)
            time.sleep(0.2)

    def key(self, name, down=None):
        """Presses a simulator key (see sim/README.md); with down it only presses or only releases."""
        for value in (1, 0) if down is None else (down,):
            XT.XTestFakeKeyEvent(self.display, X.XKeysymToKeycode(self.display, ord(name)), value, 0)
            X.XFlush(self.display)
            time.sleep(0.2)

    def brightness_changes(self):
        return [int(level) for level in re.findall(r"\[sim\] brightness (\d+)", self.output())]

    def brightness(self):
        return (self.brightness_changes() or [16])[-1]

    def wait_for_brightness(self, level, timeout=10.0):
        wait_for(lambda: self.brightness() == level, timeout)
        return self.brightness()

    def pixels(self, left, top, right, bottom):
        """What is on a part of the screen."""
        x, y = int(SIZE * left), int(SIZE * top)
        width, height = int(SIZE * right) - x, int(SIZE * bottom) - y
        image = X.XGetImage(self.display, X.XDefaultRootWindow(self.display), x, y, width, height, 0xFFFFFFFF, 2)
        result = [X.XGetPixel(image, column, row) for row in range(height) for column in range(width)]
        X.XDestroyImage(image)
        return result

    def red_pixels(self):
        """Red pixels where an error shows its warning sign, and where it shows its message."""
        image = X.XGetImage(self.display, X.XDefaultRootWindow(self.display), 0, 0, SIZE, SIZE, 0xFFFFFFFF, 2)

        def count(top, bottom):
            total = 0
            for y in range(int(SIZE * top), int(SIZE * bottom)):
                for x in range(int(SIZE * 0.19), int(SIZE * 0.81)):
                    pixel = X.XGetPixel(image, x, y)
                    red, other = pixel >> 16 & 255, max(pixel >> 8 & 255, pixel & 255)
                    total += red > 40 and red > 2.5 * other
            return total

        result = count(0.23, 0.69), count(0.73, 0.9)
        X.XDestroyImage(image)
        return result
