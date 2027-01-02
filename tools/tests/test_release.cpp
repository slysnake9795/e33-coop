// Tests unitaires de l'installation et des mises à jour (native/common/release.hpp) : versions, tags, SHA256SUMS,
// bibliothèques Steam et recherche du jeu, fichier settings.ini. Exécutés en CI via ctest.
#include <cstdio>
#include <map>
#include <set>
#include <string>

#include "../../native/common/balance.hpp"
#include "../../native/common/duel.hpp"
#include "../../native/common/hero_skills.hpp"
#include "../../native/common/pictos.hpp"
#include "../../native/common/plates_card.hpp"
#include "../../native/common/hero_texts.hpp"
#include "../../native/common/skill_text.hpp"
#include "../../native/common/skills.hpp"
#include "../../native/common/shock.hpp"
#include "../../native/common/release.hpp"

using namespace e33::release;

static int g_fail = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); ++g_fail; } } while (0)

static void test_versions()
{
    CHECK(parse_version("0.6.0").has_value());
    CHECK(parse_version("v1.2.3") == (Version{1, 2, 3}));
    CHECK(parse_version("1.2.3-dev") == (Version{1, 2, 3}));
    CHECK(!parse_version("1.2"));
    CHECK(!parse_version("1.2.x"));
    CHECK(!parse_version("1.2.3.4"));
    CHECK(!parse_version(""));
    CHECK(compare_versions("0.6.0", "0.5.9") > 0);
    CHECK(compare_versions("v0.6.0", "0.6.0") == 0);
    CHECK(compare_versions("0.10.0", "0.9.9") > 0);   // numérique, pas lexical
    CHECK(compare_versions("1.0.0", "0.99.99") > 0);
    CHECK(compare_versions("0.5.0", "0.5.1") < 0);
    CHECK(compare_versions("garbage", "0.0.1") < 0);   // illisible : plus ancienne
    CHECK(valid_tag("v0.6.0"));
    CHECK(valid_tag("v10.20.30"));
    CHECK(!valid_tag("0.6.0"));
    CHECK(!valid_tag("v0.6.0-rc1"));
    CHECK(!valid_tag("v0.6.0/../../x"));
    CHECK(!valid_tag("v0.6"));
}

static void test_balance()
{
    using namespace e33::balance;
    std::vector<std::string> bad;
    Rules r = parse("\xEF\xBB\xBF# x\r\nboss = 30, 15%, 5\r\n# normal = 1 1 1\r\nMM_MirrorRenoir = 40 10 -10  # mine\r\nmini = 20\r\nnormal = a b c\r\nnormal = 1 2 9999", defaults(), &bad);
    CHECK(r.on && bad.size() == 3);
    CHECK((r.by_name["boss"] == Change{30, 15, 5}));
    CHECK((r.by_name["normal"] == Change{15, 10, 10}));
    CHECK((*find(r, "boss", "MM_MirrorRenoir") == Change{40, 10, -10}));
    CHECK((*find(r, "boss", "Other") == Change{30, 15, 5}));
    CHECK(!find(r, "", "SM_Petank"));
    const Rules sent = from_host(text(r));
    CHECK(sent.on && sent.by_name == r.by_name);
    CHECK((parse("boss=12.5 0 0", defaults()).by_name["boss"] == from_host("boss 12.5 0 0").by_name["boss"]));
    CHECK(!parse("off", defaults()).on && text(parse("off", defaults())) == "off");
    CHECK(!from_host("off").on && !from_host("").on);
    CHECK(kind("DT_EnemyArchetype_OPBoss_Hard", "X") == "boss" && kind("DT_EnemyArchetype_Elite", "X") == "mini" && kind("DT_EnemyArchetype_Alpha_Easy", "X") == "mini");
    CHECK(kind("DT_EnemyArchetype_Weak", "X") == "normal" && kind("", "X") == "normal" && kind("DT_EnemyArchetype_Boss", "SM_Petank").empty());
    using V = std::vector<std::string>;
    auto normal = [](const Rules& x, const char* e) { return extra_for(x, e, true); };
    CHECK(sent.extra && !from_host("boss 1 1 1").extra);
    CHECK((normal(r, "SM_Portier*1Lancelier*1Volester*1") == V{"SM_Abbest"} && normal(r, "SM_Portier*1") == V{"SM_Lancelier", "SM_Abbest", "SM_Volester"} && normal(r, "SM_Lancelier*2") == V{"SM_Volester", "SM_Abbest"}));
    // Left out for good: tutorials and the story's first fights under each of their names, scenes, the prologue.
    for (const char* e : {"SM_FirstPortier*1", "SM_FirstPortier_NoTuto*1", "SM_FirstLancelier*1", "SM_FirstLancelierNoTuto*1", "SM_Volester_TutoFlying*1", "SM_EvequeLuneScript*1", "GO_Curator_JumpTutorial*1", "GO_Curator_JumpTutorial_NoTuto*1", "GO_Cruler_JumpTutorial*1", "FB_Chalier_GradientCounterTutorial*1",
                          "FB_Chalier_GradientCounterTutorial_NoTuto*1", "MM_Stalact_GradientAttackTutorial*1", "OL_VersoDisappears_Chevaliere*2", "L_MaelleTutorial*1", "LU_Act1_Mime", "LU_Act1_MaelleTutorialCivilian", "LU_Act1_MaelleNoTutorialCivilian"}) CHECK(normal(r, e).empty());
    CHECK(std::is_sorted(std::begin(kExtra), std::end(kExtra), [](const auto& a, const auto& b) { return a.first < b.first; }));
    for (const auto& [e, list] : kExtra) { const V x = normal(r, std::string(e).c_str()); CHECK(x.size() >= 1 && x.size() <= 3 && boss_helpers(e).empty() && std::none_of(x.begin(), x.end(), [](const std::string& n) { return n.find("Tuto") != n.npos || n.find("First") != n.npos || n.find("ALPHA") != n.npos || n.find("Alpha") != n.npos || n.find("Mime") != n.npos; })); }
    for (const char* e : {"MM_MirrorRenoir", "Petank_Orange", "WM_Petank_Alpha", "SI_Mime*1", "GO_LusterAlpha", "Merchant_Reacher", "LU_Act1_Sophie", "EN_Francois", ""}) CHECK(normal(r, e).empty());
    CHECK(normal({}, "SM_Portier*1").empty() && normal(parse("extra off", defaults()), "SM_Portier*1").empty() && normal(parse("extra off", defaults()), "SM_Eveque*1").empty());
    CHECK(extra_for(r, "SM_Portier*1", true).size() == 3 && extra_for(r, "SM_Portier*1", false).empty() && extra_for(r, "SM_Eveque*1", false).empty());
    {   // before the jump is learned, and the joining PC hears it from the host
        Rules early = r; early.jump = false;
        CHECK(!from_host(text(early)).jump && from_host(text(r)).jump);
        CHECK((normal(from_host(text(early)), "GO_Demineur*2") == V{"GO_Luster", "GO_Demineur"} && normal(r, "GO_Demineur*2") == V{"GO_Luster", "GO_Cruler"} && normal(early, "GO_Luster*2_Demineur*1") == V{"GO_Demineur"}));
        for (const auto& [e, list] : kExtra) { const V x = normal(early, std::string(e).c_str()); CHECK(x.size() == normal(r, std::string(e).c_str()).size() && std::find(x.begin(), x.end(), "GO_Cruler") == x.end()); }
    }
    CHECK(extra_for(r, "SM_Eveque*1", true) == V{"SM_Lancelier"} && normal(r, "GO_Goblu").empty());
    CHECK((extra_for(r, "GO_Bourgeon*1", true) == V{"GO_Luster"} && normal(r, "QUEST_GrownBourgeon").size() == 2 && normal(r, "YF_GlaiseBoss*1") == V{"YF_Jar", "YF_Potier"}));
    for (const char* e : {"SM_Lancelier_Alpha", "FB_TroubadourAlpha", "SM_Abbest_Alpha*1", "WM_Bruler_Alpha"}) CHECK(extra_for(r, e, true).size() == 3);
    {
        size_t helpers = 0;
        for (const char* e : {"Merchant_GoblusLair", "Merchant_GestralVillage1", "Merchant_GestralVillage2", "Merchant_SeaCliff", "Merchant_YellowForest"}) { const V x = extra_for(r, e, true); CHECK(!x.empty() && x.size() <= 2); helpers += x.size(); }
        CHECK(helpers == 7);
        CHECK(r.duo && sent.duo && !from_host(text(parse("duo off", defaults()))).duo && !from_host("boss 1 1 1").duo);
        using namespace e33::duel;
        const std::vector<Member> four{{"Frey", 0}, {"Lune", 1}, {"Maelle", 0}, {"Sciel", 1}};
        CHECK(is_merchant("Merchant_SeaCliff") && !is_merchant("SM_Portier*1") && !is_merchant("QUEST_Merchant_"));
        for (const char* e : {"QUEST_BertrandBigHands*1", "QUEST_DominiqueGiantFeet*1", "QUEST_MatthieuTheColossus*1", "QUEST_JulienTinyHead*1"}) CHECK(is_arena(e) && is_duel(e) && !is_merchant(e) && extra_for(r, e, true).size() == 1);
        CHECK(is_duel("GV_Sciel*1") && extra_for(r, "GV_Sciel*1", true).empty() && is_duel("Merchant_SeaCliff") && !is_arena("Merchant_SeaCliff"));
        for (const char* e : {"GV_Golgra", "QUEST_DominiqueGiantFeet_ScielTuto*1", "SC_MirrorRenoir_GustaveEnd", "L_MaelleTutorial*1", ""}) CHECK(!is_duel(e));
        for (const std::vector<std::string>& h : {std::vector<std::string>{"Frey"}, {"Sciel"}, {"Monoco", "Lune"}}) CHECK(pick_heroes(pick_code(h)) == h && pick_code(h) <= 255);
        CHECK(pick_code({}) == 0 && pick_code({"X"}) == 0 && pick_code({"Frey", "Lune", "Maelle"}) == 0 && pick_heroes(0).empty() && pick_heroes(7).empty() && pick_heroes(0x10).empty() && pick_heroes(255).empty());
        CHECK(second_hero("Frey", four, {}) == "Lune" && second_hero("Maelle", four, {{1, "Sciel"}}) == "Sciel" && second_hero("Sciel", four, {}) == "Frey" && second_hero("Lune", four, {{0, "Maelle"}}) == "Maelle");
        CHECK(second_hero("Frey", four, {{1, "Maelle"}, {0, "Lune"}}) == "Lune" && second_hero("Verso", four, {}).empty());   // a choice that isn't theirs (any more)
        CHECK(second_hero("Frey", {{"Frey", 0}}, {}).empty() && second_hero("Frey", {{"Frey", 0}, {"Lune", 0}}, {}) == "Lune" && second_hero("Frey", {{"Frey", 0}, {"Lune", 1}}, {}) == "Lune");
        CHECK(next_hero(1, "Lune", four) == "Sciel" && next_hero(1, "Sciel", four) == "Lune" && next_hero(0, "Lune", four) == "Frey" && next_hero(2, "", four).empty() && next_hero(1, "Lune", {{"Lune", 1}}) == "Lune");
        CHECK(valid_heroes({"Lune", "Frey"}, four) && valid_heroes({"Lune"}, four) && !valid_heroes({}, four) && !valid_heroes({"Lune", "Lune"}, four) && !valid_heroes({"Verso"}, four) && !valid_heroes({"Frey", "Lune", "Maelle"}, four));
    }
    CHECK(normal(r, "RE_OrphelinAlpha") == V{"SC_Hexga"});
    std::vector<std::string> mimes;
    for (const char* e : {"SM_Mime*1", "GO_Mime*1", "AS_Mime*1", "EN_Mime*1", "YF_Mime*1"}) { const V x = extra_for(r, e, true); CHECK(x.size() == 1 && std::find(mimes.begin(), mimes.end(), x[0]) == mimes.end()); mimes.push_back(x[0]); }
    CHECK((normal(sent, "SC_LampMaster") == V{"SC_Hexga", "SC_CultistHeavy", "SC_CultistFlying"}));
    const Rules own = from_host(text(parse("extra SM_Portier*1 = none\nextra SC_LampMaster = SC_Hexga, SC_Rocher\nextra SM_Eveque*1 = none", defaults(), &bad)));
    CHECK((normal(own, "SM_Portier*1").empty() && normal(own, "SC_LampMaster") == V{"SC_Hexga", "SC_Rocher"} && normal(own, "SM_Eveque*1").empty() && normal(own, "SM_Abbest*2") == V{"SM_Volester", "SM_Lancelier"}));
    CHECK((*find(own, "normal", "X", true) == Change{5, 10, 5}) && (*find(own, "boss", "X", true) == Change{15, 10, 10}) && (*find(own, "boss", "X") == Change{25, 15, 15}) && !find(own, "", "X", true) && (*find(own, "normal", "X") == Change{15, 10, 10}));
    CHECK(r.skills && sent.skills && !from_host("boss 1 1 1").skills && !from_host(text(parse("skills off", defaults()))).skills);
    {   // plates and armor
        using namespace e33::armor;
        const Numbers n;
        auto near = [](double a, double b) { return std::abs(a - b) < 1e-9; };
        CHECK(r.armor_on && sent.armor_on && sent.plates == r.plates && sent.armor_numbers == r.armor_numbers && !from_host("boss 1 1 1").armor_on && !from_host(text(parse("armor off", defaults()))).armor_on);
        bad.clear();
        const Rules o = from_host(text(parse("plates SM_Boss_Eveque = 5\nplates boss 2\nplate = 8, 25, 4\npicto_armor = 30, 20, 9, 50\npicto HealingMark heavy\npicto Dodger = 40\npicto Dodger some\nplates X 11\nplates X\nplate 1 2\nplate a b c", defaults(), &bad)));
        CHECK(bad.size() == 5 && plates_for(o.plates, "SM_Boss_Eveque", true) == 5 && plates_for(o.plates, "MM_Gargant", true) == 2 && plates_for(o.plates, "SM_Lancelier", false) == 0 && o.by_name == defaults().by_name);
        CHECK((o.armor_numbers == Numbers{8, 25, 4, 30, 20, 9, 50}) && plates_for(r.plates, "SM_Boss_Eveque", true) == 3 && plates_for(r.plates, "GO_Bourgeon", true) == 3);
        CHECK(plates_for(r.plates, "SM_Portier", false) == 2 && plates_for(sent.plates, "SM_Portier", false) == 2 && plates_for(r.plates, "SM_First_Portier", false) == 0 && plates_for(r.plates, "SM_Lancelier_Alpha", true) == 3 && plates_for(r.plates, "SM_Abbest_Alpha", true) == 3);
        for (const auto& [e, n2] : std::map<std::string, int>{{"GO_Curator_JumpTutorial", 2}, {"GO_Curator_JumpTutorial_NoTuto", 2}, {"GO_Goblu", 3}, {"AS_PotatoBag_Boss", 3}, {"EN_Francois", 3}, {"SC_LampMaster", 4}}) CHECK(plates_for(sent.plates, e, true) == n2);
        for (const auto& [e, n2] : std::map<std::string, int>{{"GO_Bruler", 1}, {"GO_Cruler", 2}, {"AS_PotatoBag_Tank", 2}, {"SC_CultistDualSword", 1}, {"SC_CultistHeavy", 3}, {"SC_CultistMage", 2}, {"YF_Chevaliere_B", 1}, {"YF_Chevaliere_C", 3}, {"YF_Jar", 2}, {"YF_Jar_AlternativeB", 2}, {"YF_Glaise", 3},
                                                              {"GV_Sciel_Arena", 1}, {"QUEST_BertrandBigHands", 1}, {"QUEST_DominiqueGiantFeet", 1}, {"QUEST_MatthieuTheColossus", 1}, {"QUEST_JulienTinyHead", 1}, {"GO_Luster_Alpha", 3}, {"GO_Goblu_ALPHA", 3}, {"SC_Hexga_Alpha", 3}, {"YF_GaultB_Alpha", 3}, {"GO_Bruler_ALPHA", 4}, {"FB_Troubadour_Alpha", 3}, {"MM_Pelerin_ALPHA", 3}, {"FB_Benisseur_Alpha", 3}, {"RE_OrphelinNail_Alpha", 1}, {"SC_Hexga", 2}, {"YF_Glaise_Boss", 4},
                                                              {"Merchant_GoblusLair", 1}, {"Merchant_GestralVillage1", 1}, {"Merchant_GestralVillage2", 1}, {"Merchant_SeaCliff", 2}, {"Merchant_YellowForest", 2}}) CHECK(plates_for(sent.plates, e, false) == n2);
        for (const char* e : {"Merchant_GestralVillage3", "Merchant_GestralVillage3_Minions", "Merchant_Lumiere", "AS_PotatoBag_Mage_ALPHA", "YF_Chevaliere_A_Alpha", "GO_Luster_Alpha_CleasTower", "Petank_Blue", "GO_Luster", "GO_Demineur", "AS_PotatoBag_Ranger", "YF_Chevaliere_A", "YF_GaultA", "YF_Potier_AlternativeC", "GO_Cruler_JumpTutorial"}) CHECK(plates_for(r.plates, e, true) == 0);
        for (const char* e : {"L_MaelleTutorial", "L_MaelleTutorial_NoTutorial", "L_MaelleTutorial_Civilian", "L_MaelleTutorial_NoTutorial_Civilian", "GV_GestralScielTuto", "SC_MirrorRenoir_GustaveEnd"}) CHECK(plates_for(r.plates, e, true) == 0);
        CHECK(plates_for(r.plates, "SM_Boss_Eveque_ShieldTutorial", true) == 3 && plates_for(r.plates, "SM_Boss_EvequeLuneScript", true) == 3 && plates_for(r.plates, "SM_Portier_AlternativC", false) == 2);   // the same enemies under the story's names
        CHECK(plates_for(o.plates, "SM_Boss_Eveque_ShieldTutorial", true) == 5 && plates_for(r.plates, "SM_Lancelier_AlternatifA", false) == 0 && plates_for(r.plates, "SM_First_Portier_NoTuto", false) == 2 && plates_for(r.plates, "SM_Boss_Eveque_Ice_ALPHA", true) == 3);
        CHECK(plates_for(r.plates, "SM_Lancelier", false) == 0 && plates_for(r.plates, "SM_Abbest", false) == 0 && plates_for(r.plates, "SM_Volester", false) == 0 && plates_for(r.plates, "SM_Mime", false) == 0 && attack_limit(n, 2, 696) == 127);
        CHECK(near(plates_let_through(n, 0), 1) && near(plates_let_through(n, 3), 0.715) && near(plates_let_through(n, 10), 0.05) && near(plates_let_through(n, 99), 0.05));
        CHECK(attack_limit(n, 0, 6357) == -1 && attack_limit(n, 1, 1000) == 200 && attack_limit(n, 10, 1000) == 50 && attack_limit(n, 3, 6357) == 1059);
        const Pictos none;
        CHECK(picto_armor(n, none, "CleansingTint", 1, 6) == 15 && picto_armor(n, none, "cleansingtint", 7, 0) == 142 && picto_armor(n, none, "RewardingMark", 3, 9) == 20 && picto_armor(n, none, "Dodger", 5, 0) == 22);
        CHECK(picto_armor(n, none, "HealingMark", 1, 12) == 12 && picto_armor(n, none, "ManOfParry", 7, 30) == 0 && picto_armor(n, none, "SomethingLater", 99, 0) == picto_armor(n, none, "Dodger", 33, 0));
        CHECK(o.pictos.size() == 2 && picto_armor(n, o.pictos, "HealingMark", 1, 12) == 15 && picto_armor(n, o.pictos, "dodger", 9, 0) == 40 && std::size(kPictos) == 51);
        CHECK(picto_named("SOS Shell") == "SosShell" && picto_named("Aegis Revival").empty());
        CHECK(near(armor_lets_through(n, 10, 40), 0.5) && armor_lets_through(n, 0, 40) == 1 && armor_lets_through(n, 10, 400) > 0.9 && armor_lets_through(n, 16, 0) == 1);
        CHECK(near(without_defense(110, 7) * 110 / 124, 1) && without_defense(0, 7) == 1 && without_defense(110, 0) == 1);
        CHECK(sent.breakers == r.breakers && sent.piercing == r.piercing && r.piercing.count("Percee") && text(r).size() < 3000 && from_host("boss 1 1 1").breakers.empty());
        CHECK(r.breakers.size() == 1 && (breaks(r.breakers, "UnleashCharge") == Breaks{0, 1}) && breaks(r.breakers, "Immolation") == Breaks{} && breaks(r.breakers, "counter:Maelle") == Breaks{});
        const Rules z = from_host(text(parse("breakers off\nbreak_plates = 2", defaults(), &bad)));
        CHECK(bad.size() == 5 && r.breaker_list && r.break_plates == 1 && sent.breaker_list && sent.break_plates == 1 && !z.breaker_list && z.break_plates == 2);
        const Rules v = from_host(text(parse("plates SM_Boss_Eveque = 0\r\nhero_armor off\r\nbroken = 0, 25\r\n", defaults(), &bad)));   // the three switches
        CHECK(bad.size() == 5 && v.armor_on && plates_for(v.plates, "SM_Boss_Eveque", true) == 0 && !v.hero_armor && v.armor_numbers.broken_bonus == 0 && sent.hero_armor && r.hero_armor);
        CHECK(!from_host(text(parse("# armor on\r\narmor off\r\n", defaults(), &bad))).armor_on && bad.size() == 5);
        const Numbers w = from_host(text(parse("broken = 50, 0", defaults(), &bad))).armor_numbers;
        CHECK(bad.size() == 5 && w.broken_bonus == 50 && broken_attack_limit(w, 3, 1000) == -1 && broken_attack_limit(n, 3, 1000) == 250 && broken_attack_limit(n, 0, 1000) == -1);
        const Rules q = from_host(text(parse("breaker immolation = 0, 1\nbreaker Spark = 1, 1\nbreaker UnleashCharge = 0, 0\npierce Percee off\npierce Spark on", defaults(), &bad)));
        CHECK(bad.size() == 5 && breaks(q.breakers, "Immolation").more == 1 && breaks(q.breakers, "UnleashCharge") == Breaks{} && breaks(q.breakers, "Spark").plates == 1 && q.piercing == std::set<std::string>{"Spark"});
    }
    {   // Sciel in Twilight: half of the plates, and bleed
        using namespace e33::bleed;
        const Numbers n;
        auto near = [](double a, double b) { return std::abs(a - b) < 1e-9; };
        const e33::armor::Numbers a;
        CHECK(near(e33::armor::plates_let_through(a, 1.5), 0.8575) && near(e33::armor::plates_let_through(a, 0.5), 0.9525) && e33::armor::attack_limit(a, 1.0, 1000) == 200 && e33::armor::attack_limit(a, 0.5, 1200) == 250);
        CHECK(r.bleed_on && sent.bleed_on && sent.bleed_numbers == n && sent.armor_numbers.twilight_plates == 50 && !from_host("boss 1 1 1").bleed_on && !from_host(text(parse("bleed off", defaults()))).bleed_on && text(r).size() < 3000);
        bad.clear();
        const Rules o = from_host(text(parse("bleed = 12.5, 4, 20\nharvest 6 40 3 0 50\nend_slice 150\nbleeds SealedFate 50\nbleeds DarkCleansing = 25\ntwilight_plates 100\nbleed 1 2\nharvest 1\nbleeds X 101\ntwilight_plates 200", defaults(), &bad)));
        CHECK(bad.size() == 4 && (o.bleed_numbers == Numbers{12.5, 4, 20, 6, 40, 3, 0, 50, 150}) && o.armor_numbers.twilight_plates == 100);
        CHECK(weight(o.bleeds, "sealedfate") == 50 && weight(o.bleeds, "DarkCleansing") == 25 && weight({}, "SealedFate") == 100 && weight({}, "Grimprediction") == 100 && weight({}, "DarkWave") == 50 && weight({}, "SpeedUp") == 0);
        CHECK(weight({{"harvest", 100}}, "Harvest") == 0 && weight({}, "EndSlice") == 0 && drinks("Harvest") && !drinks("PlentifulHarvest") && rips("EndSlice"));
        CHECK(stacks_for(2, 100) == 2 && stacks_for(5, 100) == 5 && stacks_for(3, 50) == 2 && stacks_for(4, 50) == 2 && stacks_for(4, 0) == 0);
        CHECK((wound(n, 300, 3, 100) == Group{1000, 3, 3}) && wound(n, 0, 3, 100) == Group{} && wound(n, 300, 3, 0) == Group{});
        // Two skills: every stack keeps its own damage and its own turns.
        State s = add({}, wound(n, 300, 2, 100), n);
        CHECK(s.stacks() == 2 && near(s.left(), 60) && pay(s) == 20 && near(s.left(), 40));
        s = add(s, wound(n, 100, 4, 100), n);
        CHECK(s.stacks() == 6 && s.groups.size() == 2 && pay(s) == 33 && pay(s) == 33 && s.stacks() == 4 && pay(s) == 13 && s.stacks() == 0 && pay(s) == 0);
        s = {};
        for (int i = 0; i < 3; ++i) s = add(s, wound(n, 100 + 100 * (i % 2), 5, 100), n);   // 15 stacks: three of the weakest go
        CHECK(s.stacks() == 12 && s.groups.size() == 3 && s.groups[0].stacks == 2 && s.groups[1].stacks == 5);
        for (const Group& g : s.groups) CHECK(unpacked(packed(g)) == g);
        CHECK(unpacked(-5) == Group{} && unpacked(300) == Group{});
        CHECK(near(heal_share(n, 2), 0.1) && near(heal_share(n, 12), 0.3) && raises(n, 3, 2) == 0 && raises(n, 4, 2) == 1 && raises(n, 4, 0) == 0 && raises(n, 8, 3) == 3 && raises(o.bleed_numbers, 12, 3) == 1 && burst(n, 60.4) == 121);
        CHECK(e33::skill_text::in_first_paragraph("Deals X. 1 hit.\r\nMore.", "T.") == "Deals X. 1 hit. T.\r\nMore." && e33::skill_text::in_first_paragraph("Deals X.", "T.") == "Deals X. T.");
    }
    {   // frost and freezing
        using namespace e33::frost;
        const Numbers n;
        auto near = [](double a, double b) { return std::abs(a - b) < 1e-9; };
        CHECK(r.frost_on && sent.frost_on && sent.frost_numbers == n && !from_host("boss 1 1 1").frost_on && !from_host(text(parse("frost off", defaults()))).frost_on && text(r).size() < 3000);
        bad.clear();
        const Rules o = from_host(text(parse("frost = 4, 2, 5\nfreeze 40 2 50 0\nafter_freeze 2 10 30\nthaw next off\nfreeze 1 2 3\nthaw maybe on\nfrost 1 2 300", defaults(), &bad)));
        CHECK(bad.size() == 3 && o.frost_on && (o.frost_numbers == Numbers{4, 2, 5, 40, 2, 50, 0, 2, 10, 30, true, true, false}));
        CHECK(from_host(text(parse("thaw off on", defaults()))).frost_numbers.by_ally == false);
        CHECK(usual_speed(0) == 200 && usual_speed(3) == 221 && near(usual_speed(4), 231) && usual_speed(99) == 2165 && usual_speed(999) == 8503);
        const double step = step_of(n, 3, 177);   // Spring Meadows: the faster, the more frost
        CHECK(near(step, 11.05) && needed(n, 177, step) == 9 && needed(n, 287, step) == 13 && needed(n, 380, step) == 18 && needed(n, 221, step) == 10 && near(step_of(n, 0, 100), 5) && needed(n, 100, 5) == 10);
        CHECK(needed(n, 70, 3.5) == 10 && needed(n, 70, 5) == 7 && needed(n, 150, 5) == 15);   // Dan's example
        CHECK(gained(n, 10, 696) == 2 && gained(n, 60, 696) == 3 && gained(n, 165, 978) == 4 && gained(n, 171, 1125) == 3 && gained(n, 141, 232) == 9 && gained(n, 212, 232) == 13 && gained(n, 600, 696) == 12 && gained(n, 0, 696) == 0);
        State s;
        for (int i = 0; i < 8; ++i) { ++s.frost; CHECK(!freezes(n, s, 177, step)); }
        CHECK(!freezes(n, State{}, 177, step));
        ++s.frost;
        CHECK(freezes(n, s, 177, step));
        freeze(n, s);
        CHECK(s.frozen == 1 && !freezes(n, s, 177, step) && near(hit_times(n, s, Physical, false), 0.25) && hit_times(n, s, Earth, false) == 1 && hit_times(n, s, Fire, false) == 1 && near(hit_times(n, s, Fire, true), 1.5));
        CHECK(!turn_ends(n, s) && s.frozen == 1);   // frozen in the middle of its own turn: that one doesn't count
        turn_begins(s);
        CHECK(turn_ends(n, s) && s.frost == 0 && s.frozen == 0 && s.after == 3 && near(speed(n, s, 200, step), 150) && !freezes(n, s, 177, step));
        CHECK(near(hit_times(n, s, Physical, false), 1.25) && near(hit_times(n, s, Earth, false), 1.25) && hit_times(n, s, Ice, false) == 1);
        for (int i = 0; i < 3; ++i) { CHECK(s.after == 3 - i); turn_begins(s); CHECK(!turn_ends(n, s)); }
        CHECK(!s.any() && !turn_ends(n, s) && speed(n, s, 200, step) == 200 && hit_times(n, s, Physical, false) == 1);
        s.frost = 9; freeze(n, s); thaw(s);
        CHECK(!s.any() && !s.begun);
        Numbers next; next.only_next = true;
        CHECK(ally_thaws(n, 0, 3) && !ally_thaws(n, 1, 1) && ally_thaws(next, 0, 1) && !ally_thaws(next, 0, 2));
    }
    {   // shock (sync/shock.cpp): a share of each hit jumps to the neighbors, and with enough of it Overloaded
        using namespace e33::shock;
        const Numbers n;
        auto near = [](double a, double b) { return a - b < 1e-6 && b - a < 1e-6; };
        bad.clear();
        const Rules o = from_host(text(parse("shock = 2, 4, 40, 2, 5, 10\noverload 4 10 20 2 50 3\nshock 1 2\nshock maybe", defaults(), &bad)));
        CHECK(defaults().shock_on && defaults().shock_numbers == n && bad.size() == 2 && o.shock_on && (o.shock_numbers == Numbers{2, 4, 40, 2, 5, 4, 10, 20, 2, 50, 10, 3}));
        const Numbers old = parse("shock 1 3 50 1 3\noverload 3 13 30 3 25", defaults()).shock_numbers;   // lines without the last number: no least share, nothing on top
        CHECK(old.first == 0 && old.base == 0 && needed(old, false, 80, false) == 27 && near(mirrored(old, {1}, 27), 0.5 / 27));
        CHECK(!from_host(text(parse("shock off", defaults()))).shock_on && text(defaults()).size() < 3000);
        CHECK(needed(n, false, 30, true) == 8 && needed(n, false, 40, false) == 9 && needed(n, false, 60, true) == 11 && needed(n, false, 80, false) == 13 && needed(n, false, 90, true) == 14);   // Evêque, Portier, Lampmaster, Cruler, Simon
        CHECK(needed(n, true, 0, false) == 13 && needed(n, false, 150, false) == 13 && needed(n, false, 1000, true) == 15 && needed(n, false, 0, false) == 13 && needed(n, false, 1, false) == 5);
        CHECK(gained(n, 10, 696) == 1 && gained(n, 21, 700) == 2 && gained(n, 141, 232) == 21 && gained(n, 0, 696) == 0 && gained(n, 5, 0) == 0);
        State s;
        add(n, s, 6, false);
        CHECK(s.stacks == 6 && s.turns == 1 && near(mirrored(n, s, 12), 0.425) && near(mirrored(n, s, 6), 0.6) && near(mirrored(n, s, 3), 0.6) && mirrored(n, {}, 6) == 0 && !overloads(s, 7) && overloads(s, 6));
        turn_ends(s);
        CHECK(s.stacks == 6);   // not its turn
        turn_begins(s); turn_ends(s);
        CHECK(!s.any() && !s.begun);
        turn_begins(s); s.begun = true;   // shocked in its own turn, by a counterattack: that turn doesn't count
        add(n, s, 2, false); turn_ends(s);
        CHECK(s.stacks == 2 && s.turns == 1);
        make_conductive(n, s);
        for (int i = 0; i < 3; ++i) { CHECK(s.stacks == 2 && s.conductive); turn_begins(s); turn_ends(s); }
        CHECK(!s.any() && !s.conductive);
        add(n, s, 20, true); overload(n, s);
        CHECK(s.stacks == 0 && s.over == 3 && near(hit_times(n, s, 2), 1.25) && hit_times(n, s, Physical) == 1 && !overloads(s, 13));
        add(n, s, 5, true);
        CHECK(s.stacks == 0);
        for (int i = 0; i < 3; ++i) { CHECK(s.over == 3 - i); turn_begins(s); turn_ends(s); }
        CHECK(!s.any() && hit_times(n, s, 2) == 1);
        CHECK(hits_all(10, "X") && hits_all(3, "PerfectBreak") && !hits_all(1, "Electrify") && !hits_all(10, "ThunderFall") && !hits_all(10, "Thunderfall") && !hits_all(3, "ShadowBringer"));
        const std::vector<Stand> row{{0, 500, 0}, {1, 500, 300}, {2, 520, -300}, {3, 500, 600}};   // in a row: 2 0 1 3
        using I = std::vector<int>;
        CHECK((neighbors(row, 0, 100, 0) == I{2, 1}) && (neighbors(row, 0, 100, 2) == I{0}) && (neighbors(row, 0, 100, 1) == I{0, 3}) && neighbors(row, 0, 0, 9).empty() && neighbors({}, 0, 0, 0).empty());
        auto fallen = row; fallen[0].alive = false;
        CHECK((neighbors(fallen, 0, 100, 2) == I{1}));   // over a fallen one
        using e33::hero_skills::second_stain;
        CHECK(second_stain({2, 4}, {2}) == 4 && second_stain({2, 7}, {2}) == 7 && second_stain({7}, {7}) == 0 && second_stain({7, 7}, {7}) == 7 && second_stain({2, 5}, {2}) == 0 && second_stain({2, 7, 4}, {2}) == 4);
    }
    {   // Wards (sync/ward.cpp): no frost and no shock until elemental hits have broken them
        using namespace e33::ward;
        const Numbers n;
        bad.clear();
        const Rules o = from_host(text(parse("ward = 50, 2\nwards GO_Goblu = 4\nward 1\nwards maybe\nwards GO_Goblu 11", defaults(), &bad)));
        CHECK(defaults().wards_on && o.wards_on && bad.size() == 3 && (o.ward_numbers == Numbers{50, 2}) && o.wards.at("GO_Goblu") == 4 && o.wards.at("SC_LampMaster") == 3);
        CHECK(!from_host(text(parse("wards off", defaults()))).wards_on && !from_host("boss 1 1 1").wards_on);
        auto count = [](const char* who) { return e33::armor::plates_for(default_wards(), who, true); };
        CHECK(count("SM_Boss_Eveque") == 1 && count("SM_Boss_Eveque_ShieldTutorial") == 1 && count("GO_Goblu") == 2 && count("AS_PotatoBag_Boss") == 2 && count("EN_Francois") == 1 && count("SM_Portier") == 0);
        CHECK(count("GO_Luster_Alpha") == 2 && count("GO_Goblu_ALPHA") == 2 && count("GO_Bruler_ALPHA") == 1 && count("SM_Lancelier_Alpha") == 1 && count("SC_Hexga") == 2 && count("GO_Curator_JumpTutorial") == 1);
        CHECK(count("Merchant_GoblusLair") == 1 && count("Merchant_YellowForest") == 1 && count("Merchant_GestralVillage3_Minions") == 0 && count("YF_Chevaliere_A_Alpha") == 0 && text(defaults()).size() < 3000 && count("SM_Lancelier") == 0);
        for (const char* who : {"QUEST_BertrandBigHands", "QUEST_DominiqueGiantFeet", "QUEST_MatthieuTheColossus", "QUEST_JulienTinyHead", "GV_Sciel_Arena"}) CHECK(count(who) == 0);   // the arena: one plate, no Ward
        using e33::armor::shown_name;
        CHECK(shown_name("SM_Boss_Eveque_ShieldTutorial") == "Eveque" && shown_name("SM_Portier_AlternativA") == "Portier" && shown_name("AS_PotatoBag_Boss") == "PotatoBag Boss" && shown_name("Esquie") == "Esquie");
        for (const char* who : {"GO_Luster", "AS_PotatoBag_Mage", "AS_PotatoBag_Ranger", "SC_Rocher", "SC_CultistHeavy", "YF_Glaise", "YF_Gault_AlternativB", "YF_Potier_AlternativeC"}) CHECK(count(who) == 1);
        for (const char* who : {"GO_Demineur", "GO_Bruler", "GO_Cruler", "AS_PotatoBag_Tank", "SM_Volester", "SM_Abbest", "GO_Mime"}) CHECK(count(who) == 0);
        CHECK(strength(n, 3) == 81 && strength(n, 8) == 273 && strength(n, 12) == 507 && strength(n, 16) == 845 && strength(n, 0) == 0 && strength(n, 19) > 1140 && strength(n, 19) < 1215);
        State s{3, 3, 0};
        CHECK(wear(s, 100, 60) == 0 && s.left == 3 && s.worn == 60 && look(s, 100) == 2);
        CHECK(wear(s, 100, 60) == 1 && s.left == 2 && s.worn == 20 && look(s, 100) == 1);   // the rest goes on to the next one
        CHECK(wear(s, 100, 0) == 0 && wear(s, 0, 50) == 0 && wear(s, 100, 500) == 2 && s.left == 0 && s.worn == 0 && wear(s, 100, 500) == 0 && look(s, 100) == 0);
        CHECK(give_back(n, s) && s.left == 1 && s.worn == 0);
        s = {1, 1, 40};
        CHECK(!give_back(n, s) && s.left == 1 && s.worn == 40 && !give_back(Numbers{35, 0}, s = {2, 0, 0}) && look({1, 1, 90}, 100) == 3);
        CHECK(!wears(0) && !wears(1) && wears(2) && wears(7));
    }
    {   // what an enemy of Spring Meadows gains when its attack lands (sync/landed.cpp)
        using namespace e33::landed;
        const Numbers n;
        std::vector<std::string> bad;
        const Rules o = from_host(text(parse("landed = 4, 2, 1, 75, 10\nlanded 1 2\nlanded maybe", defaults(), &bad)));
        CHECK(defaults().landed_on && defaults().landed_numbers == n && bad.size() == 2 && o.landed_on && (o.landed_numbers == Numbers{4, 2, 1, 75, 10}));
        CHECK(!from_host(text(parse("landed off", defaults()))).landed_on && !from_host("boss 1 1 1").landed_on && text(defaults()).size() < 3000);
        const std::string p = "BP_EnemyBattle_Portier_C", l = "BP_EnemyBattle_Lancelier_C", a = "BP_EnemyBattle_SpringMeadowElementalGrunt_C", q = "BP_EnemyBattle_BossEveque_SM_Boss_C";
        // The names as in the fight logs of 2026-12-30.
        using E = std::vector<Effect>;
        CHECK(effects(p, "SM_Portier", {"PerformStandardHit", "ExecuteUbergraph_BP_EnemyBattle_Portier", "Effect_AOE"}) == E{Effect::Shell} && effects(p, "SM_Portier", {"Effect_SingleJump"}) == E{Effect::AllyShields});
        CHECK(effects(p, "SM_Portier", {"SEQ_Portier_Skill_MeleeCombo_DirectorBP_C"}) == E{Effect::AllyShields} && effects("BP_EnemyBattle_Portier_ALPHA_C", "X", {"SEQ_Portier_Skill_Alpha_DelayedAoe"}) == E{Effect::Shell});
        CHECK(effects("BP_EnemyBattle_FirstPortier_C", "SM_First_Portier", {"Effect_AOE"}).empty() && effects("BP_EnemyBattle_FirstPortier_C", "SM_First_Portier_NoTuto", {"Effect_AOE"}) == E{Effect::Shell});
        CHECK(effects(l, "SM_Lancelier", {"Effect_SlowHit"}) == E{Effect::TakeAP} && effects(l, "SM_Lancelier", {"Effect_FastHit"}).empty() && effects("BP_EnemyBattle_Lancelier_Unique_V2_C", "", {"SlowHitNoCounter"}) == E{Effect::TakeAP});
        CHECK(effects("BP_EnemyBattle_Volester_C", "SM_Volester", {}) == E{Effect::Leech} && effects("X", "ML_Volester_Gold", {}) == E{Effect::Leech} && effects("BP_EnemyBattle_Luster_C", "FW_Luster", {"Effect_AOE"}).empty());
        CHECK(effects(a, "", {"Effect_Close"}) == E{Effect::HealAlly} && effects(a, "SM_Abbest", {"Effect_RangeHit"}) == E{Effect::WardAlly} && effects("BP_EnemyBattle_SM_Abbest_Alpha_C", "", {"Effect_Close"}) == E{Effect::HealAlly});
        CHECK(effects(q, "SM_Boss_Eveque", {"Effect_SkillAOE_Everyone"}) == E{Effect::WardSelf} && effects(q, "SM_Boss_Eveque", {"Effect_Spear"}).empty());
        CHECK(shell_turns(n, 0, 4) == 0 && shell_turns(n, 1, 1) == 1 && shell_turns(n, 1, 4) == 1 && shell_turns(n, 2, 4) == 2 && shell_turns(n, 3, 4) == 2 && shell_turns(n, 4, 4) == 3);
        CHECK(shell_turns(n, 2, 2) == 3 && shell_turns(n, 2, 3) == 2 && shell_turns(n, 3, 3) == 3 && shell_turns(Numbers{0}, 4, 4) == 0);
        const Attack one{{0, {1, 1, 80}}}, parried{{0, {3, 2, 50}}}, group{{0, {1, 1, 10}}, {1, {1, 0, 0}}};
        CHECK(whole(one) && !whole(parried) && !whole({}) && heroes_hit(group) == 1 && !whole(group) && health_taken(parried) == 50);
    }
    using e33::skills::Skill; using e33::skills::goblu_skill;
    CHECK(goblu_skill({"ReceiveDamage", "PerformStandardHit", "ExecuteUbergraph_BP_jRPG_Enemy_Battle_Goblu", "JumpAttackActionEvent"}) == Skill::Jumps);
    CHECK(goblu_skill({"ExecuteUbergraph_SEQ_Goblu_2hitCombo_DirectorBP", "BP_jRPG_Enemy_Battle_Goblu_Event_1"}) == Skill::Punches && goblu_skill({"SEQ_Goblu_4HitCombo_DirectorBP_C"}) == Skill::Punches);
    CHECK(goblu_skill({"SEQ_Goblu_3AoECombo_DirectorBP_C"}) == Skill::Jumps && goblu_skill({"SEQ_Goblu_BigHit_DirectorBP_C"}) == Skill::Slam);
    CHECK(goblu_skill({"HitEventBigHit", "SEQ_Goblu_BigHit_DirectorBP"}) == Skill::Slam && goblu_skill({"HitEventParryableDrain", "SEQ_Goblu_2hitCombox2_DirectorBP"}) == Skill::Punches);
    CHECK(goblu_skill({"PerformStandardHit", "ExecuteUbergraph_BP_jRPG_Enemy_Battle_Goblu", "HighJumpAttackEvent"}) == Skill::Slam && goblu_skill({"ExecuteUbergraph_BP_jRPG_Enemy_Battle_Goblu", "FlowerExplodes"}) == Skill::Unknown && goblu_skill({}) == Skill::Unknown);
    using e33::skills::petank_helper_effect;
    CHECK(extra_for(r, "Petank_Blue", true) == V{"SM_Volester"} && extra_for(r, "Petank_Yellow", true) == V{"GO_Demineur"});
    CHECK(petank_helper_effect("Petank_Blue", "BP_EnemyBattle_Volester_C", true) == "Slow" && petank_helper_effect("Petank_Yellow", "BP_EnemyBattle_Demineur_C", false) == "Powerless");
    CHECK(petank_helper_effect("Petank_Orange", "BP_EnemyBattle_Luster_C", false) == "Slow" && petank_helper_effect("Petank_Orange", "BP_EnemyBattle_Luster_C", true) == "Powerless");
    CHECK(petank_helper_effect("Petank_Blue", "BP_EnemyBattle_Petank_Blue_C", false).empty() && petank_helper_effect("WM_Petank_Alpha", "X", false).empty() && petank_helper_effect("SM_Portier*1", "X", false).empty());
    for (size_t i = 1; i < std::size(kExtra); ++i) CHECK(kExtra[i - 1].first < kExtra[i].first);
    const std::vector<Standing> boss{{0, 0, 300}};
    CHECK(!stands_well({100, 0, 50}, boss) && !stands_well({50000, 0, 50}, boss) && stands_well({0, 500, 50}, boss));
    const Standing beside = place_beside({100, 0, 50}, boss, 1000, 0);
    CHECK(beside.x == 0 && beside.y == 410 && stands_well(beside, boss));
    const Standing other = place_beside({100, 0, 50}, {{0, 0, 300}, {0, 400, 80}}, 1000, 0);
    CHECK(other.y == -410);
    CHECK(free_spot({0, 3}, 5) == 1 && free_spot({0, 3, 1, 2}, 5) == 4 && free_spot({0, 1, 2, 3, 4}, 5) == -1);
    CHECK(scaled(100, 25) == 125 && scaled(45, 10) == 50 && scaled(200, 0) == 200);
}

static void test_hosts()
{
    CHECK(allowed_host("api.github.com"));
    CHECK(allowed_host("github.com"));
    CHECK(allowed_host("objects.githubusercontent.com"));
    CHECK(allowed_host("release-assets.githubusercontent.com"));
    CHECK(!allowed_host("evil.com"));
    CHECK(!allowed_host("github.com.evil.com"));
    CHECK(!allowed_host("raw.githubusercontent.com"));
}

static void test_sums()
{
    const std::string h1(64, 'a'), h2 = "0123456789ABCDEF0123456789abcdef0123456789abcdef0123456789abcdef";
    const auto m = parse_sha256sums(h1 + "  e33coop-player.zip\r\n" + h2 + " *Installer.E33.Coop.exe\n\nnot a line\n" + std::string(63, 'b') + "  short.zip\n");
    CHECK(m.size() == 2);
    CHECK(m.count("e33coop-player.zip") && m.at("e33coop-player.zip") == h1);
    CHECK(m.count("Installer.E33.Coop.exe") && m.at("Installer.E33.Coop.exe") == to_lower(h2));
    CHECK(!m.count("short.zip"));
    CHECK(parse_sha256sums(std::string(64, 'g') + "  x.zip\n").empty());   // pas hexadécimal
}

static const char* kVdf = R"("libraryfolders"
{
	"0"
	{
		"path"		"C:\\Program Files (x86)\\Steam"
		"label"		""
		"apps"
		{
			"228980"		"0"
		}
	}
	"1"
	{
		"path"		"E:\\SteamLibrary"
		"apps"
		{
			"1903340"		"62000000000"
		}
	}
}
)";

static void test_vdf()
{
    const auto libs = vdf_library_paths(kVdf);
    CHECK(libs.size() == 2);
    CHECK(libs.size() == 2 && libs[0] == "C:\\Program Files (x86)\\Steam" && libs[1] == "E:\\SteamLibrary");
    const std::string acf = "\"AppState\"\n{\n\t\"appid\"\t\t\"1903340\"\n\t\"name\"\t\t\"Clair Obscur: Expedition 33\"\n\t\"installdir\"\t\t\"Expedition 33\"\n\t\"buildid\"\t\t\"23765773\"\n}\n";
    CHECK(vdf_value(acf, "installdir") == "Expedition 33");
    CHECK(vdf_value(acf, "buildid") == "23765773");
    CHECK(vdf_value(acf, "missing").empty());
}

static void test_find_game()
{
    // Jeu sur une autre bibliothèque (E:), Steam en minuscules avec des '/', comme dans le registre.
    std::map<std::string, std::string> files = {
        {"c:\\program files (x86)\\steam\\steamapps\\libraryfolders.vdf", kVdf},
        {"e:\\steamlibrary\\steamapps\\appmanifest_1903340.acf", "\"AppState\" { \"installdir\" \"Expedition 33\" }"},
    };
    std::set<std::string> exists = {"e:\\steamlibrary\\steamapps\\common\\expedition 33\\sandfall\\binaries\\win64\\sandfall-win64-shipping.exe"};
    auto read = [&](const std::string& p) { auto it = files.find(to_lower(p)); return it == files.end() ? std::string() : it->second; };
    auto ex = [&](const std::string& p) { return exists.count(to_lower(p)) > 0; };
    const std::string g = find_game_win64("c:/program files (x86)/steam", read, ex);
    CHECK(to_lower(g) == "e:\\steamlibrary\\steamapps\\common\\expedition 33\\sandfall\\binaries\\win64");
    // Manifeste absent : dossier par défaut trouvé quand même.
    files.erase("e:\\steamlibrary\\steamapps\\appmanifest_1903340.acf");
    CHECK(!find_game_win64("c:/program files (x86)/steam", read, ex).empty());
    // Jeu absent.
    exists.clear();
    CHECK(find_game_win64("c:/program files (x86)/steam", read, ex).empty());
    CHECK(find_game_win64("", read, ex).empty());
}

static void test_settings()
{
    const std::string def = default_settings_text();
    auto m = parse_settings(def);
    CHECK(m.size() == std::size(kSettings));
    CHECK(setting_or_default(m, "updates") == "auto");
    CHECK(setting_or_default({}, "duo_parry") == "1");
    m = parse_settings("\xEF\xBB\xBF# x\nlang = FR   # commentaire\nupdates=Off\naim_cam = non\nturn_timer_s = 45\nduo_parry = maybe\n[section]\nunknown = 1\n");
    CHECK(m["lang"] == "fr");
    CHECK(m["updates"] == "off");
    CHECK(m["aim_cam"] == "0");
    CHECK(m["turn_timer_s"] == "45");
    CHECK(!m.count("duo_parry"));   // invalide : défaut
    CHECK(!m.count("unknown"));
    std::string t = set_setting(def, "updates", "ask");
    CHECK(parse_settings(t)["updates"] == "ask");
    CHECK(t.find("# updates") != std::string::npos);   // commentaires gardés
    t = set_setting("# vide\n", "lang", "en");
    CHECK(parse_settings(t)["lang"] == "en");
    CHECK(next_setting_value("updates", "auto") == "ask");
    CHECK(next_setting_value("updates", "off") == "auto");
    CHECK(next_setting_value("turn_timer_s", "45") == "0");
    CHECK(next_setting_value("aim_cam", "1") == "0");
    CHECK(normalize_setting("turn_timer_s", "99999").empty());
}

static void test_hero_texts()
{
    using namespace e33::hero_texts;
    auto count = [](const std::string& t, std::string_view what) { int n = 0; for (size_t at = t.find(what); at != std::string::npos; at = t.find(what, at + 1)) ++n; return n; };
    for (const Text& t : kTexts)
        for (bool french : {false, true})
            for (int i = 0; i < 32; ++i) {
                const std::string now = of(t.asset, french, {(i & 1) != 0, (i & 2) != 0, 50, 25, 3, i & 4 ? 1 : 0, i & 8 ? 1 : 0, (i & 16) != 0, i & 1 ? "Twilight: X." : ""});
                if (french && t.fr.empty()) { CHECK(now.empty()); continue; }
                CHECK(!now.empty() && now.find_first_of("|?{}") == std::string::npos && now.find("\n\n") == std::string::npos && now.back() != '\n' && count(now, "\n") <= 5);
                CHECK(count(now, "<keyword id=") == count(now, "</>") && count(now, "<") == count(now, "<keyword id=") + count(now, "<img id=") + count(now, "</>"));
            }
    const std::string cold = of("DA_Skill_Lune_IceGust", false, {}), plain = of("DA_Skill_Lune_IceGust", false, {false});
    CHECK(cold.find("Frost") != std::string::npos && plain.find("Frost") == std::string::npos && plain.find("Taunts") != std::string::npos);
    const std::string shock = of("DA_Skill_Lune_Electrify", false, {true, true, 50, 25, 4}), none = of("DA_Skill_Lune_Electrify", false, {true, false});
    CHECK(shock.find("lasts 4 turns") != std::string::npos && none.find("Shock") == std::string::npos && none.find("trigger an additional hit.") != std::string::npos);
    const std::string over = of("DA_Skill_Gustave_UnleashCharge", false, {}), slow = of("DA_Skill_Gustave_UnleashCharge", false, {true, true, 50, 25, 3, 1, 0});
    CHECK(over.find("-1 plate, Shock lasts 3 turns") != std::string::npos && slow.find("plate") == std::string::npos && slow.find(": Shock lasts 3 turns") != std::string::npos);
    CHECK(of("DA_Skill_Sciel_BadOmen", false, {}).find("2 hits.\n") != std::string::npos && of("DA_Skill_Sciel_BadOmen", true, {}).empty());
    for (const Text& t : kTexts)   // nobody can use a Mark of their own
        if (const std::string en = of(t.asset, false, {}); en.find("Mark") != std::string::npos) CHECK(en.find("Marked") == std::string::npos && en.find("ally") != std::string::npos);
    for (const Text& t : kTexts)   // every skill of Lune's that spends Stains says that 1 AP comes back
        if (t.asset.find("_Lune_") != std::string_view::npos && of(t.asset, false, {}).find("Consumes</>") != std::string::npos) CHECK(of(t.asset, false, {}).find("(+1 ") != std::string::npos && of(t.asset, true, {}).find("(+1 ") != std::string::npos);
    CHECK(of("DA_Skill_Lune_TreeOfLife", false, {}).empty() && of("DA_Skill_Lune_Revitalization", false, {}).find("(+1 ") != std::string::npos && of("DA_Skill_Lune_EarthSpike", false, {true, true, 50, 25, 3, 0}).find("plate") == std::string::npos);
}

static void test_hero_skills()
{
    {   // a co-op effect goes into the game's own sentence, icon tag and all
        using e33::skill_text::with_effect;
        CHECK(with_effect("Deals Ice damage. 1 hit.\nConsumes <img id=\"a.b\"/> to deal more damage.", "Consumes", "and X", "L.") == "Deals Ice damage. 1 hit.\nConsumes <img id=\"a.b\"/> to deal more damage and X.");
        CHECK(with_effect("Consumes A. Next.\r\n", "Consumes", "and X", "L.") == "Consumes A and X. Next.\r\n");
        CHECK(with_effect("5 hits.\nCritical Hits</> give 1 <k id=\"a.b\">Charge</>", "Critical Hits", "and X", "L.") == "5 hits.\nCritical Hits</> give 1 <k id=\"a.b\">Charge</> and X" && with_effect("Consumes A\nNext", "Consumes", "and X", "L.") == "Consumes A and X\nNext");
        CHECK(with_effect("Applies 3 Burn\nConsumes <img id=\"a\"/><img id=\"a\"/>: Increased damage.", "Consumes", "and X", "L.") == "Applies 3 Burn\nConsumes <img id=\"a\"/><img id=\"a\"/>: Increased damage and X.");
        CHECK(with_effect("Can Break.\r\n", "", "", "L.") == "Can Break.\nL." && with_effect("Bricht.", "Consumes", "and X", "L.") == "Bricht.\nL.");
        std::string t = "Heals</> self by 20% if";
        CHECK(e33::skill_text::replace(t, " self by", " all allies by") && t == "Heals</> all allies by 20% if" && !e33::skill_text::replace(t, " self by", "x") && !e33::skill_text::replace(t, "", "x"));
        CHECK(e33::hero_skills::skill_name("Strikestorm_Gustave") == e33::hero_skills::kStrikeStorm);
    }
    using namespace e33::hero_skills;
    using V = std::vector<int>;
    // Seen in the logs of 2026-12-29.
    CHECK((spent({7, 3, 2}, {7, 2}) == V{3}) && (spent({2, 7, 2}, {2, 2}) == V{7}) && spent({2}, {2}).empty() && (spent({6, 6, 6, 6}, {}) == V{6, 6, 6, 6}));
    CHECK(stain_effect(kImmolation, {Ice}) && stain_effect(kImmolation, {Light}) && !stain_effect(kImmolation, {Earth}) && !stain_effect(kImmolation, {}));
    CHECK(stain_effect(kWildfire, {Ice, Ice}) && stain_effect(kWildfire, {Ice, Light}) && !stain_effect(kWildfire, {Ice}) && !stain_effect(kWildfire, {Ice, Earth}) && skill_name("WildFire") == kWildfire);
    CHECK(stain_effect(kRockslide, {Fire, Ice, Lightning}) && stain_effect(kRockslide, {Ice, Lightning, Light}) && stain_effect(kRockslide, {Light, Light, Light}) && !stain_effect(kRockslide, {Fire, Ice}) && !stain_effect(kRockslide, {Fire, Ice, Earth}) && !stain_effect(kRockslide, {}) && skill_name("Rockslide") == kRockslide);
    CHECK(stain_effect(kRebirth, {Lightning, Lightning, Lightning}) && stain_effect(kRebirth, {Lightning, Light, Light}) && !stain_effect(kRebirth, {Lightning, Lightning}) && !stain_effect(kRebirth, {Lightning, Lightning, Fire}));
    CHECK(stain_effect(kIceLance, {Earth}) && stain_effect(kIceLance, {Light}) && !stain_effect(kIceLance, {Dark, Dark}) && !stain_effect(kIceLance, {}));
    CHECK(!stain_effect("Other", {Light, Ice, Earth}));
    CHECK(pays_back(kImmolation, spent({7, 3, 0, 0}, {7, 0, 0})) && pays_back("Other", {Dark}) && !pays_back(kImmolation, {}) && !pays_back(kImmolation, {0}) && !pays_back("", {Fire}));
    CHECK(stain_effect(kThunderfall, {Fire}) && stain_effect(kThunderfall, {Light}) && !stain_effect(kThunderfall, {Lightning}) && !stain_effect(kThunderfall, {}) && stain_effect(kElectrify, {Fire}) && !stain_effect(kElectrify, {Ice}));
    CHECK(stain_effect(kEarthRising, {Lightning}) && stain_effect(kEarthRising, {Light}) && !stain_effect(kEarthRising, {Earth}) && !stain_effect(kEarthRising, {}));
    CHECK(stain_effect(kHealingLight, {Earth, Earth}) && stain_effect(kHealingLight, {Earth, Light}) && stain_effect(kHealingLight, {Light, Light}));
    CHECK(stain_effect(kThermalTransfer, {Earth, Light}) && !stain_effect(kThermalTransfer, {Earth}) && !stain_effect(kThermalTransfer, {Fire, Earth}));
    CHECK(mayhem_element({Fire, Fire, Fire, Fire}) == Fire && mayhem_element({Ice, Ice, Ice, Ice}) == Ice && mayhem_element({Earth, Earth, Earth, Earth}) == Earth && mayhem_element({Fire, Fire, Fire, Light}) == 0 && mayhem_element({Light, Light, Light, Light}) == Light && mayhem_element({Light, Light, Light, Earth}) == 0);
    CHECK(mayhem_element({Lightning, Lightning, Lightning, Lightning}) == Lightning && mayhem_hits(0) == 6 && mayhem_hits(0.5) == 9 && mayhem_hits(0.999999) == 12 && mayhem_hits(1) == 12);
    for (int n = 6; n <= 12; ++n) {
        int all = 0;
        for (int own = 1; own <= 6; ++own) all += mayhem_added(n, own) + (own <= kMayhemOwnHits);
        CHECK(all == n && std::abs(n * mayhem_share(n) - 6.0) < 1e-9);
    }
    CHECK(skill_name("ThunderFall") == kThunderfall && skill_name("Thunderfall") == kThunderfall && skill_name("EarthQuake") == kEarthRising && skill_name("Thunder") == "Thunder" && skill_name("").empty());
    CHECK(stain_effect(kMayhem, {Ice, Ice, Ice, Ice}) && !stain_effect(kMayhem, {Ice, Ice, Ice}) && !stain_effect(kMayhem, {Fire, Fire, Ice, Ice}) && !stain_effect(kMayhem, {}));
    CHECK(!stain_effect(kHealingLight, {Light}) && !stain_effect(kHealingLight, {Ice, Light}) && !stain_effect(kHealingLight, {}));
    {   // what the effects remember between turns, shared between the PCs
        struct F { std::string name; int64_t value = 0; };
        using L = std::vector<F>;
        auto text = [](const L& v) { std::string s; for (const auto& f : v) s += f.name + "=" + std::to_string(f.value) + " "; return s; };
        CHECK(is_shared("Coop.Parries") && !is_shared("CurrentPhase") && !is_shared("Coop") && !is_shared(""));
        CHECK(same_shared(L{{"A", 1}, {"Coop.Omen", 2}}, L{{"A", 5}, {"Coop.Omen", 2}}) && !same_shared(L{{"Coop.Omen", 2}}, L{}) && !same_shared(L{{"Coop.Omen", 2}}, L{{"Coop.Omen", 1}}) && same_shared(L{{"A", 1}}, L{}));
        L host{{"Own", 7}, {"Coop.Omen", 1}, {"Coop.Parries", 4}};
        merge_shared(host, L{{"Own", 7}, {"Coop.Parries", 3}}, L{{"Own", 7}, {"Coop.Parries", 3}});   // nothing happened here meanwhile: the host's
        CHECK(text(host) == "Own=7 Coop.Omen=1 Coop.Parries=4 ");
        merge_shared(host, L{{"Coop.Parries", 4}}, L{{"Coop.Parries", 5}, {"Coop.Exposed", 2}});   // one more here, and something new
        CHECK(text(host) == "Own=7 Coop.Exposed=2 Coop.Omen=1 Coop.Parries=5 ");
        merge_shared(host, L{{"Coop.Omen", 1}, {"Coop.Parries", 5}}, L{{"Coop.Omen", 1}});   // gone here meanwhile
        CHECK(text(host) == "Own=7 Coop.Exposed=2 Coop.Omen=1 ");
        for (auto k : {kFocusedForetell, kMarkingCard, kSearingBond, kSpectralSweep}) CHECK(omen_skill_id(k) > 0 && omen_skill_of(omen_skill_id(k)) == k);
        CHECK(omen_skill_id("BadOmen") == 0 && omen_skill_id("") == 0 && omen_skill_of(0).empty() && omen_skill_of(9).empty());
    }
    // Lune (0) and Sciel (3) are the second player's (1), Maelle (1) and Gustave (2) the host's (0).
    std::vector<Hero> t = {{0, 1, true, 900}, {1, 0, true, 100}, {2, 0, true, 160}, {3, 1, true, 900}};
    CHECK(taunt_target(t, 1) == 2);
    t[2].alive = false;
    CHECK(taunt_target(t, 1) == 1);
    t[1].alive = false;
    CHECK(taunt_target(t, 1) == -1);
    t[1].alive = t[2].alive = true; t[1].hp = 160;
    CHECK(taunt_target(t, 1) == 1 && taunt_target({}, 1) == -1);
    for (auto& h : t) h.owner = 0;   // nobody has joined: another hero than Lune (0)
    CHECK(taunt_target(t, 0, 0) == 3 && taunt_target(t, 0, 3) == 0 && taunt_target(t, 0) == -1);
    {   // a running taunt stays on its hero, also with less health than the other; down or gone: the other one
        std::vector<Hero> k = {{0, 1, true, 100}, {1, 0, true, 10}, {2, 1, true, 100}, {3, 0, true, 90}};
        CHECK(keep_target(k, 1, 1) == 1);
        CHECK(keep_target(k, 1, 0, 1) == 1);   // Gustave's Powerful: onto himself, however little health he has
        k[1].alive = false;
        CHECK(keep_target(k, 1, 1) == 3);
        CHECK(keep_target(k, 1, 0, 1) == -1);
        k[3].alive = false;
        CHECK(keep_target(k, 1, 1) == -1 && keep_target({}, 1, 1) == -1);
    }
    CHECK(random_ally(t, 2, 0) == 0 && random_ally(t, 2, 0.34) == 1 && random_ally(t, 2, 0.999) == 3 && random_ally(t, 2, 1.0) == 3);
    t[0].alive = t[1].alive = false;
    CHECK(random_ally(t, 2, 0) == 3 && random_ally(t, 2, 0.99) == 3);
    t[3].alive = false;
    CHECK(random_ally(t, 2, 0.5) == -1);
    // Maelle's parries: spent only in Virtuose, with enough of them, for two skills only on a Marked enemy.
    CHECK(spends_parries(kPercee, Virtuose, 10, true) && !spends_parries(kPercee, Virtuose, 9, true) && !spends_parries(kPercee, Virtuose, 10, false) && !spends_parries(kPercee, Defensive, 20, true));
    CHECK(spends_parries(kMomentumStrike, Virtuose, 15, true) && !spends_parries(kMomentumStrike, Virtuose, 15, false) && !spends_parries(kMomentumStrike, Virtuose, 14, true));
    CHECK(spends_parries(kFleuretFury, Virtuose, 5, false) && spends_parries(kPayback, Virtuose, kMaxParries, false) && !spends_parries(kPayback, Virtuose, 19, true) && !spends_parries(kSpark, Virtuose, 20, true));
    CHECK(parry_damage(kPercee) == 2 && parry_damage(kMomentumStrike) == 3 && parry_damage(kPayback) == kPaybackTimes && parry_damage(kFleuretFury) == 1);
    CHECK(skill_name("percee") == kPercee && skill_name("Firerise") == kSwiftStride && skill_name("GuardUP") == kGuardUp);
    CHECK(e33::skill_text::with_effect("Marked.\n<keyword id=\"Stance_Virtuose\">Virtuose Stance</>: Costs 2 AP", "Stance_Virtuose", "(X)", "L.") == "Marked.\n<keyword id=\"Stance_Virtuose\">Virtuose Stance</>: Costs 2 AP (X)");
    // Sciel: what a skill brings, and what an ally's hit then applies.
    CHECK(omen_after(kFocusedForetell, false, false) == Sun && omen_after("GrimPrediction", true, false) == Moon && omen_after("Grimprediction", false, false) == Moon && skill_name("Grimprediction") == kTwilightSlash);
    CHECK(omen_after("AllSet", true, false) == Sun && omen_after("Doom", false, true) == Moon && omen_after("Doom", false, false) == NoOmen && omen_after(kSpeedUp, false, false) == Sun && omen_after(kIntervention, false, false) == Moon);
    CHECK(omen_plants(kFocusedForetell, true, true, false, false, false) == 2 && omen_plants(kFocusedForetell, true, false, false, false, false) == 1 && omen_plants(kFocusedForetell, false, true, false, false, false) == 0);
    CHECK(omen_plants(kMarkingCard, false, true, true, false, false) == 5 && omen_plants(kMarkingCard, true, true, false, false, false) == 1 && omen_plants(kMarkingCard, true, false, true, false, false) == 1);
    CHECK(omen_plants(kSearingBond, true, true, false, true, false) == 2 && omen_plants(kSearingBond, true, true, false, false, true) == 1 && omen_plants(kSpectralSweep, true, false, false, false, true) == 3 && omen_plants("BadOmen", true, true, false, true, true) == 1);
    CHECK(twilight_share(2) == 0.5 && twilight_share(3) == 0.75 && twilight_share(4) == 1 && twilight_share(9) == 1 && twilight_share(0) == kTwilightDefault);
    CHECK(held_card(0, 0) == "Sun" && held_card(1, 0) == "Sun" && held_card(0, 2) == "Moon" && held_card(1, 1) == "Sun" && held_card(1, 2) == "Moon");
}

void test_pictos()
{
    using namespace e33::pictos;
    CHECK(same("BP_LU_rewardingMark_C", "BP_LU_RewardingMark_C") && !same("DeadEnergy", kDeadEnergy2) && !same("SosShel", kSosShell));
    for (const char* id : kAll) CHECK(effect_class(id).starts_with("BP_LU_") && effect_class(id).ends_with("_C"));
    CHECK(effect_class("Unknown").empty());
    std::vector<Ally> t = {{0, true, 50, 100}, {1, true, 90, 300}, {2, true, 10, 100}, {3, false, 0, 100}};
    CHECK(weakest_ally(t, 0, true) == 2 && weakest_ally(t, 2, true) == 1 && weakest_ally(t, 2, false) == 1);
    t[2].alive = false; t[1].hp = 300;
    CHECK(weakest_ally(t, 0, true) == -1 && weakest_ally(t, 0, false) == 1 && weakest_ally({}, 0, false) == -1);
    auto near = [](double a, double b) { return a - b < 1e-9 && b - a < 1e-9; };
    CHECK(near(teamwork_times(3, 3) * 1.1, 1.3) && near(teamwork_times(3, 2), 1.2) && near(teamwork_times(3, 0), 1) && near(teamwork_times(1, 1), 1) && near(teamwork_times(0, 0), 1));
    CHECK(harmful("BP_BattleBuff_Cursed_C") && harmful("BP_BattleBuff_Burn_C") && !harmful("BP_BattleBuff_BurnAggregator_C") && !harmful("BP_BattleBuff_Powerful_125_C") && !harmful("BP_BattleBuff_Defense15_C") && !harmful("BP_LU_Burn_C") && !harmful("BP_BattleBuff_C"));
}

void test_plates_card()
{
    const e33::armor::Numbers n;   // hits of the first test: a heavy one, a light one
    for (double defense : {0.0, 25.0, 300.0})   // the same physical hit does the same damage whatever the Defense: the game's share times ours is armor alone
        CHECK(std::abs(e33::armor::physical_hit(n, 40, 121, 121, defense) * 121 / (121 + 2 * defense) - e33::armor::armor_lets_through(n, 40, 121)) < 1e-9);
    CHECK(e33::armor::physical_hit(n, 0, 50, 100, 10) == 1.2);
    CHECK(e33::armor::physical_hit(n, 37, 121, 121, 25) < 0.64 && e33::armor::physical_hit(n, 37, 121, 121, 25) > 0.63);
    using e33::plates_card::new_playthrough;
    CHECK(!new_playthrough(0, 1) && !new_playthrough(5, 5) && !new_playthrough(5, 6) && new_playthrough(5, 1) && !new_playthrough(5, 0));
}

int main()
{
    test_plates_card();
    test_pictos();
    test_versions();
    test_balance();
    test_hero_texts();
    test_hero_skills();
    test_hosts();
    test_sums();
    test_vdf();
    test_find_game();
    test_settings();
    if (g_fail) { std::printf("%d failure(s)\n", g_fail); return 1; }
    std::printf("release: all tests passed\n");
    return 0;
}
