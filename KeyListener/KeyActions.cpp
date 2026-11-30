#include "KeyActions.h"
#include <cerrno>
#include <chrono>
#include <poll.h>
#include <sys/wait.h>
#include <unistd.h>

char brightnessAction(const input_event& event) {
    if (event.type != EV_KEY || (event.value != 1 && event.value != 2))
        return '\0';
    if (event.code == KEY_BRIGHTNESSUP)
        return '+';
    if (event.code == KEY_BRIGHTNESSDOWN)
        return '-';
    return '\0';
}

int runBrightnessHelper(const std::string& helper, char action,
                        const volatile std::sig_atomic_t* stopFlag, int timeoutMs, int graceMs) {
    const pid_t child = fork();
    if (child < 0)
        return -1;
    if (child == 0) {
        const char argument[] = {action, '\0'};
        execl(helper.c_str(), helper.c_str(), argument, static_cast<char*>(nullptr));
        _exit(127);
    }
    int status = 0;
    const auto started = std::chrono::steady_clock::now();
    auto terminatedAt = started;
    bool terminating = false;
    bool killed = false;
    for (;;) {
        const pid_t result = waitpid(child, &status, WNOHANG);
        if (result == child) break;
        if (result < 0 && errno != EINTR) return -1;
        const auto now = std::chrono::steady_clock::now();
        if (!terminating && ((stopFlag && *stopFlag) ||
            now - started >= std::chrono::milliseconds(timeoutMs))) {
            kill(child, SIGTERM);
            terminating = true;
            terminatedAt = now;
        }
        if (terminating && !killed && now - terminatedAt >= std::chrono::milliseconds(graceMs)) {
            kill(child, SIGKILL);
            killed = true;
        }
        poll(nullptr, 0, 20);
    }
    return WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
}
