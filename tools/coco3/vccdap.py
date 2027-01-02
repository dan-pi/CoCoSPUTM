# SPDX-License-Identifier: GPL-3.0-only

"""Small Debug Adapter Protocol client for VCC's Debug Server."""

import base64
import json
import socket


class VCCDAP:
    """Synchronous DAP client for an already-running VCC instance."""

    def __init__(self, host="127.0.0.1", port=4711, timeout=5):
        self.socket = socket.create_connection((host, port), timeout=timeout)
        self.socket.settimeout(timeout)
        self.sequence = 0
        self.buffer = bytearray()
        self.events = []

    def close(self):
        self.socket.close()

    def __enter__(self):
        return self

    def __exit__(self, *_exc):
        self.close()

    def _read_message(self):
        while b"\r\n\r\n" not in self.buffer:
            chunk = self.socket.recv(4096)
            if not chunk:
                raise ConnectionError("VCC closed its debug connection")
            self.buffer.extend(chunk)
        split = self.buffer.index(b"\r\n\r\n") + 4
        headers = self.buffer[:split].decode("ascii")
        length = next((int(line.split(":", 1)[1]) for line in headers.split("\r\n")
                       if line.lower().startswith("content-length:")), None)
        if length is None:
            raise ValueError("VCC sent a DAP message without Content-Length")
        while len(self.buffer) < split + length:
            chunk = self.socket.recv(4096)
            if not chunk:
                raise ConnectionError("VCC closed a partial debug message")
            self.buffer.extend(chunk)
        payload = bytes(self.buffer[split:split + length])
        del self.buffer[:split + length]
        return json.loads(payload)

    def request(self, command, arguments=None):
        self.sequence += 1
        seq = self.sequence
        payload = json.dumps({"seq": seq, "type": "request", "command": command,
                              "arguments": arguments or {}}, separators=(",", ":")).encode()
        self.socket.sendall(f"Content-Length: {len(payload)}\r\n\r\n".encode() + payload)
        while True:
            message = self._read_message()
            if message.get("type") == "event":
                self.events.append(message)
                continue
            if message.get("type") != "response" or message.get("request_seq") != seq:
                continue
            if not message.get("success", False):
                raise RuntimeError(f"VCC DAP {command} failed: {message.get('message', message)}")
            return message.get("body", {})

    def initialize(self):
        capabilities = self.request("initialize", {
            "clientID": "cocosp-automation",
            "clientName": "CoCoSPUTM test harness",
            "adapterID": "vcc",
            "pathFormat": "path",
            "linesStartAt1": True,
            "columnsStartAt1": True,
            "supportsVariableType": True,
            "supportsVariablePaging": True,
            "supportsRunInTerminalRequest": False,
        })
        self.request("attach")
        self.request("configurationDone")
        return capabilities

    def threads(self):
        return self.request("threads").get("threads", [])

    def pause(self, thread_id):
        return self.request("pause", {"threadId": thread_id})

    def resume(self, thread_id):
        return self.request("continue", {"threadId": thread_id})

    def read_memory(self, address, count):
        body = self.request("readMemory", {"memoryReference": f"0x{address:04X}",
                                            "count": count})
        return base64.b64decode(body.get("data", ""))

    def write_memory(self, address, data):
        body = self.request("writeMemory", {"memoryReference": f"0x{address:04X}",
                                             "data": base64.b64encode(data).decode("ascii")})
        return body.get("bytesWritten", len(data))

    def evaluate(self, expression, frame_id=None):
        args = {"expression": expression, "context": "repl"}
        if frame_id is not None:
            args["frameId"] = frame_id
        return self.request("evaluate", args)
