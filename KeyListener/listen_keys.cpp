#include "KeyActions.h"
#include <cerrno>
#include <csignal>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <iostream>
#include <libevdev/libevdev.h>
#include <memory>
#include <poll.h>
#include <string>
#include <unistd.h>

namespace {
volatile std::sig_atomic_t stopping = 0;
void stop(int) { stopping = 1; }

struct InputDevice {
    int fd = -1;
    libevdev* device = nullptr;
    ~InputDevice() {
        if (device) libevdev_free(device);
        if (fd >= 0) close(fd);
    }
    InputDevice() = default;
    InputDevice(const InputDevice&) = delete;
    InputDevice& operator=(const InputDevice&) = delete;
};

std::unique_ptr<InputDevice> findDevice(const std::string& name) {
    DIR* directory = opendir("/dev/input");
    if (!directory) return nullptr;
    std::unique_ptr<InputDevice> found;
    while (const auto* entry = readdir(directory)) {
        if (std::strncmp(entry->d_name, "event", 5) != 0) continue;
        auto candidate = std::make_unique<InputDevice>();
        const std::string path = std::string("/dev/input/") + entry->d_name;
        candidate->fd = open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (candidate->fd < 0) continue;
        if (libevdev_new_from_fd(candidate->fd, &candidate->device) < 0) continue;
        const char* actual = libevdev_get_name(candidate->device);
        if (actual && name == actual) {
            found = std::move(candidate);
            break;
        }
    }
    closedir(directory);
    return found;
}

void listen(InputDevice& input, const std::string& helper) {
    while (!stopping) {
        input_event event{};
        const int result = libevdev_next_event(input.device, LIBEVDEV_READ_FLAG_NORMAL, &event);
        if (result == LIBEVDEV_READ_STATUS_SYNC) {
            // Reconcile dropped input state without replaying brightness presses.
            int synced;
            do {
                synced = libevdev_next_event(input.device, LIBEVDEV_READ_FLAG_SYNC, &event);
            } while (!stopping && synced == LIBEVDEV_READ_STATUS_SYNC);
            if (synced < 0 && synced != -EAGAIN) return;
        } else if (result == LIBEVDEV_READ_STATUS_SUCCESS) {
            const char action = brightnessAction(event);
            if (action != '\0') {
                const int status = runBrightnessHelper(helper, action, &stopping);
                if (status != 0)
                    std::cerr << "ufctl failed with status " << status << '\n';
            }
        } else if (result == -EAGAIN) {
            pollfd descriptor{input.fd, POLLIN, 0};
            const int ready = poll(&descriptor, 1, -1);
            if (ready < 0 && errno == EINTR) continue;
            if (ready < 0 || (descriptor.revents & (POLLERR | POLLHUP | POLLNVAL))) return;
        } else {
            if (result != -ENODEV)
                std::cerr << "Input read failed: " << std::strerror(-result) << '\n';
            return;
        }
    }
}
}

int main(int argc, char** argv) {
    std::string name = "py-evdev-uinput";
    std::string helper;
    for (int i = 1; i < argc; ++i) {
        const std::string argument = argv[i];
        if (argument == "--help" && argc == 2) {
            std::cout << "Usage: BrightnessKeyListener --helper /absolute/path/ufctl [--device-name NAME]\n"
                         "Optional evdev listener. Default device name: py-evdev-uinput.\n"
                         "No exclusive grab; no automatic permissions or key mappings.\n";
            return 0;
        }
        if ((argument == "--helper" || argument == "--device-name") && i + 1 < argc) {
            (argument == "--helper" ? helper : name) = argv[++i];
        } else {
            std::cerr << "Invalid arguments; use --help.\n";
            return 2;
        }
    }
    if (helper.empty() || helper.front() != '/' || name.empty()) {
        std::cerr << "An absolute --helper path and nonempty device name are required.\n";
        return 2;
    }
    if (access(helper.c_str(), X_OK) != 0) {
        std::cerr << "Helper is not executable: " << helper << '\n';
        return 2;
    }
    struct sigaction handler{};
    handler.sa_handler = stop;
    sigemptyset(&handler.sa_mask);
    sigaction(SIGINT, &handler, nullptr);
    sigaction(SIGTERM, &handler, nullptr);
    bool reportedMissing = false;
    while (!stopping) {
        auto device = findDevice(name);
        if (device) {
            reportedMissing = false;
            listen(*device, helper);
        } else if (!reportedMissing) {
            std::cerr << "Waiting for readable input device: " << name << '\n';
            reportedMissing = true;
        }
        // Hotplug discovery is optional and bounded, never an EAGAIN busy loop.
        if (!stopping) poll(nullptr, 0, 1000);
    }
    return 0;
}
