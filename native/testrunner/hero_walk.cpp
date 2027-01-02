#include "hero_walk.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef NOGDI
#define NOGDI
#endif
#include <windows.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <map>
#include <vector>

#include "../common/jsonlog.hpp"
#include "../hooks/game.hpp"
#include "../hooks/log.hpp"
#include "../hooks/ue.hpp"
#include "../sync/coop.hpp"
#include "../sync/explore.hpp"

using namespace RC;
using namespace RC::Unreal;

namespace e33::testrunner::hero_walk {

bool walkable(const double around[3], double out[3], double height)
{
    UObject* nav = ue::find_object(STR("/Script/NavigationSystem.Default__NavigationSystemV1"));
    ue::Call c(nav, STR("K2_ProjectPointToNavigation"));
    auto* at = c ? static_cast<double*>(c.param_ptr(STR("Point"))) : nullptr;
    auto* ext = c ? static_cast<double*>(c.param_ptr(STR("QueryExtent"))) : nullptr;
    if (!at || !ext) return false;
    std::copy(around, around + 3, at);
    ext[0] = ext[1] = 60; ext[2] = height;
    c.set_object(STR("WorldContextObject"), game::controller());
    if (!c.invoke() || !c.out_bool(STR("ReturnValue"))) return false;
    const auto* got = static_cast<const double*>(c.param_ptr(STR("ProjectedLocation")));
    if (!got) return false;
    std::copy(got, got + 3, out);
    return true;
}

namespace {

using P3 = std::array<double, 3>;
constexpr double kPi = 3.14159265358979;
constexpr const char* kHeroes[] = {"Lune", "Noah", "Maelle", "Sciel", "Verso", "Monoco"};   // Noah: Gustave
constexpr double kReach = 130;      // end of the path reached (units, about centimeters)

struct S {
    std::map<std::string, int> counts;
    std::vector<P3> path;           // walked by the player: ground that can be walked
    std::string level;              // where the path is
    // scout
    P3 start{};
    double start_yaw = 0;
    int dir = 0;
    double dir_t = 0, stall_t = 0;
    P3 stall_from{};
    bool settling = false;
    std::vector<P3> trail;
    double sample_at = 0;
    std::vector<std::pair<std::string, UObject*>> known;   // followers in the level: looked up now and then, each look goes through every object of the game
    double known_at = 0;
} s;

// How smooth the game runs, by the real clock: one line a second with the frames, the longest one, and the time this file itself took.
// The same line for standing and walking steps, so the two can be compared.
struct Smooth {
    using Clock = std::chrono::steady_clock;
    static double ms(Clock::time_point a, Clock::time_point b) { return std::chrono::duration<double, std::milli>(b - a).count(); }
    Clock::time_point since{}, last{};
    int frames = 0, slow = 0;       // slow: over 50 ms
    double worst = 0, own = 0, own_worst = 0;
    void frame(Clock::time_point now, const std::string& what)
    {
        const double gap = ms(last, now);
        if (last == Clock::time_point{} || gap > 2000) { *this = {}; since = last = now; return; }   // after a fight or loading: a new start
        last = now;
        ++frames;
        worst = std::max(worst, gap);
        if (gap > 50) ++slow;
        const double all = ms(since, now);
        if (all < 1000) return;
        log().write("fl_smooth", JsonObj().add("what", what).add("fps", std::round(frames * 1000 / all)).add("worst_ms", std::round(worst)).add("slow", slow)
                                     .add("own_ms", std::round(own * 10) / 10).add("own_worst_ms", std::round(own_worst * 10) / 10));
        *this = {};
        since = last = now;
    }
    void took(double t_ms) { own += t_ms; own_worst = std::max(own_worst, t_ms); }
} smooth;

double flat(const P3& a, const P3& b) { return std::hypot(a[0] - b[0], a[1] - b[1]); }

bool where(UObject* o, P3& out)
{
    double p[3]{};
    if (!o || !game::location(o, p)) return false;
    out = {p[0], p[1], p[2]};
    return true;
}

UObject* follower(const std::string& hero)
{
    const auto all = game::actor_instances(ue::from_utf8("BP_Pawn_AICompanion_" + hero + "_C"));
    return all.empty() ? nullptr : all.front();
}

// The body the player's pawn shows: tells which hero is being played.
std::string looks_like(UObject* pawn)
{
    UObject* m = ue::get_object(pawn, STR("VisibleMesh"));
    return m ? ue::short_name(m) : std::string("?");
}

void look_up()
{
    s.known.clear();
    for (const char* h : kHeroes) if (UObject* f = follower(h)) s.known.emplace_back(h, f);
}

void sample(const char* what)
{
    UObject* me = game::explore_pawn();
    P3 mp{};
    where(me, mp);
    std::string list = "[";
    for (const auto& [h, f] : s.known) {
        game::PawnState ps;
        if (!game::pawn_state(f, ps)) continue;
        if (list.size() > 1) list += ",";
        list += JsonObj().add("hero", h).add("x", std::round(ps.pos[0])).add("y", std::round(ps.pos[1])).add("z", std::round(ps.pos[2])).add("yaw", std::round(ps.yaw))
                    .add("speed", std::round(std::hypot(ps.vel[0], ps.vel[1]))).add("hidden", ue::get_bool(f, STR("bHidden")))
                    .add("to_player", std::round(flat({ps.pos[0], ps.pos[1], ps.pos[2]}, mp))).str();
    }
    log().write("fl_pos", JsonObj().add("what", what).add("px", std::round(mp[0])).add("py", std::round(mp[1])).add("pz", std::round(mp[2]))
                               .add("looks_like", looks_like(me)).raw("followers", list + "]"));
}

void look_at(const P3& from, const P3& to)
{
    ue::Call c(game::controller(), STR("SetControlRotation"));
    if (!c || c.param_size(STR("NewRotation")) != 24) return;
    const double r[3] = {-12, std::atan2(to[1] - from[1], to[0] - from[0]) * 180 / kPi, 0};
    c.set_raw(STR("NewRotation"), r).invoke();
}

void put_player_home()
{
    if (UObject* me = game::explore_pawn()) {
        const double p[3] = {s.start[0], s.start[1], s.start[2]};
        game::teleport_pawn(me, p, s.start_yaw);
    }
}

bool here() { return !s.path.empty() && s.level == game::current_level(); }

// --- Steps ------------------------------------------------------------------------------------

bool scout(const json::Value& st, bool first, float dt, std::string& err)
{
    static const double kTurns[] = {0, 45, -45, 90, -90, 135, -135, 180};
    const double kFar = st["far"].as_number(1200), kEnough = kFar * 0.75, kLeast = 400;
    UObject* me = game::explore_pawn();
    P3 p{};
    if (!where(me, p)) return false;
    if (first) {
        // No fight by contact during the walk; StartBattle called by the test still works. Given back to the game before the fight.
        game::passive_world_enemies();
        game::PawnState ps;
        game::pawn_state(me, ps);
        s.start = p; s.start_yaw = ps.yaw; s.level = game::current_level();
        s.path.clear(); s.trail = {p};
        s.dir = 0; s.dir_t = s.stall_t = 0; s.stall_from = p; s.settling = false;
    }
    s.dir_t += dt;
    if (s.settling) {   // put back at the start: a moment for the game and the followers
        if (s.dir_t < 1.5) return false;
        const double best = s.path.empty() ? 0 : flat(s.path.front(), s.path.back());
        if (best >= kEnough || s.dir + 1 >= static_cast<int>(std::size(kTurns))) {
            log().write("fl_path", JsonObj().add("level", s.level).add("length", std::round(best)).add("points", static_cast<int64_t>(s.path.size())));
            s.counts["path"] = static_cast<int>(best);
            if (best < kLeast) err = "scout: no open ground around the player (best " + std::to_string(static_cast<int>(best)) + ")";
            return err.empty();
        }
        ++s.dir;
        s.settling = false; s.dir_t = s.stall_t = 0; s.stall_from = p; s.trail = {p};
        return false;
    }
    const double a = (s.start_yaw + kTurns[s.dir]) * kPi / 180;
    game::move_pawn(me, std::cos(a), std::sin(a), 1.0);
    const bool fell = std::abs(p[2] - s.trail.back()[2]) > 150;
    if (!fell && flat(p, s.trail.back()) >= 50) s.trail.push_back(p);
    s.stall_t += dt;
    bool stalled = false;
    if (s.stall_t >= 1.0) { stalled = flat(p, s.stall_from) < 60; s.stall_t = 0; s.stall_from = p; }
    const double got = flat(s.start, s.trail.back());
    const bool scene = game::in_dialogue() || game::playing_cinematic();
    if (got < kFar && !stalled && !fell && !scene && s.dir_t < 4.5 + kFar / 350) return false;
    log().write("fl_scout", JsonObj().add("turn", kTurns[s.dir]).add("got", std::round(got)).add("stalled", stalled).add("fell", fell).add("scene", scene).add("s", s.dir_t));
    if (s.path.empty() || got > flat(s.path.front(), s.path.back())) s.path = s.trail;
    put_player_home();
    s.settling = true; s.dir_t = 0;
    return false;
}

// The player walks the kept path and comes back: something to follow for the other player's hero.
bool run(const json::Value& st, bool first, double t, std::string& err)
{
    static size_t at = 0;
    static bool back = false, sprint = false;
    static double top = 0;
    if (!here() || s.path.empty()) { err = "run: no path in this level"; return false; }
    UObject* me = game::explore_pawn();
    P3 p{};
    if (!where(me, p)) return false;
    if (first) {
        at = 0; back = false; top = 0;
        look_at(s.path.front(), s.path.back());
        sprint = st["sprint"].as_bool(false);
        if (sprint) { game::set_pawn_desired_gait(me, 2); game::pawn_sprint_action(me, true); }
    }
    if (game::PawnState ps; game::pawn_state(me, ps)) top = std::max(top, std::hypot(ps.vel[0], ps.vel[1]));
    const bool late = t > st["max_s"].as_number(35);
    if (!back && flat(p, s.path.back()) <= kReach) { back = true; at = s.path.size() - 1; }
    if (late || (back && flat(p, s.path.front()) <= kReach)) {
        if (sprint) { game::pawn_sprint_action(me, false); game::set_pawn_desired_gait(me, 1); }
        log().write("fl_run", JsonObj().add("sprint", sprint).add("arrived", !late).add("s", std::round(t * 10) / 10).add("top_speed", std::round(top)));
        ++s.counts[late ? "runs_late" : "runs"];
        return true;
    }
    if (back) while (at > 0 && flat(p, s.path[at]) < 110) --at;
    else while (at + 1 < s.path.size() && flat(p, s.path[at]) < 110) ++at;
    const double dx = s.path[at][0] - p[0], dy = s.path[at][1] - p[1], d = std::max(1.0, std::hypot(dx, dy));
    game::move_pawn(me, dx / d, dy / d, 1.0);
    return false;
}

// The real W key, held: does this player's own keyboard move their hero? Only with the game in front, else the key would go elsewhere.
bool keys(const json::Value& st, bool first, double t, std::string& err)
{
    static P3 from{};
    static bool held = false;
    static double since = 0;   // when the key went down
    auto w_key = [](bool down) {
        INPUT in{};
        in.type = INPUT_KEYBOARD;
        in.ki.wScan = 0x11;
        in.ki.dwFlags = KEYEVENTF_SCANCODE | (down ? 0 : KEYEVENTF_KEYUP);
        SendInput(1, &in, sizeof in);
    };
    DWORD pid = 0;
    HWND top = GetForegroundWindow();
    const DWORD thread = GetWindowThreadProcessId(top, &pid);
    const bool front = pid == GetCurrentProcessId();
    static double ask_at = 0;
    static int asks = 0;
    if (first) { ask_at = 0; asks = 0; }
    if (!front && !held && t >= ask_at) {   // Windows only lets the program that was used last come to the front: a tap on Alt counts as that
        ask_at = t + 1;
        ++asks;
        HWND mine = nullptr;
        EnumThreadWindows(GetCurrentThreadId(), [](HWND h, LPARAM lp) -> BOOL {
            wchar_t cls[64]{};
            GetClassNameW(h, cls, 64);
            if (std::wstring(cls) != L"UnrealWindow" || !IsWindowVisible(h)) return TRUE;
            *reinterpret_cast<HWND*>(lp) = h;
            return FALSE;
        }, reinterpret_cast<LPARAM>(&mine));
        if (mine) {
            const bool joined = thread && thread != GetCurrentThreadId() && AttachThreadInput(GetCurrentThreadId(), thread, TRUE);
            keybd_event(VK_MENU, 0, 0, 0);
            if (IsIconic(mine)) ShowWindow(mine, SW_RESTORE);
            BringWindowToTop(mine);
            SetForegroundWindow(mine);
            keybd_event(VK_MENU, 0, KEYEVENTF_KEYUP, 0);
            if (joined) AttachThreadInput(GetCurrentThreadId(), thread, FALSE);
        }
    }
    if (first) held = false;
    if (!held) {   // the script brings the game to the front: waited for
        if (!front && t < st["wait"].as_number(12)) return false;
        if (front) { where(game::explore_pawn(), from); since = t; w_key(true); held = true; return false; }
        where(game::explore_pawn(), from);
    }
    if (held && front && t - since < st["s"].as_number(2)) return false;
    if (held) w_key(false);
    P3 p{};
    where(game::explore_pawn(), p);
    log().write("fl_keys", JsonObj().add("pressed", held).add("still_in_front", front).add("asked", asks).add("moved", std::round(flat(from, p))).add("leads", explore::is_pilot()));
    ++s.counts[flat(from, p) > 150 ? "keys_moved" : "keys_still"];
    held = false;
    return true;
}

// Free walking: put near the closest enemy, then only that enemy and this player's own steps. The enemy has to start the fight itself.
bool fight(const json::Value& st, bool first, double t, std::string& err)
{
    static std::string name;
    UObject* me = game::explore_pawn();
    P3 p{}, e{};
    if (!where(me, p)) return false;
    static double look = 0;
    static P3 at{};
    if (first) {
        UObject* enemy = game::find_world_enemy("");
        if (!enemy || !where(enemy, e)) { err = "fight: no enemy in this level"; return false; }
        name = ue::short_name(enemy);
        const double d = std::max(1.0, flat(p, e)), away = std::min(d, st["from"].as_number(500));
        const double to[3] = {e[0] + (p[0] - e[0]) / d * away, e[1] + (p[1] - e[1]) / d * away, e[2] + 60};
        log().write("fl_fight", JsonObj().add("enemy", name).add("off", std::round(d)).add("leads", explore::is_pilot()).add("awake", explore::enemies_here())
                                    .add("detects", ue::get_bool(enemy, STR("EnableDetection"))));
        if (d > away) game::teleport_pawn(me, to, std::atan2(e[1] - p[1], e[0] - p[0]) * 180 / kPi);
        at = e;
        look = 1;
        return false;
    }
    if (t >= look) {   // it walks: where is it now
        look = t + 0.5;
        UObject* enemy = game::find_world_enemy(name);
        if (enemy) where(enemy, at);
        log().write("fl_fight_near", JsonObj().add("off", std::round(flat(p, at))).add("up", std::round(at[2] - p[2])));
    }
    if (t > st["max_s"].as_number(25)) { log().write("fl_fight_none", JsonObj().add("off", std::round(flat(p, at)))); return true; }
    if (t > 1) {
        const double dx = at[0] - p[0], dy = at[1] - p[1], d = std::max(1.0, std::hypot(dx, dy));
        game::move_pawn(me, dx / d, dy / d, 1.0);
    }
    return false;
}

// Ground `away` from an enemy with nothing in between: the game's own map of walkable ground says so. `turn` picks the next direction to try, the side the hero comes from first.
bool beside(const P3& enemy, const P3& from, double away, int& turn, double out[3])
{
    UObject* nav = ue::find_object(STR("/Script/NavigationSystem.Default__NavigationSystemV1"));
    double feet[3];
    if (!nav || !walkable(enemy.data(), feet)) return false;
    const double base = std::atan2(from[1] - enemy[1], from[0] - enemy[0]);
    for (; turn < 24; ++turn) {
        const double a = base + ((turn + 1) / 2) * (turn % 2 ? 1 : -1) * kPi / 12;
        const double around[3] = {feet[0] + std::cos(a) * away, feet[1] + std::sin(a) * away, feet[2]};
        double to[3];
        if (!walkable(around, to)) continue;
        ue::Call c(nav, STR("NavigationRaycast"));
        auto* start = c ? static_cast<double*>(c.param_ptr(STR("RayStart"))) : nullptr;
        auto* end = c ? static_cast<double*>(c.param_ptr(STR("RayEnd"))) : nullptr;
        if (!start || !end) return false;
        std::copy(feet, feet + 3, start);
        std::copy(to, to + 3, end);
        c.set_object(STR("WorldContextObject"), game::controller());
        if (!c.invoke() || c.out_bool(STR("ReturnValue"))) continue;   // true: something is in the way
        std::copy(to, to + 3, out);
        out[2] += 100;
        ++turn;
        return true;
    }
    return false;
}

// Enemies that another player's game runs (D73). The hero is put near the closest enemy and looks at it. The stand-in takes that enemy and walks it in circles; it is
// written down where it is seen here. Once it is given back, the hero walks up to it: it has to be awake again and a fight has to come of it.
bool enemy(const json::Value& st, bool first, double t, bool gap, std::string& err)
{
    static std::string name;
    static double next = 0, look = 0, back_at = -1;
    static bool seen = false;
    static P3 at{}, stood{};
    static double stood_at = 0;
    static int turn = 0, asked = 0;
    static double waits = -1, still = -1, caught = -1;
    const bool catches = st["catches"].as_bool(false);
    if (catches && !first && waits >= 0) {   // first of all: the hero may be gone into the fight already
        if (caught < 0 && coop::counter("battle_requests_sent") > asked) { caught = t; log().write("fl_enemy_caught", JsonObj().add("s", t - waits).add("noticed", back_at >= 0)); ++s.counts["enemy_caught"]; }
        if (caught >= 0 && t - caught > 2) return true;
    }
    UObject* me = game::explore_pawn();
    P3 p{};
    if (!where(me, p)) return false;
    if (first) {
        waits = still = caught = -1;
        asked = coop::counter("battle_requests_sent");
        UObject* e = game::find_world_enemy("");
        if (!e || !where(e, at)) { err = "enemy: none in this level"; return false; }
        name = ue::short_name(e);
        const double d = std::max(1.0, flat(p, at)), away = std::min(d, st["from"].as_number(1100));
        double to[3] = {at[0] + (p[0] - at[0]) / d * away, at[1] + (p[1] - at[1]) / d * away, at[2] + 60};
        turn = 0;
        const bool open = beside(at, p, away, turn, to);
        log().write("fl_enemy_near", JsonObj().add("enemy", name).add("off", std::round(d)).add("open", open).add("turn", turn));
        if (open || d > away) game::teleport_pawn(me, to, std::atan2(at[1] - to[1], at[0] - to[0]) * 180 / kPi);
        next = look = 0;
        back_at = -1;
        stood_at = 0;
        seen = false;
        return false;
    }
    if (gap && back_at >= 0) { log().write("fl_enemy_fought", JsonObj().add("s", t - back_at)); ++s.counts["enemy_fought"]; return true; }
    if (t >= next) {
        next = t + 0.25;
        const std::string is = explore::enemy_shown();
        if (!is.empty()) {
            if (!seen) { seen = true; ++s.counts["enemy_seen"]; }
            log().write("fl_enemy", JsonObj().raw("is", is));
            if (catches && waits < 0) {   // its walk is over, the other game lets it stand there: in front of it now, where it can see this hero
                json::Value v;
                std::string bad;
                if (!json::parse(is, v, bad) || v["speed"].as_number(0) > 10 || t < 5) still = -1;
                else if (still < 0) still = t;
                else if (t - still > 1.5) {
                    waits = t;
                    double to[3];
                    UObject* e = game::find_world_enemy(name);
                    const bool open = e && where(e, at) && beside(at, p, 700, turn = 0, to);
                    if (open) game::teleport_pawn(me, to, std::atan2(at[1] - to[1], at[0] - to[0]) * 180 / kPi);
                    log().write("fl_enemy_waits", JsonObj().add("t", t).add("open", open));
                }
            }
        } else if (seen && back_at < 0) { back_at = t; ++s.counts["enemy_given_back"]; log().write("fl_enemy_back", JsonObj().add("t", t)); }
    }
    if (t >= look) {
        look = t + 1;
        if (UObject* e = game::find_world_enemy(name)) {
            where(e, at);
            if (back_at >= 0)
                log().write("fl_enemy_after", JsonObj().add("s", t - back_at).add("x", std::round(at[0])).add("y", std::round(at[1])).add("off", std::round(flat(p, at))).add("chases", ue::get_bool(e, STR("IsChasingPlayer"))).add("ai", ue::get_int(e, STR("CurrentAiState"), -1)));
        }
    }
    look_at(p, at);
    // "catches": the hero stands still for 12 s, the enemy has to come. Else the hero walks up to it.
    if (catches ? waits >= 0 && caught < 0 && t - waits > 12 : back_at >= 0 && t - back_at > 3) {
        const double d = std::max(1.0, flat(p, at));
        game::move_pawn(me, (at[0] - p[0]) / d, (at[1] - p[1]) / d, 1.0);
        if (stood_at == 0 || flat(p, stood) > 60) { stood = p; stood_at = t; }
        else if (t - stood_at > 2.5) {   // stuck on something: closer, and from another side
            double to[3];
            const bool open = beside(at, p, 400, turn, to);
            log().write("fl_enemy_stuck", JsonObj().add("off", std::round(d)).add("open", open).add("turn", turn));
            if (open) game::teleport_pawn(me, to, std::atan2(at[1] - to[1], at[0] - to[0]) * 180 / kPi);
            stood_at = t;
        }
    }
    if (t > st["max_s"].as_number(70) || (back_at >= 0 && t - back_at > 25) || (waits >= 0 && t - waits > 35)) { log().write("fl_enemy_none", JsonObj().add("seen", seen).add("given_back", back_at >= 0)); return true; }
    return false;
}

} // namespace

int count(const std::string& name)
{
    auto it = s.counts.find(name);
    return it == s.counts.end() ? 0 : it->second;
}

static bool run_step(const json::Value& st, bool first, double t, float dt, std::string& err)
{
    const std::string op = st["op"].as_string("");
    // Not called during a fight or a loading: the bodies are new ones afterwards, and reading an old one crashed the game (build 103 test).
    static Smooth::Clock::time_point last{};
    const auto now = Smooth::Clock::now();
    const bool gap = Smooth::ms(last, now) > 500;
    last = now;
    if (first || gap) { s.sample_at = 0; s.known_at = t + 3; look_up(); }
    else if (t >= s.known_at) { s.known_at = t + 3; look_up(); }
    // The game opens its pause menu when its window loses the focus: closed, or nothing moves.
    if (t >= s.sample_at) {
        s.sample_at = t + 0.25;
        if (game::pause_menu_visible()) {
            ue::Call c(ue::get_object(game::controller(), STR("PauseMenuWidget")), STR("OnResumeClicked"));
            if (c) c.invoke();
            log().write("fl_pause_closed", JsonObj());
        }
        if (!game::map_change_in_progress()) sample(op.c_str());
    }
    if (op == "scout") return scout(st, first, dt, err);
    if (op == "run") return run(st, first, t, err);
    if (op == "keys") return keys(st, first, t, err);
    if (op == "fight") return fight(st, first, t, err);
    if (op == "enemy") return enemy(st, first, t, gap, err);
    if (op == "claim") {   // free walking: takes the lead as a scene would, and gives it back by itself
        log().write("fl_claim", JsonObj().add("led_before", explore::is_pilot()).add("ok", explore::claim_lead("test")));
        return true;
    }
    if (op == "watch") return t >= st["s"].as_number(4);
    if (op == "home") {
        if (!here()) { err = "home: no path in this level"; return false; }
        put_player_home();
        return true;
    }
    if (op == "enemies_on") { game::restore_world_enemies(); return true; }
    err = "unknown hero_walk op: " + op;
    return false;
}

bool step(const json::Value& st, bool first, double t, float dt, std::string& err)
{
    const auto from = Smooth::Clock::now();
    smooth.frame(from, st["op"].as_string(""));
    const bool over = run_step(st, first, t, dt, err);
    smooth.took(Smooth::ms(from, Smooth::Clock::now()));
    return over;
}

} // namespace e33::testrunner::hero_walk
