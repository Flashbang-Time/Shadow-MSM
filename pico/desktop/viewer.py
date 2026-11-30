# SPDX-License-Identifier: GPL-3.0-only
"""960x540 Pico USB display viewer; no graphics rendering is offloaded here."""
import argparse
from pathlib import Path
import sys
_viewer_here=Path(__file__).resolve()
_shared=_viewer_here.parents[1]/"usb_display"/"viewer"
if _shared.is_dir(): sys.path.insert(0,str(_shared))
for _root in list(_viewer_here.parents)[:3]:
    if (_root/"vendor").is_dir(): sys.path.insert(0,str(_root/"vendor"))
import queue
import struct
import threading
import time
import tkinter as tk
from tkinter import ttk, messagebox
import serial
from serial.tools import list_ports
from PIL import ImageTk
from protocol import Parser, DisplayState, ProtocolError, encode, ACK, INPUT, RESYNC, PRESENT

class Link(threading.Thread):
    def __init__(self, port, events):
        super().__init__(daemon=True)
        self.port, self.events = port, events
        self.stop = threading.Event()
        self.outgoing = queue.Queue(maxsize=64)
        self.received = 0
        self.sequence = 0

    def send(self, kind, payload=b""):
        packet = encode(kind, self.sequence, payload)
        try:
            self.outgoing.put_nowait(packet)
        except queue.Full:
            return False
        self.sequence = (self.sequence + 1) & 0xffffffff
        return True

    def post(self, event):
        while not self.stop.is_set():
            try:
                self.events.put(event, timeout=0.1)
                return
            except queue.Full:
                continue

    def run(self):
        parser = Parser()
        try:
            # This opens only the explicitly selected port. Baud is ignored by USB CDC firmware.
            with serial.Serial(self.port, 115200, timeout=0.02, write_timeout=1,
                               rtscts=False, dsrdtr=False) as connection:
                connection.dtr = True
                connection.reset_input_buffer()
                self.send(RESYNC)
                self.post(("status", "Connected; receiving initial image..."))
                while not self.stop.is_set():
                    for _ in range(16):
                        try:
                            data = self.outgoing.get_nowait()
                        except queue.Empty:
                            break
                        if connection.write(data) != len(data):
                            raise serial.SerialTimeoutException("short USB write")
                    data = connection.read(min(8192, max(1, connection.in_waiting)))
                    self.received += len(data)
                    errors = parser.errors
                    packets = parser.feed(data)
                    if parser.errors != errors:
                        self.post(("fault", "CRC/header error; requesting a fresh image"))
                        self.send(RESYNC)
                    for packet in packets:
                        self.post(("packet", packet))
        except (serial.SerialException, OSError) as error:
            self.post(("error", str(error)))
        finally:
            self.post(("closed", None))

class Demo(threading.Thread):
    def __init__(self, path, events):
        super().__init__(daemon=True)
        self.path, self.events = path, events
        self.stop = threading.Event()
        self.received = 0

    def send(self, kind, payload=b""):
        return True

    def run(self):
        try:
            while not self.stop.is_set():
                parser = Parser()
                with self.path.open("rb") as source:
                    while not self.stop.is_set():
                        data = source.read(4096)
                        if not data:
                            break
                        self.received += len(data)
                        for packet in parser.feed(data):
                            while not self.stop.is_set():
                                try:
                                    self.events.put(("packet", packet), timeout=0.1)
                                    break
                                except queue.Full:
                                    pass
                            if packet.kind == PRESENT and self.stop.wait(0.05):
                                return
        except OSError as error:
            self.events.put(("error", str(error)))

class Viewer:
    def __init__(self, root, port=None, demo=False):
        self.root = root
        root.title("Shadow-MSM Linux Desktop")
        root.resizable(False, False)
        self.events = queue.Queue(maxsize=128)
        self.link = None
        self.state = DisplayState()
        self.mouse = (480, 360)
        self.pending_mouse = None
        self.input_counter = 0
        self.is_demo = False
        self.frame_times = []
        self.started = time.monotonic()
        self.last_rate_time, self.last_bytes = self.started, 0
        self.rate = 0.0
        bar = ttk.Frame(root, padding=8)
        bar.pack(fill="x")
        ttk.Label(bar, text="USB CDC port:").pack(side="left")
        self.port = tk.StringVar(value=port or "")
        self.ports = ttk.Combobox(bar, textvariable=self.port, width=30, state="readonly")
        self.ports.pack(side="left", padx=6)
        ttk.Button(bar, text="Refresh", command=self.refresh).pack(side="left", padx=3)
        ttk.Button(bar, text="Connect", command=self.connect).pack(side="left", padx=3)
        ttk.Button(bar, text="Disconnect", command=self.disconnect).pack(side="left", padx=3)
        ttk.Button(bar, text="Full refresh", command=self.resync).pack(side="left", padx=3)
        ttk.Button(bar, text="Preview", command=self.demo).pack(side="left", padx=3)
        self.canvas = tk.Canvas(root, width=960, height=540, highlightthickness=0, takefocus=True)
        self.canvas.pack()
        self.photo = ImageTk.PhotoImage(self.state.front)
        self.image_id = self.canvas.create_image(0, 0, anchor="nw", image=self.photo)
        self.status = tk.StringVar(value="Boot Linux on the modem, then connect the Pico. Preview works offline.")
        ttk.Label(root, textvariable=self.status, padding=8).pack(fill="x")
        self.stats = tk.StringVar(value="960 x 540 | Linux applications | Pico rasterization and input")
        ttk.Label(root, textvariable=self.stats, padding=(8, 0, 8, 8)).pack(fill="x")
        self.canvas.bind("<Motion>", self.motion)
        self.canvas.bind("<ButtonPress>", lambda e: self.button(e, 1))
        self.canvas.bind("<ButtonRelease>", lambda e: self.button(e, 0))
        self.canvas.bind("<KeyPress>", lambda e: self.key(e, 1))
        self.canvas.bind("<KeyRelease>", lambda e: self.key(e, 0))
        root.protocol("WM_DELETE_WINDOW", self.close)
        self.refresh()
        root.after(8, self.poll)
        root.after(33, self.mouse_tick)
        if demo:
            root.after(100, self.demo)
        elif port:
            root.after(100, self.connect)

    def refresh(self):
        ports = list(list_ports.comports())
        self.ports["values"] = [p.device for p in ports]
        if not self.port.get():
            pico = [p.device for p in ports if p.vid == 0x2e8a]
            if len(pico) == 1:
                self.port.set(pico[0])

    def disconnect(self):
        if self.link:
            self.link.stop.set()
            self.link.join(timeout=1.5)
            if self.link.is_alive():
                self.status.set("Waiting for the old connection to close; try again shortly.")
                return False
        self.link = None
        self.state.invalidate()
        self.pending_mouse = None
        self.frame_times.clear()
        while True:
            try:
                self.events.get_nowait()
            except queue.Empty:
                break
        self.status.set("Disconnected")
        return True

    def start(self, link, demo=False):
        self.state = DisplayState()
        self.is_demo = demo
        self.started = self.last_rate_time = time.monotonic()
        self.last_bytes = 0
        self.rate = 0
        self.link = link
        link.start()

    def connect(self):
        if not self.port.get():
            messagebox.showinfo("Select a port", "Select the Pico's COM port first.")
            return
        if self.disconnect():
            self.status.set("Opening selected port...")
            self.start(Link(self.port.get(), self.events))

    def demo(self):
        if self.disconnect():
            self.status.set("DEMO PLAYBACK - recorded native C renderer; no USB or live input")
            path = Path(__file__).resolve().parents[1] / "assets/demo.smusb"
            self.start(Demo(path, self.events), True)

    def resync(self):
        if self.link and not self.is_demo:
            self.state.invalidate()
            self.link.send(RESYNC)
            self.status.set("Requested full image")

    def motion(self, event):
        self.mouse = (max(0, min(959, event.x)), max(0, min(539, event.y)))
        self.pending_mouse = self.mouse

    def mouse_tick(self):
        if self.pending_mouse is not None:
            self.input_event(2, 0, 0)
            self.pending_mouse = None
        self.root.after(33, self.mouse_tick)

    def button(self, event, down):
        self.canvas.focus_set()
        self.motion(event)
        self.input_event(3, down, event.num)

    def key(self, event, down):
        special = {"Left": 0x100, "Right": 0x101, "Up": 0x102, "Down": 0x103,
                   "Return": 13, "Escape": 27, "BackSpace": 8, "Tab": 9}
        code = special.get(event.keysym, ord(event.char) if len(event.char) == 1 else 0)
        if code and code <= 0xffff:
            self.input_event(1, down, code)

    def input_event(self, kind, down, code):
        if not self.link or self.is_demo:
            return
        self.input_counter = (self.input_counter + 1) & 0xffffffff
        self.link.send(INPUT, struct.pack("<BBHhhI", kind, down, code,
                                         *self.mouse, self.input_counter))

    def poll(self):
        deadline = time.monotonic() + 0.008
        while time.monotonic() < deadline:
            try:
                kind, value = self.events.get_nowait()
            except queue.Empty:
                break
            if kind == "packet":
                try:
                    presented = self.state.apply(value)
                except ProtocolError as error:
                    self.state.invalidate()
                    if self.link:
                        self.link.send(RESYNC)
                    self.status.set("Protocol error: " + str(error))
                    continue
                if presented:
                    self.photo = ImageTk.PhotoImage(self.state.front)
                    self.canvas.itemconfigure(self.image_id, image=self.photo)
                    if self.link:
                        self.link.send(ACK, struct.pack("<I", value.sequence))
                    now = time.monotonic()
                    self.frame_times = [t for t in self.frame_times if now - t < 2]
                    self.frame_times.append(now)
                    fps = ((len(self.frame_times) - 1) / (now - self.frame_times[0])
                           if len(self.frame_times) > 1 else 0)
                    received = self.link.received if self.link else 0
                    if now - self.last_rate_time >= 1:
                        self.rate = (received - self.last_bytes) / (now - self.last_rate_time) / 1024
                        self.last_bytes, self.last_rate_time = received, now
                    self.stats.set(f"960 x 540 | frame {self.state.frame} | "
                                   f"{self.state.last_tiles} tiles | {fps:.1f} presented fps | "
                                   f"{self.rate:.1f} KiB/s received")
                    if not self.is_demo:
                        self.status.set("Linux desktop - click icons, drag windows, press H or P; Space calculates Pi")
            elif kind == "fault":
                self.state.invalidate()
                self.status.set(value)
            elif kind in ("status", "error"):
                self.status.set(value)
            elif kind == "closed":
                self.status.set("USB connection closed")
        self.root.after(8, self.poll)

    def close(self):
        if self.link:
            self.link.stop.set()
        self.root.destroy()

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", help="explicit COM port or /dev/ttyACM device")
    parser.add_argument("--demo", action="store_true", help="play native-renderer recording without hardware")
    args = parser.parse_args()
    root = tk.Tk()
    Viewer(root, args.port, args.demo)
    root.mainloop()

if __name__ == "__main__":
    main()
