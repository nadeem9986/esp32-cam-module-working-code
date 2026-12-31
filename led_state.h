#pragma once

// LED state rules for the /led endpoint, kept free of Arduino headers so they can be checked
// on a normal machine: see tests/led_state_test.cpp.
//
// The rover controller's web UI calls GET /led?state=0|1 and reads a JSON body back. This
// sketch used to expose a POST-only toggle that answered in plain text, so that button could
// never work: the request was rejected, and the UI's fallback flipped its own label anyway.

namespace led {

// A caller that sends state=0 or state=1 sets the light; anything else toggles it.
inline bool nextLedState(bool current, bool hasStateParam, long stateParam) {
    if (!hasStateParam) return !current;
    if (stateParam == 0) return false;
    if (stateParam == 1) return true;
    return !current;
}

inline const char* jsonBody(bool state) {
    return state ? "{\"flash\":true}" : "{\"flash\":false}";
}

}  // namespace led
