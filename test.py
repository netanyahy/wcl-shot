import os,tempfile,subprocess as sp,time,ctypes as c,glob,pathlib
from pathlib import Path
with tempfile.TemporaryDirectory() as tmp:
 os.environ.update(HOME=tmp,PATH=tmp+':'+os.environ['PATH'],WCL_SHOT_TIMING='1')
 for name,cmd in [('notify-send','exit 0'),('rofi','cat >/dev/null; echo 2')]:
  f=Path(tmp)/name;f.write_text('#!/bin/sh\n'+cmd+'\n');f.chmod(0o755)
 server=sp.Popen(['Xvfb','-displayfd','1','-screen','0','1280x720x24','-nolisten','tcp'],stdout=sp.PIPE)
 try:
  os.environ['DISPLAY']=':'+server.stdout.readline().decode().strip()
  x=c.CDLL('libX11.so.6');t=c.CDLL('libXtst.so.6')
  x.XOpenDisplay.restype=c.c_void_p
  d=c.c_void_p(x.XOpenDisplay(None));root=x.XDefaultRootWindow(d)
  def color(v):
   x.XSetWindowBackground(d,root,v);x.XClearWindow(d,root);x.XSync(d,0)
  def files():return set(Path(tmp).glob('Pictures/Screenshots/*.png'))
  def test(mode,expected,action=None):
   before=files();color(0x2357ab)
   p=sp.Popen(['./wcl-shot',mode],stderr=sp.PIPE)
   if action=='delay':
    time.sleep(.2);color(0x50ac70)
   print(mode,p.stderr.readline().decode().strip(),flush=True)
   if action in ('drag','cancel'):
    time.sleep(.12);color(0x50ac70)
    if action=='drag':
     t.XTestFakeMotionEvent(d,0,10,20,0)
     t.XTestFakeButtonEvent(d,1,1,0)
     t.XTestFakeMotionEvent(d,0,113,102,0)
     t.XTestFakeButtonEvent(d,1,0,0)
    else:
     t.XTestFakeButtonEvent(d,3,1,0);t.XTestFakeButtonEvent(d,3,0,0)
    x.XSync(d,0)
   assert p.wait(timeout=6)==0,p.stderr.readline()
   new=files()-before
   if action=='cancel':assert not new;return
   file,=new
   out=sp.check_output(['magick',str(file),'-format','%wx%h %[pixel:p{80,80}]','info:']).decode()
   print(out,flush=True)
   assert expected in out
   assert sp.check_output(['xclip','-selection','clipboard','-o','-t','image/png'])==file.read_bytes()
  test('full','35,87,171');test('full','35,87,171')
  test('menu','35,87,171')
  test('area','103x82 srgb(35,87,171)','drag')
  test('area','','cancel')
  test('pretty','35,87,171','drag')
  test('delay','80,172,112','delay')
  win=x.XCreateSimpleWindow(d,root,100,100,101,110,0,0,0x2357ab)
  x.XMapWindow(d,win);x.XSetInputFocus(d,win,1,0);x.XSync(d,0)
  test('window','101x110 srgb(35,87,171)')
 finally:
  server.terminate();server.wait()
