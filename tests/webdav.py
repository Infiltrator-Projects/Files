# SPDX-License-Identifier: GPL-3.0-or-later
"""CI-only. Exercise a live HTTP connection, a real FUSE mount and the production ELF."""
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
import faulthandler
import os
import pty
import select
import signal
import socket
import subprocess
import sys
import tempfile
import threading
import time

def timeout(signum, frame):
    raise TimeoutError("WebDAV fixture exceeded its time allowance")


signal.signal(signal.SIGTERM, timeout)
faulthandler.dump_traceback_later(100)
exe = Path(sys.argv[1]).resolve(strict=True)
contents = bytes(range(256)) * 32768
tripped = threading.Event()
stalled = threading.Event()
resume = threading.Event()


class Remote(BaseHTTPRequestHandler):
    mode = "online"

    def log_message(self, *_):
        pass

    def disconnect(self):
        tripped.set()
        self.close_connection = True
        self.connection.shutdown(socket.SHUT_RDWR)
        self.connection.close()

    def do_PROPFIND(self):
        self.rfile.read(int(self.headers.get("Content-Length", 0)))
        if self.mode == "pause":
            stalled.set()
            resume.wait(timeout=20)
        if self.mode == "drop-list":
            return self.disconnect()
        directory = """<d:response><d:href>/</d:href><d:propstat><d:prop>
        <d:resourcetype><d:collection/></d:resourcetype>
        </d:prop><d:status>HTTP/1.1 200 OK</d:status></d:propstat></d:response>"""
        item = f"""<d:response><d:href>/sample.txt</d:href><d:propstat><d:prop>
        <d:resourcetype/><d:getcontentlength>{len(contents)}</d:getcontentlength>
        <d:getlastmodified>Thu, 01 Jan 2026 00:00:00 GMT</d:getlastmodified>
        <d:getcontenttype>text/plain</d:getcontenttype>
        </d:prop><d:status>HTTP/1.1 200 OK</d:status></d:propstat></d:response>"""
        if self.path == "/":
            data = directory + (item if self.headers.get("Depth") != "0" else "")
        elif self.path == "/sample.txt":
            data = item
        else:
            return self.send_error(404)
        payload = ('<?xml version="1.0"?><d:multistatus xmlns:d="DAV:">' +
                   data + '</d:multistatus>').encode()
        self.send_response(207)
        self.send_header("Content-Type", "application/xml")
        self.send_header("Content-Length", str(len(payload)))
        self.end_headers()
        self.wfile.write(payload)

    def do_GET(self):
        if self.path != "/sample.txt":
            return self.send_error(404)
        first, last = 0, len(contents)-1
        if "Range" in self.headers:
            start, end = self.headers["Range"].split("=")[1].split("-")
            first = int(start or 0)
            last = min(last, int(end or last))
            self.send_response(206)
            self.send_header("Content-Range", f"bytes {first}-{last}/{len(contents)}")
        else:
            self.send_response(200)
        self.send_header("Content-Length", str(last-first+1))
        self.send_header("Accept-Ranges", "bytes")
        self.end_headers()
        if self.mode == "drop-read":
            self.wfile.write(contents[first:min(last+1, 65536)])
            return self.disconnect()
        self.wfile.write(contents[first:last+1])


with tempfile.TemporaryDirectory() as tmp, ThreadingHTTPServer(("127.0.0.1", 0), Remote) as server:
    folder, out = Path(tmp, "remote"), Path(tmp, "local")
    folder.mkdir()
    out.mkdir()
    threading.Thread(target=server.serve_forever, daemon=True).start()
    env = dict(HOME=tmp, XDG_STATE_HOME=tmp+"/state", XDG_DATA_HOME=tmp+"/data",
               XDG_CONFIG_HOME=tmp+"/config", PATH="/absent", LC_ALL="C")

    # stat() can fail with ENOTCONN on a disconnected FUSE endpoint.
    # Inspect the mount table without touching the remote filesystem.
    def mounted():
        encoded = os.fsencode(folder)
        for char in (b"\\", b" ", b"\t", b"\n"):
            encoded = encoded.replace(char, b"\\%03o" % char[0])
        with open("/proc/self/mountinfo", "rb") as entries:
            return any(line.split()[4] == encoded for line in entries)

    def unmount():
        # A cancelled reader can still be finishing its kernel request.
        # Keep the provider and HTTP server available until it releases
        # the mount. A busy mount that persists must still fail this test.
        deadline = time.monotonic() + 10
        while mounted():
            result = subprocess.run(["fusermount3", "-u", folder], capture_output=True, timeout=3)
            if not mounted():
                break
            if time.monotonic() > deadline:
                raise RuntimeError(f"WebDAV mount remained active: {result.stderr!r}")
            time.sleep(.1)

    def run(*args, fail=False):
        r = subprocess.run([exe, *args], capture_output=True, timeout=35, env=env)
        assert r.returncode == int(fail), (r.returncode, args, r.stdout[:160], r.stderr[:600])
        return r

    def copy(fail):
        return run("--file", "copy", "--contents", folder/"sample.txt", out, fail=fail)

    def stalled_shell():
        master, slave = pty.openpty()
        Remote.mode = "pause"
        app = subprocess.Popen([exe, "--accessible", folder], stdin=slave, stdout=slave,
                               stderr=slave, env=env)
        try:
            assert stalled.wait(timeout=6), "Provider never received a directory request"
            os.write(master, b"\x0c")  # Ctrl+L
            reply = bytearray()
            deadline = time.monotonic()+2
            while b"entry  Location" not in reply:
                assert time.monotonic() < deadline, reply[-500:]
                if select.select([master], [], [], .1)[0]:
                    reply.extend(os.read(master, 16384))
            os.write(master, b"\x1b")
            time.sleep(.12)
            os.write(master, b"\x11")  # Ctrl+Q
            assert app.wait(timeout=2) == 0
            print("Passed live stalled enumeration, location entry and responsive window close")
        finally:
            Remote.mode = "online"
            resume.set()
            if app.poll() is None:
                app.kill()
                app.wait()
            os.close(slave)
            os.close(master)

    url = f"http://127.0.0.1:{server.server_port}/"
    print("Starting isolated WebDAV and waiting for FUSE")
    provider = subprocess.Popen(["rclone", "mount", ":webdav:", folder, "--webdav-url", url,
                                 "--webdav-vendor", "other", "--config", "/dev/null",
                                 "--read-only", "--vfs-cache-mode", "off", "--dir-cache-time", "0s",
                                 "--attr-timeout", "0s", "--retries", "1", "--low-level-retries", "1",
                                 "--timeout", "3s", "--contimeout", "2s", "--buffer-size", "0"])
    try:
        deadline = time.monotonic()+20
        while not mounted():
            assert provider.poll() is None and time.monotonic() < deadline, "FUSE mount unavailable"
            time.sleep(.1)
        print("Reading the initial WebDAV listing")
        assert b"sample.txt" in run("--list", folder).stdout
        print("Interrupting enumeration")
        Remote.mode = "drop-list"
        r = run("--list", folder, fail=True)
        assert tripped.is_set() and b"Incomplete listing" in r.stderr
        tripped.clear()
        print("Interrupting file read")
        Remote.mode = "drop-read"
        assert b"sample.txt" in run("--list", folder).stdout
        failed = copy(True)
        assert tripped.is_set() and b"sample.txt" in failed.stderr and not any(out.iterdir())
        assert not run("--pending").stdout
        Remote.mode = "online"
        print("Retrying against the restored connection")
        copy(False)
        assert (out/"sample.txt").read_bytes() == contents
        print("Stalling enumeration with a live input loop")
        stalled_shell()
        print("Passed mounted WebDAV, disconnect during listing and in-flight read, cleanup and verified retry")
    finally:
        Remote.mode = "online"
        resume.set()
        try:
            unmount()
        finally:
            if provider.poll() is None:
                provider.terminate()
            try:
                provider.wait(timeout=10)
            except subprocess.TimeoutExpired:
                provider.kill()
                provider.wait()
            server.shutdown()
            faulthandler.cancel_dump_traceback_later()
        assert not mounted() and folder.is_dir() and not list(folder.iterdir())
        print("Passed clean WebDAV unmount and provider shutdown")
