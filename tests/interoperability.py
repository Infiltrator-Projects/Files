# SPDX-License-Identifier: GPL-3.0-or-later
import tempfile, zipfile, os, subprocess, pathlib, sys, time, pty, fcntl, termios, struct, select
from pathlib import Path
exe=Path(sys.argv[1]).resolve()
def run(*args,rc=0):
 r=subprocess.run([exe,*args],stdout=subprocess.PIPE,stderr=subprocess.PIPE,timeout=15)
 assert r.returncode==rc,(args,r)
with tempfile.TemporaryDirectory(dir=os.getcwd()) as root:
 os.environ.update(HOME=root,XDG_DATA_HOME=root+'/data',XDG_CONFIG_HOME=root+'/config',XDG_STATE_HOME=root+'/state')
 os.chdir(root)
 Path('test').mkdir()
 content=[b'abacad'*45000,b'one two three',os.urandom(200000),b'',bytes(range(200))*105]
 for level in (0,1,6,9):
  z=Path(f'good{level}.zip')
  with zipfile.ZipFile(z,'w',compression=zipfile.ZIP_DEFLATED,compresslevel=level) as f:
   for i,d in enumerate(content):f.writestr(f'folder/a{i}',d)
  run('--file','extract',str(z),'test')
  for i,d in enumerate(content): assert Path('test',z.stem,'folder',f'a{i}').read_bytes()==d
 Path('good6.zip').rename('input6.zip')
 run('--file','zip','test/good6','.')
 with zipfile.ZipFile('good6.zip') as f:
  assert f.testzip() is None
  for i,d in enumerate(content): assert f.read(f'folder/a{i}')==d
 for i,entry in enumerate(['../escape','/absolute','inside/../escape','dir//x','dir/./x','link','badcrc']):
  with zipfile.ZipFile('fail.zip','w') as f:
   f.writestr('valid','do not publish')
   z=zipfile.ZipInfo(entry)
   if entry=='link': z.external_attr=0o120777<<16
   f.writestr(z,'text marker')
  if entry=='badcrc':
   z=Path('fail.zip')
   z.write_bytes(z.read_bytes().replace(b'text marker',b'fake marker'))
  run('--file','extract','fail.zip','test',rc=1)
  assert not Path('test/fail').exists() and not Path('test/escape').exists() and not list(Path('test').glob('.files-*'))
 print('Passed 20 independent DEFLATE inputs, ZIP reader interoperability and 7 rejected archives',flush=True)
 with zipfile.ZipFile('many.zip','w') as f:
  for i in range(500):f.writestr(str(i)+'x'*170,b'x')
 report=subprocess.check_output([exe,"--archive-list","many.zip"])
 assert report.count(b"[Additional paths omitted]")==1 and b"Members    500" in report and b"Expanded bytes    500" in report
 import tarfile, io
 for ext, mode in (("tar","w"), ("tar.gz","w:gz")):
  name = "data-"+ext.replace(".","-")
  archive = name+"."+ext
  with tarfile.open(archive,mode,format=tarfile.USTAR_FORMAT) as t:
   f=tarfile.TarInfo("inner/word")
   f.size=5
   t.addfile(f,io.BytesIO(b"hello"))
  report=subprocess.check_output([exe,"--archive-list",archive])
  assert b"inner/word" in report and b"Expanded bytes    5" in report
  run("--file","extract",archive,"test")
  assert Path("test",name,"inner/word").read_bytes()==b"hello"
  for member in ("../escape","/absolute","dir/../sneak","badlink"):
   with tarfile.open("broken."+ext,mode,format=tarfile.USTAR_FORMAT) as t:
    t.addfile(tarfile.TarInfo("first"))
    f=tarfile.TarInfo(member)
    if member=="badlink":f.type=tarfile.SYMTYPE;f.linkname="../escape"
    t.addfile(f)
   run("--file","extract","broken."+ext,"test",rc=1)
   assert not Path("test/broken").exists() and not Path("test/escape").exists()
 print("Passed independent TAR and TAR.GZ listings and extraction, refused eight unsafe archives",flush=True)
 with tempfile.TemporaryDirectory(dir='/dev/shm') as tmp:
  Path('item').mkdir()
  Path('item/a').write_bytes(content[2])
  Path('item/link').symlink_to('a')
  if os.stat(tmp).st_dev!=os.stat('.').st_dev:
   run('--file','move','item',tmp)
   assert not Path('item').exists()
   run('--file','move',str(Path(tmp,'item')),'.')
   assert Path('item/a').read_bytes()==content[2] and Path('item/link').readlink()==Path('a')
   assert not Path(tmp,'item').exists()
   print('Passed cross-volume move and return with symbolic link',flush=True)
 run('--pending')
 master,slave=pty.openpty()
 fcntl.ioctl(slave,termios.TIOCSWINSZ,struct.pack('HHHH',35,120,0,0))
 mode=termios.tcgetattr(slave)
 p=subprocess.Popen([exe,'--terminal','item'],stdin=slave,stdout=slave,stderr=subprocess.PIPE)
 def pump(delay):
  result=b''
  end=time.monotonic()+delay
  while time.monotonic()<end:
   if select.select([master],[],[],.01)[0]:
    result+=os.read(master,65536)
  return result
 try:
  data=b''
  deadline=time.monotonic()+8
  while b'FILES' not in data and time.monotonic()<deadline and p.poll() is None:
   data+=pump(.12)
  assert b'FILES' in data and p.poll() is None,(len(data),p.poll())
  os.write(master,b'\x1b[18~terminput\r')
  deadline=time.monotonic()+8
  while not Path('item/terminput').is_dir() and time.monotonic()<deadline:
   pump(.1)
  pump(.3)
  assert Path('item/terminput').is_dir()
  os.write(master,b'\x1b[20~\t\x14\x17\x11')
  deadline=time.monotonic()+10
  while p.poll() is None and time.monotonic()<deadline:
   pump(.1)
  assert p.wait(timeout=5)==0 and not p.stderr.read() and mode==termios.tcgetattr(slave)
  print('Passed terminal create, split, focus, tab, exit, and input mode restoration',flush=True)
 finally:
  if p.poll()==None:p.kill();p.wait()
  os.close(master);os.close(slave)
