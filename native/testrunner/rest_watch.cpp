#include "rest_watch.hpp"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <Windows.h>

#include "../common/jsonlog.hpp"
#include "../hooks/game.hpp"
#include "../hooks/log.hpp"
#include "../hooks/reflect.hpp"
#include "../hooks/ue.hpp"

using namespace RC;
using namespace RC::Unreal;

namespace e33::testrunner::rest_watch {

namespace {

struct Fn {
    UFunction* f = nullptr;
    std::string cls, name, path;
    std::vector<size_t> calls;
    std::vector<std::string> touches;
};
std::vector<Fn> g_fns;
std::set<size_t> g_near;              // reached from the flag and its menu
std::set<std::string> g_hooked;
std::map<std::string, int> g_seen;
bool g_menu_known = false;

const std::set<std::string> kFrom = {"BP_jRPG_SavePointDialog_C", "WBP_SavePointMenu_C"};

std::string low(std::string s)
{
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool about_rest(const std::string& name)
{
    const std::string l = low(name);
    for (const char* k : {"battledenem", "transientenem", "healparty", "fullheal", "respawn", "refill", "recharge", "replenish", "savepoint", "resetenem", "restoreconsum"})
        if (l.find(k) != std::string::npos) return true;
    return false;
}

// Every function of the game that is in memory, with what its script calls. In the script a called function is a pointer or a name behind one of a few codes.
void read_functions()
{
    g_fns.clear();
    g_near.clear();
    std::unordered_map<const void*, size_t> by_ptr;
    std::unordered_map<uint32_t, std::vector<size_t>> by_name;
    UObjectGlobals::ForEachUObject([&](UObject* o, int32, int32) {
        if (!o || !o->GetClassPrivate() || o->GetClassPrivate()->GetName() != STR("Function")) return LoopAction::Continue;
        UObject* outer = o->GetOuterPrivate();
        if (!outer) return LoopAction::Continue;
        Fn x;
        x.f = static_cast<UFunction*>(o);
        x.cls = ue::to_utf8(outer->GetName());
        x.name = ue::to_utf8(o->GetName());
        std::string full = ue::to_utf8(o->GetFullName());
        const size_t space = full.find(' ');
        x.path = space == std::string::npos ? full : full.substr(space + 1);
        uint32_t id = 0;
        const FName n = o->GetNamePrivate();
        std::memcpy(&id, &n, sizeof id);
        by_ptr[o] = g_fns.size();
        by_name[id].push_back(g_fns.size());
        g_fns.push_back(std::move(x));
        return LoopAction::Continue;
    });
    std::unordered_map<const void*, std::string> fields;
    UObject* owners[] = {game::gi(), game::controller(), game::save_manager()};
    for (UObject* o : owners)
        for (const wchar_t* n : {STR("BattledEnemies"), STR("TransientBattledEnemies"), STR("TransientEnemyTransforms"), STR("TransientEnemyRoamingPointIndexes"), STR("TransientEnemyLastFleePoints"), STR("LastUsedSavePoint")})
            if (FProperty* p = o ? ue::prop(o, n) : nullptr) fields[p] = ue::to_utf8(n);
    for (Fn& x : g_fns) {
        const auto& script = x.f->GetScript();
        const uint8_t* d = script.GetData();
        const int n = script.Num();
        std::set<size_t> calls;
        std::set<std::string> touches;
        for (int i = 0; d && i + 9 <= n; ++i) {
            const void* p = nullptr;
            std::memcpy(&p, d + i + 1, sizeof p);
            if (const auto f = fields.find(p); f != fields.end()) touches.insert(f->second);
            if (d[i] == 0x1C || d[i] == 0x46 || d[i] == 0x68) {        // a function by pointer
                if (const auto c = by_ptr.find(p); c != by_ptr.end()) calls.insert(c->second);
            } else if ((d[i] == 0x1B || d[i] == 0x45) && i + 13 <= n) {   // by name: every class that has one, if there are only a few
                uint32_t id = 0;
                std::memcpy(&id, d + i + 1, sizeof id);
                if (const auto c = by_name.find(id); c != by_name.end() && c->second.size() <= 6) calls.insert(c->second.begin(), c->second.end());
            }
        }
        x.calls.assign(calls.begin(), calls.end());
        x.touches.assign(touches.begin(), touches.end());
    }
    g_menu_known = false;
    std::vector<std::pair<size_t, int>> todo;
    for (size_t i = 0; i < g_fns.size(); ++i) {
        if (!kFrom.count(g_fns[i].cls)) continue;
        if (g_fns[i].cls == "WBP_SavePointMenu_C") g_menu_known = true;
        if (g_near.insert(i).second) todo.push_back({i, 0});
    }
    for (size_t k = 0; k < todo.size() && g_near.size() < 1500; ++k) {
        const auto [i, depth] = todo[k];
        if (depth >= 3) continue;
        for (size_t c : g_fns[i].calls)
            if (g_fns[c].path.rfind("/Game/", 0) == 0 && g_near.insert(c).second) todo.push_back({c, depth + 1});
    }
}

std::string params_of(UFunction* f)
{
    std::string out;
    for (FProperty* p : TFieldRange<FProperty>(f, EFieldIterationFlags::IncludeDeprecated)) {
        if (!p->HasAnyPropertyFlags(EPropertyFlags::CPF_Parm)) continue;
        out += (out.empty() ? "" : ", ") + std::string(p->HasAnyPropertyFlags(EPropertyFlags::CPF_OutParm) ? "out " : "") + ue::to_utf8(p->GetName()) + ":" + std::to_string(p->GetSize());
    }
    return out;
}

void write_calls()
{
    static int round = 0;
    std::ofstream file(std::filesystem::path(launch_args().run_dir) / ("rest_calls_" + std::to_string(++round) + ".jsonl"), std::ios::binary);
    int rows = 0;
    for (size_t i = 0; i < g_fns.size(); ++i) {
        const Fn& x = g_fns[i];
        bool want = g_near.count(i) || !x.touches.empty() || (x.path.rfind("/Game/", 0) == 0 && about_rest(x.name));
        for (size_t c : x.calls) want = want || (g_fns[c].path.rfind("/Game/", 0) == 0 && about_rest(g_fns[c].name));
        if (!want) continue;
        std::string calls, touches;
        for (size_t c : x.calls) calls += (calls.empty() ? "" : " ") + g_fns[c].cls + ":" + g_fns[c].name;
        for (const auto& t : x.touches) touches += (touches.empty() ? "" : " ") + t;
        file << JsonObj().add("fn", x.path).add("params", params_of(x.f)).add("bytes", static_cast<int64_t>(x.f->GetScript().Num())).add("near", g_near.count(i) > 0).add("touches", touches).add("calls", calls).str() << "\n";
        ++rows;
    }
    log().write("rest_calls", JsonObj().add("functions", static_cast<int64_t>(g_fns.size())).add("near", static_cast<int64_t>(g_near.size())).add("rows", rows).add("menu", g_menu_known));
}

void hook(HookBus& bus)
{
    int n = 0;
    for (size_t i = 0; i < g_fns.size(); ++i) {
        const Fn& x = g_fns[i];
        if (x.path.rfind("/Game/", 0) != 0 || !(kFrom.count(x.cls) || about_rest(x.name) || !x.touches.empty())) continue;
        const std::string l = low(x.name);
        if (l.find("tick") != std::string::npos || l.rfind("executeubergraph", 0) == 0 || g_hooked.size() >= 400) continue;
        if (!g_hooked.insert(x.path).second) continue;
        const std::wstring path = ue::from_utf8(x.path);
        bus.pre(path, [who = x.cls + ":" + x.name](HookCtx& ctx, UFunction* f) {
            if (++g_seen[who] > 12) return;
            JsonObj in;
            for (FProperty* p : TFieldRange<FProperty>(f, EFieldIterationFlags::IncludeDeprecated)) {
                if (!p->HasAnyPropertyFlags(EPropertyFlags::CPF_Parm) || p->HasAnyPropertyFlags(EPropertyFlags::CPF_OutParm)) continue;
                const std::wstring name = p->GetName();
                int size = 0;
                void* v = ue::param_address(ctx, f, name.c_str(), &size);
                if (!v) continue;
                reflect::Leaves leaves;
                reflect::flatten(p, v, ue::to_utf8(name), leaves);
                for (size_t k = 0; k < leaves.size() && k < 8; ++k) in.add(leaves[k].first, leaves[k].second);
            }
            log().write("rest_call", JsonObj().add("fn", who).add("self", ue::short_name(ctx.Context)).raw("in", in.str()));
        });
        bus.recheck(path, x.f);
        ++n;
    }
    bus.try_register();
    log().write("rest_hooked", JsonObj().add("functions", n).add("menu", g_menu_known));
}

std::vector<std::pair<std::string, UObject*>> heroes()
{
    std::vector<std::pair<std::string, UObject*>> out;
    std::vector<std::pair<void*, void*>> pairs;
    if (!reflect::map_pairs(game::gi(), STR("CharactersCollection"), pairs, nullptr, nullptr)) return out;
    for (auto& [k, v] : pairs)
        if (UObject* cd = *static_cast<UObject**>(v)) out.push_back({ue::to_utf8(static_cast<FName*>(k)->ToString()), cd});
    return out;
}

reflect::Leaves state()
{
    reflect::Leaves out;
    for (const wchar_t* n : {STR("TransientBattledEnemies"), STR("BattledEnemies"), STR("TransientEnemyTransforms")}) {
        size_t few = 0;
        for (auto& [k, v] : reflect::field(game::gi(), n)) if (++few <= 40) out.push_back({ue::to_utf8(n) + k, v});
    }
    for (auto& [name, cd] : heroes()) out.push_back({"hp:" + name, std::to_string(ue::get_double(cd, STR("CurrentHP"), -1))});
    std::map<std::string, int64_t> goods;
    game::economy_sample(goods);
    for (auto& [k, v] : goods) if (k.rfind("item:", 0) == 0) out.push_back({k, std::to_string(v)});
    std::vector<UObject*> all;
    ue::find_all_of(STR("BP_jRPG_Enemy_World_Base_Seamless_C"), all);
    for (UObject* e : all)
        if (ue::short_name(e).rfind("Default__", 0) != 0) out.push_back({"enemy:" + ue::short_name(e), ue::get_bool(e, STR("bHidden")) ? "hidden" : "there"});
    std::sort(out.begin(), out.end());
    return out;
}

} // namespace

bool step(HookBus& bus, const json::Value& st, bool first, double t)
{
    const std::string what = st["what"].as_string("");
    if (what == "calls") {
        read_functions();
        write_calls();
        return true;
    }
    if (what == "hurt") {
        for (auto& [name, cd] : heroes()) ue::set_double(cd, STR("CurrentHP"), (std::max)(1.0, std::floor(ue::get_double(cd, STR("CurrentHP"), 2) / 2)));
        return true;
    }
    static double next = 0;
    static reflect::Leaves last;
    if (first) {
        next = 0;
        last = state();
        JsonObj all;
        for (auto& [k, v] : last) all.add(k, v);
        log().write("rest_state", JsonObj().raw("all", all.str()));
        read_functions();
        hook(bus);
    }
    if (t >= next) {
        next = t + 0.5;
        reflect::Leaves now = state();
        if (now != last) log().write("rest_changed", JsonObj().add("s", t).raw("now_before", reflect::diff_json(now, last, 60)));
        last = std::move(now);
        if (!g_menu_known && ue::first_of(STR("WBP_SavePointMenu_C"))) {   // comes into memory with its first opening
            read_functions();
            hook(bus);
        }
    }
    DWORD front = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &front);
    return front == GetCurrentProcessId() && (GetAsyncKeyState(VK_F9) & 0x8000);
}

} // namespace e33::testrunner::rest_watch
