#!/usr/bin/env python3
"""RIGOL DHO804 screenshot-only utility.

The instrument is contacted only through its Web screenshot WebSocket:
    ws://192.168.66.72:9003

No SCPI socket is opened and no control/settings command is implemented.

Usage:
    python DHO804_Screenshot.py
    python DHO804_Screenshot.py --once
    python DHO804_Screenshot.py --once --output my_screen.jpg
    python DHO804_Screenshot.py --host 192.168.66.72
"""

from __future__ import annotations

import argparse
import base64
import hashlib
import http.server
import json
import os
from pathlib import Path
import secrets
import socket
import struct
import threading
import time
from datetime import datetime
from typing import Any
from urllib.parse import urlparse
import webbrowser


DEFAULT_HOST = "192.168.66.72"
DEFAULT_WS_PORT = 9003
DEFAULT_UI_PORT = 30720
APP_DIR = Path(__file__).resolve().parent
SCREENSHOT_DIR = APP_DIR / "screenshots"
LATEST_IMAGE = APP_DIR / "latest.jpg"
LATEST_JSON = APP_DIR / "latest.json"
MAX_FRAME_BYTES = 32 * 1024 * 1024


class ScreenshotError(RuntimeError):
    """A clear, user-facing screenshot acquisition error."""


class ScreenshotWebSocket:
    """Minimal RFC 6455 client for the instrument's screenshot endpoint."""

    def __init__(self, host: str, port: int, timeout: float = 10.0) -> None:
        self.host = host
        self.port = port
        self.timeout = timeout
        self.sock: socket.socket | None = None
        self.buffer = bytearray()

    def __enter__(self) -> "ScreenshotWebSocket":
        try:
            self.sock = socket.create_connection(
                (self.host, self.port), timeout=self.timeout
            )
            self.sock.settimeout(self.timeout)
            self._handshake()
            return self
        except (OSError, ScreenshotError) as exc:
            self.close()
            if isinstance(exc, ScreenshotError):
                raise
            raise ScreenshotError(
                f"无法连接示波器截图端口 {self.host}:{self.port}：{exc}"
            ) from exc

    def __exit__(self, *_: object) -> None:
        self.close()

    def close(self) -> None:
        if self.sock is not None:
            try:
                self.sock.close()
            except OSError:
                pass
            self.sock = None

    def _recv_socket(self, size: int = 65536) -> bytes:
        if self.sock is None:
            raise ScreenshotError("截图连接尚未建立")
        try:
            chunk = self.sock.recv(size)
        except socket.timeout as exc:
            raise ScreenshotError("等待示波器返回截图超时") from exc
        except OSError as exc:
            raise ScreenshotError(f"接收截图失败：{exc}") from exc
        if not chunk:
            raise ScreenshotError("示波器在返回截图前关闭了连接")
        return chunk

    def _read_exact(self, size: int) -> bytes:
        while len(self.buffer) < size:
            self.buffer.extend(self._recv_socket())
        result = bytes(self.buffer[:size])
        del self.buffer[:size]
        return result

    def _handshake(self) -> None:
        if self.sock is None:
            raise ScreenshotError("截图连接尚未建立")
        nonce = base64.b64encode(secrets.token_bytes(16)).decode("ascii")
        request = (
            "GET / HTTP/1.1\r\n"
            f"Host: {self.host}:{self.port}\r\n"
            "Upgrade: websocket\r\n"
            "Connection: Upgrade\r\n"
            f"Sec-WebSocket-Key: {nonce}\r\n"
            "Sec-WebSocket-Version: 13\r\n"
            f"Origin: http://{self.host}\r\n"
            "\r\n"
        ).encode("ascii")
        self.sock.sendall(request)

        response = bytearray()
        while b"\r\n\r\n" not in response:
            response.extend(self._recv_socket(4096))
            if len(response) > 65536:
                raise ScreenshotError("示波器返回了异常的 WebSocket 握手响应")

        header, leftover = response.split(b"\r\n\r\n", 1)
        self.buffer.extend(leftover)
        lines = header.decode("latin-1").split("\r\n")
        if not lines or " 101 " not in f" {lines[0]} ":
            raise ScreenshotError(
                "示波器没有接受截图连接：" + (lines[0] if lines else "空响应")
            )

        headers: dict[str, str] = {}
        for line in lines[1:]:
            if ":" in line:
                key, value = line.split(":", 1)
                headers[key.strip().lower()] = value.strip()
        expected = base64.b64encode(
            hashlib.sha1(
                (nonce + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11").encode("ascii")
            ).digest()
        ).decode("ascii")
        if headers.get("sec-websocket-accept") != expected:
            raise ScreenshotError("示波器截图连接的握手校验失败")

    def send_text(self, text: str) -> None:
        self._send_frame(0x1, text.encode("utf-8"))

    def _send_frame(self, opcode: int, payload: bytes) -> None:
        if self.sock is None:
            raise ScreenshotError("截图连接尚未建立")
        length = len(payload)
        header = bytearray([0x80 | opcode])
        if length < 126:
            header.append(0x80 | length)
        elif length <= 0xFFFF:
            header.append(0x80 | 126)
            header.extend(struct.pack("!H", length))
        else:
            header.append(0x80 | 127)
            header.extend(struct.pack("!Q", length))
        mask = secrets.token_bytes(4)
        masked = bytes(value ^ mask[index % 4] for index, value in enumerate(payload))
        self.sock.sendall(bytes(header) + mask + masked)

    def _receive_frame(self) -> tuple[bool, int, bytes]:
        first, second = self._read_exact(2)
        final = bool(first & 0x80)
        opcode = first & 0x0F
        masked = bool(second & 0x80)
        length = second & 0x7F
        if length == 126:
            length = struct.unpack("!H", self._read_exact(2))[0]
        elif length == 127:
            length = struct.unpack("!Q", self._read_exact(8))[0]
        if length > MAX_FRAME_BYTES:
            raise ScreenshotError("示波器返回的截图数据异常大")
        mask = self._read_exact(4) if masked else b""
        payload = self._read_exact(length)
        if masked:
            payload = bytes(
                value ^ mask[index % 4] for index, value in enumerate(payload)
            )
        return final, opcode, payload

    def receive_binary(self) -> bytes:
        chunks: list[bytes] = []
        receiving_binary = False
        while True:
            final, opcode, payload = self._receive_frame()
            if opcode == 0x8:
                raise ScreenshotError("示波器关闭了截图通道")
            if opcode == 0x9:
                self._send_frame(0xA, payload)
                continue
            if opcode == 0xA:
                continue
            if opcode == 0x2:
                chunks = [payload]
                receiving_binary = True
            elif opcode == 0x0 and receiving_binary:
                chunks.append(payload)
            else:
                continue
            if sum(map(len, chunks)) > MAX_FRAME_BYTES:
                raise ScreenshotError("示波器返回的截图数据异常大")
            if final:
                return b"".join(chunks)


def jpeg_dimensions(data: bytes) -> tuple[int | None, int | None]:
    """Return JPEG width and height without third-party libraries."""
    if len(data) < 4 or data[:2] != b"\xff\xd8":
        return None, None
    position = 2
    sof_markers = {
        0xC0,
        0xC1,
        0xC2,
        0xC3,
        0xC5,
        0xC6,
        0xC7,
        0xC9,
        0xCA,
        0xCB,
        0xCD,
        0xCE,
        0xCF,
    }
    while position + 3 < len(data):
        if data[position] != 0xFF:
            position += 1
            continue
        while position < len(data) and data[position] == 0xFF:
            position += 1
        if position >= len(data):
            break
        marker = data[position]
        position += 1
        if marker in (0xD8, 0xD9):
            continue
        if position + 2 > len(data):
            break
        segment_length = struct.unpack("!H", data[position : position + 2])[0]
        if segment_length < 2 or position + segment_length > len(data):
            break
        if marker in sof_markers and segment_length >= 7:
            height = struct.unpack("!H", data[position + 3 : position + 5])[0]
            width = struct.unpack("!H", data[position + 5 : position + 7])[0]
            return width, height
        position += segment_length
    return None, None


def _atomic_write(path: Path, data: bytes) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary = path.with_name(path.name + ".tmp")
    temporary.write_bytes(data)
    os.replace(temporary, path)


def _atomic_write_json(path: Path, value: dict[str, Any]) -> None:
    encoded = json.dumps(value, ensure_ascii=False, indent=2).encode("utf-8")
    _atomic_write(path, encoded)


def capture_screenshot(
    host: str = DEFAULT_HOST,
    port: int = DEFAULT_WS_PORT,
    output: Path | None = None,
    timeout: float = 10.0,
) -> dict[str, Any]:
    """Capture one JPEG using only the DHO804 screenshot WebSocket."""
    started = time.monotonic()
    with ScreenshotWebSocket(host, port, timeout) as websocket:
        websocket.send_text("take_screenshot")
        image = websocket.receive_binary()

    if len(image) < 4 or image[:2] != b"\xff\xd8":
        raise ScreenshotError("示波器返回的数据不是 JPEG 截图")

    now = datetime.now().astimezone()
    SCREENSHOT_DIR.mkdir(parents=True, exist_ok=True)
    if output is None:
        output = SCREENSHOT_DIR / f"DHO804_{now.strftime('%Y%m%d_%H%M%S_%f')[:-3]}.jpg"
    elif not output.is_absolute():
        output = (Path.cwd() / output).resolve()

    _atomic_write(output, image)
    _atomic_write(LATEST_IMAGE, image)
    width, height = jpeg_dimensions(image)
    metadata: dict[str, Any] = {
        "status": "ok",
        "timestamp": now.isoformat(timespec="milliseconds"),
        "instrument": "RIGOL DHO804",
        "host": host,
        "port": port,
        "command": "take_screenshot",
        "format": "JPEG",
        "width": width,
        "height": height,
        "bytes": len(image),
        "elapsed_ms": round((time.monotonic() - started) * 1000),
        "file": str(output),
        "latest_file": str(LATEST_IMAGE),
    }
    _atomic_write_json(LATEST_JSON, metadata)
    return metadata


PAGE_HTML = r"""<!doctype html>
<html lang="zh-CN">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>DHO804 屏幕截图</title>
<style>
:root { color-scheme: dark; --blue:#125bd7; --panel:#171b22; --line:#343b48; }
* { box-sizing:border-box; }
body { margin:0; background:#0d1015; color:#eef3fb; font:15px/1.5 "Segoe UI","Microsoft YaHei",sans-serif; }
header { padding:18px 24px; background:#102b5f; border-bottom:1px solid #326fc8; }
h1 { margin:0; font-size:22px; } header p { margin:3px 0 0; color:#c7d9f5; }
main { width:min(1100px,96vw); margin:24px auto; }
.toolbar { display:flex; align-items:center; gap:12px; flex-wrap:wrap; padding:15px; background:var(--panel); border:1px solid var(--line); border-radius:10px; }
button { border:0; border-radius:7px; padding:11px 24px; color:white; background:var(--blue); font-size:15px; font-weight:600; cursor:pointer; }
button:hover { filter:brightness(1.12); } button:disabled { opacity:.55; cursor:wait; }
.secondary { margin-left:auto; background:#3a424f; }
#status { color:#aeb9c9; } #status.ok { color:#6ee7a0; } #status.error { color:#ff8a8a; }
.screen { margin-top:16px; min-height:320px; display:grid; place-items:center; padding:12px; background:#050607; border:1px solid var(--line); border-radius:10px; overflow:auto; }
#image { display:none; max-width:100%; height:auto; box-shadow:0 5px 24px #000; }
#empty { color:#778396; }
.meta { margin-top:10px; color:#8895a8; text-align:right; font-size:13px; }
.note { margin-top:18px; color:#8995a5; }
</style>
</head>
<body>
<header><h1>RIGOL DHO804 屏幕截图</h1><p>只读取并保存示波器屏幕，不提供仪器控制功能</p></header>
<main>
  <div class="toolbar">
    <button id="capture" type="button">获取截图</button>
    <span id="status">准备就绪：192.168.66.72</span>
    <button id="shutdown" class="secondary" type="button">退出程序</button>
  </div>
  <div class="screen">
    <span id="empty">点击“获取截图”显示示波器当前屏幕</span>
    <img id="image" alt="DHO804 当前屏幕">
  </div>
  <div id="meta" class="meta"></div>
  <div class="note">每次截图会保存到程序目录的 screenshots 文件夹，同时更新 latest.jpg，便于 AI 或其他程序读取。</div>
</main>
<script>
const button=document.getElementById("capture");
const shutdownButton=document.getElementById("shutdown");
const statusEl=document.getElementById("status");
const image=document.getElementById("image");
const empty=document.getElementById("empty");
const meta=document.getElementById("meta");
button.addEventListener("click", async () => {
  button.disabled=true; statusEl.className=""; statusEl.textContent="正在获取截图…";
  try {
    const response=await fetch("/api/capture",{method:"POST"});
    const result=await response.json();
    if(!response.ok || result.status!=="ok") throw new Error(result.error || "截图失败");
    image.src="/latest.jpg?t="+Date.now();
    image.style.display="block"; empty.style.display="none";
    statusEl.className="ok"; statusEl.textContent="截图成功，已保存";
    meta.textContent=`${result.width || "?"} × ${result.height || "?"} · ${result.bytes} 字节 · ${result.elapsed_ms} ms · ${result.timestamp}`;
  } catch(error) {
    statusEl.className="error"; statusEl.textContent=error.message;
  } finally { button.disabled=false; }
});
shutdownButton.addEventListener("click", async () => {
  button.disabled=true; shutdownButton.disabled=true;
  statusEl.className=""; statusEl.textContent="正在退出…";
  try {
    await fetch("/api/shutdown",{method:"POST"});
    statusEl.className="ok"; statusEl.textContent="程序已退出，可以关闭此页面";
  } catch(error) {
    statusEl.className="ok"; statusEl.textContent="程序已退出，可以关闭此页面";
  }
});
</script>
</body>
</html>
"""


class ScreenshotApplication:
    def __init__(self, host: str, ws_port: int) -> None:
        self.host = host
        self.ws_port = ws_port
        self.capture_lock = threading.Lock()

    def make_handler(self) -> type[http.server.BaseHTTPRequestHandler]:
        application = self

        class Handler(http.server.BaseHTTPRequestHandler):
            server_version = "DHO804Screenshot/1.0"

            def log_message(self, *_: object) -> None:
                return

            def _send_bytes(
                self, status: int, content_type: str, body: bytes
            ) -> None:
                self.send_response(status)
                self.send_header("Content-Type", content_type)
                self.send_header("Content-Length", str(len(body)))
                self.send_header("Cache-Control", "no-store")
                self.send_header("X-Content-Type-Options", "nosniff")
                self.end_headers()
                self.wfile.write(body)

            def _send_json(self, status: int, value: dict[str, Any]) -> None:
                body = json.dumps(value, ensure_ascii=False).encode("utf-8")
                self._send_bytes(status, "application/json; charset=utf-8", body)

            def do_GET(self) -> None:
                path = urlparse(self.path).path
                if path == "/":
                    self._send_bytes(
                        200, "text/html; charset=utf-8", PAGE_HTML.encode("utf-8")
                    )
                elif path == "/latest.jpg":
                    if LATEST_IMAGE.exists():
                        self._send_bytes(200, "image/jpeg", LATEST_IMAGE.read_bytes())
                    else:
                        self._send_json(404, {"status": "empty", "error": "尚无截图"})
                elif path == "/api/latest":
                    if LATEST_JSON.exists():
                        self._send_bytes(
                            200,
                            "application/json; charset=utf-8",
                            LATEST_JSON.read_bytes(),
                        )
                    else:
                        self._send_json(404, {"status": "empty", "error": "尚无截图"})
                elif path == "/favicon.ico":
                    self._send_bytes(204, "image/x-icon", b"")
                else:
                    self._send_json(404, {"status": "error", "error": "未找到"})

            def do_POST(self) -> None:
                path = urlparse(self.path).path
                if path == "/api/shutdown":
                    self._send_json(200, {"status": "ok"})
                    threading.Thread(
                        target=self.server.shutdown, daemon=True
                    ).start()
                    return
                if path != "/api/capture":
                    self._send_json(404, {"status": "error", "error": "未找到"})
                    return
                if not application.capture_lock.acquire(blocking=False):
                    self._send_json(
                        409, {"status": "error", "error": "正在获取另一张截图"}
                    )
                    return
                try:
                    result = capture_screenshot(
                        application.host, application.ws_port
                    )
                    self._send_json(200, result)
                except ScreenshotError as exc:
                    self._send_json(
                        502, {"status": "error", "error": str(exc)}
                    )
                except Exception as exc:
                    self._send_json(
                        500, {"status": "error", "error": f"截图失败：{exc}"}
                    )
                finally:
                    application.capture_lock.release()

        return Handler


def run_ui(host: str, ws_port: int, ui_port: int, open_browser: bool) -> None:
    application = ScreenshotApplication(host, ws_port)
    try:
        server = http.server.ThreadingHTTPServer(
            ("127.0.0.1", ui_port), application.make_handler()
        )
    except OSError as exc:
        raise ScreenshotError(
            f"无法启动本机界面端口 127.0.0.1:{ui_port}：{exc}"
        ) from exc
    url = f"http://127.0.0.1:{server.server_port}/"
    print(f"DHO804 截图界面：{url}")
    print("按 Ctrl+C 退出。")
    if open_browser:
        threading.Timer(0.4, lambda: webbrowser.open(url)).start()
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        server.server_close()


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description="RIGOL DHO804 screenshot-only utility"
    )
    parser.add_argument("--host", default=DEFAULT_HOST, help="示波器 IP 地址")
    parser.add_argument(
        "--ws-port", type=int, default=DEFAULT_WS_PORT, help="截图 WebSocket 端口"
    )
    parser.add_argument(
        "--ui-port", type=int, default=DEFAULT_UI_PORT, help="本机网页界面端口"
    )
    parser.add_argument(
        "--once", action="store_true", help="获取一张截图、输出 JSON 后退出"
    )
    parser.add_argument("--output", type=Path, help="配合 --once 指定 JPEG 文件")
    parser.add_argument(
        "--no-browser", action="store_true", help="启动界面但不自动打开浏览器"
    )
    return parser


def main() -> int:
    args = build_parser().parse_args()
    try:
        if args.once:
            result = capture_screenshot(
                host=args.host,
                port=args.ws_port,
                output=args.output,
            )
            print(json.dumps(result, ensure_ascii=False, indent=2))
        else:
            run_ui(args.host, args.ws_port, args.ui_port, not args.no_browser)
        return 0
    except ScreenshotError as exc:
        print(json.dumps({"status": "error", "error": str(exc)}, ensure_ascii=False))
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
