import os,subprocess as sp,tempfile,ctypes as c,time
from pathlib import Path
with tempfile.TemporaryDirectory() as tmp:
    env=os.environ.copy()
    env['PATH']=next(v[5:] for v in Path('/proc/'+sp.check_output(['pgrep','-xo','dwm'],text=True).strip()+'/environ').read_text().split('\0') if v.startswith('PATH='))
    env.update(HOME=tmp,DBUS_SESSION_BUS_ADDRESS='unix:path='+tmp+'/none',WCL_SHOT_TIMING='1')
    s=sp.Popen(['Xvfb','-displayfd','1','-screen','0','1280x720x24','-nolisten','tcp'],stdout=sp.PIPE)
    try:
        display=env['DISPLAY']=':'+s.stdout.readline().decode().strip()
        assert display!=os.environ['DISPLAY']
        x=c.CDLL('libX11.so.6'); t=c.CDLL('libXtst.so.6')
        x.XOpenDisplay.restype=c.c_void_p
        d=c.c_void_p(x.XOpenDisplay(display.encode()))
        assert d.value
        root=x.XDefaultRootWindow(d)
        wm=sp.Popen(['/usr/local/bin/dwm'],env=env)
        try:
            time.sleep(.35)
            assert wm.poll() is None
            def color(v):
                x.XSetWindowBackground(d,root,v); x.XClearWindow(d,root); x.XSync(d,0)
            color(0x2357ab)
            k=x.XKeysymToKeycode(d,0xff61)
            assert k
            t.XTestFakeKeyEvent(d,k,1,0);x.XSync(d,0)
            time.sleep(.05)
            color(0x50ac70)
            t.XTestFakeKeyEvent(d,k,0,0);x.XSync(d,0)
            time.sleep(.15)
            t.XTestFakeMotionEvent(d,0,100,100,0)
            t.XTestFakeButtonEvent(d,1,1,0)
            t.XTestFakeMotionEvent(d,0,500,500,0)
            t.XTestFakeButtonEvent(d,1,0,0);x.XSync(d,0)
            time.sleep(.4)
            file,=Path(tmp).glob('Pictures/Screenshots/shot_*.png')
            out=sp.check_output(['magick',str(file),'-format','%wx%h %[pixel:p{80,80}]','info:']).decode()
            print(out)
            assert out=='400x400 srgb(35,87,171)'
            assert sp.check_output(['xclip','-selection','clipboard','-o','-t','image/png'],env=env)==file.read_bytes()
            print('Print -> dwm -> wcl-shot -> original frame + clipboard OK')
        finally:
            wm.terminate();wm.wait()
    finally:
        s.terminate();s.wait()
