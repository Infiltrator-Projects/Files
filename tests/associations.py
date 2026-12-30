# SPDX-License-Identifier: GPL-3.0-or-later
"""Compare Open With with the GIO calls in the original interaction controller."""
import ctypes as c
import os
from pathlib import Path
import subprocess
import sys
import tempfile

driver = Path(sys.argv[1]).resolve(strict=True)

with tempfile.TemporaryDirectory() as temp:
    root = Path(temp)
    data, config = root/'data', root/'config'
    applications, mime = data/'applications', data/'mime'
    for path in [applications, mime, config]:
        path.mkdir(parents=True)
    os.environ.update(HOME=temp, XDG_DATA_HOME=str(data), XDG_CONFIG_HOME=str(config),
                      XDG_DATA_DIRS=str(root/'site'), XDG_CONFIG_DIRS=str(root/'etc'),
                      XDG_CURRENT_DESKTOP='X-Cinnamon', LC_ALL="C", LANG="C")
    (mime/'aliases').write_text('application/x-previous application/x-child\n')
    (mime/'subclasses').write_text('application/x-child application/x-parent\n')
    (mime/'globs2').write_text('50:application/x-previous:*.old\n50:application/x-child:*.child\n'
                               '50:application/x-parent:*.parent\n')
    for key, kind in [('viewer', 'child'), ('parent', 'parent'), ('hidden', 'child')]:
        entry = ('[Desktop Entry]\nType=Application\nName=Example '+key+'\n'
                 'Exec=/usr/bin/true %f\nMimeType=application/x-'+kind+';\n')
        if key == 'hidden':
            entry += 'Hidden=true\n'
        (applications/(key+'.desktop')).write_text(entry)
    (applications/'mimeinfo.cache').write_text(
        '[MIME Cache]\napplication/x-child=viewer.desktop;hidden.desktop;\n'
        'application/x-parent=parent.desktop;\n')
    (config/'mimeapps.list').write_text(
        '[Default Applications]\napplication/x-child=viewer.desktop;\n'
        'application/x-parent=parent.desktop;\n')

    class List(c.Structure):
        pass

    Ptr = c.POINTER(List)
    List._fields_ = [('data', c.c_void_p), ('next', Ptr), ('prev', Ptr)]
    gio = c.CDLL('libgio-2.0.so.0')
    def method(name, result, *args):
        fn = getattr(gio, name)
        fn.restype, fn.argtypes = result, args
        return fn
    get_apps = method('g_app_info_get_all_for_type', Ptr, c.c_char_p)
    get_id = method('g_app_info_get_id', c.c_char_p, c.c_void_p)
    get_label = method('g_app_info_get_display_name', c.c_char_p, c.c_void_p)
    free = method('g_list_free_full', None, Ptr, c.c_void_p)
    guess = method("g_content_type_guess", c.c_void_p, c.c_char_p, c.c_void_p, c.c_size_t, c.c_void_p)
    release = method("g_free", None, c.c_void_p)
    for suffix, kind in [('parent','parent'), ('child','child'), ('old','child')]:
        item = root/('example.'+suffix)
        item.write_bytes(b'\0example')
        original = []
        guessed = guess(os.fsencode(item), None, 0, None)
        try:
            content_type = c.string_at(guessed)
        finally:
            release(guessed)
        head = node = get_apps(content_type)
        try:
            while node:
                app = node.contents.data
                original.append((get_id(app).decode(), get_label(app).decode()))
                node = node.contents.next
        finally:
            free(head, gio.g_object_unref)
        lines = subprocess.check_output([driver, '--check-associations', item], text=True,
                                        timeout=8).splitlines()
        candidate = [tuple(s.split('\t')) for s in lines]
        assert original and original == candidate, (suffix, original, candidate)
        assert len(candidate) == (1 if kind == 'parent' else 2)
        print('Matched original Open With order and display names for', suffix)
