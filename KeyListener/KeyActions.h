#pragma once
#include <linux/input.h>
#include <string>
#include <csignal>
char brightnessAction(const input_event& event);
int runBrightnessHelper(const std::string& helper, char action,
                        const volatile std::sig_atomic_t* stopFlag = nullptr,
                        int timeoutMs = 3000, int graceMs = 1500);
