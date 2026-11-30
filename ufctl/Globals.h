#pragma once
#include <stdexcept>
#include <string>
#include <cstdint>
namespace ufctl {
inline constexpr uint16_t vendor = 0x043e;
inline const char* model(uint16_t product) {
    switch (product) {
    case 0x9a63: return "24MD4KL";
    case 0x9a70: return "27MD5KL";
    case 0x9a40: return "27MD5KA";
    default: return nullptr;
    }
}
class Error : public std::runtime_error {
public:
    Error(int exit_status, const std::string& message) : std::runtime_error(message), status(exit_status) {}
    int status;
};
void check_cancelled();
void check_usb(int result, const char* operation);
}
