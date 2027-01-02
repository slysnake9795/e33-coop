// Enemies walking around a level (D73): which player's game runs an enemy, and how the others show it. No Unreal here: unit tested.
//
// Each enemy is run by one game at a time, its holder. That game sends where the enemy is, the others put theirs there. Everybody decides by the same rules:
//  - An enemy that is after somebody belongs to that player's game, which alone knows its own hero as the enemies' prey. Who was first keeps it.
//  - Otherwise it belongs to the player whose hero is closest, with a margin, so that it doesn't go back and forth.
//  - Only the one who takes an enemy says so, with the next higher number. The holder gives way to a higher number. Two at once: the lower player id.
//  - A holder who isn't heard any more (another area, a loading, a fight) holds nothing.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <string_view>

namespace e33::enemy_hold {

constexpr uint8_t kNobody = 0xFF;
constexpr double kSilent = 2.5;      // s without a word: that player no longer holds it. An enemy that stands still is told once a second.
constexpr double kMargin = 800;      // units: that much closer, and the enemy changes sides
constexpr double kCalm = 2.0;        // s between two changes of an enemy that is after nobody
constexpr double kAlert = 0.5;       // the same for one that has just seen somebody

// The same enemy has the same name on every PC when it was placed in the level. One that the game made while running has a number counted down from 2^31.
inline bool same_everywhere(std::string_view name)
{
    if (name.empty() || name.rfind("Default__", 0) == 0) return false;
    if (name.find("_UAID_") != std::string_view::npos) return true;
    const size_t at = name.find_last_not_of("0123456789");
    const std::string_view digits = name.substr(at == std::string_view::npos ? 0 : at + 1);
    return !(digits.size() == 10 && digits >= "2147000000");
}

inline uint32_t id_of(std::string_view name)
{
    uint32_t h = 2166136261u;
    for (const char c : name) { h ^= static_cast<uint8_t>(c); h *= 16777619u; }
    return h;
}

struct Seen {
    bool may = false;       // this game may run enemies now: not paused, not in a scene, enemies are awake here
    bool after_me = false;  // the enemy here is after this player's hero, or was just stunned by it
    double mine = 1e9;      // from this player's hero to the enemy
    double theirs = -1;     // from the holder's hero to it, -1 unknown
};

class Claim {
public:
    explicit Claim(double now = 0) : since_(now) {}
    uint8_t holder() const { return holder_; }
    uint32_t number() const { return number_; }
    bool heard(double now) const { return holder_ != kNobody && now - heard_ <= kSilent; }

    // Another player's game says that it runs this enemy. false: it doesn't count.
    bool hear(uint8_t from, uint32_t number, bool alert, double now, uint8_t me)
    {
        const bool free = holder_ == kNobody || (holder_ != me && !heard(now));
        if (from != holder_ && !free && !(number > number_ || (number == number_ && from < holder_))) return false;
        if (from == holder_ && number < number_ && number_ - number < 1000) return false;   // an old word, overtaken on the way
        if (from != holder_) changed_ = now;
        holder_ = from;
        number_ = number;
        alert_ = alert;
        heard_ = now;
        return true;
    }
    // Its holder lets go of it: anybody can have it at once.
    void let_go(uint8_t from, uint32_t number)
    {
        if (from != holder_ || number < number_) return;
        holder_ = kNobody;
        since_ = -1e9;
    }
    void drop() { holder_ = kNobody; }
    // true: this player has just taken it.
    bool decide(uint8_t me, const Seen& s, double now)
    {
        if (holder_ == me) { if (!s.may) holder_ = kNobody; return false; }
        if (!s.may) return false;
        bool take = false;
        if (!heard(now)) take = now - since_ > kSilent && (holder_ == kNobody || now - heard_ > kSilent);   // first listens whether somebody has it
        else if (alert_) return false;
        else if (s.after_me) take = now - changed_ > kAlert;
        else take = s.theirs >= 0 && s.mine + kMargin < s.theirs && now - changed_ > kCalm;
        if (!take) return false;
        holder_ = me;
        ++number_;
        changed_ = now;
        alert_ = false;
        return true;
    }

private:
    uint8_t holder_ = kNobody;
    uint32_t number_ = 0;
    bool alert_ = false;
    double heard_ = -1e9, since_ = 0, changed_ = -1e9;
};

struct Pose { double pos[3]{}; double vel[3]{}; double yaw = 0; };

// The game puts an enemy whose part of the level isn't loaded to sleep, and parks it at the level's zero point meanwhile (session of 2027-01-01). Awake it is put
// back where it was. post: where it was first seen awake, if it was.
constexpr int kAsleep = 10;          // its CurrentAiState then
constexpr double kDeep = 3000, kFalls = 1000;   // units below its post, units a second downwards: falling, the ground under it isn't loaded there
inline bool parked(const double pos[3], const double* post)
{
    if (std::hypot(pos[0], pos[1]) > 300) return false;
    return post ? std::hypot(pos[0] - post[0], pos[1] - post[1]) > 1500 || std::fabs(pos[2] - post[2]) > kDeep : std::fabs(pos[2]) < 300;
}
inline bool falling(double z, double vz, const double* post) { return vz < -kFalls || (post && z < post[2] - kDeep); }

// The other game's clock in this one's time: the quickest message counts, the others were held up on the way.
class Clock {
public:
    void heard(double theirs, double now)
    {
        const double o = now - theirs;
        if (!set_ || o < off_) { off_ = o; high_ = 0; set_ = true; }
        else if (o > off_ + 0.5) { if (++high_ >= 3) { off_ = o; high_ = 0; } }   // another clock, or a way that became longer for good
        else { high_ = 0; off_ += (o - off_) * 0.001; }                            // two clocks never run quite alike
    }
    double here(double theirs) const { return theirs + off_; }
private:
    bool set_ = false;
    double off_ = 0;
    int high_ = 0;
};

// Where an enemy was, by its holder's clock. Shown a moment late, so that there is always a next place to go to.
constexpr double kDelay = 0.2;
constexpr double kAhead = 0.2;       // s that it goes on by itself when nothing comes
class Track {
public:
    bool empty() const { return way_.empty(); }
    void clear() { way_.clear(); }
    void add(double t, const Pose& p)
    {
        if (!way_.empty()) {
            const At last = way_.back();
            if (t <= last.t) return;
            // It stood still for a while and was told seldom: it starts now, not a second ago.
            if (t - last.t > 0.3) { At stood = last; stood.t = t - 0.1; for (double& v : stood.p.vel) v = 0; way_.push_back(stood); }
        }
        way_.push_back({t, p});
        while (way_.size() > 2 && way_[1].t < t - 1.5) way_.pop_front();
    }
    Pose at(double t) const
    {
        if (way_.empty()) return {};
        if (t <= way_.front().t) return way_.front().p;
        if (const At& b = way_.back(); t >= b.t) {
            Pose out = b.p;
            const double k = std::min(t - b.t, kAhead);
            for (int i = 0; i < 3; ++i) { out.pos[i] += b.p.vel[i] * k; if (t - b.t > kAhead) out.vel[i] = 0; }
            return out;
        }
        size_t i = 1;
        while (way_[i].t < t) ++i;
        const At &a = way_[i - 1], &b = way_[i];
        if (std::hypot(b.p.pos[0] - a.p.pos[0], b.p.pos[1] - a.p.pos[1], b.p.pos[2] - a.p.pos[2]) > 600) return b.p;   // put somewhere else
        const double h = b.t - a.t, f = (t - a.t) / h, f2 = f * f, f3 = f2 * f;
        Pose out;
        for (int k = 0; k < 3; ++k) {
            out.pos[k] = (2 * f3 - 3 * f2 + 1) * a.p.pos[k] + (f3 - 2 * f2 + f) * h * a.p.vel[k] + (3 * f2 - 2 * f3) * b.p.pos[k] + (f3 - f2) * h * b.p.vel[k];
            out.vel[k] = a.p.vel[k] + (b.p.vel[k] - a.p.vel[k]) * f;
        }
        out.yaw = a.p.yaw + std::remainder(b.p.yaw - a.p.yaw, 360.0) * f;
        return out;
    }
private:
    struct At { double t; Pose p; };
    std::deque<At> way_;
};

// An enemy that another game takes over stands a little elsewhere there. It walks over instead of jumping; too far for that: it is put there.
constexpr double kWalkOver = 1500, kWalkSpeed = 500;
class Blend {
public:
    // false: too far, a jump.
    bool begin(const Pose& is, const Pose& want, double now)
    {
        double d = 0;
        for (int i = 0; i < 3; ++i) { off_[i] = is.pos[i] - want.pos[i]; d += off_[i] * off_[i]; }
        d = std::sqrt(d);
        turn_ = std::remainder(is.yaw - want.yaw, 360.0);
        from_ = now;
        over_ = d > kWalkOver ? 0 : std::max(0.3, d / kWalkSpeed);
        return over_ > 0;
    }
    void apply(Pose& p, double now) const
    {
        const double t = now - from_;
        if (over_ <= 0 || t >= over_ || t < 0) return;
        const double k = 1 - t / over_;
        for (int i = 0; i < 3; ++i) { p.pos[i] += off_[i] * k; p.vel[i] -= off_[i] / over_; }
        p.yaw += turn_ * std::max(0.0, 1 - t / 0.3);
    }
private:
    double off_[3]{}, turn_ = 0, from_ = 0, over_ = 0;
};

} // namespace e33::enemy_hold
