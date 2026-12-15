import http.server
import os
import queue
import ssl
import struct
import subprocess
import sys
import tempfile
import threading


class Server(http.server.ThreadingHTTPServer):
    daemon_threads = True


class DnsHandler(http.server.BaseHTTPRequestHandler):
    def do_POST(self):
        query = self.rfile.read(int(self.headers["Content-Length"]))
        end = 12
        while query[end]:
            end += query[end] + 1
        end += 5
        qtype = struct.unpack("!H", query[end - 4:end - 2])[0]
        self.server.queries.put(qtype)
        answer = b""
        flags = b"\x81\x83" if self.server.fail else b"\x81\x80"
        if not self.server.fail and qtype == 1:
            answer = b"\xc0\x0c" + struct.pack("!HHIH", 1, 1, 30, 4)
            answer += b"\x7f\x00\x00\x01"
        response = query[:2] + flags + query[4:6]
        response += struct.pack("!HHH", bool(answer), 0, 0)
        response += query[12:end] + answer
        self.send_response(200)
        self.send_header("Content-Type", "application/dns-message")
        self.send_header("Content-Length", str(len(response)))
        self.end_headers()
        self.wfile.write(response)

    def log_message(self, format, *args):
        pass


class SiteHandler(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        self.server.visited.set()
        body = b"<html><title>Secure DNS test</title></html>"
        self.send_response(200)
        self.send_header("Content-Type", "text/html")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def log_message(self, format, *args):
        pass


def start_server(handler, context):
    server = Server(("127.0.0.1", 0), handler)
    server.socket = context.wrap_socket(server.socket, server_side=True)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    return server


def run_case(browser, cert, dns, site, fail, env, trusted=True):
    dns.fail = fail
    dns.queries = queue.Queue()
    site.visited.clear()
    args = [
        browser,
        "--secure_dns=2",
        "--secure_dns_url=https://127.0.0.1:%d/dns-query" % dns.server_port,
        "--max_retried_fetches=1",
    ]
    if trusted:
        args.append("--ca_bundle=" + cert)
    process = subprocess.Popen(
        args, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT, text=True, env=env
    )
    output = []
    stopped = threading.Event()

    def read_output():
        started = False
        for line in process.stdout:
            output.append(line)
            if "START_THROBBER" in line:
                started = True
            elif started and "STOP_THROBBER" in line:
                stopped.set()

    reader = threading.Thread(target=read_output, daemon=True)
    reader.start()
    try:
        process.stdin.write(
            "WINDOW NEW https://secure-dns-test.invalid:%d/\n" % site.server_port
        )
        process.stdin.flush()
        if not stopped.wait(20):
            raise AssertionError("Navigation did not finish: " + "".join(output))
        if trusted and dns.queries.empty():
            raise AssertionError("No DNS-over-HTTPS query was received: " +
                                 "".join(output))
        if not trusted and not dns.queries.empty():
            raise AssertionError("Untrusted DNS server was contacted")
        if site.visited.is_set() != (trusted and not fail):
            raise AssertionError("Unexpected site access: " + "".join(output))
    finally:
        if process.poll() is None:
            process.stdin.write("QUIT\n")
            process.stdin.flush()
        try:
            process.wait(timeout=10)
        except subprocess.TimeoutExpired:
            process.kill()
            process.wait()
        reader.join(timeout=2)
    if process.returncode:
        raise AssertionError("Browser failed: " + "".join(output))


def main():
    browser, openssl = sys.argv[1:]
    with tempfile.TemporaryDirectory() as temp:
        cert = os.path.join(temp, "cert.pem")
        key = os.path.join(temp, "key.pem")
        subprocess.run(
            [openssl, "req", "-x509", "-newkey", "rsa:2048", "-nodes",
             "-keyout", key, "-out", cert, "-days", "1",
             "-subj", "/CN=secure-dns-test.invalid",
             "-addext", "subjectAltName=DNS:secure-dns-test.invalid,IP:127.0.0.1"],
            check=True, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE
        )
        context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        context.load_cert_chain(cert, key)
        dns = start_server(DnsHandler, context)
        site = start_server(SiteHandler, context)
        site.visited = threading.Event()
        env = os.environ.copy()
        env["HOME"] = temp
        for name in ("HTTP_PROXY", "HTTPS_PROXY", "ALL_PROXY",
                     "http_proxy", "https_proxy", "all_proxy"):
            env.pop(name, None)
        try:
            run_case(browser, cert, dns, site, False, env)
            run_case(browser, cert, dns, site, True, env)
            run_case(browser, cert, dns, site, False, env, trusted=False)
            result = subprocess.run(
                [browser, "--secure_dns=2", "--secure_dns_url=http://127.0.0.1/"],
                input="QUIT\n", capture_output=True, text=True, env=env,
                timeout=10
            )
            if result.returncode == 0:
                raise AssertionError("Insecure DNS endpoint was accepted")
        finally:
            dns.shutdown()
            site.shutdown()
            dns.server_close()
            site.server_close()


if __name__ == "__main__":
    main()
