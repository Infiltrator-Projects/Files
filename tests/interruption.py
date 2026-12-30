# SPDX-License-Identifier: GPL-3.0-or-later
"""Exercise the production program in isolated directories. No user data is read."""
import os
import signal
import resource
import subprocess
import sys
import tempfile
import time
from pathlib import Path

exe = Path(sys.argv[1]).resolve(strict=True)

def run(*args, code=0):
    proc = subprocess.run([exe, *args], capture_output=True, timeout=60)
    if proc.returncode != code:
        raise AssertionError((args, proc.returncode, proc.stderr[:500]))
    return proc

def transfer(action, operation='copy', sink=Path('sink')):
    # Stop only this test's own child, after it has entered the private stage.
    start = time.monotonic()
    proc = subprocess.Popen([exe, '--file', operation, 'source', sink],
                            stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    try:
        while not list(sink.glob('.files-*')):
            if time.monotonic() - start > 10 or proc.poll() is not None:
                raise AssertionError('staging window missed')
            time.sleep(0.0002)
        proc.send_signal(signal.SIGSTOP)
        _, status = os.waitpid(proc.pid, os.WUNTRACED)
        assert os.WIFSTOPPED(status)
        assert not (sink/'source').exists()
        if action == 'kill':
            proc.kill()
            proc.communicate(timeout=10)
            assert proc.returncode == -signal.SIGKILL
            pending = run('--pending', code=2).stdout
            assert b'\t'+operation.encode()+b'\t' in pending and os.fsencode((sink/'source').absolute()) in pending
            stage, = sink.glob('.files-*')
            assert b'check='+os.fsencode(stage.absolute()) in pending
            assert run('--pending', code=2).stdout == pending
            assert not (sink/'source').exists()
        else:
            old = Path(action)
            old.rename('held')
            old.symlink_to('decoy')
            proc.send_signal(signal.SIGCONT)
            proc.communicate(timeout=60)
            assert proc.returncode == 1 and not any(Path('decoy').iterdir())
            old.unlink()
            Path('held').rename(old)
            assert not any(Path('sink').iterdir())
            run('--pending')
        assert len(list(Path('source').iterdir())) == 512
        print('Passed staged', operation, 'with', action, 'interruption', flush=True)
    finally:
        if proc.poll() is None:
            proc.kill()
            proc.wait()

with tempfile.TemporaryDirectory(dir=os.getcwd()) as root:
    os.environ.update(HOME=root, XDG_STATE_HOME=root+'/state', XDG_DATA_HOME=root+'/data',
                      XDG_CONFIG_HOME=root+'/config')
    os.chdir(root)
    for folder in ('source', 'sink', 'decoy', 'huge', 'output'):
        Path(folder).mkdir()
    for i in range(512):
        Path('source', str(i)).write_bytes(b'content' * 2048)
    first = Path('source/1')
    first.chmod(0)
    try:
        if os.getuid():
            run('--file', 'copy', first, 'sink', code=1)
            assert not any(Path('sink').iterdir())
    finally:
        first.chmod(0o600)
    boundary = 'a' * 253 + 'é'
    run('--file', 'new-file', boundary)
    run('--file', 'new-file', boundary+'x', code=1)
    assert Path(boundary).stat().st_size == 0
    deep = Path('huge')
    while len(os.fsencode(deep.absolute())) < 3800:
        deep /= 'b' * 190
        deep.mkdir()
    run('--file', 'new-file', deep/'deep')
    assert (deep/'deep').exists()
    run('--file', 'new-file', deep/('c'*254)/('d'*254), code=1)
    size = 5 * 1024**3 + 17
    with open('large', 'wb') as f:
        f.seek(size - 1)
        f.write(b'Z')
    run('--file', 'copy', 'large', 'output')
    assert Path('output/large').stat().st_size == size
    assert Path('output/large').stat().st_blocks < 8192
    with open('output/large', 'rb') as f:
        f.seek(size-2)
        assert f.read() == b'\0Z'
    print('Passed permission, path, UTF-8 and sparse 5 GiB tests', flush=True)
    if '--large' in sys.argv:
        Path('many').mkdir()
        directory = os.open("many", os.O_RDONLY | os.O_DIRECTORY)
        try:
            for i in range(1000000):
                os.close(os.open(str(i), os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600,
                                 dir_fd=directory))
        finally:
            os.close(directory)
        result = run('--list', 'many', code=1)
        assert result.stdout.count(b'\n') == 100000
        assert b'Incomplete listing' in result.stderr
        def limit():
            resource.setrlimit(resource.RLIMIT_AS, (256 << 20, 256 << 20))
        subprocess.run([exe.with_name("driver"), "--large-ui", Path("many").absolute()],
                       timeout=75, preexec_fn=limit, check=True)
        print('Passed million-entry directory under a 256 MiB virtual address space limit', flush=True)
    for scenario in ('source', 'sink', 'kill'):
        transfer(scenario)

    for temp in ('/dev/shm','/tmp'):
        if Path(temp).is_dir() and Path(temp).stat().st_dev != Path.cwd().stat().st_dev:
            with tempfile.TemporaryDirectory(dir=temp) as other:
                transfer('kill','move',Path(other))
            break
    else:
        raise AssertionError("Need a second device for interrupted cross-volume move")
