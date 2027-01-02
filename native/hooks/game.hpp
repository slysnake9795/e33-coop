// Accès aux objets du jeu et actions de haut niveau (chemins vérifiés sur le build 23765773,
// voir docs/GAME-INTERNALS.md). Toutes ces fonctions doivent être appelées sur le game thread.
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include <Unreal/UObject.hpp>

#include "reflect.hpp"

namespace e33::game {

using RC::Unreal::UObject;

// Chemins des fonctions hookées
namespace path {
inline const wchar_t* const BattleChar = L"/Game/jRPGTemplate/Blueprints/Basics/BP_jRPG_Character_Battle_Base.BP_jRPG_Character_Battle_Base_C:";
inline const wchar_t* const BattleMgr = L"/Game/jRPGTemplate/Blueprints/Components/AC_jRPG_BattleManager.AC_jRPG_BattleManager_C:";
inline const wchar_t* const Stats = L"/Game/jRPGTemplate/Blueprints/Components/AC_jRPG_CharacterBattleStats.AC_jRPG_CharacterBattleStats_C:";
inline const wchar_t* const CtrlWorld = L"/Game/jRPGTemplate/Blueprints/Basics/BP_jRPG_Controller_World.BP_jRPG_Controller_World_C:";
inline const wchar_t* const Actions = L"/Game/jRPGTemplate/Blueprints/Components/AC_jRPG_ActionsManager.AC_jRPG_ActionsManager_C:";
inline const wchar_t* const Timeline = L"/Game/Gameplay/Battle/SkillCombos/BP_BattleSequenceTimeline.BP_BattleSequenceTimeline_C:";
inline const wchar_t* const Targeting = L"/Game/Gameplay/Battle/Targeting/FL_TargetingHelpers.FL_TargetingHelpers_C:";
inline std::wstring fn(const wchar_t* cls, const wchar_t* name) { return std::wstring(cls) + name; }
} // namespace path

// E_jRPG_ActionType (libellés lus en jeu le 2026-10-19)
enum ActionType : int { ActNone = 0, ActAttack = 1, ActDefend = 2, ActItem = 3, ActFlee = 4, ActSkill = 5, ActSkip = 6 };
// EBattleEndResult
enum BattleEnd : int { EndInvalid = 0, EndVictory = 1, EndDefeat = 2, EndNeutral = 3 };

UObject* gi();                // BP_jRPG_GI_Custom_C (persistant)
UObject* load_asset(const wchar_t* object_path);   // objet par chemin, chargé par le registre d'assets s'il ne l'est pas encore
UObject* controller();        // BP_jRPG_Controller_World_C du niveau courant (nul au menu)
UObject* battle_manager();
UObject* save_manager();
UObject* main_menu();         // WBP_MM_MainMenu_C s'il existe
UObject* world_pawn();        // pion d'exploration (BP_jRPG_Character_World_C) : nul au démarrage et au menu ; sans ProcessEvent
UObject* input_subsystem();   // sous-système Enhanced Input du joueur local (contextes d'entrée) ; gardé jusqu'au prochain niveau
// An asset the game loads by itself (input contexts), by path. Kept until the next level, since the game may throw it away with the old one; while it
// isn't there, looked for four times a second at most: each look goes through every object.
UObject* loaded_asset(const wchar_t* path);
// Contextes d'entrée actifs qui lient une touche : tous (« IMC:prio[action],… ») ou celui qui la reçoit (plus haute priorité, "" : aucun).
// Widgets CommonUI activés. All three go through every object: not for every frame.
std::string active_contexts_with_key(const char* key);
std::string top_context_for_key(const char* key);
std::string active_common_widgets();
bool map_change_in_progress();
bool in_battle();

std::vector<UObject*> players();   // héros du combat courant, morts compris (PlayerCharacters + DeadPlayerCharacters)
std::vector<UObject*> enemies();
std::vector<UObject*> instances_of(const wchar_t* base_class);   // coûteux : quelques fois par combat
UObject* current_character();
UObject* stats(UObject* character);
bool is_player(UObject* character);
bool is_dead(UObject* character);        // appelle GetIsDead (ProcessEvent)
double max_hp(UObject* character);       // GetMaxHP (appel au jeu) ; 0 si introuvable
double max_ap(UObject* character);       // GetMaxAP (appel au jeu) ; 0 si introuvable
bool is_dead_fast(UObject* character);   // lit Dead? (pas d'appel au jeu)
int spot(UObject* character);            // BattleSpotIndex (-1 si nul)
UObject* find_unit(bool hero, int spot); // combattant par camp et emplacement
std::string char_class(UObject* character);  // nom de classe (ex. BP_Verso_Battle2_C)
std::string hardcoded_name(UObject* character);   // nom interne du héros (ex. "Verso")

// Charge une save depuis un slot relatif à Saved\SaveGames (ex. "e33coop-test/TEST_A"), autosave coupée.
bool load_save_slot(const std::wstring& slot, std::string& err);
// Nouvelle partie (SaveManager.StartNewGame depuis le menu principal) ; no_autosave : aucune sauvegarde écrite.
bool start_new_game(bool no_autosave, std::string& err);
// Déclenche un combat (recette E33 Versus) sur l'arène la plus proche ; party non vide = équipe imposée.
// global_id : EnemyGlobalID, sous lequel le jeu note une victoire (marchand) ; vide = combat d'essai.
bool trigger_battle(const std::wstring& encounter, const std::vector<std::wstring>& party, std::string& err, const std::string& global_id = {});
// Dernière rencontre / équipe déclenchées par trigger_battle (vide sinon).
const std::wstring& last_encounter();
const std::vector<std::wstring>& last_party();
// Appels faits par le mod (rejeu d'action, miroir des menus, visée rejouée) : pendant leur durée, mod_call_depth() > 0.
// Sert à distinguer, dans les hooks, ce que fait le mod de ce que fait le joueur d'ici (test des entrées bloquées).
struct ModCall { ModCall(); ~ModCall(); ModCall(const ModCall&) = delete; ModCall& operator=(const ModCall&) = delete; };
int mod_call_depth();

// Fait exécuter une action au personnage courant (type E_jRPG_ActionType, compétence ou objet, cibles).
// combo_auto_success >= 0 : DEBUG_ComboAutoSuccessCount (réussites automatiques des QTE offensifs).
bool perform_action(int action_type, const std::wstring& secondary, const std::vector<UObject*>& targets, int combo_auto_success, std::string& err);
// Fin de combat imposée (client : BattleEnd de l'hôte sans fin locale, combat qui continue ici). direct_flow : appel de
// BM.StartBattleEndFlow au lieu de BM.ForceBattleEnd. Non vérifié en jeu (noms du dump). how : fonction et paramètre
// utilisés, pour le journal. Ne pas appeler depuis un hook (tick seulement).
bool force_battle_end(int result, bool direct_flow, std::string& how);
// Écran de défaite (D33) : WBP_jRPG_GameOverScreen_C du gestionnaire de combat (nul hors défaite), et sa fenêtre
// « Réessayer / Abandonner » (WBP_ModalPopup_C ouverte par PromptBattleRetry, ParentActivatableWidget = l'écran), nulle
// si elle n'est pas ouverte. Parcourt les objets (FindAllOf) : pas à chaque image. visible : affichée (ni masquée ni réduite).
UObject* defeat_screen();
UObject* defeat_modal(UObject* screen, bool* visible = nullptr, UObject* skip = nullptr);   // skip : fenêtre déjà répondue ; le jeu la laisse active derrière la suivante
// Réponses de la fenêtre (EModalUIResponse) ; confirmées en jeu le 2026-12-28 : abandon, équipe de réserve et « Réessayer », des deux côtés.
enum ModalResponse : int { RespConfirm = 1, RespCancel = 2 };
inline constexpr const wchar_t* kGameOverScreenClass = L"/Game/UI/Widgets/HUD_Battle/SubWidget/WBP_jRPG_GameOverScreen.WBP_jRPG_GameOverScreen_C";
// Combattant mis à mort (PV à 0, puis Stats.SetDead, comme le réglage « dead » du test runner) : ennemi mort chez
// l'hôte seulement. false si les stats ou SetDead manquent.
bool kill_unit(UObject* character);
// Héros expulsé du combat (« effacé » par Renoir) ou réintégré, avec les fonctions du jeu. how : fonction utilisée ou raison de l'échec.
bool kick_hero(UObject* hero, std::string& how);
void note_hero(int spot, const std::string& hardcoded_name);   // héros présent à cet emplacement (pour reconnaître un expulsé)
bool reintegrate_hero(int spot, const std::string& cls, std::string& how);
std::string function_signature(UObject* o, const std::string& name);   // "Nom(Type Param, out Type Param)"
// Sciel's component: gives her one card, "Sun" or "Moon", as the game does. info: what was found and done, for the log.
bool add_card(UObject* component, const std::string& card, std::string& info);
// A fixed amount of damage through the game's own ReceiveDamage, as its Burn does it. source: the hero it comes from. info: what was found, for the log.
bool fixed_damage(UObject* stats, UObject* source, double amount, std::string& info);
// A parameter of a hooked function as text, for the log.
std::string param_text(RC::Unreal::UnrealScriptFunctionCallableContext& ctx, RC::Unreal::UFunction* fn, const wchar_t* name);
// Cibles par défaut d'une action (même règle partout : test runner, hôte pour le faux client).
std::vector<UObject*> auto_targets(UObject* actor, int action_type, const std::wstring& secondary);
// Compétence équipée : type de ciblage (E_jRPG_TargetingType) et coût en PA ; false si absente.
bool skill_info(UObject* hero, const std::wstring& skill, int& targeting, int& ap_cost);
// Objets de combat restants (BattleItemsCount), -1 si inconnu.
int battle_item_count(const std::wstring& item);
// Journal : compétences équipées et objets disponibles (début de combat).
std::string battle_inventory_json();

// Défenses
bool start_parry(UObject* character);
bool start_jump(UObject* character);
bool start_dodge(UObject* character);
bool start_gradient_parry(UObject* character);
void clear_defense_lock(UObject* character);
bool in_immunity(UObject* character);
double parry_immune_duration(UObject* character);
// Annule la fenêtre de défense en cours (le prochain coup porte), sans toucher aux animations.
void cancel_defense(UObject* character);
// Dans un hook de AC_jRPG_CharacterBattleStats_C:ReceiveDamageFromObject : l'attaque entrante est-elle sautable ?
bool incoming_attack_jumpable(UObject* damage_builder);
// Personnage attaquant d'un DamageBuilder (nul si inconnu).
UObject* damage_source_character(UObject* damage_builder);

// Buffs actifs d'un combattant
struct Buff {
    UObject* wrapper = nullptr;
    UObject* instance = nullptr;
    std::string cls;
    int stacks = 0;
    int turns = 0;
    bool permanent = false;
    int type = 0;            // E_BuffAndStatusEffectTypes (3 = agrégateur)
};
std::vector<Buff> buffs(UObject* stats);
// Takes a status off the list that the game goes through, and puts it back in its old place. Only within one call of the game: nothing else holds it meanwhile. buffs() still names it.
bool set_aside(UObject* stats, UObject* wrapper);
bool put_back(UObject* stats, UObject* wrapper);
bool is_helper_buff(const Buff& b);   // agrégateurs : exclus du hash et de la resynchro
bool remove_buff(UObject* stats, UObject* instance);
// source : stats du combattant qui l'a posé (nullptr : la cible elle-même) ; le jeu en tire les dégâts d'une brûlure.
// made (facultatif) : l'instance créée.
// own_turns: the length is set before the game takes the status in, and stays as the game's own pictos change it.
RC::Unreal::UClass* load_class_path(const std::string& path);
bool add_buff(UObject* stats, const std::string& cls, int stacks, int turns, bool permanent, std::string& err, UObject* source = nullptr, UObject** made = nullptr, bool own_turns = false);
// Test : retient le chemin de toutes les classes de pictos et luminas du jeu (BP_LU_*), même jamais chargées, pour add_buff.
// Lu une fois dans le registre d'assets. Renvoie leur nombre.
int find_picto_classes();
// Same for the game's statuses (BP_BattleBuff_*): reads the asset registry once and notes their paths. Returns their number.
int find_status_classes();
// Combattant qui a posé ce bonus (nullptr : inconnu), et son remplacement (stats du nouveau).
UObject* buff_source(UObject* instance);
bool set_buff_source(UObject* instance, UObject* stats);
// Champs simples propres à la classe d'un bonus (picto déjà utilisé, compteurs…) différents de leur valeur par défaut,
// triés par nom. Décimaux multipliés par 1000, nom suivi de « ~ ».
std::vector<std::pair<std::string, int64_t>> buff_fields(UObject* instance);
// Écrit ces champs ; un champ absent de la liste reprend sa valeur par défaut. Renvoie le nombre de champs changés.
int set_buff_fields(UObject* instance, const std::vector<std::pair<std::string, int64_t>>& wanted, int& failed);
void note_class_path(const std::string& cls, const std::string& path);   // chemin d'une classe de buff envoyé par l'hôte

// Jauge gradient (globale)
UObject* gradient_gauge();
// Position monde d'un acteur (K2_GetActorLocation).
bool location(UObject* actor, double out[3]);
// Points du corps tel qu'il est posé maintenant (os du bassin, du dos, de la tête…, puis centre de la boîte englobante), avec leur nom.
// Un combattant étourdi ou en pleine animation n'est plus à sa position + 1 m.
struct BodyPoint { std::string name; std::array<double, 3> at{}; };
std::vector<BodyPoint> body_points(UObject* actor);
// Mécanique propre d'un héros (perfection de Verso, posture de Maelle, taches de Lune…) : champs entiers des composants
// BP_*Mechanic*Component / BP_StainHolderComponent ("Classe.Champ", "Classe.Tableau#" = taille, "Classe.Tableau[i]").
std::vector<std::pair<std::string, int64_t>> mechanic_fields(UObject* hero);
std::vector<std::pair<std::string, int64_t>> enemy_shared_fields(UObject* enemy);   // ceux que l'hôte partage (StateSync)
int set_enemy_fields(UObject* enemy, const std::vector<std::pair<std::string, int64_t>>& wanted, int& failed);
std::vector<std::pair<std::string, int64_t>> enemy_fields(UObject* enemy);   // champs simples propres à la classe de l'ennemi (phase…), lecture seule
// Réécrit les champs qui diffèrent ; renvoie le nombre corrigé (failed : champs non réparables).
int set_mechanic_fields(UObject* hero, const std::vector<std::pair<std::string, int64_t>>& wanted, int& failed);
// --- Exploration et session (phase 4, D12) -----------------------------------------------------
// Dossier des saves (%LOCALAPPDATA%\Sandfall\Saved\SaveGames).
std::wstring saves_dir();
// Instantané de la partie en cours : CreateSaveGameDataFromGameState -> BP_SaveGameObject_V8_C -> SaveGameToSlot(slot),
// puis lecture du fichier. slot relatif à SaveGames (ex. "e33coop/snapshot").
bool make_snapshot(const std::wstring& slot, std::vector<uint8_t>& bytes, std::string& err);
// Pion d'exploration possédé par le contrôleur (K2_GetPawn, sans parcours d'objets) ; nul en combat ou au menu.
UObject* explore_pawn();
// Niveau courant (nom court du package du pion, ex. "Level_Camp_Main") ; vide sinon.
std::string current_level();
struct PawnState { double pos[3]{}; double yaw = 0; double vel[3]{}; };
bool pawn_state(UObject* pawn, PawnState& out);
bool move_pawn(UObject* pawn, double dir_x, double dir_y, double scale);   // AddMovementInput (monde)
bool teleport_pawn(UObject* pawn, const double pos[3], double yaw, bool jump = true);   // jump false: moved there, hair and clothes swing along
// Allure ALS du pion d'exploration (0 marche, 1 course, 2 sprint) : réelle (GetGait) ou voulue (GetDesiredGait) ; -1 si
// inconnue. Sprint : SprintAction(bValue), comme la touche du joueur ; SetDesiredGait en repli.
int pawn_gait(UObject* pawn, bool desired = false);
bool pawn_sprint_action(UObject* pawn, bool on);
bool set_pawn_desired_gait(UObject* pawn, int gait);
// Vitesses ALS du pion (CharacterMovement.CurrentMovementSettings : marche, course, sprint) et vitesse maximale au sol
// (CharacterMovement.MaxWalkSpeed, que l'ALS règle au changement d'allure permise ; le suiveur la règle lui-même en sprint).
struct GaitSpeeds { float walk = 0, run = 0, sprint = 0; };
bool pawn_gait_speeds(UObject* pawn, GaitSpeeds& out);
float* pawn_max_walk_speed(UObject* pawn);
bool set_pawn_sprint_speed(UObject* pawn, float speed);   // CurrentMovementSettings.SprintSpeed (rattrapage du suiveur)
// Mode de déplacement d'un pion (carte du monde : Esquie, vol, nage ; 2026-10-22). move = EMovementMode de
// CharacterMovement (-1 si illisible), mount = GI.IsMountInUse, world_map = bIsWorldMapPawn, attached = attaché à un acteur.
struct MoveInfo { int move = -1; int custom = 0; bool mount = false; bool world_map = false; bool attached = false; std::string cls; };
bool move_info(UObject* pawn, MoveInfo& out);
bool set_movement_mode(UObject* pawn, int mode, int custom = 0);   // CharacterMovement.SetMovementMode(mode, custom)
bool set_pawn_visible(UObject* pawn, bool visible);    // SetActorHiddenInGame + SetActorEnableCollision
// Noms des fonctions de la classe de o (et de ses parents) contenant l'un des mots (insensible à la casse) : diagnostic.
std::vector<std::string> function_names(UObject* o, const std::vector<std::string>& needles, size_t max = 80);
// Destination d'un changement de niveau en cours (GI : LevelDestinationAssetName, SpawnPointTag).
bool map_destination(std::string& level, std::string& spawn_tag);
bool jump_learned();   // in fights: the story teaches it at the end of the Manor (BP_GlobalVariablesFunctionLibrary_C:HasUnlockedJump). True if the game gives no answer
bool change_map(const std::wstring& level, const std::wstring& spawn_tag);   // FL_jRPG_CustomFunctionLibrary_C:ChangeMapByAssetName
// Points de passage du jeu entre niveaux (BP_jRPG_MapTeleportPoint_C : sorties de zone, entrées sur la carte du monde).
struct TeleportPoint {
    UObject* actor = nullptr;
    std::string name, row, spawn;   // acteur, ligne de niveau de destination (DT_jRPG_Levels), point d'apparition visé
    bool world_map = false;         // IsInWorldMapLevel
    double pos[3]{}, box[3]{};      // acteur, boîte de passage (TeleportBox)
};
std::vector<TeleportPoint> teleport_points();
// Boîtes de passage actives ou non (SetGenerateOverlapEvents) : le pion suiveur ne change pas de niveau de lui-même.
int set_teleport_points_active(bool on);
std::vector<UObject*> actor_instances(const std::wstring& cls);   // instances d'une classe, hors objet par défaut
// Battle arena of this level whose class or name contains one of the words of the encounter ("SM_Eveque*1": "Eveque"); nullptr if there is none loaded.
// all: every loaded arena, for the log.
UObject* own_arena(const std::string& encounter, std::string& all);
// Interaction avec un objet du monde (BPI_Interaction:OnInteractionRequested) par le pion d'ici.
bool interact(UObject* target, bool instant);
// Dialogues
UObject* dialogue_system();
bool in_dialogue();
bool next_dialogue_line();   // as the key for the next line does
bool choose_dialogue(int index);
// The window in which a dialogue asks for a hero (arena fights): who was picked (before OnCharacterSelectionDone), the same pick made here,
// no pick, and the window's buttons on or off.
std::vector<std::string> picked_heroes(RC::Unreal::UnrealScriptFunctionCallableContext& ctx, RC::Unreal::UFunction* fn);
bool pick_heroes(const std::vector<std::string>& heroes);
bool cancel_hero_pick();
bool set_hero_pick_enabled(bool on);
// Cinématique en cours (BP_CinematicSystem.IsPlayingCinematic).
bool playing_cinematic();
// Combat d'exploration : paramètres du combat courant (CurrentBattleStartParams du gestionnaire).
bool battle_params(std::string& encounter, std::string& enemy_global_id, int& engage);
// This fight's own list of heroes (OverrideParty), in its order. Empty: the team of the exploration.
std::vector<std::string> battle_party();
// Before StartBattleNEW: the parameters of the fight that is about to start, and one more hero in its own list.
bool start_params(RC::Unreal::UnrealScriptFunctionCallableContext& ctx, RC::Unreal::UFunction* fn, std::string& encounter, std::string& enemy_global_id, std::vector<std::string>& heroes);
bool start_params_add_hero(RC::Unreal::UnrealScriptFunctionCallableContext& ctx, RC::Unreal::UFunction* fn, const std::string& hero);
// Ennemi du monde par nom d'acteur ; plus proche du pion si name est vide.
UObject* find_world_enemy(const std::string& name);
// Client : ennemis de la carte sans détection, poursuite ni combat au contact (le combat vient de l'hôte). Renvoie le nombre traité.
int passive_world_enemies();
// Rend au jeu les ennemis rendus passifs ici (capsule, détection, verrou d'aggro) ; renvoie le nombre rendu.
int restore_world_enemies();
// Lance le combat de cet ennemi du monde avec la rencontre imposée (SelectedEncounter) ; encounter vide = la sienne.
bool start_world_battle(UObject* enemy, const std::wstring& encounter, int engage, std::string& err);
// Pause du jeu entier (UGameplayStatics::SetGamePaused) et menu pause visible.
bool set_game_paused(bool paused);
bool pause_menu_visible();
bool is_game_paused();             // UGameplayStatics::IsGamePaused
// Carte de tutoriel ouverte (WBP_TutorialCard_C activée), nulle sinon. Parcourt tous les objets : pas à chaque image.
UObject* tutorial_card();
// The game's own closing of that card: a press of Space, as from the player, whether the window is in front or not. It has to come this way. The widget's
// DeactivateWidget only takes the card away: the game stays paused and the tutorial doesn't go on (two-PC session of 2026-12-31).
bool press_space();
std::string close_card_key(int attempt);   // presses a key that may close the open tutorial card, another one with each attempt; the key's name
// Level sequences that are playing now, and where each one is, in seconds. Goes through all objects: only for a single look.
constexpr double kNoTime = -1e9;   // a sequence can count from below 0 (the Expedition Festival: from about -9.5 s)
std::map<UObject*, double> playing_sequences();
std::string sequence_of(UObject* player);   // the file that a sequence player plays (full name)
double sequence_start(UObject* player);      // the time that it counts from, in s
double film_time(UObject* media);           // where a finished film is, in s; -1 if unknown
double world_seconds();            // UGameplayStatics::GetTimeSeconds : n'avance pas quand le jeu est en pause
bool back_to_title();              // contrôleur : BackToTitleMenu (retour au menu principal)
// Exécute l'action « au passage » d'une zone de déclenchement (BP_GameActionTriggerZone_C dont le nom contient name_part).
// Zones that do something when a hero walks in: what (classes and names of its actions), where (middle and half size), and whether it is over.
struct ActionZone { RC::Unreal::UObject* actor = nullptr; std::string name, actions; bool done = false; double pos[3]{}, half[3]{}; };
std::vector<ActionZone> action_zones();
bool run_zone_action(const std::string& name_part, std::string& err);
bool skip_cinematic();

// --- Builds des personnages (phase 5, D13) ---
// Test only: a hero the story has not given yet, with the game's own starting state and weapon (memory only, never saved here).
bool add_story_hero(const std::string& name, int level, std::string& err);
int64_t hero_level(const std::string& name);   // -1 if not in the save
std::vector<std::string> character_names();   // personnages connus (GI.CharactersCollection), triés
std::vector<std::string> party_names();       // équipe courante, dans l'ordre (GI.CurrentParty)
// Remplace l'équipe courante (CharactersManager du contrôleur : SetParty).
bool set_party_names(const std::vector<std::string>& names, std::string& err);
UObject* character_data(const std::string& name);
// Test only: the hero learns and equips a skill (path of its data asset), in memory, the way the skill menu does it.
bool learn_skill(const std::string& hero, const std::string& asset, std::string& info);
void unequip_skill(const std::string& hero, const std::string& asset);   // test only: makes room, a hero has six places
// Empreinte du build (SaveCharacterState sans PV/PM).
// worn: weapon and pictos, (kind of place, its number) -> item, empty places left out. leaves: everything that counts for the fingerprint.
using Worn = std::map<std::pair<int, int>, std::string>;
std::string unspent_points();   // "Frey 0+2, Lune 1+0": attribute points and skill points that each known hero could still spend, for the log
// What the hero with this character data wears, also of a copy that a menu keeps to try something on.
bool worn_of(UObject* character_data, Worn& worn);
bool character_build(const std::string& name, uint64_t& hash, std::string* summary = nullptr, Worn* worn = nullptr, reflect::Leaves* leaves = nullptr);
// The hero wears exactly this afterwards (true) or the game refused (false, in the log as coop_build_equip).
bool dress(const std::string& name, const Worn& want);
// Test only: loaded data tables, their rows (key -> memory), and everything in the bag that can be worn.
std::vector<UObject*> data_tables();
std::vector<std::pair<std::string, uint8_t*>> data_table_rows(UObject* table, RC::Unreal::UStruct*& row_struct);
std::map<std::string, UObject*> item_instances_by_name();
// États de tous les personnages, sérialisés par le jeu (save V8 ne contenant que CharactersCollection).
bool make_characters_blob(const std::wstring& slot, std::vector<uint8_t>& bytes, std::string& err);
// Applique (LoadCharacterState) les personnages nommés d'un tel blob.
bool apply_characters_blob(const std::wstring& slot, const std::vector<uint8_t>& bytes, const std::vector<std::string>& names,
                           std::vector<std::string>& applied, std::string& err);
// --- Ressources communes (D13) : or, quantités d'objets ("item:<id>"), niveaux d'équipement ("level:<id>") ---
UObject* inventory_manager();
// Test only. op: stock (pictos and weapons in the bag), levels (ten more), learn (the skill asset `other`), points, report, picto, picto_from (the one `other` wears), picto_off, weapon, skill_off.
bool build_test(const std::string& op, const std::string& hero, const std::string& other, std::string& info);

// The game's table of picto and Lumina effects, as loaded now (more than one copy of it may be): the effect's name, its status class
// ("BP_LU_..._C"), and where its description is kept. Looks through all objects until it has found the table, at most every few seconds.
struct PassiveRow { std::string id, cls, table; uint8_t* text = nullptr; size_t text_size = 0; };
std::vector<PassiveRow> passive_rows();
// Rejoue ici l'utilisation d'un objet hors combat faite par un autre joueur : « heal_party » (élixir de chroma,
// contrôleur HealParty) ou « <objet>@<personnage> » (UseItemOnCharacter). L'objet est dépensé par le jeu.
bool replay_item_use(const std::string& what, std::string& err);
void economy_sample(std::map<std::string, int64_t>& out);
// Applique une variation avec les fonctions du jeu (ReceiveGold / TrySpendGold, AddItemToInventory / RemoveItemFromInventory, ChangeLevel).
bool economy_apply(const std::string& key, int64_t delta, std::string& err);
// A rest at an expedition flag in the game's own three steps (D67): healing items refilled and everyone healed, then the area's beaten enemies back.
bool rest_team(std::string& err);
bool rest_area(std::string& err);
int beaten_until_rest();       // enemies that come back with a rest
std::string team_health();     // "Frey 80, Lune 80"

// --- Drapeaux persistants (GI.NamedIDsStates : TMap<UNamedID*, bool>, D38) ---
std::string named_id_name(UObject* id);                    // nom de l'objet (clé des feuilles « flags » de l'empreinte)
bool named_id_guid(UObject* id, uint32_t out[4]);          // UNamedID.Guid
// UNamedID par nom (clés de NamedIDsStates, puis GI.AllNamedIDs, puis GetAllNamedIDs), sinon par Guid (FindNamedIDByGuid) ;
// how : où il a été trouvé (journal). guid nul : pas de repli par Guid.
UObject* find_named_id(const std::string& name, const uint32_t* guid, std::string& how);
int persistent_flag(UObject* id);                          // -1 absent de NamedIDsStates, sinon 0 / 1 (lecture mémoire)
bool write_persistent_flag(UObject* id, bool value);       // GI.WritePersistentFlag (ModCall), vrai si la valeur est lue ensuite

// Visée libre
inline const wchar_t* const FreeAimComp = L"/Game/Gameplay/FreeAim/BP_FreeAimShooterBattleComponent.BP_FreeAimShooterBattleComponent_C:";
inline const wchar_t* const FreeAimProjectile = L"/Game/Gameplay/WorldSkills/BP_FreeAimProjectile_Base.BP_FreeAimProjectile_Base_C:";

} // namespace e33::game
