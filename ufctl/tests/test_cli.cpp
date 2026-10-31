#include "TestSupport.h"
#include <fcntl.h>
#include <sys/file.h>
int main() { try {
 Runtime runtime;
 fake::reset(); check(run({"--help"}).code==0,"help failed"); check(run({}).code==0,"no-argument help failed"); check(fake::init_count==0,"help touched USB");
 for(auto args : {std::initializer_list<const char*>{"wat"},{"--help","extra"},{"set"},{"set","-1"},{"set","101"},{"set","256"},{"set","9999999999999999999999999"},{"set","10x"},{"set","+5"},{"set"," 5"},{"get","-1"},{"get","0x"},{"get","--raw","0"},{"probe"},{"probe","--raw","--connection","x"},{"get","--connection","x"},{"set","20","--connection",""},{"+","4"},{"--set-brightness","40"},{"get","--raw","--raw"}}) { fake::reset(); failed(run(args),2); check(fake::init_count==0,"invalid arguments touched USB"); }
 for(auto command : {"get","--get-brightness"}) { fake::reset(); check(run({command}).out=="0\t27MD5KL\tbrightness: 50\n","human get format"); check(run({command,"0"}).code==0,"indexed get"); failed(run({command,"1"}),2); }
 fake::reset(); check(run({"get","--raw"}).out=="50\n","raw output");
 for(auto value : {"0","100"}) { fake::reset(); auto r=run({"set",value}); check(r.code==0 && r.out.empty(),"set boundary failed"); check(fake::raw==(std::string(value)=="0"?0:54000),"set scale"); }
 for(auto command : {"set","--set-brightness"}) { fake::reset(); check(run({command,"0","25"}).code==0 && fake::raw==13500,"indexed set alias"); failed(run({command,"-1","25"}),2); failed(run({command,"1","25"}),2); }
 for(auto command : {"+","--brighten"}) { fake::reset(); check(run({command}).code==0 && fake::raw==29700,"brighten alias"); fake::raw=54000; check(run({command}).code==0 && fake::raw==54000,"brighten clamp"); }
 for(auto command : {"-","--dim"}) { fake::reset(); check(run({command}).code==0 && fake::raw==24300,"dim alias"); fake::raw=0; check(run({command}).code==0 && fake::raw==0,"dim clamp"); }
 fake::reset(); fake::devices.clear(); failed(run({"get","--raw"}),3); failed(run({"get"}),3);
 fake::reset(); fake::devices.push_back(fake::Device{}); for(auto args : {std::initializer_list<const char*>{"get","--raw"},{"probe","--raw"},{"set","30"},{"+"},{"-"}})failed(run(args),7); check(run({"get"}).code==0,"human list should support multiple displays"); check(run({"set","1","30"}).code==0,"explicit second display");
 fake::reset(); auto probe=run({"probe","--raw"}); check(probe.code==0 && probe.out.rfind("50\tuf1-",0)==0,"probe output/token"); auto token=probe.out.substr(3); token.pop_back(); check(run({"get","--raw","--connection",token.c_str()}).out=="50\n","protected get"); check(run({"set","37","--connection",token.c_str()}).code==0,"protected set");
 fake::devices[0].generation="999999"; failed(run({"set","37","--connection",token.c_str()}),8); check(fake::writes==1,"stale generation wrote to device"); fake::devices[0].generation="123456"; fake::devices[0].serial="OTHER"; failed(run({"set","37","--connection",token.c_str()}),8);
 fake::reset(); fake::reconnect_on_open=true; failed(run({"set","37","--connection",token.c_str()}),8); check(fake::writes==0,"open race wrote across generation");
 fake::reset(); fake::reconnect_on_get=true; failed(run({"get","--raw","--connection",token.c_str()}),8);
 fake::reset(); fake::devices.push_back(fake::Device{}); failed(run({"set","37","--connection",token.c_str()}),8); check(fake::writes==0,"ambiguous identity wrote");
 fake::reset(); fake::devices[0].address=9; failed(run({"set","37","--connection",token.c_str()}),8); check(fake::writes==0,"changed address wrote");
 fake::reset(); fake::devices[0].generation="0"; failed(run({"probe","--raw"}),8);
 fake::reset(); fake::devices[0].generation.clear(); failed(run({"probe","--raw"}),8); failed(run({"set","10","--connection",token.c_str()}),8); check(fake::writes==0,"untrusted token wrote");
 fake::reset(); std::string lock=runtime.path+"/ubuntrafine-usb.lock"; int fd=open(lock.c_str(),O_RDWR); check(fd>=0,"open lock"); check(flock(fd,LOCK_EX|LOCK_NB)==0,"hold lock"); failed(run({"+"}),5); check(fake::init_count==0,"contended lock touched USB"); close(fd);
 unlink(lock.c_str()); check(symlink("/dev/null",lock.c_str())==0,"symlink setup"); failed(run({"get","--raw"}),5); unlink(lock.c_str());
 mode_t previous_mask=umask(0777); check(run({"get","--raw"}).code==0,"private umask blocked command"); umask(previous_mask); struct stat lock_info{}; check(stat(lock.c_str(),&lock_info)==0 && (lock_info.st_mode&0777)==0600,"lock must have mode 0600");
 chmod(runtime.path.c_str(),0777); failed(run({"set","30"}),5); chmod(runtime.path.c_str(),0700);
 fake::reset(); fake::terminate_on_get=true; failed(run({"+"}),6); check(fake::writes==0,"termination continued read-modify-write"); check(fake::trace.back()=="exit","termination leaked context");
 std::cout<<"CLI contract tests passed\n";
 } catch(const std::exception& e) { std::cerr<<"FAIL: "<<e.what()<<'\n'; return 1; } }
