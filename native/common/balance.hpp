// Balance for four heroes: how much stronger each enemy is, in percent. Only the numbers and their text form (balance.txt, messages).
// One rule per line (or per ';'): "name hp speed attack". Names: boss, mini, normal (kinds of enemy), or one enemy's own name
// (as in the game's table, e.g. MM_MirrorRenoir), which wins over its kind. "mixed" (normal enemies) and "mixed_boss" (bosses, Elite, Alpha) are for a fight that gets more enemies
// (common/lineups.hpp): smaller numbers, since the extra ones already add HP and turns. "extra off": no extra enemies. "extra <encounter> <enemy>" (or
// "none"): another one there, or several enemies. "duo off": one hero against a merchant, as in the game. "skills off": bosses' own skills as in the game.
// "plates <enemy> 3": that enemy starts with three plates (also "plates boss 3"). "plate 9.5 20 5" and "picto_armor 18 10 5 25": the numbers of common/armor.hpp. "picto HealingMark heavy": armor of one picto.
// "breaker UnleashCharge 0 1": plates that a skill takes off, and how many when it has what it is built around. "pierce Percee on": goes past plates and limit when it spends its parries.
// "broken 20 25": while it is broken, percent more physical damage, and percent of its health that one attack can take (0: no limit).
// "break_plates 1": plates that go when the enemy is broken. "breakers off": only that takes plates off, no skill of the list.
// "hero_armor off": heroes without armor, Defense against every hit as in the game; plates stay.
// "frost 5 2 8": percent of the usual speed that one frost takes, frost of an ice hit, percent of health for one more.
// "freeze 50 1 75 50": frozen at this percent of its own speed, turns missed, percent less physical and more fire damage. "after_freeze 3 25 25": turns, slower, more physical and earth damage.
// "thaw any on": an ally's fire skill thaws (any, next, off), and a fire skill of the other side that hits (on, off). "frost off": none of that.
// "bleed 10 3 12": Sciel's bleed in Twilight, percent of the skill's damage that each stack does, turns, most stacks. A skill leaves one for each card in it, "bleeds SealedFate 50": half as many.
// "harvest 5 30 4 8 30": heals so many percent for each stack, at most so many, stacks that raise one ally, all allies, and with how much health. "end_slice 200": percent of the damage left.
// "bleed off": none. "twilight_plates 50": percent of the plates that count against Sciel's hits in Twilight (100: all).
// "shock 1 3 60 1 3 25": stacks of a critical lightning hit, percent of health for one more, percent of a hit that jumps to each neighbor at most, turns, turns of Conductive Shock,
// percent that jumps at least (left out: 0).
// "overload 10 13 15 3 25 5": a Break bar's percent of health divided by this is what an enemy takes, heroes and enemies without such a bar, such bosses, turns, percent more elemental
// damage, stacks on top of the first number's (left out: 0).
// "shock off": none of that.
// "wards <enemy> 2": that enemy starts with two Wards (also "wards boss 1"). "ward 35 1": damage that each one takes, in percent of an ordinary enemy's health at that level, and how many
// a boss gets back after a freeze or an Overload (common/ward.hpp). "wards off": none.
// "landed 3 1 1 25 20": what the enemies of Spring Meadows and their variants gain when their attack lands (common/landed.hpp). "landed off": nothing.
// "armor off": no plates and no armor, Defense as in the game. "off" anywhere: no change at all.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "armor.hpp"
#include "bleed.hpp"
#include "frost.hpp"
#include "landed.hpp"
#include "lineups.hpp"
#include "shock.hpp"
#include "ward.hpp"

namespace e33::balance {

struct Change { double hp = 0, speed = 0, attack = 0; };   // percent
inline bool operator==(const Change& a, const Change& b) { return a.hp == b.hp && a.speed == b.speed && a.attack == b.attack; }

struct Rules {
    bool on = false;
    std::map<std::string, Change> by_name;
    bool extra = false;                         // more enemies in the fights of the lists
    std::map<std::string, std::string> extra_by_encounter;   // instead of the lists ("none": no extra enemy; several: with a space)
    bool duo = false;                           // two heroes in merchant fights (sync/duel.cpp)
    bool skills = false;                        // some bosses' own skills do more (sync/skills.cpp)
    bool armor_on = false;                        // plates and armor (sync/armor.cpp)
    bool hero_armor = true;                       // off: heroes as in the game, only enemies have plates
    std::map<std::string, int> plates;
    armor::Numbers armor_numbers;
    armor::Breakers breakers;
    armor::Pictos pictos;                       // only those with another kind than in common/armor.hpp
    bool breaker_list = false;                  // off: only a Break takes plates off
    int break_plates = 0;                       // plates that go when the enemy is broken (its yellow bar), whoever does it
    std::set<std::string> piercing;             // skills that go past the plates and the limit per attack, but only with what they are built around (see armor::Breaks)
    bool frost_on = false;                      // frost and freezing (sync/frost.cpp)
    frost::Numbers frost_numbers;
    bool bleed_on = false;                      // Sciel's bleed in Twilight (sync/bleed.cpp)
    bleed::Numbers bleed_numbers;
    bleed::Special bleeds;                      // skills with another share than their own
    bool shock_on = false;                      // shock and Overloaded (sync/shock.cpp)
    shock::Numbers shock_numbers;
    bool landed_on = false;                     // what an enemy gains when its attack lands (sync/landed.cpp)
    landed::Numbers landed_numbers;
    bool wards_on = false;                      // enemies' shield against frost, shock and Burn (sync/ward.cpp)
    std::map<std::string, int> wards;
    ward::Numbers ward_numbers;
    bool jump = true;                           // the heroes can jump over attacks. Off: no extra enemy whose attacks only a jump avoids. Set by the host from the game, not by balance.txt
};

inline Rules defaults()
{
    return {true, {{"boss", {25, 15, 15}}, {"mini", {20, 15, 10}}, {"normal", {15, 10, 10}}, {"mixed", {5, 10, 5}}, {"mixed_boss", {15, 10, 10}}}, true, {}, true, true, true, true, armor::default_plates(), {}, armor::default_breakers(), {}, true, 1, {std::string(hero_skills::kPercee)}, true, {}, true, {}, {}, true, {}, true, {}, true, ward::default_wards(), {}};
}

// Lines that can't be read are left out and returned in "bad". Rules that are not mentioned keep the value they have in "base".
inline Rules parse(std::string_view text, Rules base, std::vector<std::string>* bad = nullptr)
{
    size_t pos = 0;
    while (pos <= text.size()) {
        size_t end = text.find_first_of("\n;", pos);
        if (end == std::string_view::npos) end = text.size();
        std::string line(text.substr(pos, end - pos));
        pos = end + 1;
        if (line.rfind("\xEF\xBB\xBF", 0) == 0) line.erase(0, 3);
        if (const size_t c = line.find('#'); c != std::string::npos) line.erase(c);
        std::vector<std::string> w;
        std::string cur;
        for (char ch : line + " ") {
            if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '=' || ch == ',' || ch == '%') { if (!cur.empty()) w.push_back(cur); cur.clear(); }
            else cur += ch;
        }
        if (w.empty()) continue;
        if (w.size() == 1 && w[0] == "off") { base.on = false; return base; }
        if (w.size() == 2 && w[0] == "skills" && (w[1] == "on" || w[1] == "off")) { base.skills = w[1] == "on"; continue; }
        if (w.size() == 2 && w[0] == "duo" && (w[1] == "on" || w[1] == "off")) { base.duo = w[1] == "on"; continue; }
        if (w.size() == 2 && w[0] == "armor" && (w[1] == "on" || w[1] == "off")) { base.armor_on = w[1] == "on"; continue; }
        if (w.size() == 2 && w[0] == "frost" && (w[1] == "on" || w[1] == "off")) { base.frost_on = w[1] == "on"; continue; }
        if (w.size() == 2 && w[0] == "bleed" && (w[1] == "on" || w[1] == "off")) { base.bleed_on = w[1] == "on"; continue; }
        if (w.size() == 2 && w[0] == "shock" && (w[1] == "on" || w[1] == "off")) { base.shock_on = w[1] == "on"; continue; }
        if (w.size() == 2 && w[0] == "wards" && (w[1] == "on" || w[1] == "off")) { base.wards_on = w[1] == "on"; continue; }
        if (w.size() == 2 && w[0] == "landed" && (w[1] == "on" || w[1] == "off")) { base.landed_on = w[1] == "on"; continue; }
        if (w.size() == 2 && w[0] == "hero_armor" && (w[1] == "on" || w[1] == "off")) { base.hero_armor = w[1] == "on"; continue; }
        if (w.size() == 3 && w[0] == "pierce" && w[1].size() <= 60 && (w[2] == "on" || w[2] == "off")) {
            if (w[2] == "on") base.piercing.insert(hero_skills::skill_name(w[1])); else base.piercing.erase(hero_skills::skill_name(w[1]));
            continue;
        }
        if (w.size() == 2 && w[0] == "breakers" && (w[1] == "on" || w[1] == "off")) { base.breaker_list = w[1] == "on"; continue; }
        auto number = [&w](size_t i, double most, double& out) {
            char* stop = nullptr;
            const double x = std::strtod(w[i].c_str(), &stop);
            if (!stop || *stop != 0 || !std::isfinite(x) || x < 0 || x > most) return false;
            out = x;
            return true;
        };
        if (w[0] == "frost" || w[0] == "freeze" || w[0] == "after_freeze" || w[0] == "thaw") {
            double v[4]{};
            auto& n = base.frost_numbers;
            auto all = [&](std::initializer_list<double> most) {
                if (w.size() != most.size() + 1) return false;
                size_t i = 0;
                for (double m : most) { if (!number(i + 1, m, v[i])) return false; ++i; }
                return true;
            };
            if (w[0] == "frost" && all({100, 100, 100})) { n.step = v[0]; n.per_hit = std::floor(v[1]); n.share = v[2]; }
            else if (w[0] == "freeze" && all({100, 10, 100, 900})) { n.at = v[0]; n.turns = std::floor(v[1]); n.physical = v[2]; n.fire = v[3]; }
            else if (w[0] == "after_freeze" && all({20, 90, 900})) { n.after_turns = std::floor(v[0]); n.after_slow = v[1]; n.brittle = v[2]; }
            else if (w[0] == "thaw" && w.size() == 3 && (w[1] == "any" || w[1] == "next" || w[1] == "off") && (w[2] == "on" || w[2] == "off")) { n.by_ally = w[1] != "off"; n.only_next = w[1] == "next"; n.by_hit = w[2] == "on"; }
            else if (bad) bad->push_back(line.substr(0, 100));
            continue;
        }
        if (w[0] == "shock" || w[0] == "overload") {
            double v[6]{};
            auto& n = base.shock_numbers;
            const bool first = w[0] == "shock";
            bool ok = w.size() == 6 || w.size() == 7;
            const double most[2][6] = {{100, 100, 100, 20, 20, 100}, {100, 1000, 1000, 20, 900, 1000}};
            for (size_t i = 0; ok && i + 1 < w.size(); ++i) ok = number(i + 1, most[first ? 0 : 1][i], v[i]);
            if (!ok) { if (bad) bad->push_back(line.substr(0, 100)); continue; }
            if (first) { n.per_hit = std::floor(v[0]); n.share = v[1]; n.mirror = v[2]; n.turns = std::floor(v[3]); n.long_turns = std::floor(v[4]); n.first = std::min(v[5], v[2]); }
            else { n.bar = v[0]; n.usual = std::floor(v[1]); n.boss = std::floor(v[2]); n.over_turns = std::floor(v[3]); n.weak = v[4]; n.base = v[5]; }
            continue;
        }
        if (w[0] == "ward" || w[0] == "wards") {
            double a = 0, b = 0;
            if (w[0] == "wards" && w.size() == 3 && w[1].size() <= 100 && number(2, ward::kMaxWards, a)) base.wards[w[1]] = static_cast<int>(a);
            else if (w[0] == "ward" && w.size() == 3 && number(1, 1000, a) && number(2, ward::kMaxWards, b)) base.ward_numbers = {a, std::floor(b)};
            else if (bad) bad->push_back(line.substr(0, 100));
            continue;
        }
        if (w[0] == "landed") {
            double v[5]{};
            const double most[5] = {20, 20, 20, 900, 100};
            bool ok = w.size() == 6;
            for (size_t i = 0; ok && i < 5; ++i) ok = number(i + 1, most[i], v[i]);
            if (ok) base.landed_numbers = {std::floor(v[0]), std::floor(v[1]), std::floor(v[2]), v[3], v[4]};
            else if (bad) bad->push_back(line.substr(0, 100));
            continue;
        }
        if (w[0] == "bleed" || w[0] == "bleeds" || w[0] == "harvest" || w[0] == "end_slice" || w[0] == "twilight_plates") {
            double v[5]{};
            auto& n = base.bleed_numbers;
            if (w[0] == "bleed" && w.size() == 4 && number(1, 100, v[0]) && number(2, 10, v[1]) && number(3, 50, v[2])) { n.percent = v[0]; n.turns = std::floor(v[1]); n.most = std::floor(v[2]); }
            else if (w[0] == "harvest" && w.size() == 6 && number(1, 100, v[0]) && number(2, 100, v[1]) && number(3, 50, v[2]) && number(4, 50, v[3]) && number(5, 100, v[4])) { n.heal = v[0]; n.heal_most = v[1]; n.one_at = std::floor(v[2]); n.all_at = std::floor(v[3]); n.raise = v[4]; }
            else if (w[0] == "end_slice" && w.size() == 2 && number(1, 1000, v[0])) n.burst = v[0];
            else if (w[0] == "bleeds" && w.size() == 3 && w[1].size() <= 60 && number(2, 100, v[0])) base.bleeds[bleed::low(w[1])] = v[0];
            else if (w[0] == "twilight_plates" && w.size() == 2 && number(1, 100, v[0])) base.armor_numbers.twilight_plates = v[0];
            else if (bad) bad->push_back(line.substr(0, 100));
            continue;
        }
        if (w[0] == "plates" || w[0] == "plate" || w[0] == "picto_armor" || w[0] == "picto" || w[0] == "breaker" || w[0] == "break_plates" || w[0] == "broken") {
            double a = 0, b = 0, c = 0, d = 0;
            auto& n = base.armor_numbers;
            if (w[0] == "plates" && w.size() == 3 && w[1].size() <= 100 && number(2, armor::kMaxPlates, a)) base.plates[w[1]] = static_cast<int>(a);
            else if (w[0] == "broken" && w.size() == 3 && number(1, 900, a) && number(2, 100, b)) { n.broken_bonus = a; n.broken_limit = b; }
            else if (w[0] == "break_plates" && w.size() == 2 && number(1, armor::kMaxPlates, a)) base.break_plates = static_cast<int>(a);
            else if (w[0] == "breaker" && w.size() == 4 && w[1].size() <= 60 && number(2, armor::kMaxPlates, a) && number(3, armor::kMaxPlates, b)) base.breakers[hero_skills::skill_name(w[1])] = {static_cast<int>(a), static_cast<int>(b)};
            else if (w[0] == "plate" && w.size() == 4 && number(1, 99, a) && number(2, 100, b) && number(3, 100, c)) { n.plate = a; n.limit_one = b; n.limit_ten = c; }
            else if (w[0] == "picto_armor" && w.size() == 5 && number(1, 1000, a) && number(2, 1000, b) && number(3, 1000, c) && number(4, 1000, d)) { n.heavy = a; n.medium = b; n.light = c; n.curve = d; }
            else if (w[0] == "picto" && w.size() == 3 && w[1].size() <= 60 && armor::picto_rule(w[2])) base.pictos[armor::low(w[1])] = w[2];
            else if (bad) bad->push_back(line.substr(0, 100));
            continue;
        }
        if (w[0] == "jump" && w.size() == 2 && (w[1] == "on" || w[1] == "off")) { base.jump = w[1] == "on"; continue; }
        if (w[0] == "extra") {
            if (w.size() == 2 && (w[1] == "on" || w[1] == "off")) { base.extra = w[1] == "on"; continue; }
            bool fine = w.size() >= 3 && w.size() <= 5;
            std::string list;
            for (size_t i = 1; fine && i < w.size(); ++i) {
                fine = w[i].size() <= 100;
                if (i > 1) list += (i > 2 ? " " : "") + w[i];
            }
            if (fine) { base.extra_by_encounter[w[1]] = list; continue; }
            if (bad) bad->push_back(line.substr(0, 100));
            continue;
        }
        bool ok = w.size() == 4 && w[0].size() <= 100;
        double v[3]{};
        for (size_t i = 0; ok && i < 3; ++i) {
            char* stop = nullptr;
            v[i] = std::strtod(w[i + 1].c_str(), &stop);
            ok = stop && *stop == 0 && std::isfinite(v[i]) && v[i] >= -90 && v[i] <= 900;
        }
        if (ok) base.by_name[w[0]] = {v[0], v[1], v[2]};
        else if (bad) bad->push_back(line.substr(0, 100));
    }
    return base;
}

inline std::string text(const Rules& r)
{
    if (!r.on) return "off";
    auto num = [](double v) { std::string s = std::to_string(v); s.erase(s.find_last_not_of('0') + 1); if (s.back() == '.') s.pop_back(); return s; };
    std::string out;
    for (const auto& [n, c] : r.by_name) out += (out.empty() ? "" : ";") + n + " " + num(c.hp) + " " + num(c.speed) + " " + num(c.attack);
    out += out.empty() ? "" : ";";
    out += r.extra ? "extra on" : "extra off";
    if (!r.jump) out += ";jump off";
    out += r.duo ? ";duo on" : ";duo off";
    out += r.skills ? ";skills on" : ";skills off";
    const auto& a = r.armor_numbers;
    out += r.armor_on ? ";armor on" : ";armor off";
    out += r.hero_armor ? ";hero_armor on" : ";hero_armor off";
    out += ";plate " + num(a.plate) + " " + num(a.limit_one) + " " + num(a.limit_ten) + ";picto_armor " + num(a.heavy) + " " + num(a.medium) + " " + num(a.light) + " " + num(a.curve);
    for (const auto& [n, k] : r.pictos) out += ";picto " + n + " " + k;
    for (const auto& [n, c] : r.plates) out += ";plates " + n + " " + std::to_string(c);
    out += std::string(r.breaker_list ? ";breakers on" : ";breakers off") + ";break_plates " + std::to_string(r.break_plates) + ";broken " + num(a.broken_bonus) + " " + num(a.broken_limit);
    for (const auto& [n, c] : r.breakers) out += ";breaker " + n + " " + std::to_string(c.plates) + " " + std::to_string(c.more);
    for (const auto& n : r.piercing) out += ";pierce " + n + " on";
    const auto& f = r.frost_numbers;
    out += r.frost_on ? ";frost on" : ";frost off";
    out += ";frost " + num(f.step) + " " + num(f.per_hit) + " " + num(f.share) + ";freeze " + num(f.at) + " " + num(f.turns) + " " + num(f.physical) + " " + num(f.fire);
    out += ";after_freeze " + num(f.after_turns) + " " + num(f.after_slow) + " " + num(f.brittle) + ";thaw " + (!f.by_ally ? "off" : f.only_next ? "next" : "any") + (f.by_hit ? " on" : " off");
    const auto& l = r.bleed_numbers;
    out += std::string(r.bleed_on ? ";bleed on" : ";bleed off") + ";bleed " + num(l.percent) + " " + num(l.turns) + " " + num(l.most) + ";harvest " + num(l.heal) + " " + num(l.heal_most) + " " + num(l.one_at) + " " + num(l.all_at) + " " + num(l.raise)
         + ";end_slice " + num(l.burst) + ";twilight_plates " + num(a.twilight_plates);
    for (const auto& [n, c] : r.bleeds) out += ";bleeds " + n + " " + num(c);
    const auto& s = r.shock_numbers;
    out += std::string(r.shock_on ? ";shock on" : ";shock off") + ";shock " + num(s.per_hit) + " " + num(s.share) + " " + num(s.mirror) + " " + num(s.turns) + " " + num(s.long_turns) + " " + num(s.first)
         + ";overload " + num(s.bar) + " " + num(s.usual) + " " + num(s.boss) + " " + num(s.over_turns) + " " + num(s.weak) + " " + num(s.base);
    const auto& h = r.landed_numbers;
    out += std::string(r.landed_on ? ";landed on" : ";landed off") + ";landed " + num(h.shell) + " " + num(h.shields) + " " + num(h.ap) + " " + num(h.leech) + " " + num(h.heal);
    out += std::string(r.wards_on ? ";wards on" : ";wards off") + ";ward " + num(r.ward_numbers.share) + " " + num(r.ward_numbers.back);
    for (const auto& [n, c] : r.wards) out += ";wards " + n + " " + std::to_string(c);
    for (const auto& [enc, e] : r.extra_by_encounter) out += ";extra " + enc + " " + e;
    return out;
}

// Rules sent by the host. Nothing sent (a build without them): no change.
inline Rules from_host(std::string_view sent)
{
    if (sent.empty()) return {};
    return parse(sent, Rules{true, {}});
}

// Kind of an enemy, from the name of the table that the game takes its stats from (DT_EnemyArchetype_Boss_Hard...).
// "" for a Petank: it runs away after some turns, so a faster one would only be harder to catch.
inline std::string kind(std::string_view table, std::string_view enemy)
{
    if (table.find("Petank") != std::string_view::npos || enemy.find("Petank") != std::string_view::npos) return "";
    if (table.find("Boss") != std::string_view::npos) return "boss";
    if (table.find("Elite") != std::string_view::npos || table.find("Alpha") != std::string_view::npos) return "mini";
    return "normal";
}

// Extra enemies of Act 1 with an attack that only a jump avoids. The game teaches the jump at the end of the Manor in Flying Waters; before that, nobody can do anything about such a hit.
// From the fight logs up to 2027-01-01: 11 of the Cruler's 32 hits, none of the other enemies of Spring Meadows and Flying Waters that join fights.
inline bool needs_jump(const std::string& enemy) { return enemy == "GO_Cruler" || enemy == "SC_CultistHeavy"; }

// The extra enemies of a fight, none for most bosses: normal fights are filled up to four, bosses get their helpers. In every co-op fight, however many heroes there are.
inline std::vector<std::string> extra_for(const Rules& r, const std::string& encounter, bool coop)
{
    if (!r.on || !r.extra || !coop) return {};
    const std::string_view helpers = boss_helpers(encounter);
    std::string list(helpers.empty() ? extra_enemy(encounter) : helpers);
    if (auto it = r.extra_by_encounter.find(encounter); it != r.extra_by_encounter.end()) list = it->second == "none" ? "" : it->second;
    std::vector<std::string> out;
    for (size_t pos = 0; pos < list.size();) {
        const size_t end = std::min(list.find(' ', pos), list.size());
        if (end > pos) out.push_back(list.substr(pos, end - pos));
        if (end > pos && !r.jump && needs_jump(out.back())) out.back() = "GO_Demineur";
        pos = end + 1;
    }
    return out;
}


// mixed: this fight has extra enemies.
inline const Change* find(const Rules& r, const std::string& kind, const std::string& enemy, bool mixed = false)
{
    if (!r.on) return nullptr;
    auto it = r.by_name.find(enemy);
    if (it == r.by_name.end() && mixed && !kind.empty()) it = r.by_name.find(kind == "normal" ? "mixed" : "mixed_boss");
    if (it == r.by_name.end()) it = r.by_name.find(kind);
    return it == r.by_name.end() ? nullptr : &it->second;
}

// Where to put an enemy whose place in the arena is missing or taken by a big one: next to "main" (the fight's first enemy), on the line
// across the direction to the heroes, on the first side and at the first distance where nobody else stands.
struct Standing { double x = 0, y = 0, radius = 0; };
inline constexpr double kGap = 60, kFar = 2500;

inline bool stands_well(const Standing& a, const std::vector<Standing>& others)
{
    for (size_t i = 0; i < others.size(); ++i) {
        const double d = std::hypot(a.x - others[i].x, a.y - others[i].y);
        if (d < a.radius + others[i].radius || (i == 0 && d > kFar + others[i].radius)) return false;   // others[0] : main
    }
    return true;
}

inline Standing place_beside(Standing a, const std::vector<Standing>& others, double heroes_x, double heroes_y)
{
    if (others.empty()) return a;
    const Standing& m = others[0];
    double dx = heroes_x - m.x, dy = heroes_y - m.y;
    const double len = std::hypot(dx, dy);
    if (len < 1) { dx = 1; dy = 0; } else { dx /= len; dy /= len; }
    for (int step = 0; step < 12; ++step)
        for (int side : {1, -1}) {
            const double d = side * (m.radius + a.radius + kGap + step * 100.0);
            const Standing at{m.x - dy * d, m.y + dx * d, a.radius};
            if (stands_well(at, others)) return at;
        }
    const double d = m.radius + a.radius + kGap;
    return {m.x - dy * d, m.y + dx * d, a.radius};
}

// The place for an enemy called in during the fight, when the one it asks for is taken: the lowest free one, -1 for none. Place 0 is the boss's.
inline int free_spot(const std::vector<int>& taken, int spots)
{
    for (int i = 1; i < spots; ++i)
        if (std::find(taken.begin(), taken.end(), i) == taken.end()) return i;
    return -1;
}

// Whole numbers, like the game's own tables.
inline double scaled(double v, double percent) { return std::round(v * (100.0 + percent) / 100.0); }

} // namespace e33::balance
