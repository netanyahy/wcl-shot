#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/cursorfont.h>
#include <png.h>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>

using namespace std;
using Clock = chrono::steady_clock;
namespace fs = std::filesystem;
extern "C" void pack_rgb(const unsigned char*, unsigned char*, size_t);
struct Rect { int x,y,w,h; };
static int xerr;
static int trap(Display*,XErrorEvent* e){ xerr=e->error_code; return 0; }

static Rect active(Display* d, Window root, Rect screen){
    Window win,child;
    int revert,x,y;
    XGetInputFocus(d,&win,&revert);
    if(win==None || win==PointerRoot || win==root) return screen;
    XWindowAttributes attr{};
    if(!XGetWindowAttributes(d,win,&attr) ||
       !XTranslateCoordinates(d,win,root,0,0,&x,&y,&child))
        throw runtime_error("Active window disappeared");
    int left=max(x,0),top=max(y,0);
    return {left,top,min(screen.w,x+attr.width)-left,min(screen.h,y+attr.height)-top};
}

// The background pixmap is immutable. Restoring the border never samples the live desktop.
static Rect select_area(Display* d,Window root,Pixmap frame,Rect s){
    XSetWindowAttributes a{};
    a.override_redirect=True;
    a.background_pixmap=frame;
    a.event_mask=ButtonPressMask|ButtonReleaseMask|PointerMotionMask|KeyPressMask;
    a.cursor=XCreateFontCursor(d,XC_crosshair);
    Window w=XCreateWindow(d,root,0,0,s.w,s.h,0,CopyFromParent,InputOutput,
        CopyFromParent,CWOverrideRedirect|CWBackPixmap|CWEventMask|CWCursor,&a);
    XMapRaised(d,w);
    if(XGrabPointer(d,w,False,ButtonPressMask|ButtonReleaseMask|PointerMotionMask,
                    GrabModeAsync,GrabModeAsync,None,a.cursor,CurrentTime)!=GrabSuccess)
        throw runtime_error("Cannot grab pointer");
    // dwm may still own the keyboard until Print is released. The frame is already frozen.
    for(int tries=0;;tries++){
        int status=XGrabKeyboard(d,w,False,GrabModeAsync,GrabModeAsync,CurrentTime);
        if(status==GrabSuccess) break;
        if(status!=AlreadyGrabbed || tries==200) throw runtime_error("Cannot grab keyboard");
        this_thread::sleep_for(5ms);
    }
    GC gc=XCreateGC(d,w,0,nullptr);
    XSetForeground(d,gc,WhitePixel(d,DefaultScreen(d)));
    XSetLineAttributes(d,gc,1,LineDoubleDash,CapButt,JoinMiter);
    XSetBackground(d,gc,BlackPixel(d,DefaultScreen(d)));
    Rect r{};
    int x=-1,y=-1;
    auto bounds=[&](int u,int v){
        int l=max(0,min(x,u)),t=max(0,min(y,v));
        return Rect{l,t,min(s.w,max(x,u))-l,min(s.h,max(y,v))-t};
    };
    for(;;){
        XEvent e;
        XNextEvent(d,&e);
        if((e.type==KeyPress && XLookupKeysym(&e.xkey,0)==XK_Escape) ||
           (e.type==ButtonPress && e.xbutton.button==3)) {r={}; break;}
        if(e.type==ButtonPress && e.xbutton.button==1){x=e.xbutton.x; y=e.xbutton.y;}
        if(x<0) continue;
        if(e.type==ButtonRelease && e.xbutton.button==1){
            r=bounds(e.xbutton.x,e.xbutton.y); break;
        }
        if(e.type!=MotionNotify) continue;
        while(XPending(d)){
            XEvent next;
            XPeekEvent(d,&next);
            if(next.type!=MotionNotify) break;
            XNextEvent(d,&e);
        }
        if(r.w>0 && r.h>0){
            XClearArea(d,w,r.x,r.y,r.w,1,False);
            XClearArea(d,w,r.x,r.y+r.h-1,r.w,1,False);
            XClearArea(d,w,r.x,r.y,1,r.h,False);
            XClearArea(d,w,r.x+r.w-1,r.y,1,r.h,False);
        }
        r=bounds(e.xmotion.x,e.xmotion.y);
        if(r.w>0 && r.h>0) XDrawRectangle(d,w,gc,r.x,r.y,r.w-1,r.h-1);
        XFlush(d);
    }
    XUngrabKeyboard(d,CurrentTime);
    XUngrabPointer(d,CurrentTime);
    XDestroyWindow(d,w);
    XFreeCursor(d,a.cursor);
    XFreeGC(d,gc);
    XSync(d,False);
    return r;
}

static void save_png(XImage* im,const string& path){
    int w=im->width,h=im->height;
    vector<unsigned char> rgb(size_t(w)*h*3);
    bool fast=im->bits_per_pixel==32 && im->byte_order==LSBFirst &&
        im->red_mask==0xff0000 && im->green_mask==0xff00 && im->blue_mask==255;
    bool simd=fast && __builtin_cpu_supports("ssse3");
    auto channel=[](unsigned long v,unsigned long mask){
        if(!mask) throw runtime_error("Unsupported X11 visual");
        int shift=__builtin_ctzl(mask);
        return ((v&mask)>>shift)*255/(mask>>shift);
    };
    for(int y=0;y<h;y++){
        auto src=(unsigned char*)im->data+size_t(y)*im->bytes_per_line;
        auto dst=rgb.data()+size_t(y)*w*3;
        int x=0;
        if(simd){pack_rgb(src,dst,w/4); x=w/4*4;}
        for(;x<w;x++){
            if(fast){
                dst[3*x]=src[4*x+2];dst[3*x+1]=src[4*x+1];dst[3*x+2]=src[4*x];
            }else{
                auto p=XGetPixel(im,x,y);
                dst[3*x]=channel(p,im->red_mask);
                dst[3*x+1]=channel(p,im->green_mask);
                dst[3*x+2]=channel(p,im->blue_mask);
            }
        }
    }
    png_image out{};
    out.version=PNG_IMAGE_VERSION;out.width=w;out.height=h;
    out.format=PNG_FORMAT_RGB;out.flags=PNG_IMAGE_FLAG_FAST;
    if(!png_image_write_to_file(&out,path.c_str(),0,rgb.data(),0,nullptr))
        throw runtime_error(out.message);
}

static bool run(vector<string> args){
    vector<char*> argv;
    for(auto& a:args) argv.push_back(a.data());
    argv.push_back(nullptr);
    pid_t pid=fork();
    if(pid==0){
        if(args.front()=="xclip"){
            int fd=open("/dev/null",O_RDWR);
            if(fd>=0){dup2(fd,0);dup2(fd,1);dup2(fd,2);if(fd>2)close(fd);}
        }
        execvp(argv[0],argv.data());
        _exit(127);
    }
    if(pid<0) return false;
    int status;
    while(waitpid(pid,&status,0)<0) if(errno!=EINTR)return false;
    return WIFEXITED(status)&&WEXITSTATUS(status)==0;
}

static string menu(const string& home){
    string theme=home+"/.config/rofi/wcl-shot.rasi";
    if(!fs::exists(theme)) theme="/etc/skel/.config/rofi/wcl-shot.rasi";
    setenv("WCL_THEME",theme.c_str(),1);
    FILE* f=popen(R"(printf '%s\n' '󰩭  Область (буфер + файл)' '󰚀  Красивый скрин области (тень + рамка)' '󰹑  Весь экран' '󱂬  Активное окно' '󰔟  Весь экран (через 3 сек)' | rofi -dmenu -i -no-custom -format i -p Screenshot -theme "$WCL_THEME")","r");
    if(!f) throw runtime_error("rofi unavailable");
    int i=-1;
    if(fscanf(f,"%d",&i)!=1)i=-1;
    int rc=pclose(f);
    if(rc || i<0 || i>=5)return "";
    return vector<string>{"area","pretty","full","window","delay"}[i];
}

struct Temp {
    string path;
    explicit Temp(const string& dir):path(dir+"/.wcl-XXXXXX.png"){
        int fd=mkstemps(path.data(),4);
        if(fd<0)throw runtime_error("Cannot create screenshot");
        close(fd);
    }
    ~Temp(){unlink(path.c_str());}
};

int main(int argc,char** argv) try {
    auto start=Clock::now();
    string mode=argc>1?argv[1]:"menu";
    if(mode=="--version"){puts("wcl-shot 2.0.1");return 0;}
    if(mode!="area"&&mode!="pretty"&&mode!="full"&&mode!="window"&&mode!="delay"&&mode!="menu"){
        fprintf(stderr,"Usage: wcl-shot [menu|area|pretty|full|window|delay]\n");return 1;
    }
    if(!getenv("HOME"))throw runtime_error("HOME missing");
    string home=getenv("HOME");
    unique_ptr<Display,decltype(&XCloseDisplay)> display(XOpenDisplay(nullptr),XCloseDisplay);
    auto d=display.get();
    if(!d)throw runtime_error("Cannot open X11 display");
    XSetErrorHandler(trap);
    Window root=DefaultRootWindow(d);
    Rect screen{0,0,DisplayWidth(d,DefaultScreen(d)),DisplayHeight(d,DefaultScreen(d))};
    GC gc=XCreateGC(d,root,0,nullptr);
    XSetSubwindowMode(d,gc,IncludeInferiors);
    XSetGraphicsExposures(d,gc,False);
    Pixmap frame=XCreatePixmap(d,root,screen.w,screen.h,DefaultDepth(d,DefaultScreen(d)));
    auto freeze=[&]{
        XCopyArea(d,root,frame,gc,0,0,screen.w,screen.h,0,0);
        XSync(d,False);
        if(xerr) throw runtime_error("X11 capture failed");
        if(getenv("WCL_SHOT_TIMING"))
            fprintf(stderr,"frame %.3f ms\n",chrono::duration<double,milli>(Clock::now()-start).count());
    };
    if(mode!="delay") freeze();
    Rect r=screen;
    if(mode=="window"||mode=="menu") r=active(d,root,screen);
    if(mode=="menu") mode=menu(home);
    if(mode.empty())return 0;
    if(mode=="delay"){this_thread::sleep_for(3s);freeze();}
    if(mode!="window")r=screen;
    if(mode=="area"||mode=="pretty") r=select_area(d,root,frame,screen);
    if(r.w<=0||r.h<=0)return 0;
    XImage* im=XGetImage(d,frame,r.x,r.y,r.w,r.h,AllPlanes,ZPixmap);
    if(!im||xerr)throw runtime_error("Cannot read captured frame");
    // XGetImage on a pixmap has no visual masks.
    auto visual=DefaultVisual(d,DefaultScreen(d));
    im->red_mask=visual->red_mask; im->green_mask=visual->green_mask; im->blue_mask=visual->blue_mask;
    display.reset();
    string dir=home+"/Pictures/Screenshots";
    fs::create_directories(dir);
    Temp tmp(dir);
    save_png(im,tmp.path);
    XDestroyImage(im);
    if(mode=="pretty"){
        Temp raw(dir);
        swap(raw.path,tmp.path);
        if(!run({"magick",raw.path,"-alpha","set","(","+clone","-alpha","extract",
          "-draw","fill black polygon 0,0 0,14 14,0 fill white circle 14,14 14,0",
          "(","+clone","-flip",")","-compose","Multiply","-composite",
          "(","+clone","-flop",")","-compose","Multiply","-composite",")",
          "-alpha","off","-compose","CopyOpacity","-composite","(","+clone","-background",
          "#000000","-shadow","65x18+0+10",")","+swap","-compose","Over","-background","none","-layers","merge",
          "+repage","-bordercolor","#252525","-border","28",tmp.path}))
            throw runtime_error("ImageMagick failed");
    }
    char stamp[48];time_t now=time(nullptr);
    strftime(stamp,sizeof stamp,"%Y-%m-%d_%H-%M-%S",localtime(&now));
    string prefix=mode=="area"?"shot":mode=="window"?"win":mode=="pretty"?"pretty":"full";
    string base=dir+"/"+prefix+"_"+stamp, file=base+".png";
    for(unsigned i=1;link(tmp.path.c_str(),file.c_str())!=0;i++){
        if(errno!=EEXIST)throw runtime_error("Cannot publish screenshot");
        file=base+"_"+to_string(i)+".png";
    }
    bool copied=run({"xclip","-selection","clipboard","-t","image/png","-i",file});
    run({"notify-send","-i",file,"wcl-shot",string(copied?"Скопировано и сохранено\n":"Сохранено без копирования\n")+file});
    return 0;
} catch(const exception& e){fprintf(stderr,"wcl-shot: %s\n",e.what());return 1;}
