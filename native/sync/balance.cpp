// The game computes the stats of every enemy in one place when it puts it in the arena (ComputeCharacterStats, from a table per kind of
// enemy, difficulty and level). The result is changed there, before the enemy gets it: max HP, HP, speed and attack all follow.
// XP and money are separate results of the same function and stay as they are.
#include "balance.hpp"
#include <algorithm>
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

constexpr const char* kTemplate =
    "# E33 Coop - stronger enemies when four heroes are in the fight. Read when the game starts. The host's file counts.\r\n"
    "# name = HP, speed, attack   in percent more. Remove the # in front of a line to change it.\r\n"
    "# boss = 25, 15, 15\r\n"
    "# mini = 20, 15, 10\r\n"
    "# normal = 15, 10, 10\r\n"
    "# One enemy only, by its name in the game's files:\r\n"
    "# MM_MirrorRenoir = 30, 15, 15\r\n"
    "# No change at all:\r\n"
    "# off\r\n";

void load()
{
    g_mine = defaults();
    std::vector<std::string> bad;
    std::string from = "defaults";
    const std::string arg = ue::to_utf8(cmdline::arg(L"e33balance"));
    if (arg == "0") { g_mine.on = false; from = "option"; }
    else if (!cmdline::test_mode()) {   // a test always has the same numbers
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

const std::string& mine() { return g_text; }

void init(HookBus& bus)
{
    load();
    using game::path::fn;
    // The heroes are already there: the game puts them in the arena first.
    bus.pre(fn(game::path::BattleMgr, L"SpawnEnemies"), [](HookCtx&, UFunction*) {
        const size_t heroes = game::players().size();
        std::string from = "own";
        g_now = g_mine;
        if (coop::role() == coop::Role::Client) {
            std::string sent;
            if (coop::host_balance(sent)) { g_now = from_host(sent); from = "host"; }
            else from = "own, host not heard yet";
        }
        const std::string rules = text(g_now);
        if (heroes != 4) g_now = {};
        log().write("balance_fight", JsonObj().add("heroes", static_cast<int64_t>(heroes)).add("on", g_now.on).add("from", from).add("rules", rules));
    });
    bus.pre(fn(game::path::BattleMgr, L"SpawnEnemyOnSpot"), [](HookCtx& ctx, UFunction* f) {
        g_enemy = ue::read_param_fname(ctx, f, STR("CharacterHardcodedName"));
    });
    bus.post(fn(game::path::BattleMgr, L"SpawnEnemyOnSpot"), [](HookCtx&, UFunction*) { g_enemy.clear(); });
    static const wchar_t* compute = L"/Game/Gameplay/Battle/ScalingSystem/FL_EnemyScalingHelpers.FL_EnemyScalingHelpers_C:ComputeCharacterStats";
    bus.pre(compute, [](HookCtx& ctx, UFunction* f) {
        UObject* t = g_enemy.empty() ? nullptr : ue::read_param_object(ctx, f, STR("ArchetypeDT"));
        g_table = t ? ue::short_name(t) : std::string();
    });
    bus.post(compute, [](HookCtx& ctx, UFunction* f) {
        if (g_enemy.empty()) return;
        const std::string k = kind(g_table, g_enemy);
        const Change* c = find(g_now, k, g_enemy);
        JsonObj o;
        o.add("enemy", g_enemy).add("table", g_table).add("kind", k).add("changed", c != nullptr);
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
