#include "measure.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <vector>

#include "../common/jsonlog.hpp"
#include "../hooks/game.hpp"
#include "../hooks/log.hpp"
#include "../hooks/reflect.hpp"
#include "../hooks/ue.hpp"
#include "../sync/fight_stats.hpp"

using namespace RC;
using namespace RC::Unreal;

namespace e33::testrunner::measure {

namespace {

constexpr int kWeaponKind = 1, kPictoKind = 2;   // Item_Type in the game's item table (build 116 test)

std::string low(std::string s)
{
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string json_of(const reflect::Leaves& l)
{
    JsonObj o;
    for (const auto& [k, v] : l) o.add(k, v);
    return o.str();
}

// Big lists go into files of their own next to the log.
void write_text(const std::string& file, const std::string& lines)
{
    std::ofstream f(std::filesystem::path(launch_args().run_dir) / ("data_" + file + ".jsonl"), std::ios::binary | std::ios::app);
    f << lines;
}
void write_line(const std::string& file, const JsonObj& line) { write_text(file, line.str() + "\n"); }

// What a function without inputs gives back.
bool outputs(UObject* o, const std::wstring& name, reflect::Leaves& out)
{
    UFunction* f = o ? o->GetFunctionByNameInChain(name.c_str()) : nullptr;
    if (!f) return false;
    std::vector<FProperty*> params;
    for (FProperty* p : TFieldRange<FProperty>(f, EFieldIterationFlags::IncludeDeprecated)) {
        if (!p->HasAnyPropertyFlags(EPropertyFlags::CPF_Parm)) continue;
        if (!p->HasAnyPropertyFlags(EPropertyFlags::CPF_OutParm) || p->HasAnyPropertyFlags(EPropertyFlags::CPF_ReferenceParm)) return false;   // something it wants to be told
        params.push_back(p);
    }
    ue::Call c(o, name.c_str());
    if (params.empty() || !c || !c.invoke()) return false;
    for (FProperty* p : params) reflect::flatten(p, c.param_ptr(p->GetName().c_str()), ue::to_utf8(name) + ":" + reflect::clean_name(p->GetName()), out);
    return true;
}

// Every plain question about stats that an object of the game answers.
reflect::Leaves ask_stats(UObject* o)
{
    static std::map<UClass*, std::vector<std::wstring>> known;
    auto& names = known[o->GetClassPrivate()];
    reflect::Leaves out;
    if (names.empty()) {
        std::string told;
        for (const std::string& n : game::function_names(o, {"stat", "maxhp"}, 60)) {
            const std::string l = low(n);
            told += (told.empty() ? "" : "; ") + game::function_signature(o, n);
            if (l.rfind("get", 0) != 0 && l.rfind("compute", 0) != 0) continue;
            reflect::Leaves try_it;
            if (outputs(o, ue::from_utf8(n), try_it)) names.push_back(ue::from_utf8(n));
        }
        if (names.empty()) names.push_back(L"-");
        std::string asked;
        for (const auto& n : names) asked += (asked.empty() ? "" : " ") + ue::to_utf8(n);
        log().write("dt_functions", JsonObj().add("class", ue::short_name(o->GetClassPrivate())).add("asked", asked).add("all", told));
    }
    for (const auto& n : names) outputs(o, n, out);
    return out;
}

int64_t points_left(UObject* cd)
{
    reflect::Leaves l;
    if (!outputs(cd, L"GetAttributePointsToAssign", l)) return -1;
    for (const auto& [k, v] : l) return std::atoll(v.c_str());
    return -1;
}

int assign(UObject* cd, int attribute, int points)
{
    int done = 0;
    for (; done < points; ++done) {
        const int64_t before = points_left(cd);
        if (before <= 0) break;
        ue::Call c(cd, STR("AssignPointToAttribute"));
        if (!c || c.set_first_int(attribute).empty() || !c.invoke() || points_left(cd) >= before) break;
    }
    return done;
}

void reset_points(UObject* cd)
{
    ue::Call c(cd, STR("ResetAssignedAttributePoints"));
    if (c) c.invoke();
}

void refresh(UObject* cd)
{
    ue::Call c(cd, STR("Update Attribute Stats"));
    if (c) c.invoke();
}

bool set_level(UObject* cd, int64_t level)
{
    ue::Call c(cd, STR("SetLevel"));
    return c && c.set_int(STR("NewLevel"), level).invoke() && ue::get_int(cd, STR("CurrentLevel"), -1) == level;
}

// Which number each attribute has, and which number the Defense stat has: two points in one attribute alone, then what went up.
struct Attributes { int vitality = -1, might = -1, agility = -1, defense = -1, luck = -1, defense_stat = 0; };

std::map<int, double> attribute_stats(UObject* cd)   // by E_jRPG_StatType
{
    reflect::Leaves l;
    refresh(cd);
    outputs(cd, L"GetAttributeStats", l);
    std::map<int, double> out;
    for (const auto& [k, v] : l)
        if (const auto open = k.rfind('{'); open != std::string::npos) out[std::atoi(k.c_str() + open + 1)] = std::atof(v.c_str());
    return out;
}

const Attributes& find_attributes(UObject* cd, const std::string& hero)
{
    static Attributes at;
    if (at.might >= 0) return at;
    reset_points(cd);
    const auto none = attribute_stats(cd);
    std::map<int, std::map<int, double>> up;   // attribute, stat -> how much more
    for (int a = 0; a < 8; ++a) {
        const int got = assign(cd, a, 2);
        JsonObj more;
        for (const auto& [stat, v] : attribute_stats(cd)) {
            const auto it = none.find(stat);
            const double by = v - (it == none.end() ? 0 : it->second);
            if (std::abs(by) < 1e-9) continue;
            more.add(std::to_string(stat), by);
            if (got > 0) up[a][stat] = by;
        }
        log().write("dt_attribute", JsonObj().add("hero", hero).add("attribute", a).add("points", got).raw("more", more.str()));
        reset_points(cd);
    }
    refresh(cd);
    // The attribute that raises a stat the most is that stat's own (some raise a second one a little).
    std::set<int> taken;
    auto best = [&](auto stat_ok, int* stat_found = nullptr) {
        int pick = -1;
        double most = 0;
        for (const auto& [a, stats] : up)
            for (const auto& [stat, by] : stats)
                if (!taken.count(a) && stat_ok(stat) && by > most) { most = by; pick = a; if (stat_found) *stat_found = stat; }
        if (pick >= 0) taken.insert(pick);
        return pick;
    };
    at.vitality = best([](int s) { return s == 1; });
    at.might = best([](int s) { return s == 3; });
    at.defense = best([](int s) { return s != 1 && s != 3 && s != 8 && s != 9; }, &at.defense_stat);
    at.agility = best([](int s) { return s == 8; });
    at.luck = best([](int s) { return s == 9; });
    log().write("dt_attributes", JsonObj().add("vitality", at.vitality).add("might", at.might).add("agility", at.agility).add("defense", at.defense).add("luck", at.luck).add("defense_stat", at.defense_stat));
    return at;
}

// damage: all in Might, then Vitality. tank: half Vitality, half Defense. mixed: a third each. More than 99 in one isn't possible.
void spend(UObject* cd, const Attributes& at, const std::string& how)
{
    reset_points(cd);
    auto assign = [cd](int attribute, int points) { return attribute < 0 ? 0 : measure::assign(cd, attribute, points); };
    int all = static_cast<int>(std::max<int64_t>(0, points_left(cd)));
    if (how == "none") all = 0;
    if (how == "damage") all -= assign(at.might, all);
    else if (how == "tank") all -= assign(at.vitality, all / 2);
    else if (all > 0) { const int part = all / 3; all -= assign(at.vitality, part); all -= assign(at.might, part); }
    if (how != "damage") all -= assign(at.defense, all);
    for (int a : {at.vitality, at.defense, at.might}) if (all > 0) all -= assign(a, all);
    refresh(cd);
}

std::string find_item(const std::map<std::string, UObject*>& items, const std::string& name)
{
    for (const auto& [n, o] : items) if (o && low(n) == low(name)) return n;
    return {};
}

bool item_level(UObject* item, int64_t level)
{
    ue::Call c(item, STR("ChangeLevel"));
    if (!c) return false;
    c.set_int(STR("NewLevel"), level).invoke();
    return ue::get_int(item, STR("CurrentLevel"), -1) == level;
}

int g_level = 0;             // forced level of the enemies
bool g_curve = false;
std::vector<std::string> g_pictos;

// --- Tables -----------------------------------------------------------------------------------

bool wanted_table(const std::string& name)
{
    for (const char* w : {"DT_EnemyArchetype", "DT_jRPG_Enemies", "DT_jRPG_Encounters", "DT_jRPG_Levels", "DT_LevelData", "DT_Balancing", "Scaling", "Attribute", "DT_jRPG_Items", "Pictos", "ItemLevel", "DT_Skill"})
        if (name.find(w) != std::string::npos) return true;
    return false;
}

void write_tables(const std::string& only = {})
{
    static std::set<std::string> done;
    std::string names, others;
    for (UObject* t : game::data_tables()) {
        const std::string name = ue::to_utf8(t->GetName());
        if (!only.empty() && name.find(only) == std::string::npos) continue;
        if (!wanted_table(name)) { others += (others.empty() ? "" : " ") + name; continue; }
        if (!done.insert(name).second) continue;
        UStruct* st = nullptr;
        const auto rows = game::data_table_rows(t, st);
        std::string lines;
        names += (names.empty() ? "" : " ") + name + ":" + std::to_string(rows.size());
        for (const auto& [key, mem] : rows) {
            if (!mem || !st) continue;
            reflect::Leaves l;   // (a table can be thousands of lines: written in one go)
            for (FProperty* p : TFieldRange<FProperty>(st, EFieldIterationFlags::IncludeSuper)) reflect::flatten(p, p->ContainerPtrToValuePtr<void>(mem), reflect::clean_name(p->GetName()), l);
            lines += JsonObj().add("row", key).raw("v", json_of(l)).str() + "\n";
        }
        write_text("table_" + name, lines);
    }
    log().write("dt_tables", JsonObj().add("written", names).add("others", others));
}

// --- Pictos -----------------------------------------------------------------------------------

void list_pictos()
{
    for (UObject* t : game::data_tables()) {
        UStruct* st = nullptr;
        const auto rows = game::data_table_rows(t, st);
        FProperty* id = st ? ue::struct_member(st, STR("Item_HardcodedName")) : nullptr;
        FProperty* kind = st ? ue::struct_member(st, STR("Item_Type")) : nullptr;
        if (!id || !kind || kind->GetSize() != 1) continue;
        std::vector<std::string> found;
        for (const auto& [key, mem] : rows) {
            if (!mem || *kind->ContainerPtrToValuePtr<uint8_t>(mem) != kPictoKind) continue;
            const std::string n = ue::to_utf8(id->ContainerPtrToValuePtr<FName>(mem)->ToString());
            if (n != "None" && low(n).find("placeholder") == std::string::npos && std::find(found.begin(), found.end(), n) == found.end()) found.push_back(n);
        }
        if (found.size() > g_pictos.size()) g_pictos = std::move(found);
    }
    log().write("dt_picto_list", JsonObj().add("count", static_cast<int64_t>(g_pictos.size())));
}

void read_picto(const std::string& name)
{
    std::string err;
    std::string key = find_item(game::item_instances_by_name(), name);
    if (key.empty()) {
        game::economy_apply("item:" + name, 1, err);
        key = find_item(game::item_instances_by_name(), name);
    }
    const auto items = game::item_instances_by_name();
    const auto it = items.find(key);
    if (key.empty() || it == items.end() || !it->second) { write_line("pictos", JsonObj().add("picto", name).add("err", "not added " + err)); return; }
    UObject* item = it->second;
    const int64_t was = ue::get_int(item, STR("CurrentLevel"), 1);
    for (int level : {1, 5, 10, 15, 20, 25, 30, 33}) {
        const bool ok = item_level(item, level);
        reflect::Leaves l = ask_stats(item);
        if (level == 1 || level == 33) for (auto& x : reflect::object_fields(item, {STR("Uber"), STR("On"), STR("Texture")})) l.push_back(std::move(x));
        write_line("pictos", JsonObj().add("picto", name).add("level", level).add("ok", ok).add("is", ue::get_int(item, STR("CurrentLevel"), -1)).raw("v", json_of(l)));
    }
    item_level(item, was);
}

// --- Heroes ----------------------------------------------------------------------------------

const std::vector<std::string> kHeroes = {"Frey", "Lune", "Maelle", "Sciel"};
const std::vector<int> kLevels = {1, 3, 5, 8, 12, 17, 20, 25, 33, 45, 60, 80, 99};
const std::vector<std::string> kSpends = {"none", "damage", "tank", "mixed"};

void read_hero(const std::string& hero, int level, const std::string& how)
{
    UObject* cd = game::character_data(hero);
    if (!cd) { log().write("dt_error", JsonObj().add("what", "no hero " + hero)); return; }
    const bool ok = set_level(cd, level);
    static const Attributes unknown;
    const Attributes& at = level >= 3 ? find_attributes(cd, hero) : unknown;
    if (level < 3 && how != "none") return;   // no points to spend yet
    spend(cd, at, how);
    reflect::Leaves l = ask_stats(cd);
    if (how == "none" && level == 1) for (auto& x : reflect::object_fields(cd, {STR("Uber"), STR("Texture"), STR("Skill")})) l.push_back(std::move(x));
    write_line("heroes", JsonObj().add("hero", hero).add("level", level).add("how", how).add("ok", ok).add("left", points_left(cd))
        .add("hp", ue::get_double(cd, STR("CurrentHP"), -1)).raw("v", json_of(l)).raw("assigned", json_of(reflect::field(cd, STR("AssignedAttributePoints")))));
}

// --- Defense ---------------------------------------------------------------------------------

double* stat_at(UObject* stats, const wchar_t* map, int index)
{
    std::vector<std::pair<void*, void*>> pairs;
    FProperty* value = nullptr;
    if (!reflect::map_pairs(stats, map, pairs, nullptr, &value) || !value || value->GetSize() != sizeof(double)) return nullptr;
    for (auto& [k, v] : pairs) if (*static_cast<uint8_t*>(k) == index) return static_cast<double*>(v);
    return nullptr;
}

// The game's own formula, for many attacks and Defense values.
void ask_formula(UObject* damages, const std::string& by, const std::string& on)
{
    for (double defense : {0.0, 1.0, 3.0, 10.0, 26.0, 67.0, 118.0, 220.0, 547.0, 1000.0, 2000.0})
        for (double attack : {10.0, 50.0, 200.0, 1000.0, 5000.0, 20000.0}) {
            ue::Call c(damages, STR("CalculateDefense"));
            if (!c || c.param_size(STR("AttackPower")) != 8 || c.param_size(STR("Defense")) != 8) { log().write("dt_error", JsonObj().add("what", "CalculateDefense: " + game::function_signature(damages, "CalculateDefense"))); return; }
            const bool ok = c.set_double(STR("AttackPower"), attack).set_double(STR("Defense"), defense).invoke();
            write_line("formula", JsonObj().add("by", by).add("on", on).add("attack", attack).add("defense", defense).add("ok", ok).add("gives", c.out_double(STR("ReturnValue"), -1)));
        }
}

// One change for each turn of a hero: nothing, then every stat whose meaning isn't known, then the one that lowered the damage with other values.
struct Try { int stat = 0; double value = 0; };
struct Curve {
    std::map<std::string, int> turns;            // by hero
    std::map<std::string, std::map<int, double>> first;   // hero, stat -> damage of the first hit that turn
    std::map<UObject*, std::map<std::pair<bool, int>, double>> old;
    int defense = 0;
    std::string hero;
    Try now;
    bool waiting = false;
} g_c;

const std::vector<int> kUnknown = {4, 5, 6, 7, 10};
const std::vector<double> kValues = {0, 10, 30, 100, 300, 1000, 2000};

void put_back()
{
    for (auto& [stats, list] : g_c.old)
        for (auto& [key, v] : list) if (double* p = stat_at(stats, key.first ? STR("CharacterBaseStats") : STR("CharacterCurrentStats"), key.second)) *p = v;
    g_c.old.clear();
}

} // namespace

void on_turn(UObject* actor, bool counter, int turn)
{
    if (turn == 1 && g_level > 0) write_tables(g_curve ? "" : "Archetype");   // those of the enemies are loaded now
    if (!g_curve) return;
    put_back();
    g_c.waiting = false;
    if (counter || !game::is_player(actor)) return;
    g_c.hero = game::hardcoded_name(actor);
    const int n = g_c.turns[g_c.hero]++;
    g_c.now = {};
    if (n >= 1 && n <= static_cast<int>(kUnknown.size())) g_c.now = {kUnknown[static_cast<size_t>(n) - 1], 300};
    else if (n > static_cast<int>(kUnknown.size())) {
        if (!g_c.defense) {   // the stat with which the first hit did clearly less than without a change
            std::map<int, int> votes;
            for (auto& [hero, list] : g_c.first)
                for (auto& [stat, dealt] : list) if (stat && list.count(0) && dealt < list[0] * 0.9) ++votes[stat];
            for (auto& [stat, v] : votes) if (!g_c.defense || v > votes[g_c.defense]) g_c.defense = stat;
            log().write("dt_defense_stat", JsonObj().add("stat", g_c.defense).add("votes", static_cast<int64_t>(votes.size())), turn);
        }
        if (g_c.defense) g_c.now = {g_c.defense, kValues[(static_cast<size_t>(n) - kUnknown.size() - 1) % kValues.size()]};
    }
    int changed = 0;
    if (g_c.now.stat)
        for (UObject* e : game::enemies()) {
            UObject* st = game::stats(e);
            for (bool base : {false, true})
                if (double* p = stat_at(st, base ? STR("CharacterBaseStats") : STR("CharacterCurrentStats"), g_c.now.stat)) {
                    g_c.old[st].emplace(std::make_pair(base, g_c.now.stat), *p);
                    *p = g_c.now.value;
                    ++changed;
                }
        }
    g_c.waiting = true;
    log().write("dt_set", JsonObj().add("hero", g_c.hero).add("n", n).add("stat", g_c.now.stat).add("value", g_c.now.value).add("changed", changed), turn);
}

void set_enemy_level(const std::string& encounter, int level)
{
    g_level = level;
    if (level <= 0) return;
    int64_t was = -999;
    std::string where;
    for (UObject* t : game::data_tables()) {
        if (ue::to_utf8(t->GetName()).find("DT_jRPG_Encounters") == std::string::npos) continue;
        UStruct* st = nullptr;
        const auto rows = game::data_table_rows(t, st);
        FProperty* p = st ? ue::struct_member(st, STR("EncounterLevelOverride")) : nullptr;
        if (!p || p->GetSize() != 4) { where += " no EncounterLevelOverride in " + ue::to_utf8(t->GetName()); continue; }
        for (const auto& [key, mem] : rows)
            if (mem && key == encounter) { auto* v = p->ContainerPtrToValuePtr<int32>(mem); was = *v; *v = level; where += " " + ue::to_utf8(t->GetName()); }
    }
    log().write("dt_enemy_level", JsonObj().add("encounter", encounter).add("level", level).add("was", was).add("where", where));
}

bool apply_builds(const json::Value& builds, std::string& err)
{
    if (!builds.is_object()) return true;
    for (const auto& [hero, b] : builds.obj) {
        UObject* cd = game::character_data(hero);
        if (!cd) { err = "builds: no hero " + hero; return false; }
        const int64_t level = b["level"].as_int(1);
        if (!set_level(cd, level)) { err = "builds: SetLevel failed for " + hero; return false; }
        const Attributes& at = find_attributes(cd, hero);
        spend(cd, at, b["attributes"].as_string("mixed"));
        uint64_t h = 0;
        game::Worn worn;
        game::character_build(hero, h, nullptr, &worn);
        std::string got;
        for (size_t i = 0; i < b["pictos"].size() && i < 3; ++i) {
            const std::string name = b["pictos"][i].as_string("");
            std::string why;
            if (find_item(game::item_instances_by_name(), name).empty()) game::economy_apply("item:" + low(name), 1, why);
            const auto items = game::item_instances_by_name();
            const std::string key = find_item(items, name);
            if (key.empty()) { got += " " + name + ":missing"; continue; }
            const bool ok = item_level(items.at(key), b["picto_level"].as_int(1));
            worn[{kPictoKind, static_cast<int>(i)}] = key;
            got += " " + key + (ok ? "" : ":level failed");
        }
        const bool dressed = b["pictos"].size() == 0 || game::dress(hero, worn);
        bool weapon = false;
        for (const auto& [place, item] : worn) {
            if (place.first != kWeaponKind) continue;
            const auto items = game::item_instances_by_name();
            if (const auto it = items.find(item); it != items.end() && it->second) weapon = item_level(it->second, b["weapon"].as_int(1));
        }
        refresh(cd);
        ue::Call d(cd, STR("DispatchModificationsIfPossible"));
        if (d) d.set_string(STR("DebugReason"), STR("E33Coop test")).invoke();
        log().write("dt_build", JsonObj().add("hero", hero).add("level", ue::get_int(cd, STR("CurrentLevel"), -1)).add("attributes", b["attributes"].as_string("mixed"))
            .add("points_left", points_left(cd)).add("weapon_ok", weapon).add("pictos", got).add("dressed", dressed)
            .raw("assigned", json_of(reflect::field(cd, STR("AssignedAttributePoints")))).raw("stats", json_of(ask_stats(cd))));
    }
    ue::Call heal(ue::get_object(game::controller(), STR("AC_jRPG_CharactersManager")), STR("FullHealAllCharacters"));
    if (heal) heal.invoke();
    return true;
}

bool step(const json::Value& st, bool first)
{
    static size_t at = 0;
    if (first) at = 0;
    const std::string what = st["what"].as_string("");
    if (what == "pictos") {
        if (first) { list_pictos(); return g_pictos.empty(); }
        if (at < g_pictos.size()) read_picto(g_pictos[at++]);
        return at >= g_pictos.size();
    }
    if (what == "heroes") {
        const size_t all = kHeroes.size() * kLevels.size() * kSpends.size();
        if (at < all) {
            const size_t i = at++;
            read_hero(kHeroes[i / (kLevels.size() * kSpends.size())], kLevels[(i / kSpends.size()) % kLevels.size()], kSpends[i % kSpends.size()]);
        }
        return at >= all;
    }
    write_tables();
    return true;
}

void init(HookBus& bus, const json::Value& scenario)
{
    g_curve = scenario["defense_curve"].as_bool(false);
    g_level = static_cast<int>(scenario["enemy_level"].as_int(0));
    if (g_level > 0) {
        static const wchar_t* compute = L"/Game/Gameplay/Battle/ScalingSystem/FL_EnemyScalingHelpers.FL_EnemyScalingHelpers_C:ComputeCharacterStats";
        bus.pre(compute, [](HookCtx& ctx, UFunction* f) {
            // The level comes in as a number of its own: made the wanted one here too, in case the area has the last word on the fight's.
            JsonObj in;
            int set = 0;
            for (FProperty* p : TFieldRange<FProperty>(f, EFieldIterationFlags::IncludeDeprecated)) {
                if (!p->HasAnyPropertyFlags(EPropertyFlags::CPF_Parm)) continue;
                const std::wstring name = p->GetName();
                int size = 0;
                void* v = p->HasAnyPropertyFlags(EPropertyFlags::CPF_OutParm) ? nullptr : ue::param_address(ctx, f, name.c_str(), &size);
                if (!v) { in.add(ue::to_utf8(name), "out"); continue; }
                reflect::Leaves l;
                reflect::flatten(p, v, ue::to_utf8(name), l);
                for (size_t i = 0; i < l.size() && i < 12; ++i) in.add(l[i].first, l[i].second);
                if (size == 4 && CastField<FIntProperty>(p) && low(ue::to_utf8(name)).find("level") != std::string::npos) { *static_cast<int32*>(v) = g_level; ++set; }
            }
            log().write("dt_compute", JsonObj().add("wanted_level", g_level).add("set_here", set).raw("in", in.str()));
        });
    }
    if (g_curve)
        bus.post(game::path::fn(game::path::Stats, L"ReceiveDamageFromObject"), [](HookCtx& ctx, UFunction* f) {
            UObject* damages = ue::read_out_object(ctx, f, STR("BattleDamages"));
            UObject* target = ue::component_owner(ctx.Context);
            UObject* by = damages ? ue::component_owner(ue::get_object(damages, STR("SourceCharacter"))) : nullptr;
            if (!by || !target) return;
            static bool asked[2]{};
            if (bool& done = asked[game::is_player(by)]; !done) {
                done = true;
                ask_formula(damages, game::hardcoded_name(by), game::hardcoded_name(target));
            }
            if (!g_c.waiting || !game::is_player(by) || game::hardcoded_name(by) != g_c.hero || ue::get_bool(damages, STR("IsCriticalHit"))) return;
            const auto* dealt = static_cast<const double*>(ue::out_param_address(ctx, f, STR("DamageDealt")));
            if (!dealt || *dealt <= 0) return;
            g_c.waiting = false;
            if (g_c.now.stat == 0 || !g_c.defense) g_c.first[g_c.hero].emplace(g_c.now.stat, *dealt);
        });
}

} // namespace e33::testrunner::measure
