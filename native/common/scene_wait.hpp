// Scenes and talks that lead into each other (D60): who is in which one, whether this PC had it, and for how long a player waits after their own end.
// From the two-PC session of 2026-12-31: Dan's game was stopped in the 0.1 s between two cutscenes, because the other player was "still in a scene".
// It was the next one already, which a stopped game never gets to: a black picture for 280 s, until Dan gave up.
#pragma once

#include <algorithm>
#include <cstdint>
#include <deque>
#include <map>
#include <string>

namespace e33::scenes {

struct Scene { std::string key; bool talk = false; double at = 0; };

class Book {
public:
    void here(const std::string& key, bool talk, double now)
    {
        if (key.empty()) return;
        mine_.push_back({key, talk, now});
        if (mine_.size() > 16) mine_.pop_front();
    }
    // That player is in this scene. "again": its beginning, so the same talk once more counts as a new one.
    void there(uint8_t player, const std::string& key, bool talk, double now, bool again = false)
    {
        if (key.empty()) return;
        auto it = theirs_.find(player);
        if (it != theirs_.end() && it->second.key == key && it->second.talk == talk && !(again && now - it->second.at > 1.0)) return;
        theirs_[player] = {key, talk, now};
    }
    // Their scenes are over, or begin anew: what was heard long before that doesn't belong to it.
    void over(uint8_t player) { theirs_.erase(player); }
    void begins(uint8_t player, double now) { if (auto it = theirs_.find(player); it != theirs_.end() && now - it->second.at > 3.0) theirs_.erase(it); }
    void forget() { theirs_.clear(); mine_.clear(); }

    const Scene* of(uint8_t player) const { auto it = theirs_.find(player); return it == theirs_.end() ? nullptr : &it->second; }
    // Did that scene begin on this PC? Since then, or up to some minutes before it did there (a PC that loads for a long time).
    bool had(const Scene& o) const
    {
        for (const Scene& m : mine_)
            if (m.talk == o.talk && m.key == o.key && m.at >= o.at - (o.talk ? 30.0 : 300.0)) return true;
        return false;
    }
    // Is that player still in what is through here? A talk can be had twice in a row: one that ended before theirs began is another one.
    bool behind(uint8_t player, double ended_here) const
    {
        const Scene* o = of(player);
        return o && had(*o) && (!o->talk || ended_here >= o->at - 0.5);
    }

private:
    std::deque<Scene> mine_;
    std::map<uint8_t, Scene> theirs_;
};

constexpr double kSettle = 2.5;     // s without a scene or a transition before anybody is made to wait: the game's own next scene begins in that time
constexpr double kEndMax = 30.0;    // s, and never again for the same scene: then this player's game goes on
constexpr double kOwnChain = 4.0;   // s for the game to get to the other player's scene by itself
constexpr double kCatchNext = 6.0;  // between two ways to start it
constexpr int kCatchTries = 3;

// The wait after a scene or talk that is over here and not there.
struct EndWait {
    double calm = -1, since = -1;
    bool on = false, given_up = false;

    // free: nothing of a scene, a talk, a transition or a fight is on here. behind: somebody is still in the scene that this player is through with.
    bool tick(bool free, bool behind, double now, double longest = kEndMax)
    {
        if (!free) calm = -1; else if (calm < 0) calm = now;
        if (!behind) given_up = false;
        if (on && now - since >= longest) given_up = true;
        const bool want = free && behind && !given_up && now - calm >= kSettle;
        if (want && !on) since = now;
        return on = want;
    }
};

// Somebody is in a scene that never began here. First the game gets time to come to it by itself; then it is started here, in up to three ways.
struct CatchUp {
    std::string key;
    double calm = -1, tried = -1;
    int tries = 0;

    // The number of the way to try now, 0: not now.
    int tick(bool free, const Scene* theirs, double now)
    {
        if (!theirs) { key.clear(); return 0; }
        if (theirs->key != key) { key = theirs->key; calm = tried = -1; tries = 0; }
        if (!free) { calm = -1; return 0; }
        if (calm < 0) calm = now;
        if (now - calm < kOwnChain || tries >= kCatchTries || (tried >= 0 && now - tried < kCatchNext)) return 0;
        tried = now;
        return ++tries;
    }
    bool gave_up(double now) const { return tries >= kCatchTries && now - tried >= kCatchNext; }
};

} // namespace e33::scenes
