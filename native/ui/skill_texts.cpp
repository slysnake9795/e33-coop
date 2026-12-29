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
#include "../common/skill_text.hpp"
#include "../hooks/game.hpp"
#include "../hooks/log.hpp"
#include "../hooks/ue.hpp"
#include "../sync/balance.hpp"
#include "../sync/coop.hpp"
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
    {"skill_immolation", L"/Game/Gameplay/SkillTree/Content/Lune/Skills/DA_Skill_Lune_Immolation.DA_Skill_Lune_Immolation"},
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

// A status as the game writes it (colour, icon, language), taken from a skill of the game that gives it: Revitalization, Guard Up.
std::string status_word(const std::string& key)
{
    const bool regen = key == "skill_healing_light";
    if (!regen && key != "skill_earth_rising" && key != "skill_mayhem") return {};
    UObject* s = ue::find_object(regen ? L"/Game/Gameplay/SkillTree/Content/Lune/Skills/DA_Skill_Lune_Revitalization.DA_Skill_Lune_Revitalization" : L"/Game/Gameplay/SkillTree/Content/Maelle/Skills/DA_Skill_Maelle_GuardUp.DA_Skill_Maelle_GuardUp");
    const std::string t = s ? text_of(s, L"Description") : std::string();
    const std::string w = regen ? skill_text::keyword_of(t, {"Regen", "regen", "Régén", "régén"}) : skill_text::keyword_of(t, {"Shell", "Carapace"});
    return w.empty() ? ui::text(regen ? "regen" : "shell") : w;
}

void apply(UObject* skill, const Entry& e, const wchar_t* field, bool on)
{
    FProperty* prop = ue::prop(skill, field);
    if (!prop) return;
    const size_t n = static_cast<size_t>(prop->GetSize());
    auto* at = prop->ContainerPtrToValuePtr<uint8_t>(skill);
    const std::string name = std::string(e.key) + "." + ue::to_utf8(field);
    Slot& s = g_slots[name];
    const bool ours_in = s.ours.size() == n && std::memcmp(at, s.ours.data(), n) == 0;
    if (!ours_in) s.game.assign(at, at + n);   // first time, or the game loaded the skill again
    if (!on) {
        if (ours_in) {
            std::memcpy(at, s.game.data(), n);
            log().write("skill_text", JsonObj().add("text", name).add("on", false));
        }
        return;
    }
    const std::string game = read(s.game);   // in the game's language of the moment
    if (game.empty()) return;
    const std::vector<std::string> args = {status_word(e.key)};
    // Mayhem's five lines and all of the game's own don't fit the box in a fight: there only the game's first line stays. The skill menu shows all.
    const bool first_only = std::string_view(e.key) == "skill_mayhem" && std::wstring_view(field) == L"ShortDescription";
    const std::string want = skill_text::with_effect(first_only ? game.substr(0, game.find_first_of("\r\n")) : game, ui::text(std::string(e.key) + "_word"), ui::text(std::string(e.key) + "_join", args), ui::text(std::string(e.key) + "_line", args));
    if (ours_in && s.shown == want) return;
    const Bytes made = make(want);
    if (made.size() != n) return;
    s.ours = made;
    s.shown = want;
    std::memcpy(at, made.data(), n);
    log().write("skill_text", JsonObj().add("text", name).add("on", true).add("game", game).add("now", read(Bytes(at, at + n))));
}

} // namespace

void tick(double dt)
{
    static double now = 0, next = 0;
    now += dt;
    if (now < next) return;
    next = now + 0.5;
    const bool on = coop::active() && balance::skills_planned();
    if (!on && g_slots.empty()) return;
    for (const Entry& e : kSkills)
        if (UObject* skill = ue::find_object(e.asset))
            for (const wchar_t* field : kFields) apply(skill, e, field, on);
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
