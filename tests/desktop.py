# SPDX-License-Identifier: GPL-3.0-or-later
"""Run only in a new private dbus-run-session. No hardware or live network."""
from pathlib import Path
import os
import subprocess
import sys
import tempfile
import threading
import secrets

import dbus
import dbus.service
from dbus.mainloop.glib import DBusGMainLoop
from gi.repository import GLib

exe, driver = map(lambda x: Path(x).resolve(), sys.argv[1:3])
DBusGMainLoop(set_as_default=True)
loop = GLib.MainLoop()
bus = dbus.SessionBus()
names = [dbus.service.BusName("org.freedesktop."+s, bus=bus, do_not_queue=True)
         for s in ("UDisks2", "portal.Desktop", "Notifications")]
disk = "org.freedesktop.UDisks2"
fs = disk+".Filesystem"
calls = []
requesters = set()

def fresh(sender):
    assert sender and sender not in requesters
    requesters.add(sender)
base = "/org/freedesktop/UDisks2/"
drive = base+"drives/fixture"


class Busy(dbus.DBusException):
    _dbus_error_name = disk+".Error.DeviceBusy"


class SignIn(dbus.DBusException):
    _dbus_error_name = "org.freedesktop.portal.Error.AuthenticationFailed"


class Network(dbus.DBusException):
    _dbus_error_name = "org.freedesktop.portal.Error.ConnectionFailed"


class Block(dbus.service.Object):
    @dbus.service.method("org.freedesktop.DBus.Properties", in_signature="ss", out_signature="v")
    def Get(self, iface, name):
        assert iface == disk+".Block"
        if name == "Drive":
            return dbus.ObjectPath(drive)
        assert name == "DeviceNumber"
        return dbus.UInt64(240 * 256 + 99)

    @dbus.service.method(fs, in_signature="a{sv}", out_signature="s", sender_keyword="sender")
    def Mount(self, options, sender=None):
        fresh(sender)
        assert not options
        calls.append("mount")
        return "/media/isolated test"

    @dbus.service.method(fs, in_signature="a{sv}", out_signature="", sender_keyword="sender")
    def Unmount(self, options, sender=None):
        fresh(sender)
        assert not options
        if "unmount" in calls:
            raise Busy("DeviceBusy")
        calls.append("unmount")


class Drive(dbus.service.Object):
    @dbus.service.method(disk+".Drive", in_signature="a{sv}", out_signature="", sender_keyword="sender")
    def Eject(self, options, sender=None):
        fresh(sender)
        assert not options
        calls.append("eject")

    @dbus.service.method(disk+".Drive", in_signature="a{sv}", out_signature="", sender_keyword="sender")
    def PowerOff(self, options, sender=None):
        fresh(sender)
        assert not options
        calls.append("power-off")


class Portal(dbus.service.Object):
    @dbus.service.method("org.freedesktop.portal.Settings", in_signature="ss", out_signature="v")
    def Read(self, group, key):
        assert (group, key) == ("org.freedesktop.appearance", "color-scheme")
        return dbus.UInt32(1, variant_level=2)

    @dbus.service.method("org.freedesktop.portal.OpenURI", in_signature="ssa{sv}",
                         out_signature="o", sender_keyword="sender")
    def OpenURI(self, parent, uri, options, sender=None):
        assert not parent and not options
        if uri == "smb://denied/test":
            raise SignIn("Login failed")
        if uri == "sftp://down/test":
            raise Network("Disconnected")
        if uri=="smb://private/data/reports":
            keyring("store",token)
        else:
            assert uri in ("davs://test/share", "sftp://cancelled/test")
        handle = "/org/freedesktop/portal/desktop/request/test/x"
        def respond():
            msg = dbus.lowlevel.SignalMessage(handle, "org.freedesktop.portal.Request", "Response")
            msg.set_destination(sender)
            msg.append(int(uri=="sftp://cancelled/test"), {}, signature="ua{sv}")
            bus.send_message(msg)
            return False
        GLib.timeout_add(50, respond)
        return dbus.ObjectPath(handle)


class Unsupported(dbus.DBusException):
    _dbus_error_name = "org.freedesktop.DBus.Error.NotSupported"


# Public GLib error domain as encoded on the bus. A generic error and a
# permission refusal cannot safely be attributed to a failed sign-in.
gio_errors = {code: type("GioError"+str(code), (dbus.DBusException,), {
    "_dbus_error_name": "org.gtk.GDBus.UnmappedGError.Quark._g_2dio_2derror_2dquark.Code"+str(code)
}) for code in (0, 14, 19, 24, 28, 37, 38, 39, 40, 41, 42, 43, 44, 45)}


def keyring(action, payload=None):
    # This runs only in the test provider, with a fresh throwaway session
    # keyring. No network account or user keyring is involved.
    label = ["--label=Temporary Files test"] if action == "store" else []
    p = subprocess.run(["secret-tool", action, *label, "fixture", marker],
                       input=payload, capture_output=True, timeout=4)
    if action == "lookup" and p.returncode == 1:
        return None
    assert p.returncode == 0, (action, p.returncode, p.stderr)
    return p.stdout.rstrip(b"\n")


class Tracker(dbus.service.Object):
    @dbus.service.method("org.gtk.vfs.MountTracker", in_signature="(aya{sv})(so)", out_signature="")
    def MountLocation(self, spec, source):
        assert tuple(source) == ("", "/")
        items = {str(k): bytes(v) for k, v in spec[1].items()}
        if items.get("ssl") == b"true\0":
            raise Unsupported("fallback")
        assert bytes(spec[0]) == b"/\0"
        if items.get("host", b"").startswith(b"code-"):
            raise gio_errors[int(items["host"][5:-1])]("opaque")
        if items.get("server") == b"private\0":
            assert items == {"type": b"smb-share\0", "server": b"private\0", "share": b"data\0"}
            if keyring("lookup") != token:
                raise SignIn("No desktop authorisation")
            return
        if items.get("server") == b"denied\0":
            raise SignIn("Login failed")
        if items.get("host") == b"down\0":
            raise Network("Network unavailable")
        assert items == {"type": b"smb-share\0", "server": b"office\0", "share": b"data\0"}
        calls.append("provider")

    @dbus.service.method("org.gtk.vfs.MountTracker", in_signature="(aya{sv})",
                         out_signature="(sossssssbay(aya{sv})ay)")
    def LookupMount(self, spec):
        return (":1.78", "/mount", "display", "stable", "application", "icon", "symbolic", "text",
                True, dbus.ByteArray(os.fsencode(mount)+b"\0"), spec, dbus.ByteArray(b"/\0"))


class Notifications(dbus.service.Object):
    @dbus.service.method("org.freedesktop.Notifications", in_signature="susssasa{sv}i",
                         out_signature="u")
    def Notify(self, app, replace, icon, title, body, actions, hints, duration):
        assert app == "Files" and title == "File operation completed" and not body
        assert not actions and not hints and duration == 6000
        calls.append("notification")
        return 123


names.append(dbus.service.BusName("org.gtk.vfs.Daemon", bus=bus, do_not_queue=True))
objects = [Tracker(bus, "/org/gtk/vfs/mounttracker"), Block(bus, base+"block_devices/files_2dtest"), Drive(bus, drive),
           Portal(bus, "/org/freedesktop/portal/desktop"),
           Notifications(bus, "/org/freedesktop/Notifications")]
thread = threading.Thread(target=loop.run, daemon=True)
thread.start()
with tempfile.TemporaryDirectory() as home:
    mount = Path(home)/"gvfs/smb-share:server=office,share=data"
    (mount/"reports").mkdir(parents=True)
    env = dict(os.environ, HOME=home, XDG_RUNTIME_DIR=home, XDG_STATE_HOME=home+"/state", PATH="/unavailable",
               DBUS_SYSTEM_BUS_ADDRESS=os.environ["DBUS_SESSION_BUS_ADDRESS"])
    def run(*args, code=0, program=exe):
        p = subprocess.run([program, *args], capture_output=True, env=env, text=True, timeout=6)
        assert p.returncode == code, (args, p.stderr, p.returncode)
        return p.stderr if code else p.stdout

    run("--check-colour", program=Path(sys.argv[2]).resolve())
    node = "/dev/files-test"
    assert "isolated test" in run("--mount", node)
    run("--unmount", node)
    assert "Device busy" in run("--unmount", node, code=1)
    run("--eject", node)
    run("--power-off", node)
    run("--mount", "/dev/../bad", code=1)
    assert len(requesters)==5
    assert not any(bus.name_has_owner(sender) for sender in requesters)
    print("Passed one unique closed D-Bus connection per attempted device action")
    audit = Path(home)/"state/files/device-requests.log"
    assert audit.stat().st_mode & 0o077 == 0
    lines = [line.split("\t") for line in audit.read_text().splitlines()]
    assert len(lines) == 10
    for index, action in enumerate(["mount", "unmount", "unmount", "eject", "power-off"]):
        first, last = lines[index*2:index*2+2]
        assert first[1:6] == last[1:6] and first[3:5] == [action, node]
        assert first[-1] == "request" and last[-1] == ("error=16" if index == 2 else "accepted")
    print("Passed portal appearance and per-operation broker audit including refused request")
    assert run("--connect", "smb://office/data/reports").strip() == str(mount/"reports")
    if "--keyring" in sys.argv:
        marker = secrets.token_hex(12)
        token = secrets.token_hex(24).encode()
        uri = "smb://private/data/reports"
        assert "Authentication failed" in run("--connect", uri, code=1)
        assert keyring("lookup") is None
        assert "handed" in run("--sign-in", uri)
        try:
            assert run("--connect", uri).strip() == str(mount/"reports")
        finally:
            keyring("clear")
        assert "Authentication failed" in run("--connect", uri, code=1)
        for file in Path(home).rglob("*"):
            if file.is_file():
                assert token not in file.read_bytes()
        print("Passed real Secret Service lookup and revocation behind the test mount broker")
    assert "Authentication failed" in run("--connect", "smb://denied/test", code=1)
    assert "disconnected" in run("--connect", "sftp://down/test", code=1)
    for code in gio_errors:
        error = run("--connect", "sftp://code-"+str(code)+"/folder", code=1)
        expected = {0: "could not complete", 14: "operating system denied", 19: "Cancelled",
                    41: "Authentication failed", 42: "Authentication failed",
                    43: "operating system denied"}.get(code, "disconnected")
        assert expected in error and "opaque" not in error, (code, error)
    print("Passed 14 encoded errors including ambiguous failures, denials and sign-in errors")
    assert "handed" in run("--connect", "davs://test/share")
    assert "Cancelled" in run("--sign-in", "sftp://cancelled/test", code=1)
    for bad in ("smb://name:example@host/path", "davs://example%40test/", "sftp://host/path?key=x",
                "ftp://example/", "smb://example/%00", "sftp://host/file#test"):
        assert "without credentials" in run("--connect", bad, code=1)
        assert "without credentials" in run("--sign-in", bad, code=1)
    run("--check-notification", program=driver)
    assert calls == ["mount", "unmount", "eject", "power-off", "provider", "notification"], calls
    print("Passed private service mount, unmount, busy, eject, power off, provider handoff, "
          "authentication vs connection failure and notification throttling")
loop.quit()
thread.join(timeout=2)
