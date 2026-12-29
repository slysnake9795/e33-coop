// Four heroes in a fight. The game has a limit of three in several places:
//  - the battle manager refuses a fourth hero and has three spots to give: two constants in the bytecode, raised to four;
//  - the party (a variable of the characters manager) and the team menu (two constants too);
//  - the arenas have three places: the fourth is put past the end of the line that the other three form;
//  - the overview camera is framed for three: moved to the middle of the four and back.
// If a constant isn't where it is expected (game update, another mod that changes the party size), nothing is touched and the game keeps three.
#include "four.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <map>
#include <string>
#include <vector>
#include "../common/cmdline.hpp"
#include "../common/jsonlog.hpp"
#include "../hooks/game.hpp"
#include "../hooks/log.hpp"
#include "../hooks/reflect.hpp"
#include "../hooks/ue.hpp"
#include <Windows.h>

using namespace RC;
using namespace RC::Unreal;

namespace e33::four {

namespace {

constexpr int32_t kGameHeroes = 3, kHeroes = 4;
constexpr double kCameraBack = 1.25;   // times the game's distance; seen with Dan on 2026-12-29: 1.45 also fits, but everyone is smaller

bool g_wanted = false;                 // option
bool g_fights = false;                 // the battle manager accepts four
std::map<int64_t, std::array<double, 12>> g_places;   // this fight, spot -> rotation (4 doubles), position (3 + padding), scale (3 + padding)

// The limit appears as "constant, end of parameters" (last argument of a comparison or of a modulo) exactly twice in each function.
// Returns how many were found (three or already four); written only if there are exactly two of the same value. Negative: unreadable.
int raise_limit(UFunction* f, const char* what)
{
    static std::map<std::string, std::pair<UFunction*, int>> last;   // logged only when something changes
    const HANDLE self = GetCurrentProcess();
    struct { uint8_t* data; int32_t num, max; } script{};   // UStruct::Script (TArray<uint8>), after PropertiesSize and MinAlignment
    SIZE_T got = 0;
    int found = -1;
    bool written = false;
    std::vector<uint8_t> code;
    if (f && ReadProcessMemory(self, reinterpret_cast<const uint8_t*>(f) + 0x60, &script, sizeof script, &got) && got == sizeof script
        && script.data && script.num >= 100 && script.num <= script.max && script.num <= 1000000) {
        code.resize(static_cast<size_t>(script.num));
        if (!ReadProcessMemory(self, script.data, code.data(), code.size(), &got) || got != code.size() || code.back() != 0x53) code.clear();   // EX_EndOfScript
    }
    if (!code.empty()) {
        auto all = [&](int32_t value) {
            const uint8_t want[] = {0x1D, static_cast<uint8_t>(value), 0, 0, 0, 0x16};   // EX_IntConst, EX_EndFunctionParms
            std::vector<size_t> at;
            for (auto it = code.begin(); (it = std::search(it, code.end(), std::begin(want), std::end(want))) != code.end(); ++it)
                at.push_back(static_cast<size_t>(it - code.begin()));
            return at;
        };
        const auto three = all(kGameHeroes), four = all(kHeroes);
        found = static_cast<int>(three.size());
        if (three.size() == 2) {
            for (size_t i : three) std::memcpy(script.data + i + 1, &kHeroes, sizeof kHeroes);
            written = true;
        } else if (three.empty() && four.size() == 2) found = 2;   // done before
    }
    auto& l = last[what];
    if (written || l != std::make_pair(f, found)) {
        l = {f, found};
        log().write("four_limit", JsonObj().add("what", what).add("found", found).add("written", written).add("size", static_cast<int64_t>(code.size())));
    }
    return found;
}

bool raise_fights(UObject* bm)
{
    g_fights = bm && raise_limit(bm->GetFunctionByNameInChain(STR("Spawn Player Character")), "fight") == 2;
    return g_fights;
}

// The camera follows a path actor and looks at a focus point, both fixed in the arena. Both move sideways with the middle of the heroes,
// then the path goes away from that middle. Three heroes again in the same arena: the game's own position is put back.
void frame_overview_camera()
{
    struct Seen { double loc[3], focus[3], ours[3]; bool moved = false; };
    static std::map<UObject*, Seen> seen;   // only compared with the paths of the current arena, never used on its own
    const bool four_here = g_places.size() == static_cast<size_t>(kHeroes);
    if (!four_here && seen.empty()) return;
    double three[3]{}, four[3]{};
    for (const auto& [spot, t] : g_places)
        for (int i = 0; i < 3; ++i) { if (spot < kGameHeroes) three[i] += t[4 + i] / kGameHeroes; four[i] += t[4 + i] / kHeroes; }
    UObject* mgr = ue::get_object(game::controller(), STR("DynamicCameraManagerReference"));
    std::vector<std::pair<void*, void*>> paths;
    if (!mgr || !reflect::map_pairs(mgr, STR("DynamicCameraPaths"), paths, nullptr, nullptr)) return;
    for (auto& [k, v] : paths) {
        const std::string id = ue::to_utf8(static_cast<FName*>(k)->ToString());
        if (id.rfind("Overview", 0) != 0) continue;   // "Overview", "Overview_Static" (camera movement off)
        UObject* path = *static_cast<UObject**>(v);
        double at[3]{}, focus[3]{};
        if (!path || !game::location(path, at)) continue;
        const auto it = seen.find(path);
        const bool ours = it != seen.end() && it->second.moved && std::hypot(at[0] - it->second.ours[0], at[1] - it->second.ours[1], at[2] - it->second.ours[2]) < 1;
        double to[3]{};
        if (four_here) {
            if (ours) continue;
            ue::Call gf(path, STR("GetCameraFocusPoint"));
            if (!gf || !gf.invoke() || gf.param_size(STR("FocusLocation")) != 24) continue;
            Seen& s = seen[path];
            std::copy_n(at, 3, s.loc);
            std::copy_n(static_cast<const double*>(gf.param_ptr(STR("FocusLocation"))), 3, s.focus);
            for (int i = 0; i < 3; ++i) {
                const double side = four[i] - three[i];
                to[i] = s.ours[i] = four[i] + (s.loc[i] + side - four[i]) * kCameraBack;
                focus[i] = s.focus[i] + side;
            }
            s.moved = true;
        } else {
            if (!ours) continue;
            std::copy_n(it->second.loc, 3, to);
            std::copy_n(it->second.focus, 3, focus);
            it->second.moved = false;
        }
        ue::Call mv(path, STR("K2_SetActorLocation"));
        if (mv && mv.param_size(STR("NewLocation")) == 24) mv.set_raw(STR("NewLocation"), to).set_bool(STR("bSweep"), false).set_bool(STR("bTeleport"), true).invoke();
        ue::Call sf(path, STR("SetCameraFocusPoint"));
        if (sf && sf.param_size(STR("WorldLocation")) == 24) sf.set_raw(STR("WorldLocation"), focus).invoke();
        log().write("four_camera", JsonObj().add("path", id).add("four", four_here).add("from_x", at[0]).add("from_y", at[1]).add("from_z", at[2])
                                       .add("x", to[0]).add("y", to[1]).add("z", to[2]));
    }
}

} // namespace

void init(HookBus& bus)
{
    g_wanted = cmdline::arg(L"e33fourheroes") != L"0";
    log().write("four_init", JsonObj().add("on", g_wanted));
    if (!g_wanted) return;
    using game::path::fn;
    bus.pre(fn(game::path::BattleMgr, L"SpawnPlayerCharactersFromParty"), [](HookCtx& ctx, UFunction*) {
        g_places.clear();
        raise_fights(ctx.Context);
    });
    bus.post(fn(game::path::BattleMgr, L"SpawnPlayerCharactersFromParty"), [](HookCtx&, UFunction*) {
        std::string in;
        for (UObject* h : game::players()) in += (in.empty() ? "" : ",") + game::hardcoded_name(h) + ":" + std::to_string(game::spot(h));
        log().write("four_heroes_in", JsonObj().add("heroes", in).add("places", static_cast<int64_t>(g_places.size())));
    });
    // Rank in the party -> spot. The game only knows three and would give the fourth a spot that is taken.
    bus.post(L"/Game/jRPGTemplate/Blueprints/Basics/FL_jRPG_CustomFunctionLibrary.FL_jRPG_CustomFunctionLibrary_C:RemapPartyIndexToBattleSpotIndex",
             [](HookCtx& ctx, UFunction* f) {
        const auto rank = ue::read_param_int(ctx, f, STR("PartyIndex"));
        auto* spot = static_cast<int32_t*>(ue::out_param_address(ctx, f, STR("SpotIndex")));
        if (g_fights && rank && spot && *rank == kGameHeroes) *spot = kGameHeroes;
    });
    bus.post(fn(game::path::BattleMgr, L"GetProperBattleSpawnPointTransform"), [](HookCtx& ctx, UFunction* f) {
        const auto* enemy = static_cast<const uint8_t*>(ue::param_address(ctx, f, STR("EnemySpot?")));
        const auto spot = ue::read_param_int(ctx, f, STR("SpotIndex"));
        FProperty* p = nullptr;
        auto* t = static_cast<double*>(ue::out_param_address(ctx, f, STR("BattleSpotTransform"), &p));
        if (!g_fights || !enemy || *enemy || !spot || *spot < 0 || *spot > kGameHeroes || !t || !p || p->GetSize() != 96) return;
        if (*spot < kGameHeroes) { std::copy_n(t, 12, g_places[*spot].begin()); return; }
        if (!g_places.count(0) || !g_places.count(1) || !g_places.count(2)) { log().write("four_no_place", JsonObj().add("known", static_cast<int64_t>(g_places.size()))); return; }
        // The two spots farthest apart are the ends of the line; the fourth goes past one of them, one gap further.
        int a = 0, b = 1;
        double best = -1;
        for (int i = 0; i < 3; ++i)
            for (int k = i + 1; k < 3; ++k) {
                const double d = std::hypot(g_places[i][4] - g_places[k][4], g_places[i][5] - g_places[k][5]);
                if (d > best) { best = d; a = i; b = k; }
            }
        auto now = g_places[b];
        for (int i = 4; i < 7; ++i) now[i] += (g_places[b][i] - g_places[a][i]) / 2;
        std::copy_n(now.begin(), 12, t);
        g_places[*spot] = now;
        log().write("four_place", JsonObj().add("x", now[4]).add("y", now[5]).add("z", now[6]).add("gap", best / 2));
    });
    bus.pre(fn(game::path::BattleMgr, L"StartCharacterTurn"), [](HookCtx&, UFunction*) { frame_overview_camera(); });
}

int raise_team_menu()
{
    static const wchar_t* cls = L"/Game/UI/Widgets/InGame_Menu/Panel/WBP_GM_TeamOverview3D_Page.WBP_GM_TeamOverview3D_Page_C";
    if (!game::load_asset(cls)) return raise_limit(nullptr, "team menu");
    return raise_limit(static_cast<UFunction*>(ue::find_object((std::wstring(cls) + L":ExecuteUbergraph_WBP_GM_TeamOverview3D_Page").c_str())), "team menu");
}

void tick(double dt)
{
    if (!g_wanted) return;
    static double wait = 0;
    static int menu_misses = 0;
    if ((wait += dt) < 1.0) return;
    wait = 0;
    UObject* bm = game::battle_manager();
    if (!bm || game::map_change_in_progress()) return;
    if (!g_fights && !raise_fights(bm)) return;   // the menus must not offer a fourth hero that the fights would refuse
    // The characters manager is made again with each map, with the game's own limit.
    UObject* party = ue::get_object(game::controller(), STR("AC_jRPG_CharactersManager"));
    if (ue::get_int(party, STR("MaxCharactersAmountInParty"), 0) == kGameHeroes) {
        const bool ok = ue::set_int(party, STR("MaxCharactersAmountInParty"), kHeroes);
        log().write("four_party_limit", JsonObj().add("ok", ok));
    }
    // The team menu's class only exists while the menus are in use, and comes back from the game's files unchanged.
    if (!game::pause_menu_visible()) { menu_misses = 0; return; }
    if (menu_misses < 3 && raise_team_menu() != 2) ++menu_misses;
}

} // namespace e33::four
