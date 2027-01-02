# SPDX-License-Identifier: GPL-3.0-only

"""Physical RAM and frame control for an XRoar patched by patch_xroar.py."""

import argparse
import json
import os
from pathlib import Path
import socket
import subprocess
import tempfile
import time

from mamesim import MameEngine, _parse_map

from xroar_probe import FRAME_CONTROL, PHYSICAL_RAM, read_memory, request, write_memory


class XRoarMachine:
    """Paused CoCo 3 machine using the walkthrough's physical RAM interface."""

    def __init__(self, port=65520, ram_size=512 * 1024, timeout=10):
        self._socket = socket.create_connection(("127.0.0.1", port), timeout=timeout)
        self._socket.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        self._ram_size = ram_size
        self.ram = PhysicalRAM(self)
        self.frame = 0
        self._buttons = 0
        self.on_button = None

    @property
    def buttons(self):
        return self._buttons

    @buttons.setter
    def buttons(self, value):
        if value != self._buttons and self.on_button is not None:
            self.on_button(value)
        self._buttons = value

    def __enter__(self):
        return self

    def __exit__(self, *_exc):
        self.close()

    def close(self):
        self._socket.close()

    def read_cpu(self, address, size=1):
        return read_memory(self._socket, address, size)

    def wait_for_loader(self, handoff, state_address, timeout_frames=3600):
        """Catch the handoff before the engine can reuse loader memory."""
        bp = f"0,{handoff:x},1"
        if request(self._socket, "Z" + bp) != "OK":
            raise RuntimeError("XRoar rejected the loader handoff breakpoint")
        try:
            for elapsed in range(0, timeout_frames, 30):
                self.run(min(30, timeout_frames - elapsed))
                state = self.read_cpu(state_address)[0]
                if state == 2:
                    return
                if 3 <= state < 10:
                    raise RuntimeError(f"CoCoSPUTM loader stopped with state {state}")
        finally:
            request(self._socket, "z" + bp)
        raise RuntimeError(f"CoCoSPUTM loader did not reach its handoff within {timeout_frames} frames")

    def read_phys(self, address, size):
        if not 0 <= address <= address + size <= self._ram_size:
            raise ValueError("Physical RAM read out of range")
        return b"".join(
            read_memory(self._socket, PHYSICAL_RAM + address + offset,
                        min(size - offset, 256), limit=FRAME_CONTROL - 1)
            for offset in range(0, size, 256)
        )

    def write_phys(self, address, data):
        if not 0 <= address <= address + len(data) <= self._ram_size:
            raise ValueError("Physical RAM write out of range")
        for offset in range(0, len(data), 128):
            write_memory(self._socket, PHYSICAL_RAM + address + offset,
                         data[offset:offset + 128], limit=FRAME_CONTROL - 1)

    def file_command(self, command, path):
        filename = os.fsencode(Path(path).resolve())
        if any(byte in filename for byte in b"$#}*") or len(filename) > 900:
            raise ValueError("Unsupported XRoar debugger path")
        payload = f"qCoCo{command}:".encode() + filename
        reply = request(self._socket, payload.decode("ascii"))
        if reply != "OK":
            raise RuntimeError(f"XRoar {command} failed: {reply!r}")

    def set_key(self, code):
        reply = request(self._socket, f"qCoCoKey:{code:x}")
        if reply != "OK":
            raise RuntimeError(f"XRoar key injection failed: {reply!r}")

    def run(self, frames):
        if frames < 0:
            raise ValueError("Frame count must be nonnegative")
        while frames:
            count = min(frames, 255)
            write_memory(self._socket, FRAME_CONTROL, bytes([count]), limit=FRAME_CONTROL)
            stop = request(self._socket, "c")
            if stop != "S05":
                raise RuntimeError(f"XRoar stopped while running frames: {stop}")
            self.frame += count
            frames -= count


class PhysicalRAM:
    def __init__(self, machine):
        self._machine = machine

    def __getitem__(self, key):
        if isinstance(key, slice):
            start, stop = self._slice(key)
            return self._machine.read_phys(start, stop - start)
        return self._machine.read_phys(key, 1)[0]

    def __setitem__(self, key, value):
        if isinstance(key, slice):
            start, stop = self._slice(key)
            data = bytes(value)
            if len(data) != stop - start:
                raise ValueError("Physical RAM slice writes must preserve length")
            self._machine.write_phys(start, data)
        else:
            self._machine.write_phys(key, bytes([value]))

    @staticmethod
    def _slice(key):
        start = 0 if key.start is None else key.start
        if key.stop is None or key.step not in (None, 1) or key.stop < start:
            raise ValueError("Physical RAM slices require an explicit stop and unit step")
        return start, key.stop


class XRoarEngine:
    """Monkey Island walkthrough engine using the patched XRoar debugger."""

    at = MameEngine.at
    byte = MameEngine.byte
    put = MameEngine.put
    variable = MameEngine.variable
    cursor = MameEngine.cursor
    keep = MameEngine.keep
    sheet = MameEngine.sheet

    def __init__(self, disks, cpu="coco3", midi=False, fm=0):
        if midi or fm:
            raise ValueError("The XRoar walkthrough does not configure sound expansions")
        self.disks = disks
        self.current_disk = 1
        self.pictures = []
        build = Path(os.environ["SPUTM_BUILD"]) / "m5"
        engine = build / "eng-monkey"
        self.sym = _parse_map(engine / "engine.map")
        self.bank_blocks = {
            int(Path(image["file"]).name[4]): image["block"]
            for image in json.loads((engine / "img/images.json").read_text())["images"]
            if Path(image["file"]).name.startswith("bank")
        }
        loader = _parse_map(build / "SPUTM.map")
        self._temp = tempfile.TemporaryDirectory(prefix="xroarsim-")
        self._proc = None
        self.m = None
        self._buttons = 0
        port = int(os.environ.get("XROAR_GDB_PORT", "65520"))
        command = [
            os.environ.get("XROAR", "xroar"), "-default-machine", cpu,
            "-ui", "null", "-ao", "null", "-no-ratelimit", "-no-disk-write-back",
            "-gdb", "-gdb-ip", "127.0.0.1", "-gdb-port", str(port),
            "-load-fd0", str(Path(disks[0]).resolve()), "-type", 'LOADM"MONKEY":EXEC\r',
        ]
        if os.environ.get("XROAR_ROMPATH"):
            command.extend(("-rompath", os.environ["XROAR_ROMPATH"]))
        try:
            self._proc = subprocess.Popen(command, stdout=subprocess.DEVNULL,
                                          stderr=subprocess.DEVNULL,
                                          env={**os.environ, "SPUTM_XROAR_NO_OPL_MIRROR": "1"})
            for _ in range(100):
                if self._proc.poll() is not None:
                    raise RuntimeError(f"XRoar exited during startup: {self._proc.returncode}")
                try:
                    self.m = XRoarMachine(port)
                    break
                except ConnectionRefusedError:
                    time.sleep(0.05)
            if self.m is None:
                raise RuntimeError("XRoar debugger did not listen")
            self.m.on_button = self.button
            self.m.wait_for_loader(loader["_loader_go"], loader["_loader_state"])
            self.m.frame = 0
            self.m.run(25)
        except BaseException:
            self.close()
            raise

    def key(self, code):
        key = code if isinstance(code, int) else ord(code)
        self.m.set_key(key)
        try:
            self.run(2)
        finally:
            self.m.set_key(0)
        self.run(1)

    def button(self, value):
        if value and not self._buttons:
            self.put("_input_click", 1)
        self._buttons = value

    def run(self, frames):
        while frames:
            count = min(30, frames)
            self.m.run(count)
            frames -= count
            error = self.byte("_engine_error")
            if error:
                raise RuntimeError(f"engine error {error} at frame {self.m.frame}")
            wanted = self.byte("_gamedisk_wanted")
            if 0 < wanted <= len(self.disks) and wanted != self.current_disk:
                self.m.file_command("Disk", self.disks[wanted - 1])
                self.current_disk = wanted
                self.key(13)

    def picture(self):
        from PIL import Image
        path = Path(self._temp.name) / "frame.ppm"
        self.m.file_command("Shot", path)
        with Image.open(path) as image:
            return image.convert("RGB").resize((320, 200), Image.Resampling.NEAREST)

    def save_snapshot(self, path):
        self.m.file_command("Save", path)

    def close(self):
        if self.m is not None:
            self.m.close()
        if self._proc is not None and self._proc.poll() is None:
            self._proc.terminate()
            try:
                self._proc.wait(timeout=3)
            except subprocess.TimeoutExpired:
                self._proc.kill()
                self._proc.wait()
        self._temp.cleanup()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("loader_map", help="SPUTM.map matching the mounted boot disk")
    parser.add_argument("--port", type=int, default=65520)
    parser.add_argument("--timeout-frames", type=int, default=3600)
    args = parser.parse_args()
    symbols = _parse_map(args.loader_map)
    address = symbols["_loader_state"]
    with XRoarMachine(port=args.port) as machine:
        try:
            machine.wait_for_loader(symbols["_loader_go"], address, args.timeout_frames)
        except RuntimeError as error:
            parser.exit(1, f"{error}; loader status 0x{machine.read_cpu(address)[0]:02x}\n")
        print("CoCoSPUTM loader reached its engine handoff")


if __name__ == "__main__":
    main()

