#include "TestSupport.h"
#include "UltrafineDisplay.h"
#include <algorithm>
#include <type_traits>
static_assert(!std::is_copy_constructible_v<UltrafineDisplay>);
static_assert(std::is_nothrow_move_constructible_v<UltrafineDisplay>);
int main() { try {
 Runtime runtime;
 fake::reset(); fake::devices[0].vendor=0x1234; failed(run({"get","--raw"}),3); check(fake::writes==0,"foreign vendor accepted");
 fake::reset(); fake::devices[0].descriptor=LIBUSB_ERROR_IO; failed(run({"get","--raw"}),6);
 for(auto code : {LIBUSB_ERROR_ACCESS,LIBUSB_ERROR_BUSY,LIBUSB_ERROR_NO_DEVICE,LIBUSB_ERROR_IO}) { fake::reset(); fake::open_result=code; failed(run({"get","--raw"}), code==LIBUSB_ERROR_ACCESS?4:code==LIBUSB_ERROR_BUSY?5:code==LIBUSB_ERROR_NO_DEVICE?3:6); check(fake::trace.back()=="exit","open failure leaked context"); }
 fake::reset(); fake::claim_result=LIBUSB_ERROR_BUSY; failed(run({"get","--raw"}),5); check(std::count(fake::trace.begin(),fake::trace.end(),"close")==1,"claim failure leaked handle"); check(std::count(fake::trace.begin(),fake::trace.end(),"release")==0,"released unclaimed interface");
 fake::reset(); fake::detach_result=LIBUSB_ERROR_IO; failed(run({"get","--raw"}),6); check(std::count(fake::trace.begin(),fake::trace.end(),"close")==1,"detach failure leaked handle");
 for(int count : std::initializer_list<int>{0,1,LIBUSB_ERROR_TIMEOUT,LIBUSB_ERROR_NO_DEVICE,LIBUSB_ERROR_ACCESS}) { fake::reset(); fake::get_result=count; failed(run({"get","--raw"}),count==LIBUSB_ERROR_NO_DEVICE?3:count==LIBUSB_ERROR_ACCESS?4:6); }
 for(auto count : {2,6,8}) { fake::reset(); fake::get_result=count; check(run({"get","--raw"}).out=="50\n","valid short report rejected"); }
 fake::reset(); fake::raw=65535; failed(run({"get","--raw"}),6);
 for(int count : std::initializer_list<int>{0,1,5,LIBUSB_ERROR_TIMEOUT,LIBUSB_ERROR_NO_DEVICE}) { fake::reset(); fake::set_result=count; failed(run({"set","20"}),count==LIBUSB_ERROR_NO_DEVICE?3:6); }
 fake::reset(); { UsbSession session; auto devices=session.supported_devices(); { UltrafineDisplay first(devices.at(0)); UltrafineDisplay second(std::move(first)); check(second.get_brightness()==27000,"moved handle unusable"); } }
 check(std::count(fake::trace.begin(),fake::trace.end(),"release")==1,"move double release"); check(std::count(fake::trace.begin(),fake::trace.end(),"close")==1,"move double close");
 auto pos=[&](const char* value){return std::find(fake::trace.begin(),fake::trace.end(),value);}; check(pos("release")<pos("close") && pos("close")<pos("unref") && pos("unref")<pos("free-list") && pos("free-list")<pos("exit"),"resource cleanup order");
 std::cout<<"USB boundary tests passed\n";
 } catch(const std::exception& e) { std::cerr<<"FAIL: "<<e.what()<<'\n'; return 1; } }
