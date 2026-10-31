#pragma once
#include <libusb.h>
#include <string>
#include <vector>

// Session owns the list (and its device references) and must outlive displays.
class UsbSession {
public:
    UsbSession();
    ~UsbSession();
    UsbSession(const UsbSession&) = delete;
    UsbSession& operator=(const UsbSession&) = delete;
    std::vector<libusb_device*> supported_devices() const;
private:
    libusb_context* context_ = nullptr;
    libusb_device** devices_ = nullptr;
    ssize_t count_ = 0;
};

std::string connection_token(libusb_device* device);

class UltrafineDisplay {
public:
    explicit UltrafineDisplay(libusb_device* device);
    ~UltrafineDisplay();
    UltrafineDisplay(const UltrafineDisplay&) = delete;
    UltrafineDisplay& operator=(const UltrafineDisplay&) = delete;
    UltrafineDisplay(UltrafineDisplay&& other) noexcept;
    UltrafineDisplay& operator=(UltrafineDisplay&&) = delete;
    unsigned get_brightness();
    int get_brightness_level();
    void set_brightness_level(int percent);
    const char* getDisplayName() const noexcept;
    void verify_connection(const std::string& token) const;
private:
    void close() noexcept;
    libusb_device* device_ = nullptr;
    libusb_device_handle* handle_ = nullptr;
    uint16_t product_ = 0;
    bool claimed_ = false;
};
