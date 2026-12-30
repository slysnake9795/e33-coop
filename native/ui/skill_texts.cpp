#include "skill_texts.hpp"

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
#include "../common/pictos.hpp"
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

struct Entry { const char* key; const wchar_t* asset; };
constexpr Entry kSkills[] = {
    {"skill_lumiere_assault", L"/Game/Gameplay/SkillTree/Content/Gustave/DA_Skill_Gustave_Combo1.DA_Skill_Gustave_Combo1"},
    {"skill_overcharge", L"/Game/Gameplay/SkillTree/Content/Gustave/DA_Skill_Gustave_UnleashCharge.DA_Skill_Gustave_UnleashCharge"},
    {"skill_powerful", L"/Game/Gameplay/SkillTree/Content/Gustave/DA_Skill_Gustave_Powerful.DA_Skill_Gustave_Powerful"},
    {"skill_marking_shot", L"/Game/Gameplay/SkillTree/Content/Gustave/DA_Skill_Gustave_MarkingShot.DA_Skill_Gustave_MarkingShot"},
    {"skill_recovery", L"/Game/Gameplay/SkillTree/Content/Gustave/DA_Skill_Gustave_PerfectRecovery.DA_Skill_Gustave_PerfectRecovery"},
    {"skill_from_fire", L"/Game/Gameplay/SkillTree/Content/Gustave/DA_Skill_Gustave_FromFire.DA_Skill_Gustave_FromFire"},
    {"skill_shatter", L"/Game/Gameplay/SkillTree/Content/Gustave/DA_Skill_Gustave_PerfectBreak.DA_Skill_Gustave_PerfectBreak"},
    {"skill_strike_storm", L"/Game/Gameplay/SkillTree/Content/Gustave/DA_Skill_Gustave_Strikestorm.DA_Skill_Gustave_Strikestorm"},
    {"skill_offensive_switch", L"/Game/Gameplay/SkillTree/Content/Maelle/Skills/DA_Skill_Maelle_OffensiveSwitch.DA_Skill_Maelle_OffensiveSwitch"},
    {"skill_spark", L"/Game/Gameplay/SkillTree/Content/Maelle/Skills/DA_Skill_Maelle_NEW18_Spark.DA_Skill_Maelle_NEW18_Spark"},
    {"skill_swift_stride", L"/Game/Gameplay/SkillTree/Content/Maelle/Skills/DA_Skill_Maelle_NEW4_FireRise.DA_Skill_Maelle_NEW4_FireRise"},
    {"skill_guard_up", L"/Game/Gameplay/SkillTree/Content/Maelle/Skills/DA_Skill_Maelle_GuardUp.DA_Skill_Maelle_GuardUp"},
    {"skill_mezzo_forte", L"/Game/Gameplay/SkillTree/Content/Maelle/Skills/DA_Skill_Maelle_NEW11_MezzoForte.DA_Skill_Maelle_NEW11_MezzoForte"},
    {"skill_egide", L"/Game/Gameplay/SkillTree/Content/Maelle/Skills/DA_Skill_Maelle_NEW7_Egide.DA_Skill_Maelle_NEW7_Egide"},
    {"skill_percee", L"/Game/Gameplay/SkillTree/Content/Maelle/Skills/DA_Skill_Maelle_NEW14_Percee.DA_Skill_Maelle_NEW14_Percee"},
    {"skill_fleuret_fury", L"/Game/Gameplay/SkillTree/Content/Maelle/Skills/DA_Skill_Maelle_FleuretFury.DA_Skill_Maelle_FleuretFury"},
    {"skill_momentum_strike", L"/Game/Gameplay/SkillTree/Content/Maelle/Skills/DA_Skill_Maelle_MomentumStrike.DA_Skill_Maelle_MomentumStrike"},
    {"skill_payback", L"/Game/Gameplay/SkillTree/Content/Maelle/Skills/DA_Skill_Maelle_NEW13_Payback.DA_Skill_Maelle_NEW13_Payback"},
    {"skill_focused_foretell", L"/Game/Gameplay/SkillTree/Content/Sciel/Skills/DA_Skill_Sciel_new2_Foretelling2.DA_Skill_Sciel_new2_Foretelling2"},
    {"skill_marking_card", L"/Game/Gameplay/SkillTree/Content/Sciel/Skills/DA_Skill_Sciel_new14_ShadowTargeting.DA_Skill_Sciel_new14_ShadowTargeting"},
    {"skill_searing_bond", L"/Game/Gameplay/SkillTree/Content/Sciel/Skills/DA_Skill_Sciel_SearingBond.DA_Skill_Sciel_SearingBond"},
    {"skill_spectral_sweep", L"/Game/Gameplay/SkillTree/Content/Sciel/Skills/DA_Skill_Sciel_SpectralSweep.DA_Skill_Sciel_SpectralSweep"},
    {"skill_twilight_slash", L"/Game/Gameplay/SkillTree/Content/Sciel/Skills/DA_Skill_Sciel_new3_GrimPrediction.DA_Skill_Sciel_new3_GrimPrediction"},
    {"skill_sciel_rush", L"/Game/Gameplay/SkillTree/Content/Sciel/Skills/DA_Skill_Sciel_SpeedUp.DA_Skill_Sciel_SpeedUp"},
    {"skill_intervention", L"/Game/Gameplay/SkillTree/Content/Sciel/Skills/DA_Skill_Sciel_Intervention.DA_Skill_Sciel_Intervention"},
    {"skill_fortunes_fury", L"/Game/Gameplay/SkillTree/Content/Sciel/Skills/DA_Skill_Sciel_FortunesFury.DA_Skill_Sciel_FortunesFury"},
    {"skill_immolation", L"/Game/Gameplay/SkillTree/Content/Lune/Skills/DA_Skill_Lune_Immolation.DA_Skill_Lune_Immolation"},
    {"skill_wildfire", L"/Game/Gameplay/SkillTree/Content/Lune/Skills/DA_Skill_Lune_Wildfire.DA_Skill_Lune_Wildfire"},
    {"skill_rockslide", L"/Game/Gameplay/SkillTree/Content/Lune/Skills/DA_Skill_Lune_EarthSpike.DA_Skill_Lune_EarthSpike"},
    {"skill_rebirth", L"/Game/Gameplay/SkillTree/Content/Lune/Skills/DA_Skill_Lune_Rebirth.DA_Skill_Lune_Rebirth"},
    {"skill_ice_lance", L"/Game/Gameplay/SkillTree/Content/Lune/Skills/DA_Skill_Lune_IceGust.DA_Skill_Lune_IceGust"},
    {"skill_healing_light", L"/Game/Gameplay/SkillTree/Content/Lune/Skills/DA_Skill_Lune_HealingLight.DA_Skill_Lune_HealingLight"},
    {"skill_thunderfall", L"/Game/Gameplay/SkillTree/Content/Lune/Skills/DA_Skill_Lune_Thunderfall.DA_Skill_Lune_Thunderfall"},
    {"skill_electrify", L"/Game/Gameplay/SkillTree/Content/Lune/Skills/DA_Skill_Lune_Electrify.DA_Skill_Lune_Electrify"},
    {"skill_thermal_transfer", L"/Game/Gameplay/SkillTree/Content/Lune/Skills/DA_Skill_Lune_ThermalTransfer.DA_Skill_Lune_ThermalTransfer"},
    {"skill_mayhem", L"/Game/Gameplay/SkillTree/Content/Lune/Skills/DA_Skill_Lune_Mayhem.DA_Skill_Lune_Mayhem"},
    {"skill_earth_rising", L"/Game/Gameplay/SkillTree/Content/Lune/Skills/DA_Skill_Lune_EarthQuake.DA_Skill_Lune_EarthQuake"},
};
constexpr const wchar_t* kFields[] = {L"Description", L"ShortDescription"};

// One text of one skill: the game's own FText and ours, as raw bytes. Neither is ever released: each keeps the one reference it was made
// with, so writing the bytes back and forth is safe. (A few hundred bytes for each time the game loads the skill anew.)
struct Slot { Bytes game, ours; std::string shown; };
std::map<std::string, Slot> g_slots;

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
    std::memcpy(at, made.data(), n);
    log().write("skill_text", JsonObj().add("text", name).add("on", true).add("game", game).add("now", read(Bytes(at, at + n))));
    return true;
}

std::string skill_ours(const Entry& e, std::string game)
{
    // Mayhem's five effects and all of the game's own text don't fit the box in a fight, which shows the long text (build 72 pictures): ours says both, in six lines.
    const std::string key = e.key, line = ui::text(key + "_line");
    // Four skills reach more heroes than the game's text says. In From Fire's and Sciel's Rush that is all there is to say.
    const bool other = (key == "skill_powerful" || key == "skill_from_fire" || key == "skill_guard_up" || key == "skill_sciel_rush") && skill_text::replace(game, ui::text(key + "_from"), ui::text(key + "_to"));
    return other && (key == "skill_from_fire" || key == "skill_sciel_rush") ? game : key == "skill_mayhem" ? line : skill_text::with_effect(game, ui::text(key + "_word"), ui::text(key + "_join"), line);
}

bool apply(UObject* skill, const Entry& e, const wchar_t* field, bool on)
{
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

bool apply_pictos(bool on)
{
    bool changed = false;
    for (const auto& row : game::passive_rows())
        for (const char* id : pictos::kAll)
            if (pictos::same(row.id, id)) changed |= put("picto_" + std::string(id) + "@" + row.table, row.text, row.text_size, on, [&](const std::string& game) { return picto_ours(id, game); });
    return changed;
}

// The menus' own copies, made when the save was loaded, if that was before the table was changed. Each gets a text of its own, because the game throws these away.
void refresh_pictos(bool on)
{
    std::vector<UObject*> all;
    UObjectGlobals::FindAllOf(STR("BP_PassiveEffectInstance_C"), all);
    const auto rows = game::passive_rows();
    int done = 0;
    for (UObject* o : all) {
        FProperty* holder = o ? ue::prop(o, STR("PassiveDefinition")) : nullptr;
        auto* sp = CastField<FStructProperty>(holder);
        FProperty* text = sp ? ue::struct_member(sp->GetStruct(), STR("Description")) : nullptr;
        if (!text) continue;
        const std::string id = ue::get_name_string(o, STR("PassiveEffectID"));
        const char* ours = nullptr;
        for (const char* k : pictos::kAll) if (pictos::same(id, k)) ours = k;
        if (!ours) continue;
        auto* at = text->ContainerPtrToValuePtr<uint8_t>(sp->ContainerPtrToValuePtr<void>(o));
        const size_t n = static_cast<size_t>(text->GetSize());
        for (const auto& row : rows) {
            if (!pictos::same(row.id, ours) || row.text_size != n) continue;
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
    UObjectGlobals::FindAllOf(STR("WBP_Panel_SkillTree_C"), panels);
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
    now += dt;
    if (now < next) return;
    next = now + 0.5;
    const bool on = balance::skills_planned();   // also before the game is open for co-op (Dan's choice, 2026-12-29)
    if (!on && g_slots.empty()) return;
    bool changed = false;
    for (const Entry& e : kSkills)
        if (UObject* skill = ue::find_object(e.asset))
            for (const wchar_t* field : kFields) changed |= apply(skill, e, field, on);
    if (changed) refresh_tree();
    if (apply_pictos(on)) refresh_pictos(on);
}

void log_all()
{
    std::vector<UObject*> skills;
    UObjectGlobals::FindAllOf(STR("BP_DataAsset_Skill_C"), skills);
    for (UObject* s : skills)
        if (s && !ue::get_name_string(s, STR("NameID")).empty())
            log().write("skill_text_seen", JsonObj().add("asset", ue::to_utf8(s->GetName())).add("id", ue::get_name_string(s, STR("NameID"))).add("text", text_of(s, L"Description")));
}

} // namespace e33::ui::skill_texts
