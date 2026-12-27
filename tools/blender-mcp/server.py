"""BlupBlup Blender 5.3.1 MCP Server (stdio JSON-RPC 2.0).

Works out-of-the-box with zero third-party pip dependencies.
Routes commands to the live Blender GUI addon (127.0.0.1:9876) when available,
or executes directly in headless Blender 5.3.1 (`BLENDER_BIN`).
"""

from __future__ import annotations

import json
import os
import socket
import subprocess
import sys
import tempfile
from pathlib import Path
from typing import Any

DEFAULT_BLENDER_BIN = r"C:\Users\bilgi\Desktop\blender-5.3.1-windows-x64\blender.exe"
BLENDER_BIN = os.environ.get("BLENDER_BIN", DEFAULT_BLENDER_BIN)
LIVE_HOST = os.environ.get("BLENDER_MCP_HOST", "127.0.0.1")
LIVE_PORT = int(os.environ.get("BLENDER_MCP_PORT", "9876"))


def send_live(payload: dict[str, Any], timeout: float = 15.0) -> dict[str, Any] | None:
    try:
        with socket.create_connection((LIVE_HOST, LIVE_PORT), timeout=1.5) as sock:
            sock.settimeout(timeout)
            sock.sendall((json.dumps(payload) + "\n").encode("utf-8"))
            chunks: list[bytes] = []
            while True:
                data = sock.recv(65536)
                if not data:
                    break
                chunks.append(data)
                if b"\n" in data:
                    break
            raw = b"".join(chunks).decode("utf-8", errors="replace").strip()
            return json.loads(raw) if raw else None
    except OSError:
        return None


def run_headless(code: str, blend_file: str | None = None, timeout: float = 180.0) -> dict[str, Any]:
    if not Path(BLENDER_BIN).exists():
        return {"ok": False, "error": f"Blender binary not found: {BLENDER_BIN}"}

    wrapped = (
        "import json, sys, traceback\n"
        "try:\n"
        "    import bpy\n"
        + "\n".join(f"    {line}" for line in code.splitlines())
        + "\nexcept Exception as exc:\n"
        "    print('BLENDER_MCP_ERROR:' + traceback.format_exc(), file=sys.stderr)\n"
        "    sys.exit(2)\n"
    )
    with tempfile.NamedTemporaryFile("w", suffix=".py", delete=False, encoding="utf-8") as tf:
        tf.write(wrapped)
        script_path = tf.name

    try:
        cmd = [BLENDER_BIN, "--background", "--factory-startup"]
        if blend_file:
            cmd.append(blend_file)
        cmd.extend(["--python-exit-code", "2", "--python", script_path])
        proc = subprocess.run(cmd, capture_output=True, text=True, timeout=timeout, encoding="utf-8", errors="replace")
        return {
            "ok": proc.returncode == 0,
            "returncode": proc.returncode,
            "stdout": proc.stdout[-12000:],
            "stderr": proc.stderr[-8000:],
        }
    finally:
        try:
            os.unlink(script_path)
        except OSError:
            pass


def tool_get_blender_info(_: dict[str, Any]) -> dict[str, Any]:
    exists = Path(BLENDER_BIN).exists()
    ver = None
    if exists:
        try:
            out = subprocess.check_output([BLENDER_BIN, "--version"], text=True, timeout=10)
            ver = out.splitlines()[0].strip() if out else None
        except Exception as exc:
            ver = str(exc)
    live = send_live({"action": "ping"})
    return {
        "blender_bin": BLENDER_BIN,
        "exists": exists,
        "version": ver,
        "live_addon_connected": bool(live and live.get("ok")),
        "live_endpoint": f"{LIVE_HOST}:{LIVE_PORT}",
    }


def tool_execute_blender_python(args: dict[str, Any]) -> dict[str, Any]:
    code = str(args.get("code", ""))
    blend_file = args.get("blend_file")
    prefer_live = bool(args.get("prefer_live", False))
    if prefer_live and not blend_file:
        live = send_live({"action": "exec", "code": code}, timeout=60.0)
        if live is not None:
            return live
    return run_headless(code, blend_file=blend_file)


def tool_inspect_scene(args: dict[str, Any]) -> dict[str, Any]:
    input_path = str(args.get("path", ""))
    if not input_path or not Path(input_path).exists():
        return {"ok": False, "error": f"File not found: {input_path}"}
    ext = Path(input_path).suffix.lower()
    if ext in (".glb", ".gltf"):
        code = (
            f"bpy.ops.wm.read_factory_settings(use_empty=True)\n"
            f"bpy.ops.import_scene.gltf(filepath={input_path!r})\n"
        )
        blend_file = None
    else:
        code = ""
        blend_file = input_path

    code += (
        "summary = {'objects': [], 'actions': [], 'materials': [m.name for m in bpy.data.materials]}\n"
        "for obj in bpy.data.objects:\n"
        "    info = {'name': obj.name, 'type': obj.type, 'location': list(obj.location)}\n"
        "    if obj.type == 'MESH' and obj.data:\n"
        "        info['vertices'] = len(obj.data.vertices)\n"
        "        info['polygons'] = len(obj.data.polygons)\n"
        "    elif obj.type == 'ARMATURE' and obj.data:\n"
        "        info['bones'] = [b.name for b in obj.data.bones]\n"
        "    summary['objects'].append(info)\n"
        "for act in bpy.data.actions:\n"
        "    summary['actions'].append({'name': act.name, 'frame_range': [float(act.frame_range[0]), float(act.frame_range[1])]})\n"
        "print('SCENE_JSON:' + json.dumps(summary))\n"
    )
    res = run_headless(code, blend_file=blend_file)
    if res.get("ok"):
        for line in res["stdout"].splitlines():
            if line.startswith("SCENE_JSON:"):
                res["scene"] = json.loads(line[len("SCENE_JSON:"):])
                break
    return res


def tool_render_thumbnail(args: dict[str, Any]) -> dict[str, Any]:
    input_path = str(args.get("input_path", ""))
    output_path = str(args.get("output_path", ""))
    width = int(args.get("width", 1024))
    height = int(args.get("height", 640))
    if not input_path or not Path(input_path).exists():
        return {"ok": False, "error": f"Input file not found: {input_path}"}
    if not output_path:
        return {"ok": False, "error": "output_path is required"}

    ext = Path(input_path).suffix.lower()
    pre = (
        f"bpy.ops.wm.read_factory_settings(use_empty=True)\n"
        f"bpy.ops.import_scene.gltf(filepath={input_path!r})\n"
        if ext in (".glb", ".gltf")
        else ""
    )
    code = pre + f"""
import math
from mathutils import Vector

scene = bpy.context.scene
scene.render.engine = 'BLENDER_EEVEE_NEXT' if 'BLENDER_EEVEE_NEXT' in [e.identifier for e in scene.render.bl_rna.properties['engine'].enum_items] else 'BLENDER_EEVEE'
scene.render.resolution_x = {width}
scene.render.resolution_y = {height}
scene.render.resolution_percentage = 100
scene.render.film_transparent = True
scene.render.image_settings.file_format = 'PNG'
scene.render.image_settings.color_mode = 'RGBA'
scene.view_settings.view_transform = 'AgX'

meshes = [o for o in bpy.data.objects if o.type == 'MESH' and o.visible_get()]
if meshes:
    mins = Vector((1e9, 1e9, 1e9))
    maxs = Vector((-1e9, -1e9, -1e9))
    for obj in meshes:
        for c in obj.bound_box:
            wc = obj.matrix_world @ Vector(c)
            mins.x = min(mins.x, wc.x); mins.y = min(mins.y, wc.y); mins.z = min(mins.z, wc.z)
            maxs.x = max(maxs.x, wc.x); maxs.y = max(maxs.y, wc.y); maxs.z = max(maxs.z, wc.z)
    center = (mins + maxs) * 0.5
    span = max((maxs - mins).length, 0.25)
else:
    center = Vector((0.0, 0.0, 0.0))
    span = 1.0

cam_data = bpy.data.cameras.new('MCPCam')
cam_data.lens = 50.0
cam_obj = bpy.data.objects.new('MCPCam', cam_data)
bpy.context.collection.objects.link(cam_obj)
cam_obj.location = center + Vector((span * 0.45, -span * 1.35, span * 0.25))
direction = center - cam_obj.location
cam_obj.rotation_euler = direction.to_track_quat('-Z', 'Y').to_euler()
scene.camera = cam_obj

for name, energy, loc, col in [
    ('KeyLight', 80.0 * span * span, center + Vector((span * 1.2, -span * 1.1, span * 1.3)), (1.0, 0.96, 0.92)),
    ('RimLight', 60.0 * span * span, center + Vector((-span * 1.3, span * 1.1, span * 0.9)), (0.55, 0.80, 1.0)),
    ('FillLight', 35.0 * span * span, center + Vector((0.0, -span * 1.6, -span * 0.4)), (0.85, 0.92, 1.0)),
]:
    ld = bpy.data.lights.new(name, type='AREA')
    ld.energy = energy
    ld.size = span * 1.4
    ld.color = col
    lo = bpy.data.objects.new(name, ld)
    lo.location = loc
    lo.rotation_euler = (center - loc).to_track_quat('-Z', 'Y').to_euler()
    bpy.context.collection.objects.link(lo)

scene.render.filepath = {output_path!r}
bpy.ops.render.render(write_still=True)
print('RENDERED:' + {output_path!r})
"""
    return run_headless(code, blend_file=None if ext in (".glb", ".gltf") else input_path)


def tool_export_glb(args: dict[str, Any]) -> dict[str, Any]:
    blend_file = str(args.get("blend_file", ""))
    output_path = str(args.get("output_path", ""))
    if not blend_file or not Path(blend_file).exists():
        return {"ok": False, "error": f"Blend file not found: {blend_file}"}
    code = f"""
bpy.ops.export_scene.gltf(
    filepath={output_path!r},
    export_format='GLB',
    export_apply=False,
    export_animations=True,
    export_normals=True,
    export_tangents=True,
    export_texcoords=True,
    export_materials='EXPORT'
)
print('EXPORTED:' + {output_path!r})
"""
    return run_headless(code, blend_file=blend_file)


TOOLS = [
    {
        "name": "get_blender_info",
        "description": "Verify Blender 5.3.1 binary availability and live GUI addon status.",
        "inputSchema": {"type": "object", "properties": {}, "required": []},
    },
    {
        "name": "execute_blender_python",
        "description": "Run Python code using bpy inside Blender 5.3.1 (live GUI addon or headless).",
        "inputSchema": {
            "type": "object",
            "properties": {
                "code": {"type": "string", "description": "Python code importing/using bpy."},
                "blend_file": {"type": "string", "description": "Optional .blend file path."},
                "prefer_live": {"type": "boolean", "description": "Try live GUI addon first if connected."},
            },
            "required": ["code"],
        },
    },
    {
        "name": "inspect_scene",
        "description": "Inspect objects, armatures, bone hierarchy, animations, and materials in a .glb or .blend file.",
        "inputSchema": {
            "type": "object",
            "properties": {"path": {"type": "string", "description": "Path to .glb, .gltf, or .blend"}},
            "required": ["path"],
        },
    },
    {
        "name": "render_thumbnail",
        "description": "Render a transparent studio PNG thumbnail of a .glb or .blend asset using Blender EEVEE.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "input_path": {"type": "string"},
                "output_path": {"type": "string"},
                "width": {"type": "integer"},
                "height": {"type": "integer"},
            },
            "required": ["input_path", "output_path"],
        },
    },
    {
        "name": "export_glb",
        "description": "Export a .blend scene with animations and PBR materials to a .glb file.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "blend_file": {"type": "string"},
                "output_path": {"type": "string"},
            },
            "required": ["blend_file", "output_path"],
        },
    },
]

HANDLERS = {
    "get_blender_info": tool_get_blender_info,
    "execute_blender_python": tool_execute_blender_python,
    "inspect_scene": tool_inspect_scene,
    "render_thumbnail": tool_render_thumbnail,
    "export_glb": tool_export_glb,
}


def write_msg(obj: dict[str, Any]) -> None:
    sys.stdout.write(json.dumps(obj, ensure_ascii=False) + "\n")
    sys.stdout.flush()


def main() -> None:
    for raw_line in sys.stdin:
        line = raw_line.strip()
        if not line:
            continue
        try:
            req = json.loads(line)
        except json.JSONDecodeError:
            continue
        req_id = req.get("id")
        method = req.get("method", "")
        params = req.get("params") or {}

        if method == "notifications/initialized":
            continue
        if method == "initialize":
            write_msg({
                "jsonrpc": "2.0",
                "id": req_id,
                "result": {
                    "protocolVersion": params.get("protocolVersion", "2024-11-05"),
                    "capabilities": {"tools": {}},
                    "serverInfo": {"name": "blup-blender-mcp", "version": "1.0.0"},
                },
            })
        elif method == "tools/list":
            write_msg({"jsonrpc": "2.0", "id": req_id, "result": {"tools": TOOLS}})
        elif method == "tools/call":
            name = params.get("name", "")
            args = params.get("arguments") or {}
            handler = HANDLERS.get(name)
            if not handler:
                write_msg({
                    "jsonrpc": "2.0",
                    "id": req_id,
                    "error": {"code": -32601, "message": f"Unknown tool: {name}"},
                })
                continue
            try:
                res = handler(args)
                write_msg({
                    "jsonrpc": "2.0",
                    "id": req_id,
                    "result": {
                        "content": [{"type": "text", "text": json.dumps(res, ensure_ascii=False, indent=2)}],
                        "isError": not res.get("ok", True),
                    },
                })
            except Exception as exc:
                write_msg({
                    "jsonrpc": "2.0",
                    "id": req_id,
                    "result": {
                        "content": [{"type": "text", "text": str(exc)}],
                        "isError": True,
                    },
                })
        elif req_id is not None:
            write_msg({"jsonrpc": "2.0", "id": req_id, "result": {}})


if __name__ == "__main__":
    main()
