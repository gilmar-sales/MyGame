#!/usr/bin/env python3
"""MCP stdio bridge for a running Frigga Editor."""

from __future__ import annotations

import argparse
import base64
import json
from pathlib import Path
import socket
import struct
import tempfile
import time
from typing import Any
import zlib

from transports import StdioMcpTransport


ENDPOINT = Path(tempfile.gettempdir()) / "frigga-editor-mcp.endpoint"

TOOLS = [
    {
        "name": "project.inspect",
        "description": "Inspect the open Frigga project and Editor status.",
        "inputSchema": {"type": "object", "properties": {}},
    },
    {
        "name": "scene.inspect",
        "description": "Return the active scene path and serialized scene snapshot.",
        "inputSchema": {"type": "object", "properties": {}},
    },
    {
        "name": "input.inspect",
        "description": "Return the open project's input.json path and live input map.",
        "inputSchema": {"type": "object", "properties": {}},
    },
    {
        "name": "input.replace",
        "description": "Replace the project input map (input.json) and apply it; supports dry_run.",
        "inputSchema": {
            "type": "object",
            "required": ["map"],
            "properties": {
                "map": {"type": "object"},
                "dry_run": {"type": "boolean"},
            },
        },
    },
    {
        "name": "scene.open",
        "description": "Open a scene inside the current project.",
        "inputSchema": {"type": "object", "required": ["path"],
                        "properties": {"path": {"type": "string"}}},
    },
    {
        "name": "scene.create",
        "description": "Create and open a 3D scene in the current project.",
        "inputSchema": {"type": "object", "required": ["name"],
                        "properties": {"name": {"type": "string"}}},
    },
    {
        "name": "scene.save",
        "description": "Save the active scene.",
        "inputSchema": {"type": "object", "properties": {}},
    },
    {
        "name": "scene.replace_snapshot",
        "description": "Replace the active scene from a serialized snapshot; supports dry_run.",
        "inputSchema": {
            "type": "object",
            "required": ["snapshot"],
            "properties": {
                "snapshot": {"type": "object"},
                "dry_run": {"type": "boolean"},
            },
        },
    },
    {
        "name": "scene.update_component",
        "description": "Apply an edited serialized snapshot at the Editor main-thread boundary.",
        "inputSchema": {
            "type": "object",
            "required": ["snapshot"],
            "properties": {
                "snapshot": {"type": "object"},
                "entity": {"type": "integer"},
                "component": {"type": "string"},
                "dry_run": {"type": "boolean"},
            },
        },
    },
    {
        "name": "scene.delete_entity",
        "description": "Apply a serialized snapshot with an entity removed.",
        "inputSchema": {
            "type": "object",
            "required": ["snapshot"],
            "properties": {
                "snapshot": {"type": "object"},
                "entity": {"type": "integer"},
                "dry_run": {"type": "boolean"},
            },
        },
    },
    {
        "name": "assets.validate",
        "description": "Validate the current project's asset manifest.",
        "inputSchema": {"type": "object", "properties": {}},
    },
    {
        "name": "assets.list",
        "description": "List imported assets and their persistent IDs.",
        "inputSchema": {"type": "object", "properties": {}},
    },
    {
        "name": "assets.cook",
        "description": "Cook assets into a project-local destination; supports dry_run.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "destination": {"type": "string"},
                "dry_run": {"type": "boolean"},
            },
        },
    },
    {
        "name": "runtime.start",
        "description": "Start Editor Play mode. With profile, record a trace of the session "
                       "that ends on runtime.stop; read it with the profiler tools.",
        "inputSchema": {"type": "object", "properties": {"profile": {"type": "boolean"}}},
    },
    {
        "name": "runtime.stop",
        "description": "Stop Editor Play mode.",
        "inputSchema": {"type": "object", "properties": {}},
    },
    {
        "name": "runtime.status",
        "description": "Inspect Editor Play mode state.",
        "inputSchema": {"type": "object", "properties": {}},
    },
    {
        "name": "editor.invoke",
        "description": "Invoke an allowlisted Editor action.",
        "inputSchema": {
            "type": "object",
            "required": ["action"],
            "properties": {"action": {"type": "string"}},
        },
    },
    {
        "name": "modules.list",
        "description": "List gameplay modules registered in the open project.",
        "inputSchema": {"type": "object", "properties": {}},
    },
    {
        "name": "modules.create",
        "description": "Scaffold a new project module (Modules/<id>/ + frigga.project + CMake).",
        "inputSchema": {
            "type": "object",
            "required": ["name"],
            "properties": {
                "name": {"type": "string"},
                "dry_run": {"type": "boolean"},
            },
        },
    },
    {
        "name": "modules.build",
        "description": "Start an async cmake build of project modules (empty target = all).",
        "inputSchema": {
            "type": "object",
            "properties": {
                "target": {"type": "string"},
                "dry_run": {"type": "boolean"},
            },
        },
    },
    {
        "name": "modules.reload",
        "description": "Reload enabled module shared libraries into the Editor.",
        "inputSchema": {"type": "object", "properties": {}},
    },
    {
        "name": "modules.set_enabled",
        "description": "Enable or disable a project module entry and save frigga.project.",
        "inputSchema": {
            "type": "object",
            "required": ["id", "enabled"],
            "properties": {
                "id": {"type": "string"},
                "enabled": {"type": "boolean"},
                "dry_run": {"type": "boolean"},
            },
        },
    },
    {
        "name": "logs.recent",
        "description": "Read the Editor status and its latest log entries (oldest first); "
                       "filter by minimum level and text.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "lines": {"type": "integer", "minimum": 1, "maximum": 500, "default": 100},
                "level": {
                    "type": "string",
                    "enum": ["trace", "debug", "information", "warning", "error", "fatal"],
                    "default": "information",
                },
                "contains": {"type": "string"},
            },
        },
    },
    {
        "name": "render.stats",
        "description": "Virtual shadow map counters over the last frames, plus the latest GPU "
                       "stage times. Failed allocations mean shadow pages were missing.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "frames": {"type": "integer", "minimum": 1, "maximum": 1200, "default": 300},
                "samples": {"type": "boolean", "description": "Include one row per frame."},
            },
        },
    },
    {
        "name": "profiler.summary",
        "description": "Overview of a recorded CPU trace (runtime.start with profile, then "
                       "runtime.stop): frame time percentiles, slowest frames, thread load, "
                       "scopes with the most self time and the available traces. Times are ms; "
                       "scope times add up all threads. Start here.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "trace": {"type": "string", "description": "File name; default is the newest."},
                "top": {"type": "integer", "minimum": 1, "maximum": 100, "default": 20},
                "worst_frames": {"type": "integer", "minimum": 1, "maximum": 100,
                                 "default": 10},
            },
        },
    },
    {
        "name": "profiler.frame",
        "description": "One frame of a recorded trace: its scopes as a call tree per thread, the "
                       "most expensive ones and those slower than in the average frame. Pick it "
                       "by index, or by rank among the slowest (default: the slowest).",
        "inputSchema": {
            "type": "object",
            "properties": {
                "trace": {"type": "string", "description": "File name; default is the newest."},
                "frame": {"type": "integer", "minimum": 0, "description": "Frame index."},
                "rank": {"type": "integer", "minimum": 1, "default": 1,
                         "description": "1 is the slowest frame; ignored when frame is set."},
                "min_ms": {"type": "number", "minimum": 0, "default": 0.1,
                           "description": "Leave out shorter scopes of the tree."},
                "max_depth": {"type": "integer", "minimum": 1, "maximum": 32, "default": 8},
                "top": {"type": "integer", "minimum": 1, "maximum": 100, "default": 15},
            },
        },
    },
    {
        "name": "profiler.scope",
        "description": "Duration percentiles and slowest occurrences (frame, thread, parent) of "
                       "a system, query or other scope of a recorded trace. Matches the exact "
                       "name first, then any name containing it.",
        "inputSchema": {
            "type": "object",
            "required": ["name"],
            "properties": {
                "name": {"type": "string"},
                "trace": {"type": "string", "description": "File name; default is the newest."},
                "top": {"type": "integer", "minimum": 1, "maximum": 100, "default": 5},
            },
        },
    },
    {
        "name": "render.debug_view",
        "description": "Show a deferred debug view (Shadows, Normal, ...) in the viewport; None "
                       "restores the lit image. Omit view to only read it.",
        "inputSchema": {"type": "object", "properties": {"view": {"type": "string"}}},
    },
    {
        "name": "viewport.capture",
        "description": "Return an image of the active Editor or Gameplay viewport (without the "
                       "panels). Combine with render.debug_view to see one term, e.g. Shadows.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "max_width": {"type": "integer", "minimum": 64, "maximum": 4096,
                              "default": 1280},
            },
        },
    },
    {
        "name": "input.simulate",
        "description": "In Play mode, force input axes / hold actions for a number of frames, "
                       "e.g. turn the camera. Returns at once; axis values are what GetAxis "
                       "returns each frame.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "axes": {"type": "object", "additionalProperties": {"type": "number"}},
                "actions": {"type": "array", "items": {"type": "string"}},
                "frames": {"type": "integer", "minimum": 0, "maximum": 3600, "default": 60},
            },
        },
    },
]

WIRE_TOOL_NAMES = {
    "scene_update_component": "scene.update_component",
    "scene_delete_entity": "scene.delete_entity",
    "scene_replace_snapshot": "scene.replace_snapshot",
    "modules_set_enabled": "modules.set_enabled",
    "input_replace": "input.replace",
    "render_debug_view": "render.debug_view",
}


class EditorRpc:
    def __init__(self, endpoint: Path, timeout: float = 5.0) -> None:
        self.endpoint = endpoint
        self.timeout = timeout
        self.sock: socket.socket | None = None
        self.counter = 0

    def connect(self) -> None:
        deadline = time.monotonic() + self.timeout
        while time.monotonic() < deadline:
            try:
                config = json.loads(self.endpoint.read_text())
                self.sock = socket.create_connection(
                    (config["host"], int(config["port"])), timeout=self.timeout
                )
                self.sock.settimeout(self.timeout)
                self._send({"token": config["token"], "id": 0, "method": "handshake"})
                response = self._read()
                if not response.get("ok", False):
                    raise RuntimeError(response.get("message", "Editor authentication failed"))
                return
            except (FileNotFoundError, ConnectionError, TimeoutError, OSError, ValueError):
                self.close()
                time.sleep(0.1)
        raise RuntimeError(
            "Frigga Editor is not running or MCP endpoint unavailable: "
            f"{self.endpoint}"
        )

    def close(self) -> None:
        if self.sock is not None:
            try:
                self.sock.close()
            except OSError:
                pass
            self.sock = None

    def call(self, method: str, params: dict[str, Any]) -> dict[str, Any]:
        last_error: Exception | None = None
        # A timeout after sending a mutation leaves its outcome unknown. Retrying
        # with a new request id can execute it twice (for example scene.create).
        retry_safe = method.endswith(".inspect") or method.startswith("profiler.") or method in {
            "assets.list", "assets.validate", "modules.list", "logs.recent",
            "runtime.status", "render.stats", "viewport.capture",
        }
        for attempt in range(2 if retry_safe else 1):
            try:
                if self.sock is None:
                    self.connect()
                self.counter += 1
                self._send({"id": self.counter, "method": method, "params": params})
                return self._read()
            except (ConnectionError, OSError, TimeoutError) as error:
                last_error = error
                self.close()
                if attempt == 0:
                    continue
                break
            except ValueError:
                # The rest of a malformed response would be read as the next one.
                self.close()
                raise
        raise RuntimeError(
            "Frigga Editor is not running or MCP connection was lost: "
            f"{last_error}"
        ) from last_error

    def _send(self, message: dict[str, Any]) -> None:
        if self.sock is None:
            raise RuntimeError("Editor RPC is not connected")
        self.sock.sendall((json.dumps(message, separators=(",", ":")) + "\n").encode())

    def _read(self) -> dict[str, Any]:
        if self.sock is None:
            raise RuntimeError("Editor RPC is not connected")
        data = bytearray()
        while True:
            char = self.sock.recv(1)
            if not char:
                raise ConnectionError("Editor closed the MCP connection")
            if char == b"\n":
                return json.loads(data.decode())
            data.extend(char)
            if len(data) > 1024 * 1024:
                raise ValueError("Editor MCP response exceeds the payload limit")


def ppm_to_png(ppm: bytes) -> bytes:
    """Encode the Editor's binary PPM (P6, 8 bit, no comments) as PNG."""
    magic, size, depth, pixels = ppm.split(b"\n", 3)
    width, height = map(int, size.split())
    stride = width * 3
    if magic != b"P6" or depth != b"255" or len(pixels) != stride * height:
        raise ValueError("Editor returned an invalid capture")
    rows = b"".join(
        b"\0" + pixels[y * stride:(y + 1) * stride] for y in range(height)
    )

    def chunk(kind: bytes, data: bytes) -> bytes:
        return (struct.pack(">I", len(data)) + kind + data
                + struct.pack(">I", zlib.crc32(kind + data)))

    header = struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header)
            + chunk(b"IDAT", zlib.compress(rows, 6)) + chunk(b"IEND", b""))


def attach_capture(payload: dict[str, Any]) -> dict[str, Any]:
    """Replace the captured PPM by a PNG on disk; returns its MCP image block."""
    source = Path(payload["data"]["path"])
    png = ppm_to_png(source.read_bytes())
    target = source.with_suffix(".png")
    target.write_bytes(png)
    source.unlink()
    payload["data"]["path"] = str(target)
    return {"type": "image", "mimeType": "image/png",
            "data": base64.b64encode(png).decode()}


class McpServer:
    def __init__(self, rpc: EditorRpc) -> None:
        self.rpc = rpc

    def handle(self, request: dict[str, Any]) -> dict[str, Any] | None:
        method = request.get("method")
        request_id = request.get("id")
        if isinstance(method, str) and method.startswith("notifications/"):
            return None
        if method == "ping":
            return {"jsonrpc": "2.0", "id": request_id, "result": {}}
        if method == "initialize":
            return {
                "jsonrpc": "2.0",
                "id": request_id,
                "result": {
                    "protocolVersion": request.get("params", {}).get(
                        "protocolVersion", "2024-11-05"
                    ),
                    "capabilities": {"tools": {}},
                    "serverInfo": {"name": "frigga-editor", "version": "0.1.0"},
                },
            }
        if method == "tools/list":
            return {"jsonrpc": "2.0", "id": request_id, "result": {"tools": TOOLS}}
        if method == "tools/call":
            params = request.get("params", {})
            name = params.get("name")
            arguments = params.get("arguments", {})
            try:
                # Cursor normalizes dotted MCP tool names in some surfaces.
                # Keep the wire protocol stable for the Editor either way.
                if isinstance(name, str) and "." not in name:
                    wire_name = WIRE_TOOL_NAMES.get(name, name.replace("_", "."))
                else:
                    wire_name = name
                result = self.rpc.call(wire_name, arguments)
                payload = result.get("result", result)
                is_error = not payload.get("ok", False)
                images = []
                if wire_name == "viewport.capture" and not is_error:
                    images.append(attach_capture(payload))
                return {
                    "jsonrpc": "2.0",
                    "id": request_id,
                    "result": {
                        "isError": is_error,
                        "content": [{"type": "text", "text": json.dumps(payload)}, *images],
                    },
                }
            except (ConnectionError, OSError, RuntimeError, ValueError) as error:
                return {
                    "jsonrpc": "2.0",
                    "id": request_id,
                    "error": {"code": -32000, "message": str(error)},
                }
        return {
            "jsonrpc": "2.0",
            "id": request_id,
            "error": {"code": -32601, "message": f"Method not found: {method}"},
        }


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--endpoint", type=Path, default=ENDPOINT)
    parser.add_argument("--timeout", type=float, default=30.0)
    args = parser.parse_args()
    # Connect lazily on the first tools/call so Cursor can keep this process
    # alive across Editor restarts without reloading the MCP server.
    rpc = EditorRpc(args.endpoint, args.timeout)
    try:
        StdioMcpTransport().serve(McpServer(rpc).handle)
    finally:
        rpc.close()


if __name__ == "__main__":
    main()
