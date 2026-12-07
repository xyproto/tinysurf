#!/usr/bin/env python3
"""Exercise the GTK screenshot option with a visible browser window."""

import argparse
import http.server
import pathlib
import struct
import subprocess
import tempfile
import threading
import time
import zlib


def run(executable, *args, success=True, delayed=False):
    start = time.monotonic()
    result = subprocess.run([executable, *map(str, args)], capture_output=True,
                            timeout=60)
    elapsed = time.monotonic() - start
    if (result.returncode == 0) != success:
        raise AssertionError("exit %d: %s" %
                             (result.returncode, result.stderr.decode(errors="replace")))
    if delayed and elapsed < 9.5:
        raise AssertionError("screenshot ran too early: %.2fs" % elapsed)


def png_center(path):
    data = path.read_bytes()
    assert data[:8] == b"\x89PNG\r\n\x1a\n"
    offset, compressed = 8, bytearray()
    while offset < len(data):
        size = struct.unpack_from(">I", data, offset)[0]
        kind = data[offset + 4:offset + 8]
        chunk = data[offset + 8:offset + 8 + size]
        offset += size + 12
        if kind == b"IHDR":
            width, height, bits, color, compression, filtering, interlace = \
                struct.unpack(">IIBBBBB", chunk)
            assert bits == 8 and color in (2, 6)
            assert (compression, filtering, interlace) == (0, 0, 0)
            bpp = 3 if color == 2 else 4
        elif kind == b"IDAT":
            compressed.extend(chunk)
        elif kind == b"IEND":
            break
    assert width >= 100 and height >= 100
    raw = zlib.decompress(compressed)
    stride = width * bpp
    previous = bytearray(stride)
    for y in range(height // 2 + 1):
        pos = y * (stride + 1)
        method = raw[pos]
        row = bytearray(raw[pos + 1:pos + 1 + stride])
        for x in range(stride):
            left = row[x - bpp] if x >= bpp else 0
            above = previous[x]
            upper_left = previous[x - bpp] if x >= bpp else 0
            if method == 1:
                predictor = left
            elif method == 2:
                predictor = above
            elif method == 3:
                predictor = (left + above) // 2
            elif method == 4:
                p = left + above - upper_left
                distances = (abs(p - left), abs(p - above), abs(p - upper_left))
                predictor = (left, above, upper_left)[distances.index(min(distances))]
            else:
                assert method == 0
                predictor = 0
            row[x] = (row[x] + predictor) & 255
        previous = row
    return tuple(previous[(width // 2) * bpp:(width // 2) * bpp + 3])


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--browser", required=True, help="path to tinysurf executable")
    args = parser.parse_args()
    executable = str(pathlib.Path(args.browser).resolve())

    with tempfile.TemporaryDirectory(prefix="tinysurf screenshot ") as tmp:
        directory = pathlib.Path(tmp)
        page = directory / "red page.html"
        page.write_text("<!doctype html><style>html,body{background:#e02040}</style>",
                        encoding="utf-8")
        png = directory / "capture.png"
        jpg = directory / "capture.jpg"
        run(executable, "--screenshotquit", png, page, delayed=True)
        assert png_center(png) == (224, 32, 64), "PNG does not contain the page"
        run(executable, page, "--screenshotquit", jpg, delayed=True)
        assert jpg.read_bytes().startswith(b"\xff\xd8\xff")
        run(executable, "--screenshotquit", directory / "missing" / "out.png",
            page, success=False, delayed=True)
        run(executable, "--screenshotquit", success=False)
        run(executable, "--screenshotquit", directory / "out.gif", success=False)
        run(executable, "--screenshotquit", png, "--screenshotquit", jpg,
            success=False)
        expected_agent = (
            "Mozilla/5.0 (X11; Linux x86_64; rv:140.0) "
            "Gecko/20100101 Firefox/140.0")
        agents = []

        class Handler(http.server.BaseHTTPRequestHandler):
            def do_GET(self):
                agents.append(self.headers.get("User-Agent"))
                page = (
                    '<!doctype html><style>html,body{background:red}</style><body>'
                    '<script>if(navigator.userAgent === "' + expected_agent + '"'
                    ' && navigator.platform === "Linux x86_64"'
                    ' && navigator.appVersion === "5.0 (X11)")'
                    '{document.documentElement.style.backgroundColor="#20e040";'
                    'document.body.style.backgroundColor="#20e040";}'
                    '</script>')
                body = page.encode("utf-8")
                self.send_response(200)
                self.send_header("Content-Type", "text/html; charset=utf-8")
                self.send_header("Content-Length", str(len(body)))
                self.end_headers()
                self.wfile.write(body)

            def log_message(self, format, *args):
                pass

        with http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler) as server:
            worker = threading.Thread(target=server.serve_forever, daemon=True)
            worker.start()
            try:
                run(executable, "--screenshotquit", png,
                    "http://127.0.0.1:%d/" % server.server_port, delayed=True)
                assert agents and all(agent == expected_agent for agent in agents)
                assert png_center(png) == (32, 224, 64), \
                    "GUI navigator identity does not match HTTP identity"
            finally:
                server.shutdown()
                worker.join()
    print("Screenshot integration tests passed")


if __name__ == "__main__":
    main()
