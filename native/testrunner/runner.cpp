#include "runner.hpp"
#include "hero_walk.hpp"
#include "measure.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <thread>
#include <memory>
#include <optional>
#include <set>
#include <sstream>
#include <vector>

#include "../common/cmdline.hpp"
#include "../common/jsonlog.hpp"
#include "../common/minijson.hpp"
#include "../hooks/game.hpp"
#include "../sync/fight_stats.hpp"
#include "../sync/builds.hpp"
#include "../hooks/hookbus.hpp"
#include "../hooks/log.hpp"
#include "../hooks/reflect.hpp"
#include "../hooks/ue.hpp"
#include "../remote/remote.hpp"
#include "../sync/coop.hpp"
#include "../sync/coopsave.hpp"
#include "../sync/explore.hpp"
#include "../sync/four.hpp"
#include "../sync/frost.hpp"
#include "../sync/shock.hpp"
#include "../sync/hero_skills.hpp"
#include "../sync/mount.hpp"
#include "../ui/options.hpp"
#include "../ui/owners_ui.hpp"
#include "../ui/frozen_look.hpp"
#include "../ui/plates_ui.hpp"
#include "../ui/hero_menu.hpp"
#include "../ui/menu_lock.hpp"
#include "../ui/armor_menu.hpp"
#include "../ui/skill_texts.hpp"
#include "../ui/ui.hpp"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define NOGDI
#include <Windows.h>

using RC::Unreal::UObject;

namespace e33::testrunner {

namespace {

enum class Phase { Off, WaitMenu, LoadSave, WaitWorld, Trigger, WaitBattle, Battle, Ending, Explore, Done };

const char* phase_name(Phase p)
{
    switch (p) {
    case Phase::Off: return "off";
    case Phase::WaitMenu: return "wait_menu";
    case Phase::LoadSave: return "load_save";
    case Phase::WaitWorld: return "wait_world";
    case Phase::Trigger: return "trigger";
    case Phase::WaitBattle: return "wait_battle";
    case Phase::Battle: return "battle";
    case Phase::Ending: return "ending";
    case Phase::Explore: return "explore";
    case Phase::Done: return "done";
    }
    return "?";
}

using Clock = std::chrono::steady_clock;

constexpr int kActFreeAim = 100;   // action du runner : visée libre (pas un E_jRPG_ActionType)

// Action scriptée d'un héros. "target" : auto | enemy:N | all_enemies | self | hero:<Nom> | dead_hero.
// "combo" : résultat voulu pour chaque fenêtre de QTE (perfect | success | fail), joué par de vrais appuis.
struct Action {
    std::string hero;                    // nom interne du héros (vide = tout héros)
    int type = game::ActAttack;
    std::wstring secondary;              // compétence ou objet
    std::string target = "auto";
    std::vector<std::string> combo;
    std::shared_ptr<Action> fallback;    // "else" : si l'action est impossible (PA, objet, aucune cible)
    int min_ap = 0;                      // "ap" : PA voulus au début du tour (avant les gains du tour), sinon "else" ; même règle dans fakepeer
    bool parts = false;                  // "freeaim" : tirs sur les zones touchables des ennemis (points faibles), l'une après l'autre ; même ordre dans fakepeer
    int shots = 0;                       // "freeaim" : nombre de tirs (visée sur "target", puis action "then")
    bool cancel_key = false;             // "freeaim" + "cancel": "key" : sortie par la touche d'annulation (TryCancelFreeAim du perso)
    std::shared_ptr<Action> then;
};

struct Scenario {
    std::string name;
    std::wstring save;
    std::wstring encounter;
    std::vector<std::wstring> party;
    std::vector<std::wstring> battle_party;   // heroes of this fight only, like the one picked at a merchant (default: party)
    std::vector<std::string> add_heroes;  // ["Maelle", "Sciel"]: heroes the save does not have yet, added in memory before the fight, at Lune's level
    std::vector<std::pair<std::string, std::string>> learn;   // [{"hero": "Lune", "skill": "/Game/…"}]: skills learned and equipped in memory before the fight
    std::vector<std::pair<std::string, std::string>> unequip; // same form: taken off first
    std::vector<std::string> sure_crits;  // hero skills whose hits are all critical, on every instance
    std::vector<std::vector<int>> lune_stains;   // [[5, 5], [], [3]]: stains (EAttackType) Lune gets at the start of her first, second… turn, on every instance
    std::string target_hero;              // every second enemy turn, an enemy that picks a hero at random picks this one (same on every instance); "low": the hero_low one
    double timeout_s = 600;
    double action_delay_s = 1.5;
    int combo_auto_success = 10;
    int max_turns = 60;
    int wait_players = 0;       // hôte : nombre de clients attendus avant de lancer le combat
    bool manual = false;        // "manual": true : le joueur choisit lui-même les actions de ses héros (validation en jeu)
    std::vector<Action> actions;
    std::vector<std::string> defense;     // parry | dodge | perfect_dodge | jump | fail | manual, cyclique par vague de coups
    // [["parry"], ["dodge", "parry"]] : un plan par tour ennemi (cyclique), un résultat par coup reçu dans ce tour (cyclique). Remplace
    // "defense" ; même règle dans fakepeer, donc mêmes réponses des deux côtés même si les coups arrivent autrement.
    std::vector<std::vector<std::string>> defense_turns;
    json::Value expect;
    bool immortal_heroes = false;         // héros soignés à chaque début de tour : combats longs contre un boss
    std::vector<std::pair<int, double>> enemy_hp;   // [{"turn": n, "pct": 60}] : PV des ennemis ramenés à n % au tour n (phases d'un boss)
    // Same with "enemy": "Goblu" (part of the class name): only that enemy, held at n % at the start of every turn from there on, also with heal_enemies.
    struct HoldHP { int turn = 1; double pct = 100; std::string enemy; };
    std::vector<HoldHP> hold_hp;
    struct EnemySet { int turn = 1; std::vector<std::pair<std::string, int64_t>> fields; std::string buff; };
    // [{"turn": n, "unit": "E0", "buff": "Burn", "stacks": 3, "turns": 5, "source": "H2", "do": "add"}] : statut ajouté (add), retiré
    // (remove) ou faussé (edit : cumuls, durée, source), au premier tour d'un héros à partir de n.  "wait": true: see status_ready.
    struct Status { int turn = 1; std::string unit, buff, source, what; int stacks = 1, turns = 3; bool done = false; bool wait = false; };
    std::vector<Status> statuses;
    std::map<std::string, std::vector<std::string>> pictos;   // {"<Héros>": ["Cheater", …]} : pictos (BP_LU_<nom>_C) donnés à la mise en place du combat
    bool heal_enemies = false;            // ennemis soignés à chaque début de tour : les pictos rendent les coups bien plus forts
    struct Kick { int turn = 1; int spot = 0; bool back = false; bool done = false; };
    std::vector<std::pair<int, double>> tutorial_hold;   // [{"n": 1, "s": 20}] : la n-ième carte de tutoriel reste ouverte s secondes (joueur qui lit)
    int break_after = 0;                  // > 0 : un ennemi doit jouer ce nombre de tours avant de pouvoir être brisé (pas d'étourdissement en boucle)
    // [{"hero": "Frey", "pct": 55}, …] : à chaque tour ennemi (cyclique), ce héros prend les coups avec pct % de ses PV et sans bouclier,
    // l'autre esquive avec tous les siens. Un héros mort : tous les autres esquivent, et il est relevé trois tours plus tard.
    // "hero": "" : nobody is low on that turn, "defense_turns" decides (the plan that has the same number, cyclic).
    std::vector<std::pair<std::string, double>> hero_low;
    // Enemy class (part of its name) whose turns count in neither plan above: "moves" says there what each hero does on every hit,
    // [{"Frey": "parry", "Lune": "fail", …}, …]. The next entry (cyclic) comes once an attack has hit all heroes of "moves_next" in one turn.
    std::string moves_from;
    std::vector<std::map<std::string, std::string>> moves;
    std::vector<std::string> moves_next;
    bool unlock_jump = false;             // jumping is learned in the story (quest 3_Goblu); an early save refuses every jump without this
    int part_flip = 0;                    // > 0 : une zone de visée libre changée ici seulement, au premier tour ennemi à partir de celui-ci
    double enemy_hp_x = 1;                // avec heal_enemies : PV = max × ce nombre (un coup très fort ne finit pas le combat)
    std::string light_down;               // hero who falls at the start of the turn in which Lune gets four Light Stains or three Lightning ones (lune_stains: Mayhem, Rebirth), on every instance
    double hero_ap = 0;                   // > 0: AP every hero has at the start of every turn, on every instance (skills that cost a lot)
    std::set<int> full_charge;            // [3]: on that turn of his, Gustave starts with all his Charges, on every instance
    std::string fill_break;               // hero: at the start of their turns the break bar of every enemy is full, so that a skill that can break does
    // What each of a hero's own turns begins with, for skills that need something to be there first: {"Maelle": [{…}, {…}]}, one entry per turn, no
    // counterattacks. "clear": ["Foretell"] off all enemies; "statuses": [{"unit": "E0" | "E*" | "H1" | "H*", "buff": "Burn", "stacks": 3, "turns": 3,
    // "source": "H0" or "Lune"}]; "stance": 3 and "parries": 10 for Maelle; "cards": ["Sun", "Moon"] for Sciel; "hp": {"Lune": 30} % of the health;
    // "freeze": ["E1", "H0"]: as much frost as it takes to freeze them; "shock": ["E1"]: one stack short of Overloaded; "down": "Sciel"; "raise": true: the fallen rise first; "break": 0: that enemy's bar is full, and it may break in spite of break_after;
    // "kill": 1: that enemy has 1 HP left and isn't healed. "then": what counts on every enemy turn until that hero's next turn: {"target": "Lune",
    // "defend": {"Maelle": ["parry", "fail"], "all": ["dodge"]} (one word per enemy turn), "stance": 1, "hp": {…}, "shields": {"Maelle": 0},
    // "ap": 5 for all heroes}. "ap": 9: only the hero whose turn it is. Beside the heroes, "start": the same for the enemy turns before any "then".
    json::Value prep;
    json::Value done;                     // {"Maelle": 7}: the test is over when each of these begins one turn more than that
    int done_extra = 0;                   // host: that many turns more, so that the recording doesn't end before the joining side is through
    // Joining side only, broken on purpose at the start of a hero's n-th turn, for the check at the start of the next turn to put right:
    // [{"hero": "Frey", "n": 3, "unit": "H1", "fields": {"Coop.Parries": 7}}, {…, "unit": "E0", "remove": "Foretell"}] (one of that status goes).
    json::Value spoil;
    json::Value builds;                   // level, attributes, weapon and pictos of each hero, see measure.hpp
    int enemy_level = 0;                  // of the fight's enemies, whatever area it is started in
    json::Value data;                     // the whole scenario, for measure::init
    std::map<std::string, int> items;     // {"Consumable_Health_Level0": 3}: in the bag before the fight
    double hero_hp = 0;                   // avec immortal_heroes : PV donnés à chaque tour (0 : PV max)
    struct Give { int turn = 0; std::string keys; bool done = false; };
    std::vector<Give> gives;              // [{"turn": 3, "keys": "open,down,right"}]: the menu of F5, at the start of that turn
    std::vector<Kick> kicks;              // [{"turn": n, "spot": 2, "back": false}] : héros expulsé (ou réintégré), au premier tour d'un AUTRE héros à partir de n
    std::vector<EnemySet> enemy_set;      // [{"turn": n, "fields": [{"name": "CurrentPhase", "value": 1}], "buff": "BP_…_C"}] : état propre imposé aux ennemis
    json::Value setup;                    // {"<Héros>": {"hp": n, "shield": n, "dead": true}} : appliqué au tour 1, à l'identique sur chaque instance
    bool join = false;                    // client : rejoindre la partie de l'hôte (instantané) au lieu de charger "save"
    bool close_pause = false;            // resume by itself when the game pauses (window without the focus)
    bool host_copy = false;               // hôte : "save" installée comme copie coop, puis hébergée comme avec F10 au menu (D15)
    bool new_game = false;                // hôte : nouvelle partie (une fois "wait_players" clients connectés) au lieu de charger "save"
    double join_timeout_s = 400;          // client : délai maximal pour recevoir et charger l'instantané
    double title_hold_s = 0;              // écran titre : attente (depuis son apparition) avant de charger la save (captures du menu)
    int pause_at_turn = 0;                // ouvre le menu pause au début de ce tour (3 s), puis le referme (phase 4)
    double pause_s = 3.0;                 // durée de ce menu pause (captures du panneau Coop)
    bool end_on_battle = false;           // exploration : le test se termine (vert) quand un combat commence
    bool end_on_session_end = false;      // client : le test se termine quand la session est finie et le menu principal atteint (phase 5)
    double fail_after_session_end_s = 0;  // > 0 : échec si la session est finie depuis ce délai et le scénario pas fini
    std::vector<json::Value> explore;     // étapes d'exploration (phase 4) : voir run_explore_step
    // "spam_local_input": true : pendant le tour de chaque héros d'un autre joueur (avant son action), le « joueur » d'ici
    // appuie sur des touches de menu et clique (vraies entrées Windows) ; tout effet est une fuite (local_input_leaks).
    bool spam_local_input = false;
    double spam_every_s = 0.12;
};

struct State {
    Scenario sc;
    Phase phase = Phase::Off;
    double t = 0;             // secondes depuis init
    double phase_t = 0;       // secondes dans la phase courante
    double next_poll = 0;
    uint64_t frame = 0;
    int turn = 0;
    double turn_ap = 0;       // PA du héros au début de son tour, comme dans l'instantané envoyé par l'hôte
    std::map<int, int> enemy_free_turns;   // emplacement -> tours joués depuis le dernier bris
    int gustave_turns = 0;
    std::string low_hero;                  // hero_low : héros qui prend les coups pendant ce tour ennemi ("" : aucun)
    std::map<std::string, int> hero_turns; // prep: own turns begun, per hero
    json::Value then;                      // prep: what counts on the enemies' turns now
    int then_turns = 0;                    // enemy turns since it began
    int done_turn = 0;                     // done: the turn in which it was reached
    int may_break = -1;                    // prep: spot of the enemy that may break now
    std::set<int> may_die;                 // prep: spots of the enemies that aren't healed any more
    std::map<int, int> dead_since;         // hero_low : emplacement -> tour où ce héros a été vu mort
    std::map<std::string, size_t> part_shots;   // "parts" : tirs déjà faits par héros
    std::vector<coop::AimPart> aim_parts;  // "parts" : zones touchables au début de la visée
    bool part_flipped = false;
    int enemy_turns = 0;      // tours ennemis commencés
    int plan_turns = 0;       // the same without those of "moves_from" (index in the defense plans)
    bool moves_turn = false;  // turn of the "moves_from" enemy
    size_t move = 0;          // current entry of "moves"
    std::set<std::string> moves_hit;   // heroes hit on that enemy's last turn
    bool low_turn = false;    // hero_low decides the defenses of this enemy turn
    int player_turns = 0;
    std::map<std::string, int> action_index;   // par héros
    int hit_index = 0;        // coups reçus par des héros contrôlés ici
    int wave_index = 0;       // vagues de coups (une décision par vague, D11 : une parade couvre tous les héros du joueur)
    std::pair<UObject*, uint64_t> last_wave{nullptr, 0};
    std::string wave_decision;
    int parry_cmd = 0, parry_ok = 0, parry_forced = 0, fail_cmd = 0, fail_ok = 0;
    int jump_cmd = 0, jump_ok = 0, dodge_cmd = 0, dodge_ok = 0;
    std::map<UObject*, std::string> jump_decision;
    std::map<UObject*, std::string> decision;   // dernière décision par défenseur (stats component)
    int damage_events = 0;
    double pending_action_at = -1;
    UObject* pending_actor = nullptr;
    int planned_turn = -1;                // dernier tour (g.turn) dont l'action d'un héros d'ici a été programmée
    double session_end_t = -1;
    double menu_seen_t = -1;              // premier instant où le menu principal existe (title_hold_s compté à partir de là)
    bool triggered = false;               // étape "trigger" : combat déjà déclenché
    // QTE offensifs joués par de vrais appuis
    std::vector<std::string> combo_plan;
    int combo_window = 0;
    std::vector<Clock::time_point> presses;
    // Visée libre en cours (action "freeaim") : étapes horodatées
    struct FreeAim { bool active = false; UObject* actor = nullptr; Action action; int fired = 0; double next = 0; int step = 0; } fa;
    std::map<std::string, int> metrics;       // compteurs du runner (actions par type, morts, réanimations…)
    int end_result = -1;
    double end_at = -1;
    bool card_open = false;               // carte de tutoriel affichée : comme un vrai joueur, aucune action avant sa fermeture
    bool rewards_rolled = false;
    // Exploration
    size_t step = 0;
    double step_t = 0;
    bool step_started = false;
    bool battle_from_explore = false;
    double follow_since = -1;
    double pause_until = -1;
    double seq_since = -1;
    double next_skip = 0;
    // Étape map_exit : point de passage choisi, appel direct de repli fait
    UObject* exit_point = nullptr;
    bool exit_called = false;
    int battles = 0;
    std::vector<std::string> errors;
    // Étape "defeat" (D33) : écran de défaite, fenêtre de choix ouverte ici
    double defeat_seen = -1, defeat_open_since = -1, defeat_next = 0;
    UObject* defeat_answered = nullptr;   // fenêtre déjà répondue (elle peut rester « active » un moment)
    int defeat_base = 0;
    // Entrées d'ici injectées pendant les tours des héros des autres joueurs
    struct Spam {
        bool active = false;              // fenêtre d'injection ouverte (tour d'un autre joueur, avant son action)
        int turn = -1;
        double turn_t = -1;               // début du tour vu par le runner
        size_t idx = 0;
        double next = 0;
        int up_kind = 0;                  // relâchement à envoyer : 1 touche, 2 clic gauche, 3 clic droit
        unsigned up_vk = 0;
        double up_fx = 0, up_fy = 0;
        double up_at = 0;                 // hors combat : instant du relâchement (appui tenu ~0,1 s, comme un vrai doigt)
        double ap0 = -1;
        int fa0 = -1;                     // compteurs de visée libre rejouée (dernière valeur vue)
        double fa_t = -10;                // instant de leur dernier changement
        int drifts0 = 0;
        bool ap_leak = false;
    } spam;
};

State g;

void set_phase(Phase p)
{
    log().write("tr_phase", JsonObj().add("from", phase_name(g.phase)).add("to", phase_name(p)).add("t", g.t));
    g.phase = p;
    g.phase_t = 0;
}

std::string read_file(const std::wstring& path)
{
    std::ifstream f(std::filesystem::path(path), std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

int action_type_of(const std::string& t)
{
    if (t == "skill") return game::ActSkill;
    if (t == "item") return game::ActItem;
    if (t == "skip") return game::ActSkip;
    if (t == "flee") return game::ActFlee;
    if (t == "freeaim") return kActFreeAim;
    return game::ActAttack;
}

Action parse_action(const json::Value& a)
{
    Action act;
    act.hero = a["hero"].as_string("");
    act.type = a["type"].is_string() ? action_type_of(a["type"].as_string("attack")) : static_cast<int>(a["action_type"].as_int(1));
    act.secondary = ue::from_utf8(a["skill"].is_string() ? a["skill"].as_string() : a["item"].as_string());
    act.target = a["target"].is_string() ? a["target"].as_string("auto") : "auto";
    for (size_t i = 0; i < a["combo"].size(); ++i) act.combo.push_back(a["combo"][i].as_string("success"));
    if (a["else"].is_object()) act.fallback = std::make_shared<Action>(parse_action(a["else"]));
    act.shots = static_cast<int>(a["shots"].as_int(0));
    act.parts = a["parts"].as_bool(false);
    act.min_ap = static_cast<int>(a["ap"].as_int(0));
    act.cancel_key = a["cancel"].as_string("") == "key";
    if (a["then"].is_object()) act.then = std::make_shared<Action>(parse_action(a["then"]));
    return act;
}

bool load_scenario(const std::wstring& path, std::string& err)
{
    json::Value v;
    if (!json::parse(read_file(path), v, err)) return false;
    if (!v.is_object()) { err = "scenario is not an object"; return false; }
    auto& s = g.sc;
    s.name = v["name"].as_string("unnamed");
    s.save = ue::from_utf8(v["save"].as_string());
    s.encounter = ue::from_utf8(v["encounter"].as_string());
    for (size_t i = 0; i < v["party"].size(); ++i) s.party.push_back(ue::from_utf8(v["party"][i].as_string()));
    for (size_t i = 0; i < v["battle_party"].size(); ++i) s.battle_party.push_back(ue::from_utf8(v["battle_party"][i].as_string()));
    for (size_t i = 0; i < v["add_heroes"].size(); ++i) s.add_heroes.push_back(v["add_heroes"][i].as_string(""));
    for (size_t i = 0; i < v["learn"].size(); ++i) s.learn.emplace_back(v["learn"][i]["hero"].as_string(""), v["learn"][i]["skill"].as_string(""));
    for (size_t i = 0; i < v["unequip"].size(); ++i) s.unequip.emplace_back(v["unequip"][i]["hero"].as_string(""), v["unequip"][i]["skill"].as_string(""));
    for (size_t i = 0; i < v["sure_crits"].size(); ++i) s.sure_crits.push_back(v["sure_crits"][i].as_string(""));
    for (size_t i = 0; i < v["lune_stains"].size(); ++i) {
        s.lune_stains.emplace_back();
        for (size_t k = 0; k < v["lune_stains"][i].size(); ++k) s.lune_stains.back().push_back(static_cast<int>(v["lune_stains"][i][k].as_int(0)));
    }
    s.target_hero = v["target_hero"].as_string("");
    s.timeout_s = v["timeout_s"].as_number(600);
    s.action_delay_s = v["action_delay_s"].as_number(1.5);
    s.combo_auto_success = static_cast<int>(v["combo_auto_success"].as_int(10));
    s.max_turns = static_cast<int>(v["max_turns"].as_int(60));
    s.wait_players = static_cast<int>(v["wait_players"].as_int(0));
    s.manual = v["manual"].as_bool(false);
    for (size_t i = 0; i < v["actions"].size(); ++i) s.actions.push_back(parse_action(v["actions"][i]));
    if (s.actions.empty()) s.actions.push_back(Action{});
    for (size_t i = 0; i < v["defense"].size(); ++i) s.defense.push_back(v["defense"][i].as_string("fail"));
    for (size_t i = 0; i < v["defense_turns"].size(); ++i) {
        s.defense_turns.emplace_back();
        for (size_t k = 0; k < v["defense_turns"][i].size(); ++k) s.defense_turns.back().push_back(v["defense_turns"][i][k].as_string("fail"));
        if (s.defense_turns.back().empty()) s.defense_turns.back().push_back("fail");
    }
    s.enemy_hp_x = v["enemy_hp_x"].as_number(1);
    for (size_t i = 0; i < v["hero_low"].size(); ++i) s.hero_low.emplace_back(v["hero_low"][i]["hero"].as_string(""), v["hero_low"][i]["pct"].as_number(100));
    s.moves_from = v["moves_from"].as_string("");
    for (size_t i = 0; i < v["moves"].size(); ++i) {
        s.moves.emplace_back();
        for (const auto& [hero, move] : v["moves"][i].obj) s.moves.back()[hero] = move.as_string("fail");
    }
    for (size_t i = 0; i < v["moves_next"].size(); ++i) s.moves_next.push_back(v["moves_next"][i].as_string(""));
    s.unlock_jump = v["unlock_jump"].as_bool(false);
    s.part_flip = static_cast<int>(v["part_flip"].as_int(0));
    s.break_after = static_cast<int>(v["break_after"].as_int(0));
    s.expect = v["expect"];
    s.setup = v["setup"];
    s.immortal_heroes = v["immortal_heroes"].as_bool(false);
    s.light_down = v["light_down"].as_string("");
    for (size_t i = 0; i < v["enemy_set"].size(); ++i) {
        const json::Value& e = v["enemy_set"][i];
        Scenario::EnemySet es;
        es.turn = static_cast<int>(e["turn"].as_int(1));
        for (size_t k = 0; k < e["fields"].size(); ++k) es.fields.emplace_back(e["fields"][k]["name"].as_string(""), e["fields"][k]["value"].as_int(0));
        es.buff = e["buff"].as_string("");
        s.enemy_set.push_back(std::move(es));
    }
    for (size_t i = 0; i < v["gives"].size(); ++i) s.gives.push_back({static_cast<int>(v["gives"][i]["turn"].as_int(1)), v["gives"][i]["keys"].as_string("")});
    for (size_t i = 0; i < v["kicks"].size(); ++i) {
        const json::Value& k = v["kicks"][i];
        s.kicks.push_back({static_cast<int>(k["turn"].as_int(1)), static_cast<int>(k["spot"].as_int(0)), k["back"].as_bool(false), false});
    }
    for (size_t i = 0; i < v["statuses"].size(); ++i) {
        const json::Value& k = v["statuses"][i];
        s.statuses.push_back({static_cast<int>(k["turn"].as_int(1)), k["unit"].as_string("E0"), k["buff"].as_string(""), k["source"].as_string(""), k["do"].as_string("add"),
                              static_cast<int>(k["stacks"].as_int(1)), static_cast<int>(k["turns"].as_int(3)), false, k["wait"].as_bool(false)});
    }
    for (const auto& [hero, list] : v["pictos"].obj)
        for (size_t i = 0; i < list.size(); ++i) s.pictos[hero].push_back(list[i].as_string(""));
    s.heal_enemies = v["heal_enemies"].as_bool(false);
    s.hero_hp = v["hero_hp"].as_number(0);
    s.hero_ap = v["hero_ap"].as_number(0);
    s.prep = v["prep"];
    s.done = v["done"];
    s.done_extra = static_cast<int>(v["done_extra"].as_int(0));
    s.spoil = v["spoil"];
    for (const auto& [item, n] : v["items"].obj) s.items[item] = static_cast<int>(n.as_int(1));
    s.builds = v["builds"];
    s.enemy_level = static_cast<int>(v["enemy_level"].as_int(0));
    s.data = v;
    s.fill_break = v["fill_break"].as_string("");
    for (size_t i = 0; i < v["full_charge"].size(); ++i) s.full_charge.insert(static_cast<int>(v["full_charge"][i].as_int(0)));
    for (size_t i = 0; i < v["tutorial_hold"].size(); ++i)
        s.tutorial_hold.push_back({static_cast<int>(v["tutorial_hold"][i]["n"].as_int(1)), v["tutorial_hold"][i]["s"].as_number(20)});
    for (size_t i = 0; i < v["enemy_hp"].size(); ++i) {
        const int turn = static_cast<int>(v["enemy_hp"][i]["turn"].as_int(1));
        const double pct = v["enemy_hp"][i]["pct"].as_number(100);
        const std::string enemy = v["enemy_hp"][i]["enemy"].as_string();
        if (enemy.empty()) s.enemy_hp.push_back({turn, pct});
        else s.hold_hp.push_back({turn, pct, enemy});
    }
    s.join = v["join"].as_bool(false);
    s.close_pause = v["close_pause"].as_bool(false);
    s.new_game = v["new_game"].as_bool(false);
    s.host_copy = v["host_copy"].as_bool(false);
    s.join_timeout_s = v["join_timeout_s"].as_number(400);
    s.title_hold_s = v["title_hold_s"].as_number(0);
    s.pause_at_turn = static_cast<int>(v["pause_at_turn"].as_int(0));
    s.pause_s = v["pause_s"].as_number(3.0);
    s.end_on_battle = v["end_on_battle"].as_bool(false);
    s.end_on_session_end = v["end_on_session_end"].as_bool(false);
    s.fail_after_session_end_s = v["fail_after_session_end_s"].as_number(0);
    for (size_t i = 0; i < v["explore"].size(); ++i) s.explore.push_back(v["explore"][i]);
    s.spam_local_input = v["spam_local_input"].as_bool(false);
    s.spam_every_s = v["spam_every_s"].as_number(0.12);
    if (s.save.empty() && !s.join && !s.new_game) { err = "scenario needs save (or join, or new_game)"; return false; }
    if (s.encounter.empty() && s.explore.empty()) { err = "scenario needs encounter (or explore steps)"; return false; }
    return true;
}

// --- État ---------------------------------------------------------------------------

std::string char_json(UObject* ch)
{
    UObject* st = game::stats(ch);
    int64_t pictos = 0;
    for (const auto& b : game::buffs(st)) pictos += b.cls.rfind("BP_LU_", 0) == 0;
    return JsonObj()
        .add("name", game::char_class(ch))
        .add("spot", game::spot(ch))
        .add("player", game::is_player(ch))
        .add("dead", game::is_dead(ch))
        .add("hp", ue::get_double(st, STR("CurrentHP"), -1))
        .add("max_hp", game::max_hp(ch))
        .add("pictos", pictos)
        .add("ap", ue::get_double(st, STR("CurrentAP"), -1))
        .add("shield", ue::get_int(st, STR("CurrentShieldPoints"), -1))
        .add("initiative", ue::get_double(st, STR("CurrentInitiative"), -1))
        .str();
}

std::string state_json()
{
    std::string players = "[", enemies = "[";
    for (UObject* c : game::players()) { if (players.size() > 1) players += ","; players += char_json(c); }
    for (UObject* c : game::enemies()) { if (enemies.size() > 1) enemies += ","; enemies += char_json(c); }
    return JsonObj().raw("players", players + "]").raw("enemies", enemies + "]").str();
}

// --- Fin ------------------------------------------------------------------------------

struct Check { std::string name, expected, actual; bool ok; };


int metric(const std::string& name)
{
    if (name.rfind("ui:", 0) == 0) return ui::count(name.substr(3));   // textes affichés (phase 5)
    if (name.rfind("hero_menu:", 0) == 0) return hero_menu::count(name.substr(10));
    if (name.rfind("menu_lock:", 0) == 0) return menu_lock::count(name.substr(10));
    if (name.rfind("owners_ui:", 0) == 0) return owners_ui::count(name.substr(10));   // losanges, panneau Coop
    if (name.rfind("plates_ui:", 0) == 0) return plates_ui::count(name.substr(10));
    if (name.rfind("options:", 0) == 0) return options::count(name.substr(8));       // panneau Coop au clavier, options
    // État du panneau navigable (valeurs, pas des compteurs) : ligne qui a le focus (-1 : aucune), ligne choisie, etc.
    if (name.rfind("hero_walk:", 0) == 0) return hero_walk::count(name.substr(10));
    if (name.rfind("mount:", 0) == 0) return mount::count(name.substr(6));            // banc d'essai de la monture (Esquie)
    if (auto it = g.metrics.find(name); it != g.metrics.end()) return it->second;
    return coop::counter(name);
}

// Attente : "any", "N" (égal), ">N", ">=N", "<N", "<=N".
bool satisfies(int v, const std::string& want)
{
    if (want == "any") return true;
    auto num = [](const std::string& x) { return std::atoi(x.c_str()); };
    if (want.rfind(">=", 0) == 0) return v >= num(want.substr(2));
    if (want.rfind("<=", 0) == 0) return v <= num(want.substr(2));
    if (want.rfind(">", 0) == 0) return v > num(want.substr(1));
    if (want.rfind("<", 0) == 0) return v < num(want.substr(1));
    return v == num(want);
}

std::string expect_string(const json::Value& v)
{
    if (v.is_string()) return v.as_string();
    if (v.is_number()) return std::to_string(v.as_int());
    return "";
}

void finish(bool pass_if_checks_ok, const std::string& reason)
{
    std::vector<Check> checks;
    const auto& ex = g.sc.expect;
    // "expect": {"<nom>": "any"} : la vérification est relevée mais ne bloque pas (ex. défense manuelle).
    auto add = [&](const std::string& n, const std::string& e, const std::string& a, bool ok) {
        const bool waived = ex[n].is_string() && ex[n].as_string("") == "any" && n != "battle_end";
        checks.push_back({n, waived ? "any" : e, a, ok || waived});
    };
    if (!ex["battle_end"].is_null()) {
        const std::string want = ex["battle_end"].as_string("any");
        const bool ok = g.end_result >= 0 && (want == "any" || std::to_string(g.end_result) == want);
        add("battle_end", want, std::to_string(g.end_result), ok);
    }
    if (!ex["min_parries_ok"].is_null()) {
        const int want = static_cast<int>(ex["min_parries_ok"].as_int());
        add("min_parries_ok", std::to_string(want), std::to_string(g.parry_ok), g.parry_ok >= want);
    }
    if (!ex["min_defenses_ok"].is_null()) {
        const int want = static_cast<int>(ex["min_defenses_ok"].as_int());
        add("min_defenses_ok", std::to_string(want), std::to_string(g.parry_ok + g.jump_ok + g.dodge_ok), g.parry_ok + g.jump_ok + g.dodge_ok >= want);
    }
    if (!ex["defense_commands_obeyed"].is_null()) {
        const bool ok = g.parry_ok == g.parry_cmd && g.jump_ok == g.jump_cmd && g.fail_ok == g.fail_cmd && g.dodge_ok == g.dodge_cmd;
        add("defense_commands_obeyed", "true", ok ? "true" : "false", ok);
    }
    if (!ex["min_fails_ok"].is_null()) {
        const int want = static_cast<int>(ex["min_fails_ok"].as_int());
        add("min_fails_ok", std::to_string(want), std::to_string(g.fail_ok), g.fail_ok >= want);
    }
    if (!ex["max_forced_parries"].is_null()) {
        const int want = static_cast<int>(ex["max_forced_parries"].as_int());
        add("max_forced_parries", std::to_string(want), std::to_string(g.parry_forced), g.parry_forced <= want);
    }
    if (!ex["min_player_turns"].is_null()) {
        const int want = static_cast<int>(ex["min_player_turns"].as_int());
        add("min_player_turns", std::to_string(want), std::to_string(g.player_turns), g.player_turns >= want);
    }
    // Compteurs : vérifications par défaut du coop, puis toute attente "nom": "<expr>" du scénario
    // sur un compteur du runner (actions_skill, hero_deaths…) ou du coop (raw_hash_diffs, targets_synced…).
    std::map<std::string, std::string> wants;
    if (coop::active()) {
        // Fin de session attendue (hôte parti, refus) : la session n'est plus « ok » et le combat n'a pas pu finir.
        const bool session_end_test = g.sc.end_on_session_end;
        if (!session_end_test) add("coop_session", "ok", coop::session_ok() ? "ok" : "ko", coop::session_ok());
        for (const char* c : {"desyncs", "draw_mismatches", "draw_count_diffs", "draw_errors", "invalid_messages", "defense_timeouts", "combo_timeouts", "turn_wait_timeouts",
                              "actor_mismatches", "end_mismatches", "rewards_mismatches", "repair_failures", "defense_verdict_mismatches", "combo_verdict_mismatches", "remote_action_errors", "remote_action_invalid"})
            wants[c] = "0";
        if ((g.sc.explore.empty() || g.battles > 0) && !session_end_test) {   // scénario d'exploration sans combat : pas de contrôles de combat
            wants["hashes_compared"] = ">0";
            wants["gameplay_draws"] = ">0";
            wants["battle_finalized"] = "1";
        }
        if (coop::role() == coop::Role::Client) wants["raw_hash_diffs"] = "0";
    }
    if (g.sc.spam_local_input) { wants["local_input_leaks"] = "0"; wants["local_inputs_injected"] = ">0"; }   // remplaçables par "expect"
    static const char* special[] = {"battle_end", "min_parries_ok", "min_defenses_ok", "defense_commands_obeyed", "min_fails_ok", "max_forced_parries", "min_player_turns"};
    for (const auto& [k, v] : ex.obj) {
        if (std::find_if(std::begin(special), std::end(special), [&](const char* x) { return k == x; }) != std::end(special)) continue;
        const std::string w = expect_string(v);
        if (!w.empty()) wants[k] = w;
    }
    g.metrics["battle_finalized"] = coop::active() ? (coop::battle_finalized() ? 1 : 0) : 1;
    for (const auto& [k, w] : wants) {
        const int v = metric(k);
        checks.push_back({k, w, std::to_string(v), satisfies(v, w)});
    }
    bool all = pass_if_checks_ok && g.errors.empty();
    for (auto& c : checks) all = all && c.ok;

    std::string checks_json = "[";
    for (auto& c : checks) {
        if (checks_json.size() > 1) checks_json += ",";
        checks_json += JsonObj().add("name", c.name).add("expected", c.expected).add("actual", c.actual).add("ok", c.ok).str();
    }
    checks_json += "]";
    std::string errors_json = "[";
    for (auto& e : g.errors) { if (errors_json.size() > 1) errors_json += ","; errors_json += "\"" + json_escape(e) + "\""; }
    errors_json += "]";
    std::string counters_json = "{";
    for (const auto& [k, v] : coop::counters()) { if (counters_json.size() > 1) counters_json += ","; counters_json += "\"" + json_escape(k) + "\":" + std::to_string(v); }
    for (const auto& [k, v] : g.metrics) { if (counters_json.size() > 1) counters_json += ","; counters_json += "\"" + json_escape(k) + "\":" + std::to_string(v); }
    counters_json += "}";

    const std::string summary = JsonObj()
        .add("turns", g.turn).add("player_turns", g.player_turns)
        .add("hits_on_players", g.hit_index)
        .add("parry_cmd", g.parry_cmd).add("parry_ok", g.parry_ok).add("parry_forced", g.parry_forced)
        .add("fail_cmd", g.fail_cmd).add("fail_ok", g.fail_ok)
        .add("jump_cmd", g.jump_cmd).add("jump_ok", g.jump_ok)
        .add("dodge_cmd", g.dodge_cmd).add("dodge_ok", g.dodge_ok)
        .add("damage_events", g.damage_events)
        .add("battle_end", g.end_result)
        .add("duration_s", g.t)
        .str();
    const std::string result = JsonObj()
        .add("scenario", g.sc.name)
        .add("status", all ? "pass" : "fail")
        .add("reason", reason)
        .raw("summary", summary)
        .raw("counters", counters_json)
        .raw("checks", checks_json)
        .raw("errors", errors_json)
        .str();

    fight_stats::close();   // a fight that ran out of turns or time gets its line too
    log().write("tr_result", JsonObj().add("status", all ? "pass" : "fail").add("reason", reason).raw("summary", summary).raw("counters", counters_json));
    const auto path = std::filesystem::path(launch_args().run_dir) / L"result.json";
    if (std::FILE* f = _wfopen(path.c_str(), L"wb")) {
        std::fwrite(result.data(), 1, result.size(), f);
        std::fclose(f);
    }
    coop::shutdown(all ? "test passed" : "test failed");
    set_phase(Phase::Done);
    remote::on_test_exit();   // scénario reçu à distance : relance par Steam si l'ami l'a permis
    log().close();
    // Fermeture brutale mais sûre : aucune save n'est écrite (autosave coupée), le résultat est sur disque.
    TerminateProcess(GetCurrentProcess(), all ? 0 : 1);
}

void fail(const std::string& why)
{
    g.errors.push_back(why);
    finish(false, why);
}

// --- Actions ---------------------------------------------------------------------------

std::vector<UObject*> resolve_targets(UObject* actor, const Action& a)
{
    if (a.target == "auto") return game::auto_targets(actor, a.type, a.secondary);
    std::vector<UObject*> alive_e, heroes;
    for (UObject* e : game::enemies()) if (!game::is_dead_fast(e)) alive_e.push_back(e);
    std::sort(alive_e.begin(), alive_e.end(), [](UObject* x, UObject* y) { return game::spot(x) < game::spot(y); });
    heroes = game::players();
    std::sort(heroes.begin(), heroes.end(), [](UObject* x, UObject* y) { return game::spot(x) < game::spot(y); });
    if (a.target == "all_enemies") return alive_e;
    if (a.target == "self") return {actor};
    if (a.target == "allies") {
        std::vector<UObject*> out;
        for (UObject* h : heroes) if (h != actor && !game::is_dead_fast(h)) out.push_back(h);
        return out;
    }
    if (a.target.rfind("enemy:", 0) == 0) {
        if (alive_e.empty()) return {};
        return {alive_e[static_cast<size_t>(std::atoi(a.target.c_str() + 6)) % alive_e.size()]};
    }
    if (a.target == "dead_hero") {
        for (UObject* h : heroes) if (game::is_dead_fast(h)) return {h};
        return {};
    }
    if (a.target.rfind("hero:", 0) == 0) {
        for (UObject* h : heroes) if (game::hardcoded_name(h) == a.target.substr(5)) return {h};
        return {};
    }
    return game::auto_targets(actor, a.type, a.secondary);
}

// Une action est jouable si ses cibles existent et (compétence) si les PA suffisent, (objet) s'il en reste.
bool playable(UObject* actor, const Action& a, std::vector<UObject*>& targets, std::string& why)
{
    if (a.min_ap > 0 && g.turn_ap + 0.01 < a.min_ap) { why = "turn started with " + std::to_string(static_cast<int>(g.turn_ap)) + " AP"; return false; }
    if (a.type == game::ActSkill) {
        int targeting = -1, cost = 0;
        if (!game::skill_info(actor, a.secondary, targeting, cost)) { why = "skill not equipped"; return false; }
        if (ue::get_double(game::stats(actor), STR("CurrentAP")) < cost) { why = "not enough AP"; return false; }
    }
    if (a.type == game::ActItem && game::battle_item_count(a.secondary) <= 0) { why = "no item left"; return false; }
    if (a.type == game::ActSkip || a.type == game::ActFlee) { targets.clear(); return true; }
    if (a.type == kActFreeAim && ue::get_double(game::stats(actor), STR("CurrentAP")) < a.shots) { why = "not enough AP to shoot"; return false; }
    targets = resolve_targets(actor, a.type == kActFreeAim ? Action{} : a);
    if (targets.empty()) { why = "no target"; return false; }
    return true;
}

const Action* next_action(UObject* actor)
{
    const std::string hero = game::hardcoded_name(actor);
    std::vector<const Action*> mine;
    for (auto& a : g.sc.actions) if (a.hero.empty() || a.hero == hero) mine.push_back(&a);
    if (mine.empty()) return nullptr;
    return mine[static_cast<size_t>(g.action_index[hero]++) % mine.size()];
}

// Point visé par le « joueur » simulé : la cible + 1 m (milieu du corps).
bool aim_point(UObject* target, double out[3])
{
    // Corps tel qu'il est posé (un boss étourdi est affaissé : le point à 1 m du sol passait à côté, tours 3 à 6 du 2026-12-28).
    if (const auto body = game::body_points(target); !body.empty()) { std::copy(body.front().at.begin(), body.front().at.end(), out); return true; }
    if (!game::location(target, out)) return false;
    out[2] += 100.0;
    return true;
}

void play_action(UObject* actor, const Action* a);

// Jeu arrêté ici : aucune action du « joueur » avant la reprise. local_paused est vrai dès l'ouverture d'une carte, card_open un peu après.
bool game_stopped()
{
    return g.card_open || g.pause_until > 0 || explore::remote_paused() || explore::local_paused() || game::pause_menu_visible() || coop::holding();
}

void play_turn(UObject* actor) { play_action(actor, next_action(actor)); }

// Visée libre (action "freeaim") : début, tirs toutes les 1,2 s sur la cible, annulation, puis action "then".
// Même chronologie que le faux client (fakepeer) : le rejeu d'un enregistrement voit les mêmes tirs aux mêmes instants.
void tick_free_aim()
{
    auto& fa = g.fa;
    if (!fa.active) return;
    // Jeu en pause (carte de tutoriel, pause de l'autre joueur) : le jeu ignore les tirs, et la visée ne s'installe qu'à la reprise.
    if (game_stopped()) { fa.next = std::max(fa.next, g.t + (fa.step == 0 ? 0.5 : 1.5)); return; }
    if (g.t < fa.next) return;
    UObject* bm = game::battle_manager();
    if (fa.step == 0) {
        g.aim_parts = fa.action.parts && g.turn > 1 ?   // tour 1 : zones pas encore dans l'état de l'hôte, que lit le faux client
             coop::aim_parts() : std::vector<coop::AimPart>{};
        ue::Call c(bm, STR("StartFreeAimFromUI"));
        if (c) c.invoke();
        fa.step = 1;
        fa.next = g.t + 1.5;
        ++g.metrics["actions_freeaim"];
        log().write("tr_free_aim", JsonObj().add("step", "start").add("shots", fa.action.shots), g.turn);
    } else if (fa.step == 1 && fa.fired < fa.action.shots) {
        auto targets = resolve_targets(fa.actor, fa.action);
        double p[3];
        if (!g.aim_parts.empty()) {
            // Zone choisie sur la liste du début du tour, visée là où elle est maintenant (tombée entre-temps : dernière place connue).
            auto want = g.aim_parts[g.part_shots[game::hardcoded_name(fa.actor)]++ % g.aim_parts.size()];
            for (const auto& now : coop::aim_parts()) if (now.spot == want.spot && now.index == want.index) want = now;
            coop::set_local_aim(want.where.data());
            log().write("tr_aim_part", JsonObj().add("spot", want.spot).add("part", want.index).add("name", want.name).add("open_parts", static_cast<int64_t>(g.aim_parts.size())), g.turn);
        } else if (!targets.empty() && aim_point(targets.front(), p)) coop::set_local_aim(p);
        ue::Call c(ue::get_object(fa.actor, STR("BP_FreeAimShooterBattleComponent")), STR("OnFreeAimShootAction"));
        if (c) c.invoke();
        ++fa.fired;
        fa.next = g.t + 1.2;
        log().write("tr_free_aim", JsonObj().add("step", "fire").add("n", fa.fired), g.turn);
    } else if (fa.step == 1) {
        // Touche d'annulation : chemin du joueur (TryCancelFreeAim), qui ne passe pas par CancelFreeAimFromUI (2026-10-21).
        ue::Call c(fa.action.cancel_key ? fa.actor : bm, fa.action.cancel_key ? STR("TryCancelFreeAim") : STR("CancelFreeAimFromUI"));
        if (c) c.invoke();
        coop::set_local_aim(nullptr);
        fa.step = 2;
        fa.next = g.t + 1.0;
        log().write("tr_free_aim", JsonObj().add("step", "cancel").add("key", fa.action.cancel_key).add("found", static_cast<bool>(c)), g.turn);
    } else {
        fa.active = false;
        static const Action basic{};
        play_action(fa.actor, fa.action.then ? fa.action.then.get() : &basic);
    }
}

void play_action(UObject* actor, const Action* a)
{
    static const Action basic{};
    if (!a) a = &basic;
    std::vector<UObject*> targets;
    std::string why;
    while (a && !playable(actor, *a, targets, why)) {
        log().write("tr_action_fallback", JsonObj().add("hero", game::hardcoded_name(actor)).add("why", why).add("secondary", ue::to_utf8(a->secondary)), g.turn);
        a = a->fallback ? a->fallback.get() : (a == &basic ? nullptr : &basic);
    }
    if (!a) { fail("no playable action for " + game::hardcoded_name(actor)); return; }
    if (a->type == kActFreeAim) {
        g.fa = {};
        g.fa.active = true;
        g.fa.actor = actor;
        g.fa.action = *a;
        g.fa.next = g.t;
        return;
    }
    g.combo_plan = a->combo;
    g.combo_window = 0;
    g.presses.clear();
    std::string err;
    const int auto_success = a->combo.empty() ? g.sc.combo_auto_success : 0;
    if (!game::perform_action(a->type, a->secondary, targets, auto_success, err)) { fail("perform_action: " + err); return; }
    const char* kind = a->type == game::ActSkill ? "actions_skill" : a->type == game::ActItem ? "actions_item"
                     : a->type == game::ActSkip ? "actions_skip" : a->type == game::ActFlee ? "actions_flee" : "actions_attack";
    ++g.metrics[kind];
    std::string ts = "[";
    for (UObject* t : targets) { if (ts.size() > 1) ts += ","; ts += "\"" + game::char_class(t) + "#" + std::to_string(game::spot(t)) + "\""; }
    log().write("tr_action", JsonObj().add("actor", game::char_class(actor)).add("hero", game::hardcoded_name(actor)).add("type", a->type)
                                  .add("secondary", ue::to_utf8(a->secondary)).raw("targets", ts + "]").add("combo_plan", static_cast<int64_t>(a->combo.size())), g.turn);
}

// Décision de défense pour un coup sur un héros d'ici : une par vague (même attaquant, même image).
std::string defense_decision(UObject* attacker, UObject* defender)
{
    ++g.hit_index;
    if (const json::Value& plan = g.then["defend"]; plan.is_object()) {
        const json::Value& own = plan[game::hardcoded_name(defender)];
        const json::Value& words = own.is_array() ? own : plan["all"];
        return words.size() ? words[static_cast<size_t>(std::max(1, g.then_turns) - 1) % words.size()].as_string("fail") : "fail";
    }
    if (g.moves_turn) {
        const auto& now = g.sc.moves[g.move % g.sc.moves.size()];
        const auto it = now.find(game::hardcoded_name(defender));
        return it == now.end() ? "fail" : it->second;
    }
    if (g.low_turn) return game::hardcoded_name(defender) == g.low_hero ? "fail" : "dodge";
    if (const auto& plans = g.sc.defense_turns; !plans.empty()) {
        const auto& p = plans[static_cast<size_t>(std::max(1, g.plan_turns) - 1) % plans.size()];
        return p[static_cast<size_t>(std::max(1, coop::hero_hit(game::spot(defender))) - 1) % p.size()];
    }
    if (g.last_wave.first == attacker && g.last_wave.second == g.frame && !g.wave_decision.empty()) return g.wave_decision;
    const auto& d = g.sc.defense;
    g.wave_decision = d.empty() ? "fail" : d[static_cast<size_t>(g.wave_index) % d.size()];
    ++g.wave_index;
    g.last_wave = {attacker, g.frame};
    return g.wave_decision;
}

bool start_dodge(UObject* defender, bool perfect)
{
    game::clear_defense_lock(defender);
    const bool ok = game::start_dodge(defender);
    if (ok && !perfect) {
        const double start = ue::get_double(defender, STR("DefensiveMoveImmunityStartTime"));
        ue::set_double(defender, STR("DefensiveMoveImmunityStartTime"), start - game::parry_immune_duration(defender) - 0.05);
    }
    return ok;
}

// Réglage initial du scénario (tour 1) : PV, bouclier ou mort d'un héros. Chaque instance du test l'applique de la même
// façon au même moment (après le contrôle du tour 1) : la simulation reste identique partout.
void apply_setup()
{
    if (!g.sc.setup.is_object()) return;
    for (UObject* h : game::players()) {
        const json::Value& cfg = g.sc.setup[game::hardcoded_name(h)];
        if (!cfg.is_object()) continue;
        UObject* st = game::stats(h);
        if (cfg["hp"].is_number()) ue::set_double(st, STR("CurrentHP"), cfg["hp"].as_number());
        if (cfg["shield"].is_number()) {
            ue::Call c(st, STR("SetCurrentShieldPoints"));
            if (c) c.set_int(STR("NewValue"), cfg["shield"].as_int()).set_string(STR("DebugReason"), STR("E33Coop test setup")).invoke();
        }
        if (cfg["dead"].as_bool(false)) {
            ue::set_double(st, STR("CurrentHP"), 0);
            ue::Call c(st, STR("SetDead"));
            if (c) c.invoke();
        }
        log().write("tr_setup", JsonObj().add("hero", game::hardcoded_name(h)).raw("cfg", "{}").add("hp", ue::get_double(st, STR("CurrentHP")))
                                     .add("shield", ue::get_int(st, STR("CurrentShieldPoints"))).add("dead", game::is_dead(h)), g.turn);
    }
}

// Pictos donnés à un héros, une seule fois par combat : juste après l'équipement posé par le jeu (les effets de début de
// combat partent alors normalement), sinon au tour 1. Même liste, même ordre, même moment sur chaque instance.
void give_pictos(UObject* hero, const char* when)
{
    static std::set<UObject*> done;
    static UObject* battle = nullptr;
    UObject* st = game::stats(hero);
    const auto it = hero ? g.sc.pictos.find(game::hardcoded_name(hero)) : g.sc.pictos.end();
    if (it == g.sc.pictos.end() || !st || !ue::get_object(st, STR("BattleBuffComponent"))) return;
    if (battle != game::battle_manager()) { battle = game::battle_manager(); done.clear(); }
    if (!done.insert(st).second) return;
    const int known = game::find_picto_classes();
    // By the class, or by the name that the game's table of effects has for it.
    auto class_of = [rows = game::passive_rows()](const std::string& name) {
        auto low = [](std::string s) { for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c))); return s; };
        for (const auto& r : rows) if (!r.cls.empty() && low(r.id) == low(name)) return r.cls;
        return "BP_LU_" + name + "_C";
    };
    std::string classes;
    int ok = 0;
    std::string failed;
    std::set<std::string> have;   // déjà donnés par le mod (pictos de l'hôte, chez le client)
    for (auto& b : game::buffs(st)) have.insert(b.cls);
    for (const auto& name : it->second) {
        std::string err;
        const std::string cls = class_of(name);
        if (it->second.size() < 12) classes += (classes.empty() ? "" : " ") + cls;
        if (have.count(cls)) { ++ok; continue; }
        // 9999 tours, comme le jeu : avec 0, permanent ou pas, ils partaient tous à la fin du premier tour du héros (2026-12-28).
        if (game::add_buff(st, cls, 1, 9999, true, err)) ++ok;
        else failed += (failed.empty() ? "" : " ; ") + name + ": " + err;
    }
    g.metrics["pictos_given"] += ok;
    g.metrics["pictos_not_given"] += static_cast<int>(it->second.size()) - ok;
    log().write("tr_pictos", JsonObj().add("hero", it->first).add("when", when).add("known", known).add("wanted", static_cast<int64_t>(it->second.size()))
                                 .add("given", ok).add("active", static_cast<int64_t>(game::buffs(st).size())).add("failed", failed).add("classes", classes), g.turn);
}

// Carte de tutoriel (premier effet de statut jamais vu par la save…) : elle attend un appui et bloque le combat du test.
// Fermée comme par un joueur (game::close_card_key).
void tick_tutorial_card()
{
    static double since = -1, tried_at = -1;
    static int tries = 0, seen = 0;
    static double hold = 0;
    if (g.frame % 15 != 0) return;
    UObject* card = game::tutorial_card();
    g.card_open = card != nullptr;
    if (!card) { since = tried_at = -1; tries = 0; return; }
    if (since < 0) {
        since = g.t;
        hold = 1.0;
        ++seen;
        for (auto& [n, sec] : g.sc.tutorial_hold) if (n == seen) hold = sec;
        log().write("tr_tutorial_open", JsonObj().add("n", seen).add("hold_s", hold), g.turn);
    }
    if (g.t - since < hold || (tried_at >= 0 && g.t - tried_at < 0.6) || tries >= 40) return;
    tried_at = g.t;
    ++tries;
    const std::string key = game::close_card_key(tries);
    ++g.metrics["tutorial_cards_closed"];
    log().write("tr_tutorial_card", JsonObj().add("key", key).add("try", tries).add("shown_s", g.t - since), g.turn);
}

UObject* unit_by_key(const std::string& key)   // "H2" : héros de l'emplacement 2, "E0" : ennemi ; "Lune": that hero, wherever they stand
{
    for (UObject* h : game::players()) if (key.size() > 2 && game::hardcoded_name(h) == key) return h;
    return key.size() < 2 ? nullptr : game::find_unit(key[0] == 'H', std::atoi(key.c_str() + 1));
}

// "wait": true: not on a dead unit, and a status is only removed or changed once it is there, on another hero's turn than its own.
bool status_ready(const Scenario::Status& k, UObject* actor)
{
    if (!k.wait) return true;
    UObject* u = unit_by_key(k.unit);
    if (!u || game::is_dead_fast(u)) return false;
    if (k.what == "add") return true;
    if (u == actor) return false;
    for (auto& b : game::buffs(game::stats(u))) if (b.cls == "BP_BattleBuff_" + k.buff + "_C") return true;
    return false;
}

void apply_status(const Scenario::Status& k)
{
    UObject* st = game::stats(unit_by_key(k.unit));
    const std::string cls = "BP_BattleBuff_" + k.buff + "_C";
    UObject* source = game::stats(unit_by_key(k.source));
    bool ok = st != nullptr;
    std::string err;
    int touched = 0;
    if (ok && k.what == "add") {
        // Class not loaded yet: the folder it was seen in (host states in the logs of 2026-12-28 and 29).
        static const std::map<std::string, std::string> dirs = {
            {"Burn", "GenericBuff/"}, {"Marked", "GenericBuff/"}, {"Slow", "ParentClasses/"}, {"Inverted", ""},
            {"Powerless", "StatsBuffs/"}, {"Defenseless", "StatsBuffs/"}, {"Defense15", "StatsBuffs/"}};
        if (auto it = dirs.find(k.buff); it != dirs.end())
            game::note_class_path(cls, "/Game/Gameplay/Buffs/" + it->second + "BP_BattleBuff_" + k.buff + "." + cls);
        ok = game::add_buff(st, cls, k.stacks, k.turns, false, err, source);
        touched = ok ? 1 : 0;
    } else if (ok) {
        for (auto& b : game::buffs(st)) {
            if (b.cls != cls) continue;
            ++touched;
            if (k.what == "remove") { ok = game::remove_buff(st, b.instance) && ok; continue; }
            ue::set_int(b.instance, STR("StackCount"), k.stacks);
            ue::set_int(b.instance, STR("TurnDuration"), k.turns);
            if (source) game::set_buff_source(b.instance, source);
            break;
        }
        ok = ok && touched > 0;
    }
    ++g.metrics[ok ? "statuses_set" : "statuses_not_set"];
    log().write("tr_status", JsonObj().add("do", k.what).add("unit", k.unit).add("buff", cls).add("stacks", k.stacks).add("turns", k.turns).add("source", k.source)
                                 .add("touched", touched).add("ok", ok).add("err", err), g.turn);
}

// heal_enemies : PV remis au plafond du test, au début de chaque tour et, si le jeu les a ramenés près du vrai maximum en cours de
// tour, juste avant un coup. Écrit la perte depuis la dernière remise : la force des coups, comparable d'un côté à l'autre.
void heal_enemy(UObject* e, bool turn_start)
{
    if (!g.sc.heal_enemies || g.phase != Phase::Battle || !e || game::is_player(e) || game::is_dead_fast(e)) return;
    if (g.may_die.count(game::spot(e))) return;
    UObject* st = game::stats(e);
    double times = std::max(1.0, g.sc.enemy_hp_x);
    for (const auto& h : g.sc.hold_hp) {
        if (g.turn < h.turn || game::char_class(e).find(h.enemy) == std::string::npos) continue;
        if (!turn_start) return;
        times = h.pct / 100.0;   // the last one that has begun counts
    }
    const double want = game::max_hp(e) * times, hp = ue::get_double(st, STR("CurrentHP"));
    if (want <= 0 || (!turn_start && hp >= want * 0.5)) return;
    if (hp != want) log().write("tr_enemy_heal", JsonObj().add("enemy", game::char_class(e)).add("spot", game::spot(e)).add("turn_start", turn_start)
                                                     .add("hp", hp).add("to", want).add("lost", want - hp), g.turn);
    ue::set_double(st, STR("CurrentHP"), want);
}

// break_after : un ennemi n'est brisé qu'après ce nombre de tours joués sans être étourdi (compté depuis le début, puis depuis chaque
// bris). Avant : jauge ramenée à zéro au début de chaque tour et juste avant que le jeu essaie de le briser. Ensuite le jeu décide.
void hold_break_bar(UObject* e, bool own_turn)
{
    if (g.sc.break_after <= 0 || g.phase != Phase::Battle || !e || game::is_player(e) || game::is_dead_fast(e) || game::spot(e) == g.may_break) return;
    UObject* st = game::stats(e);
    int& played = g.enemy_free_turns[game::spot(e)];
    if (ue::get_bool(st, STR("IsStun"))) {
        if (played > 0) log().write("tr_enemy_broken", JsonObj().add("enemy", game::char_class(e)).add("after_turns", played), g.turn);
        played = 0;
        return;
    }
    if (own_turn) ++played;
    const int64_t cur = ue::get_int(st, STR("StunBreakBarCurrent")), max = ue::get_int(st, STR("StunBreakBarMax"));
    if (own_turn) log().write("tr_break_bar", JsonObj().add("enemy", game::char_class(e)).add("bar", cur).add("max", max).add("free_turns", played), g.turn);
    if (played < g.sc.break_after && cur > 0) ue::set_int(st, STR("StunBreakBarCurrent"), 0);
}

void raise_hero(UObject* h, UObject* by);

// hero_low : voir Scenario. Fait par le test, au même tour et de la même façon sur chaque instance, après l'instantané du tour.
void apply_hero_low(UObject* actor)
{
    if (g.sc.hero_low.empty()) return;
    std::vector<UObject*> alive, dead;
    for (UObject* h : game::players()) (game::is_dead_fast(h) ? dead : alive).push_back(h);
    for (UObject* h : alive) g.dead_since.erase(game::spot(h));
    for (UObject* h : dead) g.dead_since.emplace(game::spot(h), g.turn);
    if (game::is_player(actor)) {
        for (UObject* h : dead) {
            if (g.turn - g.dead_since[game::spot(h)] < 3) continue;
            g.dead_since.erase(game::spot(h));
            raise_hero(h, actor);
        }
        return;
    }
    const auto& [name, pct] = g.sc.hero_low[static_cast<size_t>(std::max(1, g.plan_turns) - 1) % g.sc.hero_low.size()];
    g.low_turn = !g.moves_turn && !name.empty();
    g.low_hero = g.low_turn && dead.empty() ? name : "";
    for (UObject* h : alive) {
        const bool low = game::hardcoded_name(h) == g.low_hero;
        UObject* st = game::stats(h);
        const double hp = std::max(1.0, std::floor(game::max_hp(h) * (low ? pct : 100.0) / 100.0));
        ue::set_double(st, STR("CurrentHP"), hp);
        if (!low) continue;
        ue::Call c(st, STR("SetCurrentShieldPoints"));
        if (c) c.set_int(STR("NewValue"), 0).set_string(STR("DebugReason"), STR("E33Coop test")).invoke();
        log().write("tr_low", JsonObj().add("hero", g.low_hero).add("hp", hp).add("enemy_turn", g.enemy_turns), g.turn);
    }
    if (g.sc.part_flip > 0 && !g.part_flipped && g.turn >= g.sc.part_flip) {
        g.part_flipped = true;
        log().write("tr_part_flip", JsonObj().add("part", coop::flip_aim_part()), g.turn);
    }
}

UObject* hero_part(UObject* hero, const char* part)
{
    for (UObject* c : ue::get_object_array(hero, STR("BlueprintCreatedComponents")))
        if (c && game::char_class(c).find(part) != std::string::npos) return c;
    return nullptr;
}

void raise_hero(UObject* h, UObject* by)
{
    // SourceCharacter : composant de statistiques, pas l'acteur. Avec l'acteur, le jeu plante (OnCharacterRevived, 2026-12-29).
    ue::Call c(game::stats(h), STR("Resurrect"));
    if (c) c.set_double(STR("HP Amount"), std::max(1.0, std::floor(game::max_hp(h) / 2))).set_object(STR("SourceCharacter"), game::stats(by)).invoke();
    log().write("tr_raise", JsonObj().add("hero", game::hardcoded_name(h)).add("ok", static_cast<bool>(c)), g.turn);
}

void prep_health(const json::Value& hp)
{
    for (const auto& [name, pct] : hp.obj)
        for (UObject* h : game::players()) {
            if (game::hardcoded_name(h) != name || game::is_dead_fast(h)) continue;
            const double v = std::max(1.0, std::floor(game::max_hp(h) * pct.as_number(100) / 100.0));
            ue::set_double(game::stats(h), STR("CurrentHP"), v);
            log().write("tr_low", JsonObj().add("hero", name).add("hp", v).add("enemy_turn", g.enemy_turns), g.turn);
        }
}

void prep_stance(int want)
{
    for (UObject* h : game::players()) {
        UObject* c = game::is_dead_fast(h) ? nullptr : hero_part(h, "StanceMechanic");
        if (!c) continue;
        const int64_t before = ue::get_int(c, STR("CurrentStance"), -1);
        ue::Call sw(c, STR("SwitchStance"));
        if (sw && before != want) sw.set_int(STR("Stance"), want).set_bool(STR("ResetToNoStanceIfSameStance"), false).set_bool(STR("ShouldPlayVFX"), true).invoke();
        const int64_t after = ue::get_int(c, STR("CurrentStance"), -1);
        log().write("tr_stance", JsonObj().add("want", want).add("before", before).add("after", after).add("ok", after == want), g.turn);
    }
}

void prep_status(const json::Value& k)
{
    const std::string unit = k["unit"].as_string("E0"), cls = "BP_BattleBuff_" + k["buff"].as_string("") + "_C";
    UObject* source = game::stats(unit_by_key(k["source"].as_string("")));
    const int stacks = static_cast<int>(k["stacks"].as_int(1)), turns = static_cast<int>(k["turns"].as_int(3));
    const bool one_by_one = cls.find("Foretell") != std::string::npos;   // as the game does
    std::vector<UObject*> units;
    if (unit == "E*") units = game::enemies();
    else if (unit == "H*") units = game::players();
    else units = {unit_by_key(unit)};
    game::find_status_classes();
    for (UObject* u : units) {
        if (!u || game::is_dead_fast(u)) continue;
        UObject* st = game::stats(u);
        std::string err;
        bool ok = true;
        for (int i = 0; ok && i < (one_by_one ? stacks : 1); ++i) {
            UObject* made = nullptr;
            ok = game::add_buff(st, cls, one_by_one ? 1 : stacks, turns, false, err, source, &made, true);
            if (ok && source && made) game::set_buff_source(made, source);
        }
        int now = 0;
        for (const auto& b : game::buffs(st)) if (b.cls == cls) now += std::max(1, b.stacks);
        log().write("tr_status", JsonObj().add("do", "add").add("unit", game::char_class(u)).add("buff", cls).add("stacks", stacks).add("turns", turns).add("source", k["source"].as_string(""))
                                     .add("now", now).add("ok", ok).add("err", err), g.turn);
    }
}

// "spoil": see Scenario. After this turn's comparison with the host, so it's seen at the start of the next one.
void apply_spoil(const std::string& hero, int n)
{
    for (size_t i = 0; i < g.sc.spoil.size(); ++i) {
        const json::Value& k = g.sc.spoil[i];
        if (k["hero"].as_string("") != hero || k["n"].as_int(0) != n) continue;
        const std::string unit = k["unit"].as_string("");
        UObject* u = unit_by_key(unit);
        if (const std::string status = k["remove"].as_string(""); !status.empty()) {
            bool ok = false;
            int had = 0;
            UObject* one = nullptr;
            if (u) for (const auto& b : game::buffs(game::stats(u))) if (b.cls == "BP_BattleBuff_" + status + "_C") { ++had; one = b.instance; }
            if (one) ok = game::remove_buff(game::stats(u), one);
            log().write("tr_spoil", JsonObj().add("unit", unit).add("field", status).add("before", had).add("wanted", had - 1).add("ok", ok), g.turn);
            continue;
        }
        auto value = [](const std::vector<std::pair<std::string, int64_t>>& list, const std::string& name) { for (const auto& [f, v] : list) if (f == name) return v; return int64_t{0}; };
        const auto before = hero_skills::shared_fields(u);
        auto wanted = before;
        for (const auto& [name, v] : k["fields"].obj) {
            std::erase_if(wanted, [&](const auto& x) { return x.first == name; });
            if (v.as_int(0)) wanted.emplace_back(name, v.as_int(0));
        }
        hero_skills::set_shared(u, wanted);
        const auto after = hero_skills::shared_fields(u);
        for (const auto& [name, v] : k["fields"].obj)
            log().write("tr_spoil", JsonObj().add("unit", unit).add("field", name).add("before", value(before, name)).add("wanted", v.as_int(0))
                                        .add("ok", value(after, name) == v.as_int(0) && value(before, name) != v.as_int(0)), g.turn);
    }
}

// "prep": see Scenario.
void apply_prep(UObject* actor, bool counter)
{
    if (!g.sc.prep.is_object() || counter) return;
    game::ModCall mod;
    for (UObject* u : game::enemies()) {   // which statuses stay, turn by turn
        std::string all;
        for (const auto& b : game::buffs(game::stats(u))) if (!game::is_helper_buff(b)) all += (all.empty() ? "" : " ") + b.cls + ":" + std::to_string(b.stacks) + ":" + std::to_string(b.turns);
        log().write("tr_buffs", JsonObj().add("enemy", game::hardcoded_name(u)).add("spot", game::spot(u)).add("buffs", all).add("skips", ue::get_int(game::stats(u), STR("TurnSkipRefCount"), -1)), g.turn);
    }
    if (!game::is_player(actor)) {
        if (!g.then.is_object() && g.sc.prep["start"].is_object()) g.then = g.sc.prep["start"];
        ++g.then_turns;
        if (g.then["stance"].is_number()) prep_stance(static_cast<int>(g.then["stance"].as_int()));
        prep_health(g.then["hp"]);
        for (UObject* h : game::players()) {
            if (game::is_dead_fast(h)) continue;
            if (g.then["ap"].is_number()) {
                ue::Call c(game::stats(h), STR("SetAP"));
                if (c) c.set_int(STR("NewAP"), g.then["ap"].as_int()).invoke();
            }
            if (const json::Value& n = g.then["shields"][game::hardcoded_name(h)]; n.is_number()) {
                ue::Call c(game::stats(h), STR("SetCurrentShieldPoints"));
                if (c) c.set_int(STR("NewValue"), n.as_int()).set_string(STR("DebugReason"), STR("E33Coop test")).invoke();
            }
        }
        return;
    }
    const std::string hero = game::hardcoded_name(actor);
    const int n = g.hero_turns[hero]++;
    const json::Value& e = g.sc.prep[hero][static_cast<size_t>(n)];
    log().write("tr_prep", JsonObj().add("hero", hero).add("n", n + 1).add("has", e.is_object()), g.turn);
    apply_spoil(hero, n + 1);
    if (!e.is_object()) return;
    if (e["ap"].is_number()) {
        ue::Call c(game::stats(actor), STR("SetAP"));
        if (c) c.set_int(STR("NewAP"), e["ap"].as_int()).invoke();
    }
    g.may_break = e["break"].is_number() ? static_cast<int>(e["break"].as_int()) : -1;
    if (e["raise"].as_bool(false)) for (UObject* h : game::players()) if (game::is_dead_fast(h)) raise_hero(h, actor);
    for (size_t i = 0; i < e["clear"].size(); ++i) {
        const std::string cls = "BP_BattleBuff_" + e["clear"][i].as_string("") + "_C";
        for (UObject* u : game::enemies())
            for (int round = 0; round < 40; ++round) {   // the list is read anew each time: one that goes may take others with it
                UObject* one = nullptr;
                for (const auto& b : game::buffs(game::stats(u))) if (b.cls == cls) { one = b.instance; break; }
                if (!one || !game::remove_buff(game::stats(u), one)) break;
            }
    }
    for (size_t i = 0; i < e["statuses"].size(); ++i) prep_status(e["statuses"][i]);
    for (size_t i = 0; i < e["freeze"].size(); ++i) frost::test_freeze(unit_by_key(e["freeze"][i].as_string("")));
    for (size_t i = 0; i < e["shock"].size(); ++i) shock::test_shock(unit_by_key(e["shock"][i].as_string("")));
    if (e["stance"].is_number()) prep_stance(static_cast<int>(e["stance"].as_int()));
    if (e["parries"].is_number()) hero_skills::test_set_parries(static_cast<int>(e["parries"].as_int()));
    for (size_t i = 0; i < e["cards"].size(); ++i) {
        std::string info;
        const bool ok = game::add_card(hero_part(actor, "UniqueMechanic_Foretell"), e["cards"][i].as_string("Sun"), info);
        log().write("tr_card", JsonObj().add("card", e["cards"][i].as_string("Sun")).add("ok", ok).add("info", info), g.turn);
    }
    if (e["break"].is_number())
        if (UObject* u = game::find_unit(false, g.may_break); u && !game::is_dead_fast(u))
            ue::set_int(game::stats(u), STR("StunBreakBarCurrent"), ue::get_int(game::stats(u), STR("StunBreakBarMax")));
    if (e["kill"].is_number())
        if (UObject* u = game::find_unit(false, static_cast<int>(e["kill"].as_int())); u && !game::is_dead_fast(u)) {
            g.may_die.insert(game::spot(u));
            ue::set_double(game::stats(u), STR("CurrentHP"), 1);
        }
    if (const std::string down = e["down"].as_string(""); !down.empty())
        for (UObject* h : game::players())
            if (game::hardcoded_name(h) == down && !game::is_dead_fast(h)) {
                const bool ok = game::kill_unit(h);
                log().write("tr_down", JsonObj().add("hero", down).add("ok", ok).add("dead", game::is_dead(h)), g.turn);
            }
    prep_health(e["hp"]);
    if (e["then"].is_object()) { g.then = e["then"]; g.then_turns = 0; }
}

bool prep_done()
{
    if (!g.sc.done.is_object() || g.sc.done.size() == 0) return false;
    for (const auto& [hero, n] : g.sc.done.obj) if (g.hero_turns[hero] <= n.as_int(0)) return false;
    return true;
}

// Début de chaque tour : combat prolongé sur des phases choisies. Même calcul au même tour à chaque run.
void apply_sustain(UObject* actor)
{
    for (auto& k : g.sc.gives) {
        if (k.done || g.turn < k.turn) continue;
        k.done = true;
        std::stringstream keys(k.keys);
        std::string one, how;
        while (std::getline(keys, one, ',')) how += one + (hero_menu::press(one) ? "+ " : "- ");
        log().write("tr_give", JsonObj().add("keys", how), g.turn);
    }
    // Au tour d'un héros : l'écart est corrigé au début du tour suivant ; pendant un tour ennemi, les cibles différeraient déjà.
    for (auto& k : g.sc.kicks) {
        if (k.done || g.turn < k.turn || !game::is_player(actor) || game::spot(actor) == k.spot) continue;
        k.done = true;
        std::string how, cls;
        UObject* h = game::find_unit(true, k.spot);
        const bool ok = k.back ? game::reintegrate_hero(k.spot, cls, how) : game::kick_hero(h, how);
        log().write("tr_kick", JsonObj().add("spot", k.spot).add("back", k.back).add("ok", ok).add("how", how), g.turn);
        break;   // un seul par tour
    }
    if (game::is_player(actor))
        for (auto& k : g.sc.statuses)
            if (!k.done && g.turn >= k.turn && status_ready(k, actor)) { k.done = true; apply_status(k); }
    for (UObject* e : game::enemies()) { heal_enemy(e, true); hold_break_bar(e, e == actor); }
    apply_hero_low(actor);
    if (g.sc.immortal_heroes) {
        for (UObject* h : game::players()) {
            UObject* st = game::stats(h);
            const double max = game::max_hp(h);
            if (max > 0 && !ue::get_bool(h, STR("Dead?"))) ue::set_double(st, STR("CurrentHP"), g.sc.hero_hp > 0 ? g.sc.hero_hp : max);
            if (g.turn == 1) log().write("tr_immortal", JsonObj().add("hero", game::hardcoded_name(h)).add("max_hp", max), g.turn);
        }
    }
    if (g.sc.hero_ap > 0)
        for (UObject* h : game::players()) {
            ue::Call c(game::stats(h), STR("SetAP"));
            if (c && !game::is_dead_fast(h)) c.set_int(STR("NewAP"), static_cast<int64_t>(g.sc.hero_ap)).invoke();
        }
    if (!g.sc.lune_stains.empty() && game::is_player(actor) && game::hardcoded_name(actor) == "Lune") {
        int made = 0;
        game::ModCall mod;
        if (!g.sc.light_down.empty() && (g.sc.lune_stains.front() == std::vector<int>{7, 7, 7, 7} || g.sc.lune_stains.front() == std::vector<int>{4, 4, 4}))
            for (UObject* h : game::players()) {
                if (game::hardcoded_name(h) != g.sc.light_down || game::is_dead_fast(h)) continue;
                ue::set_double(game::stats(h), STR("CurrentHP"), 0);
                ue::Call c(game::stats(h), STR("SetDead"));
                if (c) c.invoke();
                log().write("tr_light_down", JsonObj().add("hero", g.sc.light_down).add("dead", game::is_dead(h)), g.turn);
            }
        for (UObject* c : ue::get_object_array(actor, STR("BlueprintCreatedComponents"))) {
            if (!c || game::char_class(c).find("StainHolder") == std::string::npos) continue;
            for (int type : g.sc.lune_stains.front()) {
                ue::Call add(c, STR("CreateStainByType"));
                if (add) { add.set_int(STR("StainType"), type).set_bool(STR("PlayAnim"), true).set_int(STR("Reason"), 0).invoke(); ++made; }
            }
        }
        log().write("tr_lune_stains", JsonObj().add("made", made), g.turn);
        g.sc.lune_stains.erase(g.sc.lune_stains.begin());
    }
    if (!g.sc.full_charge.empty() && game::is_player(actor) && game::hardcoded_name(actor) == "Frey" && !ue::get_bool(game::battle_manager(), STR("HasActiveCounterAttack")) && g.sc.full_charge.count(++g.gustave_turns)) {
        game::ModCall mod;
        for (UObject* c : ue::get_object_array(actor, STR("BlueprintCreatedComponents"))) {
            if (!c || game::char_class(c).find("UniqueMechanic_Charge") == std::string::npos) continue;
            const int64_t most = ue::get_int(c, STR("MaxChargeCount"));
            for (int64_t i = ue::get_int(c, STR("ChargeCount")); i < most; ++i) { ue::Call add(c, STR("AddCharge")); if (add) add.invoke(); }
            log().write("tr_full_charge", JsonObj().add("charges", ue::get_int(c, STR("ChargeCount"))).add("most", most).add("ok", hero_skills::full_charge(actor)), g.turn);
        }
    }
    if (!g.sc.fill_break.empty() && game::is_player(actor) && game::hardcoded_name(actor) == g.sc.fill_break)
        for (UObject* e : game::enemies()) {
            UObject* st = game::stats(e);
            if (!game::is_dead_fast(e) && !ue::get_bool(st, STR("IsStun"))) ue::set_int(st, STR("StunBreakBarCurrent"), ue::get_int(st, STR("StunBreakBarMax")));
        }
    for (const auto& [turn, pct] : g.sc.enemy_hp) {
        if (turn != g.turn) continue;
        for (UObject* e : game::enemies()) {
            if (game::is_dead_fast(e)) continue;
            UObject* st = game::stats(e);
            const double before = ue::get_double(st, STR("CurrentHP")), want = std::max(1.0, game::max_hp(e) * pct / 100.0);
            if (want < before) ue::set_double(st, STR("CurrentHP"), want);
            log().write("tr_enemy_hp", JsonObj().add("enemy", game::char_class(e)).add("pct", pct).add("before", before)
                                             .add("after", ue::get_double(st, STR("CurrentHP"))), g.turn);
        }
    }
    for (const auto& es : g.sc.enemy_set) {
        if (es.turn != g.turn) continue;
        for (UObject* e : game::enemies()) {
            if (game::is_dead_fast(e)) continue;
            int failed = 0;
            const int fixed = game::set_enemy_fields(e, es.fields, failed);
            std::string err;
            const bool buffed = es.buff.empty() || game::add_buff(game::stats(e), es.buff, 1, 0, true, err);
            log().write("tr_enemy_set", JsonObj().add("enemy", game::char_class(e)).add("fixed", fixed).add("failed", failed)
                                              .add("buff", es.buff).add("buff_ok", buffed).add("err", err), g.turn);
        }
    }
}

// --- Hooks -----------------------------------------------------------------------------

// --- Entrées d'ici pendant le tour d'un autre joueur (spam_local_input) ------------------------

// Fenêtre du jeu (UnrealWindow de ce processus).
HWND game_window()
{
    static HWND cached = nullptr;
    if (cached && IsWindow(cached)) return cached;
    struct Ctx { DWORD pid; HWND found; } ctx{GetCurrentProcessId(), nullptr};
    EnumWindows([](HWND h, LPARAM lp) -> BOOL {
        auto* c = reinterpret_cast<Ctx*>(lp);
        DWORD pid = 0;
        GetWindowThreadProcessId(h, &pid);
        wchar_t cls[64]{};
        GetClassNameW(h, cls, 64);
        if (pid == c->pid && std::wstring(cls) == L"UnrealWindow" && IsWindowVisible(h)) { c->found = h; return FALSE; }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&ctx));
    cached = ctx.found;
    return cached;
}

// Une entrée : touche (vk) ou clic (position relative dans la zone client).
struct Inject { int kind; unsigned vk; double fx, fy; };   // kind : 1 touche, 2 clic gauche, 3 clic droit

// Touches de menu de combat (flèches, validation, Espace, roue F/E/Z/A et leurs places QWERTY, compétences 1-3, retour) et
// clics sur la roue (gauche du héros), sur l'ennemi, sur la liste et clic droit (retour). Pas Échap ni Tab (menus du jeu).
const std::vector<Inject>& spam_plan()
{
    static const std::vector<Inject> plan = {
        {1, VK_LEFT, 0, 0}, {1, VK_RETURN, 0, 0}, {2, 0, 0.30, 0.62}, {1, 'E', 0, 0}, {1, VK_RIGHT, 0, 0}, {1, VK_SPACE, 0, 0},
        {1, 'F', 0, 0}, {2, 0, 0.47, 0.40}, {1, VK_UP, 0, 0}, {1, 'Z', 0, 0}, {1, VK_DOWN, 0, 0}, {2, 0, 0.29, 0.58},
        {1, 'W', 0, 0}, {1, 'A', 0, 0}, {1, 'Q', 0, 0}, {3, 0, 0.50, 0.50}, {1, '1', 0, 0}, {1, '2', 0, 0}, {1, '3', 0, 0},
        {2, 0, 0.31, 0.70}, {1, 'R', 0, 0}, {1, VK_BACK, 0, 0}, {2, 0, 0.80, 0.60}, {1, VK_RETURN, 0, 0},
    };
    return plan;
}

bool extended_key(unsigned vk) { return vk == VK_LEFT || vk == VK_RIGHT || vk == VK_UP || vk == VK_DOWN; }

// Vraies entrées Windows : SendInput quand le jeu est au premier plan (chemin du clavier et de la souris réels), sinon
// messages postés à sa fenêtre (jamais d'entrée envoyée à une autre application).
void send_key(HWND w, unsigned vk, bool up)
{
    const UINT sc = MapVirtualKeyW(vk, MAPVK_VK_TO_VSC);
    if (GetForegroundWindow() == w) {
        INPUT in{};
        in.type = INPUT_KEYBOARD;
        in.ki.wVk = static_cast<WORD>(vk);
        in.ki.wScan = static_cast<WORD>(sc);
        in.ki.dwFlags = (extended_key(vk) ? KEYEVENTF_EXTENDEDKEY : 0) | (up ? KEYEVENTF_KEYUP : 0);
        SendInput(1, &in, sizeof in);
        return;
    }
    LPARAM lp = 1 | (static_cast<LPARAM>(sc) << 16) | (extended_key(vk) ? (1 << 24) : 0);
    if (up) lp |= (static_cast<LPARAM>(1) << 30) | (static_cast<LPARAM>(1) << 31);
    PostMessageW(w, up ? WM_KEYUP : WM_KEYDOWN, vk, lp);
}

void send_click(HWND w, double fx, double fy, bool right, bool up)
{
    RECT rc{};
    GetClientRect(w, &rc);
    POINT p{static_cast<LONG>(fx * rc.right), static_cast<LONG>(fy * rc.bottom)};
    if (GetForegroundWindow() == w) {
        if (!up) { POINT sp = p; ClientToScreen(w, &sp); SetCursorPos(sp.x, sp.y); }
        INPUT in{};
        in.type = INPUT_MOUSE;
        in.mi.dwFlags = right ? (up ? MOUSEEVENTF_RIGHTUP : MOUSEEVENTF_RIGHTDOWN) : (up ? MOUSEEVENTF_LEFTUP : MOUSEEVENTF_LEFTDOWN);
        SendInput(1, &in, sizeof in);
        return;
    }
    const LPARAM lp = MAKELPARAM(p.x, p.y);
    if (!up) PostMessageW(w, WM_MOUSEMOVE, 0, lp);
    PostMessageW(w, right ? (up ? WM_RBUTTONUP : WM_RBUTTONDOWN) : (up ? WM_LBUTTONUP : WM_LBUTTONDOWN), up ? 0 : (right ? MK_RBUTTON : MK_LBUTTON), lp);
}

void input_leak(const std::string& what)
{
    ++g.metrics["local_input_leaks"];
    ++g.metrics["leak:" + what];
    log().write("tr_input_leak", JsonObj().add("what", what).add("spot", coop::remote_turn_open()), g.turn);
}

// À chaque image en combat : fenêtre d'injection pendant le tour d'un héros d'un autre joueur (1 s après son début, jusqu'à
// l'exécution de son action), une entrée toutes les spam_every_s, relâchée à l'image suivante. Effets surveillés : appels
// de choix d'action non faits par le mod (hooks, voir subscribe), PA du héros, changements de menus non expliqués (miroir).
void tick_spam()
{
    auto& sp = g.spam;
    const int spot = coop::remote_turn_open();
    HWND w = game_window();
    // Relâchement de l'entrée précédente
    if (sp.up_kind && w && g.t >= sp.next - g.sc.spam_every_s * 0.5) {
        if (sp.up_kind == 1) send_key(w, sp.up_vk, true);
        else send_click(w, sp.up_fx, sp.up_fy, sp.up_kind == 3, true);
        sp.up_kind = 0;
    }
    if (spot < 0 || game::pause_menu_visible() || explore::remote_paused()) {
        if (sp.active) { sp.active = false; log().write("tr_spam", JsonObj().add("on", false), g.turn); }
        return;
    }
    if (sp.turn != g.turn) {
        if (sp.up_kind && w) { if (sp.up_kind == 1) send_key(w, sp.up_vk, true); else send_click(w, sp.up_fx, sp.up_fy, sp.up_kind == 3, true); }
        sp = State::Spam{};
        sp.turn = g.turn;
        sp.turn_t = g.t;
    }
    if (g.t - sp.turn_t < 1.0 || !w) return;
    UObject* hero = game::find_unit(true, spot);
    const double ap = ue::get_double(game::stats(hero), STR("CurrentAP"), -1);
    if (!sp.active) {
        sp.active = true;
        sp.drifts0 = coop::counter("menu_drifts");
        ++g.metrics["spam_turns"];
        log().write("tr_spam", JsonObj().add("on", true).add("spot", spot).add("ap", ap).add("foreground", GetForegroundWindow() == w), g.turn);
    }
    // PA : base prise 2 s après le début du tour (gains de PA de début de tour du jeu), reprise à chaque étape d'une visée
    // libre rejouée (ses tirs coûtent des PA). Les choix d'action restent surveillés par les crochets (subscribe).
    const int fa_on = coop::counter("free_aims_replayed"), fa_off = coop::counter("free_aim_replays_ended");
    const int fa = fa_on + fa_off + coop::counter("free_aim_shots_replayed");
    if (fa != sp.fa0) { sp.fa0 = fa; sp.fa_t = g.t; }
    if (g.t - sp.turn_t >= 2.0 && (sp.ap0 < 0 || fa_on > fa_off || g.t - sp.fa_t < 1.0)) sp.ap0 = ap;
    if (!sp.ap_leak && sp.ap0 >= 0 && ap != sp.ap0) { sp.ap_leak = true; input_leak("ap_changed"); }
    if (const int d = coop::counter("menu_drifts"); d > sp.drifts0) { for (int i = sp.drifts0; i < d; ++i) input_leak("menu_drift"); sp.drifts0 = d; }
    if (g.t < sp.next || sp.up_kind) return;
    const auto& plan = spam_plan();
    const Inject in = plan[sp.idx++ % plan.size()];
    if (in.kind == 1) send_key(w, in.vk, false);
    else send_click(w, in.fx, in.fy, in.kind == 3, false);
    sp.up_kind = in.kind;
    sp.up_vk = in.vk;
    sp.up_fx = in.fx;
    sp.up_fy = in.fy;
    sp.next = g.t + g.sc.spam_every_s;
    ++g.metrics["local_inputs_injected"];
}

void subscribe()
{
    using game::path::fn;
    auto& bus = HookBus::get();
    measure::init(bus, g.sc.data);

    // Entrées d'ici pendant le tour d'un autre joueur : tout choix d'action qui ne vient pas du mod est une fuite.
    if (g.sc.spam_local_input) {
        const std::pair<const wchar_t*, const wchar_t*> watched[] = {
            {game::path::BattleMgr, L"SelectAction"}, {game::path::BattleMgr, L"SelectSecondaryAction"},
            {game::path::BattleMgr, L"RequestActionExecution"}, {game::path::BattleMgr, L"OnSelectSkip"}, {game::path::BattleMgr, L"OnSelectFlee"},
            {game::path::BattleMgr, L"OnSelectSkillMenu"}, {game::path::BattleMgr, L"StartFreeAimFromUI"}, {game::path::BattleMgr, L"OnComboPressed"},
            {L"/Game/jRPGTemplate/Blueprints/Components/AC_jRPG_TargetingManager.AC_jRPG_TargetingManager_C:", L"ConfirmTarget"},
            {L"/Game/Gameplay/Battle/Targeting/BP_TargetingGroup.BP_TargetingGroup_C:", L"OnUIAction"},
        };
        for (const auto& [cls, name] : watched) {
            const std::string n = ue::to_utf8(name);
            bus.pre(fn(cls, name), [n](HookCtx&, RC::Unreal::UFunction*) {
                if (g.spam.active && game::mod_call_depth() == 0 && coop::remote_turn_open() >= 0) input_leak(n);
            });
        }
    }

    bus.post(fn(game::path::BattleChar, L"OnTurnStart"), [](HookCtx& ctx, RC::Unreal::UFunction*) {
        // Un client coop peut voir le combat (lancé par le module coop) démarrer avant que le runner ait fini
        // d'attendre le monde : tout début de tour pendant ces attentes fait passer en combat.
        const bool waiting = g.phase == Phase::WaitWorld || g.phase == Phase::Trigger || g.phase == Phase::WaitBattle || g.phase == Phase::Explore;
        if (g.phase != Phase::Battle && !waiting) return;
        if (g.phase == Phase::Explore) {   // combat d'exploration (lancé ici ou par un autre joueur) : on le joue puis on reprend
            const bool caught = g.step < g.sc.explore.size() && g.sc.explore[g.step]["op"].as_string("") == "fight";   // last step: only how it starts counts
            // "encounter":"...": only that fight can be played, and once (a recorded host). A person who walked into another enemy: how it starts is enough.
            const std::string only = g.step < g.sc.explore.size() ? g.sc.explore[g.step]["encounter"].as_string("") : "";
            std::string enc, gid;
            int engage = 0;
            const bool other = !only.empty() && game::battle_params(enc, gid, engage) && (enc != only || g.battles > 0);
            if (other) log().write("tr_other_fight", JsonObj().add("here", enc).add("recorded", only));
            if (g.sc.end_on_battle || caught || other) { finish(true, "battle started"); return; }
            g.battle_from_explore = true;
            g.turn = 0;
            g.enemy_turns = g.plan_turns = 0;
            g.moves_turn = g.low_turn = false;
            g.move = 0;
            g.moves_hit.clear();
            g.enemy_free_turns.clear();
            g.low_hero.clear();
            g.dead_since.clear();
            g.part_shots.clear();
            g.action_index.clear();
            ++g.battles;
            ++g.metrics["explore_battles"];
        }
        if (waiting) set_phase(Phase::Battle);
        UObject* ch = ctx.Context;
        UObject* bm = game::battle_manager();
        const bool counter = ue::get_bool(bm, STR("HasActiveCounterAttack"));
        ++g.turn;
        g.turn_ap = ue::get_double(game::stats(ch), STR("CurrentAP"));
        if (!game::is_player(ch) && !counter) {
            ++g.enemy_turns;
            g.moves_turn = !g.sc.moves.empty() && !g.sc.moves_from.empty() && game::char_class(ch).find(g.sc.moves_from) != std::string::npos;
            if (!g.moves_turn) ++g.plan_turns;
            else {
                const auto& next = g.sc.moves_next;
                if (!next.empty() && std::all_of(next.begin(), next.end(), [](const std::string& h) { return g.moves_hit.count(h) > 0; })) ++g.move;
                g.moves_hit.clear();
                log().write("tr_moves", JsonObj().add("entry", static_cast<int64_t>(g.move % g.sc.moves.size())), g.turn);
            }
        }
        if (g.turn == 1) { log().write("tr_inventory", JsonObj().raw("inventory", game::battle_inventory_json())); apply_setup(); }
        if (g.turn == 1) for (UObject* h : game::players()) give_pictos(h, "turn 1");
        if (g.turn == 1 && !g.sc.add_heroes.empty())
            for (UObject* h : game::players()) {
                double p[3]{};
                game::location(h, p);
                log().write("tr_hero_place", JsonObj().add("hero", game::hardcoded_name(h)).add("spot", game::spot(h)).add("x", p[0]).add("y", p[1]).add("z", p[2]), g.turn);
            }
        apply_sustain(ch);
        measure::on_turn(ch, counter, g.turn);
        if (const auto& m = g.sc.data["show_armor"]; g.turn == 2 && m.is_object()) armor_menu::sample(m["hero"].as_string("Frey"), m["picto"].as_string(""), m["seconds"].as_number(14));
        apply_prep(ch, counter);
        log().write("tr_turn", JsonObj().add("actor", game::char_class(ch)).add("player", game::is_player(ch)).add("counter", counter).raw("state", state_json()), g.turn);
        if (g.done_turn == 0 && prep_done()) {
            g.done_turn = g.turn;
            log().write("tr_done", JsonObj().add("extra", g.sc.done_extra), g.turn);
        }
        if (g.done_turn > 0 && g.turn >= g.done_turn + g.sc.done_extra) { finish(true, "everything planned was played"); return; }
        if (g.turn > g.sc.max_turns) { fail("max_turns exceeded"); return; }
        if (g.sc.pause_at_turn > 0 && g.turn == g.sc.pause_at_turn && g.pause_until < 0) {
            ue::Call c(game::controller(), STR("OpenPauseMenu"));
            if (c) c.invoke();
            g.pause_until = g.t + g.sc.pause_s;
            ++g.metrics["pauses_opened"];
            log().write("tr_pause_open", JsonObj(), g.turn);
        }
        if (game::is_player(ch) && !counter && coop::controls_spot(game::spot(ch))) {
            ++g.player_turns;
            g.pending_actor = ch;
            if (frost::turn_missed()) ++g.action_index[game::hardcoded_name(ch)];   // the action goes with the turn, as in fakepeer
            else if (!g.sc.manual) g.pending_action_at = g.t + g.sc.action_delay_s;
            g.planned_turn = g.turn;
        }
    });

    // Vérification de parade : le contexte est le composant de stats du DÉFENSEUR.
    if (!g.sc.pictos.empty()) {
        // Seulement sur le composant de stats. Une fonction qui n'existe pas (BattleChar:InitBattleGear, avant le 2026-12-29) est
        // recherchée chaque seconde dans tous les objets du jeu : plantage dans cette recherche au tour 14.
        bus.post_first(fn(game::path::Stats, L"InitBattleGear"), [](HookCtx& ctx, RC::Unreal::UFunction*) { give_pictos(ue::component_owner(ctx.Context), "gear"); });
    }
    if (!g.sc.target_hero.empty() || g.sc.prep.is_object())   // after the mod's own draw (same function), so that the draws stay the same on both sides
        bus.post(fn(game::path::Targeting, L"GetRandomAliveHero"), [](HookCtx& ctx, RC::Unreal::UFunction* f) {
            const std::string planned = g.then["target"].as_string("");
            const bool low = g.sc.target_hero == "low";
            if (g.phase != Phase::Battle || (planned.empty() && (g.sc.target_hero.empty() || (!low && g.enemy_turns % 2 == 0))) || !ue::read_out_object(ctx, f, STR("Output"))) return;
            const std::string want = !planned.empty() ? planned : low ? g.low_hero : g.sc.target_hero;
            for (UObject* h : game::players())
                if (game::hardcoded_name(h) == want && !game::is_dead(h)) {
                    ue::write_out_object(ctx, f, STR("Output"), h);
                    log().write("tr_target", JsonObj().add("hero", want).add("enemy_turn", g.enemy_turns), g.turn);
                }
        });
    if (g.sc.unlock_jump)
        bus.post(L"/Game/Gameplay/GlobalVariables/BP_GlobalVariablesFunctionLibrary.BP_GlobalVariablesFunctionLibrary_C:HasUnlockedJump",
                 [](HookCtx& ctx, RC::Unreal::UFunction* f) { ue::write_out_bool(ctx, f, STR("ReturnValue"), true); });
    bus.pre(fn(game::path::Stats, L"TryParryHitFromCharacter"), [](HookCtx& ctx, RC::Unreal::UFunction* f) {
        if (g.phase != Phase::Battle) return;
        UObject* stats = ctx.Context;
        UObject* defender = ue::component_owner(stats);
        if (defender && !game::is_player(defender)) heal_enemy(defender, false);
        if (!defender || !game::is_player(defender)) return;
        if (g.moves_turn) g.moves_hit.insert(game::hardcoded_name(defender));
        // Grey-screen attack: only a gradient counter stops it, so a parry or dodge that fails here is right.
        if (UObject* from = ue::read_param_object(ctx, f, STR("AttackingCharacter")); from && ue::get_bool(from, STR("IsCurrentAttackGradient")))
            log().write("tr_gradient_hit", JsonObj().add("spot", game::spot(defender)).add("hit", coop::hero_hit(game::spot(defender))), g.turn);
        if (!coop::controls_spot(game::spot(defender))) return;   // héros d'un autre joueur
        const std::string decision = defense_decision(ue::read_param_object(ctx, f, STR("AttackingCharacter")), defender);
        g.decision[stats] = decision;
        // Qui reçoit RB (parade à la manette) et E (parade au clavier) au moment du coup : la défense, sinon c'est perdu.
        {
            const std::string rb = game::top_context_for_key("Gamepad_RightShoulder");
            const std::string e = game::top_context_for_key("E");
            ++g.metrics[rb == "IMC_BattleDefense" ? "rb_to_defense" : "rb_elsewhere"];
            ++g.metrics[e == "IMC_BattleDefense" ? "e_to_defense" : "e_elsewhere"];
            log().write("tr_key_owner", JsonObj().add("rb", rb).add("e", e), g.turn);
        }
        bool started = false;
        if (decision == "parry") { ++g.parry_cmd; started = game::start_parry(defender); }
        else if (decision == "dodge" || decision == "perfect_dodge") { ++g.dodge_cmd; started = start_dodge(defender, decision == "perfect_dodge"); }
        else if (decision != "manual") ++g.fail_cmd;   // "manual" : le joueur pare lui-même
        log().write("tr_incoming_hit", JsonObj().add("defender", game::char_class(defender)).add("decision", decision).add("started", started).add("hit", g.hit_index), g.turn);
    });

    bus.post(fn(game::path::Stats, L"TryParryHitFromCharacter"), [](HookCtx& ctx, RC::Unreal::UFunction* f) {
        if (g.phase != Phase::Battle) return;
        UObject* stats = ctx.Context;
        auto it = g.decision.find(stats);
        if (it == g.decision.end()) return;
        const std::string decision = it->second;
        if (decision != "dodge" && decision != "perfect_dodge") g.decision.erase(it);   // esquive : verdict dans TryDodgeHitFromCharacter
        auto verdict = ue::read_out_bool(ctx, f, STR("Successful"));
        if (decision == "manual") {
            if (verdict.value_or(false)) ++g.parry_ok; else ++g.fail_ok;
        } else if (decision == "parry") {
            if (verdict.value_or(false)) ++g.parry_ok;
        } else if (decision == "fail" && !verdict.value_or(false)) {
            ++g.fail_ok;
        }
        log().write("tr_parry_verdict", JsonObj().add("decision", decision).add("verdict", verdict.has_value() ? (*verdict ? "true" : "false") : "?"), g.turn);
    });
    bus.post(fn(game::path::Stats, L"TryDodgeHitFromCharacter"), [](HookCtx& ctx, RC::Unreal::UFunction* f) {
        auto it = g.decision.find(ctx.Context);
        if (it == g.decision.end()) return;
        const std::string decision = it->second;
        g.decision.erase(it);
        const bool ok = ue::read_out_bool(ctx, f, STR("Successful")).value_or(false);
        const bool perfect = ue::read_out_bool(ctx, f, STR("IsPerfectDodge")).value_or(false);
        if (ok && perfect == (decision == "perfect_dodge")) ++g.dodge_ok;
        log().write("tr_dodge_verdict", JsonObj().add("decision", decision).add("ok", ok).add("perfect", perfect), g.turn);
    });

    // Attaques sautables : pas de TryParryHitFromCharacter, le test du saut est dans ReceiveDamageFromObject.
    bus.pre(fn(game::path::Stats, L"TryPerformBreakStun"), [](HookCtx& ctx, RC::Unreal::UFunction*) { hold_break_bar(ue::component_owner(ctx.Context), false); });
    bus.pre(fn(game::path::Stats, L"ReceiveDamageFromObject"), [](HookCtx& ctx, RC::Unreal::UFunction* f) {
        if (g.phase != Phase::Battle) return;
        UObject* defender = ue::component_owner(ctx.Context);
        if (defender && !game::is_player(defender)) heal_enemy(defender, false);
        if (!defender || !game::is_player(defender)) return;
        if (!coop::controls_spot(game::spot(defender))) return;
        UObject* builder = ue::read_param_object(ctx, f, STR("DamageBuilder"));
        if (!game::incoming_attack_jumpable(builder)) return;
        std::string decision = defense_decision(game::damage_source_character(builder), defender);
        bool started = false;
        if (decision == "manual") {}   // le joueur saute lui-même
        else if (decision != "fail") { decision = "jump"; ++g.jump_cmd; started = game::start_jump(defender); }
        else ++g.fail_cmd;
        g.jump_decision[ctx.Context] = decision;
        log().write("tr_incoming_hit", JsonObj().add("defender", game::char_class(defender)).add("decision", decision).add("jumpable", true).add("jump_started", started).add("hit", g.hit_index), g.turn);
    });
    bus.post(fn(game::path::Stats, L"ReceiveDamageFromObject"), [](HookCtx& ctx, RC::Unreal::UFunction* f) {
        auto it = g.jump_decision.find(ctx.Context);
        if (it == g.jump_decision.end()) return;
        const std::string decision = it->second;
        g.jump_decision.erase(it);
        const bool dodged = ue::read_out_bool(ctx, f, STR("DodgeSuccess")).value_or(false);
        if ((decision == "jump" || decision == "manual") && dodged) ++g.jump_ok;
        if (decision == "fail" && !dodged) ++g.fail_ok;
        log().write("tr_jump_verdict", JsonObj().add("decision", decision).add("dodged", dodged), g.turn);
    });

    bus.post(fn(game::path::Stats, L"ReceiveDamage"), [](HookCtx& ctx, RC::Unreal::UFunction*) {
        if (g.phase != Phase::Battle) return;
        UObject* owner = ue::component_owner(ctx.Context);
        if (owner && game::is_player(owner)) ++g.damage_events;
        log().write("tr_damage", JsonObj().add("target", game::char_class(owner)).add("hp_after", ue::get_double(ctx.Context, STR("CurrentHP"), -1)), g.turn);
    });

    // "prep": every hit of a hero with all that the game multiplied it by, each with the game's own reason. For Sciel also what they had at that moment:
    // Suns, Moons, Twilight, and once per turn in Twilight the fields of that status (its bonus has never shown in the mechanic's own field).
    bus.post(fn(game::path::Stats, L"ReceiveDamageFromObject"), [](HookCtx& ctx, RC::Unreal::UFunction* f) {
        if (g.phase != Phase::Battle || !g.sc.prep.is_object()) return;
        UObject* damages = ue::read_out_object(ctx, f, STR("BattleDamages"));
        UObject* by_stats = damages ? ue::get_object(damages, STR("SourceCharacter")) : nullptr;
        UObject* by = by_stats ? ue::component_owner(by_stats) : nullptr;
        UObject* target = ue::component_owner(ctx.Context);
        if (!by || !game::is_player(by) || !target || game::is_player(target)) return;
        auto json_of = [](const reflect::Leaves& leaves) {
            JsonObj o;
            for (const auto& [k, v] : leaves) o.add(k.c_str(), v);
            return o.str();
        };
        const auto* dealt = static_cast<const double*>(ue::out_param_address(ctx, f, STR("DamageDealt")));
        JsonObj o;
        o.add("by", game::hardcoded_name(by)).add("target", game::spot(target)).add("dealt", dealt ? *dealt : -1).add("base", ue::get_double(damages, STR("DamageBaseBeforeTargetHPClamp"), -1))
         .add("critical", ue::get_bool(damages, STR("IsCriticalHit"))).add("input_mult", ue::get_double(damages, STR("InputDamageMultiplier"), -1)).raw("modifiers", json_of(reflect::field(damages, STR("ActiveModifiers"))));
        if (game::hardcoded_name(by) == "Sciel") {
            int sun = 0, moon = 0, twilight = 0;
            UObject* status = nullptr;
            for (const auto& b : game::buffs(by_stats)) {
                if (b.cls == "BP_BattleBuff_Foretell_Charge_Sun_C") sun += std::max(1, b.stacks);
                if (b.cls == "BP_BattleBuff_Foretell_Charge_Moon_C") moon += std::max(1, b.stacks);
                if (b.cls == "BP_BattleBuff_Foretell_Charge_Twilight_C") { twilight += std::max(1, b.stacks); status = b.instance; }
            }
            int foretell = 0;
            for (const auto& b : game::buffs(ctx.Context)) if (b.cls == "BP_BattleBuff_Foretell_C") foretell += std::max(1, b.stacks);
            o.add("sun", sun).add("moon", moon).add("twilight", twilight).add("foretell_after", foretell);
            static uint32_t told = 0;
            if (status && told != g.turn) {
                told = g.turn;
                log().write("tr_twilight_status", JsonObj().raw("fields", json_of(reflect::object_fields(status))), g.turn);
                log().write("tr_twilight_mechanic", JsonObj().raw("fields", json_of(reflect::object_fields(hero_part(by, "UniqueMechanic_Foretell")))), g.turn);
            }
        }
        log().write("tr_hero_hit", o, g.turn);
    });

    // QTE offensifs d'un héros d'ici avec un plan : vrai appui (OnComboPressed) à un instant choisi de la fenêtre.
    // Fenêtre parfaite = dernier quart (GAME-INTERNALS §8.1) : « perfect » à 85 %, « success » à 30 %, « fail » sans appui.
    // L appui part à l image suivante (jusqu à +30 ‰ à 60 i/s) ; au-delà de ~900 ‰, Combo1 porte un coup de plus
    // que l enregistrement (fait à ~880 ‰) : p3_actions_client échouait 3 fois sur 3 le 2026-10-20 avec des appuis à 910 ‰.
    bus.post(fn(game::path::Timeline, L"OnSkillComboWindowStartReached"), [](HookCtx& ctx, RC::Unreal::UFunction*) {
        if (g.phase != Phase::Battle || g.combo_plan.empty()) return;
        UObject* hero = ue::get_object(ctx.Context, STR("BattleCharacter"));
        if (!hero || !game::is_player(hero) || !coop::controls_spot(game::spot(hero))) return;
        const std::string want = g.combo_plan[static_cast<size_t>(g.combo_window++) % g.combo_plan.size()];
        const double dur = ue::get_double(ctx.Context, STR("CurrentWindowEndRealTime")) - ue::get_double(ctx.Context, STR("CurrentWindowStartRealTime"));
        const double frac = want == "perfect" ? 0.85 : want == "success" ? 0.30 : -1;
        if (frac >= 0 && dur > 0) g.presses.push_back(Clock::now() + std::chrono::microseconds(static_cast<int64_t>(dur * frac * 1e6)));
        log().write("tr_combo_window", JsonObj().add("window", g.combo_window).add("want", want).add("duration", dur), g.turn);
    });
    bus.post(fn(game::path::Timeline, L"OnSkillComboWindowEndReached"), [](HookCtx& ctx, RC::Unreal::UFunction*) {
        if (g.phase != Phase::Battle) return;
        UObject* hero = ue::get_object(ctx.Context, STR("BattleCharacter"));
        if (!hero || !game::is_player(hero)) return;
        const bool ok = ue::get_bool(ctx.Context, STR("IsSkillComboSuccessful"));
        const bool perfect = ue::get_bool(ctx.Context, STR("IsSkillComboPerfect"));
        ++g.metrics[perfect ? "combo_perfect" : ok ? "combo_success" : "combo_fail"];
        log().write("tr_combo_result", JsonObj().add("hero", game::hardcoded_name(hero)).add("success", ok).add("perfect", perfect), g.turn);
    });

    bus.post(fn(game::path::BattleChar, L"OnDeath"), [](HookCtx& ctx, RC::Unreal::UFunction*) {
        if (g.phase != Phase::Battle && g.phase != Phase::Ending) return;
        if (game::is_player(ctx.Context)) ++g.metrics["hero_deaths"]; else ++g.metrics["enemy_deaths"];
        log().write("tr_death", JsonObj().add("who", game::char_class(ctx.Context)), g.turn);
    });
    bus.post(fn(game::path::BattleChar, L"OnResurrected"), [](HookCtx& ctx, RC::Unreal::UFunction*) {
        if (g.phase != Phase::Battle) return;
        ++g.metrics["hero_revives"];
        log().write("tr_revive", JsonObj().add("who", game::char_class(ctx.Context)), g.turn);
    });

    for (size_t i = 0; i < g.sc.data["trace"].size(); ++i) {   // full paths of functions whose calls go into the log
        const std::string path = g.sc.data["trace"][i].as_string("");
        bus.pre(ue::from_utf8(path), [name = path.substr(path.find_last_of(':') + 1)](HookCtx&, RC::Unreal::UFunction*) { log().write("tr_call", JsonObj().add("fn", name), g.turn); });
    }

    bus.post(fn(game::path::BattleMgr, L"RollBattleRewards"), [](HookCtx&, RC::Unreal::UFunction*) {
        g.rewards_rolled = true;
        ++g.metrics["rewards_rolled"];
    });

    bus.pre(fn(game::path::BattleMgr, L"StartBattleEndFlow"), [](HookCtx& ctx, RC::Unreal::UFunction* f) {
        if (g.phase != Phase::Battle && g.phase != Phase::WaitBattle) return;
        g.end_result = static_cast<int>(ue::read_param_int(ctx, f, STR("BattleEndResult")).value_or(-1));
        log().write("tr_battle_end", JsonObj().add("result", g.end_result).raw("state", state_json()), g.turn);
        g.end_at = g.t + 3.0;
        set_phase(Phase::Ending);
    });
}

} // namespace

// --- Exploration (phase 4) ------------------------------------------------------------------
// Étapes "explore" d'un scénario, exécutées dans l'ordre :
//   {"do":"wait","s":3} | {"do":"wait","until":"<compteur>","is":">=1","timeout":60}
//   {"do":"wait_world"}                    monde prêt et stable 3 s (après chargement / transition)
//   {"do":"wait_join","players":1}         hôte : clients entrés dans la partie
//   {"do":"move","dir":[1,0],"s":3}        pilote : marche dans une direction (AddMovementInput)
//   {"do":"teleport","pos":[x,y,z],"yaw":0} pilote : pion placé à cette position
//   {"do":"interact","actor":"<préfixe>"}  interaction avec un PNJ / objet (nom d'acteur commençant par)
//   {"do":"choose","index":1}              choix de dialogue (attend que la question soit posée)
//   {"do":"talk","every_s":1.5}            turns the pages of a talk until a question or its end ("watch": only looks, "space_at": auto-play at that line)
//   {"do":"battle","talk":"next"}          waits for a fight; until then the lines go on ("watch": only looks)
//   {"do":"wait_dialogue_end"}
//   {"do":"shot_target","s":8}             a button to shoot at appears beside the hero, is hit once, and the other player's hit on it is waited for (D78)
//   {"do":"scene_pair"}                    the opening with a second player (fakepeer scenes): writes where it is, pauses it, and wants to skip it ("until":"plays": only its start)
//   {"do":"change_map","level":"Level_Camp_Main","spawn":"<tag>"}
//   {"do":"map_exit","match":"<morceau>","how":"walk|call","approach":500,"call_after":10}   vrai passage du jeu (MapTeleportPoint)
//   {"do":"call_fn","target":"gi|controller|pawn|camp_manager|<classe>","fn":"<nom>","optional":true}   appel sans paramètre
//   {"do":"world_battle"}                  pilote : combat avec l'ennemi du monde le plus proche (actions du scénario)
//   {"do":"battle"}                        attend un combat lancé par un autre joueur, puis le joue
//   {"do":"defeat","choice":"retry|abandon|follow|watch"}   écran de défaite : choix par la fenêtre du jeu, ou suivi du choix de l'hôte (D33)
//   {"do":"wait_follow","max":250}        suiveur : à moins de max (u) du pilote pendant 2 s
//   {"do":"zone_action","zone":"<nom>"}  action « au passage » d'une zone de déclenchement (cinématique, combat…)
//   {"do":"skip_cinematic","after_s":5}   passe la cinématique en cours (après after_s s dans l'étape)
//   {"do":"wait_key"}                     validation en jeu : attend la touche F9
//   {"do":"trigger","players":1}          combat du scénario (encounter, party) dès que "players" clients sont connectés
//   {"do":"build","character":"Verso","op":"reset_attributes"}   modifie un build (comme un menu)
//   {"do":"mount","op":"call|move|watch|wait_mount",…}   monture d'Esquie (mount.cpp)
//   {"do":"hero_walk","op":"scout|run|home|watch|keys|claim|enemies_on|fight"}   a script moves this player's hero (hero_walk.hpp)
//   {"do":"request_pilot"} | {"do":"end"}
// "check" (facultatif, sur toute étape) : {"<compteur>":"<attente>"} vérifié à la fin de l'étape.
UObject* find_interactable(const std::string& prefix)
{
    for (const wchar_t* cls : {STR("BP_jRPG_NPC_Dialog_C"), STR("BP_jRPG_NPC_Base_C"), STR("BP_InteractionObjectBase_C"),
                               STR("BP_jRPG_InteractionObject_Base_C"), STR("BP_Chest_Regular_C")}) {
        std::vector<UObject*> all;
        ue::find_all_of(cls, all);
        for (UObject* o : all)
            if (ue::short_name(o).rfind(prefix, 0) == 0) return o;
    }
    return nullptr;
}

void log_talk(const char* when)
{
    std::string fields;
    for (const auto& [k, v] : reflect::object_fields(game::dialogue_system()))
        if (v.size() < 80 && fields.size() < 5000) fields += k + "=" + v + ";";
    log().write("tr_talk_state", JsonObj().add("when", when).add("f", game::active_contexts_with_key("F")).add("e", game::active_contexts_with_key("E"))
                                     .add("space", game::active_contexts_with_key("SpaceBar")).add("fields", fields));
}

void next_step(const char* why)
{
    g.triggered = false;
    const auto& st = g.sc.explore[g.step];
    log().write("tr_step_done", JsonObj().add("step", static_cast<int64_t>(g.step)).add("do", st["do"].as_string("")).add("why", why).add("t", g.step_t));
    if (st["check"].is_object()) {
        for (const auto& [k, v] : st["check"].obj) {
            const std::string w = expect_string(v);
            const int val = metric(k);
            if (!satisfies(val, w)) {
                g.errors.push_back("step " + std::to_string(g.step) + " check " + k + " " + w + " (got " + std::to_string(val) + ")");
                return;
            }
        }
    }
    ++g.step;
    g.step_t = 0;
    g.step_started = false;
}

// {"do":"wait","until":..,"exit_key":true}: a person plays.
//   F9    sets off the way out of the area, from anywhere
//   Home  beside the closest item lying around, on ground that the game marks as walkable; pressed again: the next one
// With "keys":"scenes":
//   F9    into the closest place where a cutscene starts; pressed again: the game is told that a hero walked in there, then the next one
//   Home  beside somebody to talk to; nobody here: to the camp
void to_next_item(UObject* pawn, const double me[3])
{
    static std::vector<std::string> seen;
    std::vector<std::pair<double, UObject*>> all;
    for (UObject* o : game::actor_instances(STR("BP_Chest_Regular_C"))) {
        double p[3]{};
        if (!game::location(o, p)) continue;
        const std::string name = ue::short_name(o);
        const double off = std::hypot(p[0] - me[0], p[1] - me[1]);
        const bool hidden = ue::get_bool(o, STR("bHidden")), again = std::find(seen.begin(), seen.end(), name) != seen.end();
        log().write("tr_item", JsonObj().add("name", name).add("off", std::round(off)).add("x", std::round(p[0])).add("y", std::round(p[1])).add("z", std::round(p[2])).add("hidden", hidden).add("seen", again));
        if (!hidden && !again && off < 12000) all.emplace_back(off, o);
    }
    std::sort(all.begin(), all.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    for (auto& [off, o] : all) {
        double p[3]{};
        game::location(o, p);
        seen.push_back(ue::short_name(o));
        for (int i = 0; i < 16; ++i) {
            const double a = i * 3.14159265358979 / 4, r = i < 8 ? 150 : 250;
            const double want[3] = {p[0] + r * std::cos(a), p[1] + r * std::sin(a), p[2]};
            double g3[3]{};
            if (!hero_walk::walkable(want, g3) || std::abs(g3[2] - p[2]) > 150) continue;
            g3[2] += 95;
            const bool ok = game::teleport_pawn(pawn, g3, std::atan2(p[1] - g3[1], p[0] - g3[0]) * 180.0 / 3.14159265358979);
            log().write("tr_item_key", JsonObj().add("ok", ok).add("item", seen.back()).add("off", std::round(off)).add("tries", i + 1));
            return;
        }
    }
    log().write("tr_item_key", JsonObj().add("ok", false).add("items", static_cast<int64_t>(all.size())));
}

// The way out itself, set off as the game does when a hero steps into it. The closest one can be half a level away, past places that can't be reached
// in a short test. Only when it is open for this player: that is what the mod decides (explore_maps.cpp).
void to_way_out(const double me[3], bool go)
{
    double best = 1e18;
    const auto pts = game::teleport_points();
    const game::TeleportPoint* pick = nullptr;
    for (const auto& t : pts) {
        const double d = std::hypot(t.box[0] - me[0], t.box[1] - me[1]);
        if (d < best) { best = d; pick = &t; }
    }
    if (!pick) { log().write("tr_exit_key", JsonObj().add("ok", false).add("why", "no way out in this area")); return; }
    ue::Call q(ue::get_object(pick->actor, STR("TeleportBox")), STR("GetGenerateOverlapEvents"));
    const bool open = q && q.invoke() && q.out_bool(STR("ReturnValue"));
    log().write("tr_way_out", JsonObj().add("name", pick->name).add("row", pick->row).add("off", std::round(best)).add("open", open).add("leads", explore::is_pilot()));
    if (!go) return;
    ue::Call c(pick->actor, STR("ProcessChangeMap"));
    const bool ok = open && c && c.invoke();
    log().write("tr_exit_key", JsonObj().add("ok", ok).add("why", ok ? "" : open ? "ProcessChangeMap failed" : "closed for this player"));
}

void say(const std::string& text) { ui::set_status_text("test", "test", text); }

void to_next_talk(UObject* pawn, const double me[3])
{
    static std::vector<std::string> seen;
    std::vector<std::pair<double, UObject*>> all;
    for (UObject* o : game::actor_instances(STR("BP_jRPG_NPC_Dialog_C"))) {
        double p[3]{};
        if (!game::location(o, p)) continue;
        const std::string name = ue::short_name(o), cls = ue::short_name(o->GetClassPrivate());
        const double off = std::hypot(p[0] - me[0], p[1] - me[1]);
        const bool hidden = ue::get_bool(o, STR("bHidden")), again = std::find(seen.begin(), seen.end(), name) != seen.end();
        log().write("tr_talk", JsonObj().add("name", name).add("class", cls).add("off", std::round(off)).add("x", std::round(p[0])).add("y", std::round(p[1])).add("z", std::round(p[2])).add("hidden", hidden).add("seen", again));
        if (!hidden && !again && cls.find("GPE") == std::string::npos && cls.find("Lune") == std::string::npos) all.emplace_back(off, o);
    }
    std::sort(all.begin(), all.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    for (auto& [off, o] : all) {
        double p[3]{};
        game::location(o, p);
        seen.push_back(ue::short_name(o));
        for (int i = 0; i < 16; ++i) {
            const double a = i * 3.14159265358979 / 4, r = i < 8 ? 150 : 250;
            const double want[3] = {p[0] + r * std::cos(a), p[1] + r * std::sin(a), p[2]};
            double g3[3]{};
            if (!hero_walk::walkable(want, g3) || std::abs(g3[2] - p[2]) > 200) continue;
            g3[2] += 95;
            const bool ok = game::teleport_pawn(pawn, g3, std::atan2(p[1] - g3[1], p[0] - g3[0]) * 180.0 / 3.14159265358979);
            log().write("tr_talk_key", JsonObj().add("ok", ok).add("who", seen.back()).add("off", std::round(off)).add("tries", i + 1));
            say("TEST: beside someone to talk to");
            return;
        }
    }
    const bool camp = game::current_level() == "Level_Camp_Main";
    const bool ok = !camp && game::change_map(L"Level_Camp_Main", L"");
    log().write("tr_talk_key", JsonObj().add("ok", ok).add("who", "").add("why", camp ? "nobody left to talk to here" : "nobody here, to the camp"));
    say(camp ? "TEST: nobody left to talk to here" : "TEST: nobody to talk to here, going to the camp. Press Home again there");
}

void to_next_cutscene(UObject* pawn, const double me[3], bool go)
{
    static std::vector<std::string> seen;
    static std::string last;      // where the last press went, as long as nothing started there
    static int scenes = 0;
    static std::string listed;   // the zones go into the log once for each area
    const bool list = listed != game::current_level();
    listed = game::current_level();
    struct Place { double off; game::ActionZone z; };
    std::vector<Place> all;
    const auto zones = game::action_zones();
    for (const auto& z : zones) {
        const double off = std::hypot(z.pos[0] - me[0], z.pos[1] - me[1]);
        const bool scene = z.actions.find("inematic") != std::string::npos || z.actions.find("DA_SEQ") != std::string::npos;
        if (list) log().write("tr_zone", JsonObj().add("name", z.name).add("path", ue::full_name(z.actor)).add("scene", scene).add("done", z.done).add("off", std::round(off)).add("actions", z.actions)
                                           .add("x", std::round(z.pos[0])).add("y", std::round(z.pos[1])).add("z", std::round(z.pos[2]))
                                           .add("half_x", std::round(z.half[0])).add("half_y", std::round(z.half[1])).add("half_z", std::round(z.half[2])));
        if (scene) all.push_back({off, z});
    }
    if (!go) return;
    if (const int n = coop::counter("scenes_published"); n != scenes) { scenes = n; last.clear(); }
    for (const auto& p : all) if (p.z.name == last) {   // she stands in it and nothing started: as if she had walked in
        ue::Call c(p.z.actor, STR("TryExecuteGameActionOnOverlap"));
        const bool ok = c && c.invoke();
        log().write("tr_scene_key", JsonObj().add("ok", ok).add("how", "told").add("zone", last).add("actions", p.z.actions));
        say("TEST: told the game to start this cutscene. Nothing? Press F9 for the next one");
        last.clear();
        return;
    }
    // The jar quest first: short, and no fight comes after it. Then the others without a fight, the closest first.
    const auto rank = [](const Place& p) { return p.z.actions.find("JarQuest") != std::string::npos ? 0 : p.z.actions.find("TriggerBattle") == std::string::npos ? 1 : 2; };
    std::sort(all.begin(), all.end(), [&](const Place& a, const Place& b) { return rank(a) != rank(b) ? rank(a) < rank(b) : a.off < b.off; });
    for (const auto& p : all) {
        if (std::find(seen.begin(), seen.end(), p.z.name) != seen.end()) continue;
        seen.push_back(p.z.name);
        double g3[3]{};
        if (!hero_walk::walkable(p.z.pos, g3, std::max(200.0, p.z.half[2]))) {   // that part of the level isn't loaded: started from here
            ue::Call c(p.z.actor, STR("TryExecuteGameActionOnOverlap"));
            const bool ok = c && c.invoke();
            log().write("tr_scene_key", JsonObj().add("ok", ok).add("how", "no ground, told").add("zone", p.z.name).add("actions", p.z.actions));
            say("TEST: told the game to start a cutscene. Nothing? Press F9 for the next one");
            return;
        }
        g3[2] += 95;
        const bool ok = game::teleport_pawn(pawn, g3, 0);
        last = p.z.name;
        log().write("tr_scene_key", JsonObj().add("ok", ok).add("how", "placed").add("zone", last).add("done", p.z.done).add("off", std::round(p.off)).add("actions", p.z.actions));
        say("TEST: put you where a cutscene starts. Nothing? Press F9 again");
        return;
    }
    seen.clear();
    const bool meadows = game::current_level() == "Level_SpringMeadows_Main_V2";
    const bool ok = !meadows && game::change_map(L"Level_SpringMeadows_Main_V2", L"");
    log().write("tr_scene_key", JsonObj().add("ok", ok).add("how", meadows ? "none left" : "to Spring Meadows").add("zones", static_cast<int64_t>(zones.size())).add("scenes", static_cast<int64_t>(all.size())));
    say(meadows ? "TEST: that was the last cutscene, F9 starts over" : "TEST: no cutscene in this area, going to Spring Meadows. Press F9 again there");
}

void person_keys(bool first, const std::string& kind)
{
    const bool scenes = kind == "scenes";
    static bool was[2]{};
    DWORD pid = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    bool hit[2]{};
    const int keys[2] = {VK_F9, VK_HOME};
    for (int i = 0; i < 2; ++i) {
        const bool down = pid == GetCurrentProcessId() && (GetAsyncKeyState(keys[i]) & 0x8000);
        hit[i] = down && !was[i];
        was[i] = down;
    }
    UObject* pawn = game::explore_pawn();
    if ((!first && !hit[0] && !hit[1]) || !pawn || game::in_battle() || game::map_change_in_progress()) return;
    double me[3]{};
    if (!game::location(pawn, me)) return;
    if (scenes) {
        if (game::in_dialogue() || game::playing_cinematic()) return;
        if (hit[1]) to_next_talk(pawn, me);
        else to_next_cutscene(pawn, me, hit[0]);
    } else if (hit[1]) to_next_item(pawn, me);
    else to_way_out(me, hit[0]);
}

bool world_stable(double need)
{
    const bool ok = game::controller() && !game::map_change_in_progress() && game::explore_pawn() && !game::in_battle();
    if (!ok) g.step_t = 0;
    return ok && g.step_t >= need;
}

// Fin d'un combat d'exploration : retour aux étapes (l'étape "battle" / "world_battle" en cours est terminée).
void resume_explore(const char* why)
{
    g.battle_from_explore = false;
    log().write("tr_explore_resume", JsonObj().add("why", why).add("battles", g.battles));
    set_phase(Phase::Explore);
    if (g.step < g.sc.explore.size()) {
        const std::string what = g.sc.explore[g.step]["do"].as_string("");
        if (what == "battle" || what == "world_battle" || what == "trigger") next_step(why);
    }
}

// Which bodies the heroes have before and after a cutscene: the game replaces them after some (D61; Dan: "I wonder if we can expect the game to do that with every
// cutscene"). "played": the one that this player walks with. The others are the game's followers, whoever steers them.
std::map<std::string, std::vector<ue::Kept>> g_bodies;
std::string g_bodies_level;

std::map<std::string, std::vector<UObject*>> hero_bodies()
{
    std::map<std::string, std::vector<UObject*>> out;
    if (UObject* p = game::explore_pawn()) out["played"] = {p};
    for (const char* h : {"Frey", "Lune", "Maelle", "Sciel", "Verso", "Monoco"})
        if (auto v = game::actor_instances(ue::from_utf8(std::string("BP_Pawn_AICompanion_") + h + "_C")); !v.empty()) out[h] = std::move(v);
    return out;
}

void bodies_before()
{
    g_bodies.clear();
    g_bodies_level = game::current_level();
    for (const auto& [hero, v] : hero_bodies()) for (UObject* o : v) g_bodies[hero].push_back(ue::Kept(o));
}

void bodies_after()
{
    std::string same, other, gone, came;
    auto add = [](std::string& to, const std::string& h) { to += (to.empty() ? "" : ",") + h; };
    const auto now = hero_bodies();
    for (const auto& [hero, was] : g_bodies) {
        const auto it = now.find(hero);
        if (it == now.end()) { add(gone, hero); continue; }
        const bool kept = std::any_of(was.begin(), was.end(), [&](const ue::Kept& k) { return std::any_of(it->second.begin(), it->second.end(), [&](UObject* o) { return k.is(o); }); });
        add(kept ? same : other, hero);
    }
    for (const auto& [hero, v] : now) if (!g_bodies.count(hero)) add(came, hero);
    log().write("tr_hero_bodies", JsonObj().add("same", same).add("new", other).add("gone", gone).add("came", came).add("area_same", game::current_level() == g_bodies_level));
}

void run_explore_step(float dt)
{
    if (g.step >= g.sc.explore.size()) { finish(true, "explore done"); return; }
    g.step_t += dt;
    const auto& st = g.sc.explore[g.step];
    const std::string what = st["do"].as_string("");
    const double timeout = st["timeout"].as_number(what == "battle" ? 600 : 180);
    const bool first = !g.step_started;
    if (first) {
        g.step_started = true;
        log().write("tr_step", JsonObj().add("step", static_cast<int64_t>(g.step)).add("do", what));
    }
    if (g.step_t > timeout && st["soft"].as_bool(false)) {   // not seen in time: noted, and the test goes on
        ++g.metrics["soft_timeouts"];
        log().write("tr_soft_timeout", JsonObj().add("step", static_cast<int64_t>(g.step)).add("until", st["until"].as_string("")));
        next_step("timed out");
        return;
    }
    if (g.step_t > timeout) { fail("explore step " + std::to_string(g.step) + " (" + what + ") timed out"); return; }
    // "close_pause": the game opens its pause menu when its window loses the focus, and then nothing moves any more.
    static double pause_look = 0;
    if (g.sc.close_pause && (pause_look += dt) >= 0.25) {
        pause_look = 0;
        DWORD front = 0;   // a person plays ("exit_key") and has the game in front: their own Escape (build 116 test: it closed again at once)
        GetWindowThreadProcessId(GetForegroundWindow(), &front);
        if (!(st["exit_key"].as_bool(false) && front == GetCurrentProcessId()) && game::pause_menu_visible()) {
            ue::Call c(ue::get_object(game::controller(), STR("PauseMenuWidget")), STR("OnResumeClicked"));
            if (c) c.invoke();
            log().write("tr_pause_closed", JsonObj());
        }
    }
    std::string err;
    if (what == "wait") {
        if (st["until"].is_string()) {
            if (satisfies(metric(st["until"].as_string()), expect_string(st["is"]))) { next_step("condition"); return; }
            if (st["exit_key"].as_bool(false)) person_keys(first, st["keys"].as_string(""));
        } else if (g.step_t >= st["s"].as_number(1)) next_step("time");
    } else if (what == "wait_world") {
        if (world_stable(st["s"].as_number(3))) next_step("world ready");
    } else if (what == "wait_join") {
        if (coop::counter("joined_players") >= st["players"].as_int(1)) next_step("joined");
    } else if (what == "move") {
        if (g.step_t >= st["s"].as_number(2)) { next_step("time"); return; }
        if (UObject* pawn = game::explore_pawn())
            game::move_pawn(pawn, st["dir"][0].as_number(1), st["dir"][1].as_number(0), st["scale"].as_number(1));
    } else if (what == "teleport") {   // pilote : pion placé à "pos" [x,y,z] (orientation "yaw"), ex. juste avant une zone
        UObject* pawn = game::explore_pawn();
        if (!pawn) return;
        const double pos[3] = {st["pos"][0].as_number(0), st["pos"][1].as_number(0), st["pos"][2].as_number(0)};
        if (!game::teleport_pawn(pawn, pos, st["yaw"].as_number(0))) { fail("teleport failed"); return; }
        next_step("done");
    } else if (what == "interact") {
        UObject* o = find_interactable(st["actor"].as_string());
        if (!o) { fail("interact: no actor starting with " + st["actor"].as_string()); return; }
        if (!game::interact(o, false)) { fail("interact failed"); return; }
        ++g.metrics["interactions"];
        next_step("done");
    } else if (what == "choose") {
        if (explore::choice_pending() && g.step_t > 1.0) {
            if (!game::choose_dialogue(static_cast<int>(st["index"].as_int(0)))) { fail("choose failed"); return; }
            ++g.metrics["choices"];
            next_step("done");
        }
    } else if (what == "talk") {
        // The lines of a talk, each "every_s" later with the key for the next line, until a question or its end. "space_at": at that line, Space (auto-play).
        // What F is bound to and what the talk's own fields say is in the log: that showed why F did nothing for somebody (2026-12-31).
        static double next = 0;
        static int presses = 0;
        static bool began = false;
        if (first) { next = 0; presses = 0; began = false; }
        const bool on = game::in_dialogue();
        if (on && !began) { began = true; next = g.step_t + 1.5; log_talk("began"); }
        if (began && (!on || explore::choice_pending() || game::in_battle())) { log_talk(on ? "question" : "over"); next_step(on ? "question" : "over"); return; }
        if (!on || g.step_t < next) return;
        next = g.step_t + st["every_s"].as_number(1.5);
        ++presses;
        if (presses == static_cast<int>(st["space_at"].as_int(0))) { game::press_space(); next = g.step_t + 12; log_talk("space"); return; }   // what the game does by itself then is in "coop_line"
        if (st["watch"].as_bool(false)) { log_talk("watch"); return; }   // the other player turns the pages
        const bool ok = game::next_dialogue_line();
        log().write("tr_talk_next", JsonObj().add("press", presses).add("ok", ok));
    } else if (what == "wait_dialogue_end") {
        if (!game::in_dialogue() && !game::playing_cinematic() && g.step_t > 1.0) next_step("done");
    } else if (what == "change_map") {
        if (!game::change_map(ue::from_utf8(st["level"].as_string()), ue::from_utf8(st["spawn"].as_string("")))) { fail("change_map failed"); return; }
        ++g.metrics["map_changes"];
        next_step("requested");
    } else if (what == "map_exit") {
        // Vrai passage du jeu (BP_jRPG_MapTeleportPoint_C : sortie de zone, entrée sur la carte du monde) : le pion est
        // posé à "approach" u de la boîte de passage (du côté où il se trouve) puis marche dedans, comme un joueur. Le
        // passage se fait par le jeu (chevauchement -> ProcessChangeMap). Repli : ProcessChangeMap appelé après "call_after" s.
        // "match" : morceau du nom de la ligne de destination, du point d'apparition ou de l'acteur ; "how":"call" : appel direct.
        if (first) {
            g.exit_point = nullptr;
            g.exit_called = false;
            const auto pts = game::teleport_points();
            std::string list = "[";
            auto lower = [](std::string s) { for (auto& ch : s) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch))); return s; };
            const std::string want = lower(st["match"].as_string(""));
            const game::TeleportPoint* pick = nullptr;
            double me[3]{}, best = 1e18;
            if (UObject* pawn = game::explore_pawn()) game::location(pawn, me);
            for (const auto& t : pts) {
                if (list.size() > 1) list += ",";
                list += JsonObj().add("name", t.name).add("row", t.row).add("spawn", t.spawn).add("world_map", t.world_map)
                            .add("x", t.box[0]).add("y", t.box[1]).add("z", t.box[2]).str();
                const bool ok = want.empty() || lower(t.row).find(want) != std::string::npos || lower(t.spawn).find(want) != std::string::npos ||
                                lower(t.name).find(want) != std::string::npos;
                const double d = std::hypot(t.box[0] - me[0], t.box[1] - me[1]);
                if (ok && d < best) { best = d; pick = &t; }
            }
            log().write("tr_teleport_points", JsonObj().add("count", static_cast<int64_t>(pts.size())).add("level", game::current_level()).raw("points", list + "]"));
            if (!pick && st["fallback_level"].is_string()) {
                // Aucun point de passage (ex. carte du monde) : changement de niveau direct.
                log().write("tr_map_exit_fallback_level", JsonObj().add("level", st["fallback_level"].as_string("")).add("spawn", st["fallback_spawn"].as_string("")));
                if (!game::change_map(ue::from_utf8(st["fallback_level"].as_string("")), ue::from_utf8(st["fallback_spawn"].as_string("")))) { fail("map_exit: fallback change_map failed"); return; }
                ++g.metrics["map_exit_fallback_levels"];
                g.exit_called = true;
                return;
            }
            if (!pick) { fail("map_exit: no teleport point matching '" + st["match"].as_string("") + "'"); return; }
            g.exit_point = pick->actor;
            UObject* pawn = game::explore_pawn();
            if (st["how"].as_string("walk") == "call" || !pawn) {
                ue::Call c(g.exit_point, STR("ProcessChangeMap"));
                if (!c || !c.invoke()) { fail("map_exit: ProcessChangeMap failed"); return; }
                g.exit_called = true;
            } else {
                const double app = st["approach"].as_number(500);
                double ux = me[0] - pick->box[0], uy = me[1] - pick->box[1];
                const double n = std::hypot(ux, uy);
                if (n > 1) { ux /= n; uy /= n; } else { ux = 1; uy = 0; }
                const double pos[3] = {pick->box[0] + ux * app, pick->box[1] + uy * app, pick->box[2] + st["dz"].as_number(50)};
                const double yaw = std::atan2(-uy, -ux) * 180.0 / 3.14159265358979;
                game::teleport_pawn(pawn, pos, yaw);
            }
            log().write("tr_map_exit", JsonObj().add("point", pick->name).add("row", pick->row).add("spawn", pick->spawn).add("world_map", pick->world_map)
                                          .add("how", g.exit_called ? "call" : "walk").add("distance", best));
            return;
        }
        if (game::map_change_in_progress()) { ++g.metrics["map_exits"]; next_step("loading"); return; }
        if (!g.exit_called && g.step_t >= st["call_after"].as_number(10)) {
            ue::Call c(g.exit_point, STR("ProcessChangeMap"));
            g.exit_called = c && c.invoke();
            ++g.metrics["map_exit_fallbacks"];
            log().write("tr_map_exit_fallback", JsonObj().add("ok", g.exit_called));
            return;
        }
        if (!g.exit_called) {
            // Marche vers la boîte (direction recalculée à chaque image).
            UObject* pawn = game::explore_pawn();
            double me[3]{}, box[3]{};
            if (pawn && game::location(pawn, me)) {
                for (const auto& t : game::teleport_points()) if (t.actor == g.exit_point) { box[0] = t.box[0]; box[1] = t.box[1]; break; }
                const double dx = box[0] - me[0], dy = box[1] - me[1], d = std::hypot(dx, dy);
                if (d > 1) game::move_pawn(pawn, dx / d, dy / d, 1.0);
            }
        }
    } else if (what == "call_fn") {
        // Appel sans paramètre d'une fonction du jeu : "target" = gi | controller | pawn | camp_manager | <classe> (1re instance).
        const std::string tg = st["target"].as_string("controller");
        UObject* o = nullptr;
        if (tg == "gi") o = game::gi();
        else if (tg == "controller") o = game::controller();
        else if (tg == "pawn") o = game::explore_pawn();
        else if (tg == "camp_manager") {
            UObject* lib = ue::find_object(STR("/Game/jRPGTemplate/Blueprints/Basics/FL_jRPG_CustomFunctionLibrary.Default__FL_jRPG_CustomFunctionLibrary_C"));
            ue::Call c(lib, STR("GetCampManager"));
            UObject* ctx = game::explore_pawn() ? game::explore_pawn() : game::controller();
            if (c && ctx) { c.set_object(STR("__WorldContext"), ctx); if (c.invoke()) o = c.out_object(STR("CampManager")); }
        } else {
            const auto inst = game::actor_instances(ue::from_utf8(tg));
            if (!inst.empty()) o = inst.front();
        }
        ue::Call c(o, ue::from_utf8(st["fn"].as_string("")).c_str());
        const bool ok = o && c && c.invoke();
        log().write("tr_call_fn", JsonObj().add("target", tg).add("object", o ? ue::full_name(o) : std::string()).add("fn", st["fn"].as_string("")).add("ok", ok));
        if (!ok && !st["optional"].as_bool(false)) { fail("call_fn " + tg + "." + st["fn"].as_string("") + " failed"); return; }
        next_step(ok ? "done" : "skipped");
    } else if (what == "world_battle" || what == "battle" || what == "trigger") {
        // "trigger" : combat du scénario (encounter, party), une fois "players" joueurs dans la partie (phase 5).
        if (what == "trigger" && !g.triggered) {
            if (coop::connected_players() < st["players"].as_int(0)) return;
            if (!game::trigger_battle(g.sc.encounter, g.sc.party, err)) { fail("trigger: " + err); return; }
            g.triggered = true;
        }
        if (what == "world_battle" && !g.triggered) {
            if (coop::connected_players() < st["players"].as_int(0)) return;   // "players" : clients connectés avant d'engager
            UObject* e = game::find_world_enemy(st["enemy"].as_string(""));
            if (!game::start_world_battle(e, ue::from_utf8(st["encounter"].as_string("")), static_cast<int>(st["engage"].as_int(0)), err)) { fail("world_battle: " + err); return; }
            g.triggered = true;
        }
        // "talk": the lines between the answer and the fight; "watch": only looks.
        const std::string talk = st["talk"].as_string("");
        static double next = 0, moved = 0;
        static int line = -1, helps = 0;
        if (first) { next = 2; moved = 0; line = -1; helps = 0; }
        // The pages have to turn by themselves for who watches. If they don't, the test turns them, so that the fight is still seen; if that fails too, it ends.
        if (talk == "watch") {
            const int now = explore::choice_pending() ? 1000 : explore::talk_line();
            if (now != line || !game::in_dialogue() || game::in_battle()) { line = now; moved = g.step_t; }
            if (g.step_t - moved > 15) {
                if (++helps > 6 || explore::choice_pending() || game::is_game_paused()) {
                    log_talk("stuck");
                    fail(std::string("talk stuck at line ") + std::to_string(now) + (game::is_game_paused() ? ", game paused" : ""));
                    return;
                }
                moved = g.step_t - 10;
                log().write("tr_talk_help", JsonObj().add("line", now).add("help", helps).add("ok", game::next_dialogue_line()));
            }
        }
        if (!talk.empty() && g.step_t >= next && game::in_dialogue() && !game::in_battle()) {
            next = g.step_t + (talk == "watch" ? 4 : 1.5);
            if (talk == "watch") log_talk("watch");
            else log().write("tr_talk_next", JsonObj().add("press", 0).add("ok", game::next_dialogue_line()));
        }
        // Le passage en combat se fait au premier début de tour (hook OnTurnStart).
    } else if (what == "defeat") {
        // Écran de défaite (D33). "choice" : retry | abandon (réponse donnée par la fenêtre de choix du jeu, comme un clic,
        // "after_s" s après son ouverture ; "response" : valeur EModalUIResponse imposée), follow (client : attend que le mod
        // applique le choix de l'hôte), watch (observe "watch_s" s après l'apparition de l'écran). Mesures : écran vu
        // (defeat_screens), fenêtre de choix visible ici (defeat_modals_seen) et sa plus longue ouverture (defeat_modal_open_ms_max).
        const std::string choice = st["choice"].as_string("follow");
        if (first) { g.defeat_base = coop::counter("defeat_follows_done"); g.defeat_seen = -1; g.defeat_open_since = -1; g.defeat_next = 0; g.defeat_answered = nullptr; }
        if (g.step_t < g.defeat_next) return;
        g.defeat_next = g.step_t + 0.25;   // FindAllOf : pas à chaque image
        UObject* screen = game::defeat_screen();
        bool vis = false;
        // Fenêtre déjà répondue ignorée : le jeu la laisse active derrière « Réessayer » (test resté bloqué, 2026-12-28).
        UObject* modal = screen ? game::defeat_modal(screen, &vis, g.defeat_answered) : nullptr;
        if (screen && g.defeat_seen < 0) {
            g.defeat_seen = g.step_t;
            ++g.metrics["defeat_screens"];
            log().write("tr_defeat_screen", JsonObj().add("choice", choice).add("t", g.step_t));
        }
        if (modal && vis) {
            if (g.defeat_open_since < 0) { g.defeat_open_since = g.step_t; ++g.metrics["defeat_modals_seen"]; log().write("tr_defeat_modal", JsonObj().add("t", g.step_t)); }
            int& mx = g.metrics["defeat_modal_open_ms_max"];
            mx = std::max(mx, static_cast<int>((g.step_t - g.defeat_open_since) * 1000.0));
            // Fenêtre « équipe de réserve » (avant « Réessayer / Abandonner » quand l'équipe de réserve existe) : "reserve" yes | no.
            if (choice != "follow" && choice != "watch" && coop::defeat_prompt_kind() == 1 && g.step_t - g.defeat_open_since >= st["after_s"].as_number(2)) {
                const bool yes = st["reserve"].as_string("no") == "yes";
                ue::Call c(modal, STR("NotifyUserResponse"));
                bool ok = false;
                if (c) { c.set_int(STR("InUserResponse"), yes ? game::RespConfirm : game::RespCancel); ok = c.invoke(); }
                ++g.metrics[yes ? "defeat_reserve_yes_chosen" : "defeat_reserve_no_chosen"];
                log().write("tr_defeat_reserve", JsonObj().add("yes", yes).add("ok", ok));
                if (!ok) { fail("defeat: NotifyUserResponse (reserve) failed"); return; }
                g.defeat_answered = modal;
                g.defeat_open_since = -1;
                if (yes) next_step("reserve sent");
                return;
            }
            if ((choice == "retry" || choice == "abandon") && coop::defeat_prompt_kind() == 0 && g.step_t - g.defeat_open_since >= st["after_s"].as_number(2)) {
                const int resp = st["response"].is_number() ? static_cast<int>(st["response"].as_int()) : (choice == "retry" ? game::RespConfirm : game::RespCancel);
                ue::Call c(modal, STR("NotifyUserResponse"));
                bool ok = false;
                if (c) { c.set_int(STR("InUserResponse"), resp); ok = c.invoke(); }
                ++g.metrics[choice == "retry" ? "defeat_retries_chosen" : "defeat_abandons_chosen"];
                log().write("tr_defeat_choice", JsonObj().add("choice", choice).add("response", resp).add("ok", ok));
                if (!ok) { fail("defeat: NotifyUserResponse failed"); return; }
                g.defeat_answered = modal;
                next_step("chosen");
                return;
            }
        } else {
            g.defeat_open_since = -1;
        }
        // Combat quitté sans fenêtre « Réessayer / Abandonner » (le jeu abandonne seul : combat non « rejouable », réserve refusée).
        if ((choice == "retry" || choice == "abandon") && g.defeat_seen >= 0 && g.step_t - g.defeat_seen > 3.0 && !game::in_battle() && game::explore_pawn()) {
            ++g.metrics["defeat_auto_abandons"];
            log().write("tr_defeat_auto_abandon", JsonObj().add("choice", choice));
            next_step("left battle without retry prompt");
            return;
        }
        if (choice == "follow" && coop::counter("defeat_follows_done") > g.defeat_base) next_step("host choice applied");
        else if (choice == "watch" && g.defeat_seen >= 0 && g.step_t - g.defeat_seen >= st["watch_s"].as_number(10)) next_step("watched");
    } else if (what == "set_party") {   // change l'équipe comme le menu d'équipe du jeu (après l'instantané : le client garde l'ancienne)
        std::vector<std::string> names;
        for (size_t i = 0; i < st["party"].size(); ++i) names.push_back(st["party"][i].as_string(""));
        if (!game::set_party_names(names, err)) { fail("set_party: " + err); return; }
        if (game::party_names() != names) { fail("set_party: party not applied"); return; }
        ++g.metrics["party_changes"];
        next_step("done");
    } else if (what == "reassign") {   // réattribution d'un personnage (as in the host's menu, F5)
        coop::reassign_character(static_cast<size_t>(st["index"].as_int(0)));
        next_step("done");
    } else if (what == "economy") {   // dépense / gain local, comme un achat ou une amélioration dans un menu (phase 5)
        std::string e1;
        if (!game::economy_apply(st["key"].as_string("gold"), st["delta"].as_int(-50), e1)) { fail("economy: " + e1); return; }
        ++g.metrics["economy_ops"];
        next_step("done");
    } else if (what == "build") {   // modifie le build d'un personnage comme le ferait un menu (phase 5)
        UObject* cd = game::character_data(st["character"].as_string("Verso"));
        const std::string op = st["op"].as_string("reset_attributes");
        if (op != "reset_attributes") {   // {"op":"picto_from","character":"Lune","other":"Frey"}: see game::build_test. A refusal is in the log, the test goes on
            std::string info;
            const std::string who = st["character"].as_string("Lune");
            const bool ok = game::build_test(op, who, st["other"].as_string(""), info);
            ++g.metrics[ok ? "build_ops" : "build_ops_failed"];
            log().write("tr_build_op", JsonObj().add("character", who).add("op", op).add("ok", ok).add("info", info));
            next_step("done");
            return;
        }
        const wchar_t* fn = op == "reset_attributes" ? STR("ResetAssignedAttributePoints") : nullptr;
        ue::Call c(cd, fn ? fn : STR("?"));
        if (!cd || !fn || !c || !c.invoke()) { fail("build: " + op + " failed"); return; }
        ++g.metrics["build_ops"];
        log().write("tr_build_op", JsonObj().add("character", st["character"].as_string("Verso")).add("op", op).add("ok", true));
        next_step("done");
    } else if (what == "wait_follow") {   // suiveur : écart au pilote sous "max" (u) pendant 2 s
        const double e = explore::follow_error();
        g.metrics["follow_error"] = static_cast<int>(e);
        if (first) g.follow_since = -1;
        if (e >= 0 && e <= st["max"].as_number(250)) {
            if (g.follow_since < 0) g.follow_since = g.step_t;
            if (g.step_t - g.follow_since >= 2.0) next_step("close");
        } else {
            g.follow_since = -1;
        }
    } else if (what == "zone_action") {
        if (!game::run_zone_action(st["zone"].as_string(), err)) { fail("zone_action: " + err); return; }
        ++g.metrics["zone_actions"];
        next_step("done");
    } else if (what == "game_action") {
        bodies_before();
        const std::string how = explore::run_game_action(st["path"].as_string(""));
        log().write("tr_game_action", JsonObj().add("path", st["path"].as_string("")).add("how", how));
        if (how != "ran") { fail("game_action: " + how); return; }
        next_step("done");
    } else if (what == "scenes") {
        // Whatever cutscenes and talks come now, one after the other (D60), until nothing has come for "calm_s". "skip_s": so long after each one began, this
        // player wants to skip it, the way the key does it; without it they are watched. "tr_scenes" shows every second what the player has in front of them.
        static int seen = 0;
        static double began = -1, asked = -1, calm = -1, next = 0, turn = 0;
        static std::string key;
        if (first) { seen = 0; began = asked = calm = -1; next = turn = 0; key.clear(); }
        const bool on = explore::sequence_playing(), cine = game::playing_cinematic(), talk = game::in_dialogue(), moving = explore::between_two_scenes(), stands = game::is_game_paused();
        if (on && (began < 0 || key != explore::scene_key_here())) { key = explore::scene_key_here(); began = g.step_t; asked = -1; ++seen; ++g.metrics["scenes_seen"]; log().write("tr_scene_on", JsonObj().add("scene", key).add("n", seen)); }
        if (!on && began >= 0) { log().write("tr_scene_off", JsonObj().add("scene", key).add("after_s", g.step_t - began)); began = -1; }
        if (g.step_t >= next) {
            next = g.step_t + 1.0;
            log().write("tr_scenes", JsonObj().add("on", on).add("cinematic", cine).add("talk", talk).add("moving", moving).add("stands_still", stands).add("waits", explore::scene_look().waits)
                                         .add("at", explore::scene_look().at).add("level", game::current_level()));
        }
        const double skip = st["skip_s"].as_number(-1);
        if (on && skip >= 0 && g.step_t - began >= skip && !explore::scene_look().waits && (asked < 0 || g.step_t - asked > 10.0)) { asked = g.step_t; log().write("tr_scene_skip", JsonObj().add("scene", key)); game::skip_cinematic(); }
        if (on && skip >= 0 && g.step_t - began >= skip && explore::scene_look().ahead && asked < 0) { asked = g.step_t; log().write("tr_scene_skip", JsonObj().add("scene", key).add("held", true)); explore::wish_to_skip(); }
        if (talk && !stands && g.step_t >= turn) { turn = g.step_t + 1.5; if (explore::choice_pending()) game::choose_dialogue(0); else game::next_dialogue_line(); }
        if (on || cine || talk || moving || stands || game::map_change_in_progress() || !game::explore_pawn()) calm = -1; else if (calm < 0) calm = g.step_t;
        if (seen >= static_cast<int>(st["least"].as_int(1)) && calm >= 0 && g.step_t - calm >= st["calm_s"].as_number(12)) { bodies_after(); next_step("done"); return; }
    } else if (what == "message_box") {
        // What a crashed game looks like to Windows: a message on the screen and a game that doesn't run on. It closes by itself after "s".
        std::thread([close = st["s"].as_number(6)] {
            Sleep(static_cast<DWORD>(close * 1000));
            if (HWND h = FindWindowW(L"#32770", L"E33Coop test")) PostMessageW(h, WM_CLOSE, 0, 0);
        }).detach();
        MessageBoxW(nullptr, L"This closes by itself in a few seconds.", L"E33Coop test", MB_OK);
        next_step("done");
    } else if (what == "lose_body") {
        // The game destroys the body of the other player's hero and throws it away "gc_after" s later, as after the cutscene that brought the host down on
        // 2026-12-31 (D61). Then the old address is used once on purpose: the mod has to refuse it. "hero" only, without "gc_after": just counts the bodies.
        static std::vector<UObject*> gone;
        static bool thrown = false, counted = false;
        const double gc_after = st["gc_after"].as_number(-1), over = gc_after < 0 ? 0 : gc_after + 10;
        const std::wstring cls = ue::from_utf8("BP_Pawn_AICompanion_" + st["hero"].as_string("Lune") + "_C");
        if (first) {
            gone.clear();
            thrown = counted = false;
            if (gc_after >= 0) {
                gone = game::actor_instances(cls);
                for (UObject* o : gone) if (ue::Call c(o, STR("K2_DestroyActor")); c) c.invoke();
                log().write("tr_lose_body", JsonObj().add("bodies", static_cast<int64_t>(gone.size())).add("left", static_cast<int64_t>(game::actor_instances(cls).size())));
            }
        }
        if (gc_after >= 0 && !thrown && g.step_t >= gc_after) {
            thrown = true;
            if (ue::Call c(ue::find_object(STR("/Script/Engine.Default__KismetSystemLibrary")), STR("CollectGarbage")); c) c.invoke();   // done at the end of this frame
        }
        if (thrown && !counted && g.step_t >= gc_after + 1) {
            counted = true;
            int there = 0, called = 0;
            for (UObject* o : gone) {
                if (ue::live(o)) ++there;   // something else may have that address by now
                else if (ue::Call c(o, STR("K2_GetActorLocation")); c && c.invoke()) ++called;
            }
            log().write("tr_body_gone", JsonObj().add("bodies", static_cast<int64_t>(gone.size())).add("still_there", there).add("called", called));
        }
        if (g.step_t < over) return;
        int hidden = 0;
        const auto now = game::actor_instances(cls);
        for (UObject* o : now) if (ue::get_bool(o, STR("bHidden"))) ++hidden;
        log().write("tr_bodies", JsonObj().add("bodies", static_cast<int64_t>(now.size())).add("hidden", hidden).add("after", gc_after >= 0 ? "destroyed" : "scene"));
        next_step("done");
    } else if (what == "shot_target") {
        static UObject* target = nullptr;
        static double seen_at = -1, hit_at = -1, from[3]{};
        static int kinds = 0;
        if (first) {
            seen_at = hit_at = -1;
            kinds = explore::shot_kinds();   // without the button's, which comes with it
            target = nullptr;
            using namespace RC::Unreal;
            UObject* pawn = game::explore_pawn();
            UObject* cls = game::load_class_path("/Game/LevelTools/FreeAimTargets/BP_FreeAimTarget_Button.BP_FreeAimTarget_Button_C");
            UObject* gps = ue::find_object(STR("/Script/Engine.Default__GameplayStatics"));
            double at[3]{};
            ue::Call b(gps, STR("BeginDeferredActorSpawnFromClass"));
            if (!pawn || !cls || !b || !game::location(pawn, at)) { fail("shot_target: no hero or no such class"); return; }
            std::copy(at, at + 3, from);
            alignas(16) double t[12] = {0, 0, 0, 1, at[0] + 400, at[1], at[2] + 150, 0, 1, 1, 1, 0};   // FTransform: turn, place, size
            if (b.param_size(STR("SpawnTransform")) != sizeof t) { fail("shot_target: size of FTransform"); return; }
            b.set_object(STR("WorldContextObject"), pawn).set_object(STR("ActorClass"), cls).set_raw(STR("SpawnTransform"), t)
                .set_int(STR("CollisionHandlingOverride"), 1).set_object(STR("Owner"), nullptr).set_int(STR("TransformScaleMethod"), 1);
            if (b.invoke()) target = b.out_object(STR("ReturnValue"));
            if (!target) { fail("shot_target: nothing appeared"); return; }
            if (ue::Call f(gps, STR("FinishSpawningActor")); f) f.set_object(STR("Actor"), target).set_raw(STR("SpawnTransform"), t).set_int(STR("TransformScaleMethod"), 1).invoke();
            log().write("tr_shot_target", JsonObj().add("class", ue::short_name(target->GetClassPrivate())).add("kinds", kinds));
        }
        // The hero walks some meters and stops: then the mod looks for new kinds, and hooks what it finds within a second. Never seen: shot at all the same after 25 s.
        if (g.step_t > 5 && g.step_t < 9) {
            double at[3]{};
            UObject* pawn = game::explore_pawn();
            const bool stuck = g.step_t > 7 && game::location(pawn, at) && std::hypot(at[0] - from[0], at[1] - from[1]) < 400;
            if (pawn && (g.step_t < 7 || stuck)) game::move_pawn(pawn, stuck ? 0.55 : -0.55, stuck ? -0.83 : 0.83, 1);
        }
        if (seen_at < 0 && g.step_t > 9 && explore::shot_kinds() > kinds) { seen_at = g.step_t; log().write("tr_shot_kind", JsonObj().add("kinds", explore::shot_kinds()).add("after_s", g.step_t)); }
        if (hit_at < 0 && ((seen_at >= 0 && g.step_t - seen_at > 2) || g.step_t > 25)) {
            hit_at = g.step_t;
            if (!ue::in_use(target)) { fail("shot_target: the target is gone"); return; }
            log().write("tr_shot", JsonObj().add("ok", explore::shoot(target)).add("after_s", g.step_t));
        }
        if (hit_at >= 0 && g.step_t - hit_at > st["s"].as_number(8)) next_step("done");
    } else if (what == "stays_free") {
        // The other player is in a scene that never comes here: the game may not stand still for it (D60).
        static double stood = 0, was = 0;
        if (first) { stood = 0; was = g.step_t; }
        if (game::is_game_paused()) stood += g.step_t - was;
        was = g.step_t;
        if (g.step_t >= st["s"].as_number(30)) { log().write("tr_stays_free", JsonObj().add("s", g.step_t).add("stood_still_s", stood)); next_step("done"); return; }
    } else if (what == "skip_cinematic") {
        // Seulement une fois la séquence commencée (OnSequenceStarted, ~4 s après le déclenchement) : passée plus tôt,
        // la cinématique ne se terminait jamais (2026-10-20).
        if (first) { g.seq_since = -1; g.next_skip = 0; }
        if (explore::sequence_playing() && g.seq_since < 0) g.seq_since = g.step_t;
        // Le jeu ignore un skip juste après le début de la séquence (vu le 2026-10-20) : on réessaie toutes les 2 s.
        if (g.seq_since >= 0 && !explore::sequence_playing() && !game::playing_cinematic()) {
            ++g.metrics["cinematics_skipped"];
            next_step("skipped");
        } else if (g.seq_since >= 0 && g.step_t - g.seq_since >= st["after_s"].as_number(0) && g.step_t >= g.next_skip) {
            g.next_skip = g.step_t + 2.0;
            UObject* cs = ue::get_object(game::controller(), STR("BP_CinematicSystem"));
            if (!game::skip_cinematic()) { fail("skip_cinematic failed"); return; }
            ++g.metrics["skip_attempts"];
            log().write("tr_skip_cinematic", JsonObj().add("t", g.step_t)
                                                 .add("paused", ue::get_bool(cs, STR("CinematicPaused"))).add("skipping", ue::get_bool(cs, STR("IsSkippingCinematic")))
                                                 .add("transition", ue::get_bool(cs, STR("IsInTransition"))).add("started", ue::get_bool(cs, STR("SequenceStarted"))));
        }
    } else if (what == "scene_pair") {
        static int part = 0, ends = 0;
        static double at = 0, next = 0, was = -1, stood = 0, went = 0;
        static bool playing = false;
        if (first) { part = ends = 0; at = next = stood = went = 0; was = -1; playing = false; }
        const bool on = explore::sequence_playing();
        if (playing && !on) ++ends;
        playing = on;
        UObject* cs = ue::get_object(game::controller(), STR("BP_CinematicSystem"));
        const bool paused = ue::get_bool(cs, STR("CinematicPaused"));
        if (g.step_t < next) return;
        next = g.step_t + 0.25;
        const auto look = explore::scene_look();
        log().write("tr_scene_at", JsonObj().add("at", look.at).add("waits", look.waits).add("on", on).add("paused", paused).add("ends", ends).add("part", part));
        const double step = look.at - was;
        was = look.at;
        auto call = [&](const wchar_t* fn) { if (ue::Call c(cs, fn); cs && c) c.invoke(); };
        auto say = [&](const char* name) { log().write("tr_scene_pair", JsonObj().add("what", name).add("at", look.at).add("paused", ue::get_bool(cs, STR("CinematicPaused")))); };
        const double t = g.step_t - at;
        auto go = [&](const char* name) { say(name); ++part; at = g.step_t; };
        switch (part) {
        case 0:
            if (!on || look.at <= 1.0 || look.waits) break;
            go("plays");
            if (st["until"].as_string("") == "plays") next_step("done");
            break;
        case 1: stood = look.waits ? stood + 0.25 : stood; if (stood >= 2.0 || t > 40) go("other_paused"); break;             // the other player's pause
        case 2: went = step > 0.1 ? went + 0.25 : 0; if (went >= 3.0 || t > 40) { call(STR("PauseCinematic")); go("own_pause"); } break;
        case 3: if (t > 4) { call(STR("PauseCinematic")); go("pause_again"); } break;                                           // does the same call end the pause?
        case 4:
            if (t < 4) break;
            if (!paused && t < 6) { call(STR("PauseCinematic")); break; }   // the game takes a skip only while its own pause is on
            call(STR("SkipCinematic"));
            go("wants_skip");
            break;   // the other player hasn't said so yet
        case 5: if (ends >= 1) go("skipped"); else if (t > 30) { say("never_skipped"); next_step("no skip"); return; } break;
        case 6: if (ends >= 2) go("title_over"); else if (t > 60) { say("no_title"); next_step("no title"); return; } break;
        default: if (t > 25) { next_step("done"); return; }
        }
    } else if (what == "to_flag") {   // beside the closest expedition flag, where heroes are leveled up, or "actor": somebody of that class
        UObject* pawn = game::explore_pawn();
        double me[3]{}, best = 1e18, at[3]{};
        std::string name, why = "nothing of that kind here";
        const std::string kind = st["actor"].as_string("BP_jRPG_SavePointDialog_C");
        if (pawn && game::location(pawn, me))
            for (UObject* o : game::actor_instances(ue::from_utf8(kind).c_str())) {
                double p[3]{};
                if (!game::location(o, p)) continue;
                const double off = std::hypot(p[0] - me[0], p[1] - me[1]);
                log().write("tr_flag", JsonObj().add("name", ue::short_name(o)).add("off", std::round(off)).add("x", std::round(p[0])).add("y", std::round(p[1])).add("z", std::round(p[2])));
                if (off < best) { best = off; name = ue::short_name(o); std::copy(p, p + 3, at); }
            }
        bool ok = false;
        for (int i = 0; i < 16 && !name.empty() && !ok; ++i) {
            const double a = i * 3.14159265358979 / 4, r = i < 8 ? 200 : 300;
            const double want[3] = {at[0] + r * std::cos(a), at[1] + r * std::sin(a), at[2]};
            double g3[3]{};
            why = "no walkable ground beside it";
            if (!hero_walk::walkable(want, g3) || std::abs(g3[2] - at[2]) > 200) continue;
            g3[2] += 95;
            ok = game::teleport_pawn(pawn, g3, std::atan2(at[1] - g3[1], at[0] - g3[0]) * 180.0 / 3.14159265358979);
        }
        log().write("tr_to_flag", JsonObj().add("ok", ok).add("flag", name).add("why", ok ? "" : why));
        next_step("done");
    } else if (what == "wait_key") {   // validation en jeu : le joueur termine le test (F9, fenêtre du jeu au premier plan)
        if (st["watch"].is_array()) {   // ["Lune","Frey"]: what a person changes on these heroes, once a second, as it is in the game right now
            static std::map<std::string, reflect::Leaves> last;
            static double next = 0;
            if (first) { last.clear(); next = 0; }
            if (g.step_t >= next) {
                next = g.step_t + 1.0;
                for (size_t i = 0; i < st["watch"].size(); ++i) {
                    const std::string who = st["watch"][i].as_string("");
                    uint64_t h = 0;
                    reflect::Leaves now;
                    if (!game::character_build(who, h, nullptr, nullptr, &now)) continue;
                    if (last.count(who) && last[who] != now)
                        log().write("tr_build_seen", JsonObj().add("hero", who).add("menu", builds::menu_open()).raw("now_before", reflect::diff_json(now, last[who], 12)));
                    last[who] = std::move(now);
                }
            }
        }
        DWORD pid = 0;
        GetWindowThreadProcessId(GetForegroundWindow(), &pid);
        if (pid == GetCurrentProcessId() && (GetAsyncKeyState(VK_F9) & 0x8000)) next_step("key");
    } else if (what == "mount") {   // banc d'essai de la monture : diagnostic, appels, déplacement du pion possédé (mount.cpp)
        if (mount::test_step(st, g.step_t, first, err)) next_step("done");
        else if (!err.empty()) { fail(err); return; }
    } else if (what == "hero_walk") {
        const bool over = hero_walk::step(st, first, g.step_t, dt, err);
        if (!err.empty()) { fail(err); return; }
        if (over) next_step("done");
    } else if (what == "measure") {   // the game's own numbers, see measure.hpp
        if (measure::step(st, first)) next_step("done");
    } else if (what == "tire") {   // for a rest (D67): heroes at half health, one healing item of each kind gone
        std::vector<std::pair<void*, void*>> pairs;
        reflect::map_pairs(game::gi(), STR("CharactersCollection"), pairs, nullptr, nullptr);
        for (auto& [k, v] : pairs)
            if (UObject* cd = *static_cast<UObject**>(v)) ue::set_double(cd, STR("CurrentHP"), (std::max)(1.0, std::floor(ue::get_double(cd, STR("CurrentHP"), 2) / 2)));
        std::map<std::string, int64_t> have;
        game::economy_sample(have);
        std::string took, e1;
        for (const char* k : {"item:PartyHealConsumable", "item:Consumable_Health_Level0", "item:Consumable_Energy_Level0", "item:Consumable_Revive_Level0"})
            if (have.count(k) && have[k] > 0 && game::economy_apply(k, -1, e1)) took += (took.empty() ? "" : ",") + std::string(k + 5);
        log().write("tr_tired", JsonObj().add("took", took).add("health", game::team_health()).add("beaten", game::beaten_until_rest()).add("err", e1));
        next_step("done");
    } else if (what == "request_pilot") {
        explore::request_pilot();
        next_step("requested");
    } else if (what == "end") {
        finish(true, "explore end");
    } else {
        fail("unknown explore step: " + what);
    }
}

bool active() { return g.phase != Phase::Off && g.phase != Phase::Done; }

void init()
{
    const auto& a = launch_args();
    if (a.test.empty()) return;
    std::string err;
    if (!load_scenario(a.test, err)) {
        log().write("tr_error", JsonObj().add("what", "scenario: " + err));
        g.errors.push_back("scenario: " + err);
        g.phase = Phase::WaitMenu;   // on écrira l'échec au premier tick
        return;
    }
    log().write("tr_init", JsonObj().add("scenario", g.sc.name).add("save", ue::to_utf8(g.sc.save)).add("encounter", ue::to_utf8(g.sc.encounter)));
    subscribe();
    set_phase(Phase::WaitMenu);
}

void tick(float dt)
{
    if (!active()) return;
    g.t += dt;
    g.phase_t += dt;
    ++g.frame;
    if (!g.errors.empty()) { finish(false, g.errors.front()); return; }
    if (g.t > g.sc.timeout_s) { fail(std::string("timeout in phase ") + phase_name(g.phase)); return; }
    // Fin de session (hôte parti, refus) : le jeu revient au menu principal ; le scénario conclut alors.
    if (g.sc.end_on_session_end && coop::session_ended()) {
        if (g.session_end_t < 0) g.session_end_t = g.t;
        if (game::main_menu() && g.t - g.session_end_t > 2.0) { ++g.metrics["back_to_title"]; finish(true, "session ended, back to title"); return; }
        if (g.t - g.session_end_t > 60.0) { finish(true, "session ended (title not reached)"); return; }
        return;
    }
    // Session finie (hôte parti) alors que le scénario attend encore : il ne peut plus réussir, échec après le délai
    // au lieu d'attendre timeout_s au menu (p4_session_client : faux hôte parti 4 s après le choix, 2026-10-24).
    if (g.sc.fail_after_session_end_s > 0 && coop::session_ended()) {
        if (g.session_end_t < 0) g.session_end_t = g.t;
        if (g.t - g.session_end_t > g.sc.fail_after_session_end_s) { fail("session ended before the scenario finished"); return; }
    }
    // Entrée injectée encore enfoncée hors combat : relâchée.
    if (g.spam.up_kind && g.phase != Phase::Battle && g.t >= g.spam.up_at) {
        if (HWND w = game_window()) { if (g.spam.up_kind == 1) send_key(w, g.spam.up_vk, true); else send_click(w, g.spam.up_fx, g.spam.up_fy, g.spam.up_kind == 3, true); }
        g.spam.up_kind = 0;
    }
    // Appuis de QTE programmés (temps réel)
    if (!g.presses.empty() && Clock::now() >= g.presses.front()) {
        g.presses.erase(g.presses.begin());
        ue::Call c(game::battle_manager(), STR("OnComboPressed"));
        if (c) c.invoke();
        ++g.metrics["combo_presses"];
        log().write("tr_combo_press", JsonObj(), g.turn);
    }
    if (g.t < g.next_poll && g.phase != Phase::Battle && g.phase != Phase::Explore) return;
    g.next_poll = g.t + 0.5;

    std::string err;
    switch (g.phase) {
    case Phase::WaitMenu:
        if (game::gi() && game::main_menu()) {
            if (g.menu_seen_t < 0) g.menu_seen_t = g.t;
            if (g.phase_t > 3.0 && g.t - g.menu_seen_t >= g.sc.title_hold_s) set_phase(Phase::LoadSave);
        }
        break;
    case Phase::LoadSave:
        if (g.sc.join) {   // client qui rejoint : le module coop charge l'instantané de l'hôte
            if (explore::joined()) set_phase(Phase::WaitWorld);
            else if (explore::sequence_playing() && g.sc.explore.size() > 0 && g.sc.explore[0]["do"].as_string("") == "scene_pair") set_phase(Phase::Explore);   // a new game with the host
            else if (g.phase_t > g.sc.join_timeout_s) fail("join: snapshot not loaded");
            break;
        }
        if (g.sc.new_game) {   // nouvelle partie ensemble : l'hôte attend ses clients au menu, puis lance la partie
            if (coop::connected_players() < g.sc.wait_players) break;
            if (!game::start_new_game(true, err)) { fail("start_new_game: " + err); return; }
            ++g.metrics["new_games_started"];
            set_phase(Phase::WaitWorld);
            break;
        }
        if (g.sc.host_copy) {   // copie coop : même chemin que F10 au menu principal
            if (!coopsave::install_copy(g.sc.save, "TestHost", err)) { fail("install_copy: " + err); return; }
            if (!coopsave::host_latest_copy(err)) { fail("host_copy: " + err); return; }
            set_phase(Phase::WaitWorld);
            break;
        }
        if (!game::load_save_slot(g.sc.save, err)) { fail("load_save: " + err); return; }
        set_phase(Phase::WaitWorld);
        break;
    case Phase::WaitWorld:
        // monde prêt : un contrôleur de monde existe, pas de changement de carte, et quelques secondes de stabilité
        if (game::controller() && !game::map_change_in_progress()) {
            // Early: a joining game starts the host's fight by itself 5 s after the world is ready, and needs the same heroes by then.
            static bool added = false;
            if (!added && (!g.sc.add_heroes.empty() || !g.sc.learn.empty()) && g.phase_t > 2.0 && game::hero_level("Lune") > 0) {
                added = true;
                for (const auto& n : g.sc.add_heroes)
                    if (!game::add_story_hero(n, static_cast<int>(game::hero_level("Lune")), err)) { fail("add hero: " + err); return; }
                for (const auto& [hero, skill] : g.sc.unequip) game::unequip_skill(hero, skill);
                for (const auto& [hero, skill] : g.sc.learn) {
                    std::string info;
                    const bool ok = game::learn_skill(hero, skill, info);
                    log().write("tr_learn", JsonObj().add("hero", hero).add("skill", skill).add("ok", ok).add("info", info));
                    if (!ok) { fail("learn " + skill + ": " + info); return; }
                }
                hero_skills::test_sure_crits(g.sc.sure_crits);
                for (const auto& [item, n] : g.sc.items) {
                    std::string why;
                    const bool ok = game::economy_apply("item:" + item, n, why);
                    log().write("tr_item", JsonObj().add("item", item).add("count", n).add("ok", ok).add("err", why));
                }
                if (!g.sc.learn.empty()) ui::skill_texts::log_all();
                // Same party outside the fight as in it, like a real game: the split between the players goes by it.
                std::vector<std::string> names;
                for (const auto& n : g.sc.party) names.push_back(ue::to_utf8(n));
                if (!names.empty() && !game::set_party_names(names, err)) { fail("set_party: " + err); return; }
                std::string party;
                for (const auto& n : game::party_names()) party += (party.empty() ? "" : ",") + n;
                builds::rebaseline();   // part of the save for this test, not a change made in a menu during the session
                log().write("tr_party", JsonObj().add("party", party));
                log().write("tr_team_menu", JsonObj().add("found", four::raise_team_menu()));   // only checks that the menu's limit is where the mod looks for it
            }
            // A boss with an arena of its own fights there: the fight starts in the arena closest to the hero, who is put into it, on every instance, and kept
            // there while its surroundings load. All other encounters stay where the save stands. "arena": "nearest" in the scenario leaves the boss there too.
            if (g.sc.explore.empty() && !g.sc.encounter.empty() && g.phase_t > 2.0 && g.sc.data["arena"].as_string("") != "nearest") {
                static bool looked = false, there = false;
                static double spot[3]{};
                if (!looked) {
                    looked = true;
                    std::string all;
                    UObject* arena = game::own_arena(ue::to_utf8(g.sc.encounter), all);
                    there = arena && game::location(arena, spot);
                    log().write("tr_arena", JsonObj().add("own", there ? ue::short_name(arena) : std::string()).add("x", spot[0]).add("y", spot[1]).add("z", spot[2]).add("all", all));
                }
                UObject* pawn = there && !game::in_battle() ? game::explore_pawn() : nullptr;
                if (pawn) {
                    game::passive_world_enemies();   // the boss itself may stand there
                    const double at[3] = {spot[0], spot[1], spot[2] + 100};
                    game::teleport_pawn(pawn, at, 0);
                }
            }
            static bool built = false;
            if (!built && g.phase_t > (coop::role() == coop::Role::Client ? 2.5 : 5.0)) {   // a joining game: before the host's fight starts by itself, see above
                built = true;
                if (!measure::apply_builds(g.sc.builds, err)) { fail(err); return; }
                measure::set_enemy_level(ue::to_utf8(g.sc.encounter), g.sc.enemy_level);
                if (g.sc.builds.is_object()) builds::rebaseline();
            }
            if (g.phase_t > 8.0) set_phase(g.sc.explore.empty() ? Phase::Trigger : Phase::Explore);
        } else {
            g.phase_t = 0;
        }
        break;
    case Phase::Trigger:
        if (coop::role() == coop::Role::Client) {   // le client attend le combat de l'hôte
            if (coop::connected_players() > 0) set_phase(Phase::WaitBattle);
            break;
        }
        if (coop::connected_players() < g.sc.wait_players) break;
        if (cmdline::arg(L"e33solo") == L"1" && !coop::active() && g.phase_t < 30.0) break;   // the mod turns itself on once the save is loaded
        if (g.sc.data["late_hero"].as_bool(false)) {   // as in the story before the first Portier: the hero given away in F5 was alone in the team, the other one joins right before the fight
            static int step = 0;
            static double next = 0;
            const bool first = step == 0;
            if (!first && g.t < next) break;
            std::vector<std::string> names;
            for (const auto& n : g.sc.party) names.push_back(ue::to_utf8(n));
            std::string how;
            auto team = [&](const std::vector<std::string>& t) { if (!game::set_party_names(t, err)) { fail("set_party: " + err); return false; } return true; };
            auto press = [&](const char* k) { how += std::string(k) + (hero_menu::press(k) ? "+ " : "- "); };
            ++step;
            if (first) { next = g.t + 4; break; }                                          // both heroes get their player
            if (step == 2) { if (!team({names.at(0)})) return; next = g.t + 3; break; }     // the second one isn't there yet
            if (step == 3) { press("open"); press("right"); next = g.t + 4; }               // F5: the only hero goes to the other player
            if (step == 4) { press("open"); next = g.t + 2; }
            if (!how.empty()) { log().write("tr_give", JsonObj().add("keys", how)); break; }
            coop::delay_heroes_check(5);   // the fight begins before the mod looks at the new team, as on 2027-01-01
            if (!team(names)) return;
        }
        if (!game::trigger_battle(g.sc.encounter, g.sc.battle_party.empty() ? g.sc.party : g.sc.battle_party, err)) { fail("trigger_battle: " + err); return; }
        set_phase(Phase::WaitBattle);
        break;
    case Phase::WaitBattle:
        if (g.phase_t > (coop::role() == coop::Role::Client ? 300.0 : 60.0)) fail("battle did not start");
        break;
    case Phase::Battle:
        tick_free_aim();
        if (!g.sc.manual && g.sc.data["cards"].as_string("") != "mod") tick_tutorial_card();   // "mod": this player only watches, the mod has to close them
        if (g.sc.spam_local_input && coop::active()) tick_spam();
        // Menu pause que le scénario n'a pas demandé (le jeu se met en pause quand sa fenêtre perd le focus, vu le
        // 2026-10-20 sur p3_party_client) : refermé, sinon le combat reste bloqué jusqu'au délai du test.
        if (!g.sc.manual && g.pause_until <= 0 && g.frame % 15 == 0 && game::pause_menu_visible()) {
            ue::Call c(ue::get_object(game::controller(), STR("PauseMenuWidget")), STR("OnResumeClicked"));
            if (c) c.invoke();
            ++g.metrics["unexpected_pauses"];
            log().write("tr_unexpected_pause_closed", JsonObj(), g.turn);
        }
        if (g.pause_until > 0 && g.t >= g.pause_until) {   // menu pause du scénario : refermé par « Reprendre »
            g.pause_until = 0;
            ue::Call c(ue::get_object(game::controller(), STR("PauseMenuWidget")), STR("OnResumeClicked"));
            if (c) c.invoke();
            log().write("tr_pause_close", JsonObj().add("menu_visible", game::pause_menu_visible()), g.turn);
        }
        // Fuite : le jeu revient à l'exploration sans StartBattleEndFlow.
        if (g.battle_from_explore && g.frame % 30 == 0 && g.phase_t > 5.0 && !game::in_battle() && game::explore_pawn()) { resume_explore("left battle"); break; }
        // Menu pause ouvert (le nôtre ou celui d'un autre joueur : jeu en pause) : aucune action avant la reprise.
        // Héros repris à un joueur parti pendant son tour (phase 5) : le « joueur » de l'hôte le joue.
        if (g.pending_action_at < 0 && g.planned_turn != g.turn && !g.sc.manual) {
            UObject* cur = game::current_character();
            if (cur && game::is_player(cur) && coop::active() && coop::controls_spot(game::spot(cur)) && !coop::action_forced(game::spot(cur)) &&
                !ue::get_bool(game::battle_manager(), STR("HasActiveCounterAttack"))) {
                g.planned_turn = g.turn;
                g.pending_actor = cur;
                g.pending_action_at = g.t + g.sc.action_delay_s;
                ++g.metrics["takeover_turns"];
                log().write("tr_takeover_turn", JsonObj().add("actor", game::char_class(cur)), g.turn);
            }
        }
        if (g.pending_action_at >= 0 && g.t >= g.pending_action_at && (game_stopped() || frozen_look::showing())) {   // or the trial of icy looks runs: same camera for all
            g.pending_action_at = g.t + 0.5;
            break;
        }
        if (g.pending_action_at >= 0 && g.t >= g.pending_action_at) {
            g.pending_action_at = -1;
            if (game::current_character() != g.pending_actor) { log().write("tr_action_skipped", JsonObj().add("why", "actor changed"), g.turn); break; }
            if (frost::turn_missed()) { log().write("tr_action_skipped", JsonObj().add("why", "frozen"), g.turn); break; }
            if (coop::action_forced(game::spot(g.pending_actor))) { log().write("tr_action_skipped", JsonObj().add("why", "forced by the host (turn timer)"), g.turn); break; }
            play_turn(g.pending_actor);
        }
        break;
    case Phase::Ending: {
        // Attendre la fin de combat complète (récompenses tirées et comparées), bornée.
        const bool done = coop::active() ? coop::battle_finalized() : (g.rewards_rolled || g.end_result != game::EndVictory);
        if ((done && g.t >= g.end_at) || g.t >= g.end_at + 15.0) {
            if (g.battle_from_explore) {
                // "stay_on_victory": a player who never presses on. The mod has to close the screen once the other player needs them (D59).
                if (g.end_result == game::EndVictory && g.sc.data["stay_on_victory"].as_bool(false)) {
                    const bool there = game::in_battle();
                    if (there && g.t < g.end_at + 90.0) break;
                    log().write("tr_victory_left", JsonObj().add("ok", !there).add("after_s", g.t - g.end_at));
                    resume_explore(there ? "victory screen still open" : "battle ended");
                    break;
                }
                // Écran de victoire (« On continue ») : refermé comme le ferait le joueur, sinon le jeu reste en combat.
                if (g.end_result == game::EndVictory) {
                    ue::Call c(game::battle_manager(), STR("OnVictoryScreenClosedFlow"));
                    if (c) c.invoke();
                    ++g.metrics["victory_screens_closed"];
                }
                resume_explore(done ? "battle ended" : "battle ended (end flow incomplete)");
                break;
            }
            finish(true, done ? "battle ended" : "battle ended (end flow incomplete)");
        }
        break;
    }
    case Phase::Explore:
        run_explore_step(dt);
        break;
    default:
        break;
    }
}

} // namespace e33::testrunner
