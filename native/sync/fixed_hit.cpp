#include "fixed_hit.hpp"

#include <algorithm>
#include <cmath>

#include "../common/jsonlog.hpp"
#include "../hooks/game.hpp"
#include "../hooks/log.hpp"
#include "../hooks/ue.hpp"

using namespace RC;
using namespace RC::Unreal;

namespace e33::fixed_hit {

namespace {
UObject* g_paying = nullptr;   // stats of the one that loses health right now
double g_pays = 0;
}

bool paying() { return g_paying != nullptr; }

double deal(UObject* stats, UObject* source, double amount, bool& ok, std::string& info)
{
    ok = false;
    if (!stats || g_paying || !(amount > 0)) return 0;
    const double before = ue::get_double(stats, STR("CurrentHP"));
    g_paying = stats;
    g_pays = amount;
    const bool called = game::fixed_damage(stats, source, amount, info);
    g_paying = nullptr;
    const double lost = before - ue::get_double(stats, STR("CurrentHP"));
    ok = called && std::abs(lost - std::min(amount, before)) <= 1;
    return lost;
}

void init(HookBus& bus)
{
    using game::path::fn;
    bus.pre(fn(game::path::Stats, L"ReceiveDamageFromObject"), [](HookCtx& ctx, UFunction* f) {
        if (!g_paying || g_paying != ctx.Context) return;
        UObject* builder = ue::read_param_object(ctx, f, STR("DamageBuilder"));
        auto missing = [](const wchar_t* name) { log().write("fixed_hit_error", JsonObj().add("what", "no " + ue::to_utf8(name))); };
        // Only the fixed number counts. It doesn't use up a Mark or a shield and doesn't fill the yellow bar.
        for (const wchar_t* name : {STR("IgnoreMarkedRemoval"), STR("IgnoreShields")}) if (!ue::set_bool(builder, name, true)) missing(name);
        if (!ue::set_double(builder, STR("INPUT_BreakBarMultiplier"), 0)) missing(STR("INPUT_BreakBarMultiplier"));
        // These three together make the game's own number, also the one in the air, this alone (build 186). With the multiplier at 0 it was a hit of Sciel's more (177), or nothing at all (184).
        if (!ue::set_double(builder, STR("FinalDamageMultiplier"), 1)) missing(STR("FinalDamageMultiplier"));
        if (!ue::set_double(builder, STR("AttackPowerMultiplier"), 0)) missing(STR("AttackPowerMultiplier"));
        if (!ue::set_bool(builder, STR("BypassModifiers"), true)) missing(STR("BypassModifiers"));
    });
    // Whatever the game makes of the number on the way, it takes what it says.
    bus.pre(fn(game::path::Stats, L"ReduceHP"), [](HookCtx& ctx, UFunction* f) {
        if (!g_paying || g_paying != ctx.Context) return;
        int size = 0;
        auto* amount = static_cast<double*>(ue::param_address(ctx, f, STR("Amount"), &size));
        if (!amount || size != sizeof(double) || !std::isfinite(*amount)) return;
        if (std::abs(*amount - g_pays) > 0.5) log().write("fixed_hit_changed", JsonObj().add("wanted", g_pays).add("game", *amount));
        *amount = g_pays;
    });
}

} // namespace e33::fixed_hit
