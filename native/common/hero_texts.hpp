// What the heroes' skills say in the skill tree and in the box of a fight, all effects of the mod included. Without the game, so that it can be tested alone. Used by ui/skill_texts.cpp.
// The box in a fight holds six lines, and the game's own words together with ours are longer, so these stand in place of the game's text. Keep each within six.
// Lune's stand here in French too. The others have only English: fr is empty, and a French game gets its own words with our sentences added (ui/skill_texts.cpp).
// A '|' ends a part. A part that begins with "?f " shows only with frost on, "?s " with shock, "?n " without shock, "?p " when a Break takes a plate off,
// "?c " when a full Overcharge does, "?d " with that and shock, "?e " with shock only, "?i " when Percée goes past plates.
// {0}: percent that a fire skill does more to a Frozen target, {1}: percent more earth damage to a Brittle one, {2}: turns of Conductive Shock, {3}: plates that a Break takes off, {4}: a full Overcharge.
// {bleed}: what the skill does with bleed in Twilight, a sentence of ui.cpp, or nothing.
#pragma once

#include <array>
#include <string>
#include <string_view>

namespace e33::hero_texts {

struct Text { std::string_view asset, fr, en; };

#define E33_PHYSICAL "<keyword id=\"Element_Physical\">Physical</>"
#define E33_DARK "<keyword id=\"Element_Dark\">Dark</>"
// Nobody can use a Mark of their own (sync/marks.cpp).
#define E33_ALLYS_MARK "on an ally's <keyword id=\"StatusEffect_Mark\">Mark</>"
#define E33_VIRTUOSE "<keyword id=\"Stance_Virtuose\">Virtuose</>"
#define E33_DEFENCELESS "<keyword id=\"Buff_Defenseless\">Defenceless</>"
#define E33_CHARGES "<keyword id=\"Gustave_Charges\">Charges</>"
#define E33_FT "<keyword id=\"Foretell\">Foretell</>"
#define E33_HEAL "<keyword id=\"Heal\">"
#define E33_SUN "\nSun: allies' skills add " E33_FT " and heal."
#define E33_MOON "\nMoon: allies' skills use " E33_FT ", +20%."
#define E33_FIRE "<keyword id=\"Element_Fire\">"
#define E33_ICE "<keyword id=\"Element_Ice\">"
#define E33_LIGHTNING "<keyword id=\"Element_Lightning\">"
#define E33_EARTH "<keyword id=\"Element_Earth\">"
#define E33_BURN "<keyword id=\"StatusEffect_Burn\">"
#define E33_BURNING E33_BURN "Burning</>"
#define E33_AP_EN "<keyword id=\"APShard\">AP</>"
#define E33_AP_FR "<keyword id=\"APShard\">PA</>"
#define E33_CRITS_EN "<keyword id=\"CriticalHit\">Critical Hits</>"
#define E33_CRITS_FR "<keyword id=\"CriticalHit\">Coups critiques</>"
#define E33_BREAK_EN "Can <keyword id=\"Break\">Break</>|?p  (removes {3} plate)|"
#define E33_BREAK_FR "Peut <keyword id=\"Break\">briser</>|?p  (retire {3} plaque)|"
#define E33_F "<img id=\"Stain_Fire\"/>"
#define E33_I "<img id=\"Stain_Ice\"/>"
#define E33_L "<img id=\"Stain_Lightning\"/>"
#define E33_E "<img id=\"Stain_Earth\"/>"
#define E33_W "<img id=\"Stain_Light\"/>"
#define E33_USE_EN(kind) "<keyword id=\"Consume_" kind "\">Consumes</> "
#define E33_USE_FR(kind) "<keyword id=\"Consume_" kind "\">Consomme</> "
// A skill of Lune's that spends a Stain gives Lune 1 AP back, however many it spends (hero_skills.cpp).
#define E33_BACK_EN " (+1 " E33_AP_EN ")"
#define E33_BACK_FR " (+1 " E33_AP_FR ")"
#define E33_THAW_EN "|?f \nThaws " E33_ICE "Frozen</> targets: {0}% more damage.|"
#define E33_THAW_FR "|?f \nDégèle les cibles " E33_ICE "gelées</> : +{0} % de dégâts.|"
#define E33_BRITTLE_EN "|?f \n{1}% more damage to " E33_ICE "Brittle</> targets.|"
#define E33_BRITTLE_FR "|?f \n+{1} % de dégâts aux cibles " E33_ICE "fragiles</>.|"
#define E33_FROST_EN "|?f \nAdds " E33_ICE "Frost</>: enough Freezes the target.|"
#define E33_FROST_FR "|?f \nAjoute du " E33_ICE "givre</>, qui finit par geler.|"
#define E33_CRIT_SHOCK_EN E33_CRITS_EN "|?s  add 1 hit and " E33_LIGHTNING "Shock</>.|?n  trigger an additional hit.|"
#define E33_CRIT_SHOCK_FR E33_CRITS_FR "|?s  : 1 coup et " E33_LIGHTNING "Choc</>.|?n  : un coup de plus.|"
#define E33_LONG_EN "|?s \nWith a " E33_L " too: " E33_LIGHTNING "Shock</> lasts {2} turns.|"
#define E33_LONG_FR "|?s \nAvec une " E33_L " en plus : " E33_LIGHTNING "Choc</> {2} tours.|"
#define E33_MIX_EN "|?f \nIce adds " E33_ICE "Frost</>, Fire thaws.||?s \nLightning Crits apply " E33_LIGHTNING "Shock</>.|"
#define E33_MIX_FR "|?f \nGlace : " E33_ICE "givre</>, Feu : dégèle.||?s \nFoudre critique : " E33_LIGHTNING "Choc</>.|"

inline constexpr std::array kTexts = {
    Text{"DA_Skill_Lune_Immolation",
         "Faibles dégâts de " E33_FIRE "Feu</> et 3 " E33_BURN "Brûlures</> à une cible, 5 sur la <keyword id=\"StatusEffect_Mark\">Marque</> d'un allié. 1 coup.\n"
         E33_USE_FR("Ice") E33_I E33_BACK_FR " : plus de dégâts, +25 % de critiques pour tous tant qu'elle brûle." E33_THAW_FR,
         "Deals low single target " E33_FIRE "Fire</> damage and 3 " E33_BURN "Burn</>, 5 on an ally's <keyword id=\"StatusEffect_Mark\">Mark</>. 1 hit.\n"
         E33_USE_EN("Ice") E33_I E33_BACK_EN " for increased damage and +25% Critical Chance for everyone while it Burns." E33_THAW_EN},
    Text{"DA_Skill_Lune_Wildfire",
         "Inflige des dégâts moyens de " E33_FIRE "Feu</> et 3 " E33_BURN "Brûlures</> à tous les ennemis. 1 coup.\n"
         E33_USE_FR("Ice") E33_I E33_I E33_BACK_FR " : plus de dégâts, +25 % de critiques pour tous sur ceux qu'il brûle." E33_THAW_FR,
         "Deals medium " E33_FIRE "Fire</> damage and 3 " E33_BURN "Burn</> to all enemies. 1 hit.\n"
         E33_USE_EN("Ice") E33_I E33_I E33_BACK_EN " for increased damage and +25% Critical Chance for everyone on those it Burns." E33_THAW_EN},
    Text{"DA_Skill_Lune_IceGust",
         "Inflige des dégâts moyens de " E33_ICE "Glace</> à une cible et la <keyword id=\"Buff_Slow\">ralentit</>. 1 coup." E33_FROST_FR "\n"
         E33_USE_FR("Earth") E33_E E33_BACK_FR " : plus de dégâts, provoque tous les ennemis vers l'autre joueur jusqu'au prochain tour de Lune.",
         "Deals medium single target " E33_ICE "Ice</> damage that <keyword id=\"Buff_Slow\">Slows</> the target. 1 hit." E33_FROST_EN "\n"
         E33_USE_EN("Earth") E33_E E33_BACK_EN " for increased damage and Taunts all enemies onto the other player until Lune's next turn."},
    Text{"DA_Skill_Lune_ThermalTransfer",
         "Inflige de faibles dégâts de " E33_ICE "Glace</> à une cible. 2 coups.|?f  Ajoute du " E33_ICE "givre</>.|\nRend 4 " E33_AP_FR " si la cible " E33_BURN "brûle</>.\n"
         E33_USE_FR("Earth") E33_E E33_E E33_BACK_FR " : rejoue et double la " E33_BURN "Brûlure</> de la cible.",
         "Deals low single target " E33_ICE "Ice</> damage. 2 hits.|?f  Each adds " E33_ICE "Frost</>.|\nGains 4 " E33_AP_EN " if the target is " E33_BURNING ".\n"
         E33_USE_EN("Earth") E33_E E33_E E33_BACK_EN " to play a second turn and double the target's " E33_BURN "Burn</>."},
    Text{"DA_Skill_Lune_EarthQuake",
         "Inflige de faibles dégâts de " E33_EARTH "Terre</> à tous les ennemis. 1 coup.\n"
         E33_USE_FR("Lightning") E33_L E33_BACK_FR " : plus de dégâts, <keyword id=\"Buff_Shell\">Carapace</> à un allié au hasard pendant 3 tours." E33_BRITTLE_FR,
         "Deals low " E33_EARTH "Earth</> damage to all enemies. 1 hit.\n"
         E33_USE_EN("Lightning") E33_L E33_BACK_EN " for increased damage and gives <keyword id=\"Buff_Shell\">Shell</> to a random ally for 3 turns." E33_BRITTLE_EN},
    Text{"DA_Skill_Lune_EarthSpike",
         "Dégâts moyens de " E33_EARTH "Terre</> à une cible. 2 coups. " E33_BREAK_FR "\n"
         E33_USE_FR("Generic") E33_L E33_I E33_F E33_BACK_FR " : bien plus de dégâts, cible <keyword id=\"Buff_Defenseless\">sans défense</> pendant 3 tours." E33_BRITTLE_FR,
         "Deals medium single target " E33_EARTH "Earth</> damage. 2 hits. " E33_BREAK_EN "\n"
         E33_USE_EN("Generic") E33_L E33_I E33_F E33_BACK_EN " for greatly increased damage and <keyword id=\"Buff_Defenseless\">Defenceless</> for 3 turns." E33_BRITTLE_EN},
    Text{"DA_Skill_Lune_Thunderfall",
         "Dégâts moyens de " E33_LIGHTNING "Foudre</> à des ennemis au hasard. 2-6 coups.\n" E33_CRIT_SHOCK_FR "\n"
         E33_USE_FR("Fire") E33_F E33_BACK_FR " : plus de dégâts, 1 " E33_AP_FR " à tous par critique." E33_LONG_FR,
         "Deals medium " E33_LIGHTNING "Lightning</> damage to random enemies. 2-6 hits.\n" E33_CRIT_SHOCK_EN "\n"
         E33_USE_EN("Fire") E33_F E33_BACK_EN " for more damage and 1 " E33_AP_EN " to all heroes per Critical Hit." E33_LONG_EN},
    Text{"DA_Skill_Lune_Electrify",
         "Faibles dégâts de " E33_LIGHTNING "Foudre</> à une cible. 3 coups.\n" E33_CRIT_SHOCK_FR "\n"
         E33_USE_FR("Fire") E33_F E33_BACK_FR " : donne une " E33_W " et 1 " E33_AP_FR " à tous par critique." E33_LONG_FR,
         "Deals low single target " E33_LIGHTNING "Lightning</> damage. 3 hits.\n" E33_CRIT_SHOCK_EN "\n"
         E33_USE_EN("Fire") E33_F E33_BACK_EN " to gain one " E33_W " and give all heroes 1 " E33_AP_EN " per Critical Hit." E33_LONG_EN},
    Text{"DA_Skill_Lune_HealingLight",
         "<keyword id=\"Heal\">Soigne</> l'allié ciblé de 30-50 % de sa santé et dissipe ses altérations.\n"
         E33_USE_FR("Earth") E33_E E33_E E33_BACK_FR " : coûte 0 " E33_AP_FR " et donne <keyword id=\"Buff_Regen\">Régénération</> pendant 3 tours.",
         "<keyword id=\"Heal\">Heals</> the targeted ally by 30-50% Health and dispels Status Effects.\n"
         E33_USE_EN("Earth") E33_E E33_E E33_BACK_EN ": costs 0 " E33_AP_EN " and gives <keyword id=\"Buff_Regen\">Regen</> for 3 turns."},
    Text{"DA_Skill_Lune_Rebirth",
         "Ranime un allié avec 30-70 % de sa santé et 2 " E33_AP_FR " de plus.\n"
         E33_USE_FR("Lightning") E33_L E33_L E33_L E33_BACK_FR " : coûte 0 " E33_AP_FR " et lui donne <keyword id=\"Buff_Regen\">Régénération</>, <keyword id=\"Buff_Shell\">Carapace</> et <keyword id=\"Buff_Rush\">Rapidité</> pendant 3 tours.",
         "Revives an ally with 30-70% Health and 2 additional " E33_AP_EN ".\n"
         E33_USE_EN("Lightning") E33_L E33_L E33_L E33_BACK_EN ": costs 0 " E33_AP_EN " and gives them <keyword id=\"Buff_Regen\">Regen</>, <keyword id=\"Buff_Shell\">Shell</> and <keyword id=\"Buff_Rush\">Rush</> for 3 turns."},
    Text{"DA_Skill_Lune_Revitalization",
         "<keyword id=\"Heal\">Soigne</> 1-3 alliés de 40-60 % de leur santé.\n"
         E33_USE_FR("Fire") E33_F E33_F E33_F E33_BACK_FR " : donne aussi <keyword id=\"Buff_Regen\">Régénération</> pendant 3 tours.",
         "<keyword id=\"Heal\">Heals</> 1-3 allies by 40-60% Health.\n"
         E33_USE_EN("Fire") E33_F E33_F E33_F E33_BACK_EN " to also apply <keyword id=\"Buff_Regen\">Regen</> that heals on turn start for 3 turns."},
    Text{"DA_Skill_Lune_Mayhem",
         "Toutes <img id=\"Stain_Generic\"/>" E33_BACK_FR " : dégâts forts, 4 <keyword id=\"Break\">brisent</>\n"
         "4 " E33_F " : très élevés, 100 " E33_BURN "Brûlures</>\n"
         "4 " E33_I " : étourdit tous, rejoue\n"
         "4 " E33_L " : PA max, 6-12 coups, crit. +2|?s , " E33_LIGHTNING "Choc</>|\n"
         "4 " E33_E " : 4 <keyword id=\"Shield\">Boucliers</>, alliés 2 + <keyword id=\"Buff_Shell\">Carapace</>\n"
         "4 " E33_W " : extrêmes, étourdit, relève tous",
         "All <img id=\"Stain_Generic\"/>" E33_BACK_EN ": high damage, 4 can <keyword id=\"Break\">Break</>\n"
         "4 " E33_F ": very high damage, 100 " E33_BURN "Burn</>\n"
         "4 " E33_I ": Stuns all enemies, second turn\n"
         "4 " E33_L ": full AP|?n  for all|, 6-12 hits, Crits +2|?s , " E33_LIGHTNING "Shock</>|\n"
         "4 " E33_E ": 4 <keyword id=\"Shield\">Shields</>, allies 2 and <keyword id=\"Buff_Shell\">Shell</>\n"
         "4 " E33_W ": extreme damage, Stuns, full revive"},
    // From here on the mod changes nothing in the skill itself: only what its element does with frost and shock is new, and a Break with plates.
    Text{"DA_Skill_Lune_CripplingTsunami",
         "Inflige des dégâts moyens de " E33_ICE "Glace</> à tous les ennemis et les <keyword id=\"Buff_Slow\">ralentit</> pendant 3 tours. 1 coup." E33_FROST_FR "\n"
         E33_USE_FR("Generic") E33_E E33_L E33_F E33_BACK_FR " : bien plus de dégâts.",
         "Deals medium " E33_ICE "Ice</> damage to all enemies and applies <keyword id=\"Buff_Slow\">Slow</> for 3 turns. 1 hit." E33_FROST_EN "\n"
         E33_USE_EN("Generic") E33_E E33_L E33_F E33_BACK_EN " for greatly increased damage."},
    Text{"DA_Skill_Lune_Typhoon",
         "Au début du tour, inflige des dégâts élevés de " E33_ICE "Glace</> à tous les ennemis et <keyword id=\"Heal\">soigne</> les alliés." E33_FROST_FR "\n"
         E33_USE_FR("Earth") E33_E E33_E E33_BACK_FR " : dure 5 tours au lieu de 3.",
         "On turn start, deals high " E33_ICE "Ice</> damage to all enemies and <keyword id=\"Heal\">Heals</> allies." E33_FROST_EN "\n"
         E33_USE_EN("Earth") E33_E E33_E E33_BACK_EN ": lasts 5 turns instead of 3."},
    Text{"DA_Skill_Lune_LightningDance",
         "Inflige des dégâts très élevés de " E33_LIGHTNING "Foudre</> à une cible. 6 coups.\n" E33_CRIT_SHOCK_FR "\n"
         E33_USE_FR("Generic") E33_E E33_I E33_F E33_BACK_FR " : bien plus de dégâts.",
         "Deals very high single target " E33_LIGHTNING "Lightning</> damage. 6 hits.\n" E33_CRIT_SHOCK_EN "\n"
         E33_USE_EN("Generic") E33_E E33_I E33_F E33_BACK_EN " for greatly increased damage."},
    Text{"DA_Skill_Lune_StormCaller",
         "Pendant 3 tours, la " E33_LIGHTNING "Foudre</> frappe les ennemis : dégâts moyens à la fin de leur tour, faibles quand ils sont blessés.|?s \n" E33_CRITS_FR " : " E33_LIGHTNING "Choc</>.|\n"
         E33_USE_FR("Fire") E33_F E33_F E33_BACK_FR " : deux éclairs en fin de tour.",
         "For 3 turns, " E33_LIGHTNING "Lightning</> strikes enemies: medium damage as their turn ends, low when they take damage.|?s \n" E33_CRITS_EN " apply " E33_LIGHTNING "Shock</>.|\n"
         E33_USE_EN("Fire") E33_F E33_F E33_BACK_EN " for double strikes on turn end."},
    Text{"DA_Skill_Lune_CrustalCrush",
         "Inflige des dégâts élevés de " E33_EARTH "Terre</> et de <keyword id=\"BreakDamage\">brisure</> à une cible. 5 coups.\n"
         E33_USE_FR("Lightning") E33_L E33_L E33_BACK_FR " : plus de dégâts." E33_BRITTLE_FR,
         "Deals high single target " E33_EARTH "Earth</> and <keyword id=\"BreakDamage\">Break damage</>. 5 hits.\n"
         E33_USE_EN("Lightning") E33_L E33_L E33_BACK_EN " for increased damage." E33_BRITTLE_EN},
    Text{"DA_Skill_Lune_Tremor",
         "Inflige des dégâts élevés de " E33_EARTH "Terre</> à tous les ennemis et retire leurs <keyword id=\"Shield\">Boucliers</>. 1 coup." E33_BRITTLE_FR,
         "Deals high " E33_EARTH "Earth</> damage to all enemies and removes their <keyword id=\"Shield\">Shields</>. 1 hit." E33_BRITTLE_EN},
    Text{"DA_Skill_Lune_Terraquake",
         "Chaque tour, faibles dégâts de " E33_EARTH "Terre</> et de brisure à tous les ennemis, qui subissent +50 % de <keyword id=\"BreakDamage\">brisure</>. Dure 3 tours.\n"
         E33_USE_FR("Lightning") E33_L E33_L E33_BACK_FR " : dure 5 tours." E33_BRITTLE_FR,
         "Every turn, low " E33_EARTH "Earth</> and Break damage to all enemies, who take 50% more <keyword id=\"BreakDamage\">Break damage</>. Lasts 3 turns.\n"
         E33_USE_EN("Lightning") E33_L E33_L E33_BACK_EN ": lasts 5 turns." E33_BRITTLE_EN},
    Text{"DA_Skill_Lune_FireRage",
         "Chaque tour, dégâts de " E33_FIRE "Feu</> croissants à tous les ennemis, jusqu'à ce que Lune soit touchée : elle est alors étourdie.\n"
         E33_USE_FR("Ice") E33_I E33_I E33_BACK_FR " : plus de dégâts." E33_THAW_FR,
         "Every turn, increasingly high " E33_FIRE "Fire</> damage to all enemies until Lune takes damage, which Stuns her.\n"
         E33_USE_EN("Ice") E33_I E33_I E33_BACK_EN " for increased damage." E33_THAW_EN},
    Text{"DA_Skill_Lune_Hell",
         "Inflige des dégâts très élevés de " E33_FIRE "Feu</> et 5 " E33_BURN "Brûlures</> par coup à tous les ennemis. 2 coups. Blesse Lune en cas d'échec.\n"
         E33_USE_FR("Generic") E33_I E33_E E33_L E33_BACK_FR " : bien plus de dégâts." E33_THAW_FR,
         "Deals very high " E33_FIRE "Fire</> damage and 5 " E33_BURN "Burn</> per hit to all enemies. 2 hits. Deals self-damage if failed.\n"
         E33_USE_EN("Generic") E33_I E33_E E33_L E33_BACK_EN " for greatly increased damage." E33_THAW_EN},
    Text{"DA_Skill_Lune_ElementalTrick",
         "Inflige de faibles dégâts de " E33_ICE "Glace</>, " E33_FIRE "Feu</>, " E33_LIGHTNING "Foudre</> et " E33_EARTH "Terre</> à une cible. 4 coups.\n" E33_CRITS_FR " : donnent la Tache correspondante." E33_MIX_FR,
         "Deals low single target " E33_ICE "Ice</>, " E33_FIRE "Fire</>, " E33_LIGHTNING "Lightning</> and " E33_EARTH "Earth</> damage. 4 hits.\n" E33_CRITS_EN " generate that Stain." E33_MIX_EN},
    Text{"DA_Skill_Lune_ElementalGenesis",
         "Inflige des dégâts extrêmes à tous les ennemis. 8 coups, chacun d'un élément au hasard.\nExige " E33_L E33_E E33_F E33_I E33_MIX_FR,
         "Deals extreme damage to all enemies. 8 hits, each in a random element.\nCan only be cast with " E33_L E33_E E33_F E33_I E33_MIX_EN},
    Text{"DA_Skill_Lune_SkyBreak",
         "Inflige des dégâts extrêmes à tous les ennemis, de l'élément dont Lune a le plus de Taches. 1 coup.\n" E33_BREAK_FR E33_MIX_FR,
         "Deals extreme damage to all enemies, in the element Lune has the most Stains of. 1 hit.\n" E33_BREAK_EN E33_MIX_EN},
    // Gustave, Maelle and Sciel.
    Text{"DA_Skill_Gustave_UnleashCharge", "",
         "Deals high single target " E33_LIGHTNING "Lightning</> damage, more with more " E33_CHARGES ". 1 hit.\nCan <keyword id=\"Break\">Break</>, resets " E33_CHARGES "\nOn <keyword id=\"Break\">Break</>: Lune " E33_W ", Maelle " E33_VIRTUOSE ", Sciel a matching card.|?c \nFull " E33_CHARGES ": -{4} plate||?d , Shock lasts {2} turns||?e \nFull " E33_CHARGES ": Shock lasts {2} turns|"},
    Text{"DA_Skill_Gustave_PerfectBreak", "",
         "Deals high " E33_LIGHTNING "Lightning</> damage to all enemies. 1 hit.\n" E33_BREAK_EN "\nOn <keyword id=\"Break\">Break</>: full " E33_CHARGES ", Lune " E33_W ", Maelle " E33_VIRTUOSE ", Sciel a matching card."},
    Text{"DA_Skill_Maelle_NEW18_Spark", "",
         "Deals low single target " E33_FIRE "Fire</> damage and 3 " E33_BURN "Burn</>, 5 in <keyword id=\"Stance_Offensive\">Offensive Stance</>. 1 hit.\nIf already " E33_BURNING ", another enemy gets 3 " E33_BURN "Burn</>." E33_THAW_EN},
    Text{"DA_Skill_Maelle_NEW4_FireRise", "",
         "Deals low single target " E33_PHYSICAL " damage. 1 hit.\nIf target is " E33_BURNING ": " E33_VIRTUOSE ".\nRegains 0-2 " E33_AP_EN ", always 2 if an ally applied the " E33_BURN "Burn</>." E33_BRITTLE_EN},
    Text{"DA_Skill_Maelle_NEW14_Percee", "",
         "Deals medium single target " E33_PHYSICAL " damage, more " E33_ALLYS_MARK ". 1 hit.\n" E33_VIRTUOSE ": costs 2 " E33_AP_EN ". With 10 Parries: 4x damage " E33_ALLYS_MARK "|?i , ignores plates|." E33_BRITTLE_EN},
    Text{"DA_Skill_Maelle_FleuretFury", "",
         "Deals high single target " E33_PHYSICAL " damage. 3 hits. Keeps " E33_VIRTUOSE ".\n" E33_BREAK_EN "\n" E33_VIRTUOSE ", 5 Parries: gains 2 <keyword id=\"Shield\">Shields</>." E33_BRITTLE_EN},
    Text{"DA_Skill_Maelle_NEW13_Payback", "",
         "Deals very high single target " E33_PHYSICAL " damage. 1 hit. Costs less " E33_AP_EN " per attack parried since last turn.\n" E33_BREAK_EN "\n" E33_VIRTUOSE ", 20 Parries: sure, 4x damage." E33_BRITTLE_EN},
    Text{"DA_Skill_Maelle_BreakingRules", "",
         "Deals low single target " E33_PHYSICAL " damage. 2 hits. Destroys <keyword id=\"Shield\">Shields</>: 1 " E33_AP_EN " each.\nIf target is " E33_DEFENCELESS ", play a second turn." E33_BRITTLE_EN},
    Text{"DA_Skill_Maelle_NEW19_InvigoratingFire", "",
         "Deals medium single target " E33_PHYSICAL " damage. 2 hits.\nConsumes up to 10 " E33_BURN "Burn</> for increased damage." E33_BRITTLE_EN},
    Text{"DA_Skill_Maelle_VirtuoseStrike", "",
         "Deals high single target " E33_PHYSICAL " damage. 5 hits." E33_BRITTLE_EN},
    Text{"DA_Skill_Maelle_Degagement", "",
         "Deals low single target " E33_FIRE "Fire</> damage. 1 hit.\nTarget becomes weak to " E33_FIRE "Fire</> damage for 2 turns." E33_THAW_EN},
    Text{"DA_Skill_Maelle_NEW9_RainOfFire", "",
         "Deals medium single target " E33_FIRE "Fire</> damage. 2 hits.\nApplies 3 " E33_BURN "Burn</> per hit, 5 in <keyword id=\"Stance_Defensive\">Defensive Stance</>." E33_THAW_EN},
    Text{"DA_Skill_Maelle_Pyrolyse", "",
         "Deals extreme single target " E33_FIRE "Fire</> damage. 3 hits.\nApplies 5 " E33_BURN "Burn</> per hit, 7 in <keyword id=\"Stance_Offensive\">Offensive Stance</>." E33_THAW_EN},
    Text{"DA_Skill_Maelle_Revenge", "",
         "Deals high single target " E33_FIRE "Fire</> damage. 1 hit.\nMore damage for each hit received since the previous turn.\n" E33_BREAK_EN E33_THAW_EN},
    Text{"DA_Skill_Maelle_GustaveSMemoire", "",
         "Deals high single target " E33_LIGHTNING "Lightning</> damage. 8 hits.\nIncreased damage " E33_ALLYS_MARK ". Doesn't remove Mark.|?s \n" E33_CRITS_EN " apply " E33_LIGHTNING "Shock</>.|"},
    Text{"DA_Skill_Sciel_new2_Foretelling2", "",
         "Deals medium single target " E33_PHYSICAL " damage. 1 hit.{bleed}\nApplies 2 " E33_FT ", or 5 if it has none.\nSun: allies' hits on it add 2 and heal." E33_BRITTLE_EN},
    Text{"DA_Skill_Sciel_new14_ShadowTargeting", "",
         "Deals medium single target " E33_DARK " damage, applies <keyword id=\"StatusEffect_Mark\">Mark</> and 3 " E33_FT ". 2 hits.{bleed}" E33_SUN "\nOnly an ally can use the Mark, and adds 5."},
    Text{"DA_Skill_Sciel_SearingBond", "",
         "Deals medium single target " E33_DARK " damage. 1 hit.{bleed}\nApplies 5 " E33_FT ", also to every other " E33_BURNING " enemy, with damage." E33_SUN "\n" E33_FIRE "Fire</> hits add 2 to each."},
    Text{"DA_Skill_Sciel_SpectralSweep", "",
         "Medium single target damage, weapon's element. 2-6 hits.{bleed}\nApplies 1 " E33_FT " per hit, 2 if Critical." E33_SUN "\nAllies' Critical Hits add 3."},
    Text{"DA_Skill_Sciel_new3_GrimPrediction", "",
         "Deals low single target " E33_DARK " damage. 1 hit.{bleed}\nConsumes all " E33_FT " for more damage. Half of it stays for the allies." E33_MOON},
    Text{"DA_Skill_Sciel_BadOmen", "",
         "Deals low " E33_DARK " damage to all enemies. 2 hits.{bleed}\nApplies 2 " E33_FT " per hit." E33_SUN},
    Text{"DA_Skill_Sciel_CardWeaver", "",
         "Deals low single target " E33_PHYSICAL " damage. 1 hit.{bleed}\nSpreads target's " E33_FT " to all enemies. Plays a second turn." E33_SUN E33_BRITTLE_EN},
    Text{"DA_Skill_Sciel_FinalPath", "",
         "Deals extreme single target " E33_DARK " damage and applies 10 " E33_FT ". 1 hit.{bleed}\n" E33_BREAK_EN E33_SUN},
    Text{"DA_Skill_Sciel_ShadowBringer", "",
         "Deals high " E33_DARK " damage to random enemies. 10 hits.{bleed}\nApplies 1 " E33_FT " per hit." E33_SUN},
    Text{"DA_Skill_Sciel_Doom", "",
         "Deals very high single target " E33_DARK " damage. 3 hits.{bleed}\n<keyword id=\"Buff_Powerless\">Powerless</>, " E33_DEFENCELESS " and <keyword id=\"Buff_Slow\">Slow</> for 3 turns.\n" E33_BREAK_EN},
    Text{"DA_Skill_Sciel_EndSlice", "",
         "Deals extreme single target " E33_PHYSICAL " damage. 1 hit.{bleed}\nMore damage for each " E33_FT " consumed since the beginning of the battle." E33_BRITTLE_EN},
    Text{"DA_Skill_Sciel_new18_Postponed", "",
         "Medium single target damage, weapon's element. 2 hits.{bleed}\nConsumes " E33_FT " to increase damage and delay target's turn." E33_MOON},
    Text{"DA_Skill_Sciel_new4_ShadowDrop", "",
         "Deals high single target " E33_DARK " damage. 1 hit.{bleed}\nConsumes all " E33_FT " for more damage.\n" E33_BREAK_EN E33_MOON},
    Text{"DA_Skill_Sciel_new7_DarkAbsorption", "",
         "Deals medium single target " E33_DARK " damage. 1 hit.{bleed}\n" E33_HEAL "Heals</> all allies by 30% Health, +5% per " E33_FT " consumed." E33_MOON},
    Text{"DA_Skill_Sciel_DarkWave", "",
         "Deals high " E33_DARK " damage to all enemies. 3 hits.{bleed}\nConsumes all " E33_FT " for increased damage." E33_MOON},
    Text{"DA_Skill_Sciel_FiringShadow", "",
         "Deals low " E33_DARK " damage to all enemies. 3 hits.{bleed}\nConsumes 1 " E33_FT " per hit for increased damage." E33_MOON},
    Text{"DA_Skill_Sciel_OurSacrifice", "",
         "Deals extreme " E33_DARK " damage to all enemies. 1 hit.{bleed}\nAbsorbs allies' Health and enemies' " E33_FT " for more damage." E33_MOON},
    Text{"DA_Skill_Sciel_PlentifulHarvest", "",
         "Medium single target " E33_PHYSICAL " damage. 2 hits.{bleed}\nEach " E33_FT " consumed: 1 " E33_AP_EN " to a hero." E33_MOON E33_BRITTLE_EN},
    Text{"DA_Skill_Sciel_SealedFate", "",
         "High single target damage, weapon's element. 5-7 hits.{bleed}\nEach hit consumes 1 " E33_FT " for 200% more damage, Critical Hits keep it." E33_MOON},
    Text{"DA_Skill_Sciel_TwilightDance", "",
         "Deals extreme single target " E33_DARK " damage. 4 hits.{bleed}\n<keyword id=\"Foretell_Twilight\">Twilight</> lasts 1 turn longer.\nConsumes all " E33_FT " for more damage." E33_MOON},
    Text{"DA_Skill_Sciel_Harvest", "",
         "Medium damage, weapon's element. 1 hit. " E33_HEAL "Heals</> self by 40%, +5% per " E33_FT " consumed.{bleed}" E33_MOON},
    Text{"DA_Skill_Sciel_SpeedUp", "",
         "Applies <keyword id=\"Buff_Rush\">Rush</> to all allies, increasing their speed for 3 turns." E33_SUN},
    Text{"DA_Skill_Sciel_Intervention", "",
         "Targeted ally plays immediately and gains 4 " E33_AP_EN "" E33_MOON "\nTheir first such hit: +40%."},
    Text{"DA_Skill_Sciel_FortunesFury", "",
         "Targeted ally deals double damage for 1 turn.\nDuring <keyword id=\"Foretell_Twilight\">Twilight</>, another ally gets it too." E33_SUN},
};

#undef E33_PHYSICAL
#undef E33_DARK
#undef E33_ALLYS_MARK
#undef E33_VIRTUOSE
#undef E33_DEFENCELESS
#undef E33_CHARGES
#undef E33_FT
#undef E33_HEAL
#undef E33_SUN
#undef E33_MOON
#undef E33_FIRE
#undef E33_ICE
#undef E33_LIGHTNING
#undef E33_EARTH
#undef E33_BURN
#undef E33_BURNING
#undef E33_AP_EN
#undef E33_AP_FR
#undef E33_CRITS_EN
#undef E33_CRITS_FR
#undef E33_BREAK_EN
#undef E33_BREAK_FR
#undef E33_F
#undef E33_I
#undef E33_L
#undef E33_E
#undef E33_W
#undef E33_USE_EN
#undef E33_USE_FR
#undef E33_BACK_EN
#undef E33_BACK_FR
#undef E33_THAW_EN
#undef E33_THAW_FR
#undef E33_BRITTLE_EN
#undef E33_BRITTLE_FR
#undef E33_FROST_EN
#undef E33_FROST_FR
#undef E33_CRIT_SHOCK_EN
#undef E33_CRIT_SHOCK_FR
#undef E33_LONG_EN
#undef E33_LONG_FR
#undef E33_MIX_EN
#undef E33_MIX_FR

struct Show { bool frost = true, shock = true; int fire = 50, brittle = 25, long_turns = 3, plates = 1, overcharge = 1; bool pierces = true; std::string bleed = {}; };

// The text with the parts that count. Empty: not one of these skills, or not in this language.
inline std::string of(std::string_view asset, bool french, const Show& show)
{
    for (const Text& t : kTexts) {
        if (t.asset != asset) continue;
        std::string out;
        for (std::string_view rest = french ? t.fr : t.en; !rest.empty();) {
            const size_t end = rest.find('|');
            std::string_view part = rest.substr(0, end);
            rest = end == std::string_view::npos ? std::string_view{} : rest.substr(end + 1);
            if (part.size() > 3 && part[0] == '?') {
                const char c = part[1];
                if (!(c == 'f' ? show.frost : c == 's' ? show.shock : c == 'n' ? !show.shock : c == 'p' ? show.plates > 0 : c == 'c' ? show.overcharge > 0 : c == 'd' ? show.shock && show.overcharge > 0 : c == 'e' ? show.shock && show.overcharge <= 0 : c == 'i' && show.pierces)) continue;
                part.remove_prefix(3);
            }
            out += part;
        }
        const int numbers[] = {show.fire, show.brittle, show.long_turns, show.plates, show.overcharge};
        for (int i = 0; i < 5; ++i) {
            const std::string hole = "{" + std::to_string(i) + "}";
            for (size_t at; (at = out.find(hole)) != std::string::npos;) out.replace(at, hole.size(), std::to_string(numbers[i]));
        }
        for (size_t at; (at = out.find("{bleed}")) != std::string::npos;) out.replace(at, 7, show.bleed.empty() ? "" : " " + show.bleed);
        return out;
    }
    return {};
}

} // namespace e33::hero_texts
