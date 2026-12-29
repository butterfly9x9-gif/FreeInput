#include "app/windows_control_pipe.h"
#include <iostream>
#include <stdexcept>
void check(bool ok,const char* message){if(!ok)throw std::runtime_error(message);}
struct Pipe {
    HANDLE read{},write{};
    Pipe(){check(CreatePipe(&read,&write,nullptr,0)!=FALSE,"create pipe");}
    ~Pipe(){CloseHandle(read);CloseHandle(write);}
    void send(const char* s,DWORD count){DWORD n{};check(WriteFile(write,s,count,&n,nullptr)&&n==count,"write pipe");}
};
int main(){try{
    Pipe p;mapper::app::WindowsControlPipe control(p.read);DWORD error{};std::vector<char> commands;
    p.send("C",1);check(control.poll(commands,error)==mapper::app::WindowsControlPipe::Result::Ready&&commands.empty(),"partial command must wait for newline");
    p.send("\r\nc\nQ\n",6);check(control.poll(commands,error)==mapper::app::WindowsControlPipe::Result::Ready,"calibration and quit accepted");
    check(commands==std::vector<char>{'C','c','Q'},"ordered command delivery");
    commands.clear();p.send("P\nR\n",4);check(control.poll(commands,error)==mapper::app::WindowsControlPipe::Result::Ready&&commands==std::vector<char>{'P','R'},"pause and hot apply ordered");
    p.send("X\n",2);commands.clear();check(control.poll(commands,error)==mapper::app::WindowsControlPipe::Result::Invalid,"unknown command rejected");
    std::cout<<"Redirected calibration control PASS\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
