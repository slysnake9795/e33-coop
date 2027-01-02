// Session et exploration (phase 4, D12) : rejoindre une partie (instantané de l'hôte), pilote unique suivi par les
// autres instances, interactions et choix de dialogue rejoués, transitions de niveau, barrière à la fin des
// cinématiques et dialogues, pause partagée en combat. Le réseau reste dans coop.cpp (fonctions fournies ici).
#pragma once

#include <cstdint>
#include <functional>
#include <string>

#include "../protocol/messages.hpp"

namespace RC::Unreal { class UObject; }

namespace e33::explore {

struct Net {
    std::function<void(const proto::Message&, bool reliable)> publish;            // hôte : à tous les clients ; client : à l'hôte
    std::function<void(uint8_t player, const proto::Message&)> send_to;           // hôte : à un client
    std::function<void(const proto::Message&, uint8_t origin, bool reliable)> relay;   // hôte : à tous sauf origin
    std::function<void(const char* counter, int n)> bump;
    std::function<std::string(uint8_t player)> name_of;                          // nom affiché d'un joueur
    std::function<uint8_t(const std::string& hero)> owner_of;                    // the player who has this hero
    // Combat coop engagé ici (client : BattleStart de l'hôte reçu ou combat en cours ; hôte : combat en cours). La
    // barrière narrative ne tient plus : le démarrage coordonné (BattleReady) prend le relais.
    std::function<bool()> battle_engaged;
    std::function<int()> sole_player;                                            // the player who has every hero of the fight that is on, -1: several, or no fight
};

void init(bool host, bool want_join, const Net& net);   // want_join : client qui rejoint la partie de l'hôte
void reset();                                           // retour au mode neutre (D18) : inactif, état remis à zéro
void set_player_id(uint8_t id);
void on_peer_accepted(uint8_t player, bool wants_join);   // hôte
void on_peer_left(uint8_t player);                        // hôte
bool peer_in_game(uint8_t player);                        // hôte : client entré dans la partie (ou session sans « rejoindre »)
void on_session_end();                                    // client : session finie (entrées et pause rendues)
// Pause du jeu entier partagée entre plusieurs raisons (barrière narrative, pause d'un autre joueur, démarrage de
// combat coordonné) : le jeu est en pause tant qu'une raison la tient, et elle est réappliquée si le jeu l'enlève.
void hold_pause(const char* reason, bool on);
bool pause_held(const char* reason);
bool handle(uint8_t from, const proto::Message& m);       // true si le message est consommé ici
void tick(double now);
void subscribe();

// Client: the game wants to load the co-op game again (host gave up a battle, or a fight lost alone here). The file on disk is
// the host's game as it was when this player joined, so a fresh one is asked for; it arrives and loads like a join.
// false: not a player in the host's game (host, no session): the caller loads the file itself.
bool ask_host_game(const std::string& why);
bool host_game_coming();      // client: a fresh game was asked for or is on its way
bool joined();                // client : instantané chargé et monde prêt
int joined_players();         // hôte : clients entrés dans la partie
uint8_t pilot();
bool is_pilot();
bool claim_lead(const char* why);   // free walking: this player starts something and takes the lead for it. true: leads (now)
std::string enemy_shown();    // tests: the closest enemy that another player's game runs, as JSON; empty: none
bool enemies_here();          // the world's enemies hunt in this player's game
bool shared();                // exploration partagée (hôte : un client entré ; client : entré dans la partie)
void request_pilot();         // demande la main (touche F8, test runner)
bool choice_pending();        // question de dialogue posée ici, sans réponse
bool sequence_playing();
void wish_to_skip();   // like Esc held while this game stands still for the other player
std::string scene_key_here();         // the cutscene that began here last
std::string run_game_action(const std::string& path);   // tests: "ran", or why not
bool between_two_scenes();
struct SceneLook { double at = -1; bool waits = false;  bool ahead = false; };
SceneLook scene_look();   // where the cutscene is (s, -1: none), and whether it stands still for another player      // séquence de cinématique en cours (OnSequenceStarted … OnSequenceFinished)
void note_event();           // something has just changed the world here on purpose: what is compared or read regularly starts anew
double last_event_age();     // secondes depuis le dernier événement d'exploration (interaction, choix, transition, combat, narration)
void talk_goes_to_fight();          // this player's talk starts its fight now: the others, who may be at the last line, go on too
int talk_line();                     // the line that the talk here is at
std::string needs_me(double since, int& who);   // what the others need this player for, who is on the victory screen since then (D59). Empty: nothing
bool others_in_scene();              // another player is in a talk or a cutscene
bool free_paused_game();             // the game stands still and nobody wants it to (left over from a card): it runs again. true: it did
int shot_kinds();                   // kinds of shot targets that are watched in this level (test runner)
bool shoot(RC::Unreal::UObject* target);   // test runner: a shot of this player hits that target
bool card_open();                    // a tutorial card of the game stands on the screen here, in a fight
void set_share_tutorial(bool on);   // -e33tutorialpause=0 : une carte de tutoriel ouverte n'arrête plus les autres
bool local_paused();          // pause d'ici : menu pause, ou carte de tutoriel ouverte en combat
bool remote_paused();         // jeu mis en pause ici par la pause d'un autre joueur (combat)
double follow_error();        // suiveur : dernier écart au pilote (u), -1 si inconnu
bool local_moving();          // pion local (pilote ou suiveur) en mouvement (> 150 u/s) : tâches lourdes reportées
bool motion_recent();         // pilote vu d'ici ou pion local en mouvement (> 50 u/s) dans la dernière demi-seconde
bool calm(double secs);       // point sûr sans événement d'exploration depuis secs (copie coop, coopsave)
// Dernier ennemi du monde qui a lancé un combat ici (nom d'acteur, engagement), pour BattleStart.
std::string take_world_enemy();   // vide si le combat n'a pas été lancé par un ennemi du monde à l'instant

} // namespace e33::explore
