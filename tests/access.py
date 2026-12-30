# SPDX-License-Identifier: GPL-3.0-or-later
"""Keyboard transcript and an independent AT-SPI client on an isolated X server."""
import fcntl
import os
from pathlib import Path
import pty
import select
import subprocess
import sys
import tempfile
import time

exe = Path(sys.argv[1]).resolve()


def eventually(check):
    stop = time.monotonic()+8
    while time.monotonic() < stop:
        result = check()
        if result:
            return result
        time.sleep(0.08)
    raise AssertionError(f"Timed out waiting for {check}")


def terminal(directory, env):
    tree = subprocess.check_output([exe, "--accessibility-tree", directory], env=env, text=True)
    assert "button  < Back, unavailable" in tree and "button  Details, selected" in tree, tree
    assert "button  Find" in tree and "status bar  2 items" in tree, tree
    assert "list item  alpha, focused, selected" in tree and "2 of 2" in tree
    master, slave = pty.openpty()
    p = subprocess.Popen([exe, "--accessible", directory], env=env, stdin=slave, stdout=slave,
                         stderr=slave)
    def hear(needle):
        text = bytearray()
        limit = time.monotonic()+4
        while time.monotonic() < limit:
            if not select.select([master], [], [], 0.2)[0]:
                continue
            text.extend(os.read(master, 16384))
            if needle in text:
                break
        assert b"\x1b" not in text and needle in text, (needle, text)
    try:
        hear(b"alpha, focused")
        os.write(master, b"\x1b[B")
        hear(b"beta, focused")
        os.write(master, b"\x1b[18~")
        hear(b"entry  New folder")
        schedule = Path(env["XDG_STATE_HOME"])/"files"/"schedule"
        schedule.mkdir(mode=0o700, parents=True, exist_ok=True)
        lock = schedule/("volume-"+format(directory.stat().st_dev, "x"))
        lock.touch(mode=0o600)
        with lock.open("r+") as file:
            fcntl.flock(file, fcntl.LOCK_EX)
            os.write(master, b"new-folder\r")
            hear(b"waiting for storage")
            assert not (directory/"new-folder").exists()
            print("Passed accessible waiting state during a blocked operation")
        hear(b"new-folder, focused")
        assert (directory/"new-folder").is_dir()
        os.write(master, b"\x11")
        assert p.wait(timeout=3) == 0
        print("Passed control and row names, focus, no escape output and folder operation")
    finally:
        if p.poll() is None:
            p.kill()
            p.wait()
        os.close(slave)
        os.close(master)
    master, slave = pty.openpty()
    p = subprocess.Popen([exe, "--accessible", directory], env=dict(env, LC_ALL="de_DE.UTF-8"),
                         stdin=slave, stdout=slave, stderr=slave)
    try:
        hear("new-folder, fokussiert, ausgewählt, Ordner, 1 von 3".encode())
        os.write(master, b"\x1bOP")
        hear("Strg+F filtert diesen Ordner".encode())
        os.write(master, b"\x1b")
        time.sleep(0.1)
        os.write(master, b"\x1b[18~")
        hear("Eingabefeld  Neuer Ordner".encode())
        os.write(master, b"\x1b")
        time.sleep(0.1)
        os.write(master, b"\x11")
        assert p.wait(timeout=3) == 0
        print("Passed Common German focus, position, help and folder entry prompt")
    finally:
        if p.poll() is None:
            p.kill()
            p.wait()
        os.close(slave)
        os.close(master)


def desktop(directory, env):
    import dbus
    session = dbus.SessionBus()
    address = session.call_blocking("org.a11y.Bus", "/org/a11y/bus", "org.a11y.Bus", "GetAddress",
                                    "", (), timeout=6)
    bridge = dbus.bus.BusConnection(address)
    registry = ("org.a11y.atspi.Registry", "/org/a11y/atspi/accessible/root")
    iface = "org.a11y.atspi.Accessible"
    def call(node, method, sig="", args=(), interface=iface):
        return bridge.call_blocking(*node, interface, method, sig, args, timeout=4)
    def name(node):
        return str(call(node, "Get", "ss", (iface, "Name"), "org.freedesktop.DBus.Properties"))
    def named(nodes, title):
        return next((n for n in nodes if name(n) == title), None)
    def role(node):
        return str(call(node, "GetRoleName"))
    def children(node):
        return call(node, "GetChildren")
    def key(k):
        subprocess.run(["xdotool", "key", k], check=True)
        time.sleep(.25)
    p = subprocess.Popen([exe, directory], env=dict(env, GDK_SCALE="1", GDK_DPI_SCALE="1.50"))
    try:
        app = eventually(lambda: named(children(registry), "Files"))
        assert role(app) == "application"
        frame = children(app)[0]
        assert role(frame) == "frame"
        def listing():
            return next((n for n in children(frame) if role(n) == "list"), None)
        group = eventually(listing)
        alpha = eventually(lambda: named(children(group), "alpha"))
        assert role(alpha) == "list item" and int(call(alpha, "GetState")[0]) & (1 << 12)
        # Use the system accessibility client as well as the independent
        # protocol checks. No part of the test client is linked into Files.
        import gi
        gi.require_version("Atspi", "2.0")
        from gi.repository import Atspi
        Atspi.init()
        desktop_root = Atspi.get_desktop(0)
        def descendants(parent):
            return [parent.get_child_at_index(i) for i in range(parent.get_child_count())]
        client = eventually(lambda: next((item for item in descendants(desktop_root)
                                          if item and item.get_name() == "Files"), None))
        client_frame = client.get_child_at_index(0)
        assert client_frame.get_role() == Atspi.Role.FRAME
        client_list = next(item for item in descendants(client_frame)
                           if item.get_role() == Atspi.Role.LIST)
        first = client_list.get_child_at_index(0)
        assert first.get_name() == "alpha" and first.get_role() == Atspi.Role.LIST_ITEM
        assert first.get_state_set().contains(Atspi.StateType.FOCUSED)
        assert "1 of 2" in first.get_description()
        print("Passed independent libatspi directory traversal, row description and focus")
        assert role(named(children(frame), "Find")) == "button"
        back = named(children(frame), "< Back")
        assert int(call(back, "GetState")[0]) & (1 << 8) == 0
        assert int(call(named(children(frame), "Details"), "GetState")[0]) & (1 << 23)
        assert any(role(n) == "status bar" for n in children(frame))
        win = subprocess.check_output(["xdotool", "search", "--onlyvisible", "--name", "^Files$"],
                                      text=True).splitlines()[0]
        subprocess.run(["xdotool", "windowfocus", "--sync", win], check=True)
        key("Down")
        beta = named(children(group), "beta")
        assert int(call(beta, "GetState")[0]) & (1 << 12)
        selection="org.a11y.atspi.Selection"
        props="org.freedesktop.DBus.Properties"
        assert selection in call(group,"GetInterfaces")
        assert call(group,"Get","ss",(selection,"NSelectedChildren"),props)==1
        assert call(group,"IsChildSelected","i",(1,),selection)
        assert name(call(group,"GetSelectedChild","i",(0,),selection))=="beta"
        key("F7")
        dialog = eventually(lambda: named(children(frame), "New folder"))
        assert role(dialog) == "dialog" and role(children(dialog)[0]) == "entry"
        entry=children(dialog)[0]
        txt="org.a11y.atspi.Text"
        assert txt in call(entry,"GetInterfaces")
        key("a")
        key("b")
        assert call(entry,"GetText","ii",(0,-1),txt)=="ab"
        assert call(entry,"GetCharacterAtOffset","i",(1,),txt)==ord("b")
        assert call(entry,"GetStringAtOffset","iu",(1,1),txt)==("ab",0,2)
        assert call(entry,"Get","ss",(txt,"CharacterCount"),props)==2
        key("shift+Left")
        assert call(entry,"Get","ss",(txt,"CaretOffset"),props)==1
        assert call(entry,"GetNSelections",interface=txt)==1
        assert call(entry,"GetSelection","i",(0,),txt)==(1,2)
        key("Escape")
        key("ctrl+l")
        address_entry=next(n for d in children(frame) if role(d)=="dialog" for n in children(d) if role(n)=="entry")
        assert txt not in call(address_entry,"GetInterfaces")
        key("Escape")
        print("Passed AT-SPI text, caret, text and file selections, and private location exclusion")
        key("ctrl+q")
        assert p.wait(timeout=4) == 0
        print("Passed live AT-SPI registry, application, controls, focused rows, dialog and status at 150%")
    finally:
        if p.poll() is None:
            p.kill()
            p.wait()


with tempfile.TemporaryDirectory() as temp:
    base = Path(temp)
    folder = base/"data"
    folder.mkdir()
    for n in ("alpha", "beta"):
        (folder/n).touch()
    env = dict(os.environ, HOME=temp, LC_ALL="C", XDG_CONFIG_HOME=temp+"/config",
               XDG_STATE_HOME=temp+"/state", XDG_DATA_HOME=temp+"/resources")
    (desktop if "--desktop" in sys.argv else terminal)(folder, env)
