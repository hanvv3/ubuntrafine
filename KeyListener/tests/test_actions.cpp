#include "KeyActions.h"
#include <cassert>
#include <fstream>
#include <chrono>
#include <csignal>
#include <sys/stat.h>
#include <unistd.h>

int main() {
    input_event ev{};
    ev.type = EV_KEY;
    ev.code = KEY_BRIGHTNESSUP;
    ev.value = 1;
    assert(brightnessAction(ev) == '+');
    ev.value = 2;
    assert(brightnessAction(ev) == '+');
    ev.value = 0;
    assert(brightnessAction(ev) == '\0');
    ev.code = KEY_BRIGHTNESSDOWN;
    ev.value = 1;
    assert(brightnessAction(ev) == '-');
    ev.code = KEY_A;
    assert(brightnessAction(ev) == '\0');
    ev.type = EV_SYN;
    ev.code = KEY_BRIGHTNESSUP;
    assert(brightnessAction(ev) == '\0');
    char dir[] = "/tmp/ubuntrafine-key-test-XXXXXX";
    assert(mkdtemp(dir));
    const std::string helper = std::string(dir) + "/helper with spaces";
    { std::ofstream out(helper); out << "#!/bin/sh\n[ \"$#\" = 1 ] && [ \"$1\" = + ] || exit 19\nexit 0\n"; }
    assert(chmod(helper.c_str(), 0700) == 0);
    assert(runBrightnessHelper(helper, '+') == 0);
    assert(runBrightnessHelper(helper, '-') == 19);
    assert(runBrightnessHelper(helper + " missing", '+') == 127);
    { std::ofstream out(helper); out << "#!/bin/sh\ntrap '' TERM\nexec /bin/sleep 30\n"; }
    const auto started = std::chrono::steady_clock::now();
    const int timedOut = runBrightnessHelper(helper, '+', nullptr, 100, 50);
    assert(timedOut == 137);
    assert(std::chrono::steady_clock::now() - started < std::chrono::seconds(2));
    volatile std::sig_atomic_t stopping = 1;
    const int cancelled = runBrightnessHelper(helper, '+', &stopping, 3000, 50);
    assert(cancelled == 143 || cancelled == 137);
    unlink(helper.c_str());
    rmdir(dir);
}
