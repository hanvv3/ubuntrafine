#include "UltrafineDisplay.h"
#include "Globals.h"
#include <libudev.h>
#include <charconv>
#include <memory>
#include <utility>

namespace ufctl {
void check_usb(int result, const char* operation) {
    if (result >= 0) return;
    int status = 6;
    if (result == LIBUSB_ERROR_NO_DEVICE) status = 3;
    else if (result == LIBUSB_ERROR_ACCESS) status = 4;
    else if (result == LIBUSB_ERROR_BUSY) status = 5;
    throw Error(status, std::string(operation) + ": " + libusb_error_name(result));
}
}

UsbSession::UsbSession() {
    ufctl::check_cancelled();
    ufctl::check_usb(libusb_init(&context_), "USB initialization failed");
    try {
        count_ = libusb_get_device_list(context_, &devices_);
        ufctl::check_usb(static_cast<int>(count_), "USB enumeration failed");
        ufctl::check_cancelled();
    } catch (...) {
        if (devices_) libusb_free_device_list(devices_, 1);
        libusb_exit(context_);
        throw;
    }
}
UsbSession::~UsbSession() {
    if (devices_) libusb_free_device_list(devices_, 1);
    if (context_) libusb_exit(context_);
}
std::vector<libusb_device*> UsbSession::supported_devices() const {
    std::vector<libusb_device*> supported;
    for (ssize_t i = 0; i < count_; ++i) {
        ufctl::check_cancelled();
        libusb_device_descriptor descriptor{};
        ufctl::check_usb(libusb_get_device_descriptor(devices_[i], &descriptor), "USB descriptor failed");
        if (descriptor.idVendor == ufctl::vendor && ufctl::model(descriptor.idProduct))
            supported.push_back(devices_[i]);
    }
    return supported;
}

namespace {
unsigned attribute_number(udev_device* device, const char* key, int base = 10) {
    const char* text = udev_device_get_sysattr_value(device, key);
    unsigned result = 0;
    if (!text) throw ufctl::Error(8, "Missing USB connection identity");
    std::string value(text);
    auto parsed = std::from_chars(value.data(), value.data() + value.size(), result, base);
    if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size())
        throw ufctl::Error(8, "Invalid USB connection identity");
    return result;
}
}
std::string connection_token(libusb_device* device) {
    ufctl::check_cancelled();
    libusb_device_descriptor descriptor{};
    ufctl::check_usb(libusb_get_device_descriptor(device, &descriptor), "USB descriptor failed");
    const auto bus = libusb_get_bus_number(device);
    const auto address = libusb_get_device_address(device);
    uint8_t ports[8]{};
    int count = libusb_get_port_numbers(device, ports, 8);
    if (count <= 0 || count > 8) throw ufctl::Error(8, "USB physical path is unavailable");
    std::string path = std::to_string(bus) + "-";
    for (int i = 0; i < count; ++i) {
        if (i) path += ".";
        path += std::to_string(ports[i]);
    }
    std::unique_ptr<udev, decltype(&udev_unref)> context(udev_new(), &udev_unref);
    if (!context) throw ufctl::Error(8, "udev connection identity unavailable");
    std::unique_ptr<udev_device, decltype(&udev_device_unref)> current(
        udev_device_new_from_subsystem_sysname(context.get(), "usb", path.c_str()), &udev_device_unref);
    if (!current) throw ufctl::Error(8, "USB connection is no longer present");
    auto* d = current.get();
    if (attribute_number(d, "busnum") != bus || attribute_number(d, "devnum") != address ||
        attribute_number(d, "idVendor", 16) != descriptor.idVendor ||
        attribute_number(d, "idProduct", 16) != descriptor.idProduct)
        throw ufctl::Error(8, "USB connection changed");
    const char* generation = udev_device_get_property_value(d, "USEC_INITIALIZED");
    const char* syspath = udev_device_get_syspath(d);
    const char* serial = udev_device_get_sysattr_value(d, "serial");
    if (!generation || !*generation || !syspath || !*syspath)
        throw ufctl::Error(8, "Trusted USB connection generation unavailable");
    uint64_t timestamp = 0;
    std::string epoch(generation);
    auto parsed = std::from_chars(epoch.data(), epoch.data()+epoch.size(), timestamp);
    if (parsed.ec != std::errc{} || parsed.ptr != epoch.data()+epoch.size() || timestamp == 0)
        throw ufctl::Error(8, "Invalid USB connection generation");
    std::string identity;
    for (const auto& field : {std::to_string(descriptor.idVendor), std::to_string(descriptor.idProduct),
                             std::string(syspath), path, serial ? std::string(serial) : std::string(),
                             std::to_string(bus), std::to_string(address), epoch}) {
        identity += std::to_string(field.size()) + ":" + field;
    }
    std::string token = "uf1-";
    constexpr char hex[] = "0123456789abcdef";
    for (unsigned char byte : identity) {
        token += hex[byte >> 4]; token += hex[byte & 15];
    }
    if (token.size() > 1024) throw ufctl::Error(8, "USB connection identity is too long");
    return token;
}

UltrafineDisplay::UltrafineDisplay(libusb_device* device) : device_(libusb_ref_device(device)) {
    try {
        ufctl::check_cancelled();
        libusb_device_descriptor descriptor{};
        ufctl::check_usb(libusb_get_device_descriptor(device_, &descriptor), "USB descriptor failed");
        if (descriptor.idVendor != ufctl::vendor || !ufctl::model(descriptor.idProduct))
            throw ufctl::Error(3, "Unsupported USB device");
        product_ = descriptor.idProduct;
        ufctl::check_usb(libusb_open(device_, &handle_), "USB open failed");
        ufctl::check_usb(libusb_set_auto_detach_kernel_driver(handle_, 1), "USB auto-detach failed");
        ufctl::check_cancelled();
        ufctl::check_usb(libusb_claim_interface(handle_, 1), "USB interface claim failed");
        claimed_ = true;
    } catch (...) { close(); throw; }
}
UltrafineDisplay::UltrafineDisplay(UltrafineDisplay&& other) noexcept
    : device_(std::exchange(other.device_, nullptr)), handle_(std::exchange(other.handle_, nullptr)),
      product_(other.product_), claimed_(std::exchange(other.claimed_, false)) {}
UltrafineDisplay::~UltrafineDisplay() { close(); }
void UltrafineDisplay::close() noexcept {
    if (claimed_) libusb_release_interface(handle_, 1);
    if (handle_) libusb_close(handle_);
    if (device_) libusb_unref_device(device_);
    claimed_ = false; handle_ = nullptr; device_ = nullptr;
}
void UltrafineDisplay::verify_connection(const std::string& token) const {
    if (connection_token(device_) != token) throw ufctl::Error(8, "USB connection token does not match");
}
unsigned UltrafineDisplay::get_brightness() {
    ufctl::check_cancelled();
    unsigned char data[8]{};
    int result = libusb_control_transfer(handle_, 0xa1, 1, 0x300, 1, data, sizeof(data), 1000);
    ufctl::check_usb(result, "Brightness read failed");
    ufctl::check_cancelled();
    if (result < 2 || result > 8) throw ufctl::Error(6, "Incomplete brightness report");
    unsigned value = data[0] | (unsigned(data[1]) << 8);
    if (value > 54000) throw ufctl::Error(6, "Brightness report exceeds supported scale");
    return value;
}
int UltrafineDisplay::get_brightness_level() { return static_cast<int>(get_brightness() * 100 / 54000); }
void UltrafineDisplay::set_brightness_level(int percent) {
    if (percent < 0 || percent > 100) throw ufctl::Error(2, "Brightness must be 0..100");
    ufctl::check_cancelled();
    unsigned value = static_cast<unsigned>(percent) * 54000 / 100;
    unsigned char data[6] = {static_cast<unsigned char>(value & 255), static_cast<unsigned char>(value >> 8), 0, 0, 0, 0};
    int result = libusb_control_transfer(handle_, 0x21, 9, 0x300, 1, data, sizeof(data), 1000);
    ufctl::check_usb(result, "Brightness write failed");
    ufctl::check_cancelled();
    if (result != 6) throw ufctl::Error(6, "Incomplete brightness write");
}
const char* UltrafineDisplay::getDisplayName() const noexcept { return ufctl::model(product_); }
