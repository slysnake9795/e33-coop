// Partie interne du module d'exploration, partagée entre ses fichiers (explore*.cpp). Ne pas inclure ailleurs.
// Découpage de l'ancien explore.cpp (2026-10-25) : même code, réparti par thème.
#pragma once

#include "explore.hpp"

#include "builds.hpp"
#include "coopsave.hpp"
#include "mount.hpp"
#include "presence.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cmath>
#include <initializer_list>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <set>
#include <string_view>
#include <vector>

#include "../common/cmdline.hpp"
#include "../common/jsonlog.hpp"
#include "../common/prof.hpp"
#include "../common/scene_wait.hpp"
#include "../common/world_diff.hpp"
#include "../hooks/game.hpp"
#include "../hooks/hookbus.hpp"
#include "../hooks/reflect.hpp"
#include "../hooks/log.hpp"
#include "../hooks/ue.hpp"

#include <Unreal/Hooks.hpp>
#include <Unreal/UClass.hpp>
#include <Unreal/UFunction.hpp>
#include "../ui/ui.hpp"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define NOGDI
#include <Windows.h>
#include <shellapi.h>

using RC::Unreal::UObject;
using RC::Unreal::UFunction;

namespace e33::explore::detail {

constexpr const wchar_t* kHostSnapshotSlot = L"e33coop/snapshot";   // hôte : instantané envoyé

constexpr const wchar_t* kCoopSlot = L"e33coop/host";               // client : emplacement coop (jamais ses saves solo)

constexpr double kPilotPeriod = 0.05;                               // PilotState ~20 par seconde

constexpr double kPollPeriod = 0.2;                                 // dialogues, cinématiques, menu pause

constexpr double kTeleportDistance = 800;                           // écart au-delà duquel le suiveur est téléporté

constexpr double kOpeningMax = 600;   // s: the end of the opening of a new game, for a PC that is still loading or in it (D49)

constexpr double kIntroMax = 900;         // nouvelle partie : intro comptée comme cinématique au plus 15 min (filet si sa fin n'est pas vue)


// InGame : client accepté sans « rejoindre » (tests de combat) : il participe d'emblée, sans instantané.
enum class JoinState { None, Pending, Waiting, Sent, Joined, InGame };

// resync : client entré qui a demandé un nouvel instantané ; il reste dans la partie (combats compris) jusqu'à l'envoi.
struct PeerJoin { JoinState state = JoinState::None; double since = 0; bool wait_sent = false; bool resync = false; };

struct Inbound {                                  // client : instantané en cours de réception
    uint32_t xfer = 0;
    uint32_t size = 0;
    uint64_t hash = 0;
    std::string level;
    std::vector<uint8_t> data;
    uint32_t received = 0;
};

struct S {
    bool host = false;
    bool active = false;
    Net net;
    uint8_t me = 0;
    double now = 0;
    // Rejoindre
    bool want_join = false;
    std::map<uint8_t, PeerJoin> peers;            // hôte
    uint32_t next_xfer = 1;
    std::optional<Inbound> inbound;               // client
    enum class ClientJoin { None, Receiving, Loading, WaitWorld, Joined } cj = ClientJoin::None;
    double cj_since = 0;
    double follow_asked_at = -1, menu_since = -1, menu_look = 0;   // client: the host began a new game before this one was at its menu (follow_new_game)
    double game_asked_at = -1;                    // client: fresh game asked from the host (ask_host_game), not offered yet
    double world_stable = 0;
    uint32_t joined_xfer = 0;
    double cj_calm_since = -1;                    // client : début du calme (ni dialogue ni cinématique) avant de charger
    int cj_load_tries = 0;                        // client : chargements demandés pour cet instantané
    double cj_next_diag = 0;                      // client : prochain journal de l'attente du monde
    int join_stuck_test = 0;                      // test : -e33joinstuck=N, monde vu « pas prêt » pendant les N premiers chargements
    int cj_loads_total = 0;                       // client : chargements demandés dans la session (tous instantanés)
    // Pilote
    uint8_t pilot = 0;
    uint32_t pilot_seq = 0;
    double next_pilot_send = 0;
    std::optional<proto::PilotState> last_pilot;  // suiveur
    double last_pilot_at = 0;
    double follow_error = -1;
    // Sprint du suiveur (2026-10-22 : le pilote sprinte à ~720 u/s, le suiveur restait en course à ~350 u/s et était
    // téléporté toutes les ~2,2 s à 800 u d'écart : les « freeze » vus quand l'hôte court). Suivi : FollowCtl (D23).
    bool follow_sprint = false;                   // sprint demandé au pion suiveur
    bool sprint_touched = false;                  // le mod a déjà changé l'allure de ce pion
    int sprint_method = 0;                        // 2 SetDesiredGait (0 : échec)
    int gait_before = -1;                         // allure voulue avant le sprint (rendue ensuite)
    bool sprint_logged = false;
    // Vitesse du pion local (pilote ou suiveur), pour reporter les tâches lourdes pendant le mouvement
    double local_speed = 0;
    double local_speed_at = -1;
    double last_motion_at = -100;                 // pilote ou pion local en mouvement (> 50 u/s) pour la dernière fois
    // Client : resynchro (rechargement de 5-6 s) attendue jusqu'à l'arrêt du mouvement (essai du 2026-10-22 : deux
    // rechargements en plein sprint de l'hôte, vus comme des « freeze »).
    std::string resync_deferred;                  // parties en écart (vide : aucune demande en attente)
    double resync_deferred_since = -1;
    double level_mismatch_since = -1;
    // Changements de niveau (suiveur) : MapChange en attente, point d'apparition du pilote par niveau, niveau attendu
    std::optional<proto::MapChange> pending_map;
    std::map<std::string, std::string> map_spawns;
    std::string expect_level;
    double expect_level_at = -1;
    bool f8_down = false;
    // Interactions, dialogues, transitions (rejoués chez les suiveurs)
    uint32_t seq = 0;
    bool replaying = false;
    std::deque<proto::WorldInteract> interactions;
    std::deque<std::pair<proto::DialogueChoice, double>> choices;
    bool choice_pending = false;                  // question posée (StartChoice), pas encore répondue
    int choice_hover_sent = -1, choice_hover_want = -1, choice_hover_shown = -1;   // choix survolé (pilote / voulu / affiché ici)
    int choice_diag = 0;
    bool pick_open = false;                       // a dialogue asks for a hero here (arena fights)
    int pick_locked = -1;                         // that window's buttons: -1 not set yet, 0 on, 1 off (the other player picks)
    std::deque<std::pair<int, double>> picks;     // the leader's picks still to be made here (common/duel.hpp, 0: canceled)
    bool merchant_open = false, merchant_locked = false, merchant_close = false;   // fenêtre du marchand (pilote : ouverte ; suiveur : miroir posé, fermeture demandée)
    int merchant_sent = -1, merchant_want = -1, merchant_shown = -1;
    int merchant_buy = -1;            // suiveur : achat du pilote à rejouer (index de l'article)
    double merchant_seen_at = -1;     // suiveur : premier message du marchand du pilote (sélection), pour ouvrir la fenêtre
    bool merchant_open_tried = false; // suiveur : ouverture de secours déjà tentée pour cette visite
    bool sequence_playing = false;                // OnSequenceStarted reçu, pas encore OnSequenceFinished
    // Narration (barrière) et pause
    double next_poll = 0;
    bool local_narr = false;
    proto::NarrativeKind local_kind = proto::NarrativeKind::Dialogue;
    uint32_t narr_seq = 0;
    std::map<uint8_t, bool> remote_narr;
    std::map<uint8_t, double> remote_narr_since;  // début de la narration en cours de chaque autre joueur
    std::map<uint8_t, double> remote_narr_end;    // fin de la dernière narration de chaque autre joueur
    double local_narr_end = -1;                   // fin de la dernière narration d'ici
    bool local_pause = false;                     // menu pause, ou carte de tutoriel en combat : arrête aussi les autres
    bool share_tutorial = true;                   // -e33tutorialpause=0 : carte de tutoriel non partagée (ancien comportement)
    bool tutorial_open = false;
    double tutorial_since = -1, tutorial_world = -1, tutorial_next = 0, tutorial_scan_ms = 0;
    std::map<uint8_t, bool> remote_pause;
    std::map<uint8_t, int> remote_reads;          // pauses in this fight that each other player ended: cards they have read
    int cards_here = 0;                           // cards that came up here in this fight
    bool remote_paused_game = false;
    // Nouvelle partie ensemble : intro (vidéo d'ouverture) en cours ici, comptée comme une cinématique pour la barrière
    bool intro = false;
    double intro_since = -1;
    int intro_sequences_done = 0;                 // cinématiques du prologue terminées depuis le début de l'intro
    double intro_calm_since = -1;                 // pion jouable, sans cinématique, depuis
    // Nobody goes on alone (explore_together.cpp)
    std::set<uint8_t> new_game_with;              // new game together: who else is in it (known_players only knows them once they have joined)
    std::string gate_scene;                       // cutscene that has just begun here and waits for the others, empty: none
    struct Heard { uint8_t player = 0; double at = -1e9; } talk_on, scene_on;   // another player went on in a talk or a scene while this one was in a fight (needs_me)
    double gate_since = -1;
    double began_at = -1;                         // the cutscene that is on, or was last
    std::deque<std::string> scenes_seen;          // the last ones that began here
    std::map<uint8_t, proto::Reached> at_scene;   // the last cutscene that began at each other player's
    std::map<uint8_t, std::string> last_scene;    // the same, kept after its end: who had it and is through isn't asked about skipping
    struct ScenePlace { proto::ScenePos p; double at = 0; };
    std::map<uint8_t, ScenePlace> scene_place;    // how far each other player's cutscene is
    std::map<uint8_t, double> coming_at;          // last time each other player was on the way (loading, in a scene, in a menu)
    scenes::Book book;                            // which scene or talk everybody is in, and which ones began here
    scenes::EndWait end_wait;
    scenes::CatchUp catch_up;
    std::map<uint8_t, proto::SceneStart> start_of; // how the last scene of each other player began there
    std::map<uint8_t, proto::Reached> at_question; // the last question each other player got to, in their current talk
    std::map<uint8_t, proto::Reached> at_line;    // the same for lines
    int lines = 0;                                // lines of the current talk so far, here
    double line_at = -1;
    int questions = 0;                            // questions of the current talk so far, here
    double question_since = -1;
    bool question_held = false;                   // the leader's answer waits for the others
    // Combat d'exploration
    std::string last_enemy;
    int last_engage = 0;
    double last_enemy_at = -1;
    std::map<UObject*, int> removed_locomotion;   // suiveur : contextes de déplacement retirés -> priorité
    // Pause partagée (raisons) et robustesse (phase 5)
    std::set<std::string> pause_reasons;
    bool pause_applied = false;
    double last_chunk_at = -1;                    // client : réception de l'instantané en cours
    bool ended = false;
    // Hash d'état d'exploration
    double last_event_at = 0;
    double next_world_check = 0;
    uint64_t last_world_sent = 0;
    double last_world_sent_at = -1000;
    uint32_t world_seq = 0;
    std::optional<proto::WorldHash> pending_world;   // client : dernière empreinte de l'hôte, à comparer au calme
    double pending_world_at = 0;
    int world_mismatch_streak = 0;
    std::set<std::string> world_ignored;          // client : parties qu'un instantané n'a pas réparées (plus de resynchro)
    world_diff::Kept interacted_kept;             // client: things used on one PC only, known and left alone (D78)
    std::set<std::string> resync_parts;           // client : parties en écart de la dernière demande d'instantané
    double resync_at = -1;                        // client : instant de cette demande (-1 : aucune en cours)
    std::map<std::string, int> resync_failures;   // client : instantanés de suite qui n'ont pas réparé cette partie
    int perturb_gold = 0;                         // -e33perturbworld=N (test)
    double cj_joined_at = 0;
    double waited_since = -1;                     // joueur en retard : les autres ont fini depuis
    double last_world_compute = -1000;            // dernière lecture de l'état d'exploration (hôte et client)
    std::vector<proto::HashPart> last_world_parts; // hôte : dernière empreinte envoyée
    uint64_t copy_ok_hash = 0;                    // client : empreinte vérifiée égale à celle de l'hôte, copie coop à faire
    double copy_ok_at = -1;
    // Miroir des drapeaux du pilote et réparation sur place (D38)
    std::deque<proto::FlagSet> flags_in;          // suiveur : drapeaux du pilote à écrire ici (au point sûr)
    uint32_t flag_seq = 0;                        // pilote : n° du dernier FlagSet publié
    std::map<std::string, bool> flags_sent;       // pilote : dernière valeur publiée par drapeau
    struct Repair {
        enum class St { None, Requested, Received, Applied } st = St::None;
        uint32_t req = 0;                         // n° de la dernière demande (WorldLeavesRequest.seq)
        std::vector<std::string> parts;           // parties demandées
        std::string differ;                       // parties en écart (repli : instantané)
        double at = -1;                           // demande, réception complète ou application
        double event_mark = -1;                   // dernier événement juste après l'application
        std::map<std::string, std::vector<proto::LeafEntry>> leaves;   // feuilles de l'hôte par partie
        std::map<std::string, uint64_t> host_hash;
        std::map<std::string, std::set<uint16_t>> pages;
        std::map<std::string, uint16_t> pages_total;
        double blocked_until = -1;                // après un échec : instantané direct jusque-là
    } wr;
};
extern S s;

// Personnage affiché en exploration, par pion (hook de LoadAndActivateCharacter) : gardé hors session (le pion
// charge son personnage avant l'ouverture de la partie coop).
extern std::map<UObject*, std::string> g_char_of;
// Statistiques du suivi, journalisées toutes les 15 s (coop_follow_stats), pas une ligne par image.
struct FollowStats {
    double since = -1;
    // PilotState reçus (chez le suiveur)
    int rx = 0, rx_same_frame = 0, rx_gap_100 = 0, rx_gap_250 = 0, rx_gap_500 = 0, seq_lost = 0, rx_old = 0;
    double rx_gap_sum = 0, rx_gap_max = 0, last_rx = -1;
    uint32_t last_seq = 0;
    // Conduite du pion
    int ticks = 0, starts = 0, stops = 0, teleports = 0, sprints = 0;
    double err_sum = 0, err_max = 0, age_max = 0, pilot_speed_max = 0, own_speed_sum = 0, own_speed_max = 0;
    int own_speed_n = 0;
    double sprint_s = 0, sprint_gait_ok_s = 0, starved_s = 0, last_t = -1;
};

extern FollowStats fstats;
// --- Suivi fluide du pilote (2026-10-23, « freeze » vus par le client quand l'hôte court, D23) -------------
// Avant : cible extrapolée depuis la dernière position reçue + lissage exponentiel, échelle d'entrée approximative,
// sprint par SprintAction (sans effet sur le pion suiveur : repli SetDesiredGait après 0,6 s, retard de ~200 u jamais
// rattrapé puisque le suiveur n'allait pas plus vite que le pilote), téléportation fixe à 800 u.
// Maintenant :
//  - tampon d'interpolation : chaque position est placée à son instant d'envoi (PilotState.t_ms, horloge du pilote ;
//    à défaut l'instant de réception). Le pion vise la trajectoire du pilote telle qu'elle était kRenderDelay avant la
//    position la plus récente arrivée « à l'heure » (transit minimal) : courbe d'Hermite entre deux positions, sans la
//    gigue du réseau ; prolongée au plus kExtrapolateMax si une position tarde (pointe réseau) ;
//  - commande en vitesse : vitesse du pilote à cet instant + rattrapage proportionnel à l'écart. En course : échelle
//    d'entrée = vitesse voulue / MaxWalkSpeed. En sprint : allure voulue Sprint (SetDesiredGait, directement), entrée
//    pleine (l'ALS n'accorde le sprint qu'au-delà de 0,9) et MaxWalkSpeed = vitesse voulue (jusqu'à 1,2 x le sprint
//    pour rattraper un retard), rendue à l'ALS à la sortie du sprint ;
//  - téléportation seulement si elle se justifie : trou de données ou saut du pilote (« gap »), écart > 800 u qui ne
//    se résorbe pas en 1 s ou > 1600 u, pion bloqué 2 s, écart vertical > 400 u pendant 0,5 s ;
constexpr double kRenderDelay = 0.10;        // retard de rendu au-delà du transit minimal (horloge du pilote)

constexpr double kRenderDelayNoClock = 0.12; // sans horloge (ancien enregistrement) : instants de réception

constexpr double kExtrapolateMax = 0.5;      // position en retard (pointe réseau) : trajectoire prolongée au plus d'autant

constexpr double kFollowGain = 2.0;          // rattrapage : vitesse ajoutée par unité d'écart (1/s)

constexpr double kCatchUpMax = 1.2;          // vitesse maximale = 1,2 x sprint pendant un rattrapage

struct PilotSample { double t = 0; double pos[3]{}; double vel[3]{}; double yaw = 0; };

struct FollowCtl {
    std::deque<PilotSample> buf;            // positions du pilote, triées par instant d'envoi
    uint8_t pilot = 0xFF;
    std::string level;
    bool clock = false;                     // instants = horloge du pilote (sinon réception)
    double off = 0;                         // réception - envoi, minimal (s)
    int off_high = 0;
    double last_arrival = -1;
    double discontinuity_at = -100;         // trou de données / saut du pilote : téléportation « gap » permise
    double teleport_at = -100;
    double tp_from[3]{};                    // position du pion juste avant la dernière téléportation
    int tp_fails = 0;                       // téléportations annulées par le jeu d'affilée (pion revenu sur place)
    double tp_block_until = -1;
    // Conduite
    bool moving = false;
    bool sprint = false;
    double sprint_set = 0;                  // vitesse de sprint écrite (lissée)
    double ctl_last = -1;
    double next_gait_assert = 0;
    bool max_written = false;
    game::GaitSpeeds speeds{};
    bool speeds_ok = false;
    double speeds_at = -100;
    double far_since = -1, far_err0 = 0;
    double dz_since = -1;
    double stuck_since = -1;
    double follow_since = -1;               // pion conduit depuis
};
extern FollowCtl fc;

// Position et vitesse du pilote à l'instant r (horloge du tampon). starved : r au-delà de la dernière position ;
// stale : au-delà de la prolongation permise (pilote considéré arrêté là où on l'a prolongé).
struct Rendered { double pos[3]{}; double vel[3]{}; double yaw = 0; bool starved = false; bool stale = false; };

// --- Changements de niveau : mesures (2026-10-23) -------------------------------------------------
// Chez le suiveur, pour chaque MapChange du pilote : délai avant le début du chargement d'ici, nombre de chargements,
// durée du chargement d'ici, arrivée par rapport au pilote (sa première position dans le nouveau niveau), écart au pilote
// à la reprise du suivi et temps pour le rattraper, téléportations, arrêts, pause et images lentes du mod juste après
// l'arrivée. Une ligne coop_map_transition par transition, et des compteurs pour les scénarios (« max » en ms).
struct MapTrans {
    bool open = false;
    std::string level, spawn, how;   // how : followed, already (chargement déjà en route), same_level, deferred
    int expect_loads = 1;
    double rx_at = -1;               // MapChange reçu
    double load_at = -1;             // premier chargement d'ici (avant rx_at : pion passé par le même déclencheur)
    int loads = 0;                   // chargements commencés ici pendant la transition
    double arrived_at = -1;          // monde prêt ici, dans le niveau visé
    double pilot_at = -1;            // première position du pilote reçue dans le niveau visé
    double follow_at = -1, err0 = -1, caught_at = -1;   // premier suivi après l'arrivée, son écart, écart < 250 u
    int teleports = 0, starts = 0, stops = 0, mod_slow = 0, slow = 0;
    double paused_s = 0, mod_max_ms = 0;
    double ticked_s = 0;             // temps de jeu réel après l'arrivée (images < 0,5 s : sans les gels de chargement)
};

extern MapTrans mt;
extern bool load_in;
extern double load_fall_at;
extern double load_rise_at;
extern std::string load_dest;
extern double prev_now;
extern std::string tp_level;
extern bool tp_off;
extern double tp_at;
extern int tp_count;
struct MapMax { int delay = 0, late = 0, load = 0, err = 0, catchup = 0, paused = 0, mod = 0; };
extern MapMax mmax;

constexpr double kMapWindow = 12.0;   // fenêtre d'observation après l'arrivée (et celle du pilote)

// --- Entrées de déplacement d'un suiveur ------------------------------------------------------------
// Le pion d'un suiveur est conduit par le mod (AddMovementInput) : les touches de déplacement locales sont coupées
// en retirant les contextes de locomotion (même méthode qu'en combat, vu le 2026-10-20 : seul RemoveMappingContext
// coupe vraiment une touche). Caméra, menus et dialogues restent libres. Rendus quand on redevient pilote.
constexpr const wchar_t* kLocomotionContexts[] = {
    L"/Game/Gameplay/Inputs/InputMappingProfiles/IMC_Locomotion_Default_ALS.IMC_Locomotion_Default_ALS",
    L"/Game/Gameplay/Inputs/InputMappingProfiles/IMC_Locomotion_Crouch.IMC_Locomotion_Crouch",
    L"/Game/Gameplay/Inputs/InputMappingProfiles/IMC_Locomotion_CustomMovement.IMC_Locomotion_CustomMovement",
    L"/Game/Gameplay/Inputs/InputMappingProfiles/IMC_Locomotion_WorldMapCharacter.IMC_Locomotion_WorldMapCharacter",
    // Phase 5 : interactions du suiveur (touche d'interaction : PNJ, coffres…) et choix de dialogue pendant une question
    // (la réponse vient du pilote). Indices 4 et 5 : voir context_wanted_locked.
    L"/Game/Gameplay/Inputs/InputMappingProfiles/IMC_UI_Exploration.IMC_UI_Exploration",
    L"/Game/Gameplay/Inputs/InputMappingProfiles/IMC_UI_Dialogue.IMC_UI_Dialogue",
};

// --- Scènes synchronisées (2026-10-23) -------------------------------------------------------------
// Essai à deux PC du 2026-10-22 : le pilote déclenche une cinématique (zone traversée au bas de la corde) ; le suiveur,
// un peu derrière, n'atteint pas la zone, la barrière le fige, et il ne joue la scène qu'après la fin chez le pilote
// (« en décalé »). Le pilote publie donc la scène qu'il commence (TriggerCinematic) et sa cause ; le suiveur la
// déclenche aussitôt par la même zone (TryExecuteGameActionOnOverlap : état de la zone tenu par le jeu, pas de double
// lecture), sinon téléporte son pion sur la position du pilote au déclenchement (il traverse la même zone).
// La barrière ne sert plus qu'à attendre la fin ; son délai de grâce reste le filet (pair ancien, scène non retrouvée).
struct SceneSync {
    // Dernières causes possibles vues ici (pilote) : zone « au passage », interaction publiée, game action exécutée.
    std::string zone, zone_action; double zone_at = -1;
    std::string interaction; double interaction_at = -1;
    std::string action; double action_at = -1;
    std::string touched; double touched_at = -1;  // what this player pressed the key at, published or not
    std::string cine_key;                         // the last cutscene asked for here
    std::string cine_action;                      // the asset of the game action that asked for it: the same on every PC
    std::string talk;                             // scene_name of the last talk here, also once its cutscene has begun
    UObject* zone_in_call = nullptr;              // zone dans TryExecuteGameActionOnOverlap (pré -> post)
    uint32_t seq = 0;
    // Dernière cinématique commencée ici
    std::string local_scene; double local_scene_at = -1;
    // Suiveur : scène du pilote à déclencher ici
    std::optional<proto::SceneStart> pending; double pending_at = -1;
    std::optional<proto::SceneStart> contested; double contested_at = -1;   // client: the host's scene, came while this player had taken the lead
    std::string apart_key;                        // that talk of the leader: it isn't started here afterwards
    bool apart = false;                           // in another talk than the leader (both started one at once): one's own answers count here
    double scene_rx_at = -1;                      // dernier SceneStart reçu (mesure du retard)
    std::string acted_scene; double acted_at = -1; int acted_method = 0; bool acted_checked = true;
    // Everybody wants to skip: done here (tried again: the game ignores a skip that comes too early)
    double skip_at = -1, next_skip_try = 0; int skip_tries = 0; bool skip_seen_playing = false;
    double next_zone_look = 0;
    std::string skip_mine;                        // cutscene this player wants to skip
    std::map<uint8_t, std::string> skip_others;   // the same for the others
    bool skip_blocked = false;                    // the game's own skip was refused, its pause flag has to be put back
    // Mesures (tests) : début de la scène ici après le début chez un autre, fin ici après la fin chez lui
    std::map<uint8_t, double> remote_end_at;
    int ahead_max_ms = 0, lag_max_ms = 0, end_late_max_ms = 0, barrier_wait_max_ms = 0;
};

extern SceneSync sc;
extern DWORD g_explore_thread;
constexpr double kSceneCauseWindow = 60.0;   // cause retenue si vue dans la minute qui précède la cinématique

// --- Hash d'état d'exploration (phase 5) -----------------------------------------------------------
// L'hôte résume son état d'exploration (or, inventaire, objets du monde utilisés, ennemis vaincus, drapeaux de
// progression…) quand la partie est calme (point sûr, aucune interaction depuis quelques secondes). Chaque client
// compare au même point calme ; deux écarts de suite -> nouvel instantané au prochain point sûr (ResyncRequest).
struct WorldPart { const char* name; const wchar_t* field; };

constexpr WorldPart kWorldParts[] = {
    {"gold", L"Gold"}, {"inventory2", L"Inventory"},   // inventory2 : nouvelle empreinte (minuscules, sans tenues), 2026-10-23
     {"interacted2", L"InteractedObjects"}, {"battled", L"BattledEnemies"},
    {"flags", L"NamedIDsStates"}, {"gpe", L"GPE_States"}, {"cinematics", L"InteractedCinematics"}, {"dialogs", L"InteractedDialogs"},
};

// --- Fonctions internes (définies dans les explore*.cpp) ---
uint64_t fnv64(const std::vector<uint8_t>& b);
std::string scene_name(std::string key);
void sequence_began();
void on_reached(const proto::Reached& r);
bool skip_allowed();
void sequence_over();
void tell_newcomers(const proto::NarrativeState& n);
void question_asked();
void told_apart();
bool ahead_at_question(uint8_t player);
void line_began();
void lines_over();
bool lines_led();
void together_tick();
bool between_scenes();
std::string call_game_action(const std::string& path);
void scene_wait_tick(bool narr, bool battle);
std::vector<UObject*> choice_options();
std::string hex64(uint64_t h);
void follow_stats_flush(bool force);
void follow_stats_rx(const proto::PilotState& p);
void bump(const char* c, int n = 1);
void bump_max(const char* name, int& cur, int v);
void mt_follow(double err, bool teleported, int started, int stopped);
bool sharing();
void touch();
void send_world_resync(std::string differ);
bool world_ready();
bool resync_calm();
bool safe_point();
void send_snapshot(uint8_t player);
void host_join_tick();
void start_intro();
void follow_new_game();
void client_join_tick();
void on_chunk(const proto::SaveChunk& c);
void pilot_tick();
void follow_buf_reset(FollowCtl& c, const char* why);
void follow_push(FollowCtl& c, const proto::PilotState& p);
bool follow_render(const FollowCtl& c, double r, Rendered& out);

// What a hero does besides walking: read here, shown on the body of the other side (explore_pose.cpp).
namespace pose {
bool special(const proto::PilotState& p);          // a move that a follower's body can't do by itself: climbing, a ledge, a rope, flying
bool montage_of(UObject* pawn, std::string& name, float& pos, float& rate);   // what a character plays, the same way for heroes and enemies
void read(UObject* pawn, proto::PilotState& m);    // of this player's hero, into what is sent; m's movement is filled in already
struct Shown {                                      // on one body
    std::string playing, shown_name;    // what the player plays, and the name of the montage it is on this body
    double set_rate = 1, again_at = 0, seen_pos = 0, seen_at = 0;
    uint32_t seen_seq = 0;
    int set_back = 0;
    bool posed = false;
    std::string pose_text;
    std::map<std::string, std::string> pose_now, before;
    std::map<std::string, std::string> links;   // what was written into the rope's and the wall's own animation, and whether it was still there a frame later
    int links_kept = 0, links_lost = 0;
    double special_since = -1;
    int root_mode = -1;                 // what the body had, while a rope or wall is shown by a montage
    void apply(UObject* pawn, const proto::PilotState& p);
private:
    void show_montage(UObject* anim, const proto::PilotState& p);
    void show_state(UObject* pawn, UObject* anim, const proto::PilotState& p);
    void give_root_back(UObject* anim);
};
} // namespace pose

// Each player walks as their own hero and sees the other players' heroes (explore_own.cpp).
namespace own {
void received(const proto::PilotState& p);          // where another player is, leader or not
void tick(double dt);
bool place_of(uint8_t player, const std::string& level, double pos[3]);   // where that player's hero is; false: not in this level, or unknown
void forget(uint8_t player);
void release_all(const char* why);
bool scene_on_here();                               // a talk or a scene in this game
// Walking freely (explore_free.cpp).
bool walks_free();                                  // not leading, and nothing steers this player's hero
bool watching();                                    // the whole team belongs to another player: this one only watches them
int only_player();                                  // the player who has the whole team, -1: several
bool claim(const char* why);                        // this player starts something: takes the lead for it. true: leads
bool claim_area(const std::string& level);
bool may_leave();                                   // the ways out of this area work for this player
void walked_out();                                  // this player's hero just went into one
bool grants(uint8_t player);                        // host: that player may take the lead now
bool personal(const std::string& actor);            // ropes, holds, grapple points: not replayed for the other hero
bool item(const std::string& actor);                // lying in the level: passed on without the lead
inline const std::string kShot = "freeaim:";        // before the path of a target that was shot at
inline bool shot(const std::string& actor) { return actor.rfind(kShot, 0) == 0; }
inline bool anyones(const std::string& actor) { return item(actor) || shot(actor); }   // the host passes it on, whoever leads
bool come_for_scene();                              // true: just brought to the leader, wait a moment
void free_tick();
void lead_tick();
void lead_kept();                                   // F8: the lead is taken for good
uint8_t settled_leader();                           // whose ways out of the area work
bool hunted();                                      // enemies are awake in this game
}

// Shots at buttons and at the targets of paint cages (explore_shots.cpp).
namespace shots {
int kinds();                                        // kinds of targets watched in this level
bool hit_as_game(UObject* target);                  // test runner: like a shot of this player
void received(const std::string& path);
void fired();                                       // this player shoots in the world
void tick();
}

// Enemies walking around are in the same place on every PC (explore_enemies.cpp).
namespace enemies {
void received(const proto::EnemyStates& m);
void tick();
void fight_begins();
void forget(uint8_t player);
void release_all(const char* why);
std::string closest_shown();
}
void max_speed_restore(UObject* pawn);
void sprint_start(UObject* pawn);
void sprint_off(UObject* pawn);
void sprint_stop(UObject* pawn);
void sprint_release();
void teleport_follower(UObject* pawn, const Rendered& R, const char* why, double err, double dz, double rv, double own_speed);
void follow_tick();
void set_pilot(uint8_t p, const char* why);
void key_tick();
std::string object_path(UObject* o);
void replay_tick();
double wnow();
double mt_window_start();
bool mt_in_window();
void mt_close(const char* why);
void load_begin(const std::string& dest, const std::string& tag);
void load_end();
void load_edge_tick();
void map_tick();
bool is_menu_level(const std::string& level);
void apply_map_change(const proto::MapChange& mc);
void on_map_change(const proto::MapChange& mc);
void pending_map_tick();
UObject* input_sub();
UObject* locomotion_context(size_t i);
std::optional<int> context_priority(UObject* sub, UObject* imc);
bool context_wanted_locked(size_t i);
void movement_lock_tick();
void pilot_stuck_tick();
std::vector<UObject*> choice_options();
bool widget_flag(UObject* w, const wchar_t* fn);
UObject* merchant_window();
std::vector<UObject*> merchant_entries(UObject* win);
void merchant_tick();
void choice_hover_tick();
void hero_pick_tick();
void apply_pause();
bool others_in_narrative();
std::vector<uint8_t> narrative_players();
std::vector<uint8_t> known_players();
void waited_line_tick(bool narr);
void gpe_process_event(RC::Unreal::UObject* ctx, RC::Unreal::UFunction* fn);
void gpe_pe_hook(RC::Unreal::Hook::TCallbackIterationData<void>&, RC::Unreal::UObject* ctx, RC::Unreal::UFunction* fn, void* parms);
std::string scene_key(const std::string& id, const std::string& seq);
UObject* zone_overlap_action(UObject* zone);
void read_cinematic_params(RC::Unreal::UnrealScriptFunctionCallableContext& ctx, UFunction* f, std::string& id, std::string& seq);
void on_local_scene(proto::NarrativeKind kind, const std::string& id, const std::string& seq);
bool scene_test_no_follow();
void scene_tick();
void poll_tick();
reflect::Leaves inventory_leaves();
reflect::Leaves interacted_leaves(reflect::Leaves in);
// A flag of a tutorial ("NID_PictosTutorial"), plain or as a leaf of NamedIDsStates.
inline bool tutorial_flag(const std::string& name) { return name.find("Tutorial") != std::string::npos; }
std::vector<proto::HashPart> world_parts(std::map<std::string, reflect::Leaves>* leaves = nullptr);
std::string leaves_line(const reflect::Leaves& l);
std::vector<std::string> split_csv(const std::string& csv);
void log_world_leaves(const std::string& part, const reflect::Leaves& l, uint32_t seq);
bool quiet(double secs);
void copy_tick();
void world_hash_tick();
void world_resync_tick();
void perturb_world_tick();
void start_resync(const std::string& differ, const std::vector<std::string>& parts);
// Miroir des drapeaux et réparation sur place (explore_repair.cpp, D38)
bool world_repair_on();
void on_local_flag(UObject* id, bool value);
void on_flag_set(const proto::FlagSet& f);
void flags_tick();
void send_world_leaves(uint8_t to, const proto::WorldLeavesRequest& rq);
void on_world_leaves(const proto::WorldLeaves& wl);
bool try_world_repair(const std::string& differ, const std::vector<std::string>& parts);
void world_repair_tick();

} // namespace e33::explore::detail

namespace e33::explore {
using namespace detail;
} // namespace e33::explore
