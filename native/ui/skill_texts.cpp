#include "skill_texts.hpp"

#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include <Unreal/UObject.hpp>
#include <Unreal/UObjectGlobals.hpp>
#include <Unreal/CoreUObject/UObject/UnrealType.hpp>
#include <Unreal/Property/FStrProperty.hpp>

#include "../common/jsonlog.hpp"
#include "../common/hero_texts.hpp"
#include "../common/pictos.hpp"
#include "../common/prof.hpp"
#include "../common/skill_text.hpp"
#include "../hooks/game.hpp"
#include "../hooks/log.hpp"
#include "../hooks/ue.hpp"
#include "../sync/balance.hpp"
#include "ui.hpp"

using namespace RC;
using namespace RC::Unreal;

namespace e33::ui::skill_texts {

namespace {

using Bytes = std::vector<uint8_t>;

struct Entry { const char* key; const char* asset; const char* bleeds = nullptr; };   // bleeds: name of the skill, if it can cause bleed in Twilight (common/bleed.hpp)
constexpr Entry kSkills[] = {   // the texts themselves stand in common/hero_texts.hpp, found by the asset; "only_": nowhere else
    {"only_breaking_rules", "DA_Skill_Maelle_BreakingRules"},
    {"only_invigorating_fire", "DA_Skill_Maelle_NEW19_InvigoratingFire"},
    {"only_virtuose_strike", "DA_Skill_Maelle_VirtuoseStrike"},
    {"only_degagement", "DA_Skill_Maelle_Degagement"},
    {"only_rain_of_fire", "DA_Skill_Maelle_NEW9_RainOfFire"},
    {"only_pyrolyse", "DA_Skill_Maelle_Pyrolyse"},
    {"only_revenge", "DA_Skill_Maelle_Revenge"},
    {"only_gustaves_memory", "DA_Skill_Maelle_GustaveSMemoire"},
    {"skill_lumiere_assault", "DA_Skill_Gustave_Combo1"},
    {"skill_overcharge", "DA_Skill_Gustave_UnleashCharge"},
    {"skill_powerful", "DA_Skill_Gustave_Powerful"},
    {"skill_marking_shot", "DA_Skill_Gustave_MarkingShot"},
    {"skill_recovery", "DA_Skill_Gustave_PerfectRecovery"},
    {"skill_from_fire", "DA_Skill_Gustave_FromFire"},
    {"skill_shatter", "DA_Skill_Gustave_PerfectBreak"},
    {"skill_strike_storm", "DA_Skill_Gustave_Strikestorm"},
    {"skill_offensive_switch", "DA_Skill_Maelle_OffensiveSwitch"},
    {"skill_spark", "DA_Skill_Maelle_NEW18_Spark"},
    {"skill_swift_stride", "DA_Skill_Maelle_NEW4_FireRise"},
    {"skill_guard_up", "DA_Skill_Maelle_GuardUp"},
    {"skill_mezzo_forte", "DA_Skill_Maelle_NEW11_MezzoForte"},
    {"skill_egide", "DA_Skill_Maelle_NEW7_Egide"},
    {"skill_percee", "DA_Skill_Maelle_NEW14_Percee"},
    {"skill_fleuret_fury", "DA_Skill_Maelle_FleuretFury"},
    {"skill_momentum_strike", "DA_Skill_Maelle_MomentumStrike"},
    {"skill_payback", "DA_Skill_Maelle_NEW13_Payback"},
    {"skill_focused_foretell", "DA_Skill_Sciel_new2_Foretelling2", "Foretelling2"},
    {"skill_marking_card", "DA_Skill_Sciel_new14_ShadowTargeting", "ShadowTargeting"},
    {"skill_searing_bond", "DA_Skill_Sciel_SearingBond", "SearingBond"},
    {"skill_spectral_sweep", "DA_Skill_Sciel_SpectralSweep", "SpectralSweep"},
    {"skill_twilight_slash", "DA_Skill_Sciel_new3_GrimPrediction", "GrimPrediction"},
    // Only bleed is new in these: they have no line of their own in ui.cpp.
    {"bleed_Postponed", "DA_Skill_Sciel_new18_Postponed", "Postponed"},
    {"bleed_ShadowDrop", "DA_Skill_Sciel_new4_ShadowDrop", "ShadowDrop"},
    {"bleed_DarkAbsorption", "DA_Skill_Sciel_new7_DarkAbsorption", "DarkAbsorption"},
    {"bleed_BadOmen", "DA_Skill_Sciel_BadOmen", "BadOmen"},
    {"bleed_CardWeaver", "DA_Skill_Sciel_CardWeaver", "CardWeaver"},
    {"bleed_DarkWave", "DA_Skill_Sciel_DarkWave", "DarkWave"},
    {"bleed_Doom", "DA_Skill_Sciel_Doom", "Doom"},
    {"bleed_EndSlice", "DA_Skill_Sciel_EndSlice", "EndSlice"},
    {"bleed_FinalPath", "DA_Skill_Sciel_FinalPath", "FinalPath"},
    {"bleed_FiringShadow", "DA_Skill_Sciel_FiringShadow", "FiringShadow"},
    {"bleed_Harvest", "DA_Skill_Sciel_Harvest", "Harvest"},
    {"bleed_OurSacrifice", "DA_Skill_Sciel_OurSacrifice", "OurSacrifice"},
    {"bleed_PlentifulHarvest", "DA_Skill_Sciel_PlentifulHarvest", "PlentifulHarvest"},
    {"bleed_SealedFate", "DA_Skill_Sciel_SealedFate", "SealedFate"},
    {"bleed_ShadowBringer", "DA_Skill_Sciel_ShadowBringer", "ShadowBringer"},
    {"bleed_TwilightDance", "DA_Skill_Sciel_TwilightDance", "TwilightDance"},
    {"skill_sciel_rush", "DA_Skill_Sciel_SpeedUp"},
    {"skill_intervention", "DA_Skill_Sciel_Intervention"},
    {"skill_fortunes_fury", "DA_Skill_Sciel_FortunesFury"},
    {"skill_immolation", "DA_Skill_Lune_Immolation"},
    {"skill_wildfire", "DA_Skill_Lune_Wildfire"},
    {"skill_rockslide", "DA_Skill_Lune_EarthSpike"},
    {"skill_rebirth", "DA_Skill_Lune_Rebirth"},
    {"skill_ice_lance", "DA_Skill_Lune_IceGust"},
    {"skill_healing_light", "DA_Skill_Lune_HealingLight"},
    {"skill_thunderfall", "DA_Skill_Lune_Thunderfall"},
    {"skill_electrify", "DA_Skill_Lune_Electrify"},
    {"skill_thermal_transfer", "DA_Skill_Lune_ThermalTransfer"},
    {"skill_revitalization", "DA_Skill_Lune_Revitalization"},
    {"skill_mayhem", "DA_Skill_Lune_Mayhem"},
    {"skill_earth_rising", "DA_Skill_Lune_EarthQuake"},
    {"skill_crippling_tsunami", "DA_Skill_Lune_CripplingTsunami"},
    {"skill_typhoon", "DA_Skill_Lune_Typhoon"},
    {"skill_lightning_dance", "DA_Skill_Lune_LightningDance"},
    {"skill_storm_caller", "DA_Skill_Lune_StormCaller"},
    {"skill_crustal_crush", "DA_Skill_Lune_CrustalCrush"},
    {"skill_tremor", "DA_Skill_Lune_Tremor"},
    {"skill_terraquake", "DA_Skill_Lune_Terraquake"},
    {"skill_fire_rage", "DA_Skill_Lune_FireRage"},
    {"skill_hell", "DA_Skill_Lune_Hell"},
    {"skill_elemental_trick", "DA_Skill_Lune_ElementalTrick"},
    {"skill_elemental_genesis", "DA_Skill_Lune_ElementalGenesis"},
    {"skill_sky_break", "DA_Skill_Lune_SkyBreak"},
};
constexpr const wchar_t* kFields[] = {L"Description", L"ShortDescription"};

// One text of one skill: the game's own FText and ours, as raw bytes. Neither is ever released: each keeps the one reference it was made
// with, so writing the bytes back and forth is safe. (A few hundred bytes for each time the game loads the skill anew.)
struct Slot { Bytes game, ours; std::string shown; bool in = false; };
std::map<std::string, Slot> g_slots;
int g_again = 0;   // texts of ours that the game had replaced by its own, in this look

UObject* text_library() { return ue::find_object(L"/Script/Engine.Default__KismetTextLibrary"); }

std::string read(const Bytes& t)
{
    ue::Call c(text_library(), L"Conv_TextToString");
    if (!c || c.param_size(L"InText") != t.size()) return {};
    c.set_raw(L"InText", t.data());
    if (!c.invoke()) return {};
    const auto* s = static_cast<const FString*>(c.param_ptr(L"ReturnValue"));
    const wchar_t* w = s ? **s : nullptr;
    return w ? ue::to_utf8(w) : std::string();
}

Bytes make(const std::string& s)
{
    ue::Call c(text_library(), L"Conv_StringToText");
    if (!c) return {};
    const std::wstring w = ue::from_utf8(s);
    c.set_string(L"InString", w.c_str());
    if (!c.invoke()) return {};
    const auto* p = static_cast<const uint8_t*>(c.param_ptr(L"ReturnValue"));
    return p ? Bytes(p, p + c.param_size(L"ReturnValue")) : Bytes{};
}

std::string text_of(UObject* skill, const wchar_t* field)
{
    FProperty* prop = ue::prop(skill, field);
    if (!prop) return {};
    const auto* at = prop->ContainerPtrToValuePtr<uint8_t>(skill);
    return read(Bytes(at, at + prop->GetSize()));
}

// The text kept at "at", n bytes. "ours" makes ours from the game's. true: the text changed
template <class Ours>
bool put(const std::string& name, uint8_t* at, size_t n, bool on, Ours ours)
{
    Slot& s = g_slots[name];
    const bool ours_in = s.ours.size() == n && std::memcmp(at, s.ours.data(), n) == 0;
    if (!ours_in && s.in) ++g_again;
    s.in = on && ours_in;
    if (!ours_in) s.game.assign(at, at + n);   // first time, or the game loaded the skill again
    if (!on) {
        if (ours_in) {
            std::memcpy(at, s.game.data(), n);
            log().write("skill_text", JsonObj().add("text", name).add("on", false));
        }
        return ours_in;
    }
    std::string game = read(s.game);   // in the game's language of the moment
    if (game.empty()) return false;
    const std::string want = ours(game);
    if (ours_in && s.shown == want) return false;
    const Bytes made = make(want);
    if (made.size() != n) return false;
    s.ours = made;
    s.shown = want;
    s.in = true;
    std::memcpy(at, made.data(), n);
    log().write("skill_text", JsonObj().add("text", name).add("on", true).add("game", game).add("now", read(Bytes(at, at + n))));
    return true;
}

std::string coop_ours(const Entry& e, std::string game)
{
    const std::string key = e.key;
    std::string line = ui::text(key + "_line");
    // Four skills reach more heroes than the game's text says. In From Fire's and Sciel's Rush that is all there is to say.
    const bool other = (key == "skill_powerful" || key == "skill_from_fire" || key == "skill_guard_up" || key == "skill_sciel_rush") && skill_text::replace(game, ui::text(key + "_from"), ui::text(key + "_to"));
    if (key == "skill_overcharge" && balance::shock_planned()) {   // one line more, so two short ones of the game's become one
        skill_text::replace(game, ui::text("skill_overcharge_from"), ui::text("skill_overcharge_to"));
        line += "\n" + ui::text("skill_overcharge_shock", {std::to_string(static_cast<int>(balance::planned().shock_numbers.long_turns))});
    }
    return other && (key == "skill_from_fire" || key == "skill_sciel_rush") ? game : skill_text::with_effect(game, ui::text(key + "_word"), ui::text(key + "_join"), line);
}

// How this skill leaves bleed or uses it up in Twilight, in percent of the usual stacks. 0: not at all
double bleed_weight(const Entry& e) { return !e.bleeds || !balance::bleed_planned() ? 0 : bleed::drinks(e.bleeds) || bleed::rips(e.bleeds) ? 100 : bleed::weight(balance::planned().bleeds, e.bleeds); }
bool only_bleed(const Entry& e) { return std::string_view(e.key).starts_with("bleed_"); }

// What the skill does with bleed in Twilight, as one sentence. Empty: nothing.
std::string bleed_sentence(const Entry& e)
{
    const double w = bleed_weight(e);
    if (w <= 0) return {};
    const auto& n = balance::planned().bleed_numbers;
    auto num = [](double v) { const long tenths = std::lround(v * 10); return std::to_string(tenths / 10) + (tenths % 10 ? "." + std::to_string(tenths % 10) : ""); };
    if (bleed::drinks(e.bleeds)) {
        const std::string rise = (n.one_at > 0 ? ui::text("skill_harvest_one", {num(n.one_at)}) : "") + (n.all_at > 0 ? ui::text("skill_harvest_all", {num(n.all_at)}) : "");
        return ui::text("skill_harvest", {num(n.heal), rise});
    }
    if (bleed::rips(e.bleeds)) return ui::text("skill_end_slice", {num(n.burst / 100)});
    return w >= 100 ? ui::text("skill_bleeds", {num(n.percent)}) : ui::text("skill_bleeds_less", {num(n.percent), num(100 / w)});
}

std::string skill_ours(const Entry& e, std::string game)
{
    const std::string bleeds = bleed_sentence(e);
    if (balance::skills_planned()) {
        const auto& rules = balance::planned();
        auto whole = [](double v) { return static_cast<int>(std::lround(v)); };
        const auto full = rules.breakers.find(std::string(hero_skills::kOvercharge));
        const hero_texts::Show show{balance::frost_planned(), balance::shock_planned(), whole(rules.frost_numbers.fire), whole(rules.frost_numbers.brittle), whole(rules.shock_numbers.long_turns), rules.break_plates,
                                    rules.breaker_list && full != rules.breakers.end() ? full->second.more : 0, rules.piercing.count(std::string(hero_skills::kPercee)) > 0, bleeds};
        if (std::string ours = hero_texts::of(e.asset, lang() == Lang::Fr, show); !ours.empty()) return ours;
        if (!only_bleed(e) && !std::string_view(e.key).starts_with("only_")) game = coop_ours(e, std::move(game));
    }
    return bleeds.empty() ? game : skill_text::in_first_paragraph(std::move(game), bleeds);
}

bool apply(UObject* skill, const Entry& e, const wchar_t* field)
{
    const bool on = bleed_weight(e) > 0 || (balance::skills_planned() && !only_bleed(e));
    FProperty* prop = ue::prop(skill, field);
    if (!prop) return false;
    return put(std::string(e.key) + "." + ue::to_utf8(field), prop->ContainerPtrToValuePtr<uint8_t>(skill), static_cast<size_t>(prop->GetSize()), on, [&](const std::string& game) { return skill_ours(e, game); });
}

// Pictos and Luminas share one text, in the game's table of their effects.
std::string picto_ours(const char* id, const std::string& game)
{
    const std::string key = std::string("picto_") + id, all = ui::text(key + "_all");
    return all != key + "_all" ? all : skill_text::with_effect(game, "", "", ui::text(key + "_line"));   // a text that isn't there comes back as its key
}

// A row of the game's table by its own name, or by the class of its effect.
bool row_of(const game::PassiveRow& row, const char* id) { return pictos::same(row.id, id) || (!row.cls.empty() && pictos::same(row.cls, pictos::effect_class(id))); }

bool apply_pictos(bool on)
{
    bool changed = false;
    for (const auto& row : game::passive_rows())
        for (const char* id : pictos::kAll)
            if (row_of(row, id)) changed |= put("picto_" + std::string(id) + "@" + row.table, row.text, row.text_size, on, [&](const std::string& game) { return picto_ours(id, game); });
    return changed;
}

// The menus' own copies, made when the save was loaded, if that was before the table was changed. Each gets a text of its own, because the game throws these away.
void refresh_pictos(bool on)
{
    std::vector<UObject*> all;
    ue::find_all_of(STR("BP_PassiveEffectInstance_C"), all);
    const auto rows = game::passive_rows();
    int done = 0;
    for (UObject* o : all) {
        FProperty* holder = o ? ue::prop(o, STR("PassiveDefinition")) : nullptr;
        auto* sp = CastField<FStructProperty>(holder);
        FProperty* text = sp ? ue::struct_member(sp->GetStruct(), STR("Description")) : nullptr;
        if (!text) continue;
        const std::string id = ue::get_name_string(o, STR("PassiveEffectID"));
        const char* ours = nullptr;
        for (const auto& row : rows) if (pictos::same(row.id, id)) for (const char* k : pictos::kAll) if (row_of(row, k)) ours = k;
        if (!ours) continue;
        auto* at = text->ContainerPtrToValuePtr<uint8_t>(sp->ContainerPtrToValuePtr<void>(o));
        const size_t n = static_cast<size_t>(text->GetSize());
        for (const auto& row : rows) {
            if (!row_of(row, ours) || row.text_size != n) continue;
            const std::string want = read(Bytes(row.text, row.text + n));
            if (want.empty() || read(Bytes(at, at + n)) == want) break;
            const Bytes made = make(want);
            if (made.size() == n) { std::memcpy(at, made.data(), n); ++done; }
            break;
        }
    }
    log().write("picto_texts", JsonObj().add("on", on).add("copies", static_cast<int64_t>(all.size())).add("changed", done));
}

// The skill tree fills its box when a skill is picked there, but the game may load a skill only when the tree opens: the box is then filled again.
void refresh_tree()
{
    std::vector<UObject*> panels;
    ue::find_all_of(STR("WBP_Panel_SkillTree_C"), panels);
    for (UObject* p : panels) {
        UObject* skill = ue::get_object(p, STR("SelectedSkillAsset"));
        UObject* box = ue::get_object(p, STR("SkillTooltip"));
        ue::Call vis(p, STR("IsVisible"));
        if (!skill || !box || !vis || !vis.invoke() || !vis.out_bool(STR("ReturnValue"))) continue;
        ue::Call c(box, STR("Set Skill Data"));
        const bool ok = c && c.set_object(STR("InSkillData"), skill).invoke();
        log().write("skill_tree_refresh", JsonObj().add("skill", ue::to_utf8(skill->GetName())).add("ok", ok));
    }
}

} // namespace

void tick(double dt)
{
    static double now = 0, next = 0;
    static UObject* level = nullptr;
    static bool was_on = false, was_bleed = false, was_shock = false, was_frost = false, was_menu = false, was_battle = false;
    static const char* due = nullptr;   // why a look is needed
    now += dt;
    if (now < next) return;
    next = now + 0.25;
    UObject* controller = game::controller();
    if (!controller || game::map_change_in_progress()) { level = nullptr; return; }   // no search while the game throws a level away (it crashed there)
    // One look per event, no repeated search. The game loads all skills of a hero together with the hero, and keeps them: in the logs of 2026-12-29 and 30,
    // with a look twice a second, no text ever had to be put back after fights, trips to the camp or a save loaded again. A look at each of these moments
    // finds the skills of a new hero, and those the game loads anew after all ("again" and "moved" in the log line).
    const bool on = balance::skills_planned();   // also before the game is open for co-op (Dan's choice, 2026-12-29)
    const bool bleeds = balance::bleed_planned(), shocks = balance::shock_planned(), frosts = balance::frost_planned();
    const bool menu = game::pause_menu_visible(), battle = game::in_battle();
    if (controller != level) due = "level";
    else if (on != was_on || bleeds != was_bleed || shocks != was_shock || frosts != was_frost) due = "switch";
    else if (battle != was_battle) due = "fight";
    else if (menu != was_menu) due = "menu";
    level = controller; was_on = on; was_bleed = bleeds; was_shock = shocks; was_frost = frosts; was_menu = menu; was_battle = battle;
    if (!due || (!on && !bleeds && g_slots.empty())) { due = nullptr; return; }
    if (!prof::claim_heavy("skill_texts")) { next = now; return; }
    const auto t0 = std::chrono::steady_clock::now();
    static std::map<std::string, UObject*> seen;   // addresses, only compared
    g_again = 0;
    int moved = 0, found = 0;
    bool changed = false;
    std::vector<UObject*> loaded;
    ue::find_all_of(STR("BP_DataAsset_Skill_C"), loaded);
    for (UObject* skill : loaded) {
        const std::string name = skill ? ue::to_utf8(skill->GetName()) : std::string();
        for (const Entry& e : kSkills)
            if (name == e.asset) {
                ++found;
                UObject*& before = seen[name];
                if (before && before != skill) ++moved;
                before = skill;
                for (const wchar_t* field : kFields) changed |= apply(skill, e, field);
            }
    }
    if (changed) refresh_tree();
    if (apply_pictos(on)) refresh_pictos(on);
    log().write("skill_texts_look", JsonObj().add("why", due).add("on", on).add("found", found).add("again", g_again).add("moved", moved)
                                        .add("ms", std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count()));
    due = nullptr;
}

void log_all()
{
    std::vector<UObject*> skills;
    ue::find_all_of(STR("BP_DataAsset_Skill_C"), skills);
    for (UObject* s : skills)
        if (s && !ue::get_name_string(s, STR("NameID")).empty())
            log().write("skill_text_seen", JsonObj().add("asset", ue::to_utf8(s->GetName())).add("id", ue::get_name_string(s, STR("NameID"))).add("text", text_of(s, L"Description")));
}

} // namespace e33::ui::skill_texts
