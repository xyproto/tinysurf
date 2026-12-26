import os
import queue
import re
import socket
import ssl
import subprocess
import sys
import tempfile
import threading
import time

PAGE = (b"20 text/gemini\r\n# Tom & <b>Jerry</b>\n\nplain <i>text</i>\n## Second\n* one\n* two\n> quoted\n"
        b"=> /next A link\n=> javascript:alert(1) bad link\n=> https://example.com/ web link\n"
        b"```\n# not a heading\n  => not a link\n```\nlast line")

REPLIES = {
    "/": PAGE,
    "/next": b"20 text/gemini; lang=en\r\nnext page\r\n",
    "/plain": "20 text/plain\r\nblåbær # raw".encode(),
    "/latin": b"20 text/gemini; charset=iso-8859-1\r\nbl\xe5b\xe6r",
    "/moved": b"31 /next\r\n",
    "/loop": b"30 /loop\r\n",
    "/web": b"30 https://example.com/away\r\n",
    "/file": b"30 file:///etc/passwd\r\n",
    "/ask": b"10 Your name?\r\n",
    "/gone": b"51 Nothing <here>\r\n",
    "/busy": b"44 60\r\n",
    "/cert": b"60 Certificate please\r\n",
    "/junk": b"HTTP/1.1 200 OK\r\n\r\nhello",
    "/long": b"20 " + b"x" * 5000 + b"\r\n",
    "/empty": b"",
    "/big": b"20 text/gemini\r\n" + b"".join(b"line %d\n" % i for i in range(3000)) + b"the end",
}


class Server:
    def __init__(self, cert, key, port=0):
        self.context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        self.context.load_cert_chain(cert, key)
        self.requests = queue.Queue()
        self.socket = socket.create_server(("127.0.0.1", port))
        self.port = self.socket.getsockname()[1]
        threading.Thread(target=self.accept, daemon=True).start()

    def accept(self):
        while True:
            try:
                client, _ = self.socket.accept()
            except OSError:
                return
            threading.Thread(target=self.serve, args=(client,), daemon=True).start()

    def serve(self, client):
        try:
            with self.context.wrap_socket(client, server_side=True) as tls:
                request = b""
                while not request.endswith(b"\r\n"):
                    data = tls.recv(2048)
                    if not data:
                        return
                    request += data
                url = request[:-2].decode()
                self.requests.put(url)
                path = "/" + url.split("/", 3)[3]
                if path.startswith("/ask?"):
                    reply = b"20 text/gemini\r\nhello " + path[5:].encode()
                elif path == "/slow":
                    for part in (b"2", b"0 text/ge", b"mini\r", b"\n# Sl", b"ow\nbit by", b" bit"):
                        tls.sendall(part)
                        time.sleep(0.05)
                    reply = b""
                else:
                    reply = REPLIES.get(path, b"51 Not found\r\n")
                tls.sendall(reply)
                if path != "/plain":
                    tls.unwrap()
        except OSError:
            pass

    def close(self):
        self.socket.shutdown(socket.SHUT_RDWR)
        self.socket.close()


class Browser:
    def __init__(self, path, home):
        self.process = subprocess.Popen(
            [path, "--cookie_jar=" + os.path.join(home, "Cookies"), "--max_retried_fetches=0"],
            stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
            text=True, errors="replace", env=dict(os.environ, HOME=home))
        self.lines = queue.Queue()
        self.window = False
        self.state = ""
        self.log = []
        threading.Thread(target=self.read, daemon=True).start()

    def read(self):
        for line in self.process.stdout:
            self.log.append(line)
            self.lines.put(line)
        self.lines.put(None)

    def send(self, command):
        self.process.stdin.write(command + "\n")
        self.process.stdin.flush()

    def wait(self, text):
        seen = []
        while True:
            try:
                line = self.lines.get(timeout=20)
            except queue.Empty:
                line = None
            if line is None:
                raise AssertionError("Waited for " + text + ": " + "".join(self.log[-40:]))
            if "PAGE_STATUS" in line:
                self.state = line.split()[-1]
            seen.append(line)
            if text in line:
                return seen

    def go(self, url):
        self.send("WINDOW GO 0 " + url if self.window else "WINDOW NEW " + url)
        return self.load()

    def load(self):
        self.window = True
        self.wait("START_THROBBER")
        self.wait("STOP_THROBBER")
        return self.redraw()

    def redraw(self):
        self.send("WINDOW REDRAW 0")
        self.places = []
        for line in self.wait("REDRAW WIN 0 STOP"):
            match = re.search(r"TEXT X (-?\d+) Y (-?\d+) STR (.*)", line)
            if match:
                self.places.append((int(match[1]), int(match[2]), match[3]))
        return " ".join(place[2] for place in self.places)

    def click(self, text):
        x, y = next((x, y) for x, y, s in self.places if text in s)
        self.send("WINDOW CLICK 0 AT X %d Y %d BUTTON LEFT KIND SINGLE" % (x + 3, y - 3))
        return self.load()

    def quit(self):
        self.send("QUIT")
        if self.process.wait(timeout=20) != 0:
            raise AssertionError("Browser failed: " + "".join(self.log[-60:]))


def make_cert(openssl, temp, name):
    cert, key = (os.path.join(temp, name + suffix) for suffix in (".pem", ".key"))
    subprocess.run([openssl, "req", "-x509", "-newkey", "ec", "-pkeyopt", "ec_paramgen_curve:prime256v1",
                    "-nodes", "-keyout", key, "-out", cert, "-days", "2", "-subj", "/CN=elsewhere.invalid"],
                   check=True, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
    return cert, key


def expect(name, text, wanted=(), unwanted=()):
    for part in wanted:
        if part not in text:
            raise AssertionError("%s: missing %r in %r" % (name, part, text[:1500]))
    for part in unwanted:
        if part in text:
            raise AssertionError("%s: unexpected %r in %r" % (name, part, text[:1500]))
    print("ok", name)


def main():
    path, openssl = sys.argv[1:]
    with tempfile.TemporaryDirectory() as temp:
        first, second = (make_cert(openssl, temp, name) for name in ("first", "second"))
        server = Server(*first)
        port = server.port
        base = "gemini://127.0.0.1:%d" % port
        browser = Browser(path, temp)

        text = browser.go(base)
        expect("page", text, ["Tom & <b>Jerry</b>", "plain <i>text</i>", "Second", "one", "two", "quoted",
                              "A link", "bad link", "# not a heading", "last line"], ["```", "=> /next"])
        expect("title", "".join(browser.log), ["TITLE WIN 0 STR Tom & <b>Jerry</b>"])
        expect("request", server.requests.get(), [base + "/"])
        expect("state", browser.state, ["SECURE_OVERRIDE"])
        expect("clicked link", browser.click("A link"), ["next page"])
        expect("text", browser.go(base + "/plain"), ["blåbær # raw"])
        expect("charset", browser.go(base + "/latin"), ["blåbær"])
        expect("slow", browser.go(base + "/slow"), ["Slow", "bit by bit"])
        expect("big", browser.go(base + "/big"), ["line 0", "line 19"])
        expect("redirect", browser.go(base + "/moved"), ["next page"])
        expect("redirect loop", browser.go(base + "/loop"), [], ["next page"])
        expect("redirect to the web", browser.go(base + "/web"), ["moved", "https://example.com/away"])
        expect("redirect to a file", browser.go(base + "/file"), ["moved"], ["root:"])
        expect("input", browser.go(base + "/ask"), ["Your name?", "Send"])
        while not server.requests.empty():
            server.requests.get()
        expect("answer", browser.go(base + "/ask?gemini-input=a+b%26c"), ["hello a%20b%26c"])
        expect("answer request", server.requests.get(), ["/ask?a%20b%26c"])
        expect("not found", browser.go(base + "/gone"), ["Page not found", "Nothing <here>"])
        expect("busy", browser.go(base + "/busy"), ["Try again later"])
        expect("client certificate", browser.go(base + "/cert"), ["client certificate"])
        for bad in ("/junk", "/long", "/empty"):
            expect("bad reply " + bad, browser.go(base + bad), [], ["hello", "xxxx"])
        browser.quit()

        with open(os.path.join(temp, "GeminiHosts")) as hosts:
            expect("remembered", hosts.read(), ["127.0.0.1:%d " % port])
        server.close()
        server = Server(*second, port=port)
        browser = Browser(path, temp)
        text = browser.go(base)
        expect("changed certificate", text, [], ["Jerry"])
        if not server.requests.empty():
            raise AssertionError("A request was sent to an unknown server")
        expect("accepted certificate", browser.click("Proceed"), ["Jerry"])
        browser.quit()
        browser = Browser(path, temp)
        expect("accepted for good", browser.go(base), ["Jerry"])
        browser.quit()
        server.close()


if __name__ == "__main__":
    main()
