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
#include "../sync/explore.hpp"

using namespace RC;
using namespace RC::Unreal;

namespace e33::testrunner::hero_walk {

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

// Which people of the story can a second player be (the prologue: Maelle, Sophie)? Everybody in the level is written down: the closest 60, and all whose
// name has one of these two in it, however far away.
void who_is_here(const std::string& why)
{
    std::vector<UObject*> all;
    UObjectGlobals::FindAllOf(STR("Pawn"), all);
    UObject* me = game::explore_pawn();
    P3 mp{};
    where(me, mp);
    struct Row { double off; bool named; std::string line; };
    std::vector<Row> rows;
    for (UObject* o : all) {
        P3 p{};
        const std::string name = o ? ue::to_utf8(o->GetName()) : std::string("Default__");
        if (name.rfind("Default__", 0) == 0 || !where(o, p)) continue;
        const std::string cls = ue::short_name(o->GetClassPrivate());
        const std::string both = name + " " + cls;
        const bool named = both.find("Maelle") != std::string::npos || both.find("Sophie") != std::string::npos;
        const double off = flat(p, mp);
        rows.push_back({off, named, JsonObj().add("class", cls).add("name", name).add("off", std::round(off)).add("hidden", ue::get_bool(o, STR("bHidden"))).add("me", o == me).str()});
    }
    std::sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) { return a.named != b.named ? a.named : a.off < b.off; });
    std::string list = "[";
    for (size_t i = 0; i < rows.size() && i < 60; ++i) list += (i ? "," : "") + rows[i].line;
    auto joined = [](const std::vector<std::string>& v) { std::string out; for (const auto& n : v) out += (out.empty() ? "" : ",") + n; return out; };
    UObject* man = ue::get_object(me, STR("BP_AICompanion_CompanionManager"));
    ue::Call can(man, STR("CanSpawnCompanions"));
    const bool asked = man && can && can.invoke();
    log().write("fl_people", JsonObj().add("why", why).add("level", game::current_level()).add("team", joined(game::party_names())).add("known", joined(game::character_names()))
                                 .add("looks_like", looks_like(me)).add("manager", man != nullptr).add("can_spawn", asked ? (can.out_bool(STR("ReturnValue")) ? 1 : 0) : -1)
                                 .add("pawns", static_cast<int64_t>(rows.size())).raw("list", list + "]"));
}

// "add": the hero's starting state is put into the game, as the story does. "as": the player walks as that hero.
void be(const std::string& hero, bool add)
{
    UObject* me = game::explore_pawn();
    const std::string before = looks_like(me);
    std::string err;
    bool ok = false;
    if (add) ok = game::add_story_hero(hero, 1, err);
    else {
        ue::Call c(me, STR("LoadAndActivateCharacter"));
        ok = me && c && c.set_fname(STR("CharacterName"), ue::from_utf8(hero).c_str()).set_bool(STR("HasSwitchCharacter"), true).invoke();
    }
    log().write("fl_be", JsonObj().add("hero", hero).add("add", add).add("ok", ok).add("err", err).add("before", before));
}

// The team outside fights, and the game asked for a body for each of them.
void team(const json::Value& st)
{
    std::vector<std::string> names;
    std::string err;
    const std::string list = st["heroes"].as_string("Frey");
    for (size_t at = 0; at <= list.size();) {
        const size_t end = std::min(list.find(',', at), list.size());
        if (end > at) names.push_back(list.substr(at, end - at));
        at = end + 1;
    }
    const bool ok = game::set_party_names(names, err);
    UObject* man = ue::get_object(game::explore_pawn(), STR("BP_AICompanion_CompanionManager"));
    if (ue::Call on(man, STR("SetCompanionsEnabled")); man && on) on.set_bool(STR("Enabled"), true).invoke();
    ue::Call all(man, STR("SpawnAllCompanions"));
    const bool asked = man && all && all.invoke();
    log().write("fl_team", JsonObj().add("heroes", list).add("ok", ok && game::party_names() == names).add("err", err).add("asked", asked));
}

// Shows a hero's body, if the game made one.
void show_body(const std::string& hero)
{
    UObject* f = follower(hero);
    const bool ok = f && game::set_pawn_visible(f, true);
    if (ue::Call a(f, STR("MakeCompanionAppear")); f && a) a.invoke();
    log().write("fl_body", JsonObj().add("hero", hero).add("found", f != nullptr).add("shown", ok));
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
    if (op == "people") { who_is_here(st["why"].as_string("")); return true; }
    if (op == "add" || op == "as") { be(st["hero"].as_string("Maelle"), op == "add"); return true; }
    if (op == "team") { team(st); return true; }
    if (op == "body") { show_body(st["hero"].as_string("Maelle")); return true; }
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
