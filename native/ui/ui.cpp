#include "ui.hpp"

#include <deque>

#include "../common/cmdline.hpp"
#include "../common/jsonlog.hpp"
#include "../hooks/log.hpp"
#include "../hooks/ue.hpp"
#include "overlay.hpp"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define NOGDI
#include <Windows.h>
#include <shellapi.h>

namespace e33::ui {

namespace {

struct Entry { const char* key; const char* fr; const char* en; };
// Table de traduction. Les textes restent courts : ils s'affichent en surimpression pendant le jeu.
constexpr Entry kTexts[] = {
    {"turn_of", "Tour de {0}", "{0}'s turn"},
    {"keys_host", "Coop : F7 inviter des amis · F8 prendre la main · F5 qui joue quel héros · F9 options",
                  "Coop: F7 invite friends · F8 take control · F5 who plays which hero · F9 options"},
    // The mod's own menu for giving out the heroes (hero_menu.cpp, F5), and the lock on the other player's hero (menu_lock.cpp)
    {"heroes_title", "Qui joue quel héros", "Who plays which hero"},
    {"heroes_sub_host", "Vous êtes l'hôte : c'est vous qui choisissez.", "You are the host: you choose."},
    {"heroes_sub_client", "{0} (l'hôte) choisit. Vous pouvez seulement regarder.", "{0} (the host) chooses. You can only look."},
    {"heroes_alone", "Personne n'a encore rejoint : tous les héros sont à vous.", "Nobody has joined yet: every hero is yours."},
    {"heroes_none", "{0} n'a aucun héros dans l'équipe.", "{0} has no hero in the team."},
    {"heroes_next_turn", "{0}, au prochain tour", "{0}, from the next turn on"},
    {"heroes_reserve", "{0} (réserve)", "{0} (reserve)"},
    {"heroes_keys_host", "Haut / Bas : choisir un héros    Gauche / Droite : le donner à l'autre joueur    F5 : fermer",
                         "Up / Down: pick a hero    Left / Right: give it to the other player    F5: close"},
    {"heroes_keys_client", "F5 : fermer", "F5: close"},
    {"heroes_line", "{0} : {1} — Haut / Bas, Gauche / Droite, F5 ferme", "{0}: {1} — Up / Down, Left / Right, F5 closes"},
    {"heroes_not_now", "F5 (qui joue quel héros) : pas dans un menu, un dialogue ou une cinématique", "F5 (who plays which hero): not in a menu, a talk or a cutscene"},
    {"hero_not_yours", "{0} est à {1}", "{0} is {1}'s"},
    {"owners_summary", "Équipe : {0}", "Party: {0}"},
    {"keys_client", "Coop : F4 rejoindre l'autre joueur · F8 prendre la main · F5 qui joue quel héros · F9 options", "Coop: F4 go to the other player · F8 take control · F5 who plays which hero · F9 options"},
    {"your_turn", "À vous de jouer", "Your turn"},
    {"turn_timer", "Tour de {0} : {1} s", "{0}'s turn: {1} s"},
    {"battle_close_menu", "Combat lancé : fermez le menu pour le rejoindre", "Battle started: close the menu to join it"},
    {"duo_parry", "Parade en duo ! +{1} PA ({0})", "Duo parry! +{1} AP ({0})"},
    // In the game's own description of the skill (skill_texts.cpp): "_word" finds the sentence that "_join" goes on with, "_line" stands alone
    {"skill_lumiere_assault_word", "critique", "Critical Hits"},
    {"skill_lumiere_assault_join", "et donnent 1 <keyword id=\"Shield\">Bouclier</> à un allié au hasard", "and give 1 <keyword id=\"Shield\">Shield</> to a random ally"},
    {"skill_lumiere_assault_line", "Les coups critiques donnent 1 <keyword id=\"Shield\">Bouclier</> à un allié au hasard.", "Critical Hits give 1 <keyword id=\"Shield\">Shield</> to a random ally."},
    {"skill_overcharge_word", "", ""},
    {"skill_overcharge_join", "", ""},
    {"skill_overcharge_line", "<keyword id=\"Break\">Briser</> : Lune <img id=\"Stain_Light\"/>, Maelle <keyword id=\"Stance_Virtuose\">Virtuose</>, Sciel une carte comme les siennes.",
     "On <keyword id=\"Break\">Break</>: Lune <img id=\"Stain_Light\"/>, Maelle <keyword id=\"Stance_Virtuose\">Virtuose</>, Sciel a matching card."},
    {"skill_overcharge_from", "</>\nRéinitialise les ", "</>\nResets "},
    {"skill_overcharge_to", "</>, réinitialise les ", "</>, resets "},
    {"skill_overcharge_shock", "<keyword id=\"Gustave_Charges\">Charges</> au max : le Choc dure {0} tours.", "At full <keyword id=\"Gustave_Charges\">Charges</>, Shock lasts {0} turns."},
    {"skill_powerful_from", "1-3 alliés", "1-3 allies"},
    {"skill_powerful_to", "tous les alliés", "all allies"},
    {"skill_powerful_word", "", ""},
    {"skill_powerful_join", "", ""},
    {"skill_powerful_line", "Provoque tous les ennemis vers Gustave jusqu'à son prochain tour.", "Taunts all enemies onto Gustave until his next turn."},
    {"skill_marking_shot_word", "", ""},
    {"skill_marking_shot_join", "", ""},
    {"skill_marking_shot_line", "Si un allié le frappe ensuite, il gagne 1 <keyword id=\"APShard\">PA</> et Gustave 1 <keyword id=\"Gustave_Charges\">Charge</>.",
     "If an ally hits it next, they gain 1 <keyword id=\"APShard\">AP</> and Gustave 1 <keyword id=\"Gustave_Charges\">Charge</>."},
    {"skill_recovery_word", "", ""},
    {"skill_recovery_join", "", ""},
    {"skill_recovery_line", "Donne <keyword id=\"Buff_Regen\">Régénération</> à un allié au hasard pendant 3 tours.", "Gives <keyword id=\"Buff_Regen\">Regen</> to a random ally for 3 turns."},
    {"skill_from_fire_from", "</> de 20", "</> self by 20"},
    {"skill_from_fire_to", "</> toute l'équipe de 20", "</> all allies by 20"},
    {"skill_from_fire_word", "", ""},
    {"skill_from_fire_join", "", ""},
    {"skill_from_fire_line", "Toute l'équipe reçoit ce soin.", "The whole team gets this heal."},
    {"skill_shatter_word", "Surcharge", "Overcharge"},
    {"skill_shatter_join", "et les alliés reçoivent ses bonus de bris", "and allies get its <keyword id=\"Break\">Break</> gifts"},
    {"skill_shatter_line", "<keyword id=\"Break\">Briser</> : Lune <img id=\"Stain_Light\"/>, Maelle <keyword id=\"Stance_Virtuose\">Virtuose</>, Sciel une carte comme les siennes.",
     "On <keyword id=\"Break\">Break</>: Lune <img id=\"Stain_Light\"/>, Maelle <keyword id=\"Stance_Virtuose\">Virtuose</>, Sciel a matching card."},
    {"skill_strike_storm_word", "critique", "Critical Hits"},
    {"skill_strike_storm_join", "et donnent 1 <keyword id=\"APShard\">PA</> à un allié au hasard", "and give 1 <keyword id=\"APShard\">AP</> to a random ally"},
    {"skill_strike_storm_line", "Les coups critiques donnent 1 <keyword id=\"APShard\">PA</> à un allié au hasard.", "Critical Hits give 1 <keyword id=\"APShard\">AP</> to a random ally."},
    {"skill_offensive_switch_word", "", ""},
    {"skill_offensive_switch_join", "", ""},
    {"skill_offensive_switch_line", "Le prochain allié à la frapper inflige un <keyword id=\"CriticalHit\">coup critique</>.", "The next ally to hit it lands a <keyword id=\"CriticalHit\">Critical Hit</>."},
    {"skill_spark_word", "", ""},
    {"skill_spark_join", "", ""},
    {"skill_spark_line", "Si la cible brûle déjà, un autre ennemi reçoit 3 <keyword id=\"StatusEffect_Burn\">Brûlures</>.", "If already <keyword id=\"StatusEffect_Burn\">Burning</>, another enemy gets 3 <keyword id=\"StatusEffect_Burn\">Burn</>."},
    {"skill_swift_stride_word", "PA</>", "Regains"},
    {"skill_swift_stride_join", "(toujours 2 si un allié a brûlé la cible)", "(always 2 if an ally applied the <keyword id=\"StatusEffect_Burn\">Burn</>)"},
    {"skill_swift_stride_line", "Rend toujours 2 <keyword id=\"APShard\">PA</> si un allié a brûlé la cible.", "Always 2 <keyword id=\"APShard\">AP</> if an ally applied the <keyword id=\"StatusEffect_Burn\">Burn</>."},
    {"skill_guard_up_from", "jusqu'à 3 alliés", "to up to 3 allies"},
    {"skill_guard_up_to", "tous les alliés", "to all allies"},
    {"skill_guard_up_word", "", ""},
    {"skill_guard_up_join", "", ""},
    {"skill_guard_up_line", "Provoque tous les ennemis vers Maelle jusqu'à son prochain tour.", "Taunts all enemies onto Maelle until her next turn."},
    {"skill_mezzo_forte_word", "", ""},
    {"skill_mezzo_forte_join", "", ""},
    {"skill_mezzo_forte_line", "<keyword id=\"Stance_Defensive\">Posture défensive</>, tous les ennemis brûlent et sont <keyword id=\"StatusEffect_Mark\">marqués</> : passe en <keyword id=\"Stance_Virtuose\">Virtuose</> et rejoue.", "<keyword id=\"Stance_Defensive\">Defensive Stance</>, all enemies <keyword id=\"StatusEffect_Burn\">Burning</> and <keyword id=\"StatusEffect_Mark\">Marked</>: switches to <keyword id=\"Stance_Virtuose\">Virtuose</> and plays a second turn."},
    {"skill_egide_word", "", ""},
    {"skill_egide_join", "", ""},
    {"skill_egide_line", "Chaque coup paré pour un allié le <keyword id=\"Heal\">soigne</> de 10 %.", "Each hit parried for an ally <keyword id=\"Heal\">Heals</> them by 10%."},
    {"skill_percee_word", "Stance_Virtuose", "Stance_Virtuose"},
    {"skill_percee_join", "(10 parades : dégâts x4 si <keyword id=\"StatusEffect_Mark\">marquée</>)", "(10 Parries: 4x damage if <keyword id=\"StatusEffect_Mark\">Marked</>)"},
    {"skill_percee_line", "<keyword id=\"Stance_Virtuose\">Virtuose</>, 10 parades : dégâts x4 si <keyword id=\"StatusEffect_Mark\">marquée</>.", "<keyword id=\"Stance_Virtuose\">Virtuose</>, 10 Parries: 4x damage if <keyword id=\"StatusEffect_Mark\">Marked</>."},
    {"skill_fleuret_fury_word", "", ""},
    {"skill_fleuret_fury_join", "", ""},
    {"skill_fleuret_fury_line", "<keyword id=\"Stance_Virtuose\">Virtuose</>, 5 parades : gagne 2 <keyword id=\"Shield\">Boucliers</>.", "<keyword id=\"Stance_Virtuose\">Virtuose</>, 5 Parries: gains 2 <keyword id=\"Shield\">Shields</>."},
    {"skill_momentum_strike_word", "Stance_Virtuose", "Stance_Virtuose"},
    {"skill_momentum_strike_join", "(15 parades : x6 si <keyword id=\"StatusEffect_Mark\">marquée</>, puis Malédiction 2 tours)", "(15 Parries: 6x damage if <keyword id=\"StatusEffect_Mark\">Marked</>, 2-turn Curse)"},
    {"skill_momentum_strike_line", "<keyword id=\"Stance_Virtuose\">Virtuose</>, 15 parades : dégâts x6 si <keyword id=\"StatusEffect_Mark\">marquée</>, puis Malédiction 2 tours.", "<keyword id=\"Stance_Virtuose\">Virtuose</>, 15 Parries: 6x damage if <keyword id=\"StatusEffect_Mark\">Marked</>, 2-turn Curse."},
    {"skill_payback_word", "id=\"Break\"", "id=\"Break\""},
    {"skill_payback_join", "(<keyword id=\"Stance_Virtuose\">Virtuose</>, 20 parades : toujours, dégâts x4)", "(<keyword id=\"Stance_Virtuose\">Virtuose</>, 20 Parries: always, 4x damage)"},
    {"skill_payback_line", "<keyword id=\"Stance_Virtuose\">Virtuose</>, 20 parades : <keyword id=\"Break\">brise</> toujours, dégâts x4.", "<keyword id=\"Stance_Virtuose\">Virtuose</>, 20 Parries: always <keyword id=\"Break\">Breaks</>, 4x damage."},
    {"skill_focused_foretell_word", "", ""},
    {"skill_focused_foretell_join", "", ""},
    {"skill_focused_foretell_line", "Les coups des alliés y appliquent 2 <keyword id=\"Foretell\">Présage</>.", "Allies' hits on it apply 2 <keyword id=\"Foretell\">Foretell</>."},
    {"skill_marking_card_word", "", ""},
    {"skill_marking_card_join", "", ""},
    {"skill_marking_card_line", "Le coup d'allié qui consomme la <keyword id=\"StatusEffect_Mark\">Marque</> applique 5 <keyword id=\"Foretell\">Présage</>.", "The ally hit that uses up the <keyword id=\"StatusEffect_Mark\">Mark</> applies 5 <keyword id=\"Foretell\">Foretell</>."},
    {"skill_searing_bond_word", "", ""},
    {"skill_searing_bond_join", "", ""},
    {"skill_searing_bond_line", "Les coups de <keyword id=\"Element_Fire\">Feu</> des alliés en appliquent 2 à chacun.", "Allies' <keyword id=\"Element_Fire\">Fire</> hits apply 2 to each."},
    {"skill_spectral_sweep_word", "id=\"CriticalHit\"", "id=\"CriticalHit\""},
    {"skill_spectral_sweep_join", "(ceux des alliés : 3)", "(allies' apply 3)"},
    {"skill_spectral_sweep_line", "Les <keyword id=\"CriticalHit\">coups critiques</> des alliés appliquent 3 <keyword id=\"Foretell\">Présage</>.", "Allies' <keyword id=\"CriticalHit\">Critical Hits</> apply 3 <keyword id=\"Foretell\">Foretell</>."},
    {"skill_twilight_slash_word", "", ""},
    {"skill_twilight_slash_join", "", ""},
    {"skill_twilight_slash_line", "La moitié reste pour les alliés.", "Half of it stays for the allies."},
    {"skill_sciel_rush_from", "à 1-3 alliés", "to 1-3 allies"},
    {"skill_sciel_rush_to", "à tous les alliés", "to all allies"},
    {"skill_sciel_rush_word", "", ""},
    {"skill_sciel_rush_join", "", ""},
    {"skill_sciel_rush_line", "Tous les alliés reçoivent <keyword id=\"Buff_Rush\">Rapidité</>.", "All allies get <keyword id=\"Buff_Rush\">Rush</>."},
    {"skill_intervention_word", "", ""},
    {"skill_intervention_join", "", ""},
    {"skill_intervention_line", "Son premier coup qui consomme <keyword id=\"Foretell\">Présage</> compte double.", "Their first hit that consumes <keyword id=\"Foretell\">Foretell</> counts double."},
    {"skill_fortunes_fury_word", "", ""},
    {"skill_fortunes_fury_join", "", ""},
    {"skill_fortunes_fury_line", "Pendant le <keyword id=\"Foretell_Twilight\">Crépuscule</>, un autre allié aussi.", "During <keyword id=\"Foretell_Twilight\">Twilight</>, another ally gets it too."},
    {"skill_immolation_word", "Consomme", "Consumes"},
    {"skill_immolation_join", "et +25 % de chances de coup critique pour tous tant que la cible brûle",
     "and +25% Critical Chance for everyone while it Burns"},
    {"skill_immolation_line", "Consommer une Tache de Glace : +25 % de chances de coup critique pour tous tant que la cible brûle.",
     "Consuming an Ice Stain gives everyone +25% Critical Chance while the target Burns."},
    {"skill_wildfire_word", "Consomme", "Consumes"},
    {"skill_wildfire_join", "et +25 % de chances de coup critique pour tous sur les ennemis qu'il brûle",
     "and +25% Critical Chance for everyone on enemies it Burns"},
    {"skill_wildfire_line", "Consommer 2 Taches de Glace : +25 % de chances de coup critique pour tous sur les ennemis qu'il brûle.",
     "Consuming 2 Ice Stains gives everyone +25% Critical Chance on enemies it Burns."},
    {"skill_rockslide_word", "Consomme", "Consumes"},
    {"skill_rockslide_join", "et rend la cible <keyword id=\"Buff_Defenseless\">sans défense</> pendant 3 tours", "and applies <keyword id=\"Buff_Defenseless\">Defenceless</> for 3 turns"},
    {"skill_rockslide_line", "Consommer une Tache de Foudre, de Glace et de Feu rend la cible <keyword id=\"Buff_Defenseless\">sans défense</> pendant 3 tours.",
     "Consuming a Lightning, an Ice and a Fire Stain applies <keyword id=\"Buff_Defenseless\">Defenceless</> for 3 turns."},
    {"skill_rebirth_word", "Consomme", "Consumes"},
    {"skill_rebirth_join", "et donner <keyword id=\"Buff_Regen\">Régénération</>, <keyword id=\"Buff_Shell\">Carapace</> et <keyword id=\"Buff_Rush\">Rapidité</> pendant 3 tours", "and give <keyword id=\"Buff_Regen\">Regen</>, <keyword id=\"Buff_Shell\">Shell</> and <keyword id=\"Buff_Rush\">Rush</> for 3 turns"},
    {"skill_rebirth_line", "Consommer 3 Taches de Foudre donne <keyword id=\"Buff_Regen\">Régénération</>, <keyword id=\"Buff_Shell\">Carapace</> et <keyword id=\"Buff_Rush\">Rapidité</> pendant 3 tours.", "Consuming 3 Lightning Stains gives <keyword id=\"Buff_Regen\">Regen</>, <keyword id=\"Buff_Shell\">Shell</> and <keyword id=\"Buff_Rush\">Rush</> for 3 turns."},
    {"skill_ice_lance_word", "Consomme", "Consumes"},
    {"skill_ice_lance_join", "et provoquer tous les ennemis vers l'autre joueur jusqu'au prochain tour de Lune",
     "and Taunt all enemies onto the other player until Lune's next turn"},
    {"skill_ice_lance_line", "Consommer une Tache de Terre provoque tous les ennemis vers l'autre joueur jusqu'au prochain tour de Lune.",
     "Consuming an Earth Stain Taunts all enemies onto the other player until Lune's next turn."},
    {"skill_healing_light_word", "Consomme", "Consumes"},
    {"skill_healing_light_join", "et donner <keyword id=\"Buff_Regen\">Régénération</> pendant 3 tours", "and give <keyword id=\"Buff_Regen\">Regen</> for 3 turns"},
    {"skill_healing_light_line", "Consommer 2 Taches de Terre donne <keyword id=\"Buff_Regen\">Régénération</> pendant 3 tours.", "Consuming 2 Earth Stains gives <keyword id=\"Buff_Regen\">Regen</> for 3 turns."},
    {"skill_thunderfall_word", "Consomme", "Consumes"},
    {"skill_thunderfall_join", "et donner 1 <keyword id=\"APShard\">PA</> à tous les héros par coup critique", "and give all heroes 1 <keyword id=\"APShard\">AP</> per Critical Hit"},
    {"skill_thunderfall_line", "Consommer une Tache de Feu : chaque coup critique donne 1 <keyword id=\"APShard\">PA</> à tous les héros.", "Consuming a Fire Stain gives all heroes 1 <keyword id=\"APShard\">AP</> per Critical Hit."},
    {"skill_electrify_word", "Consomme", "Consumes"},
    {"skill_electrify_join", "et donner 1 <keyword id=\"APShard\">PA</> à tous les héros par coup critique", "and give all heroes 1 <keyword id=\"APShard\">AP</> per Critical Hit"},
    {"skill_electrify_from", "to generate one Light Stain<img id=\"Stain_Light\"/>", "to generate one Light Stain<img id=\"Stain_Light\"/>"},
    {"skill_electrify_to", "to gain one <img id=\"Stain_Light\"/>", "to gain one <img id=\"Stain_Light\"/>"},
    {"skill_electrify_line", "Consommer une Tache de Feu : chaque coup critique donne 1 <keyword id=\"APShard\">PA</> à tous les héros.", "Consuming a Fire Stain gives all heroes 1 <keyword id=\"APShard\">AP</> per Critical Hit."},
    {"skill_earth_rising_word", "Consomme", "Consumes"},
    {"skill_earth_rising_join", "et donner <keyword id=\"Buff_Shell\">Carapace</> à un allié au hasard pendant 3 tours", "and give <keyword id=\"Buff_Shell\">Shell</> to a random ally for 3 turns"},
    {"skill_earth_rising_line", "Consommer une Tache de Foudre donne <keyword id=\"Buff_Shell\">Carapace</> à un allié au hasard pendant 3 tours.", "Consuming a Lightning Stain gives <keyword id=\"Buff_Shell\">Shell</> to a random ally for 3 turns."},
    {"skill_thermal_transfer_word", "Consomme", "Consumes"},
    {"skill_thermal_transfer_join", "et doubler la <keyword id=\"StatusEffect_Burn\">Brûlure</> de la cible", "and double the target's <keyword id=\"StatusEffect_Burn\">Burn</>"},
    {"skill_thermal_transfer_line", "Consommer 2 Taches de Terre double la <keyword id=\"StatusEffect_Burn\">Brûlure</> de la cible.", "Consuming 2 Earth Stains doubles the target's <keyword id=\"StatusEffect_Burn\">Burn</>."},
    {"skill_mayhem_line", "Toutes <img id=\"Stain_Generic\"/> : dégâts élevés, 4 peuvent <keyword id=\"Break\">briser</>\n4 <img id=\"Stain_Fire\"/> : dégâts très élevés, 100 <keyword id=\"StatusEffect_Burn\">Brûlures</>\n4 <img id=\"Stain_Ice\"/> : étourdit tous, rejoue\n4 <img id=\"Stain_Lightning\"/> : PA max, 6-12 coups, critiques +2\n4 <img id=\"Stain_Earth\"/> : 4 <keyword id=\"Shield\">Boucliers</>, alliés 2 et <keyword id=\"Buff_Shell\">Carapace</>\n4 <img id=\"Stain_Light\"/> : dégâts extrêmes, étourdit, relève tous",
     "All <img id=\"Stain_Generic\"/>: high damage, 4 can <keyword id=\"Break\">Break</>\n4 <img id=\"Stain_Fire\"/>: very high damage, 100 <keyword id=\"StatusEffect_Burn\">Burn</>\n4 <img id=\"Stain_Ice\"/>: Stuns all enemies, second turn\n4 <img id=\"Stain_Lightning\"/>: full AP for all, 6-12 hits, Crits +2\n4 <img id=\"Stain_Earth\"/>: 4 <keyword id=\"Shield\">Shields</>, allies 2 and <keyword id=\"Buff_Shell\">Shell</>\n4 <img id=\"Stain_Light\"/>: extreme damage, Stuns, full revive"},
    {"taunt_start", "Provocation : les ennemis attaquent {0}", "Taunt: enemies attack {0}"},
    {"taunt_tag", "PROVOCATION", "TAUNT"},
    // Pictos and Luminas: "_line" follows the game's own text, "_all" stands in its place
    {"picto_RewardingMark_line", "Le héros qui a posé la Marque gagne aussi 1 PA.", "The hero who placed the Mark also gains 1 AP."},
    {"picto_BootyHunter_line", "Les alliés gagnent 1 PA.", "Allies gain 1 AP."},
    {"picto_EnergyBreak_line", "Les alliés gagnent 1 PA.", "Allies gain 1 AP."},
    {"picto_SosShell_line", "L'allié le plus affaibli reçoit aussi Carapace.", "The ally with the lowest Health also gains Shell."},
    {"picto_HealingMark_all", "Toucher un ennemi Marqué soigne de 25% l'allié le plus affaibli. Une fois par tour.", "Hitting a Marked enemy heals the ally with the lowest Health by 25%. Once per turn."},
    {"picto_CleansingTint_line", "Agit sur toute l'équipe, Malédiction comprise.", "Affects the whole team and removes Curse too."},
    {"picto_Teamwork_all", "10% de dégâts en plus pour chaque allié en vie.", "10% increased damage for each living ally."},
    {"picto_DeathBombPhysical_line", "Les alliés reçoivent Puissance pendant 3 tours.", "Allies gain Powerful for 3 turns."},
    {"picto_CritChanceBurn_all", "25% de dégâts critiques en plus contre les ennemis qui brûlent.", "25% increased Critical damage on Burning enemies."},
    {"picto_ManOfParry_all", "Les contre-attaques infligent le double de dégâts, mais les dégâts reçus sont doublés.", "Counterattacks deal double damage, but damage received is doubled."},
    {"omen_sun", "Soleil : les compétences des alliés appliquent Présage et les soignent", "Sun: allies' skill hits apply Foretell and heal them"},
    {"omen_moon", "Lune : les compétences des alliés consomment Présage pour plus de dégâts", "Moon: allies' skill hits consume Foretell for more damage"},
    {"twilight_start", "Crépuscule : +{0} % de dégâts pour tous les héros", "Twilight: +{0}% damage for all heroes"},
    {"twilight_bleed", "Sciel : {0} saignements par attaque, les plaques comptent à moitié", "Sciel: {0} bleed stacks per slash, plates count half"},
    {"card_owed", "Sciel : la carte arrive après sa prochaine compétence", "Sciel: the card comes after Sciel's next skill"},
    {"twilight_no_card", "Sciel est au Crépuscule : pas de nouvelle carte", "Sciel is in Twilight: no new card"},
    {"skill_bleeds", "Crépuscule : 1 Saignement ({0} %) par carte.", "Twilight: 1 Bleed ({0}%) per card."},
    {"skill_bleeds_less", "Crépuscule : 1 Saignement ({0} %) pour {1} cartes.", "Twilight: 1 Bleed ({0}%) per {1} cards."},
    {"skill_end_slice", "Crépuscule : Saignement d'un coup, x{0}.", "Twilight: Bleed at once, x{0}."},
    {"skill_harvest", "Dégâts moyens, élément de l'arme. 1 coup.\n<keyword id=\"Heal\">Soigne</> Sciel de 40 %, +5 % par <keyword id=\"Foretell\">Présage</> consommé.\nCrépuscule : consomme le Saignement, équipe +{0} % chacun{1}.",
     "Medium damage, weapon's element. 1 hit.\n<keyword id=\"Heal\">Heals</> self by 40%, +5% per <keyword id=\"Foretell\">Foretell</> consumed.\nTwilight: uses up Bleed, heals all {0}% each{1}."},
    {"skill_harvest_one", ", {0} : 1 allié relevé", ", {0}: revives 1"},
    {"skill_harvest_all", ", {0} : tous", ", {0}: all"},
    {"bleed_start", "{0} saigne ({1})", "{0} is bleeding ({1})"},
    {"bleed_mark", "SAIGNE {0}", "BLEED {0}"},
    {"bleed_line", "{0} : {1} saignements, {2} par tour", "{0}: {1} bleed, {2} per turn"},
    {"bleed_burst", "Saignement libéré d'un coup, {0}", "End Slice rips it open: {0}"},
    {"bleed_drink", "Moisson : {0} saignements, équipe soignée de {1} %", "Harvest: {0} bleed used, team healed {1}%"},
    {"bleed_raise", "Moisson : {0} saignements, équipe soignée de {1} % et relevée", "Harvest: {0} bleed used, team healed {1}%, the fallen rise"},
    {"plates_line", "Plaques {0}/{1}", "Plates {0}/{1}"},
    {"plates_open", "BRISÉ : plaques ignorées ({0}/{1})", "BROKEN: plates ignored ({0}/{1})"},
    {"sundered_line", "BRISÉ : {0} % de dégâts physiques en plus", "BROKEN: {0}% more physical damage"},
    {"plates_back", "L'ennemi se relève, plaques : {0}", "The enemy recovers, plates: {0}"},
    {"armor_line", "Armure : {0}", "Armor: {0}"},
    {"skill_conductive", "Avec une <img id=\"Stain_Lightning\"/> en plus : Choc pendant {0} tours.", "With a <img id=\"Stain_Lightning\"/> too: Shock for {0} turns."},
    {"skill_mayhem_shock_from", "PA max, 6-12 coups, critiques +2", "full AP for all, 6-12 hits, Crits +2"},
    {"skill_mayhem_shock_to", "PA max, 6-12 coups, crit. +2, Choc", "full AP, 6-12 hits, Crits +2, Shock"},
    {"shock_line", "{0} : choc {1}/{2}", "{0}: shock {1}/{2}"},
    {"shock_mark", "CHOC {0}/{1}", "SHOCK {0}/{1}"},
    {"conductive_line", "{0} : choc conducteur {1}/{2}", "{0}: conductive shock {1}/{2}"},
    {"conductive_mark", "CHOC+ {0}/{1}", "SHOCK+ {0}/{1}"},
    {"overload_line", "{0} : SURCHARGÉ ({1})", "{0}: OVERLOADED ({1})"},
    {"overload_mark", "SURCHARGÉ {0}", "OVERLOAD {0}"},
    {"overload_start", "{0} est surchargé pendant {1} tours : les éléments font plus mal, mais il a Rapidité", "{0} is Overloaded for {1} turns: elements hit harder, but it has Rush"},
    {"landed_shell", "{0} a touché : Carapace pendant {1} tour(s)", "{0} landed its slam: Shell, turns: {1}"},
    {"landed_shields", "{0} a touché : un bouclier pour ses alliés", "{0} landed its attack: a shield for each ally"},
    {"landed_ap", "{0} prend 1 PA à {1}", "{0} knocks 1 AP out of {1}"},
    {"landed_leech", "{0} a touché et se soigne", "{0} landed its attack and heals itself"},
    {"landed_heal", "{0} a touché et soigne un allié", "{0} landed its attack and heals an ally"},
    {"frost_line", "{0} : givre {1}/{2}", "{0}: frost {1}/{2}"},
    {"frost_mark", "GIVRE {0}/{1}", "FROST {0}/{1}"},
    {"frozen_mark", "GELÉ", "FROZEN"},
    {"brittle_mark", "FRAGILE {0}", "BRITTLE {0}"},
    {"frozen_line", "{0} : GELÉ", "{0}: FROZEN"},
    {"brittle_line", "{0} : fragile ({1})", "{0}: brittle ({1})"},
    {"frozen_start", "{0} est gelé : le feu dégèle, les coups physiques font peu", "{0} is frozen: fire thaws, physical hits do little"},
    {"frozen_thawed", "{0} est dégelé", "{0} has thawed"},
    {"brittle_start", "{0} sort de la glace, fragile pendant {1} tours : physique et terre font plus", "{0} breaks out of the ice, brittle for {1} turns: physical and earth hit harder"},
    {"plate_broken", "Une plaque est brisée, encore {0}", "Plate broken, {0} left"},
    {"plates_gone", "Plus de plaques : l'ennemi subit tous les dégâts", "All plates broken: the enemy takes full damage"},
    {"plates_card_title", "Plaques", "Plates"},
    {"plates_card_1", "Cet ennemi est blindé. Chaque plaque affaiblit vos coups.", "This enemy is armored. Each plate weakens your hits."},
    {"plates_card_2", "Brisez-le pour en faire sauter une, puis frappez fort tant qu'il est à terre !", "Break it to knock one off, then hit it hard while it's down!"},
    {"plates_card_3", "La Surcharge de Gustave en brise aussi une, à pleine charge.", "Gustave's Overcharge at full charge breaks one too."},
    {"plates_card_close", "Espace : continuer", "Space: continue"},
    {"parry_tag", "PARADES {0}", "PARRY {0}"},
    {"taunt_end", "Fin de la provocation", "The taunt is over"},
    {"turn_forced", "Temps écoulé : {0} attaque automatiquement", "Time is up: {0} attacks automatically"},
    {"pilot_at_merchant", "Le meneur est chez le marchand : ses achats arrivent chez vous", "The leader is at the merchant: their purchases reach you"},
    {"duel_hint", "Ce duel se joue à deux. Votre héros si l'autre joueur le lance : {0} (F3 pour changer)",
                  "These duels are for two. Your hero if the other player starts one: {0} (F3 to change)"},
    {"duel_hero", "Votre héros pour les duels : {0}. Encore F3 pour un autre", "Your hero for duels: {0}. F3 again for another one"},
    {"duel_not_started", "Le duel n'a pas pu démarrer ici", "The duel could not start here"},
    {"pilot_bought", "Le meneur a acheté un article", "The leader bought an item"},
    // Aperçu de l'action que prépare un autre joueur pendant son tour ({1} : action, {2} : cibles)
    {"intent_target", "{0} prépare {1} → {2}", "{0} is preparing {1} → {2}"},
    {"intent_action", "{0} prépare {1}", "{0} is preparing {1}"},
    {"intent_targets", "{0} vise {1}", "{0} is targeting {1}"},
    {"intent_attack", "une attaque", "an attack"},
    {"intent_skill_menu", "une compétence…", "a skill…"},
    {"intent_item_menu", "un objet…", "an item…"},
    {"intent_free_aim", "un tir en visée libre", "a free-aim shot"},
    {"paused_by", "Pause demandée par {0}", "Paused by {0}"},
    {"waiting_players", "En attente des autres joueurs…", "Waiting for the other players…"},
    {"waiting_battle_end", "En attente de la fin du combat de l'hôte…", "Waiting for the host's battle to end…"},
    {"joining", "Connexion à la partie de l'hôte…", "Joining the host's game…"},
    {"loading_host_game", "Chargement de la partie de l'hôte…", "Loading the host's game…"},
    {"resyncing", "Resynchronisation avec l'hôte…", "Resynchronizing with the host…"},
    // Défaite (D33) : seul l'hôte choisit « Réessayer » ou « Abandonner »
    {"defeat_host_choosing", "Défaite : {0} choisit (réessayer ou abandonner)…", "Defeat: {0} is choosing (retry or give up)…"},
    {"defeat_host_retry", "{0} réessaie le combat", "{0} retries the battle"},
    {"defeat_host_reserve", "{0} envoie l'équipe de réserve", "{0} sends the reserve team"},
    {"defeat_host_abandon", "{0} abandonne le combat : chargement de sa partie…", "{0} gave up the battle: loading their game…"},
    {"defeat_host_silent", "{0} ne choisit pas : à vous de choisir", "{0} is not choosing: your call"},
    {"player_joined", "{0} a rejoint la partie", "{0} joined the game"},
    {"player_left", "{0} a quitté la partie : l'hôte reprend ses personnages", "{0} left the game: the host takes over their characters"},
    {"player_lost", "Connexion perdue avec {0} : l'hôte reprend ses personnages", "Lost connection to {0}: the host takes over their characters"},
    {"host_left", "L'hôte a quitté la partie. Session terminée.", "The host left the game. Session over."},
    {"host_lost", "Connexion à l'hôte perdue. Session terminée.", "Lost connection to the host. Session over."},
    {"host_unreachable", "L'hôte ne répond pas. Session terminée.", "The host does not answer. Session over."},
    {"rejected", "Connexion refusée : {0}", "Connection refused: {0}"},
    {"reject_protocol", "versions du mod incompatibles (protocole hôte {0}, vous {1})", "incompatible mod versions (host protocol {0}, yours {1})"},
    {"reject_full", "la partie est complète", "the game is full"},
    {"pilot_is", "{0} mène l'exploration", "{0} is leading the exploration"},
    {"build_not_yours", "{0} est contrôlé par {1} : modification annulée", "{0} is controlled by {1}: change undone"},
    {"build_item_worn", "{0} le porte déjà : {1} remet son équipement", "{0} already wears that: {1} puts it back"},
    {"build_item_taken", "L'autre joueur vient de l'équiper : {0} remet son équipement", "The other player just put that on: {0} puts it back"},
    {"party_host_only", "Seul l'hôte choisit l'équipe", "Only the host picks the team"},
    {"economy_rejected", "Achat ou amélioration impossible chez l'hôte : resynchronisation", "Purchase or upgrade not possible on the host: resynchronizing"},
    {"session_open", "Partie ouverte au coop", "Game open for coop"},
    {"watching", "{0} joue {1}. Vous regardez jusqu'à ce qu'un autre héros vous rejoigne.", "{0} plays {1}. You watch until another hero joins."},
    {"owner_changed", "{0} est maintenant contrôlé par {1}", "{0} is now controlled by {1}"},
    {"steam_unavailable", "Steam indisponible pour le coop : {0}", "Steam is not available for coop: {0}"},
    {"steam_lobby_failed", "Lobby Steam impossible : {0}", "Steam lobby failed: {0}"},
    {"session_open_steam", "Partie ouverte au coop : F7 pour inviter un ami", "Game open for coop: press F7 to invite a friend"},
    {"steam_no_friend_lobby", "Aucun ami n'a ouvert de partie coop", "No friend has an open coop game"},
    {"coop_opened_menu", "Partie coop ouverte : invitez vos amis, puis lancez une nouvelle partie ou chargez la vôtre",
                         "Coop game open: invite your friends, then start a new game or load yours"},
    // Copie coop (D15)
    {"copy_host_hint", "Coop : F10 pour héberger la partie coop de {0} (copie du {1})", "Coop: press F10 to host {0}'s coop game (copy from {1})"},
    {"copy_client_hint", "Copie de la partie coop de {0} gardée (du {1}). Pour l'héberger : jeu lancé sans option -e33role, puis F10 au menu",
                         "Copy of {0}'s coop game kept (from {1}). To host it: start the game without -e33role, then F10 at the menu"},
    {"copy_hosting", "Partie coop de {0} (copie du {1}) : la progression est enregistrée dans la copie coop, pas dans vos sauvegardes",
                     "{0}'s coop game (copy from {1}): progress is saved in the coop copy, not in your saves"},
    {"copy_personal_save_blocked", "Coop : écriture dans vos sauvegardes perso bloquée", "Coop: write to your personal saves blocked"},
    {"copy_error", "Coop : copie de la partie impossible ({0})", "Coop: coop copy unavailable ({0})"},
    // Panneau « Coop » du menu pause (native/ui/owners_ui.cpp)
    {"coop_title", "Expédition coop", "Coop expedition"},
    {"coop_session", "Hôte : {0} · {1} joueur(s) · {2}", "Host: {0} · {1} player(s) · {2}"},
    {"coop_transport_steam", "Steam", "Steam"},
    {"coop_transport_udp", "IP directe", "Direct IP"},
    {"coop_you", "{0} (vous)", "{0} (you)"},
    {"coop_reserve", "réserve · {0}", "reserve · {0}"},
    {"coop_change_host", "Pour changer : fermez ce menu, puis F5.", "To change this: close this menu, then press F5."},
    {"coop_change_client", "La répartition est choisie par l'hôte.", "The host decides who plays whom."},
    {"hint_invite", "Inviter", "Invite"},
    {"hint_take", "Prendre la main", "Take control"},
    {"hint_heroes", "Qui joue qui", "Heroes"},
    {"you", "vous", "you"},
    {"host", "l'hôte", "the host"},
    // Attente détaillée : qui on attend et pourquoi ({1} : secondes écoulées, vide au début)
    {"wait_loading", "{0} charge la zone…{1}", "{0} is loading the area…{1}"},
    {"wait_joining", "{0} charge votre partie…{1}", "{0} is loading your game…{1}"},
    {"wait_cinematic", "En attente de {0}, qui regarde une cinématique", "Waiting for {0}, who is watching a cutscene"},
    {"wait_dialogue", "En attente de {0}, en pleine conversation", "Waiting for {0}, who is in a conversation"},
    {"on_cinematic", "{0} regarde une cinématique", "{0} is watching a cutscene"},
    {"on_dialogue", "{0} est en pleine conversation", "{0} is in a conversation"},
    {"wait_menu", "En attente de {0}, qui est dans un menu", "Waiting for {0}, who is in a menu"},
    {"wait_reconnecting", "En attente de {0}, qui se reconnecte…", "Waiting for {0} to reconnect…"},
    {"wait_battle_prep", "En attente de {0}, qui entre en combat…", "Waiting for {0} to enter the battle…"},
    {"scene_paused_by", "{0} a mis la scène en pause", "{0} paused the cutscene"},
    {"talk_led", "{0} fait avancer la conversation", "{0} turns the pages of this talk"},
    {"victory_needed", "{0} continue et a besoin de vous : cet écran va se fermer", "{0} goes on and needs you: this screen is about to close"},
    {"victory_closed", "{0} a continué : l'écran de victoire s'est fermé", "{0} went on, so the victory screen was closed"},
    {"wait_generic", "En attente de {0}…", "Waiting for {0}…"},
    // Attentes bornées : la partie ne reste jamais figée sur un joueur qui ne répond plus
    {"battle_started_without", "{0} n'entre pas dans le combat : il commence sans attendre", "{0} is not entering the battle: it starts without them"},
    {"turn_forced_stuck", "{0} ne répond plus : attaque automatique", "{0} is not responding: automatic attack"},
    {"seconds_suffix", " {0} s", " {0} s"},
    {"names_and", "{0} et {1}", "{0} and {1}"},
    // Joueur en retard (cinématique ou dialogue encore en cours ici)
    {"waited_by_one", "{0} a fini et vous attend", "{0} is done and waiting for you"},
    {"waited_by_many", "{0} ont fini et vous attendent", "{0} are done and waiting for you"},
    {"skip_mine", "Passer la scène : en attente de {0}", "Skip: waiting for the other player ({0})"},
    {"skip_other", "{0} veut passer la scène : maintenir Échap pour passer aussi", "{0} wants to skip this scene: hold Esc to skip too"},
    {"skip_hint", "Maintenir Échap pour passer", "Hold Esc to skip"},
    // Client : l'hôte n'est pas encore à un point sûr pour l'envoi de sa partie
    {"join_wait_narrative", "{0} regarde une cinématique : vous entrerez dans sa partie juste après", "{0} is watching a cutscene: you will join right after"},
    {"join_wait_loading", "{0} charge la zone : vous entrerez dans sa partie juste après", "{0} is loading the area: you will join right after"},
    // Menu principal : partie coop d'un ami
    {"join_button", "Rejoindre {0}", "Join {0}"},
    {"join_button_sub", "partie coop ouverte", "coop game open"},
    {"friend_invite", "{0} joue en coop · F7 Rejoindre sa partie", "{0} is playing coop · F7 Join their game"},
    // Mode neutre (D18) : rôle décidé en jeu
    {"a_player", "un joueur", "a player"},
    {"coop_ready_hint", "Coop : F7 pour ouvrir votre partie à vos amis Steam", "Coop: press F7 to open your game to your Steam friends"},
    {"invite_in_game", "Invitation coop reçue : revenez au menu principal pour rejoindre la partie de votre ami",
                       "Coop invite received: go back to the main menu to join your friend's game"},
    {"open_not_in_battle", "Coop : ouvrez votre partie hors combat (F7)", "Coop: open your game outside of battle (F7)"},
    {"coop_session_none", "Pas de session · F7 dans une partie chargée pour inviter un ami", "No session · F7 in a loaded game to invite a friend"},
    // Mises à jour (native/sync/update.cpp)
    {"update_available", "Nouvelle version {0} du mod coop disponible — U pour mettre à jour", "Coop mod version {0} is available — press U to update"},
    {"update_staged", "Mise à jour {0} du mod coop prête : installée à la fermeture du jeu", "Coop mod update {0} is ready: it installs when you close the game"},
    {"update_now", "Mise à jour du mod coop ({0})… le jeu va redémarrer", "Updating the coop mod ({0})… the game will restart"},
    {"update_need_ours", "L'hôte a la version {0} du mod coop, vous la {1} — U pour mettre à jour (le jeu redémarre)",
                         "The host has coop mod version {0}, you have {1} — press U to update (the game restarts)"},
    {"update_need_ours_off", "Version du mod différente ({0} chez l'autre joueur, {1} chez vous) : mettez à jour avec « Installer E33 Coop.exe »",
                             "Different mod version ({0} for the other player, {1} for you): update with \"Installer E33 Coop.exe\""},
    {"update_need_ours_host", "{0} a une version plus récente du mod coop ({1}, vous {2}) : U au menu principal pour mettre à jour",
                              "{0} has a newer coop mod ({1}, you {2}): press U at the main menu to update"},
    {"update_need_ours_host_auto", "{0} a une version plus récente du mod coop ({1}, vous {2}) : mise à jour installée à la fermeture du jeu",
                                   "{0} has a newer coop mod ({1}, you {2}): the update installs when you close the game"},
    {"builds_differ", "{0} a un autre build du mod coop ({1}, vous {2}) : installez le même sur les deux PC", "{0} has a different build of the coop mod ({1}, yours is {2}): install the same one on both PCs"},
    {"update_need_other", "{0} doit mettre à jour le mod coop (sa version : {1}, la vôtre : {2})", "{0} must update the coop mod (their version: {1}, yours: {2})"},
    {"update_no_installer", "Installateur absent : téléchargez « Installer E33 Coop.exe » sur github.com/kipavy/e33-coop/releases",
                            "Installer missing: download \"Installer E33 Coop.exe\" from github.com/kipavy/e33-coop/releases"},
    // Options (native/ui/options.cpp)
    {"options_card", "Options coop {0}/{1} · {2} : {3} — F9 suivant · Maj+F9 changer", "Coop options {0}/{1} · {2}: {3} — F9 next · Shift+F9 change"},
    {"coop_options", "Options", "Options"},
    {"hint_row", "Ligne", "Row"},
    {"hint_change", "Changer", "Change"},
    {"opt_lang", "Langue du mod", "Mod language"},
    {"opt_updates", "Mises à jour", "Updates"},
    {"opt_aim_cam", "Visée de l'autre joueur", "Other player's aim view"},
    {"opt_turndep", "Attente sans figer", "Wait without freezing"},
    {"opt_duo_parry", "Parade en duo (hôte)", "Duo parry (host)"},
    {"opt_turn_timer", "Minuteur de tour (hôte)", "Turn timer (host)"},
    {"opt_auto", "auto (Windows)", "auto (Windows)"},
    {"opt_updates_auto", "auto (à la fermeture du jeu)", "auto (when the game closes)"},
    {"opt_updates_ask", "demander", "ask"},
    {"opt_updates_off", "désactivées", "off"},
    {"opt_on", "oui", "on"},
    {"opt_off", "non", "off"},
    {"opt_none", "aucun", "none"},
    {"opt_by_host", "choisi par l'hôte", "set by the host"},
    {"opt_cmdline", "(option de lancement)", "(launch option)"},
};

Lang g_lang = Lang::Fr;
std::map<std::string, std::string> g_status;
std::map<std::string, std::string> g_status_key;   // set_status_text : clé courante par emplacement
struct Toast { std::string text; double seconds; };
std::deque<Toast> g_pending;
std::map<std::string, int> g_counts;

std::wstring arg(const wchar_t* key) { return cmdline::arg(key); }   // en test : options du scénario seulement

} // namespace

void init()
{
    const std::wstring l = arg(L"e33lang");
    if (l == L"en") g_lang = Lang::En;
    else if (l == L"fr") g_lang = Lang::Fr;
    else g_lang = PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_FRENCH ? Lang::Fr : Lang::En;
}

Lang lang() { return g_lang; }

std::string text(const std::string& key, const std::vector<std::string>& args)
{
    std::string t = key;
    for (const auto& e : kTexts)
        if (key == e.key) { t = g_lang == Lang::Fr ? e.fr : e.en; break; }
    for (size_t i = 0; i < args.size(); ++i) {
        const std::string ph = "{" + std::to_string(i) + "}";
        for (size_t p = t.find(ph); p != std::string::npos; p = t.find(ph, p + args[i].size())) t.replace(p, ph.size(), args[i]);
    }
    return t;
}

void set_status(const std::string& slot, const std::string& key, const std::vector<std::string>& args)
{
    if (key.empty()) { clear_status(slot); return; }
    const std::string t = text(key, args);
    auto it = g_status.find(slot);
    if (it != g_status.end() && it->second == t) return;
    g_status[slot] = t;
    g_status_key[slot] = key;
    ++g_counts[key];
    log().write("ui_status", JsonObj().add("slot", slot).add("key", key).add("text", t));
    overlay::set_line(slot, t);
}

void set_status_text(const std::string& slot, const std::string& key, const std::string& text)
{
    if (text.empty()) { clear_status(slot); return; }
    auto it = g_status.find(slot);
    if (it != g_status.end() && it->second == text) return;
    g_status[slot] = text;
    std::string& k = g_status_key[slot];
    if (k != key) {
        k = key;
        ++g_counts[key];
        log().write("ui_status", JsonObj().add("slot", slot).add("key", key).add("text", text));
    }
    overlay::set_line(slot, text);
}

void clear_status(const std::string& slot)
{
    g_status_key.erase(slot);
    if (!g_status.erase(slot)) return;
    log().write("ui_status", JsonObj().add("slot", slot).add("text", ""));
    overlay::set_line(slot, "");
}

void toast(const std::string& key, const std::vector<std::string>& args, double seconds)
{
    const std::string t = text(key, args);
    ++g_counts[key];
    log().write("ui_toast", JsonObj().add("key", key).add("text", t).add("s", seconds));
    overlay::toast(t, seconds);
}

void tick(double now) { overlay::tick(now); }

const std::map<std::string, std::string>& statuses() { return g_status; }
int count(const std::string& key) { auto it = g_counts.find(key); return it == g_counts.end() ? 0 : it->second; }

} // namespace e33::ui
