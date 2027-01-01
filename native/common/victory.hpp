// The victory screen of a player whom the other one needs (D59): only the timing. The screen stays for as long as nobody needs this player. Once somebody
// does, it is still shown for kSee seconds in all, with a line that says so for at least kNotice, and then closes.
#pragma once

#include <algorithm>

namespace e33::victory {

constexpr double kSee = 6.0;      // s: under the 10 s that the other player's scene waits for somebody who does nothing (kComes, explore_together.cpp)
constexpr double kNotice = 1.5;
constexpr double kRetry = 3.0;    // after a try that didn't close it
constexpr int kTries = 4;

struct Screen {
    double opened = -1, needed = -1, tried = -1, left = -1e9;
    int tries = 0;

    void open(double now) { opened = now; needed = tried = -1; tries = 0; }
    void gone(double now) { opened = -1; left = now; }
    bool shown() const { return opened >= 0; }
    void need(double now) { if (shown() && needed < 0) needed = now; }
    double closes_at() const { return std::max(opened + kSee, needed + kNotice); }
    // Try to close it now? The number of the try, 0: not now.
    int due(double now)
    {
        if (!shown() || needed < 0 || now < closes_at() || tries >= kTries || (tries > 0 && now - tried < kRetry)) return 0;
        tried = now;
        return ++tries;
    }
    bool stuck(double now) const { return shown() && tries >= kTries && now - tried >= kRetry; }
};

} // namespace e33::victory
