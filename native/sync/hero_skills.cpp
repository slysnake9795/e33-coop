// Co-op effects of four starting skills (Dan's choices, 2026-12-29):
//  - Lumière Assault: every critical hit gives a random ally a shield;
//  - Overcharge: when it breaks an enemy, each ally gets something of their own: Lune a Light Stain, Maelle Virtuose, Sciel the card she lacks;
//  - Immolation, when it spends an Ice Stain: the other player's heroes have 25 % more critical chance on that enemy while it burns;
//  - Ice Lance, when it spends an Earth or Light Stain: enemies that attack one hero attack the other player's, until Lune's next turn.
// As in skills.cpp, each one hangs on something that happens on both PCs in the same turn with the same result (a critical hit, a break,
// a stain spent, an enemy's choice), so nothing is sent.
#include "hero_skills.hpp"
#include <cmath>
#include <map>
#include <set>
#include <string>
#include <vector>
#include "../common/hero_skills.hpp"
#include "../common/jsonlog.hpp"
#include "../hooks/game.hpp"
#include "../hooks/log.hpp"
#include "../hooks/ue.hpp"
#include "../ui/ui.hpp"
#include "balance.hpp"
#include "coop_internal.hpp"

using namespace RC;
using namespace RC::Unreal;

namespace e33::hero_skills {

namespace {

constexpr double kCritPoints = 25;   // the game's roll goes from 0 to 100
const char* const kBurn = "BP_BattleBuff_Burn_C";
const char* const kSun = "BP_BattleBuff_Foretell_Charge_Sun_C";
const char* const kMoon = "BP_BattleBuff_Foretell_Charge_Moon_C";

struct Fight {
    uint64_t id = 0;
    uint32_t turn = 0;
    int actor = -1;                 // spot of the hero whose skill is running
    std::string skill;              // "" : none
    uint16_t crits = 0;             // this turn
    bool stain_effect = false;      // this skill spent the right stain
    std::set<UObject*> hit;         // enemies (stats) that this skill hit
    std::map<UObject*, int> marked; // enemy (stats) -> owner of the Lune whose Immolation burns it
    int taunter = -1;               // spot of the Lune who taunts
    int taunt_owner = 0;
    bool looked = false;            // classes of this fight found
};
Fight g;
std::vector<int> g_before;          // stains before the game takes the ones a skill spends
std::map<std::string, int64_t> g_card_value;   // "Sun" / "Moon" -> the game's value, once seen
std::wstring g_damages_class;       // path of BP_BattleDamages_C

bool on()
{
    auto& s = coop::s;
    if (!(balance::skills_on() && s.role != coop::Role::Solo && s.battle.active && s.battle.turn > 0 && !s.repairing)) return false;
    if (g.id != s.battle.id || s.battle.turn < g.turn) { g = {}; g.id = s.battle.id; }
    if (g.turn != s.battle.turn) { g.turn = s.battle.turn; g.crits = 0; }
    return true;
}

uint32_t turn() { return coop::s.battle.turn; }

bool is(UObject* hero, const char* name) { return hero && game::char_class(hero).find(name) != std::string::npos; }

UObject* component(UObject* hero, const char* part)
{
    for (UObject* c : ue::get_object_array(hero, STR("BlueprintCreatedComponents")))
        if (c && game::char_class(c).find(part) != std::string::npos) return c;
    return nullptr;
}

std::vector<Hero> team()
{
    std::vector<Hero> out;
    for (UObject* h : game::players()) {
        const int spot = game::spot(h);
        out.push_back({spot, coop::detail::owner_of_spot(spot), !game::is_dead_fast(h), ue::get_double(game::stats(h), STR("CurrentHP"))});
    }
    return out;
}

std::vector<int> stains(UObject* hero)
{
    std::vector<int> out;
    for (const auto& [name, v] : game::mechanic_fields(hero))
        if (name.find("StainHolder") != std::string::npos && name.find(".StainQueue[") != std::string::npos) out.push_back(static_cast<int>(v));
    return out;
}

std::string text(const std::vector<int>& v)
{
    std::string out;
    for (int x : v) out += (out.empty() ? "" : " ") + std::to_string(x);
    return out;
}

int cards(UObject* stats, const char* cls)
{
    int n = 0;
    for (const auto& b : game::buffs(stats)) if (b.cls == cls) n += std::max(1, b.stacks);
    return n;
}

std::wstring class_path(UObject* o)
{
    const std::string full = o ? ue::full_name(o->GetClassPrivate()) : std::string();   // "BlueprintGeneratedClass /Game/…"
    const auto sp = full.find(' ');
    return sp == std::string::npos ? std::wstring{} : ue::from_utf8(full.substr(sp + 1));
}

std::string shown(UObject* hero) { const std::string n = game::hardcoded_name(hero); return n == "Frey" ? "Gustave" : n; }   // the game's inner name

// ---- Lumière Assault

void crit_shield()
{
    const uint16_t n = g.crits++;
    const double u = coop::detail::derived_uniform_seed(coop::s.battle.rng_seed, turn(), coop::detail::fnv32("hero_skills:crit_shield"), n);
    UObject* ally = game::find_unit(true, random_ally(team(), g.actor, u));
    UObject* st = game::stats(ally);
    ue::Call c(st, STR("AddShieldPoints"));
    if (!ally || !c) { log().write("hs_shield", JsonObj().add("crit", static_cast<int>(n)).add("ok", false).add("why", ally ? "no AddShieldPoints" : "no ally"), turn()); return; }
    const int64_t before = ue::get_int(st, STR("CurrentShieldPoints"), -1);
    c.set_int(STR("Amount"), 1).set_string(STR("DebugReason"), STR("E33Coop")).invoke();
    log().write("hs_shield", JsonObj().add("crit", static_cast<int>(n)).add("ally", game::char_class(ally)).add("before", before)
                                 .add("after", ue::get_int(st, STR("CurrentShieldPoints"), -1)).add("ok", true), turn());
}

// ---- Overcharge

void light_stain(UObject* hero)
{
    UObject* c = component(hero, "StainHolder");
    const auto before = stains(hero);
    ue::Call add(c, STR("CreateStainByType"));
    if (add) add.set_int(STR("StainType"), Light).set_bool(STR("PlayAnim"), true).set_int(STR("Reason"), 0).invoke();
    const auto after = stains(hero);
    const bool ok = std::count(after.begin(), after.end(), static_cast<int>(Light)) > std::count(before.begin(), before.end(), static_cast<int>(Light))
                    || (!after.empty() && after != before && after.front() == Light);   // four already: the oldest one leaves
    log().write("hs_break_gift", JsonObj().add("hero", "Lune").add("before", text(before)).add("after", text(after)).add("ok", ok), turn());
}

void virtuose(UObject* hero)
{
    UObject* c = component(hero, "StanceMechanic");
    const int64_t before = ue::get_int(c, STR("CurrentStance"), -1);
    ue::Call sw(c, STR("SwitchStance"));
    if (sw && before != Virtuose) sw.set_int(STR("Stance"), Virtuose).set_bool(STR("ResetToNoStanceIfSameStance"), false).set_bool(STR("ShouldPlayVFX"), true).invoke();
    const int64_t after = ue::get_int(c, STR("CurrentStance"), -1);
    std::string buff;
    for (const auto& b : game::buffs(game::stats(hero))) if (b.cls.find("_Stance_") != std::string::npos) buff += (buff.empty() ? "" : " ") + b.cls;
    log().write("hs_break_gift", JsonObj().add("hero", "Maelle").add("before", before).add("after", after).add("buff", buff).add("ok", after == Virtuose), turn());
}

void missing_card_for(UObject* hero)
{
    UObject* st = game::stats(hero);
    UObject* c = component(hero, "UniqueMechanic_Foretell");
    const int sun = cards(st, kSun), moon = cards(st, kMoon);
    const std::string want(missing_card(sun, moon));
    const auto f = game::charge_function(c);
    int64_t value = -1;
    std::string from = "unknown";
    if (const auto it = g_card_value.find(want); it != g_card_value.end()) { value = it->second; from = "seen"; }
    for (size_t i = 0; value < 0 && i < f.labels.size(); ++i) if (f.labels[i].find(want) != std::string::npos) { value = static_cast<int64_t>(i); from = "label"; }
    ue::Call add(c, f.name.c_str());
    if (add && value >= 0 && !f.type.empty()) {
        add.set_int(f.type.c_str(), value);
        if (!f.count.empty()) add.set_int(f.count.c_str(), 1);
        add.invoke();
    }
    const int sun2 = cards(st, kSun), moon2 = cards(st, kMoon);
    log().write("hs_break_gift", JsonObj().add("hero", "Sciel").add("want", want).add("fn", ue::to_utf8(f.name)).add("value", value).add("value_from", from)
                                     .add("sun", sun).add("moon", moon).add("sun_after", sun2).add("moon_after", moon2)
                                     .add("ok", want == "Sun" ? sun2 > sun : moon2 > moon), turn());
}

void overcharge_break(UObject* enemy)
{
    log().write("hs_break", JsonObj().add("enemy", game::char_class(enemy)).add("spot", game::spot(enemy)), turn());
    game::ModCall mod;
    for (UObject* h : game::players()) {
        if (game::is_dead_fast(h) || game::spot(h) == g.actor) continue;
        if (is(h, "Lune")) light_stain(h);
        else if (is(h, "Maelle")) virtuose(h);
        else if (is(h, "Sciel")) missing_card_for(h);
    }
}

// ---- Immolation

void mark_burning()
{
    if (g.skill != kImmolation || !g.stain_effect) return;
    const int owner = coop::detail::owner_of_spot(g.actor);
    for (UObject* st : g.hit)
        if (g.marked.insert_or_assign(st, owner).second) log().write("hs_mark", JsonObj().add("enemy", game::char_class(ue::component_owner(st))).add("owner", owner), turn());
}

bool burning(UObject* stats)
{
    for (const auto& b : game::buffs(stats)) if (b.cls == kBurn) return true;
    return false;
}

double roll_to_beat(UObject* damages)
{
    ue::Call c(damages, STR("GetCriticalRollToBeat"));
    return c && c.invoke() ? c.out_double(STR("Value"), -1) : -1;
}

void before_crit_roll(UObject* damages)
{
    if (!on() || g.marked.empty()) return;
    UObject* target = ue::get_object(damages, STR("TargetCharacter"));
    const auto it = g.marked.find(target);
    if (it == g.marked.end()) return;
    UObject* attacker = ue::component_owner(ue::get_object(damages, STR("SourceCharacter")));
    if (!attacker || !game::is_player(attacker) || coop::detail::owner_of_spot(game::spot(attacker)) == it->second) return;
    if (!burning(target)) { g.marked.erase(it); return; }
    game::ModCall mod;
    // The game doesn't say whether its extra chance counts from 0 to 1 or to 100: read what it makes of a first value, then set the one that gives 25 points.
    const double had = ue::get_double(damages, STR("ExtraCriticalHitChance")), base = roll_to_beat(damages);
    ue::set_double(damages, STR("ExtraCriticalHitChance"), had + 0.25);
    const double step = std::abs(roll_to_beat(damages) - base);
    if (step > 1e-6) ue::set_double(damages, STR("ExtraCriticalHitChance"), had + 0.25 * kCritPoints / step);
    log().write("hs_crit", JsonObj().add("by", game::char_class(attacker)).add("extra_before", had).add("extra", ue::get_double(damages, STR("ExtraCriticalHitChance")))
                               .add("beat_before", base).add("beat", roll_to_beat(damages)).add("step", step), turn());
}

// ---- Ice Lance

void taunt_end(const char* why)
{
    if (g.taunter < 0) return;
    g.taunter = -1;
    log().write("hs_taunt", JsonObj().add("on", false).add("why", why), turn());
    ui::toast("taunt_end", {}, 3);
}

void taunt_start()
{
    const int owner = coop::detail::owner_of_spot(g.actor), to = taunt_target(team(), owner);
    log().write("hs_taunt", JsonObj().add("on", to >= 0).add("by", g.actor).add("owner", owner).add("to", to), turn());
    if (to < 0) return;
    g.taunter = g.actor;
    g.taunt_owner = owner;
    ui::toast("taunt_start", {shown(game::find_unit(true, to))}, 5);
}

void retarget(HookCtx& ctx, UFunction* f, const wchar_t* out, const char* name)
{
    if (!on() || g.taunter < 0 || !coop::s.enemy_turn) return;
    UObject* natural = ue::read_out_object(ctx, f, out);
    if (!natural || !game::is_player(natural)) return;
    std::string frames;
    FFrame* fr = ctx.TheStack.PreviousFrame();
    for (int i = 0; fr && i < 6; ++i) {   // a hero's own effect that picks an ally during the enemy's turn stays as it is
        UObject* o = fr->Object();
        if (o && ue::is_a(o, STR("BP_jRPG_Character_Battle_Base_C")) && game::is_player(o)) return;
        frames += (frames.empty() ? "" : " ") + game::char_class(o) + ":" + ue::short_name(fr->Node());
        FFrame* prev = fr->PreviousFrame();
        if (prev == fr) break;
        fr = prev;
    }
    UObject* to = game::find_unit(true, taunt_target(team(), g.taunt_owner));
    if (to) ue::write_out_object(ctx, f, out, to);
    log().write("hs_target", JsonObj().add("fn", name).add("enemy", game::char_class(game::current_character())).add("wanted", game::spot(natural)).add("now", to ? game::spot(to) : game::spot(natural))
                                 .add("from", frames), turn());
}

// ----

void stains_spent(UObject* hero)
{
    const auto after = stains(hero), used = spent(g_before, after);
    const bool effect = g.actor == game::spot(hero) && stain_effect(g.skill, used);
    if (!used.empty() || !g.skill.empty())
        log().write("hs_stains", JsonObj().add("skill", g.skill).add("before", text(g_before)).add("after", text(after)).add("spent", text(used)).add("effect", effect), turn());
    if (!effect || g.stain_effect) return;
    g.stain_effect = true;
    if (g.skill == kIceLance) taunt_start();
    else mark_burning();   // already hit; else at the hit
}

// The game gives Sciel a card: the value it uses for that kind is read from the buff that comes of it.
void watch_cards(UObject* c, const game::ChargeFunction& f, const std::wstring& path)
{
    static std::map<std::string, int> before;
    if (f.type.empty()) return;
    log().write("hs_card_function", JsonObj().add("fn", ue::to_utf8(f.name)).add("signature", game::function_signature(c, ue::to_utf8(f.name))), turn());
    auto& bus = HookBus::get();
    bus.pre(path + L":" + f.name, [](HookCtx& ctx, UFunction*) {
        if (!on()) return;
        UObject* st = game::stats(ue::component_owner(ctx.Context));
        before = {{"Sun", cards(st, kSun)}, {"Moon", cards(st, kMoon)}};
    });
    bus.post(path + L":" + f.name, [type = f.type](HookCtx& ctx, UFunction* fn) {
        if (!on() || before.empty() || game::mod_call_depth() > 0) return;
        const auto value = ue::read_param_int(ctx, fn, type.c_str());
        UObject* st = game::stats(ue::component_owner(ctx.Context));
        const bool sun = cards(st, kSun) > before["Sun"], moon = cards(st, kMoon) > before["Moon"];
        if (!value || sun == moon) return;
        if (g_card_value.emplace(sun ? "Sun" : "Moon", *value).second)
            log().write("hs_card_value", JsonObj().add("card", sun ? "Sun" : "Moon").add("value", *value), turn());
    });
}

} // namespace

void tick()
{
    static std::set<std::wstring> hooked;
    static std::wstring damages_done;
    auto& bus = HookBus::get();
    if (!g_damages_class.empty() && damages_done != g_damages_class) {
        damages_done = g_damages_class;
        bus.pre(g_damages_class + L":RollCriticalHit", [](HookCtx& ctx, UFunction*) { before_crit_roll(ctx.Context); });
    }
    if (!on() || g.looked) return;
    g.looked = true;
    if (!damages_done.empty()) bus.recheck(damages_done + L":RollCriticalHit");
    for (UObject* h : game::players()) {
        if (UObject* c = component(h, "StainHolder")) {
            const std::wstring path = class_path(c), take = path + L":TryConsumeOverchargeStainsFromSkill";
            if (path.empty()) continue;
            if (!hooked.insert(path).second) { bus.recheck(take); continue; }
            bus.pre(take, [](HookCtx& ctx, UFunction*) { if (on()) g_before = stains(ue::component_owner(ctx.Context)); });
            bus.post(take, [](HookCtx& ctx, UFunction*) { if (on()) stains_spent(ue::component_owner(ctx.Context)); });
        } else if (UObject* k = component(h, "UniqueMechanic_Foretell")) {
            const std::wstring path = class_path(k);
            const auto f = game::charge_function(k);
            if (path.empty()) continue;
            if (!hooked.insert(path).second) { bus.recheck(path + L":" + f.name); continue; }
            std::string labels;
            for (const auto& l : f.labels) labels += (labels.empty() ? "" : ", ") + l;
            log().write("hs_cards", JsonObj().add("fn", ue::to_utf8(f.name)).add("type", ue::to_utf8(f.type)).add("count", ue::to_utf8(f.count)).add("labels", labels), turn());
            watch_cards(k, f, path);
        }
    }
}

void init(HookBus& bus)
{
    using game::path::fn;
    bus.pre(fn(game::path::BattleMgr, L"RequestActionExecution"), [](HookCtx&, UFunction*) {
        if (!on()) return;
        UObject* bm = game::battle_manager();
        UObject* cur = game::current_character();
        g.actor = -1;
        g.skill.clear();
        g.stain_effect = false;
        g.hit.clear();
        if (!cur || !game::is_player(cur) || ue::get_int(bm, STR("SelectedAction")) != game::ActSkill) return;
        g.actor = game::spot(cur);
        g.skill = ue::get_name_string(bm, STR("SelectedSecondaryAction"));
    });
    bus.post(fn(game::path::BattleChar, L"OnTurnStart"), [](HookCtx& ctx, UFunction*) {
        if (!on() || ue::get_bool(game::battle_manager(), STR("HasActiveCounterAttack"))) return;
        g.actor = -1;
        g.skill.clear();
        g.stain_effect = false;
        g.hit.clear();
        if (g.taunter < 0) return;
        UObject* lune = game::find_unit(true, g.taunter);
        if (ctx.Context == lune) taunt_end("her turn");
        else if (!lune || game::is_dead_fast(lune)) taunt_end("down");
    });
    bus.post(fn(game::path::Stats, L"ReceiveDamageFromObject"), [](HookCtx& ctx, UFunction* f) {
        if (!on()) return;
        UObject* damages = ue::read_out_object(ctx, f, STR("BattleDamages"));
        if (damages && g_damages_class.empty()) g_damages_class = class_path(damages);
        if (g.skill.empty() || !damages || !ue::read_out_bool(ctx, f, STR("HasHit")).value_or(false)) return;
        UObject* who = ue::component_owner(ctx.Context);
        UObject* attacker = ue::component_owner(ue::get_object(damages, STR("SourceCharacter")));
        if (!who || game::is_player(who) || !attacker || !game::is_player(attacker) || game::spot(attacker) != g.actor) return;
        if (g.skill == kImmolation && g.hit.insert(ctx.Context).second) mark_burning();
        if (g.skill == kLumiereAssault && ue::get_bool(damages, STR("IsCriticalHit"))) { game::ModCall mod; crit_shield(); }
    });
    bus.post(fn(game::path::Stats, L"TryPerformBreakStun"), [](HookCtx& ctx, UFunction* f) {
        if (!on() || g.skill != kOvercharge || !ue::read_out_bool(ctx, f, STR("Success")).value_or(false)) return;
        UObject* enemy = ue::component_owner(ctx.Context);
        if (enemy && !game::is_player(enemy)) overcharge_break(enemy);
    });
}

// The game's helpers that pick one hero. Not GetMiddleHero: attacks on the whole team use it to place the enemy.
void subscribe_targets(HookBus& bus)
{
    static const std::pair<const wchar_t*, const wchar_t*> picks[] = {
        {L"GetRandomAliveHero", L"Output"}, {L"GetSpecificHero", L"Character"}, {L"GetHeroWithHighestHealth", L"Output"}, {L"GetHeroWithLowestHealth", L"Output"},
    };
    for (const auto& [name, out] : picks)
        bus.post(game::path::fn(game::path::Targeting, name), [out = out, n = ue::to_utf8(name)](HookCtx& ctx, UFunction* f) { retarget(ctx, f, out, n.c_str()); });
}

} // namespace e33::hero_skills
