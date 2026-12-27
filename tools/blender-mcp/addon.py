"""Optional Blender 5.3.1 Live GUI Addon listening on 127.0.0.1:9876 for BlupBlup MCP."""

bl_info = {
    "name": "BlupBlup Blender MCP Bridge",
    "author": "BlupBlup",
    "version": (1, 0, 0),
    "blender": (5, 0, 0),
    "category": "Development",
}

import json
import queue
import socket
import threading
import traceback
import bpy

_HOST = "127.0.0.1"
_PORT = 9876
_QUEUE: queue.Queue = queue.Queue()
_SERVER: socket.socket | None = None


def _handle_client(conn: socket.socket) -> None:
    try:
        data = b""
        while True:
            chunk = conn.recv(65536)
            if not chunk:
                break
            data += chunk
            if b"\n" in data:
                break
        req = json.loads(data.decode("utf-8").strip())
        if req.get("action") == "ping":
            conn.sendall((json.dumps({"ok": True, "version": bpy.app.version_string}) + "\n").encode("utf-8"))
            return
        done = threading.Event()
        result_box: dict = {}
        _QUEUE.put((req, result_box, done))
        done.wait(timeout=55.0)
        conn.sendall((json.dumps(result_box or {"ok": False, "error": "timeout"}) + "\n").encode("utf-8"))
    except Exception as exc:
        try:
            conn.sendall((json.dumps({"ok": False, "error": str(exc)}) + "\n").encode("utf-8"))
        except OSError:
            pass
    finally:
        conn.close()


def _timer_pump() -> float:
    while not _QUEUE.empty():
        req, result_box, done = _QUEUE.get_nowait()
        try:
            if req.get("action") == "exec":
                ns = {"bpy": bpy}
                exec(req.get("code", ""), ns, ns)
                result_box.update({"ok": True})
            else:
                result_box.update({"ok": False, "error": "unknown action"})
        except Exception:
            result_box.update({"ok": False, "error": traceback.format_exc()})
        finally:
            done.set()
    return 0.05


def _accept_loop(sock: socket.socket) -> None:
    while True:
        try:
            conn, _ = sock.accept()
            threading.Thread(target=_handle_client, args=(conn,), daemon=True).start()
        except OSError:
            break


def register() -> None:
    global _SERVER
    _SERVER = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    _SERVER.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    _SERVER.bind((_HOST, _PORT))
    _SERVER.listen(4)
    threading.Thread(target=_accept_loop, args=(_SERVER,), daemon=True).start()
    bpy.app.timers.register(_timer_pump)


def unregister() -> None:
    global _SERVER
    if _SERVER:
        try:
            _SERVER.close()
        except OSError:
            pass
        _SERVER = None
    if bpy.app.timers.is_registered(_timer_pump):
        bpy.app.timers.unregister(_timer_pump)
