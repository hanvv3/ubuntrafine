#include "CLIHandler.h"
#include "UltrafineDisplay.h"
#include "Globals.h"
#include <algorithm>
#include <charconv>
#include <csignal>
#include <fcntl.h>
#include <optional>
#include <ostream>
#include <sstream>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#include <cstdlib>
#include <utility>

namespace {
volatile std::sig_atomic_t terminated = 0;
void terminate_handler(int) { terminated = 1; }
class SignalScope {
public:
    SignalScope() {
        terminated = 0;
        struct sigaction action{};
        action.sa_handler = terminate_handler;
        sigemptyset(&action.sa_mask);
        if (sigaction(SIGTERM, &action, &previous_) < 0)
            throw ufctl::Error(6, "Unable to install termination handler");
    }
    ~SignalScope() { sigaction(SIGTERM, &previous_, nullptr); }
private:
    struct sigaction previous_{};
};
class RuntimeLock {
public:
    RuntimeLock() {
        const char* runtime = std::getenv("XDG_RUNTIME_DIR");
        if (!runtime || runtime[0] != '/') throw ufctl::Error(5, "XDG_RUNTIME_DIR must name a private runtime directory");
        int dir = open(runtime, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        if (dir < 0) throw ufctl::Error(5, "Cannot open runtime directory");
        struct stat info{};
        if (fstat(dir, &info) < 0 || info.st_uid != geteuid() || (info.st_mode & 0077)) {
            close(dir); throw ufctl::Error(5, "Runtime directory must be owned by this user and private");
        }
        fd_ = openat(dir, "ubuntrafine-usb.lock", O_RDWR | O_CREAT | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK, 0600);
        close(dir);
        if (fd_ < 0) throw ufctl::Error(5, "Cannot open USB lock file");
        if (fstat(fd_, &info) < 0 || !S_ISREG(info.st_mode) || info.st_uid != geteuid() ||
            info.st_nlink != 1 || (info.st_mode & 0077) || fchmod(fd_, 0600) < 0 ||
            flock(fd_, LOCK_EX | LOCK_NB) < 0) {
            close(fd_); fd_ = -1; throw ufctl::Error(5, "USB lock is unsafe or already in use");
        }
    }
    ~RuntimeLock() { if (fd_ >= 0) close(fd_); }
    RuntimeLock(const RuntimeLock&) = delete;
    RuntimeLock& operator=(const RuntimeLock&) = delete;
private:
    int fd_ = -1;
};
enum class Action { Help, Get, Probe, Set, Up, Down };
struct Command {
    Action action = Action::Help;
    bool raw = false;
    std::optional<unsigned> index;
    int percent = 0;
    std::string token;
};
[[noreturn]] void usage_error() { throw ufctl::Error(2, "Invalid arguments; use ufctl --help"); }
unsigned number(const std::string& text) {
    if (text.empty() || text[0] < '0' || text[0] > '9') usage_error();
    unsigned result = 0;
    auto parsed = std::from_chars(text.data(), text.data() + text.size(), result);
    if (parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size()) usage_error();
    return result;
}
Command parse(int argc, char** argv) {
    Command command;
    if (argc == 1) return command;
    std::string action(argv[1]);
    bool indexed_set_alias = action == "--set-brightness";
    if (action == "--help") { if (argc != 2) usage_error(); return command; }
    if (action == "get" || action == "--get-brightness") command.action = Action::Get;
    else if (action == "probe") command.action = Action::Probe;
    else if (action == "set" || indexed_set_alias) command.action = Action::Set;
    else if (action == "+" || action == "--brighten") command.action = Action::Up;
    else if (action == "-" || action == "--dim") command.action = Action::Down;
    else usage_error();
    std::vector<std::string> positional;
    for (int i = 2; i < argc; ++i) {
        std::string arg(argv[i]);
        if (arg == "--raw") {
            if (command.raw) usage_error();
            command.raw = true;
        } else if (arg == "--connection") {
            if (!command.token.empty() || ++i >= argc) usage_error();
            command.token = argv[i];
            if (command.token.empty() || command.token.size() > 1024 ||
                command.token.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._:-") != std::string::npos)
                usage_error();
        } else positional.push_back(arg);
    }
    if (command.action == Action::Get) {
        if (positional.size() > 1 || (command.raw && !positional.empty()) || (!command.token.empty() && !command.raw)) usage_error();
        if (!positional.empty()) command.index = number(positional[0]);
    } else if (command.action == Action::Probe) {
        if (!command.raw || !positional.empty() || !command.token.empty()) usage_error();
    } else if (command.action == Action::Set) {
        if (command.raw || positional.empty() || positional.size() > 2 || (indexed_set_alias && positional.size() != 2)) usage_error();
        if (positional.size() == 2) {
            if (!command.token.empty()) usage_error();
            command.index = number(positional[0]);
        }
        unsigned percent = number(positional.back());
        if (percent > 100) usage_error();
        command.percent = static_cast<int>(percent);
    } else if (!positional.empty() || command.raw || !command.token.empty()) usage_error();
    return command;
}
constexpr const char* help =
    "Usage: ufctl --help\n"
    "       ufctl probe --raw\n"
    "       ufctl get [INDEX] | get --raw [--connection TOKEN]\n"
    "       ufctl set PERCENT [--connection TOKEN] | set INDEX PERCENT\n"
    "       ufctl + | -\n"
    "Aliases: --get-brightness [INDEX], --set-brightness INDEX PERCENT, --brighten, --dim\n"
    "PERCENT is an integer 0..100. + and - adjust by 5 with clamping.\n"
    "Automatic selection requires exactly one supported USB display.\n"
    "No arguments show help; the legacy interactive TUI has been removed.\n"
    "Exit: 0 success, 2 arguments, 3 disconnected, 4 permission, 5 busy/lock,\n"
    "      6 I/O/protocol, 7 ambiguous displays, 8 connection mismatch.\n";
}
namespace ufctl {
void check_cancelled() { if (terminated) throw Error(6, "Brightness operation terminated"); }
}
int run_cli(int argc, char** argv, std::ostream& out, std::ostream& err) {
    try {
        auto command = parse(argc, argv);
        if (command.action == Action::Help) { out << help; return 0; }
        SignalScope signals;
        RuntimeLock lock;
        UsbSession session;
        auto devices = session.supported_devices();
        if (devices.empty()) throw ufctl::Error(3, "No supported UltraFine USB display found");
        std::ostringstream result; // Never emit partial success on an error.
        if (command.action == Action::Get && !command.raw && !command.index) {
            for (std::size_t i = 0; i < devices.size(); ++i) {
                UltrafineDisplay display(devices[i]);
                int percent = display.get_brightness_level();
                result << i << '\t' << display.getDisplayName() << "\tbrightness: " << percent << '\n';
            }
        } else {
            libusb_device* device = nullptr;
            if (command.index) {
                if (*command.index >= devices.size()) throw ufctl::Error(2, "Display index is out of range");
                device = devices[*command.index];
            } else if (!command.token.empty()) {
                for (auto* candidate : devices) {
                    std::string candidate_token;
                    try { candidate_token = connection_token(candidate); }
                    catch (const ufctl::Error& error) {
                        if (error.status != 8) throw;
                        continue; // An untrusted identity cannot match a guarded target.
                    }
                    if (candidate_token == command.token) {
                        if (device) throw ufctl::Error(8, "Duplicate USB connection identity");
                        device = candidate;
                    }
                }
                if (!device) throw ufctl::Error(8, "USB connection token does not match any current display");
            } else {
                if (devices.size() != 1) throw ufctl::Error(7, "Multiple UltraFine USB displays; specify an index");
                device = devices[0];
            }
            UltrafineDisplay display(device);
            std::string token = command.token;
            if (command.action == Action::Probe) token = connection_token(device);
            if (!token.empty()) display.verify_connection(token);
            if (command.action == Action::Get || command.action == Action::Probe) {
                int percent = display.get_brightness_level();
                if (!token.empty()) display.verify_connection(token);
                if (command.action == Action::Probe) result << percent << '\t' << token << '\n';
                else if (command.raw) result << percent << '\n';
                else result << *command.index << '\t' << display.getDisplayName() << "\tbrightness: " << percent << '\n';
            } else {
                int percent = command.percent;
                if (command.action == Action::Up || command.action == Action::Down)
                    percent = std::clamp(display.get_brightness_level() + (command.action == Action::Up ? 5 : -5), 0, 100);
                if (!token.empty()) display.verify_connection(token);
                display.set_brightness_level(percent);
            }
        }
        ufctl::check_cancelled();
        out << result.str();
        return 0;
    } catch (const ufctl::Error& error) {
        err << "ufctl: " << error.what() << '\n';
        return error.status;
    } catch (const std::exception& error) {
        err << "ufctl: " << error.what() << '\n';
        return 6;
    }
}
