// Shots at things in the world (buttons, the targets of a paint cage): a hit on one PC is the same hit on the other (docs/DECISIONS.md D78).
//
// The projectile's own OnCollision, which this went by before, is never called in the world: on 2027-01-01 two players shot open paint cages for three hours
// and not one hit was passed on. So what is hit is asked instead: every class that has a FreeAimHit of its own. These classes come and go with the levels.
#include "explore_internal.hpp"

#include <Unreal/CoreUObject/UObject/UnrealType.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>

namespace e33::explore::detail::shots {

namespace {

constexpr double kFirstLook = 3.0;    // after a level has come up
constexpr double kLookAgain = 30.0;   // nothing found yet: cages are loaded when a hero comes near
constexpr double kLookLater = 60.0;   // something found: there may be more kinds
constexpr double kWalked = 300.0;      // a hero who stops this far (3 m) from the last look may be about to aim: new kinds come with the surroundings
constexpr double kBetween = 4.0;       // but not more often than that
constexpr size_t kMaxWaiting = 32;

std::map<std::string, double> hit_at;          // target -> last time that it was hit here
struct Waiting { std::string path; double next = 0, pause = 10; int tries = 0; };
std::vector<Waiting> waiting;                  // hit on the other PC, not loaded here yet
std::string level;
double next_look = -1, last_look = -100;
double looked_at[3]{}, was_at[3]{};            // where the hero stood at the last look, and half a second ago
bool shot_now = false;                         // this player has just fired
int found = -1;                                // kinds found in this level; -1: not looked yet

bool fighter(UObject* o) { return ue::is_a(o, STR("BP_jRPG_Enemy_World_Base_Seamless_C")) || ue::is_a(o, STR("BP_jRPG_Character_World_C")); }

std::string parameters(UFunction* f)
{
    using namespace RC::Unreal;
    std::string out;
    for (FProperty* p : TFieldRange<FProperty>(f, EFieldIterationFlags::IncludeDeprecated))
        if (p->HasAnyPropertyFlags(EPropertyFlags::CPF_Parm)) out += (out.empty() ? "" : ",") + ue::to_utf8(p->GetName()) + ":" + std::to_string(p->GetSize());
    return out;
}

void on_hit(UObject* target)
{
    if (!target || !s.active || s.ended || s.replaying || !sharing() || game::in_battle() || fighter(target)) return;
    const std::string path = object_path(target);
    // A kind of target can pass the hit on to the kind that it is made from: one hit, two calls.
    if (auto it = hit_at.find(path); it != hit_at.end() && s.now - it->second < 0.3) return;
    if (hit_at.size() > 256) hit_at.clear();
    hit_at[path] = s.now;
    // No lead needed: it is a thing in the level, like a chest, and both players may be shooting.
    s.net.publish(proto::WorldInteract{++s.seq, own::kShot + path, false}, true);
    bump("freeaim_hits_published"); touch();
    log().write("coop_freeaim_world_hit", JsonObj().add("actor", path).add("class", ue::short_name(target->GetClassPrivate())).add("pilot", is_pilot()));
}

void look()
{
    using namespace RC::Unreal;
    // FindAllOf gives nothing for classes: build 282 looked with it and never watched a target (its test of 2027-01-02, 07:18).
    static const UObject* kind = ue::find_object(STR("/Script/Engine.BlueprintGeneratedClass"));
    const auto t0 = std::chrono::steady_clock::now();
    std::vector<UObject*> classes;
    if (kind) UObjectGlobals::ForEachUObject([&](UObject* o, int32, int32) {
        if (o && o->GetClassPrivate() == kind) classes.push_back(o);
        return RC::LoopAction::Continue;
    });
    std::erase_if(classes, [](UObject* o) { return !ue::in_use(o); });
    bool added = false;
    static std::set<std::wstring> watched;
    int n = 0;
    for (UObject* c : classes) {
        for (UFunction* f : TFieldRange<UFunction>(static_cast<UStruct*>(c), EFieldIterationFlags::IncludeDeprecated)) {
            static const FName hit(STR("FreeAimHit"), FNAME_Add);
            if (f->GetNamePrivate() != hit) continue;
            const std::string full = object_path(f);
            if (full.find("BP_jRPG_") != std::string::npos || full.find("/REINST_") != std::string::npos) break;   // fighters: a shot at one starts a fight
            const std::wstring path = ue::from_utf8(full);
            ++n;
            if (watched.insert(path).second) {
                added = true;
                HookBus::get().pre(path, [](HookCtx& ctx, UFunction*) { on_hit(ctx.Context); });
                log().write("coop_shot_target_kind", JsonObj().add("fn", full).add("parameters", parameters(f)));
            }
            HookBus::get().recheck(path, f);
            break;
        }
    }
    if (added) HookBus::get().try_register();   // at once: the next shot may be on its way
    if (n != found) log().write("coop_shot_targets", JsonObj().add("kinds", n).add("classes", static_cast<int64_t>(classes.size())).add("level", level)
        .add("ms", std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count()));
    found = n;
}

bool call_hit(UObject* target)
{
    ue::Call c(target, STR("FreeAimHit"));
    double at[3]{};
    game::location(target, at);
    if (!c) return false;
    if (c.param_size(STR("HitLocation")) == sizeof(at)) c.set_raw(STR("HitLocation"), at);
    return c.set_object(STR("PlayerCharacterWorld"), game::world_pawn()).set_bool(STR("IsDisabled"), false).invoke();
}

// false: not loaded here.
bool hit_here(const std::string& path)
{
    UObject* target = ue::find_object(ue::from_utf8(path).c_str());
    if (!target) return false;
    s.replaying = true;
    const bool ok = call_hit(target);
    s.replaying = false;
    hit_at[path] = s.now;
    bump(ok ? "freeaim_hits_replayed" : "freeaim_hit_errors"); touch();
    log().write("coop_freeaim_world_replayed", JsonObj().add("actor", path).add("ok", ok));
    return true;
}

} // namespace

// Dan's idea (2027-01-02): look at the shot itself too. That catches what stopping misses, a shot on the move and a target that came while the hero stood still.
void fired() { if (s.now - last_look > kBetween) shot_now = true; }

int kinds() { return std::max(found, 0); }
bool hit_as_game(UObject* target) { return call_hit(target); }

void received(const std::string& path)
{
    if (auto it = hit_at.find(path); it != hit_at.end() && s.now - it->second < 1.5) {   // both hit it in the same moment
        bump("interactions_same");
        return;
    }
    if (hit_here(path)) return;
    for (const auto& w : waiting) if (w.path == path) return;
    if (waiting.size() >= kMaxWaiting) waiting.erase(waiting.begin());
    waiting.push_back({path, s.now + 5.0});
    bump("freeaim_hits_waiting");
    log().write("coop_freeaim_world_waiting", JsonObj().add("actor", path));
}

void tick()
{
    if (!world_ready() || !sharing()) return;
    static double next = 0;
    if (!shot_now && s.now < next && next - s.now < 2.0) return;
    next = s.now + 0.5;
    if (const std::string here = game::current_level(); here != level) {
        level = here;
        waiting.clear();
        found = -1;
        next_look = s.now + kFirstLook;
    }
    // Found in the test of build 286: a kind that came after a look was only noticed up to a minute later, and shots until then were lost. One shoots standing still,
    // so the hero's stops are the moment to look, and the one in which a frame of some 20 ms shows least.
    double at[3]{};
    if (game::location(game::world_pawn(), at)) {
        const auto off = [&at](const double (&p)[3]) { return std::hypot(at[0] - p[0], at[1] - p[1], at[2] - p[2]); };
        if (off(was_at) < 5.0 && off(looked_at) > kWalked && s.now - last_look > kBetween && next_look > s.now && found >= 0) next_look = s.now;
        std::copy(at, at + 3, was_at);
    }
    if (shot_now && found >= 0) next_look = s.now;
    // Each look goes through all objects of the game once (some milliseconds): seldom, and not on top of other such work.
    if (s.now >= next_look || next_look - s.now > kLookLater) {
        if (!prof::claim_heavy("shot_targets")) return;
        prof::Scope p("shot_targets");
        look();
        if (shot_now) log().write("coop_shot_look", JsonObj().add("kinds", found));
        shot_now = false;
        last_look = s.now;
        std::copy(at, at + 3, looked_at);
        next_look = s.now + (found > 0 ? kLookLater : kLookAgain);
        return;
    }
    if (game::in_dialogue() || game::playing_cinematic() || game::pause_menu_visible()) return;
    for (auto it = waiting.begin(); it != waiting.end(); ++it) {
        if (s.now < it->next) continue;
        if (!prof::claim_heavy("shot_waiting")) return;
        prof::Scope p("shot_waiting");
        if (hit_here(it->path)) { waiting.erase(it); return; }
        ++it->tries;
        it->pause = std::min(it->pause * 1.5, 60.0);
        it->next = s.now + it->pause;
        return;
    }
}

} // namespace e33::explore::detail::shots
