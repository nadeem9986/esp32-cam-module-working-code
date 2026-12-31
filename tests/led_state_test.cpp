// Host checks for led_state.h. No board needed:
//   g++ -std=c++17 -I. tests/led_state_test.cpp -o /tmp/led_state_test && /tmp/led_state_test
#include <cstdio>
#include <cstring>

#include "led_state.h"

static int failures = 0;

static void check(const char* name, bool ok, const char* detail = "") {
    if (!ok) ++failures;
    std::printf("%s - %s%s%s\n", ok ? "PASS" : "FAIL", name, *detail ? ": " : "", detail);
}

int main() {
    check("no state parameter toggles an off light on", led::nextLedState(false, false, 0));
    check("no state parameter toggles an on light off", !led::nextLedState(true, false, 0));
    check("state=1 turns the light on", led::nextLedState(false, true, 1));
    check("state=1 keeps an on light on", led::nextLedState(true, true, 1));
    check("state=0 turns the light off", !led::nextLedState(true, true, 0));
    check("state=0 keeps an off light off", !led::nextLedState(false, true, 0));
    check("an out-of-range value toggles instead of guessing", led::nextLedState(false, true, 7));
    check("a negative value toggles instead of guessing", !led::nextLedState(true, true, -1));

    check("the on body is JSON the rover UI can parse", std::strcmp(led::jsonBody(true), "{\"flash\":true}") == 0, led::jsonBody(true));
    check("the off body is JSON the rover UI can parse", std::strcmp(led::jsonBody(false), "{\"flash\":false}") == 0, led::jsonBody(false));

    std::printf("\n%d check(s) failed\n", failures);
    return failures == 0 ? 0 : 1;
}
