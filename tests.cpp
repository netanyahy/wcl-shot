#include <X11/Xlib.h>
#include <X11/keysym.h>
#include <X11/extensions/XTest.h>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>

namespace fs = std::filesystem;
using namespace std::chrono_literals;

void check(bool ok, const std::string& msg) {
    if (!ok) throw std::runtime_error(msg);
}

struct Process {
    pid_t pid = -1;
    template<class... Args> void start(const char* cmd, Args... args) {
        pid = fork();
        check(pid >= 0, "fork");
        if (!pid) {
            execlp(cmd, cmd, args..., (char*)nullptr);
            _exit(127);
        }
    }
    void wait() {
        for (int i=0; i<600; ++i) {
            int status;
            if (waitpid(pid, &status, WNOHANG)==pid) {
                pid=-1;
                check(status==0, "child failed");
                return;
            }
            std::this_thread::sleep_for(10ms);
        }
        throw std::runtime_error("timeout");
    }
    ~Process() {
        if (pid>0) { kill(pid,SIGTERM); waitpid(pid,nullptr,0); }
    }
};

struct Sandbox {
    char dir[64]="/tmp/wcl-shot-test-XXXXXX";
    Sandbox() { check(mkdtemp(dir)!=nullptr, "mkdtemp"); }
    ~Sandbox() { std::error_code ec; fs::remove_all(dir,ec); }
};

int main(int argc, char**) try {
    Sandbox tmp;
    fs::path home=tmp.dir;
    auto bin=fs::absolute("wcl-shot");
    fs::create_symlink(bin, home/"wcl-shot");
    for (auto tool: {"notify-send","rofi"}) {
        auto file=home/tool;
        std::ofstream(file) << "#!/bin/sh\n" << (std::string(tool)=="rofi"?"cat >/dev/null; echo 2":"exit 0") << "\n";
        fs::permissions(file,fs::perms::owner_all);
    }
    setenv("HOME",tmp.dir,1);
    setenv("PATH",(home.string()+":"+getenv("PATH")).c_str(),1);
    setenv("DBUS_SESSION_BUS_ADDRESS","unix:path=/nonexistent",1);
    int fd[2];
    check(pipe(fd)==0,"pipe");
    Process server;
    server.start("Xvfb","-displayfd",std::to_string(fd[1]).c_str(),"-screen","0","1280x720x24","-nolisten","tcp");
    close(fd[1]);
    std::string number;
    char c;
    while (read(fd[0],&c,1)==1 && c!='\n') number+=c;
    close(fd[0]);
    check(!number.empty() && number.find_first_not_of("0123456789")==std::string::npos,"Xvfb");
    std::string name=":"+number;
    check(setenv("DISPLAY",name.c_str(),1)==0,"DISPLAY");
    Display* d=XOpenDisplay(name.c_str());
    check(d,"XOpenDisplay");
    Window root=DefaultRootWindow(d);
    auto color=[&](unsigned long rgb) {
        XSetWindowBackground(d,root,rgb);
        XClearWindow(d,root);
        XSync(d,False);
    };
    fs::current_path(home);
    auto shots=home/"Pictures/Screenshots";
    fs::create_directories(shots);
    auto test=[&](std::string mode, std::string expected) {
        color(0x2357ab);
        Process shot;
        bool print=mode=="print";
        int key=XKeysymToKeycode(d,XK_Print);
        if (print) XTestFakeKeyEvent(d,key,True,0);
        else shot.start("wcl-shot",mode.c_str());
        XSync(d,False);
        if (mode=="delay") {
            std::this_thread::sleep_for(150ms);
            color(0x50ac70);
        }
        if (print || mode=="area" || mode=="pretty") {
            std::this_thread::sleep_for(100ms);
            color(0x50ac70);
            if (print) XTestFakeKeyEvent(d,key,False,0);
            XSync(d,False);
            std::this_thread::sleep_for(120ms);
            XTestFakeMotionEvent(d,0,100,100,0);
            int button=expected.empty()?3:1;
            XTestFakeButtonEvent(d,button,True,0);
            XTestFakeMotionEvent(d,0,203,182,0);
            XTestFakeButtonEvent(d,button,False,0);
            XSync(d,False);
        }
        if (print) std::this_thread::sleep_for(450ms);
        else shot.wait();
        if (expected.empty()) {
            check(fs::is_empty(shots),"cancel");
            std::cout<<"cancel OK\n";
            return;
        }
        check(!fs::is_empty(shots),mode+" missing PNG");
        auto file=fs::directory_iterator(shots)->path();
        fs::rename(file,"result.png");
        check(fs::is_empty(shots),"unexpected extra file");
        check(system("magick result.png -format '%wx%h %[pixel:p{80,80}]' info: >pixel")==0,"magick");
        std::string pixel;
        std::getline(std::ifstream("pixel"),pixel);
        check(pixel.find(expected)!=std::string::npos,mode+" "+pixel);
        check(system("timeout 2 xclip -selection clipboard -o -t image/png >clip && cmp clip result.png")==0,"clipboard");
        std::cout<<mode<<" "<<pixel<<" OK\n";
    };
    Process wm;
    if (argc>1) {
        wm.start("dwm");
        std::this_thread::sleep_for(400ms);
        test("print","103x82 srgb(35,87,171)");
    } else {
        test("full","1280x720 srgb(35,87,171)");
        test("menu","1280x720 srgb(35,87,171)");
        test("area","103x82 srgb(35,87,171)");
        test("area","");
        test("pretty","35,87,171");
        test("delay","80,172,112");
        Window win=XCreateSimpleWindow(d,root,100,100,101,110,0,0,0x2357ab);
        XMapWindow(d,win);
        XSetInputFocus(d,win,RevertToNone,CurrentTime);
        XSync(d,False);
        test("window","101x110 srgb(35,87,171)");
    }
    XCloseDisplay(d);
} catch(const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
