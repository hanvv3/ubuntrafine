#include "FakeUsb.h"
#include <libudev.h>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <stdexcept>
namespace fake {
std::vector<Device> devices;
std::vector<std::string> trace;
int init_result,open_result,detach_result,claim_result,get_result,set_result,raw,init_count,writes;
bool terminate_on_get, reconnect_on_open, reconnect_on_get;
void reset() { devices={Device{}}; trace.clear(); init_result=open_result=detach_result=claim_result=init_count=writes=0; get_result=2; set_result=6; raw=27000; terminate_on_get=reconnect_on_open=reconnect_on_get=false; }
Device& device(libusb_device* d) { return devices.at(reinterpret_cast<std::size_t>(d)-1); }
}
extern "C" {
int libusb_init(libusb_context** ctx) { ++fake::init_count; *ctx=reinterpret_cast<libusb_context*>(42); fake::trace.push_back("init"); return fake::init_result; }
void libusb_exit(libusb_context* ctx) { if(ctx!=reinterpret_cast<libusb_context*>(42)) std::abort(); fake::trace.push_back("exit"); }
ssize_t libusb_get_device_list(libusb_context*,libusb_device*** list) { *list=new libusb_device*[fake::devices.size()+1]{}; for(std::size_t i=0;i<fake::devices.size();++i)(*list)[i]=reinterpret_cast<libusb_device*>(i+1); return static_cast<ssize_t>(fake::devices.size()); }
void libusb_free_device_list(libusb_device** list,int) { fake::trace.push_back("free-list"); delete[] list; }
libusb_device* libusb_ref_device(libusb_device* d) { fake::trace.push_back("ref"); return d; }
void libusb_unref_device(libusb_device*) { fake::trace.push_back("unref"); }
int libusb_get_device_descriptor(libusb_device* d,libusb_device_descriptor* desc) { auto& dev=fake::device(d); std::memset(desc,0,sizeof(*desc)); desc->idVendor=dev.vendor; desc->idProduct=dev.product; return dev.descriptor; }
int libusb_open(libusb_device* d,libusb_device_handle** handle) { if(fake::open_result<0)return fake::open_result; *handle=reinterpret_cast<libusb_device_handle*>(d); fake::trace.push_back("open"); if(fake::reconnect_on_open) fake::devices[0].generation="777777"; return 0; }
int libusb_set_auto_detach_kernel_driver(libusb_device_handle*,int enable) { if(enable!=1)std::abort(); return fake::detach_result; }
int libusb_claim_interface(libusb_device_handle*,int iface) { if(iface!=1)std::abort(); if(!fake::claim_result)fake::trace.push_back("claim"); return fake::claim_result; }
int libusb_release_interface(libusb_device_handle*,int iface) { if(iface!=1)std::abort(); fake::trace.push_back("release"); return 0; }
void libusb_close(libusb_device_handle*) { fake::trace.push_back("close"); }
uint8_t libusb_get_bus_number(libusb_device*) { return 1; }
uint8_t libusb_get_device_address(libusb_device* d) { return fake::device(d).address; }
int libusb_get_port_numbers(libusb_device*,uint8_t* ports,int count) { if(count<2)std::abort(); ports[0]=2; ports[1]=4; return 2; }
int libusb_control_transfer(libusb_device_handle*,uint8_t type,uint8_t request,uint16_t value,uint16_t iface,unsigned char* data,uint16_t length,unsigned int timeout) {
 if(iface!=1 || value!=0x300 || timeout==0 || timeout>1000)std::abort();
 if(type==0xa1 && request==1 && length==8) { if(fake::terminate_on_get)std::raise(SIGTERM); if(fake::reconnect_on_get)fake::devices[0].generation="888888"; data[0]=fake::raw&255; data[1]=(fake::raw>>8)&255; return fake::get_result; }
 if(type==0x21 && request==9 && length==6) { ++fake::writes; if(std::any_of(data+2,data+6,[](unsigned char c){return c!=0;}))std::abort(); fake::raw=data[0]+(data[1]<<8); return fake::set_result; }
 std::abort();
}
struct udev* udev_new() { return reinterpret_cast<udev*>(1); }
struct udev* udev_unref(struct udev*) { return nullptr; }
struct udev_device* udev_device_new_from_subsystem_sysname(struct udev*,const char* subsystem,const char* sysname) { if(std::string(subsystem)!="usb" || std::string(sysname)!="1-2.4")std::abort(); return reinterpret_cast<udev_device*>(1); }
struct udev_device* udev_device_unref(struct udev_device*) { return nullptr; }
const char* udev_device_get_syspath(struct udev_device*) { return "/sys/devices/pci0000:00/usb1/1-2/1-2.4"; }
const char* udev_device_get_sysattr_value(struct udev_device*,const char* key) { if(std::string(key)=="busnum")return "1"; if(std::string(key)=="devnum") { static std::string address; address=std::to_string(fake::devices[0].address); return address.c_str(); } if(std::string(key)=="idVendor")return "043e"; if(std::string(key)=="idProduct")return "9a70"; if(std::string(key)=="serial")return fake::devices[0].serial.c_str(); return nullptr; }
const char* udev_device_get_property_value(struct udev_device*,const char* key) { if(std::string(key)=="USEC_INITIALIZED")return fake::devices[0].generation.empty()?nullptr:fake::devices[0].generation.c_str(); return nullptr; }
}
