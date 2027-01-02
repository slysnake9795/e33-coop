// The game computes the stats of every enemy in one place when it puts it in the arena (ComputeCharacterStats, from a table per kind of
// enemy, difficulty and level). The result is changed there, before the enemy gets it: max HP, HP, speed and attack all follow.
// XP and money are separate results of the same function and stay as they are.
// Extra enemies (common/lineups.hpp) are put in the arena right after the last regular one, by the game's own function, while the game
// is still placing enemies: they then go through all the later steps with the others (sorting, places on the line, first turn). Two things only bosses need: in their fights the
// game doesn't line the enemies up, so the extra one is moved next to a boss that is too big for the arena's places; and an enemy that a
// boss calls in later always asks for the same place, so it gets a free one when the extra enemy stands there.
#include "balance.hpp"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include "../common/balance.hpp"
#include "../common/cmdline.hpp"
#include "../common/jsonlog.hpp"
#include "../hooks/game.hpp"
#include "../hooks/log.hpp"
#include "../hooks/ue.hpp"
#include "coop.hpp"
#include <Unreal/CoreUObject/UObject/UnrealType.hpp>
#include <Unreal/Property/FMapProperty.hpp>
#include <Unreal/Core/Containers/Map.hpp>

using namespace RC;
using namespace RC::Unreal;

namespace e33::balance {

namespace {

constexpr uint8_t kHP = 1, kAttack = 3, kSpeed = 8;   // E_jRPG_StatType
Rules g_mine;            // from balance.txt or the defaults
std::string g_text;
Rules g_now;             // this fight
std::string g_enemy;     // being put in the arena ("" : none)
std::string g_table;
std::vector<std::string> g_extra;   // still to be put in the arena in this fight
bool g_four = false;     // four heroes: stronger enemies
bool g_mixed = false;    // this fight has extra enemies
int g_level = 0;         // level that this fight's first enemy got its stats for, 0: not known
size_t g_left = 0;       // regular enemies still to come
bool g_filling = false;  // the game is placing the fight's own enemies
bool g_moved_summon = false;   // the enemy being called in got another place

constexpr int kSpots = 4;         // enemies at the start of a fight at most, as in the game's own fights
constexpr int kSpotsCalled = 5;   // with those called in later: Goblu's Lusters take places 2 to 4
constexpr double kMaxRadius = 700;   // of the biggest bosses only a part counts, so that the extra enemy stays in the picture

// Places taken by the fight's regular enemies.
std::vector<int32> regular_spots(UObject* bm)
{
    std::vector<int32> out;
    auto* mp = CastField<FMapProperty>(ue::prop(bm, STR("CurrentBattleEnemies")));
    if (!mp || mp->GetKeyProp()->GetSize() != sizeof(int32)) return out;
    auto* map = static_cast<FScriptMap*>(mp->ContainerPtrToValuePtr<void>(bm));
    const FScriptMapLayout& layout = mp->GetMapLayout();
    for (int32 i = 0; i < map->GetMaxIndex(); ++i)
        if (map->IsValidIndex(i)) out.push_back(*static_cast<int32*>(map->GetData(i, layout)));
    return out;
}

void choose_extra(UObject* bm)
{
    g_extra.clear();
    g_mixed = false;
    g_left = 0;
    std::string encounter, id;
    int engage = 0;
    if (!g_now.on || !game::battle_params(encounter, id, engage)) return;
    const size_t regular = regular_spots(bm).size();
    if (regular > 0 && regular < static_cast<size_t>(kSpots)) g_extra = extra_for(g_now, encounter, coop::role() != coop::Role::Solo);
    if (g_extra.size() > kSpots - regular) g_extra.resize(kSpots - regular);
    g_mixed = !g_extra.empty();
    g_left = regular;
    std::string names;
    for (const auto& e : g_extra) names += (names.empty() ? "" : " ") + e;
    log().write("balance_lineup", JsonObj().add("encounter", encounter).add("regular", static_cast<int64_t>(regular)).add("extra", names));
}

double radius(UObject* bm, UObject* who)
{
    ue::Call c(bm, STR("GetCharacterRadiusForPlacement"));
    if (!c) return 100;
    c.set_object(STR("Character"), who).invoke();
    const double r = c.out_double(STR("ReturnValue"), 100);
    return std::isfinite(r) ? std::clamp(r, 50.0, kMaxRadius) : 100;
}

double half_height(UObject* who)
{
    ue::Call c(ue::get_object(who, STR("CapsuleComponent")), STR("GetScaledCapsuleHalfHeight"));
    if (!c || !c.invoke() || c.param_size(STR("ReturnValue")) != 4) return 90;
    const float h = *static_cast<float*>(c.param_ptr(STR("ReturnValue")));
    return h > 1 && h < 5000 ? h : 90;
}

// Next to the fight's first enemy if this one stands inside another one or nowhere near.
void check_place(UObject* bm, UObject* who)
{
    double at[3], p[3];
    if (!who || !game::location(who, at)) return;
    std::vector<UObject*> foes;
    for (UObject* e : game::enemies()) if (e != who) foes.push_back(e);
    std::sort(foes.begin(), foes.end(), [](UObject* a, UObject* b) { return game::spot(a) < game::spot(b); });
    std::vector<Standing> others;
    double main_z = 0;
    for (UObject* e : foes) {
        if (!game::location(e, p)) continue;
        if (others.empty()) main_z = p[2] - half_height(e);
        others.push_back({p[0], p[1], radius(bm, e)});
    }
    double hx = 0, hy = 0;
    int n = 0;
    for (UObject* h : game::players()) if (game::location(h, p)) { hx += p[0]; hy += p[1]; ++n; }
    const Standing now{at[0], at[1], radius(bm, who)};
    const bool well = others.empty() || n == 0 || stands_well(now, others);
    JsonObj o;
    o.add("spot", static_cast<int64_t>(game::spot(who))).add("well", well).add("radius", now.radius).add("main_radius", others.empty() ? 0.0 : others[0].radius)
        .add("from_x", at[0]).add("from_y", at[1]).add("from_z", at[2]);
    if (!others.empty()) o.add("main_x", others[0].x).add("main_y", others[0].y).add("main_feet_z", main_z);
    if (!well) {
        const Standing to = place_beside(now, others, hx / n, hy / n);
        double spot[3]{to.x, to.y, main_z};
        ue::Call g(bm, STR("AdaptSpawnedCharacterLocation"));   // the ground there
        if (g && g.param_size(STR("BaseLocation")) == sizeof spot && g.param_size(STR("GroundLocation")) == sizeof spot) {
            foes.push_back(who);
            g.set_raw(STR("BaseLocation"), spot).set_object_array(STR("ActorsToIgnore"), foes);
            if (g.invoke()) std::copy_n(static_cast<double*>(g.param_ptr(STR("GroundLocation"))), 3, spot);
        }
        spot[2] += half_height(who);
        ue::Call mv(who, STR("K2_SetActorLocation"));
        if (mv && mv.param_size(STR("NewLocation")) == sizeof spot) mv.set_raw(STR("NewLocation"), spot).set_bool(STR("bSweep"), false).set_bool(STR("bTeleport"), true).invoke();
        o.add("x", spot[0]).add("y", spot[1]).add("z", spot[2]);
    }
    log().write("balance_place", o);
}

// An enemy called in during the fight asks for a place that is taken: without this the game leaves it out, and the boss waits for it.
void redirect_summon(HookCtx& ctx, UFunction* f)
{
    auto* spot = static_cast<int32*>(ue::param_address(ctx, f, STR("BattleSpotIndex")));
    if (!spot) return;
    std::vector<int> taken;
    for (UObject* e : game::enemies()) taken.push_back(game::spot(e));
    if (std::find(taken.begin(), taken.end(), *spot) == taken.end()) return;
    const int to = free_spot(taken, kSpotsCalled);
    log().write("balance_summon", JsonObj().add("enemy", ue::read_param_fname(ctx, f, STR("CharacterHardcodedName"))).add("asked", static_cast<int64_t>(*spot)).add("got", static_cast<int64_t>(to)));
    if (to < 0) return;
    *spot = to;
    g_moved_summon = true;
}

void add_extra(UObject* bm)
{
    const std::vector<std::string> enemies = std::move(g_extra);
    g_extra.clear();   // before the calls: they come back through the same hook
    for (const std::string& enemy : enemies) {
        bool boss = false;
        std::vector<int> taken;
        for (UObject* e : game::enemies()) { taken.push_back(game::spot(e)); boss = boss || ue::get_bool(game::stats(e), STR("IsBoss")); }
        // Next to a boss the highest free place, elsewhere the lowest: enemies that are called in later take the low ones first.
        int spot = boss ? kSpots - 1 : 0;
        while (spot >= 0 && spot < kSpots && std::find(taken.begin(), taken.end(), spot) != taken.end()) spot += boss ? -1 : 1;
        if (spot < 0 || spot >= kSpots) { log().write("balance_error", JsonObj().add("enemy", enemy).add("what", "no free place")); return; }
        ue::Call c(bm, STR("SpawnEnemyOnSpot"));
        c.set_int(STR("BattleSpotIndex"), spot).set_fname(STR("CharacterHardcodedName"), ue::from_utf8(enemy).c_str()).set_bool(STR("NotifyBattleStart"), false);
        const bool called = c.invoke();
        UObject* made = called ? c.out_object(STR("SpawnedEnemy")) : nullptr;
        log().write("balance_extra", JsonObj().add("enemy", enemy).add("spot", static_cast<int64_t>(spot)).add("added", made != nullptr).add("class", ue::short_name(made)));
        if (boss) check_place(bm, made);   // elsewhere the game lines them all up right after this
    }
}

constexpr const char* kTemplate =
    "# E33 Coop - stronger enemies when four heroes are in the fight. Read when the game starts. The host's file counts.\r\n"
    "# name = HP, speed, attack   in percent more. Remove the # in front of a line to change it.\r\n"
    "# boss = 25, 15, 15\r\n"
    "# mini = 20, 15, 10\r\n"
    "# normal = 15, 10, 10\r\n"
    "# One enemy only, by its name in the game's files:\r\n"
    "# MM_MirrorRenoir = 30, 15, 15\r\n"
    "# Normal fights are filled up to four enemies, some bosses get helpers, with any number of heroes. These are the numbers for those fights with four heroes, normal enemies and bosses:\r\n"
    "# mixed = 5, 10, 5\r\n"
    "# mixed_boss = 15, 10, 10\r\n"
    "# No extra enemy, or other ones (three at most), in one fight:\r\n"
    "# extra SM_Eveque*1 = none\r\n"
    "# extra SC_LampMaster = SC_Hexga, SC_CultistHeavy\r\n"
    "# No extra enemies:\r\n"
    "# extra off\r\n"
    "# Goblu's own skills and the hits of the Petanks' helpers as in the game:\r\n"
    "# skills off\r\n"
    "# The enemies of Spring Meadows and their variants, when an attack of theirs lands: most turns of Shell for a Portier's slam, shields for each ally of a Portier, AP that a Lancelier's slow attack takes,\r\n"
    "# percent of the health it takes that a Volester gets back, percent of an ally's health that an Abbest heals:\r\n"
    "# landed = 3, 1, 1, 25, 20\r\n"
    "# landed off\r\n"
    "# Merchant and arena fights with one hero, as in the game:\r\n"
    "# duo off\r\n"
    "# Plates of an enemy at the start of a fight, 0 to 10 (also: plates boss, plates normal, plates chromatic, plates merchant):\r\n"
    "# plates SM_Boss_Eveque = 3\r\n"
    "# plates SM_Portier = 2\r\n"
    "# Percent of a hit that each plate blocks, and percent of an enemy's health that one attack can take at most, with one plate and with ten:\r\n"
    "# plate = 9.5, 20, 5\r\n"
    "# Plates that go when the enemy is broken (yellow bar), whoever does it:\r\n"
    "# break_plates = 1\r\n"
    "# While any enemy is broken, its plates are ignored: percent more physical damage, percent of its health that one attack can take at most (0: no limit):\r\n"
    "# broken = 20, 25\r\n"
    "# Plates that a skill takes off by itself, and with full charges (Overcharge), the right Stain spent (Lune) or Foretell on the enemy (Sciel). 0, 0: none.\r\n"
    "# Only Overcharge does so far. The others here are examples; counter:Maelle is Maelle's counterattack:\r\n"
    "# breaker UnleashCharge = 0, 1\r\n"
    "# breaker PerfectBreak_Gustave = 2, 2\r\n"
    "# breaker RockSlide = 2, 2\r\n"
    "# breaker counter:Maelle = 1, 1\r\n"
    "# No skill does, only a Break:\r\n"
    "# breakers off\r\n"
    "# Skills that go past plates and limit when they cash in what they build up (Percee: its parries), on or off:\r\n"
    "# pierce Percee on\r\n"
    "# Armor of a heavy, a medium and a light picto, in percent of an ordinary enemy's attack where pictos of its level lie, and how hard it is for armor to stop a big hit:\r\n"
    "# picto_armor = 18, 10, 5, 25\r\n"
    "# One picto, by its name inside the game: heavy, medium, light, none, or a number of armor:\r\n"
    "# picto HealingMark = heavy\r\n"
    "# Heroes without armor, Defense against every hit as in the game (plates stay):\r\n"
    "# hero_armor off\r\n"
    "# No plates, no armor and nothing extra on a broken enemy, all as in the game:\r\n"
    "# armor off\r\n"
    "# Frost: percent of an enemy's usual speed that each frost takes, frost of an ice hit, and one more for this many percent of the health it takes:\r\n"
    "# frost = 5, 2, 8\r\n"
    "# Frozen at this many percent of its own speed, turns it misses, percent less physical damage, percent more fire damage from the skill that thaws it:\r\n"
    "# freeze = 50, 1, 75, 50\r\n"
    "# After a freeze that nobody thawed: turns, percent slower, percent more physical and earth damage. No frost during those turns:\r\n"
    "# after_freeze = 3, 25, 25\r\n"
    "# Whose fire skills thaw: an ally's (any, next = only from the place beside, off), and the other side's when they hit (on, off):\r\n"
    "# thaw = any, on\r\n"
    "# No frost, ice as in the game:\r\n"
    "# frost off\r\n"
    "# Bleed of Sciel's skills in Twilight, one stack for each Sun and Moon card in it: percent of the skill's damage that each stack does, turns, most stacks on one enemy:\r\n"
    "# bleed = 10, 3, 12\r\n"
    "# Fewer stacks from one skill, in percent (0: no bleed), by the game's inner name:\r\n"
    "# bleeds SealedFate = 50\r\n"
    "# Harvest uses the stacks up: percent of health that each one heals all heroes by, at most, stacks that raise one fallen hero, all of them (0: never), and their health:\r\n"
    "# harvest = 5, 30, 4, 8, 30\r\n"
    "# End Slice uses them up: percent of the damage that was left, at once:\r\n"
    "# end_slice = 200\r\n"
    "# bleed off\r\n"
    "# Percent of the plates that count against Sciel's own hits in Twilight (100: all, as for everyone):\r\n"
    "# twilight_plates = 50\r\n"
    "# Shock: stacks of a critical lightning hit, and one more for this many percent of the health it takes, percent of a hit that jumps to each neighbor at full stacks, turns, turns of Conductive Shock:\r\n"
    "# shock = 1, 3, 50, 1, 3\r\n"
    "# Overloaded: an enemy takes the percent of its health that its Break bar holds, divided by this, in stacks; heroes and enemies whose bar is no measure; such bosses; turns; percent more elemental damage:\r\n"
    "# overload = 3, 13, 30, 3, 25\r\n"
    "# No shock, lightning as in the game:\r\n"
    "# shock off\r\n"
    "# Wards of an enemy at the start of a fight, 0 to 10 (also: wards boss, wards normal, wards chromatic, wards merchant). While one is up, no frost and no shock:\r\n"
    "# wards SM_Boss_Eveque = 1\r\n"
    "# Elemental damage that each Ward takes, in percent of an ordinary enemy's health at that level, and Wards that a boss gets back after a freeze or Overloaded:\r\n"
    "# ward = 35, 1\r\n"
    "# wards off\r\n"
    "# No change at all:\r\n"
    "# off\r\n";

void load()
{
    g_mine = defaults();
    std::vector<std::string> bad;
    std::string from = "defaults";
    const std::string arg = ue::to_utf8(cmdline::arg(L"e33balance"));
    if (arg == "0") { g_mine.on = false; from = "option"; }
    else if (cmdline::test_mode()) {   // a test always has the same numbers, but for what its scenario changes: "-e33rules=plates=SM_Boss_Eveque=10"
        if (const std::string rules = ue::to_utf8(cmdline::arg(L"e33rules")); !rules.empty()) { g_mine = parse(rules, g_mine, &bad); from = "scenario"; }
    } else {
        const auto path = cmdline::mod_dir_path() / L"balance.txt";
        std::error_code ec;
        if (std::ifstream f(path, std::ios::binary); f) {
            const std::string t{std::istreambuf_iterator<char>(f), {}};
            g_mine = parse(t, g_mine, &bad);
            from = "balance.txt";
        } else if (!std::filesystem::exists(path, ec)) {
            std::ofstream(path, std::ios::binary) << kTemplate;
        }
    }
    g_text = text(g_mine);
    if (g_text.size() > 4000) { g_mine = defaults(); g_text = text(g_mine); from = "defaults, file too long"; }   // the message to the others holds 4096
    std::string b;
    for (const auto& l : bad) b += (b.empty() ? "" : " | ") + l;
    log().write("balance_rules", JsonObj().add("from", from).add("rules", g_text).add("unreadable", b));
}

} // namespace

// The host's answer goes to the others with the rules, so that the same enemies join everywhere.
const std::string& mine()
{
    if (const bool jump = game::jump_learned(); jump != g_mine.jump) {
        g_mine.jump = jump;
        g_text = text(g_mine);
        log().write("balance_jump", JsonObj().add("learned", jump));
    }
    return g_text;
}
bool duo_on() { return g_mine.on && g_mine.duo; }
const Rules& now() { return g_now; }
const Rules& planned() { return game::in_battle() ? g_now : g_mine; }
int fight_level() { return g_level; }
bool skills_on() { return g_now.on && g_now.skills; }
bool shock_planned() { return planned().on && planned().shock_on; }
bool frost_planned() { return planned().on && planned().frost_on; }
bool bleed_planned() { return planned().on && planned().bleed_on; }
bool skills_planned() { return game::in_battle() ? skills_on() : g_mine.on && g_mine.skills; }

void init(HookBus& bus)
{
    load();
    using game::path::fn;
    // The heroes are already there: the game puts them in the arena first.
    bus.pre(fn(game::path::BattleMgr, L"SpawnEnemies"), [](HookCtx& ctx, UFunction*) {
        const size_t heroes = game::players().size();
        std::string from = "own";
        mine();
        g_now = g_mine;
        if (coop::role() == coop::Role::Client) {
            std::string sent;
            if (coop::host_balance(sent)) { g_now = from_host(sent); from = "host"; }
            else from = "own, host not heard yet";
        }
        const std::string rules = text(g_now);
        g_four = heroes == 4;
        g_level = 0;
        log().write("balance_fight", JsonObj().add("heroes", static_cast<int64_t>(heroes)).add("on", g_now.on && g_four).add("from", from).add("rules", rules));
        choose_extra(ctx.Context);
        g_filling = true;
    });
    bus.post(fn(game::path::BattleMgr, L"SpawnEnemies"), [](HookCtx&, UFunction*) {
        if (!g_extra.empty()) log().write("balance_error", JsonObj().add("enemy", g_extra.front()).add("what", "extra enemy not added"));
        g_extra.clear();
        g_filling = false;
    });
    bus.pre(fn(game::path::BattleMgr, L"SpawnEnemyOnSpot"), [](HookCtx& ctx, UFunction* f) {
        g_enemy = ue::read_param_fname(ctx, f, STR("CharacterHardcodedName"));
        g_moved_summon = false;
        if (!g_filling && g_mixed) redirect_summon(ctx, f);
    });
    bus.post(fn(game::path::BattleMgr, L"SpawnEnemyOnSpot"), [](HookCtx& ctx, UFunction* f) {
        g_enemy.clear();
        if (g_moved_summon) check_place(ctx.Context, ue::read_out_object(ctx, f, STR("SpawnedEnemy")));
        g_moved_summon = false;
        if (!g_extra.empty() && g_left > 0 && --g_left == 0) add_extra(ctx.Context);
    });
    static const wchar_t* compute = L"/Game/Gameplay/Battle/ScalingSystem/FL_EnemyScalingHelpers.FL_EnemyScalingHelpers_C:ComputeCharacterStats";
    bus.pre(compute, [](HookCtx& ctx, UFunction* f) {
        UObject* t = g_enemy.empty() ? nullptr : ue::read_param_object(ctx, f, STR("ArchetypeDT"));
        g_table = t ? ue::short_name(t) : std::string();
    });
    bus.post(compute, [](HookCtx& ctx, UFunction* f) {
        if (g_enemy.empty()) return;
        const std::string k = kind(g_table, g_enemy);
        const Change* c = g_four ? find(g_now, k, g_enemy, g_mixed) : nullptr;
        JsonObj o;
        const int level = static_cast<int>(ue::read_param_int(ctx, f, STR("EncounterLevel")).value_or(0));
        if (g_level == 0 && level > 0 && level < 1000) g_level = level;
        o.add("enemy", g_enemy).add("level", level).add("table", g_table).add("kind", k).add("changed", c != nullptr);
        FProperty* p = nullptr;
        auto* map = static_cast<FScriptMap*>(ue::out_param_address(ctx, f, STR("Stats"), &p));
        auto* mp = CastField<FMapProperty>(p);
        if (!map || !mp || mp->GetValueProp()->GetSize() != sizeof(double)) { log().write("balance_error", o.add("what", "stats not found")); return; }
        const FScriptMapLayout& layout = mp->GetMapLayout();
        for (int32 i = 0; i < map->GetMaxIndex(); ++i) {
            if (!map->IsValidIndex(i)) continue;
            auto* pair = static_cast<uint8_t*>(map->GetData(i, layout));
            const uint8_t stat = *pair;
            if (stat != kHP && stat != kAttack && stat != kSpeed) continue;
            const char* name = stat == kHP ? "hp" : stat == kAttack ? "attack" : "speed";
            auto* v = reinterpret_cast<double*>(pair + layout.ValueOffset);
            o.add((std::string(name) + "_game").c_str(), *v);
            if (c) *v = scaled(*v, stat == kHP ? c->hp : stat == kAttack ? c->attack : c->speed);
            o.add(name, *v);
        }
        log().write("balance_enemy", o);
    });
}

} // namespace e33::balance
