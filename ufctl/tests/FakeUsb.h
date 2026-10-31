#pragma once
#include <libusb.h>
#include <string>
#include <vector>
namespace fake {
struct Device { unsigned short vendor=0x043e, product=0x9a70; int descriptor=0; unsigned char address=3; std::string generation="123456", serial="MONITOR-A"; };
extern std::vector<Device> devices;
extern std::vector<std::string> trace;
extern int init_result, open_result, detach_result, claim_result, get_result, set_result, raw, init_count, writes;
extern bool terminate_on_get, reconnect_on_open, reconnect_on_get;
void reset();
}
