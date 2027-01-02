# Décisions d'architecture

Chaque entrée : la décision, sa date, ses raisons, et ce qui la remettrait en cause.
Les décisions imposées par le brief (`BRIEF.md`) ne sont pas répétées ici, sauf quand il fallait les préciser.

---

## D1 — Pas de fork du mod Kouzukii : on part de zéro et on s'en sert de référence (2026-10-18)

**Décision** : on ne forke pas `Kouzukii/expedition33-coop`. On réutilise sa *connaissance* (carte des hooks, chemins d'objets, cas spéciaux d'attribution des personnages), créditée dans la doc, sans reprendre de code ni d'assets.

**Raisons** (étude complète : `research/kouzukii-study.md`) :
1. **Modèle incompatible.** Son cœur est une seule instance du jeu dont on change, à chaque tour, la manette qui alimente l'unique PlayerController (`SetPlayerPlatformUserId` sur PC0). En ligne, les manettes distantes n'existent pas chez l'hôte : les hooks de tour, la bascule « Start » et l'add-on de boutons seraient tous à jeter.
2. **Chaîne d'outils fragile et exclusive.** Le mod remplace 7 Blueprints entiers du jeu par des copies patchées (`ue-hook-blueprints`). Ces copies doivent être reconstruites à chaque patch (déjà 2 crashs de mise à jour : issues #2 et #5), entrent en conflit avec tout autre mod qui touche ces assets, et embarquent du contenu du jeu (non redistribuable).
3. **Double système de hooks.** On aurait de toute façon besoin d'UE4SS pour le réseau. Or UE4SS C++ hooke ces mêmes fonctions Blueprint à l'exécution (`UObjectGlobals::RegisterHook`), sans remplacer d'asset, et atteint aussi le natif. Vérifié en jeu le 2026-10-18 : les hooks sur `OnTurnStart`, `TryStartParry`, `TryParryHitFromCharacter`, `ReceiveDamage`… s'enregistrent et se déclenchent.
4. **Ce qui compte pour nous n'y est pas** : résultats de QTE offensifs, autorité sur l'aléatoire et les dégâts, capture des décisions de l'IA, réplication. Tout est à écrire dans les deux cas.

**Réutilisé** : chemins `/Game/jRPGTemplate/...` des classes de combat, idée « filtrer `TryStart*` par propriétaire » pour les défenses, `MapBattleSpotToUser` et ses cas spéciaux (combats solo/marchand via `OverrideParty`, prologue « Sophie »), points d'injection UI (réglages, indicateurs de joueur). Crédit : Kouzukii (MIT).

**Remise en cause si** : jamais pour l'architecture ; on pourra lire ses graphes à nouveau pour un point d'UI précis.

---

## D2 — Build C++ : RE-UE4SS en sous-module épinglé, compilé en CI GitHub Actions (2026-10-18)

**Décision** : `native/third_party/RE-UE4SS` épinglé sur `83330635` (experimental 1181), le même commit que le `UE4SS.dll` installé. La CI (`windows-latest`, MSVC VS 18, Ninja, `Game__Shipping__Win64`) compile `UE4SS`, `proxy` (dwmapi.dll) et `E33Coop`, et publie l'ensemble comme artefact. On livre **notre** `UE4SS.dll` avec le mod.

**Raisons** : aucune toolchain locale (règle de Killian) ; l'ABI C++ d'UE4SS n'est pas stable entre builds expérimentaux, donc mod et DLL doivent venir du même commit ; ≥ 1176 nécessaire pour UE 5.4 (issue UE4SS #1433). Le sous-module privé UEPseudo exige un compte GitHub lié à Epic : fait par Killian le 2026-10-18, secret `UEPSEUDO_PAT` dans le repo privé.

**Alternative écartée** : en-têtes réécrits + lib d'import générée depuis les exports d'`UE4SS.dll` (approche RSDragonWildsMod). Gardée en plan B si l'accès UEPseudo est perdu.

**Point de vigilance** : issue UE4SS #1463 (Windows 11 26200 + hook `ProcessLocalScriptFunction`) — pas reproduite ici, les hooks BP fonctionnent sur cette machine (26200).

---

## D3 — Lua réservé à l'exploration et aux scénarios ; logique dans le C++ (2026-10-18)

**Décision** : le mod Lua `E33Explore` (télécommande `cmd.lua` → game thread, dumps, hooks de log) est un outil de dev. Les recettes trouvées en Lua (déclencher un combat, attaquer, charger une save) sont portées en C++ dans `native/`.

**Raisons** : les hooks Lua sur fonctions BP sont post-seulement, sans écriture des out-params ; plusieurs mods E33 rapportent des plantages avec beaucoup de Lua sur le game thread ; le C++ partage le code du protocole avec les outils.

---

## D4 — Saves de test hors du dossier Steam Cloud, chargées par nom de slot relatif (2026-10-18)

**Constat** : les noms de slot de `UGameplayStatics` sont relatifs à `%LOCALAPPDATA%\Sandfall\Saved\SaveGames\` ; le jeu y ajoute lui-même le dossier SteamID (`76561198355797267/EXPEDITION_0`). Le dossier SteamID est synchronisé par Steam Auto-Cloud.

**Décision** :
- Les saves de test vivent dans `SaveGames\e33coop-test\` (hors du dossier SteamID, donc hors Cloud), et sont chargées par `LoadGameFromSlot("e33coop-test/<nom>", 0)` puis `BP_SaveManager_C:LoadGameFromSaveFile(SaveGame, SlotName)`. Vérifié en jeu.
- Avant tout chargement de test : `SaveManager.EnableAutoSave = false`.
- Les fichiers de Killian dans le dossier SteamID sont en **lecture seule** pendant le développement (garde-fou en plus des backups). Exception : `steam_autocloud.vdf`, que Steam doit pouvoir écrire.
- `reset-env` ne touche jamais au dossier SteamID.

---

## D5 — Rejoindre une partie : instantané mémoire du jeu, pas la save disque (2026-10-18, à valider en phase 4)

**Constat** (dump) : `BP_SaveManager_C:CreateSaveGameDataFromGameState(out BP_SaveGameData_C*)` construit en mémoire les données de save depuis l'état courant, et `LoadGameFromSaveData(BP_SaveGameData_C*)` charge une partie depuis ces données. `UGameplayStatics::SaveGameToMemory` / `LoadGameFromMemory` (exposés par UE4SS) sérialisent un `USaveGame` en octets.

**Décision (plan A)** : au point sûr, l'hôte appelle `CreateSaveGameDataFromGameState`, l'emballe dans un objet de save (`BP_SaveGameObject_V8_C`), le sérialise via `SaveGameToMemory` et l'envoie ; le client désérialise et appelle `LoadGameFromSaveData` (ou `LoadGameFromSaveFile`), autosave désactivée → aucune écriture dans ses slots solo. L'emplacement « dédié au coop » est donc d'abord en mémoire ; on l'écrit aussi dans `SaveGames\e33coop\` pour la reconnexion.

**Plan B** (si l'instantané hors point de sauvegarde pose problème — p. ex. QuickSave (Nexus 421) signale qu'une save *en combat* corrompt) : on ne prend l'instantané qu'en exploration (c'est déjà la règle du point sûr) ; à défaut, dernière save de l'hôte + delta (position/zone via `MapToLoad` + `SpawnPointTagToLoadAt` et téléportation, `InteractedObjects`, inventaire, drapeaux de quête).

---

## D6 — Lancement du jeu par Steam (`steam.exe -applaunch 1903340 …`) (2026-10-18)

**Décision** : le lanceur de tests démarre le jeu via `steam.exe -applaunch 1903340 <args>` (arguments transmis à `Expedition33_Steam.exe` puis au jeu), jamais en lançant directement l'exe Shipping (pas de contournement de la protection Steam).

**Observations** : premier lancement bloqué par une fenêtre Steam (« ShowInterstitials ») validée par Killian ; ensuite le lancement est automatique. `-windowed -ResX=1280 -ResY=720` ne semble pas appliqué (rendu en 1920x1080) — à creuser (`GameUserSettings.ini` dédié aux tests). `-nullrhi` : pas encore testé.

---

## D7 — Captures d'écran par `PrintWindow` sur la fenêtre `UnrealWindow` (2026-10-18)

**Décision** : `tools/dev/screenshot.ps1` capture uniquement la fenêtre de rendu du jeu (même masquée), jamais l'écran entier — Killian peut utiliser son PC pendant les tests sans que son bureau soit capturé.

---

## D8 — Modèle de synchro du combat (phase 2, 2026-10-18)

**Principe** : chaque instance fait tourner sa propre simulation du combat (animations, caméra, UI) ; l'hôte est la seule source de vérité pour ce qui est calculé (dégâts, crits, PV, choix de l'IA, ordre des tours). Les clients rejouent puis **écrasent** leur état avec les résultats de l'hôte (`ActionResult.hits[].hp_after`, plus tard buffs/PA) — les « setters de réparation » déjà validés par E33 Versus (`CurrentHP`, `SetAP`, `SetCurrentShieldPoints`…).

**Tour d'un héros d'un client** : le client choisit l'action et résout ses QTE offensifs localement → `ActionCommand` (action, compétence, cibles, `combo_hits`/`combo_perfect`) → l'hôte exécute la même action avec `DEBUG_ComboAutoSuccessCount = combo_hits` (même chemin que le test runner) → `ActionResult` diffusé.

**Coup ennemi sur un héros d'un client** (le cœur du projet) :
1. Le client joue l'attaque sur son instance et résout la défense **localement**, au bon timing, au moment de son propre `TryParryHitFromCharacter` → `DefenseResult{hit k, résultat}` immédiatement.
2. L'hôte, à son propre `TryParryHitFromCharacter` pour le coup k d'un héros distant : si le résultat est déjà arrivé, il l'applique ; sinon il **attend** (pompe le réseau dans le hook, max `timeout_ms`, défaut 3 s → échec). Résultat « parade » ⇒ l'hôte appelle `TryStartParry` sur le défenseur dans le pré-hook, ce qui donne naturellement `Successful=true` (validé en phase 1, sans forcer le verdict) ; « échec » ⇒ rien.
3. Les coups sont identifiés par (combat, tour, n° de coup sur les héros de ce joueur), compté de la même façon des deux côtés.
4. Attaque de groupe : un `DefenseResult` par joueur concerné ; un joueur qui contrôle plusieurs héros envoie un seul résultat pour tous ses héros touchés par ce coup (règle du brief).

**Pourquoi attendre dans le hook** : le verdict de `TryParryHitFromCharacter` est synchrone. L'attente vaut ~RTT/2 par coup (le client voit l'attaque en même temps que l'hôte) ; à mesurer en phase 2. Si c'est perceptible, plan B : ralentir le temps de l'hôte (dilatation) pendant les fenêtres de coup d'un héros distant.

**Détection de désync** : à chaque début de tour, `StateHash` = FNV-1a 64 de (PV arrondis, PA, bouclier, mort) des héros puis des ennemis, dans l'ordre des emplacements, + acteur courant. En cas d'écart : log détaillé des deux états puis resynchronisation complète depuis l'hôte (phase 3).

**Hors phase 2** : forcer l'IA ennemie du client sur le choix de l'hôte (`PerformActionByAI`), compétences, objets, buffs — phase 3.

---

## D9 — Décisions de l'IA ennemie : l'hôte tire, les clients rejouent les tirages (2026-10-19, à implémenter en phase 3)

**Constat** : pas de `FRandomStream` ; l'IA d'un ennemi choisit sa compétence par `KismetMathLibrary::RandomIntegerInRange` appelé depuis son propre Blueprint, et sa cible via `FL_TargetingHelpers_C:GetRandomAliveHero` (`Array_Random`). Les tirages cosmétiques (VFX, caméra, répliques) utilisent le même générateur global, en nombre variable selon la machine → impossible de simplement « seeder » le RNG.

**Décision** : intercepter les fonctions de tirage natives (`RandomIntegerInRange`, `RandomInteger`, `RandomFloat(InRange)`, `RandomBool*`) **et** les helpers de ciblage BP (`GetRandomAliveHero`, `AcquireTargetRandomHero`, `GetRandomEnemy`) en post-hook, et filtrer par **appelant** (objet du cadre de script : un combattant, un skill script, un `BP_BattleDamages`) :
- hôte : enregistre chaque tirage de gameplay (appelant, fonction, n°, valeur) et l'envoie avec le tour ;
- client : remplace la valeur retournée par celle de l'hôte, au même rang pour le même appelant (attente bornée si elle n'est pas encore arrivée) ;
- tests : un scénario peut imposer une séquence de tirages → runs reproductibles à l'identique.

**Pourquoi pas forcer directement la compétence** : il faudrait connaître les événements `Skill_*` de chaque ennemi (des centaines de BP). Rejouer les tirages est générique : même état + mêmes tirages ⇒ même décision.

**Critère de fin de phase 1 en attendant** : même *verdict* sur 3 runs (toutes les vérifications vertes, ordres de défense tous obéis), pas mêmes compteurs.

---

## D10 — Tirages de gameplay : graine de l'hôte + flux par appelant, sans attente réseau (2026-10-19, amende D9)

**Constats (traces `rng_trace`, run hôte du 2026-10-19 10:30)** :
- Un combat de 6 tours fait environ 450 appels aux fonctions de tirage. L'immense majorité est cosmétique : AnimBP (visage, `ABP_Battle_Global`), sons (`BP_Audio_Spline_Random*`), répliques (`BP_BattleLineGatherer_C`), caméra (`AC_jRPG_DynamicCameraManager_C`), FX. Leur nombre varie d'une machine à l'autre.
- Les tirages de gameplay viennent de quelques appelants : l'IA ennemie (`PerformActionByAI` → `RandomIntegerInRange` dans l'ubergraph de l'ennemi, 1 par tour ennemi), les critiques (`BP_BattleDamages_C:RollCriticalHit`, à chaque coup), les effets de Luminas (`BP_LU_*:ProcessDealtRawDamages`) et l'activation de buffs (`AC_jRPG_CharacterBattleStats_C:ActivateBuff`).
- Avec D9 tel quel, le client attendrait les valeurs de l'hôte **en bloquant le thread de jeu**. Or, quand c'est le client qui attaque, il joue l'action *avant* l'hôte, donc chaque jet de critique coûterait environ RTT/2 de gel. C'est inacceptable : la raison d'être du projet est le zéro latence.

**Décision** :
- L'hôte choisit une **graine** par combat (dans `BattleStart`, protocole v3 ; `-e33seed=N` pour des runs reproductibles).
- Un tirage est « de gameplay » selon son premier appelant BP (liste ci-dessus). Les autres ne sont pas touchés.
- Chaque tirage de gameplay appartient à un **flux** = `Classe:Fonction BP:Fonction de tirage` (+ n° d'ennemi). Sa valeur vaut `f(graine, tour, flux, rang dans le tour)` et elle est convertie selon la fonction (`Min`/`Max`/`Weight` lus dans le cadre). Elle **remplace** le résultat natif, sur l'hôte comme sur les clients.
- Le nombre variable de tirages cosmétiques ne décale donc rien, et personne n'attend le réseau.
- **Vérification** : l'hôte publie chaque tirage (`Draws` : flux, rang, valeur). À chaque début de tour, le client compare les tirages du tour précédent ; tout écart (`coop_draw_mismatch`) fait échouer le test et nomme le flux fautif.
- L'hôte reste l'autorité : c'est lui qui choisit la graine, et ses PV écrasent toujours ceux des clients (`ActionResult`). Un écart de PV n'est plus silencieux : `hp_overrides` doit valoir 0 côté client.

**Limites connues** :
- `Array_Random` (ciblage `GetRandomAliveHero`, variantes d'anim) n'est pas remplacé, et **ne doit pas être hooké** : le hook UE4SS casse le ciblage des ennemis (GAME-INTERNALS §15). Le ciblage sera synchronisé en phase 3 au niveau de `GetRandomAliveHero` (avec un seul héros, sans effet).
- La liste des appelants de gameplay sera complétée au fil des compétences (phase 3).

**Remise en cause si** : un tirage de gameplay dépend d'un appelant que l'on ne sait pas classer de façon stable, ou si les ordres d'appel dans un même flux diffèrent entre machines (détecté immédiatement par `coop_draw_mismatch`).

---

## D11 — Combat à plusieurs joueurs : rejeu symétrique, résultats relayés par l'hôte, état complet à chaque tour (2026-10-19, phase 3, précise D8)

**Constat** : avec plusieurs héros, chaque instance doit jouer aussi les héros des **autres** joueurs (animations, caméra, ordre des tours), pas seulement l'IA ennemie. Recalculer leurs dégâts ne pose pas de problème (D10 rend les tirages identiques), mais leurs **décisions** (action, cibles) et leurs **timings** (QTE offensifs, défenses) n'existent que chez leur propriétaire.

**Décision** :
- **Identité** : un combattant = (camp, `BattleSpotIndex`), sur toutes les instances (plus d'index dans `Enemies`, qui bouge quand un ennemi meurt). Les flux de tirage d'un ennemi sont suffixés par son emplacement.
- **Actions** : le propriétaire publie `ActionCommand` (type, compétence/objet, cibles) au `RequestActionExecution` de son héros ; l'hôte la relaie aux autres. Chaque autre instance l'exécute au tour de ce héros (mêmes `SelectAction` / `SelectSecondaryAction` / `RequestActionExecution`), sans réussite automatique des QTE.
- **QTE offensifs** : chez le propriétaire, le résultat de chaque fenêtre (`IsSkillComboSuccessful` / `IsSkillComboPerfect`) est lu à la fin de la fenêtre et publié (`ComboResult`, n° de fenêtre du héros dans le tour). Ailleurs, il est **imposé** dans le pré-hook de `BP_BattleSequenceTimeline_C:OnSkillComboWindowEndReached` (attente bornée à 3 s, en pratique nulle : l'autre instance est en avance).
- **Défenses** : même schéma, par (tour, héros, n° de coup reçu par ce héros) : le propriétaire publie le verdict de son jeu (`DefenseResult` : parade, parade gradient, esquive, esquive parfaite, saut, échec) ; l'hôte le relaie ; les autres instances l'**imposent** avant le test du jeu (`TryStartParry` / `TryStartDodge` avec un début recalé pour une esquive non parfaite / `TryStartJump`, ou annulation de la fenêtre pour un échec). Une entrée de défense locale sur le héros d'un autre joueur est annulée. Une seule décision de défense par « vague » (même attaquant, même image) : une parade d'un joueur couvre tous ses héros touchés par ce coup.
- **État** : à chaque début de tour, l'hôte envoie un **état complet** (`StateSync` : PV, PA, bouclier, brise, mort, buffs hors agrégateurs, jauge gradient) et son hash. Le client compare son état **avant toute correction** (`raw_hash_diffs`, log champ par champ) et ne corrige que ce qui diffère (setters du jeu ; buffs ajoutés/retirés/ajustés). Un écart qui subsiste après correction est une désync (`desyncs`).
- **Ciblage aléatoire des ennemis** : post-hook de `FL_TargetingHelpers_C:GetRandomAliveHero` (et `GetSpecificHero` quand le héros voulu est mort) : la cible est remplacée par un tirage dérivé de la graine (D10) parmi les héros vivants triés par emplacement. `Array_Random` n'est toujours pas hooké.
- **Fin de combat** : l'hôte publie le résultat (`BattleEnd`) et ses récompenses (`BattleRewards`, lues dans l'out-param de `RollBattleRewards`). Les tirages de butin sont des tirages de gameplay (D10), donc identiques ; le client compare et prend les valeurs de l'hôte en cas d'écart (`rewards_mismatches`).
  - Ajout du 2026-10-22 (essai à deux PC) : le résultat de l'hôte fait foi. Si le jeu du client ne finit pas de lui-même (un tour y recommence, ou 5 s après le `BattleEnd`), la fin est imposée par étapes (`BM.ForceBattleEnd`, `StartBattleEndFlow`, ennemis restants mis à mort, puis nouvel instantané). Un ennemi vivant chez le client mais absent de l'état de l'hôte est mis à mort à la réparation ; les ennemis morts ne comptent pas dans le hash.
- **Lien** : les messages fiables de plus de 1 000 octets sont fragmentés (réassemblés dans l'ordre), pour rester sous la MTU d'Internet.

**Pourquoi pas « l'hôte calcule tout et les clients recopient l'état »** : les clients doivent voir les vraies animations (parades, sauts, QTE réussis ou ratés) aux bons moments ; recopier l'état seul donnerait des combats visuellement faux. Le rejeu des décisions + les tirages communs donnent la même simulation, et l'état complet de l'hôte reste le garde-fou (détection et correction).

**Remise en cause si** : une mécanique dépend d'une entrée continue (visée libre : rotation, tirs) — elle sera rejouée par ses tirs et leurs impacts, pas par la rotation (à faire) ; ou si une attente bornée devient perceptible en jeu réel (mesurée par `waited_ms` dans les logs).

---

## D12 — Session et exploration : instantané de l'hôte, pion piloté, interactions rejouées, barrière narrative (2026-10-20, phase 4)

**Mesuré en jeu le 2026-10-20 (TEST_B, Vallons fleuris puis camp)** :
- `SaveManager:CreateSaveGameDataFromGameState` → `BP_SaveGameObject_V8_C` construit puis `ConvertFromSaveGameData` → `GameplayStatics:SaveGameToSlot(obj, "e33coop/SNAP", 0)` écrit une save valide de 438 Ko dans `SaveGames\e33coop\` (hors dossier SteamID). Le point d'apparition vaut `Level.SpawnPoint.Generic.Dynamic` et `LastTransform` la position exacte du pion. Rechargée par `LoadGameFromSlot` + `LoadGameFromSaveFile` (chemin des saves de test), le pion réapparaît **exactement** à cette position. Le plan A de D5 tient, sans `SaveGameToMemory`.
- Pion d'exploration (`BP_jRPG_Character_World_C`, `ALSCharacterMovementComponent`) : `AddMovementInput` appelé par le code le fait marcher (467 u en 2 s, animation de marche), `K2_SetActorLocation(..., teleport)` le téléporte.
- Combat d'exploration : `BP_jRPG_Enemy_World_Base_Seamless_C:StartBattle(EngageType)` sur un ennemi du monde lance le vrai combat (vraie arène). `AC_jRPG_BattleManager_C:StartBattleNEW(FFBattleStartParams)` est appelé, puis `CurrentBattleStartParams` donne `EncounterRow.RowName`, `EnemyGlobalID` (`ObjectID_Enemy_<niveau>_<classe>_<guid>`) et `EngagementType`. La rencontre choisie est dans `SelectedEncounter` de l'ennemi. Les noms d'acteurs du niveau (`..._UAID_...`) sont stables.
- Transition : `FL_jRPG_CustomFunctionLibrary_C:ChangeMapByAssetName(LevelAssetName, SpawnTag, ctx)` change de niveau (camp en ~4 s) ; la chaîne observée est `PrepareToChangeMap` (contrôleur, GI) → `GI:ChangeMap` → `Change Map Internal` → `ChangeMapByAssetName`, puis `OnAreaChanged` dans le nouveau niveau. Le chargement d'une save passe aussi par `ChangeMapByAssetName`.
- Interactions : `OnInteractionRequested(PersonnageMonde, Instant)` sur un PNJ (`BP_jRPG_NPC_Dialog_C`) lance son dialogue ; `BP_DialogueSystemComponent_C:OnChoiceMade(i)` choisit une réponse ; `ActivateDialogue` / `EndDialogue` encadrent le dialogue.

**Décision** :
1. **Rejoindre** : au premier point sûr (pion d'exploration, hors combat, chargement, dialogue et cinématique), l'hôte écrit l'instantané dans `SaveGames\e33coop\snapshot` et l'envoie par morceaux (`SaveOffer` taille + hash, `SaveChunk`). Le client l'écrit dans `SaveGames\e33coop\host` (emplacement coop), le charge autosave coupée, puis annonce `JoinReady`. Ses saves solo ne sont jamais ouvertes en écriture. Si le client arrive pendant un combat, l'hôte répond `JoinWait` et envoie l'instantané à la fin. Même chemin pour revenir après une déconnexion.
2. **Pilote** : un seul pilote (l'hôte au départ). Il diffuse `PilotState` (niveau, position, rotation, vitesse) ~20 fois par seconde, sans fiabilité. Chez les autres, les entrées de déplacement locales sont coupées et le pion est conduit par `AddMovementInput` vers la position prédite, avec une téléportation au-delà d'un écart. `PilotRequest` / `PilotChange` : n'importe qui peut prendre la main, l'hôte arbitre.
3. **Interactions et dialogues** : les objets du monde sont identifiés par leur chemin complet (stable). Le pilote publie chaque `OnInteractionRequested` et chaque `OnChoiceMade` ; les autres instances font le même appel sur leur copie. Comme en combat (D11), chaque instance rejoue les décisions et calcule elle-même les effets (butin, drapeaux, dialogues, cinématiques déclenchées).
4. **Transitions** : le pilote publie `MapChange` (niveau + point d'apparition, lus sur le GI au `ChangeMap`) ; les autres appellent `ChangeMapByAssetName`, sauf s'ils sont déjà en route vers ce niveau (le pion suiveur a pu traverser le même déclencheur).
5. **Cinématiques et dialogues** : joués localement. Chaque instance annonce leur début et leur fin (`NarrativeState`). Celle qui termine avant les autres reste en pause de jeu jusqu'à ce que tout le monde ait fini (`BarrierRelease` de l'hôte, ou délai maximal en cas de pair muet). Précisé le 2026-10-22 (essai à deux PC) : une instance qui n'a pas commencé la scène des autres n'est mise en pause qu'après 6 s de grâce (le suiveur doit pouvoir la déclencher) ; jamais de barrière pendant un combat coop engagé (le démarrage coordonné attend les joueurs). Depuis D20 (2026-10-23), le suiveur déclenche aussitôt la scène du pilote (`SceneStart`).
6. **Combat d'exploration** : l'hôte lit les paramètres au `StartBattleNEW` et les ajoute à `BattleStart` (ennemi du monde, `EnemyGlobalID`, engagement). Le client lance le même ennemi (même rencontre imposée dans `SelectedEncounter`, puis `StartBattle`) ; à défaut, il passe par la recette du test runner avec le même `EnemyGlobalID`. Si son pion a déjà engagé le même combat, il ne le relance pas.
7. **Pause** : en combat, la pause d'un joueur met tout le monde en pause (`PauseState`, qui a mis en pause). En exploration, seule la pause du pilote arrête les autres (leur pion suit, donc il s'arrête de lui-même).
8. **Tests** : l'enregistrement d'une session ne contient pas les octets de la save (repo public, données de Killian) : le faux hôte lit l'instantané depuis `.tools/testsaves/` et le reprend du hash noté dans `SaveOffer`.

**Remise en cause si** : la conduite du pion suiveur dérive trop (escaliers, sauts, escalade) : téléportation plus fréquente ; ou si rejouer une interaction chez un suiveur produit un effet différent de l'hôte (détecté par un hash d'état d'exploration : or, objets, drapeaux).

---

## D13 — Builds et ressources communes en coop (2026-10-20, phase 5, choix de Killian)

**Décision** :
- Chaque joueur gère les personnages qu'il contrôle (niveau, attributs, compétences, équipement, Luminas). Répartition hors combat = même règle qu'en combat (k-ième personnage de l'équipe au k-ième joueur, puis on recommence ; à deux joueurs et quatre héros : deux chacun), réattribuable.
- Chaque joueur ouvre ses menus sur sa propre instance. Ses opérations (attribuer un point, débloquer/équiper une compétence, équiper un objet…) sont envoyées à l'hôte, qui vérifie (propriétaire, conditions du jeu) puis les rejoue chez tout le monde, comme les décisions de combat (D11). Une opération sur un personnage d'un autre joueur est refusée et annulée chez son auteur.
- L'inventaire, l'or et les matériaux sont **communs** (save de l'hôte). **Option 1 retenue par Killian** : tout le monde peut dépenser (améliorations d'armes, achats, consommables) ; l'hôte arbitre dans l'ordre d'arrivée, une dépense devenue impossible est refusée et annulée.
- Filet de sécurité : l'empreinte des personnages entre dans le hash d'état d'exploration ; un écart persistant est réparé par un nouvel instantané.

> Idée notée le 2026-10-20 (Killian), **pas retenue pour l'instant** : exploration libre (chacun déplace son personnage, avatars des autres joueurs visibles, combat lancé par n'importe qui avec téléportation des autres, regroupement aux transitions et cinématiques). Faisable mais de la taille d'une phase entière (ennemis du monde à synchroniser) : à reconsidérer après la phase 6.

---

## D14 — Robustesse de la session (2026-10-20, phase 5)

**Décision** :
1. **Lien** : chaque `Link` tire une **époque** ; un changement d'époque à la même adresse = le pair a redémarré (nouveau processus, ou même compte Steam). Pendant un chargement (thread de jeu bloqué 30 à 60 s), un thread à part envoie des paquets « occupé » (`ack = 0xFFFFFFFF`, aucun message). Perte : 15 s de silence total, ou 300 s de seuls « occupé ». Les 6 premiers octets d'un paquet (magic, protocole) ne changeront plus : un pair d'une autre version reçoit un paquet de la nôtre et affiche les deux versions.
2. **Départ d'un client** : l'hôte le retire, reprend ses héros (`Owners`), joue lui-même un tour en attente, prévient les autres (`Roster`, message). Retour = chemin « rejoindre » (`JoinWait` en combat, instantané après ; un instantané devenu périmé par un combat commencé pendant le chargement est refait).
3. **Départ de l'hôte** : `Bye`, ou silence → fin de session côté client, message clair, retour au menu principal (la partie chargée est celle de l'hôte). Pas de migration d'hôte (brief).
4. **Démarrage coordonné** : l'hôte tient son premier tour en pause jusqu'au `BattleReady` de chaque client de la partie. Pause du jeu partagée entre plusieurs raisons (barrière, pause d'un joueur, démarrage) et **réappliquée** si le jeu l'enlève (fin de cinématique).
5. **Hash d'exploration** (or, inventaire, objets utilisés, ennemis vaincus, drapeaux, GPE, cinématiques et dialogues vus) au calme ; deux écarts de suite → nouvel instantané. Filet de sécurité, pas mécanisme principal.
6. **Builds par état** (D13) : empreinte de `SaveCharacterState` hors menu ; état sérialisé par le jeu (save réduite aux personnages) ; propriétaire vérifié par l'hôte ; modification d'un personnage d'un autre joueur annulée avec l'état de l'hôte. Pourquoi pas le rejeu des clics : les menus modifient parfois les données directement (Luminas).
7. **Ressources communes par variations** (D13 option 1) : or, quantités, niveaux d'équipement relevés au calme ; une variation sans événement rejoué entre deux relevés est locale (achat, amélioration) et part en `EconomyDelta` ; l'hôte vérifie qu'elle est possible, l'applique avec les fonctions du jeu et la relaie ; sinon refus et resynchro de l'auteur.
8. **Textes** : cartes « toast » du jeu (`WBP_ToastCard`), une persistante pour les indicateurs, une par message ; table FR/EN dans `native/ui`.

**Remise en cause si** : un achat coïncide souvent avec un événement rejoué (la variation est alors absorbée et la resynchro reprend l'état de l'hôte) ; ou si `LoadCharacterState` ne reproduit plus l'empreinte de l'émetteur (compteur `build_hash_mismatches`).

---

## D15 — Sauvegarde côté client : copie coop à jour, hébergeable (2026-10-22, demande de Killian)

**Constat** : la progression commune n'existait que dans la save de l'hôte. Si l'hôte est absent (ou change), son ami ne peut pas continuer, et peut tout perdre.

**Décision** :
1. **Où** : `SaveGames\e33coop\copies\<hôte>.sav` + `<hôte>.json` (nom affiché, date, niveau, origine) + `<hôte>.prev.sav` (copie précédente). Nom de fichier = nom de l'hôte en ASCII ; une copie par hôte, la plus récente proposée. Jamais dans `SaveGames\<SteamID>\`. Les tests écrivent dans `e33coop\test-copies\` (vidé par `reset-env`), jamais dans les vraies copies.
2. **Client, à la réception** d'un instantané (rejoindre, resynchro) : les octets vérifiés deviennent la copie.
3. **Client, ensuite** : à chaque empreinte d'exploration **identique** à celle de l'hôte (D14.5, donc au calme, à un point sûr), la copie est refaite localement (`CreateSaveGameDataFromGameState`, comme l'instantané de l'hôte) si l'empreinte a changé depuis la dernière copie (au plus une fois par minute, `-e33copymin`) ou au bout de 5 min (`-e33copyevery`).
   Pourquoi pas un nouvel instantané demandé à l'hôte à chaque autosave : il faudrait un message de plus (version de protocole), ~440 Ko par envoi, et aujourd'hui recevoir un instantané recharge la partie du client. La copie locale ne coûte rien sur le réseau, ne recharge rien, et n'est écrite que quand l'état du client est vérifié égal à celui de l'hôte (or, inventaire, objets, ennemis, drapeaux, GPE, cinématiques, dialogues ; builds par D13).
4. **Héberger la copie** : options de lancement de l'hôte (`-e33role=host -e33transport=steam`) ; au menu principal, la ligne « Coop : F10 pour héberger la partie coop de X (copie du JJ/MM HH:MM) » ; **F10** charge la copie (autosave coupée), le lobby s'ouvre comme d'habitude (F7 pour inviter). La progression va dans la copie : à chaque instantané envoyé, après chaque demande de sauvegarde du jeu (autosave, drapeau) au calme suivant, toutes les 5 min au calme, et au retour au menu (menu pause). Un client lancé en `-e33role=client` voit seulement un rappel au menu (comment l'héberger).
5. **Saves perso protégées** tant que la partie chargée vient de l'hôte ou d'une copie : autosave coupée au chargement (comme avant), **retenue coupée** (relevé chaque seconde, `coop_autosave_reenabled`), recoupée avant toute demande de sauvegarde du jeu (`RequestAutoSave`, `ForceAutoSave`, `RequestSaveInternal`, `SaveGameToFile`), et filet : un `AsyncSaveGameToSlot` hors `e33coop` voit son objet de save retiré (l'écriture échoue, `coop_personal_saves_blocked`). La garde se lève au retour au menu principal, au chargement d'une save hors `e33coop` ou à une nouvelle partie (sauf nouvelle partie suivie, remarquée juste après).

**Non vérifié en jeu** : l'appel effectif de ces fonctions de sauvegarde (noms tirés du dump), le nom de leurs paramètres (repli : premier paramètre chaîne / objet), et l'échec propre d'un `AsyncSaveGameToSlot` sans objet. Le filet ne devrait jamais servir.

**Remise en cause si** : la copie locale du client diffère de la progression de l'hôte sur un point que l'empreinte ne couvre pas (quêtes, carte du monde) : passer à l'instantané de l'hôte envoyé à chaque autosave (option écartée au point 3).

## D16 — Bonus « parade en duo » (2026-10-22, demande validée par Killian)

**Décision** :
- Pendant un tour, si des héros d'**au moins deux joueurs** sont touchés (attaque de groupe, ou coups enchaînés sur plusieurs héros) et que **tous** les coups reçus sont parés (parade ou parade gradient), chacun de ces héros gagne **+1 PA** (`Stats.GainAP(1, raison 0)`, plafonné par le jeu aux PA max) ; toast « Parade en duo ! +1 PA (héros) » chez tout le monde.
- **Calcul local et identique partout** plutôt qu'un message de l'hôte : chaque instance connaît le résultat retenu pour chaque coup (le sien publié, ou celui du propriétaire imposé, D11) et les propriétaires du combat. Le bonus est appliqué au début du tour suivant (`OnTurnStart`, avant la photo d'état et le hash), donc au même point du jeu chez l'hôte et chez les clients : pas d'écart de hash, pas de réparation. Un délai de défense dépassé (échec imposé d'un côté seulement) reste rattrapé par `StateSync`.
- Option de l'hôte, active par défaut, `-e33duoparry=0` pour la couper ; envoyée dans `BattleStart.duo_parry` (champ final facultatif : absent = coupé, donc les anciens enregistrements rejouent sans bonus). Les clients suivent toujours le réglage de l'hôte.

**Remise en cause si** : la raison 0 de `GainAP` déclenche un effet indésirable (pictos liés à une raison précise) ; ou si `duo_parry_ap` montre un gain différent de 1 (journal `coop_duo_parry` : PA avant/après).

## D17 — Miroir des menus de combat (2026-10-22, demande de Killian)

**Décision** :
- Pendant le tour du héros d'un autre joueur, l'observateur voit les **menus du jeu** de ce joueur (roue, compétences, objets, gradient, colonne, ciblage et curseur) au lieu d'une ligne de texte. Le propriétaire envoie son état (`MenuState`, type 36, fiable, à chaque changement, 15 fois/s au plus) ; l'observateur appelle les fonctions de l'interface du jeu (pages de `WBP_HUD_WheelsContainer`, `BM.SelectAction` / `SelectSecondaryAction` pour ouvrir le ciblage, groupes du `AC_jRPG_TargetingManager` pour le curseur, `BM.OnCancelTargeting` pour le retour).
- **Jamais de confirmation par le miroir** : ni `RequestActionExecution`, ni `ConfirmTarget`, ni `StartFreeAimFromUI`. L'action part toujours par `ActionCommand` (inchangé) ; juste avant son exécution (et avant le rejeu d'une visée libre), le miroir referme tout (ciblage annulé, roue revenue à sa page du début du tour) : l'exécution part du même état qu'avant le miroir. `SelectAction` / `SelectSecondaryAction` sont les appels que l'exécution fait de toute façon.
- Entrées d'ici pendant ces tours : en plus des contextes Enhanced Input retirés (phase 5), navigation d'interface du jeu coupée (`BP_UINavigationComponent.DisableNavigation`) et clics sur la roue 3D coupés (`LGUIWorldSpaceRaycaster.DeactivateRaycaster`), rendus en fin de tour ou quand le menu pause est ouvert (`-e33inputguard=0` pour revenir à avant).
- Correctifs après le premier essai en jeu (2026-10-22, `p7_menumirror_host`, branche `fix/menu-mirror`) :
  - le **pré-ciblage** de la roue des actions (curseur sur l'ennemi dès le début du tour, `TargetingEnabled?` vrai avec `IsPretargeting`) n'est plus pris pour le ciblage d'une action : le miroir l'« annulait » en boucle (`menu_mirror_gave_up` « cancel: ») et n'ouvrait jamais pages ni colonnes. `MenuState.targeting` ne vaut que pour le ciblage d'une action choisie ;
  - une touche ou un clic d'ici confirmait le ciblage ouvert par le miroir (`ConfirmTarget` puis `RequestActionExecution` hors mod, l'action du héros de l'autre joueur partait ici). Garde renforcée pendant les tours des autres : entrées du ciblage retirées (`WBP_HUD_BattleScreen.UnregisterTargetingInput` dès que `IsTargetingRegistered` est levé, et juste après chaque choix rejoué), invites cliquables (`WBP_HUD_TargetingControls`, `WBP_BattleInput_PlayerTurn`) désactivées, et en dernier recours ciblage refermé (`BM.OnCancelTargeting`) avant une `ConfirmTarget` qui ne vient pas du mod (un crochet UE4SS ne peut pas annuler l'appel). Pas de ciblage rejoué si `UnregisterTargetingInput` manque. Journal `input_route` : chemin pris par une entrée qui fuit ;
  - garde réarmée et comptée à chaque tour d'un héros d'un autre joueur (tours consécutifs compris).
- Une partie impossible à rejouer (fonction introuvable, refus du jeu 3 fois) : ligne de texte pour ce tour. `-e33menumirror=0` : ligne de texte seulement. Visée libre : ligne de texte puis caméra rejouée (inchangé).
- Preuve : scénarios `p7_menumirror_host` (captures chaque seconde ; entrées d'ici injectées, `spam_local_input`, `local_input_leaks` = 0) et `p7_menumirror_off_host` (témoin sans miroir).

**Remise en cause si** : un appel du miroir change un état comparé par le hash (écart au tour suivant), déclenche une exécution (`tr_input_leak`, `menu_drift`), ou si les fonctions des pages ne font rien sans entrées enregistrées (`menu_mirror_gave_up`).

## D18 — Installation en un fichier, rôle décidé en jeu, mises à jour par les releases, options (2026-10-22, validé par Killian)

**Constat** : pour jouer, l'ami devait décompresser un zip, lancer un script PowerShell et taper des options de lancement Steam différentes selon le rôle ; chaque nouvelle version demandait de refaire tout ça.

**Décision** :
1. **Pas d'option de lancement.** Sans `-e33role`, le mod démarre en mode **neutre** (« prêt au coop », Steam). Le rôle se décide en jeu : **F7** dans une partie chargée (hors combat) → hôte (lobby créé à ce moment, fenêtre d'invitation dès qu'il est prêt) ; au menu principal, invitation acceptée, `+connect_lobby`, **F7** ou bouton **Rejoindre *ami*** → client (rejoint toujours la partie de l'hôte) ; **F10** au menu → hôte de la copie coop (D15). Une invitation acceptée en pleine partie attend le retour au menu (pas de perte de progression). Fin de session puis retour au menu → neutre.
2. **Initialisation dépendante du rôle différée** : en mode neutre, seuls la copie coop (gardes de sauvegarde), le retour au menu et le bouton Rejoindre sont abonnés ; les hooks du coop (combat, exploration, aperçu) le sont au moment où le rôle est choisi (`HookBus` enregistre aussi les abonnements tardifs). Retour au neutre : état de session, exploration, builds et présence remis à zéro ; hooks gardés (inactifs sans rôle) ; transport Steam gardé.
3. **Options explicites inchangées** : `-e33role` (et toutes les `-e33…`) garde l'ancien fonctionnement, UDP seulement si demandé. En test, seules les `launch_args` du scénario comptent (inchangé). Le test à distance garde son mode client par défaut.
4. **Version unique** : fichier `VERSION`, lu par CMake (mod, installateur, faux pair) ; le workflow `release` refuse un tag différent (docs/RELEASE.md).
5. **Installateur en un fichier** (`Installer E33 Coop.exe`, Win32, sans dépendance) : trouve le jeu par Steam (registre, `libraryfolders.vdf`, `appmanifest_1903340.acf`), télécharge le zip de la dernière release (HTTPS, hôtes GitHub seulement, redirections vérifiées), vérifie le SHA-256 contre `SHA256SUMS` de la même release, installe comme `install.ps1` (sauvegarde de l'ancien contenu, remise en place si échec), garde `settings.ini` et `remotetest.txt`. Rien n'est installé sans empreinte correspondante. Zip local + `SHA256SUMS` à côté de l'exe : hors ligne.
6. **Mises à jour** (`updates = auto | ask | off`, défaut `auto`) : au menu principal, vérification en arrière-plan (une fois par lancement, erreurs réseau ignorées). `auto` : l'installateur du dossier du mod (chemin et arguments fixes : `--stage`) télécharge et vérifie, signale « prêt », puis installe à la fermeture du jeu ; jamais de redémarrage en pleine partie. `ask` : carte « U pour mettre à jour » au menu (`--update` : attend la fermeture, installe, relance par `steam://rungameid/1903340`). Écart de version à la jonction : le côté le plus ancien est prévenu ; client en `auto` avec une release plus récente publiée → mise à jour immédiate, relance et nouvelle jonction de l'ami (SteamID gardé 15 min dans `SaveGames\e33coop\rejoin.txt`) ; pas de mise à jour automatique en boucle si l'autre a une version de développement.
7. **Options** : `ue4ss/Mods/E33Coop/settings.ini` (`lang`, `updates`, `aim_cam`, `turndep`, `duo_parry`, `turn_timer_s`) ; ordre : scénario de test seul → option de lancement → fichier → défaut. Le test à distance reste dans `remotetest.txt` à part : c'est une autorisation (SteamID de confiance, relance, mise à jour), écrite seulement par l'installation sur demande, qu'un réglage de confort ne doit pas pouvoir activer.
8. **Panneau Coop au clavier** : **F9** choisit une ligne (personnages de l'équipe pour l'hôte hors combat, puis options), **Maj+F9** la change (personnage → joueur suivant, même chemin que F6 ; option → valeur suivante, enregistrée). Pas de flèches ni d'Entrée : le panneau n'a jamais le focus, le menu pause du jeu garde sa navigation (**remplacé par D24** : panneau navigable, F9 / Maj+F9 restent des raccourcis). Hors du menu pause, une carte montre la ligne choisie. Options d'hôte en lecture seule chez un client.

**Non vérifié en jeu** : tout le mode neutre (F7 hôte en pleine partie avec hooks accrochés tard, invitation, retour au neutre), la vérification de release et l'installateur lancé depuis le jeu (`CREATE_BREAKAWAY_FROM_JOB`, copie de l'exe dans `%TEMP%`), l'installation à la fermeture du jeu.

**Remise en cause si** : un hook accroché en pleine partie rate un état déjà commencé (combat, cinématique) ; ou si Steam relance le jeu avant la fin de l'installation à la fermeture.

## D19 — Carte du monde : pilote sur Esquie, suiveur « fantôme » (2026-10-22, bug signalé par Killian)

**Constat** (essai à deux PC, sans journal) : l'hôte (pilote) vole sur Esquie ; chez le client, le pion suiveur (à pied) est conduit vers une position en l'air ou au-dessus de l'eau : il tombe, nage, est téléporté (écart vertical > 400), retombe… « comme s'il entrait et sortait de l'eau 20 fois par seconde » (cadence de `PilotState`). Le suiveur n'a aucun moyen de reproduire la monture : `PilotState` ne portait que position, rotation et vitesse.

**Données du jeu (dump)** : `BP_jRPG_GI_Custom_C.IsMountInUse` (aussi dans la save : `BP_SaveGameData`, `BP_SaveGameObject_V0`) ; `BP_jRPG_Character_World_C.bIsWorldMapPawn`, capacités (`E_jRPG_CharacterWorldCapability`, `UpdateCharacterCapabilities`) ; `BP_jRPG_Controller_World_C.OnDismountRequested()` et `LastControlledCharacterReference` (le contrôleur change de pion à la monture) ; `CharacterMovement.MovementMode` (`EMovementMode` : 3 chute, 4 nage, 5 vol, 6 custom). La classe d'Esquie et sa fonction « monter » ne sont pas dans le dump (pris hors carte du monde).

**Décision** :
1. `PilotState` gagne des champs finaux facultatifs : `move` (`EMovementMode`, 255 = inconnu/absent), `custom`, `flags` (monture = `IsMountInUse`, pion de carte du monde, pion attaché) et `pawn` (classe du pion). Anciens enregistrements : décodés avec `move` = 255, suivi inchangé.
2. Suiveur, **sur la carte du monde seulement** (drapeau du pilote, `bIsWorldMapPawn` d'ici ou niveau `*WorldMap*`) : si la monture diffère, si la classe du pion diffère, si le pilote est attaché, ou s'il vole / est en mode custom (0,3 s), le pion est tenu en **fantôme** : caché, sans collision, en mode vol (sans gravité), placé sur la position prédite et lissée du pilote à chaque image. Rendu (posé à la position du pilote, visible, chute puis marche) après 1 s d'état reproductible, ou dès que le suivi s'arrête (prise de main, combat, niveau, fin de session). Pas de nage reproduite à tort, plus de boucle air/eau.
3. Rien n'est écrit dans la save : la copie coop du client (D15) est sautée tant que le pion est fantôme (position en l'air, sans monture ici).
4. Suiveur resté sur Esquie (instantané pris monté) alors que le pilote est à pied au sol : `OnDismountRequested()` du contrôleur, 3 essais au plus (`-e33mountsync=0` pour couper).
5. Journal pour le prochain essai : `coop_pilot_move` (pilote : mode, monture, classe, z), `coop_pilot_pawn_other` (pion possédé hors `BP_jRPG_Character_World_C`), `coop_mount_functions` (fonctions du pion et du contrôleur contenant mount/esquie/fly/swim/land… : de quoi rejouer la monture plus tard), `coop_follow_mode` (pilote vu d'ici et pion d'ici), `coop_follower_ghost` (entrée/sortie, raison, durée), `coop_follower_ghost_mode` (le jeu repasse le pion en nage/chute), `coop_follower_dismount`, `coop_copy_skipped`.

**Limite** : pendant le vol, l'ami ne voit pas l'hôte (pas d'avatar distant) ; sa caméra suit le pion caché. Reproduire la monture (Esquie chez le suiveur aussi) demande le nom de la fonction de montée, à lire dans `coop_mount_functions`.

**Remise en cause si** : le pion de la carte du monde à pied utilise un mode custom (fantôme permanent : `coop_follower_ghost` raison `pilot_move` avec `pilot_mount` faux) ; ou si `IsMountInUse` n'est pas mis à jour à la monture (raison `pawn_class` à la place, à vérifier dans `coop_pilot_move`).

---

## D20 — Cinématiques : le suiveur déclenche la scène du pilote aussitôt (2026-10-23, demande de Killian)

**Constat** (essai à deux PC du 2026-10-22) : scène de Sophie jouée en série (hôte 798→835 s, client 835→874 s). La scène part d'une zone `BP_GameActionTriggerZone_C` au bas de la corde ; le pion suiveur, quelques mètres derrière, était figé par la barrière avant d'y arriver.

**Décision** :
1. Le pilote publie `SceneStart` (nouveau type 53 ; un pair ancien l'ignore) au pré-hook de `BP_CinematicSystem_C:TriggerCinematic` : identifiant (`Cinematic_LevelSequence_ID`, souvent `None`), asset de séquence, cause (zone « au passage » vue par `ExecuteGameActionWrapperFromTriggerZone` pendant `TryExecuteGameActionOnOverlap`, sinon interaction publiée, sinon game action ; fenêtre de 60 s), game action et position du pilote.
2. Le suiveur, s'il n'est pas déjà dans une narration ni dans la même scène (clé = identifiant ou séquence, 120 s) : zone -> `TryExecuteGameActionOnOverlap()` sur sa copie de la zone (le jeu tient l'état de la zone : pas de double lecture quand le pion y passe ensuite) ; zone qui refuse -> son action par `ExecuteGameAction` ; sinon (cause inconnue, pas de zone) téléportation du pion sur la position du pilote au déclenchement. Interaction : rejouée par `WorldInteract`, repli après 3 s. Résultat vérifié 3 s après (`scene_syncs_ok` / `_failed`).
3. `SceneSkip` (type 54) : publié quand le pilote a vraiment passé la scène (`OnSequenceFinished` ≤ 5 s après `SkipCinematic`) ; le suiveur passe la sienne (pause de la cinématique puis passage, réessayé pendant 10 s tant que la séquence joue).
4. La barrière ne sert plus qu'à attendre la fin ; le délai de grâce de 6 s reste le filet (pair ancien, scène non retrouvée).

**Limites** : une scène enchaînée sur un combat (Renoir) part aussi chez le suiveur par sa propre game action : combat déjà engagé ici, accepté par `BattleStart` (« already_engaged »), non testé en scénario. Cinématiques lancées autrement que par `TriggerCinematic` (vidéo d'intro) non couvertes.

**Remise en cause si** : `coop_scene_sync` en méthode 3 (téléportation) fréquente, ou `scene_syncs_failed` ; ou une zone dont l'action dépend du pion qui la traverse.

---

## D21 — Carte du monde : le suiveur monte sur Esquie et le conduit comme le pilote (2026-10-23, demande de Killian)

**Données du jeu (en jeu, save `TEST_LATE`)** : pion à pied `BP_jRPG_Character_WorldMap_pawn_C`, Esquie = pion `BP_WorldMapCharacter_C` (sous-classe de `BP_jRPG_Character_World_C`) possédé à la montée. `BP_WorldMapControllerComponent` du contrôleur : `OnInputMountPressed` -> `OnMountRequested` -> `ProcessMountRequest` (montée), `OnDismountRequested` (descente, refusée en vol), `MountIsInUse`, `IsMountPerformingAnAnimation`. Esquie : `CurrentMovementMode` (0 marche, 1 eau, 2 vol), `TryChangeMovementMode(MovementMode, ZoneType)` (décollage / atterrissage, appelé par l'événement de saut), `ChangeMovementMode` (imposé), `IsInTransition`.

**Décision** :
1. `PilotState` gagne un dernier champ facultatif `wm_mode` (mode d'Esquie, 255 = pas sur Esquie).
2. Suiveur sur la carte du monde, pilote sur Esquie : montée par `OnInputMountPressed` (repli : événement de la touche de monture), 3 essais toutes les 1,5 s, pion laissé sur place pendant ce temps. Puis même mode (`TryChangeMovementMode`, `ChangeMovementMode` après 2 refus), toutes les 0,5 s au plus.
3. Conduite : vol et eau (3000-4000 u/s) : Esquie placé à chaque image sur la position prédite du pilote (cible avancée à sa vitesse puis rapprochée de la position reçue en ~0,1 s) ; marche (350 u/s) : `AddMovementInput` comme le suivi à pied, recalé au-delà de 1500 u. Pendant les animations de montée / transitions : rien.
4. Pilote à pied, suiveur sur Esquie : retour au sol (mode marche) puis `OnDismountRequested`, 8 essais.
5. Le fantôme de D19 reste en repli (montée impossible, ex. pion à la nage) ; `-e33mountsync=0` coupe montée et descente.

**Remise en cause si** : `coop_follower_mount` échoue souvent (`can_mount` faux), ou `coop_follower_wm_mode` `forced` fréquent (mode refusé par le jeu), ou Esquie placé qui saccade visiblement en vol (passer à une poursuite par entrées).

---

## D22 — Aucune attente sans fin en combat ; action automatique seulement sur preuve positive (2026-10-23, exigence de Killian)

**Constat** : duel du prologue (2026-10-22) : client tenu par la barrière, hôte figé 10 min au plus en attendant son `BattleReady`. Audit des attentes : seules celles du thread de jeu (`wait_for`) figent l'image ; toutes sont bornées (tour 15 s, défense et QTE 3 s, tir 2 s, récompenses 5 + 4 s) ; les attentes non figées (démarrage coordonné 600 s, barrière 600 s, tour d'un autre joueur sans minuteur : illimitée) pouvaient tenir la partie pour un joueur dont le jeu ne suit plus.

**Décision** :
1. **Démarrage coordonné** : l'hôte attend toujours un joueur qui charge, regarde une scène, est dans un menu ou se reconnecte (10 min au plus). Un joueur **inactif** (rien de tout ça) qui n'entre pas dans le combat depuis 60 s continues (`-e33readyidle=N`) : le combat commence sans lui (toast), il suivra en arrivant. Un client sain entre en ~6 s sans action du joueur.
2. **Tour d'un autre joueur** : jamais d'action automatique pour un joueur qui réfléchit, fouille ses menus, est en pause, alt-tab ou lit une description, même longtemps. Attaque automatique (`-e33stuckturn=N`, 60 s de temps de jeu, pauses exclues) seulement si le lien est vivant, qu'il ne charge ni ne se reconnecte, **et** qu'aucun signe de ce tour n'est venu de lui : ni `StateHash` du tour (envoyé par son jeu au début de chaque tour), ni `MenuState`, `IntentPreview`, `AimView`, `FreeAimEvent`, `ActionCommand`, `ComboResult`, `DefenseResult` de ce tour. Le minuteur de tour reste une option de l'hôte, coupée.
3. **Joueur bloqué** (tour forcé, ou délai de défense dépassé sur un tour qu'il n'a pas commencé) : ses défenses et QTE ne sont plus attendus (échec imposé, l'état de l'hôte fait foi, D11) jusqu'à son prochain signe de tour.
4. **Client** : les attentes bloquantes s'arrêtent au `BattleEnd` de l'hôte (aucun résultat ne viendra).
5. **Mesure** : chaque attente bloquante est journalisée au-delà de 250 ms avec son origine (`coop_wait_long`).
6. Essai `-e33turnalign=1` (désactivé ; remplacé par D28, actif par défaut) : tours ennemis retenus chez l'hôte (dépendance de début de tour, jeu animé) jusqu'au `StateHash` des clients qui ont un héros vivant, 4 s au plus : l'hôte n'est plus en avance (~1 s après les tours de ses héros, rejoués avec décalage chez le client), donc ne fige plus son image en attendant leurs parades ; le client attend celles de l'hôte un aller-retour.

**Remise en cause si** : `turn_stuck_forced` ou `battle_ready_idle_timeouts` apparaît dans une partie normale à deux PC (faux positif) ; ou `coop_wait_long` site `defense` fréquent au-delà de 300 ms (activer `-e33turnalign`).

## D23 — Suivi du pilote : tampon d'interpolation, commande en vitesse, critères de fluidité (2026-10-23, demande de Killian)

**Constat** (essai à deux PC du 2026-10-22, journaux du client en 0.6.1) : quand l'hôte courait, l'ami voyait des « freeze ». Causes trouvées côté mod : téléportations toutes les ~2,2 s (sprint non suivi, seuil fixe de 800 u) et **deux rechargements d'instantané de 5-6 s en plein sprint** (resynchro d'inventaire demandée sans regarder le mouvement) ; en 0.6.4 encore (`p8_sprint_client`) : sprint du suiveur obtenu seulement par le repli `SetDesiredGait` après 0,6 s, retard moyen de 200 u jamais rattrapé (le suiveur ne peut pas aller plus vite que le pilote), départs/arrêts répétés en marche, et une resynchro envoyée en plein sprint.

**Décision** :
1. `PilotState` gagne un champ final facultatif `t_ms` (horloge du pilote à l'envoi). Ancien message : décodé avec `t_ms` = 0 (instants de réception utilisés).
2. Le suiveur garde les positions du pilote dans un tampon trié par `t_ms` et vise la trajectoire du pilote 100 ms après le transit minimal (120 ms sans horloge) : interpolation d'Hermite (positions + vitesses), prolongée au plus 0,5 s si une position tarde (sans arrêt ni sortie du sprint tant que le retard reste < 1 s), puis pilote tenu arrêté. Un trou > 1 s ou un saut > 400 u n'est pas interpolé (téléportation « gap » permise).
3. Commande en vitesse : vitesse voulue = vitesse du pilote rendu + 2 x écart (1/s), plafonnée à 1,2 x sprint. En course : échelle d'entrée = vitesse voulue / `MaxWalkSpeed`. Sprint quand le pilote rendu dépasse 1,1 x la course (ou retard > 120 u) : allure voulue Sprint par `SetDesiredGait` (plus de `SprintAction`, sans effet sur le pion suiveur), entrée pleine (l'ALS n'accorde le sprint qu'au-delà de 0,9) et vitesse réglée par `CharacterMovement.CurrentMovementSettings.SprintSpeed` = vitesse voulue (de la course + 15 à 1,2 x le sprint) + `bRequestMovementSettingsChange` ; rendue (720) à la sortie. **Mesuré** : écrire `MaxWalkSpeed` directement est sans effet (le pion restait à 720 avec 365 ou 864 écrits). Sortie du sprint dès que pilote et vitesse voulue repassent sous 1,03 x la course, sans délai : le pion ralentit avec le pilote (avant : 720 gardé puis freinage de 662 à 185 u/s en 0,1 s).
4. Téléportation : trou de données (« gap »), écart > 800 u qui ne baisse pas de 50 u en 1 s ou > 1600 u, pion bloqué 2 s, écart vertical > 400 u pendant 0,5 s.
5. Client : une resynchro (rechargement) n'est jamais demandée pendant un mouvement (pilote ou pion local > 50 u/s dans les 1,5 s) : attendue jusqu'à l'arrêt, au plus 120 s.
6. **Critères de fluidité** mesurés par le mod chez le suiveur (compteurs, vérifiés par les scénarios `p8_sprint_*`) : 0 téléportation hors trou de données ; écart au pilote < 250 u en sprint, < 150 u en course, < 120 u en marche, < 60 u à l'arrêt ; 0 « stall » (pion < 30 % de la vitesse du pilote pendant 150 ms, pilote en mouvement), immobilité du pion pilote en mouvement <= 150 ms ; 0 creux (< 60 %, 150 ms) et 0 chute brusque (> 250 u/s en 0,1 s) pendant une course continue ; 0 arrêt du pion pilote en mouvement ; 0 image > 50 ms due au mod pendant le mouvement ; 0 resynchro envoyée pendant le mouvement. Pourquoi ces seuils : à 720 u/s, 0,2-0,3 s de retard (transit + tampon + réaction de l'ALS) font 150-220 u ; 150 ms d'immobilité est le seuil où un arrêt se voit ; à l'arrêt, 60 u = un pas.

**Remise en cause si** : le jeu impose sa vitesse de sprint autrement (rattrapage sans effet : `own_speed_max` jamais au-dessus de 720 dans `coop_follow_stats`) ; ou si l'écart en sprint reste > 250 u à deux PC (tampon trop long pour le réseau réel : réduire `kRenderDelay`).

---

## D24 — Dialogues : même synchro que les cinématiques (2026-10-23, demande de Killian, étend D20)

**Constat** : D20 ne couvrait que `TriggerCinematic`. Un dialogue lancé par une zone ou une game action (Maelle avant le duel du prologue) n'avait lieu que chez le pilote ; le suiveur attendait sous la barrière.

**Décision** :
1. Le pilote publie aussi le début d'un dialogue : pré-hook de `BP_DialogueSystemComponent_C:ActivateDialogue(Dialogue)`, `SceneStart` avec le champ final facultatif `kind` = dialogue (absent = cinématique) et `sequence` = chemin de l'acteur `BP_Dialogue_C`. Même cause (zone, interaction, game action) ; jamais en combat ; même dialogue réactivé dans les 5 s ignoré.
2. Le suiveur suit D20 (zone -> `TryExecuteGameActionOnOverlap`, repli action, puis téléportation), sauf : dialogue d'interaction -> rien (déjà rejoué par `WorldInteract`) ; zone déjà exécutée ici dans les 120 s -> rien (pas de double lecture, ex. dialogue qui suit une cinématique de la même zone, pour les cinématiques aussi).
3. Les réponses restent rejouées par `DialogueChoice` (attente de la question `StartChoice`), vérifié sur ce dialogue.

**Limite** : un dialogue qui lance un combat (duel) le lance aussi chez le suiveur ; le combat est accepté comme déjà engagé, avec 1 PA d'écart aux premiers tours (réparé par la resynchro).

## D25 — Panneau Coop navigable comme le menu du jeu (2026-10-23, demande de Killian)

**Constat** : le panneau « Expédition coop » du menu pause n'avait jamais le focus ; ses lignes se choisissaient avec F9 et se changeaient avec Maj+F9. Killian : « ça serait pas possible par la souris et les flèches du clavier/manette comme le menu natif ? »

**Décision** :
1. Chaque ligne modifiable (personnage de l'équipe chez l'hôte hors combat, option) est un **vrai bouton du jeu** : `WBP_BaseButton_C` créé à l'exécution, style copié de `SettingsButton` du menu pause (comme le bouton Rejoindre de l'écran titre), contenu « libellé …… valeur » dans `ButtonContent`. Focus, survol, sons et clic sont ceux du jeu. Lignes non modifiables (réserve, équipe en combat, client) : texte comme avant.
2. **Valider** (clic, Entrée, A) : hook de `CommonButtonBase:HandleButtonClicked` -> `options::change()` (même chemin que Maj+F9 : `Owners` diffusé pour un personnage, settings.ini pour une option).
3. **Gauche / droite** : bouton en navigation contrainte horizontale (`USFUIButtonBase::SetIsNavigationConstrained` + `SetConstrainOrientation`, mécanisme des lignes de l'écran Paramètres) : le jeu ne déplace pas le focus et diffuse `OnConstrainedNavigationTriggered(Direction)`. Le mod y abonne (`FMulticastDelegateProperty::AddDelegate`) la fonction `SetJustification` d'un TextBlock caché de la ligne (paramètre d'un octet, sans effet visible) et la reçoit par un hook. Gauche = valeur précédente, droite = suivante ; un personnage passe toujours au joueur suivant.
4. **Entrer / sortir** : règle explicite « droite » des boutons du menu du jeu vers le panneau (remise par défaut quand le panneau disparaît) ; haut / bas bouclent dans le panneau. **Retour** (Échap / B) quand une ligne a le focus : le focus revient au dernier bouton du menu, le menu reste ouvert. Porte (`UFunction::Func` remplacée, comme les gardes d'intent.cpp) sur l'événement Retour du menu pause (`BndEvt_…_Back_…_5`) et sur `InpActEvt_IA_UI_Menu_Pause` du contrôleur (exploration) et du personnage de combat ; un même appui vu par deux chemins n'est avalé qu'une fois (0,3 s). Sans focus dans le panneau : appel d'origine.
5. **Focus <-> ligne choisie** : la ligne qui a le focus devient `options::selected()` (plus d'oubli après 20 s tant qu'elle l'a) ; F9 choisit une ligne -> elle prend le focus ; F9 après la dernière -> retour au menu. Surlignage (chevron doré) mis à jour sans reconstruire ; reconstruction seulement quand le contenu change, la ligne qui avait le focus le reprend.
6. Clics et flèches notés dans les hooks, traités au tick suivant (jamais de reconstruction pendant l'appel du jeu). Pointeurs gardés seulement déréférencés si notre racine est encore dans le `PausePanel` du menu courant.
7. **Repli** : bouton impossible (classe, modèle, contenu) -> panneau en texte comme avant (F9 / Maj+F9), pour la session.

**Limites** : l'appui sur Retour peut aussi passer par la gestion native de CommonUI (`NativeOnHandleBackAction`, sans UFunction) : dans ce cas Échap / B ferment le menu comme avant. Le survol ne déplace pas le focus (comme le menu du jeu). Non vérifié avec de vraies entrées (scénario `p6_panelnav_input_host`, à lancer avec l'accord de Killian ; manette à la main).

**Remise en cause si** : `owners_ui_panel_back` absent alors qu'Échap a été pressé avec le focus dans le panneau (chemin Retour non couvert) ; `nav_bind_errors` > 0 ; ou un focus qui saute au mauvais bouton du menu.

---

## D26 — Changements de niveau : le suiveur ne change de niveau que sur MapChange, MapChange gardé si besoin (2026-10-23, demande de Killian, précise D12 point 4)

**Constat** (`p9_zones_*`, tranche réelle de 7 transitions sur `TEST_LATE` : drapeau -> carte du monde, entrée de la carte
du monde, sorties de zone, camp) : le suivi d'une transition simple était déjà fluide (1 chargement, début 33 ms après la
réception, aucune pause ni resynchro). Deux défauts : (1) un MapChange reçu pendant que le suiveur charge un autre niveau
(hôte plus rapide qui repart aussitôt) : `ChangeMapByAssetName` en plein chargement est ignoré par le jeu, le suiveur
restait dans la mauvaise zone (`p9_zones_rapid_client` avant : 2 chargements manquants, 4 transitions jamais finies) ;
(2) MapChange perdu pendant la jonction, et position de l'ancien niveau reçue après le MapChange.

**Décision** :
1. Le suiveur applique un MapChange tout de suite si son monde est prêt ; sinon (chargement d'un autre niveau, combat pas
   fini, jonction en cours) il garde le dernier et l'applique dès que le monde est prêt (`coop_map_change_deferred`).
   Entre deux phases d'un chargement (`IsMapChangeInProgress` retombe un instant), un ChangeMap remplace le chargement
   en cours : il est appliqué aussitôt (transition « remplacée », `map_transitions_superseded`). Le mod compte ses propres
   ChangeMap comme début de chargement (une fin et un début peuvent tomber dans la même image).
2. Il ne change de niveau que sur MapChange : les boîtes de passage (`BP_jRPG_MapTeleportPoint*`, sorties de zone et
   entrées de la carte du monde) sont coupées chez lui (`SetGenerateOverlapEvents(false)`, reprises toutes les 10 s pour
   les parties chargées ensuite), rendues quand il redevient pilote ou à la fin de session.
3. Positions du pilote de l'ancien niveau ignorées après le MapChange (jusqu'à sa première position dans le nouveau, 30 s
   au plus) ; retour par `level_resync` avec le point d'apparition du dernier MapChange vers ce niveau.
4. Niveau du menu principal jamais publié ni suivi (le retour au menu est une fin de session).
5. Mesures chez le suiveur (`coop_map_transition`, horloge murale) et critères des scénarios : 1 chargement par transition,
   début < 500 ms après réception, arrivée < 3 s après le pilote, écart à la reprise < 300 u, rattrapage < 2 s, aucune
   pause, 0 `level_resyncs`, 0 `world_resyncs`. `-e33zonefix=0` coupe 1 à 3 (mesure « avant »).

**Remise en cause si** : un niveau dont l'arrivée dépend du passage du pion dans la boîte (aucun vu) ; ou
`coop_map_change_deferred` fréquent en vrai (l'hôte devrait alors attendre le client avant de repartir).

## D27 — Instantané de resynchro : jamais à la fin d'un dialogue, client gardé dans la partie, chargement borné (2026-10-23, essai à deux PC)

**Constat** (v0.6.6, Killian + TOTOFFF) : instantané envoyé dans la seconde de la fin du dialogue du client -> chargement
resté sur l'écran noir (2 fois) ; resynchro demandée en début de dialogue -> client retiré de la partie, combat lancé
par ce dialogue joué seul de chaque côté ; empreinte d'inventaire toujours différente (tenues / coiffures du compte).

**Décision** :
1. Hôte : instantané seulement au point sûr, sans narration du client, et au moins 3 s après la fin de sa dernière.
2. Hôte : un client entré qui demande une resynchro reste `Joined` (combats compris) jusqu'à l'envoi.
3. Client : resynchro d'exploration reportée pendant dialogue, cinématique, combat (en plus du mouvement, D23).
4. Client : chargement après 2 s sans dialogue ni cinématique (20 s au plus) ; monde pas prêt 45 s après -> rechargement,
   puis `ResyncRequest` ; journal `coop_join_wait_world` toutes les 10 s.
5. Empreinte d'inventaire `inventory2` : noms en minuscules, `item:Skin*` et `item:Face*` exclus.

**Remise en cause si** : `coop_join_load_stuck` en vrai (chercher dans `coop_join_wait_world` la condition qui manque) ;
ou un objet d'édition / DLC autre que tenues et coiffures qui différerait encore.

## D28 — Démarrage synchronisé des tours ennemis (2026-10-24, décision de Killian, précise D22.6)

**Constat** (essai à deux PC, v0.6.9) : mini-gels de ~1 s chez l'hôte à chaque coup reçu par un héros du client
(01:41:36, 01:41:53 ; 3 s à 00:54:09) : le client commence le tour ennemi ~1 s après l'hôte (il rejoue les actions
des héros de l'hôte avec décalage), l'hôte frappe donc avant lui et fige son image (`defense_point`) jusqu'au résultat
du client. Gênant surtout sur une attaque de groupe (le gel tombe dans la fenêtre de parade de l'autre joueur). Sens
inverse possible : après un tour d'un héros du client, le client commençait le tour ennemi avant l'état de l'hôte et
attendait de même les défenses des héros de l'hôte. L'essai `-e33turnalign=1` (D22.6) ne retenait en fait que certains
tours : le jeu n'écoute les dépendances du début de tour (`TurnStartNotifyDependencies`) que si un « auditeur »
(`BattleListeners` : effets, pictos…) s'y inscrit ; `ProcessNextTurnStartListener` remet le compteur à zéro (`Reset`)
pour chaque auditeur, puis n'écoute que s'il y a une dépendance (tours 9 et 16 du Lancelier Alpha jamais écoutés).

**Décision** (par défaut ; `-e33turnalign=0` coupe tout, hôte et client) :
1. Hôte : au début de chaque tour ennemi, juste après le premier `Reset` du compteur (ou à `StartListenToDependencies`
   si le jeu écoute déjà), le mod s'inscrit comme dépendance : le jeu attend en continuant d'animer, jusqu'à ce que chaque
   client qui a un héros vivant ait commencé ce tour (son `StateHash`, ou tout autre signe de ce tour). Puis les deux jeux
   jouent le tour ensemble : l'hôte n'attend plus qu'un aller simple les défenses du client.
2. Bornes (D22) : 4 s de jeu au plus (pauses non comptées), une seule retenue par tour ; pas attendus : joueur bloqué
   (`unresponsive`), parti, pas dans la partie (chargement, menu), sans héros vivant ; rien pendant un contre-attaque
   (`HasActiveCounterAttack`), le démarrage coordonné ou la fin du combat. Aucune action automatique, même résultat (D11).
3. Client : un tour ennemi commencé avant l'état de l'hôte (vérification différée, `-e33turndep`) est retenu de même
   (inscription après le premier `Reset`) jusqu'à cet état (borne existante : 15 s). Tours des héros jamais retenus ici
   (le menu du joueur n'est pas retardé).
4. Journal : `coop_turn_align` (how = reset / listen, joueurs attendus), `coop_turn_aligned` (waited_ms, timeout,
   listening = retenue effective), `coop_turn_dep` how=reset (client) ; compteurs `turn_aligns`, `turn_align_max_ms`,
   `turn_align_timeouts`, `turn_align_not_listening`, `turn_deps_on_reset`, `defense_waits_long` (attentes de défense
   > 250 ms, comme `coop_wait_long` site defense). Diagnostic `coop_turn_flow` (écoute, auditeurs, phase 2).
5. Tests : le faux client `--turn-lag 1.0` commence chaque tour ennemi 1 s après l'hôte et ne résout un coup qu'au même
   moment de son tour (`DefenseRequest.turn_ms`, champ facultatif ajouté) ; le faux hôte `--turn-lag 5.5` commence le
   tour ennemi 5,5 s après l'action du client. Scénarios avant / après : `p8_turnlag_before_host` / `p8_turnlag_host`,
   `p8_turnlag_before_client` / `p8_turnlag_client`.

**Remise en cause si** : `turn_align_timeouts` ou `turn_align_not_listening` en partie réelle ; `coop_wait_long` site
defense encore > 300 ms à deux PC ; ou une action ennemie jouée deux fois (deux `StartCharacterTurn_Phase2` pour un tour
dans `coop_turn_flow`).

## D29 — Miroir des menus : action exécutée dans la même image que la fermeture du ciblage (2026-10-24, bug vu par Killian)

**Constat** : quand un autre joueur lance une compétence, chez celui qui regarde, le menu s'ouvre et se ferme 2-3 fois très vite juste avant l'action. Journal de TOTOFFF (0.6.9) : à chaque action de l'hôte, `menu_mirror_release` appelle `OnCancelTargeting` 3 fois à 0,3 s d'intervalle (le ciblage d'une attaque reste levé après l'annulation), puis ramène la roue à sa page du début du tour, ~0,9 s au total, avant l'exécution qui rouvre l'action.

**Décision** (précise D17) : pour une commande d'action (`ActionCommand`), plus de rembobinage visible. Le ciblage rejoué est refermé (un `OnCancelTargeting`) dans la même image que l'exécution (`SelectAction` / `SelectSecondaryAction` / `RequestActionExecution`) : aucune image n'est affichée entre les deux, et la roue reste sur la page du propriétaire (c'est aussi là qu'il était en confirmant). La visée libre garde l'ancienne fermeture. `-e33mirrorrelease=old` : ancien comportement (scénario « avant »).

**Mesure** : `menu_release_flips` (changements de page / ciblage relevés à chaque image entre le début de la fermeture et l'exécution), `menu_release_slow` (fermeture > 0,1 s), `menu_targeting_after_action` (ciblage encore ouvert 1 s après l'action). Scénarios `p7_mirror_release_old_host` (avant) et `p7_mirror_release_host` (après), sans entrées injectées.

**Remise en cause si** : l'action exécutée depuis la page du propriétaire échoue ou diffère (écart de hash, `menu_targeting_after_action`), ou si la roue réapparaît pendant l'action (captures).

---

## D30 — Tirages de la mise en place d'un combat : même graine dès le lancement (2026-10-24, demande de Killian, amende D10)

**Constat** : D10 ne remplaçait les tirages de gameplay qu'à partir du tour 1. Or des tirages ont lieu **avant** : la
position de départ de la roue de Monoco (`BP_UniqueMechanic_TransformMasks_Component_C`, `RandomIntegerInRange` dans
son `ReceiveBeginPlay` -> `Starting_Position` = `CurrentMeter`), l'équipement de début de combat
(`AC_jRPG_CharacterBattleStats_C:ActivateBuff` depuis `InitBattleGear`), les effets « au début du combat ». Avec la même
graine 1865, la roue partait de 5 ou de 1 / 7 chez l'hôte, de 6 contre 5 chez un client ; l'écart n'était corrigé qu'au
tour 1 par la réparation des champs (`raw_hash_diffs`), sans garantie que l'affichage de la roue suive. La graine,
choisie au premier tour de l'hôte, n'existait pas encore à ce moment-là.

**Décision** :
1. **Graine choisie au lancement** : l'hôte la tire au pré-hook de `AC_jRPG_BattleManager_C:StartBattleNEW` (commun à
   tous les lancements) ou, pour un combat de la carte, dès l'avis précoce (`BattleStart` n° 0, qui la porte désormais) ;
   `host_turn_start` la reprend pour le `BattleStart` (repli : tirée là comme avant, `setup_windows_missing`).
2. **Fenêtre de mise en place** : de `StartBattleNEW` au tour 1 (120 s au plus, fermée à la fin du combat). Un tirage de
   gameplay (même classement que D10, sans le cache des ennemis) y vaut `f(graine, tour 0, flux, rang)`. Les composants
   de mécanique propre (`*Mechanic*`, `StainHolder`) sont aussi des appelants de gameplay, dans les tours comme avant.
3. **Client** : graine prise au lancement de son combat dans le `BattleStart` reçu (combat lancé par le mod) ou dans
   l'avis précoce (pion suiveur qui engage avant) ; inconnue -> tirage laissé au jeu, compté (`setup_draws_natural`),
   réparé au tour 1 comme avant. `setup_seed_mismatches` si le `BattleStart` porte une autre graine.
4. **Vérification** : l'hôte publie les tirages de la mise en place (`Draws`, tour 0) juste après le `BattleStart` ; le
   client les compare à son tour 1 (`draw_mismatches`), et compare la mécanique propre de chaque héros avant toute
   réparation (`start_mech_diffs`, `coop_start_mech` avec la position de départ de la roue des deux côtés). Un hôte ou un
   enregistrement d'avant D30 ne publie rien : pas de comparaison (`coop_setup_draws_unverified`).
5. Hors fenêtre et hors combat (exploration) : aucun tirage touché. `-e33setupdraws=0` = ancien comportement.
6. **Butin** : en cas d'écart de récompenses, le client écrit aussi objets et quantités de l'hôte (même nombre
   d'entrées ; sinon `rewards_loot_unrepaired`).

**Constats (p9_rng_host, 2026-10-24)** : ~100 tirages de mise en place : roue de Monoco (1), `ActivateBuff` de
l'équipement (~90) et `BP_LootSystemComponent_C:RollLootTableSection` (butin tiré dès le début du combat, désormais
identique). Les taches de Lune ne sont pas tirées au hasard (aucun tirage d'un `StainHolder` dans les traces ;
`StainQueue` créée par ElementalTrick, vidée par Mayhem). `raw_mech_diffs` compte les tours où une mécanique propre
diffère avant correction.

**Limites** : `GetRandomCharacterByBuffCritera` et l'attaque automatique forcée (`Array_Random` du gestionnaire) ne
sont toujours pas synchronisés (journalisés, `unsynced_random_targeting`) ; `Array_Random` ne doit jamais être hooké.

**Remise en cause si** : `draw_mismatches` au tour 0 (ordre des tirages de mise en place différent d'une machine à
l'autre) ; `start_mech_diffs` > 0 avec une graine connue ; `setup_draws_natural` > 0 chez l'hôte.

## D32 — Parade appuyée pendant une attente figée (2026-10-24, essai à deux PC)

**Constat** (18:27, attaque de zone du Portier, 0.6.16) : Killian et TOTOFFF parent tous les deux ; chez TOTOFFF, le jeu règle d'abord le coup du héros de Killian (attente bloquante de son résultat, 63 ms, plus un à-coup de 81 ms), puis, dans la même image, celui de Lune : son appui, fait pendant l'attente, n'est lu qu'à l'image suivante (17 ms trop tard) et passe d'abord par le héros de Killian (`coop_stray_defense`). Lune perd des PV alors qu'il a paré à temps.

**Décision** : pendant une attente de résultat de défense (`wait_for` site `defense`), le mod relève lui-même la touche de parade (front montant : E au clavier, RB à la manette via XInput, jeu au premier plan). Le coup suivant d'un héros d'ici, dans les 300 ms, lance sa parade avant le test du jeu (`clear_defense_lock` + `start_parry`, comme l'imposition d'un résultat). Journal `coop_parry_from_wait`, compteurs `parry_presses_during_wait`, `parries_from_wait`. `-e33waitparry=0` : ancien comportement. Esquive et saut non couverts (cas non vu).

**Remise en cause si** : touches de parade remappées (E / RB en dur) ; parade lancée sur un héros que le joueur ne voulait pas parer (appui pendant l'attente d'un coup visant seulement l'autre joueur, puis coup sur le sien dans les 300 ms).

## D33 — Écran de défaite : seul l'hôte choisit, les clients suivent (2026-10-24, bug vu en vrai, demande de Killian)

**Constat** (essai à deux PC, 0.6.14, combat « WM_Portier_Abbest_Volester », 16:49) : sur l'écran de défaite, Killian
(hôte) a choisi « Réessayer » et TOTOFFF « Abandonner » : l'hôte a rechargé sa partie (`MapChange`), le client est resté
sur un écran noir. Le mod ne gérait rien de cet écran. En test (TEST_B) : l'écran ouvre d'abord « Envoyer l'équipe de
réserve ? » (`WBP_ModalPopup_C`, parent = `WBP_jRPG_GameOverScreen_C`, réponse 1 oui / 2 non) ; oui : le combat continue
avec la réserve ; non : « Réessayer / Abandonner » (`PromptBattleRetry`) si le combat est « rejouable », sinon le jeu
répond seul `OnRetryEncounterResponse(false)` et revient à l'exploration sur place, sans chargement. Réessayer
(`RequestRestartCurrentEncounter`) recharge la dernière partie (`GetLastSavedGameData`) puis relance le combat.

**Décision** :
1. Seul l'hôte répond. Chaque réponse (`OnReserveTeamResponse`, `OnRetryEncounterResponse`) part aux clients :
   `DefeatChoice {battle, prompt (0 réessayer/abandonner, 1 réserve), yes}` (nouveau message, n° 68).
2. Client : toute fenêtre de choix de l'écran de défaite est refermée dès qu'elle s'ouvre (`DeactivateWidget`, réduite),
   statut « Défaite : <hôte> choisit… ». La réponse de l'hôte est donnée ici par la même fenêtre (sinon par l'écran),
   donc le jeu d'ici fait la même chose que celui de l'hôte (réserve, réessayer, abandon). Une réponse différente qui
   atteint le gestionnaire de combat est remplacée par celle de l'hôte (`defeat_choices_rewritten`) ; un clic du joueur
   d'ici est compté (`defeat_local_choices`, attendu 0).
3. Filet abandon : encore en combat 20 s après l'abandon suivi (cas de l'écran noir) -> `ResyncRequest`, la partie de
   l'hôte arrive par un instantané (D27). Hôte qui abandonne un combat que le client n'a pas perdu : idem après 30 s.
4. Hôte muet 120 s après l'ouverture d'une fenêtre chez le client : le joueur d'ici choisit (« Réessayer / Abandonner »
   rouverte ; réserve refusée ici). Hôte parti : fin de session habituelle (retour au menu).
5. `-e33defeatsync=0` : ancien comportement (scénario « avant ») ; `-e33defeatabandon=resync` : abandon de l'hôte suivi
   par un instantané, sans abandon local.

**Limites** : « Réessayer » recharge chez chacun **sa** dernière partie (client : instantané de jonction) ; l'écart
éventuel d'exploration est rattrapé par la comparaison d'état / la resynchro habituelle après le combat (non testé).

**Remise en cause si** : `defeat_local_choices` > 0 ou `defeat_modal_open_ms_max` > 500 chez un client ;
`coop_defeat_rescue` fréquent (l'abandon local ne revient pas à l'exploration) ; écart d'exploration après « Réessayer ».

---

## D34 — Combat lancé par le client meneur : l'hôte lance le même (2026-10-25, bug vu en vrai)

**Constat** (24/10, 22:27, journaux des deux PC) : TOTOFFF meneur (F8) frappe un Cruler (`coop_world_battle_early`,
engage 1) ; son jeu lance le combat seul. Le pion suiveur de l'hôte n'atteint l'ennemi que 17 s plus tard : l'hôte lance
alors son propre combat (engage 0), que le client rejoint « déjà engagé ». Ordres des tours et états différents (désyncs).

**Décision** : le client meneur dont le pion lance un combat sans BattleStart de l'hôte envoie aussitôt une **demande** :
`BattleStart` avec `battle_id` 0 (ennemi du monde, engagement, équipe), sans nouveau message ni changement de protocole
(versions du mod identiques imposées). L'hôte, s'il n'est pas en combat ni en chargement et que la demande vient du
meneur, lance le même ennemi (`start_world_battle`, rencontre de l'ennemi, engagement du client). La suite est le chemin
habituel : avis précoce, BattleStart, client « déjà engagé » qui reprend l'ordre et l'état de l'hôte. Écart attendu : un
aller-retour réseau au lieu du temps de trajet du pion suiveur. Le combat local du client n'est pas empêché.

**Journaux** : `coop_battle_request` (client), `coop_battle_request_received` (hôte : started, why). Compteurs
`battle_requests_sent` / `_started` / `_refused`.

**Remise en cause si** : `coop_battle_request_received` started faux (ennemi introuvable chez l'hôte, hôte en menu…),
ou désyncs au tour 1 toujours présents après une demande (il faudrait alors empêcher le combat local du client et
attendre le BattleStart de l'hôte).

## D35 — Ennemis du monde : actifs seulement chez le meneur (2026-10-25, bug vu en vrai, précise D34)

**Constat** (24-25/10, J2 meneur) : le pion suiveur de l'hôte touchait un monstre que J2 n'avait pas touché -> combat
imposé aux deux joueurs. Le client rendait déjà ses ennemis passifs en permanence (combat seulement par BattleStart de
l'hôte), mais pas l'hôte quand il suit ; et un client meneur ne pouvait être chassé par aucun ennemi chez lui.

**Décision** : les ennemis du monde ne détectent, ne poursuivent et n'engagent que **chez le meneur**. Suiveur (hôte ou
client) : capsule de rencontre sans chevauchements, détection coupée, verrou d'aggro « E33Coop », repris toutes les 3 s.
Le joueur qui redevient meneur rend au jeu les ennemis qu'il avait rendus passifs (`restore_world_enemies` : capsule,
détection, `RemoveAggroLock`) ; l'hôte les rend aussi à la fin de session. Un combat engagé par le pion du client meneur
part chez l'hôte par la demande D34 ; `StartBattle` appelé par le mod marche sur un ennemi passif.

**Remise en cause si** : combat lancé chez l'hôte suiveur sans `coop_battle_request_received` (autre déclencheur que la
capsule : zone de transition, embuscade scriptée) ; ou ennemis restés passifs chez l'hôte après la reprise de la main
(`coop_world_enemies_restored` count 0 alors que des ennemis avaient été rendus passifs).

## D39 — Cibles aléatoires des compétences des héros : mesurer avant de corriger (2026-10-25, désynchro vue en vrai)

**Constat** (25/10, combat 1, tour 7, journaux des deux PC) : ThunderFall de Lune (héros de TOTOFFF, client), cibles de
l'action [Portier, Luster, Bruler] des deux côtés, 9 coups. Tirages `RollCriticalHit` / `BP_LU_FreeAimMarkingShot_C`
identiques rang par rang, mais ennemi touché à chaque coup différent : client Luster, Portier, Luster x2, Bruler x2,
Portier x2, Bruler ; hôte Portier, Luster x2, Bruler, Luster x2, Bruler x3 -> PV du Portier 463 / 638 (réparés au
tour 8). Aucun `coop_draw` ne couvre ce choix, et aucun `rng_trace` : le budget de 600 traces par combat était épuisé
des deux côtés vers 01:12:20 (le ThunderFall est à 01:13:30). Dump 23765773 : le script de ThunderFall n'est pas chargé
(seuls ses FX) ; `FL_TargetingHelpers_C` n'a aucun helper « ennemi au hasard » (`GetAllAliveEnemies`, `GetAllEnemies`,
mais `GetRandomAliveHero` / `GetRandomCharacterByBuffCritera` pour le hasard) ; `BP_Battle_SkillScript_C` n'a que
`AcquireTargets` / `GetTargetedCharacters` (pas de tirage). Seul autre helper BP de tirage d'objet :
`GenericFunctionLibrary_C:GetRandomOtherObjectFromArray` (exclut un objet ; peu compatible avec deux coups de suite sur
le même ennemi). Choix le plus probable : `Array_Random` dans l'ubergraph du script de compétence (non hookable,
GAME-INTERNALS §15), ou un `KismetMathLibrary:Random*` d'un appelant non reconnu comme gameplay.

**Décision** : pas de correctif à l'aveugle (pas de fonction BP sûre à rejouer). Diagnostic seulement :
- chaque coup d'un héros sur un ennemi (post-hook `TryParryHitFromCharacter` sur les stats de l'ennemi, attaquant =
  héros) est noté comme pseudo-tirage du flux `HeroHitTargets#<héros>` (rang = n° du coup dans le tour, valeur =
  emplacement de l'ennemi) ; l'hôte le publie avec ses tirages (`Draws`, **aucun nouveau type de message** : le 65 est
  déjà `BuildOffer`) ; le client compare les séquences en fin de tour (`coop_skill_targets_mismatch` hero, local, host,
  same_count, same_set) et les retire de la comparaison des tirages ;
- budget de traces à part pour les tours des héros (`rng_trace_hero`, 300 par combat, 7 cadres, sans appelants
  cosmétiques ni flux déjà synchronisés) : un tirage KismetMath du script de compétence y apparaîtra ;
- `GetRandomOtherObjectFromArray` journalisé (`coop_random_object_pick`, 60 au plus), jamais modifié.

**Journaux / compteurs** : `coop_hero_hit` (400 par combat), `hero_hits_recorded`, `hero_hits_unattributed`,
`hero_hit_sequences_checked`, `skill_target_mismatches`, `hero_turn_draws_traced`, `random_object_picks`.

**Correctif visé ensuite** (selon ce que montrent les journaux) :
- si `rng_trace_hero` montre un `Random*` du script (classe `*SkillScript*` ou BP du héros) : l'ajouter aux flux de
  gameplay (`gameplay_stream`), correctif d'une ligne ;
- si `coop_random_object_pick` montre ThunderFall : post-hook de réécriture comme `GetRandomAliveHero` (tirage de la
  graine parmi les éléments du tableau, seulement si le choix naturel est un ennemi vivant) ;
- sinon (`Array_Random` pur) : le propriétaire du héros publie la cible de chaque coup (nouveau message), et chez les
  autres, avant le coup n (pré-hook `ReceiveDamage` / `TryParryHitFromCharacter` de l'ennemi), le coup est redirigé vers
  l'ennemi du propriétaire. Risqué (dégâts appliqués par le BP au mauvais acteur, animations, mort d'un ennemi d'un seul
  côté) : à n'essayer qu'avec des journaux qui en montrent la fréquence.

**Remise en cause si** : `hero_hits_unattributed` élevé (l'attaquant passé au jeu n'est pas le héros), ou
`coop_skill_targets_mismatch` fréquent sur des attaques à cible unique (alors le coup n'est pas celui qu'on croit).

## D36 — Fin d'action ennemie publiée par chaque joueur (2026-10-25, bug vu en vrai, complète D11/D22 et 0.6.33)

**Constat** (journal hôte du 25/10, 01h) : le nombre de coups d'une attaque ennemie est décidé par l'animation de chaque
instance, pas par l'hôte. Combat 6 tour 9 : 5 coups sur Lune chez l'hôte, 3 chez le client ; coups 4 et 5 attendus 3 s
chacun (image figée), échec imposé, Lune 279 -> 225 PV chez l'hôte seulement. Combat 6 tour 3 : l'inverse. Combat 9
tour 15 : client encore dans le tour (aucun message d'un tour suivant) : `owner_ahead` (0.6.33) ne sort pas, deux gels de
3 s. Au même tour, des coups arrivent encore **après** `OnTurnEnded` du boss (événements de fin de tour), jamais après le
`StartCharacterTurn` suivant : `OnTurnEnded` n'est pas la fin de l'action.

**Décision** (par défaut ; `-e33enemydone=0` coupe l'envoi et l'usage) :
1. Fin d'action détectée par des points déjà en place et vérifiés : `BM.StartCharacterTurn` (pre, hors contre-attaque,
   avant toute attente du client), repli `OnTurnStart` (`on_turn_start`, même point que la parade en duo), et
   `StartBattleEndFlow`. Une fois par tour, si le tour était ennemi ou si un héros a été touché.
2. Chaque instance publie `EnemyActionDone` (type 70 ; 60/61 déjà pris par Owners / BattleReady) : combat, tour,
   combattant du tour, émetteur, et pour chacun de **ses** héros le nombre de coups reçus (`hit_seq`). Client -> hôte ->
   autres ; l'hôte ne garde et ne relaie que les héros de l'émetteur. Un ancien pair ignore ce type.
3. Attente de la défense du coup k d'un héros (`defense_point`) : sortie dès que son propriétaire a fini ce tour avec
   moins de k coups sur lui (même combattant de tour des deux côtés, sinon ignoré) : coup **esquivé** ici (saut si
   sautable), pas de dégâts qu'il n'a pas reçus ; l'état de l'hôte au tour suivant fait foi (comme `owner_ahead`). Un
   résultat déjà reçu reste prioritaire ; le propriétaire publie ses `DefenseResult` avant sa fin d'action (même lien,
   ordonné), donc un compte >= k veut dire que le résultat est déjà là.
4. Coups en plus chez le propriétaire (combat 6 tour 3) : rien à attendre ; écart corrigé par StateSync, comme avant.
5. Borné : 64 fins d'action gardées, purgées après 4 tours ; aucune nouvelle attente.
6. `desync` : l'état journalisé est l'état exact haché pour ce tour (`state_from` hashed ; photo du début de tour chez
   l'hôte, état après réparation chez le client), au lieu d'une photo prise au moment de la comparaison.

**Journaux** : `coop_enemy_action_done` (dir sent / recv, tour, combattant, coups par emplacement, why = point de
détection, actor_mismatch), `coop_defense_imposed` why `owner_done` + `owner_hits`. Compteurs `enemy_action_done_sent`,
`enemy_action_done_received`, `enemy_action_done_actor_mismatches`, `defense_waits_owner_done`.

**Remise en cause si** : `defense_timeouts` encore présents avec une fin d'action reçue pour ce tour (envoi trop tardif :
le client bloqué ailleurs avant `StartCharacterTurn`) ; `enemy_action_done_actor_mismatches` fréquent (tours décalés) ;
ou `defense_waits_owner_done` sur des coups que le propriétaire a bien reçus (fin publiée trop tôt : un
`StartCharacterTurn` au milieu d'une action, à exclure comme les contre-attaques).

## D37 — Zones de visée libre des ennemis dans l'état de début de tour (2026-10-25, bug vu en vrai, étend D11)

**Constat** (session du 25/10, combat 1) : les tirs en visée libre du client touchent et usent des points faibles chez
lui ; la réparation du tour 2 remet PV, brise et buffs de l'hôte, mais les zones restent usées chez le client. Les tirs
suivants de l'hôte sur ces zones : 2 touches chez l'hôte, 1 chez le client -> Portier 2524 PV chez le client contre
1297 chez l'hôte au tour 3.

**Ce que disent les dumps** (23765773) : `BP_FreeAimTargetPart_C` n'a ni PV ni compteur de touches (`BodyPartType`,
`BaseDamage`, `DamageMultiplier`, `ValidChildren` = ses formes, `LastHitComponentRef`). Le jeu lit l'état d'une zone
par la collision de ses formes (`DEBUG_GetColor` -> `K2_IsCollisionEnabled`) et la coupe par `DisablePartsCollisions`.
Les classes propres aux ennemis (Portier…) ne sont pas dans le dump : leurs visuels (boule détruite) restent inconnus.

**Décision** : `StateSync` porte, en champ final facultatif, pour chaque ennemi la collision (`GetCollisionEnabled`) de
chaque forme de chaque zone de `FreeAimTargetParts` (`parts_known`). Le hash l'inclut (collision active ou non) **seulement
quand l'état local et celui de l'hôte la portent** ; le hash annoncé (`StateHash`) reste celui d'avant, comme celui des
enregistrements anciens. Écart -> `diff` champ `parts` (ex. `"00 33"`), réparation : `DisablePartsCollisions` si l'hôte a
tout coupé, puis `SetCollisionEnabled` (mode exact de l'hôte) sur chaque forme encore différente ; journal
`coop_repair_parts` (`how` = disable / set / count / shapes / absent), compteurs `raw_parts_diffs`, `repaired_parts`.
Vérification différée : zone changée ici pendant l'attente gardée telle qu'ici. Visuels propres à l'ennemi non réparés.

**Remise en cause si** : `raw_parts_diffs` à chaque tour sans tir en visée libre (collision qui bouge avec l'animation :
comparer seulement après un tir) ; ou `coop_repair_parts` sans `failed` mais tirs rejoués encore différents (l'état usé est
ailleurs, dans la classe de l'ennemi : lire son BP) ; ou zone réactivée invisible qui reste touchable chez le client.

## D38 — Drapeaux du pilote recopiés, réparation sur place avant l'instantané (2026-10-25, audit de la session du 25/10)

**Constat** (session du 25/10, 01h) : chaque écart d'empreinte d'exploration finissait en instantané complet
(`ResyncRequest` : 8-9 s d'écran figé puis téléportation), même pour un écart d'or, d'objets ou d'un seul drapeau.
Cas relevé : `NamedIDsStates{NID_CuratorTutorial}` posé chez l'hôte pilote par une branche de dialogue / d'interface
vue une seule fois, jamais chez le suiveur (aucun rejeu ne la traverse) -> partie « flags » différente, instantané.

**Décision** :
1. **Drapeaux du pilote** : hook après `BP_jRPG_GI_Custom_C:WritePersistentFlag` ; chez le pilote (pas pendant un rejeu,
   ni un appel du mod, ni un chargement), message `FlagSet` (type 72 : nom du `UNamedID`, son Guid, valeur), relayé par
   l'hôte depuis le pilote seulement (comme `WorldInteract`). Le suiveur l'écrit au point sûr (ni combat, ni chargement,
   ni dialogue, ni cinématique) par `WritePersistentFlag`, après avoir retrouvé le `UNamedID` : par nom (clé des feuilles
   de l'empreinte = `GetName`) dans `NamedIDsStates`, puis `GI.AllNamedIDs`, puis `GetAllNamedIDs`, sinon par Guid
   (`FindNamedIDByGuid`). Valeur déjà égale : rien n'est écrit. Journal `coop_flag_mirrored` (found, how, ok).
2. **Réparation sur place** : deux écarts de suite limités à `gold`, `inventory2`, `flags` -> le client demande les
   feuilles de l'hôte (`WorldLeavesRequest` 73 / `WorldLeaves` 74, pages de 30 Ko au plus, fragmentées par le lien, D11)
   et applique la différence au calme (`quiet(3)`, pas de menu pause ni de menu de jeu) : or et objets par
   `economy_apply` (D13), niveaux d'équipement après les objets, drapeaux par `WritePersistentFlag`. Les objets de l'hôte
   gardent leur casse d'origine (l'empreinte est en minuscules, D27 ; le niveau d'une instance se cherche par nom exact) ;
   tenues et coiffures exclues comme dans l'empreinte. Un `touch()` après l'application : le relevé d'économie reprend sa
   référence au lieu de renvoyer ces écarts à l'hôte. 2 s après, l'empreinte des parties réparées est comparée à celle de
   l'hôte (dans `WorldLeaves`).
3. **Repli** : instantané (ancien chemin) si l'hôte ne répond pas en 15 s (hôte plus ancien), si une écriture échoue
   (drapeau présent ici seulement : `WritePersistentFlag` ne retire pas la clé ; niveau d'une arme absente chez l'hôte), ou
   si l'empreinte diffère encore ; puis plus de réparation sur place pendant 5 min. Partie en écart hors de ces trois :
   instantané directement. `interacted2` exclu : pas de fonction du jeu sûre pour marquer un objet comme utilisé.
4. `-e33worldrepair=0` coupe le miroir des drapeaux et la réparation (ancien comportement).

**Remise en cause si** : `coop_world_repair` result `still_differs` fréquent (écriture prise par le jeu mais empreinte
différente : autre champ que ceux appliqués) ; drapeaux du pilote introuvables chez le suiveur (`coop_flag_mirrored`
found false) ; ou effet visible d'un `WritePersistentFlag` écrit hors de sa branche (tutoriel, quête relancée).

## D40 — Each player builds only their own heroes, the host gives them out (2026-12-30, Dan's choice, refines D13/D14)

**Decision**:
1. A change in a menu to the other player's hero is undone at once on both PCs (up to build 112 the second player kept it on that PC alone). A weapon
   or picto can be on one hero only: putting on what the other player's hero wears is undone too, and the place gets back what was in it. Both players
   taking the same free one at the same time: the host's hero keeps it. An item spent on the other player's hero comes back.
2. Heroes belong to a player by name (`heroes_tick`), no longer by their place in the team. A new hero goes to the player with the fewest. The host's
   choice (F5) is kept in `heroes.txt` in the mod's folder. In `Owners` with battle 0, `spot` now is the hero's place in the host's
   team, from 1 (0: not in it), so the second player's team follows the host's outside fights as well. With `-e33owners` everything is as before.
3. Gold, items and weapon levels stay shared (D13).

**Look again if**: `coop_build_undone` with ok false, `coop_build_diff`, or `coop_party_applied` repeated in a session. Test: `tools/dev/hero-builds.ps1`.

## D41 — The other player's hero is closed in the menus, heroes are given out with F5 (2026-12-30, Dan's choice, refines D25/D40)

**Seen** (build 118, one PC, a person as the second player): changes to the other hero were undone, but only after the menu was closed, and a skill
learned on that hero stayed learned on that PC (`LoadCharacterState` doesn't take back unlocked skills).

**Decision**:
1. In the game's menus the other player's hero is pale and can't be opened, on both PCs (`native/ui/menu_lock.cpp`). The functions that show a hero
   (the portrait row, the menu's container, each hero page, the ways in from the inventory) get one's own hero instead of the other player's before they
   run, so no page begins to show the other. Q / E skip that hero, a card of that hero on the team page and a picto that hero wears aren't answered. The
   undo of D40 stays underneath. (Build 119 sent the page back after it had opened: it flashed, and as the page was still changing, the portrait row went
   back while the picto or weapon page stayed on the other hero.) The Curator's weapon upgrades in the camp are locked the same way (Dan's choice): each
   player upgrades the weapons of their own heroes, though weapon levels and materials are still shared. His Lumina page too (Dan's choice after build
   123): points only for one's own heroes, the tints on it stay open to both. That page is `WBP_Panel_Blacksmith_Consumables_C`; the cards of
   the other player's heroes on it are pale, switched off, and their clicks aren't answered. The same goes for any other page that shows what something
   costs and has a card with a button per hero, in case the game has more of them later on. Other pages with a choice of heroes (who fights a merchant, whom to talk to) stay open. `menu_lock_page` lists every
   page with hero cards that was seen, locked or not.
2. Heroes are given out in one place, the mod's own menu (`native/ui/hero_menu.cpp`, **F5**, since D54 also in fights, with the game's menus closed): arrow keys for the
   host, the other player can only look. F6 is gone, and the Coop panel in the pause menu only shows who has whom. So the
   scenarios `p6_panel*`, which used those rows, are deleted.

**Look again if**: `menu_lock_gate` with ok false (the game has renamed something), `menu_lock_put_back` (a way in that isn't covered), or `hero_menu` with panel false. Test: `tools/dev/hero-builds.ps1 -Menus`, with
`-Curator` for the camp.

## D42 — No player follows another in a level (2026-12-31, Dan's choice, replaces D23 there)

Each player walks as their own hero, always. The switches `-e33ownheroes=0` and `-e33freewalk=0` are gone, and so is the code behind them: steering a player's
own hero after the leader in a level, showing the leader's hero on it, ending its climb when the leader isn't climbing (build 131: that froze Lune on a
rope), and the measures of how smoothly it followed (`follow_*`, scenarios `p8_sprint_*`).

What still moves a player's hero, on purpose: the world map (the leader moves for both, `mount.cpp` and `follow_tick`), a talk or cutscene of the other player
(brought over), F4 (goes to the leader; until build 137 this happened by itself beyond 60 m from a leader who stood still), and a level the leader has gone to (`explore_maps.cpp`).

## D43 — Climbing is shown by name on the follower's body (2026-12-31)

The other player's hero stays the game's own follower (D-notes in `explore_own.cpp`), also on ropes and walls. A second body of the player's class
(BP_jRPG_Character_World_C) would have the climbing parts, but nothing would drive them, since that body has no player, and several places in the mod take
the first pawn of that class for the player. So the player's game tells what is seen (on a rope going up, down or still, hanging on a wall), and the other
one plays the game's own animation for it on the body, which is placed along the player's way (`hang` in `explore_pose.cpp`). Ledges, grapples and strikes
run as montages and are told as such. Not yet seen in the game.

## D44 — Another player's hero is placed, not steered (2026-12-31)

Up to build 136 the body of another player's hero walked by itself towards where its player was. It lagged a meter or more at a sprint, ran past a player who
stopped and came back, hung on ground the game's followers can't walk on, and lost the player at jumps (build 135 test). Now its own movement is off, and
it is put on the player's way frame by frame, 0.1 s behind, with the player's speed, gait and way of moving written into it, from which the game's animation
makes the steps (`place` in `explore_own.cpp`). On ropes and walls it also gets the variables of the linked blueprints that make the pose (ABP_Rope_C:
RopeMovementStep and RopeMovementDirection; ABP_Climbing_V2_C: ClimbingState and ClimbingDirection). If they don't stay, the plain animation of D43 is played.
The custom ways of moving are 6 for a wall, 7 for the grapple, 8 for a rope. Not yet seen in the game.

## D45 — Cleanup (2026-12-31, Dan's request, after build 138)

The rule: code that only helped to find something out goes once that is known. A switch goes if all it does is bring back a bug, and stays if what it turns
off isn't proven with two real PCs yet. The way the game plays stays the same. Older entries here and in `PROGRESS.md` still name things that are gone:

- Switches (their default is now the only behaviour): `-e33mirrorrelease`, `-e33locomotioninbattle`, `-e33zonefix`, `-e33setupdraws`, `-e33defeatsync`,
  `-e33defeatabandon`, `-e33waitparry`, `-e33inputguard`, `-e33lockinput`, `-e33draws`, `-e33actiondelay`, `-e33menumap`, `-e33climblook`.
- Logs: `rng_trace` and `rng_trace_hero` (nearly half of a fight's log; what D39 looked for is the engine's own `rand()`, which is set since then),
  `coop_random_object_pick` (never seen once), `coop_pe_trace`, `coop_imc_change`, `coop_defense_ui_state`, `coop_enemy_turn_inputs`, `coop_free_aim_inputs`,
  `coop_hero_components`, `coop_mount_functions`, `ui_version_diag`, `coop_merchant_focus_diag`. The key presses for parry, dodge and shots are still logged.
- Tests: `walk-test.ps1`, `team-menu.ps1`, `own-heroes.ps1 -Moves`, the scenarios `p6_panel*`, `p8_esquie_diag_host`, `p8_esquie_fly_host` and the "before" runs of the
  switches above.

Searches: a status class is taken from a living status, else by its path, and only as a last resort by a search through every object. The hook on every
script call (`gpe_process_event`) looks at the function's name first.

**Look again if**: a parry or a shot from a controller doesn't arrive. The removed input logs told which input context took the button; `game::top_context_for_key`
still does.

---

## D46 — Plates for enemies, armor for heroes: first version (2026-12-31, Dan's design)

**Decision**: the damage of a hit is changed in `ReceiveDamageFromObject`, by the hit's own `FinalDamageMultiplier`, put back right after (`native/sync/armor.cpp`,
numbers in `native/common/armor.hpp` and `balance.txt`).
- Enemies have plates; only Évêque for now, 3. Each blocks 9.5% of every hit, whatever its kind (10 plates: 95%). While one is up, an attack takes at most 20% of
  the health with one plate, down to 5% with ten; that is applied in `ReduceHP`. A Break (the yellow bar) takes one plate off, whoever causes
  it (Dan's idea). Early on Gustave's Overcharge is the only skill that also does, one plate and only with full charges (Dan, 2026-12-31, after the first test); an attack that does both counts once.
  Later skills can join: one entry in `default_breakers()` or a `breaker` line in `balance.txt`; `breakers off` leaves only the Break. Percée goes past plates and limit,
  but only when it cashes in its 10 parries (Virtuose, on a Marked enemy); else plates block it like any hit.
  Of the starting skills only Overcharge can Break (the game's own texts), so with Gustave down a new team takes no plates off until someone learns a skill that can:
  Rockslide, Mayhem with four Stains, Fleuret Fury, Payback, Revenge, or Sciel's Shadow Drop, Doom and Final Path.
- Heroes (**replaced by D76**): a picto that gives Defense also gives armor, half of its Defense plus 2. Against physical hits, armor / (armor + 40% of the hit); no cap, but never worse than the hit in the game (build 158 did a fifth more with early pictos). Defense is taken
  out of physical hits and counts for all the others.
- Switches in the host's `balance.txt`, read when the game starts and sent with each fight: `plates SM_Boss_Eveque = 0` (no plates), `hero_armor off` (heroes as in the
  game), `broken = 0, 25` (no extra physical damage on a broken enemy), `armor off` (all three).
- Plates left and armor are part of what the two PCs compare each turn (`Coop.Plates`, `Coop.Armor`).

**Why**: `IgnoreTargetDefense` was untried and never true in 691 measured hits, while the game's formula for Defense, attack / (attack + 2 x Defense), is measured, so it is
undone by numbers. Plates block every kind of hit, or Lune's elements would pass them by.

**Look again if**: `armor_hit` lines with `ok` false (the game changed the element, or ignored Defense by itself), or `armor_limit_missed` (the way through `ReduceHP` doesn't hold).
Not decided yet: enemies strong against physical or magic, attacks that break a hero's armor, piercing. Heroes' armor and the menus: changed by D76.

**While it is broken** (Dan's idea): until the enemy recovers, its other plates are ignored and physical hits do 20% more; one attack can then take up to 25% of its health
(`broken 20 25`; that limit is a proposal). The physical part counts for every enemy, also without plates; those have no limit. The game itself already
raises damage on a broken enemy by 20%, whatever the kind: Sciel's Focused Foretell in Twilight did 430 on the broken Portier and 358 without the Break (build 140, pictos-host,
turns 15 and 23), and a guide says the same. So physical hits come to 1.2 x 1.2 = 1.44 and all others to 1.2. A Stun that isn't a Break adds nothing (Mayhem, turns 49 and 56).

**Breaks per fight**: the bar is full after damage of `BreakBarHPPercent` of the enemy's health (`DT_jRPG_Enemies`): Évêque and Goblu 30, Sakapatate 50, Lampmaster and the
mirror Renoir 60, Paintress 40, Simon 90, most normal enemies 80 or 120. Basic hits fill it by exactly the health they take, some skills by less. So by damage alone about three
Breaks against Évêque and one against Simon. If plates also slow the bar (`bar_before` and `break_bar` in `armor_hit` show it), they protect themselves.

---

## D47 — The host waits while a player loads the host's game (2026-12-31)

**Seen**: Dan's first prologue with two PCs: "right now the cutscene does not wait for the second player". The logs came later: it was the opening (D49), not the case below.
**Found in the code**: from sending its game until the other PC has loaded it, the host played on alone, and a scene that began in that time was not sent
(`sharing()` is false until the player is in). The slower of two real PCs took 50 s (log of 2026-12-29). In a new game this comes right after the intro.
**Decision**: the host's game is paused during that time, 180 s at most, with "... is loading your game" on the screen (`hold_while_loading_tick`). The same for
any joining and for a game sent again. Not in a fight. Not yet seen in the game.
**Not covered here**: the start of a cutscene and skipping it, see D49.

## D48 — The other player can be seen in the prologue too (2026-12-31)

**Found in the code**: the prologue's team is Gustave alone (`party` in `twopc_prologue.jsonl`), the host's. So both players walk as Gustave, and up to build 150
a player with the same hero as one's own was not shown at all.
**Decision**: the game's own hidden body of the played hero shows the other player then (`explore_own.cpp`). It is hidden in talks and scenes and when it
isn't needed any more. That body exists in Lumière (both logs of that evening). With one hero in the team one player only watches now (D50), so this counts
where two players show the same hero for another reason.

## D49 — Cutscenes start together, and are skipped together (2026-12-31, Dan's choice)

**Seen** (both PCs' logs of Dan's first prologue, 2026-12-31): the opening of the new game began about 25 s earlier on one PC (loaded in 6 s, the other in 32 s).
The fight with Maelle began 25 to 30 s apart: the lines of a talk go on at each player's own pace, so one player answered long before the other saw the question.
**Decision**, for every cutscene in the game and not scene by scene (`explore_together.cpp`, message `Reached`):
- Whoever has a cutscene on the screen first stands still on its first pictures until the others have it too. The end was already shared.
- It is skipped only when everybody who still watches it wants to. Until then the text says who is waited for.
- In a talk the leader's answer waits until everybody sees the question. A fight that comes out of a talk starts from each PC's own talk, with the host's
  start data (`talk_fight` in `duel.cpp`).
- A tutorial card belongs to the player who fights: the one who watches has it too, but it closes by itself and holds nobody up.
**Never stuck**: a player who leaves or loses the connection isn't waited for; nor one who isn't kept by anything (loading, a scene, a menu) for 10 s. At most
300 s for a cutscene and 90 s for a question.
**Seen in the game** (build 154, one PC, `tools/dev/prologue-test.ps1`, the opening): the cutscene stands still with the game's pause and goes on after it, the
game's skip does nothing without its pause flag, and works with it.
**The failed evening** (both logs of 2026-12-31, 12:53): one PC had build 154, the other one from before this decision. It never said that it was at the opening, so
the first one stood at a black picture until the games were closed. Nothing had refused the mix: all our builds were "0.6.35". Therefore:
- The version carries the number of the GitHub build ("0.6.35-b158", `version_name.cpp`), and two different builds are turned away with both numbers on the screen.
- In the opening, a player who is in a cutscene but isn't heard from at any is waited for 15 s, no longer.
- Whoever gets more than 1 s ahead in a cutscene waits until both are level again (`ScenePos`, four times a second): the game's pause used to stop one PC only.
- A skip also asks those who are still loading. While the game stands still, Esc held for 1 s counts as the wish.
- A new game that the host begins while the other game is still starting (opened by an invitation) is followed as soon as that game is at its menu.
- Until its first picture moves, a cutscene counts as at 0 s for the others: the opening took 5 s more on Dan's PC after the wait was over (build 159).
- An agreed skip ends with its own cutscene. In build 158 the second try hit the title that follows the opening within a second.
**The test** (`tools/dev/prologue-test.ps1`): `fakepeer scenes` is the second player in the opening, by the steps in `tools/dev/scenes`. On GitHub two of them play it
against each other in every build. Passed in the game on
Dan's PC with build 161 (all 17 looks, hosting and joining). **Open**: two real PCs, talks and the duel for two, and films that aren't level sequences, which don't wait at
the start.

## D50 — A player without a hero watches (2026-12-31, Dan's choice)

**Decision**: while the whole team belongs to one player (the prologue: Gustave, whom the host can give to either player with F5), the other one only watches.
That player leads for as long as it lasts, the watcher's hero goes exactly where theirs does, frame by frame, and the camera turns behind it unless the mouse is
moved. The watcher starts nothing: no talks, fights, ways out. It ends by itself when the team has a hero for each player (Lune, or Sophie if the game lists her).
**Not done**: a second playable hero in the prologue (Maelle, Sophie); Dan wants to come back to it later. Not yet seen in the game.

## D51 — Plates as bronze slabs, and one card that explains them (2026-12-31, Dan's choice)

**Decision** (`native/ui/plates_ui.cpp`): riveted bronze slabs behind the right end of the boss's health bar, one per plate. They must not look like the game's own
shields, which are silver and sit on the bar. A lost plate cracks in two and falls, its outline stays; during a Break the others hang loose, gray and cracked.
The pictures are drawn by `assets/plates/draw.js`, shipped in the mod's folder (`plates`) and read by the game's `ImportFileAsTexture2D`. If that fails, plain boxes.
**The card**: once per playthrough, on the first turn against the first enemy with plates, on both PCs. The fight waits until everybody has closed it (Space, Enter,
or by itself after 90 s). `plates_card.txt` in the mod's folder keeps the team's level at that time; a fight at a lower level belongs to a new playthrough.
**Seen in the game** (build 158, one PC, Dan's hands and both sides with a stand-in): the pictures load, plates fall and hang loose, they sit right behind the bar,
the card holds the fight and closes with Space. On by default since then; `-e33platesui=0` turns both off. The bar is in the battle screen's `BossOverheadBox`
(a DynamicEntryBox, 500 wide, while the bar is drawn 698 wide), so the measured place stays.

## D53 — Plates in Spring Meadows (2026-12-31, Dan's choice)

**Decision**: the Portier has 2, Évêque, the Chromatic Lancelier and the Chromatic Abbest 3; Lancelier, Abbest, Volester and Mime none (`default_plates`).
The card comes at the first enemy with plates, so now at a Portier.
**The first Portier has none** (`SM_First_Portier`): it is the game's teaching fight, its yellow bar needs ten times its health, so it can't be broken and the card
would promise what doesn't work there. With the game's tutorials off it is `SM_First_Portier_NoTuto` (80%), which has 2. `SM_Portier` is also used in some later areas.
**Évêque in the story had none** (Dan, 2027-01-01): with the game's tutorials on the boss is `SM_Boss_Eveque_ShieldTutorial`, and the rules only knew `SM_Boss_Eveque`, which the tests fight.
The game gives an enemy the name of its row in `DT_jRPG_Enemies`, not that row's `EnemyHardcodedName` (seen with `SM_Boss_EvequeLuneScript`). Such names now count as the usual one (`usual_name`), the
Portiers of other colors (`SM_Portier_AlternativA` to `E`) too. `armor-test.ps1 -Against story` fights the story's Évêque.
**Seen in the game** (build 232, one PC, hands off, in Évêque's own arena): `SM_Boss_Eveque_ShieldTutorial` starts with 3 plates, they are drawn, two full Overcharges took one each (one of them also broke him), the popup came once.
**All story bosses of Act 1** (Dan, 2027-01-01; the numbers are Claude's): Évêque, Goblu, Ultimate Sakapatate and François 3, Lampmaster 4, the Curator at the Manor 2 (both of its entries: `GO_Curator_JumpTutorial`, with
`_NoTuto` while the tutorials are off). **None, on purpose**: Maelle's duel in Lumière (Break bar of ten times her health), the tournament in Gestral Village with Sciel (duels, and most heroes have no skill that takes a
plate off), Renoir on the cliffs (scripted, can't be won). Each of the others has one entry in `DT_jRPG_Enemies`; the same bosses in later areas (`CFH_`, `_ALPHA`, `_CleaTower`, `_Gold`) have none yet.
**Act 1's special bosses and merchants** (Dan, 2027-01-01: "the merchants and special bosses like the chromatic enemies"; the numbers are Claude's). Chromatics 3 by one rule, `chromatic` (`armor::kind_of`, also for Wards: a row
each would make the host's rule text too long); the slow Bruler 4, the three Orphelins 1 each. Bourgeon 3, Hexga 2, Scavenger 3, Glaise as the boss 4, the quests' Bourgeon and Sakapatate 3. Merchants: Noco, Jujubree and Eesda 1,
Jerijeri and Pinabby 2. Two heroes fight a merchant, and the two players may well bring nobody who can Break (the first such skills of Lune, Maelle and Sciel cost 2 to 3 points). A plate that stays up
takes 9.5% off each hit (two: 19%) and makes the fight at least five attacks long (six), so it can always be won. **None**: Petanks (they run away after three or four turns), mimes (hardly take damage until broken anyway),
arena duels, the Chromatic Sakapatates of the later hidden arena, and everything of later areas. Not seen in the game yet.
**The tournament** in Gestral Village, Sciel included, and the hidden arena's same four fighters have 1 plate since build 241 or later: two heroes fight there with the mod, as against a merchant. This replaces the "none" above.
**Act 1's normal enemies** (Dan, 2027-01-01: "we need plates and stuff for the rest of act one normal enemies"; numbers from Claude's list): Bruler 1, Cruler 2, Robust Sakapatate 2, Cultist with two swords 1,
Greatsword Cultist 3, Reaper Cultist (`SC_CultistMage`) 2, Chevalière B 1 and C 3, Jar 2, Glaise 3; the Portier keeps 2. All other normal ones have none. They keep these numbers as helpers in other fights and in the groups on the world map.
**Who really stands in Act 1** (Dan, 2027-01-01: "Check all act one areas"): an area's prefix in an enemy's name doesn't say where it stands. The game's tables don't either, so the list comes from several guides
(`act-1-plates-and-wards.md`). From later areas' files: the Troubadour (Flying Waters), the Orphelins (Yellow Harvest), Pelerin and Benisseur (continent; whether already in Act 1 is unclear, 3 plates to be safe).
The log line `area_enemy` now lists each fight that an area has loaded, on the PC whose enemies are passive, so a playthrough shows it for real.
**The numbers** (Hard, level 3, data test): 696 health, bar full after 278 (40%), so one Break per fight. Two plates hold back 19%, one attack takes 127 at most, 139
with one plate, 174 while broken. Early hits do 50 to 190, so the block is felt a little and the limit mostly by a full Overcharge, which would do about 600.
**Pictures**: in the canvas of the enemy's own health bar, found among the widgets that the enemy or its parts point at, by shape and name; else along with
the bar, else next to the enemy. The log says which (`plates_place`, `plates_bar_parts`).
**Seen in the game** (build 169, one PC, Dan's hands): found in `WidgetComponent.Widget`, a `WBP_Battle_CharacterOverheadState_C`; plates follow the bar, fall on a Break, popup at
the Portier. They were about 6 by 9 pixels on a picture 1280 wide, too small: now as large as at a boss's bar in the bar's own units, which the game draws at about two thirds.

## D52 — Scenery in front of the fight camera: first the right arena, and a note in the log (2026-12-31)

**Seen** (build 158, Dan's fight against Évêque): in some enemy attacks the camera was inside a rock. The same attack on the same hero did it again in another run.
**Found**: every fight of the test scripts ran in the plain arena of Spring Meadows closest to the save, not in the boss's own. The game's attack cameras are made
for the real place. The mod doesn't move them; it opens their angle for a fourth hero, which shows more of the rock, but the rock is in the game's own angle too.
**Decision**: no tuning arena by arena. The test runner puts the hero into the boss's own arena first, if the level has one with its name (`tr_arena`), and in every
fight, real ones too, the log says when scenery stood between the camera and the attacker or half of the heroes (`fight_camera`, `fight_camera_sum`,
`camera_watch.cpp`). Only if that shows it in real arenas: move the blocked camera forward, past the scenery.
**Open**: neither has run in the game yet. Rocks without a collision shape for visibility would not be noticed.
**Crash, builds 165 to 167**: the first Portier fight crashed at its start, twice. By the crash file the look for the enemy's own bar followed a field that held no object. Now only fields made for a UserWidget are read, and every address is checked first (`ue::is_object`; the log says `plates_no_object`). Before the fix: launch option `-e33platesui=0`. Not yet seen working in the game.

## D54 — Heroes change hands during a fight (2026-12-31, Dan's question about the first fight with a second hero)

**Before** (build 161): F5 was closed in fights, and a hero who came in with a fight was the host's until its end.
**Decision**:
1. A hero in the fight who isn't in the team yet goes to the player with the fewest heroes in it, from the fight's start or from the turn after joining it (`fight_owner`).
   What `heroes.txt` says from an older game counts only if it leaves nobody without a hero.
2. F5 opens in fights too and shows who fights. A change counts **from the next turn on**, on both PCs: `Owners.from_turn` goes out before that turn's `TurnStart`, and
   `begin_turn_common` applies it. So whoever plays or defends the running turn goes on with it. The arrow keys aren't taken away from the game there.
3. If somebody fights who isn't in the host's team, the second PC gets the list of who fights (`coop_battle_party_more`).

**Test**: `tools/dev/hero-fight-test.ps1` (one PC, three launches by itself), also tries `SM_EvequeLuneScript*1` to see when Lune comes in. `coop_turn_begin` logs each turn's owners.
**Seen** (build 165, one PC with a stand-in, both sides): 1 and 2 work, 15 turns alike, no correction. `SM_EvequeLuneScript*1` with Gustave alone ran 26 turns without Lune.
**Open**: which fight of the story first has a second hero, and whether that hero comes in midway, isn't known yet. 3 has not run.

## D55 — Frost and freezing (2026-12-31, Dan's design)

**Frost**: an ice hit gives 2, and 1 more for every 8% of the target's maximum health it takes (after plates, armor and the limit per attack). Each frost takes the same
amount of speed from everyone: 5% of an ordinary enemy's speed at the fight's level. At half of its own speed the target is frozen, so a faster one needs more (level 3:
Portier 9, Lancelier 13, Évêque 18). Only the speed lost to frost counts, not the game's own Slow, which Ice Lance brings along (Claude's choice, Dan told). Frost stays until the freeze, the thaw or the end of the fight.
**Frozen**: misses one own turn, 75% less physical damage. A fire skill thaws it: one of the other side that hits it (50% more fire damage for that whole skill), or an ally's,
whoever that is meant for. Burn, counterattacks and basic attacks don't.
**Not thawed**: it comes out by itself, then for three own turns 25% slower, no frost, and 25% more physical and earth damage. On a broken enemy that multiplies with the Break: 1.8 for physical.
**No limit per hit** (Dan, 2027-01-01, same as for Shock: who goes all in may freeze on turn one, it just shouldn't be easy). Before, one hit gave at most 70% of the frost that freezes its target.
By the logs of builds 142 to 194 (Hard, level 3, Lune level 2 in starting gear): Ice Lance does 141 to everyone in Spring Meadows, since all but the Mime are weak to ice. With 1 frost per hit and 1 per 3% that would freeze a Lancelier (21 of 13) and an Abbest (21 of 10) at once. So it is 2 and 1 per 8% now (Claude's choice, not Dan's own):
by calculation 9 for both of them, 13 with 50% more damage; a Portier 4 of 8 (3 of 9 at the health for four heroes), Évêque 2 of 17 as before. Ice skills with many hits gain the most from it. Everything "seen" below is from 1 and 3%.
**How** (`common/frost.hpp`, `sync/frost.cpp`): own counters; the lowered speed is written where the game keeps it (it works it out anew when its own statuses change), the missed turn
is the game's `AddTurnSkip`. The game's own Freeze isn't used, since any damage ends it. Numbers and switches in balance.txt (`frost`, `freeze`, `after_freeze`, `thaw`, `frost off`).
**Seen** (builds 170 and 173, one PC, host's side): all of it, on heroes and enemies, and the mark in front of the health bar.
Build 176 (one PC with a stand-in, both sides): 29 turns with frost, freezing, both thaws and brittle alike on both sides, no correction; still with the old limit of 40% per hit and Slow counting.
Build 189 (host's side): one Ice Lance, 171 of a Portier's 1125 health, gave 6 of its 9 frost (what it gives without the limit too), and with its Slow on top the Portier didn't freeze.
**Fixed after build 268** (2027-01-02): the ice look gave a thawed body a wrong animation speed back (`GlobalAnimRateScale` is a float and was read as a double), so it stayed in one pose and its next attack never ended, which stopped the fight. In every build with the ice look
(from about 183 on); no earlier log has an enemy that attacks after a thaw. Seen on build 275: after a thaw by fire the Évêque attacked and ended its turn as before the freeze (one PC, host's side).
**Open**: two real PCs. The mark is text, Dan wants it like the game's Burn stacks once the math is settled. A frozen hero can still parry and dodge.

## D56 — Sciel in Twilight: stacking bleed, half of the plates, and a matching card (2026-12-31, Dan's design)

**Bleed**: in Twilight a skill of Sciel's leaves one stack for each Sun and Moon card that went into it (dark magic on several enemies and the card skills half as many, rounded up).
Each stack counts by itself: 10% of what that skill took from the enemy in all, spread over three of its own turns, past plates and the limit per attack. At most 12 on one enemy; over that, the weakest go.
Full: Twilight Slash, Plentiful Harvest, Delaying Slash, Sealed Fate, Phantom Blade, Spectral Sweep, Twilight Dance. Half: Bad Omen, Dark Wave, Firing Shadow, Our Sacrifice, Shadow Bringer, Focused Foretell,
Marking Card, Searing Bond, Card Weaver, Dark Absorption, Doom, Final Path. None: the support skills, basic attacks, counterattacks.
**Using it up** (Twilight only, no new bleed from these two): Harvest heals every living hero by 5% per stack, 30% at most, raises one fallen hero with 4 stacks and all with 8, at 30% health. End Slice deals double
the damage that was left. Both at the end of Sciel's turn. The numbers are a starting point that Dan hasn't confirmed.
**Plates**: against Sciel's own hits in Twilight only half of them count, for the block and for the limit per attack (which can so go a little above the one for a single plate). Not for the other heroes.
**The card** from Overcharge and Shatter: the kind Sciel holds more of; as many of each, or none: Sun. In Twilight none, since the game seemed not to count cards given then (logs of 2026-12-30).
From the end of Twilight to Sciel's next skill the card waits (`hs_card_owed`): added there, it left the game's card counter stuck, so that Sciel's skills gave no more cards and Twilight never came again
(gift on turn 35, build 95; cards from the test on turn 18, build 184; seen both times until the log ended). Every build before this one has that fault, with the matching card as with the earlier missing one.
**How** (`common/bleed.hpp`, `sync/bleed.cpp`): own counters like frost. Burn keeps every application as its own status; bleed does the same with its own list, because the game has no status of its own for it.
The damage goes through the game's `ReceiveDamage` with multiplier 0 and a fixed number, as Burn's does, at the end of the enemy's turn, before the game looks who has died. Numbers in balance.txt (`bleed`, `bleeds`, `harvest`, `end_slice`, `twilight_plates`, `bleed off`).
**Shown**: `BLEED 4` in front of the enemy's health bar (`plates_ui.cpp`), below the frost mark when there are both.
**Twilight's length** (logs of 2026-12-30): two of Sciel's own turns, so a slash and then Harvest fit. In build 177 it was gone after the first one: Twilight Slash was Sciel's first skill of the fight there, with cards given by the test, which doesn't happen in real play. Most likely the game's first card list of a fight (all zeros) ended it.
What counts for bleed is the Twilight that the skill began in.
**Seen** (build 177, one PC, host's side, Portier): Twilight Slash took 195, left 4 stacks of 6.5 a turn, `BLEED 4` stood at the health bar, the enemy lost 26 at the end of each of its three turns, half plates counted. The number that the game
showed in the air was wrong, 129: 26 and Sciel's attack of 103, most likely since `BypassModifiers` also skips the multiplier 0. 
Build 184 (both sides, 23 turns alike, no correction): Overcharge's card, Harvest (6 stacks: 30% healed, Maelle raised), Twilight over two turns. Without `BypassModifiers` and with both multipliers at 0 the game made 0 of
the whole bleed, and the enemy lost nothing. Now the health is set to the bleed itself in `ReduceHP`, whatever the game makes of it (`bleed_changed` tells when that differs).
Build 186 (both sides, 19 turns alike, no correction): with `BypassModifiers`, the attack at 0 and the multiplier at 1 the game's own number is the bleed (47 of 47); End Slice dealt 187, double the 93.6 that were left, at once; a second Twilight came.
End Slice was followed by another turn of Sciel's both times, so the card didn't have to wait there.
The waiting card, build 186 (host's side, 20 turns): Overcharge broke the enemy after Twilight, the card waited, Sciel's next skill gave its own card, the waiting one followed, and Twilight came again three turns later.
In that test the enemy stood at five times its real maximum health; the game puts such health back to the maximum when bleed hits, so the health lost there says nothing about bleed.
**Open**: no icon at the health bar yet, and two real PCs.

## D57 — Talks that go into a fight: one player turns the pages (2026-12-31, Dan: "there are plenty of fights that start from talking")

**Seen** (build 165, two PCs, the duel with Maelle, both logs): the watching host's game froze in turn 1. The mod closed the third tutorial card with `DeactivateWidget`, which takes
the card away but skips the game's own "card closed" code, so the game stayed paused. The other side waited 15 s for it in each of Maelle's turns, won alone, and then waited
for the host's fight, which never ended. In the talk before it F did nothing for the host: the mod gave `IMC_UI_Exploration` back when the talk began, in front of the
talk's own keys (that this swallowed F is a conclusion). The lines ran at each player's own pace, 22 s apart at the question.
**Decision**:
1. A watching player's card is closed by the key press that a player uses (`game::close_card_key`), half a second after the other player has finished reading. Space closes most cards; the
   "Dodge" card in the middle of an enemy's attack closes only with the dodge key, so after Space come the keys that the game has for dodge, parry and the other defenses.
   The watching player's own dodge that may follow isn't counted (`coop_stray_defense`).
2. In every talk the leader turns the pages (`Reached` with `Line`): who is behind goes on by the game's own `OnNextClicked`, who is ahead (auto-play) waits. The follower's keys for the talk are off
   meanwhile, and the screen says who turns the pages. Auto-play therefore only counts for the leader. If the pages don't turn after 25 tries, the follower's own keys work again.
3. A fight that a talk starts waits up to 30 s for the other player while they are still in the talk (`talk_fight`).
4. Safety net: when the player who has all heroes has finished the fight, the other PC's copy is closed after 15 s (`force_end_tick`, before only for the joining PC).

**Test**: `tools/dev/talk-fight-test.ps1` (one PC, four launches by itself, with the save of that evening). **Seen** (build 178, stand-in as the leader): `OnNextClicked` turns the page every time. But the talk stood still before Maelle's question: `PlayNextDialogueLine` runs twice for each line, so the
count was off, the mod took the host for being ahead and held its game, and a held game never gets to the next line. Now a line counts when it is shown
(`TryStartTimerToWaitToAutoSkipLines`), only a line that stands there is held, and nobody is held once the leader is at the question.
Build 180: the talk, the question and the duel (8 turns) ran to the end, no safety net needed. But the "Dodge" card in each of Maelle's turns stayed until Dan pressed Q
(5 to 45 s), since the mod only pressed Space; the test now reports a slow card.
Build 183: hosting, watching and playing both ran to the end by themselves (9 and 17 turns, 15 and 26 cards, none open longer than 4.8 s; Space and Q closed them all).
Joining and watching went the same way (17 turns as the leader had them, 27 cards, 2.9 s at most, no correction), and so did Maelle's other answer (8 turns, without the tutorial).
**Open**: a joining player who leads, which only two games can show; talks with merchants and in arenas use
the same code but aren't in the test; two real PCs.

## D58 — The look of frost, frozen, brittle and bleed (2026-12-31, Dan approved the picture)

**Icons** (`assets/plates/icon_*.png`, drawn by `draw.js`): our own, with the number on them, in front of the enemy's health bar instead of the words; bleed's stands beside frost's. A hero's is at the
portrait. Without the pictures the words come back.
**Icons seen** (build 189, one PC, host's side): frost with its count, frozen and brittle at a Portier's own bar, readable. At the portraits they lay behind the portrait's dark background (they were put into the canvas without a draw order); since build 193 in front, seen there as frozen and brittle. Bleed's drop hasn't been on screen yet.
**Frozen body** (`ui/frozen_look.cpp`), heroes and enemies: it stands still and wears a look made of the game's own assets (Dan: use and change those). A look has one or more parts: another
surface in place of its own (`skin`), a see-through one over it (`surface`), its own in blue (`own`), effects, pieces of ice at the feet.
Animations that run once (being hit, parrying, dying) still play, so that no turn waits for one that is stopped.
**Limits**: the mod alone can't bring surfaces, 3D ice or particles of its own, that takes a file made with Unreal's editor. A surface must be marked for moving meshes, or a finished game shows its
gray grid. Names of everything in the game: `tools/dev/list-game-files.ps1`. The icy enemies of Monoco's mountain (`MI_IceDanseuse`, `MI_IceStalact_*`) wear surfaces that should fit bodies.
**Trial** (build 189, 2026-12-31): 17 of 24 looks fitted, no crash, the own surfaces came back. Dan picked `MI_Ice_Eveque_Alpha` in place of the body's surface for frozen (`kFrozen`), and wants the
"ice sparks" (`FX_PermeateIce`) while there is only frost (`kFrost`), which replaces "no effect for frost". None of the game's see-through ices is marked for moving meshes.
**Open**: the two looks in a normal fight (`frost-test.ps1 -Stages ice`), on two PCs. Not in the two-PC install (build 183).

## D59 — The victory screen closes once the other player needs this one (2026-12-31, Dan: "I dont want to keep the second player from seeing the victory screen")

**Found in the code** (build 194): the screen stays until its player presses a key, and the game counts as in a fight for that long. If the other player went on meanwhile:
- a fight: the joining PC took the old fight for the new one ("already engaged") and the new one never began there; a host on the screen refused the fight that the other player had run into;
- a cutscene or talk: dropped after 15 s, so never seen; the other player waited 10 s at its start;
- another area: put off until the screen was closed, however long that took;
- the other player's pause menu also stopped the game behind the screen.
**Decision** (`sync/victory.cpp`, timing in `common/victory.hpp`), for either player:
1. Nobody is hurried while nobody needs them. Walking around, chests and menus of the other player don't count.
2. Needed: the other player starts a fight, a cutscene or a talk, goes on in the talk that the fight came from, leaves the area, or has waited 20 s to join. Then a line says so, and the screen
   closes: after 6 s on the screen in all, at least 1.5 s after the line. The 6 s are for scenes that follow a fight at once; they stay under the 10 s that a scene waits for somebody.
3. It is closed with `OnVictoryScreenClosedFlow`, as the button does; a talk goes on right after it (build 183). If that fails, Space, four tries in all. The game's pause menu on top of it stays the player's own to close.
4. For 2.5 s after it, the mod starts no scene or change of area here: the game may start the same one by itself. A fight that the other player ran into while the host was on the screen starts as soon as
   the host is back in the level.
**Test**: `tools/dev/talk-fight-test.ps1 -Stages victory` (one PC, one launch). **First run** (build 198, `chain`): all nine scenes came and nobody waited after one, but three times the game stood 45 s at a first picture for somebody who was there all along: their "reached" was forgotten with the end
of the scene before. Whoever says right now that they are in the scene is there. The stand-in brought that order about, a real second PC tells it in the right one. The test said OK all the same and now looks at those waits too. The finished film also ran on during the wait, since it opens a moment after the scene's first picture; the mod now looks for it up to four times.
Sophie's scene and the festival never had a place, as they seem not to count from 0; they are now found by their file. **Second run** (build 199): nobody waited in vain, the film stood still for 4.3 s, Sophie's scene has a place. The festival and MCS_Alone count from below 0, which the mod took for unknown; changed after build 199. **Open**: two real PCs, the stages `lost`, `victory` and `whole`; two real PCs.

## D60 — One cutscene leads to the next, for both (2026-12-31, Dan: "we had skipped a cutscene which leads to another cutscene", "I am sick and tired of seeing this")
**Seen** (both PCs' logs, build 194): both skipped the first part of the Gommage. The host looked at the game in the 0.1 s between its end and the second part, saw "no scene here, the other player is in one", and
stopped the game at once (the barrier of D20). A stopped game never gets to its next scene: 279 s of a black picture, while the joining PC watched the second part, until Dan closed the game. The other PC's gap was as short, only nobody
looked in it. The same evening, smaller: the host stood 11 s at the start of the first part, since the end of the talk before it was told under the cutscene's name; a talk whose leader took 225 s for one line ran on in jerks
on the other PC, which then waited 21 s at its end; the duel ended 5 s later there, 2 s for each card that the reader had closed already. The opening, Sophie's scene (watched to its end), all seven
questions and all six fights were together.
**Decision** (`common/scene_wait.hpp`, tested without the game; `scene_wait_tick` in `sync/explore_together.cpp`), for every scene and talk, not one by one:
1. Each PC keeps which scenes began here and which one every other player is in. A game waits only for somebody who is still in **the scene that is through here**, never for one that it hasn't had.
2. It waits only after 2.5 s without a scene, a talk or a transition, so the game's own next scene always begins. It ends after 30 s, once and for good for that scene (only the opening of a new game keeps its
   600 s, for a PC that loads). A transition or a scene ends it at once.
3. Somebody is in a scene that never began here: the game gets 4 s to come to it by itself, then the mod starts it, by its zone, its person or its game action, up to three tries. If nothing helps, the game goes on
   and a line says what the other player is doing.
4. For 3, whoever begins a cutscene tells the game action in the game's files that it came from. Up to build 194 it was the running instance, whose name exists on one PC only. Also without the lead.
5. Waits at the first picture end after 45 s (the opening: 300 s), a wait for somebody who stopped the picture after 300 s, and then not again for that scene.
6. A change of area that a cutscene ends in doesn't tear the other PC out of that cutscene.
7. Finished films (names with PreRender) are ordinary sequences to the mod: they fire the same events and have a position. Their media player is stopped along with the game.
**Test**: `talk-fight-test.ps1 -Stages chain,lost` (one PC, skipped), `whole` (watched, 20 minutes). **First run** (build 198, `chain`): all nine scenes came and nobody waited after one, but three times the game stood 45 s at a first picture for somebody who was there all along: their "reached" was forgotten with the end
of the scene before. Whoever says right now that they are in the scene is there. The stand-in brought that order about, a real second PC tells it in the right one. The test said OK all the same and now looks at those waits too. The finished film also ran on during the wait, since it opens a moment after the scene's first picture; the mod now looks for it up to four times.
Sophie's scene and the festival never had a place, as they seem not to count from 0; they are now found by their file. **Second run** (build 199): nobody waited in vain, the film stood still for 4.3 s, Sophie's scene has a place. The festival and MCS_Alone count from below 0, which the mod took for unknown; changed after build 199. **Open**: two real PCs, the stages `lost`, `victory` and `whole`; a one-PC test can't show two real games that load at different speeds.
**First evening on two PCs** (build 199, both logs): everything was together up to the film before the beach. The host paused it, so the mod stopped the film on the joining PC; both skipped, and the mod started it again in the moment
in which the game threw it away for the next area. That PC crashed 2 s later in the graphics thread (D3D12Core.dll, Windows' video decoder on the stack). Most likely the cause, not proven: the host, whose film the mod hadn't touched, went on
without trouble. Since then a film that is skipped or through stays stopped. The host then stood 45 s on black at the beach and 58 s on its skip: the crashed game went on saying "busy" for 2 minutes, as long as its error message was open. Since then it falls silent once such a message is there, which ends every wait after 15 s. Test: stage `film`, three times in one launch, the third time the stand-in is gone before its skip; then the game sits behind a message box of its own. Not shown there: the crash itself, which one PC may never have, and a real crash message.

## D61 — An object that the game has thrown away is never used (2026-12-31, Dan: "just figure out the crash and a fix so it does not happen again")
**Seen** (build 199, the host's crash file and log): a cutscene in Spring Meadows (LuminizerIntro) left the game with a new body for Lune. It destroys the old one at once but throws it away only with its next clean-up, here 14 s
after the scene. Until then the old one still turned up in every list of bodies, so the mod went on steering it (it never moved from its place, 91 m away) and hid the new one: Lune was invisible. Then the clean-up came,
and the mod asked the old body where it is. The address in the crash is the one stored for Lune's body, and the call is the first one the mod makes for a body in each frame. That the scene itself destroyed it isn't in the log; everything else is.
**Decision**:
1. Every body is checked in every frame (`ue::Kept`): the same object, not destroyed. If not, it is let go before anything uses it, and the new one is looked for at once.
2. Lists of objects (`ue::find_all_of`, `ue::first_of`) leave out what the game has destroyed. The whole mod uses these now: about 30 places had the same gap.
3. A body that stays more than 3 m from where it is put for half a second is given up, whatever the reason, and another one is taken.
4. The mind of a body (its brain) isn't stored any more but asked for each time.
5. The net under all of it: each call, each read of a field and each name first looks whether the object is still one (`ue::live`). If not, nothing is called and the log says `ue_gone_object` once for each place. It can't tell
   when another object has that address by now; for that there is `Kept`. Fields of the mod that are only good for one frame or one fight don't use it.
6. In a cutscene no body is taken over.
**Test**: `talk-fight-test.ps1 -Stages film,body`: Lune's body is destroyed and thrown away three times, the old address is used on purpose, and then that cutscene runs. Not shown by it: that the cutscene, when skipped, makes the game replace the body, and two real PCs.
**First run** (build 203, one PC): the film was skipped out of a wait three times and the next area came each time, without a crash. Lune's body was let go in the frame after it was destroyed, and the call on the old address was refused. The game made no new body by itself and not when asked either (`SpawnAllCompanions`, three times), so the other two rounds had nothing to destroy; the cutscene brought a new one, which was taken at once. The mod's time per frame didn't rise (0.77 ms with her body, 0.86 in the session on build 199). **Open**: a cutscene that replaces a body which is there, the joining side at the film, two real PCs. If the game ever destroys a body and makes none, her hero stays away until the next scene, fight or loading.
**Another crash, while closing the game** (the second PC, build 199, 21:38:46, two crash files): 2 s after the last frame, UE4SS had already noted the end of its loop, Steam's own library crashed twice, once called by the mod. The mod's "busy" thread runs on when the game stands still, and it was most likely still sending through Steam while Steam was being shut down. It now stops once the game's window is gone. Nothing was lost by it but the error message at the end. Not seen in the game yet; D61's checks don't cover it.

## D62 — Shock and Overloaded, and Critical Burn (2027-01-01, Dan: "only on crits does a shock stack get applied", "I need the stack to scale like the frost stack", "if someone truly wants to go full ham on this they should be able to do it on turn one")
Heroes and enemies follow the same rules. The numbers are first guesses and stand in `balance.txt` (`shock`, `overload`, `shock off`).
1. **Shock** comes from critical lightning hits only: 1 stack, and 1 more for every 3 % of its health that the hit takes. Every critical hit counts, also of skills that hit at random. It ends after the target's own next turn.
2. While somebody is shocked, a share of each hit on them, whatever the element, **jumps** to the living ones right next to them: 50 % at full stacks, in proportion below (since D79 from 25 to 60 %). What jumps can't jump on, shock, be critical or be parried. The neighbor's plates and its limit per attack count. Nothing jumps from attacks that hit the whole side, from Burn and bleed, or from effects that strike in somebody else's turn.
3. **Conductive Shock** lasts three turns: Electrify and Thunderfall spend a Lightning Stain (or a second Light one) on top of their Fire Stain, at the end of the turn, and only if their shock is still on somebody then (2027-01-01: a Thunderfall without a critical hit used it up for nothing); Mayhem with four Lightning Stains gives it too.
4. **Overloaded**: an enemy takes a third of its Break bar's percent of health in stacks (Évêque 10, Portier 13, Lampmaster 20, Simon 30), a hero 13. (Since D79 fewer.) The stacks are gone, and for three turns every element does 25 % more, physical hits don't, no new shock comes, and it has Rush. No limit per skill and none that grows (Dan took both out).
**The Break bar is the game's own** (`DT_jRPG_Enemies`), read once. Changing it *there* would change shock too; a shorter bar belongs in the fight's own numbers. Small enemies have bars of 120 to 160 % of their health, the first Portier and some bosses 1000 %: no measure for this, so those take 13, bosses 30.
**Critical Burn** (picto): 25 % more critical damage on a burning enemy instead of 25 % more critical chance, as a nerf, since many skills play off critical hits now. Immolation's own +25 % chance stays.
**Shared with bleed**: damage that is a fixed number and no hit is now in `sync/fixed_hit.cpp`.
**Test**: `tools/dev/shock-test.ps1`, one short fight. Not seen in the game yet: all of it, above all how the second Stain is spent (`hs_second_stain`) and whether the picto's chance is really taken off (`pi_burn_chance`).
**First run** (build 210): a fight without enemies, because the script asked for `SM_Portier*3`, which the game doesn't have; nothing of shock was tested. Only the picto's new text was seen to be put in. The dry run now checks the lineup against `native/common/lineups.hpp`.
**Second run** (build 210, Portier, Lancelier, Volester at level 6): Seen in the game: shock from critical lightning hits only, the jump to both neighbors with the exact amount (the Portier's plates took 34 down to 28), shock over after the target's own turn, the icon and its count, Overloaded for three turns with Rush and 25 % more lightning and fire, no new shock meanwhile, Critical Burn (a critical hit did 1.87 times a normal one on a burning target, 1.5 times otherwise; its chance stayed 0). The second Stain was spent and left the screen too. Level 4 Lune's plain Electrify gives a Portier 1 stack per critical hit.
**Found there**: a jump used up a sure critical hit (Offensive Switch's, too), fixed. Electrify's text was a line too long for its box, shortened. A Volester in the air dodges skills, so it got no shock on Conductive Shock's turn, but what jumps does reach it. **Open**: Conductive Shock (`shock-test.ps1 -Stage long`), shock on heroes, the joining side, two real PCs.
**Third run** (build 212, the same enemies, `-Stage long`): Conductive Shock from Electrify works: three turns on the Portier, 12 % of later fire hits jumps to both neighbors, gone after its third own turn.

**Gustave** (2027-01-01, Dan: "he makes whatever shock there is on an enemy conductive at max stacks with overcharge. he wont add stacks"): an Overcharge with full Charges that hurts a shocked enemy makes the shock there conductive, three turns again also when it already was, with as many stacks as before. Without shock it does nothing more. None of his critical lightning hits add shock, whichever skill it is. The Overcharge itself already jumps in the usual share. Test: `shock-test.ps1 -Stage gustave`. Seen in the game on build 216: 12 stacks stayed 12 and lasted three turns, 46 % of every hit jumped to both neighbors, Overcharge on a Portier without shock did nothing more.

## D63 — Spring Meadows enemies gain something when their attack lands (2027-01-01, Dan: "so you get punished for sucking", "that is the bare basics they get now")
Longer fights only for those who miss their parries. A hit that is parried, dodged, jumped over or taken by a shield doesn't land. The numbers stand in `balance.txt` (`landed = 3, 1, 1, 25, 20`, `landed off`).
| Enemy | Attack | Effect |
|---|---|---|
| Portier | slam on everybody | Shell: 1 turn for one hero hit, 2 for some, 3 for all it was aimed at |
| Portier | attack on one hero, all of it | 1 shield for each of its allies |
| Lancelier | slow attack | takes 1 AP |
| Volester | any | heals itself by a quarter of the health it took (half up to build 214) |
| Abbest | strike from close by, all of it | heals the ally that is worst off by 20 % |
| Abbest | shot | a Ward for an ally, **once Wards exist** |
| Évêque | ground attack | a Ward for itself, **once Wards exist** |
**Whole families**: all variants, Chromatic, gold, alternative and Monolith, in every area, by the name in their class. An extra for a variant is one more row in `rules()` (`native/common/landed.hpp`).
**Left out**: `SM_First_Portier`, the story's teaching fight, as with its plates (D53). Helpers beside a Petank keep their own effect (Slow or Powerless).
**Real attacks** (`coop_enemy_hit` in the logs up to 2026-12-31, about 350 attacks): the Portier has only the slam and a single jump attack, no melee combo; the Abbest strikes once, not twice. The files of both exist,
so the effects sit on the attack on one hero, whatever its number of hits. Of the variants only the Chromatic Lancelier was seen attacking (`SlowHitNoCounter`, then `Effect_FastHit`).
**When**: AP at the hit, all else as the next turn begins (`StartCharacterTurn`): the Lampmaster's and the Sakapatates' hits come 2 to 4 s after their own `OnTurnEnded`, and by then the game has taken a turn off the attacker's statuses.
**Test**: `tools/dev/landed-test.ps1`, one short fight, every hero takes every hit.
**First run** (build 211, one PC, level 4, heroes still dodged part of the hits): all five effects came and matched their numbers: Shell 3 times, a shield for each ally once, 1 AP twice, the Volester's healing 7 times, the Abbest's once (20 %); none of the 15 dodged attacks gave anything. Two landed shots of the Abbest wait for Wards.
**Found there**: Shell lasted one turn longer than meant (4 and 2 instead of 3 and 1), because the game adds a turn when it puts a status on; fixed. A Volester has only 96 health there and a landed hit does 146, so half of it healed it from half to full every time; a quarter since then, about 36.
**Both sides** (build 217, `-Stage sync`, one PC with a stand-in as the other player): 40 turns compared, no difference and nothing to correct, all five effects among them, Shell with 3 turns and then 2. **Open**: the Évêque, the variants, two real PCs.

## D64 — The look of shock and Overloaded on the body (2027-01-01, Dan: "exactly like we did with frost and frozen", "can look at burn as a good refrence...but obviously a lightning effect instead")
`ui/frozen_look.cpp` now keeps two layers per body, ice and lightning, which come and go by themselves, so that a target can have frost and shock at once. Where both would change the surface, ice wins; effects of both stay. Only frozen stops the animations.
**New sort of effect** (`spread`): five of them all over the body, each at another place whenever it starts again, so that it clings to the whole body as Burn does.
**Trial**: `shock-test.ps1 -Stage look` shows 19 looks made of the game's own lightning, for Dan to pick one for shock (`kShock`) and one for Overloaded (`kOverloaded`). A state without a pick shows nothing in a normal fight.
**First run** (build 220): 1 to 11 came on all four bodies, then a crash on the way to 12: recoloring an effect read all of its `ExposedParameters`, whose `Owner` is a weak reference, an index and a serial number (0x0001A761 and 0x69F6 in the dump). `reflect::flatten` took every sort of reference for an address. Now only real ones (`FObjectProperty`), and the recoloring reads just the list of names (`knobs`). What an effect lets us change goes into the log of a trial (`look_effect`); one without a color there keeps the game's. Dan liked look 1, `FX_PermeateLightning`, now `kShock`. It spreads over the whole body by itself but looks thin on a Portier, so a large body gets up to four of it (`more`).
**Second run** (build 221, looks 12 to 19): no crash. Dan liked 17 and 19 a lot. **Overloaded** (`kOverloaded`): 19, `MI_Eveque_Metal_Lightning_Alpha` over the whole body with four sets of the sparks, and one burst (`FX_ExplosionLightning`, `once`) as it happens. **Conductive Shock** (`kConductive`): 17, the outline of `M_MimeFXOverlay` with four sets, so that one sees who holds the longer shock. Dan confirmed the three ("send it", 2027-01-01); the burst is Claude's idea, told to Dan. **Found there**: the bounds of an actor count its weapon and its effects, so effects at the middle stood beside the body and heroes got four times the sparks; sizes now come from the capsule, and a hero always gets one.
**Third run** (build 224): the three looks come and go by the real rules, no crash. The recoloring found no names, because the list belongs to the structure that `ExposedParameters` comes from. Effects stand in the middle of a hero now, but every enemy has a person's capsule (34 x 88), so a Portier got one set of sparks; sizes of enemies now come from their main mesh. The metal of Overloaded is hard to see on a Volester far away in the dark: a brighter one (`MI_Eveque_Wood_Lightning_Alpha`) is look 23 of the next fight.
**Fourth run** (build 225, 20 to 23): no crash, the looks come and go by the rules on all bodies, recoloring works (`User.Maximum_Color`, `User.Minimum_Color`). Dan: "yellow for now". On a Portier the dark metal (22) only looks burnt and the bright one (23) is clear at once: `kOverloaded` is 23 (Dan: "we will run the recommended for now"). Its sparks were specks even in four sets, so a large enemy now gets larger ones (`User.Size`) and more (`User.SpawnRate`), from the effect's own numbers, by its height (`look_larger`).
**Fifth run** (build 226): no crash, larger sparks clearly visible on a Portier and a Lancelier (up to 2.9 times the size, twice the rate), the bright metal from the Overload to its end, everything off afterwards. Dan: "it might be a bit much but it works for now". All runs were on one PC, the host's side: the joining side and two real PCs are not seen yet.

## D65 — The heroes' skill texts say all that the mod adds (2027-01-01, Dan: "we really need to update all the descriptions. at least for lune so my wife can plan around all the new cool changes")
**Decision**: 23 of Lune's 25 skills have a text of their own (`common/hero_texts.hpp`), in place of the game's words with a sentence added. Only Revitalization and Tree of Life keep the game's: the mod changes nothing there.
New in them: Frost on ice skills, thawing and 50 % more damage on fire skills, 25 % more on Brittle targets for earth skills, Shock on lightning critical hits and the second Stain for Conductive Shock, the plate that a Break takes off.
Lines about frost, shock and plates go away when `balance.txt` turns those off, and their numbers come from there.
**Why whole texts**: the box in a fight holds six lines, and Immolation already ran over it. Lengths were worked out with a similar font, set so that it breaks the lines of Electrify, Thunderfall and Immolation where the pictures of build 212 do. All English texts come to six at most; in French Mayhem comes to seven.
**Limits**: in a game in another language these texts are English, as Mayhem's was before. Not seen in the game yet. Typhoon, Storm Caller and Fire Rage act outside Lune's own skill turn: that their damage gives frost and shock, or thaws, is read from the code only.
**Gustave, Maelle and Sciel** (same day): 39 of their skills have whole texts in the same file, in English; a French game keeps its own words with our sentences added. New in them: thawing on fire skills, 25 % more on Brittle targets for skills that the game
calls Physical, Shock on Gustave's Memory, the plate that a Break takes off, Overcharge's own plate, Percée going past plates, and which of Sciel's skills are Sun (allies' skills add Foretell and heal) or Moon (they use it up for 20 % more damage).
The others were right already, so are the ten changed pictos. Skills with the weapon's element say nothing about frost, fire or shock, since that depends on the weapon. All fit six lines by the same measure.

## D66 — Nobody starts a fight without a hero (2027-01-01, first session on two real PCs with build 226)
**What happened**: before the first Portier, Gustave was alone in the team and the host gave that hero to the second player with F5. Lune was noted as that player's too. Lune joins the team in the scene
right before the fight, which began 0.2 s after it, so `host_heroes_tick`, which looks once a second and not in fights, came too late. `fight_owner` leaves the heroes of the team alone. The second player had both for all 8 turns.
**Decision**: as a fight begins, the host looks once more (`share_fight_heroes`): while a player has no hero and another has two or more, one of those changes hands, the last one in the team's order. The hero
last given away with F5 stays where it was put, unless there is no other. The look outside fights chooses the same way now. Nothing changes while both have a hero, and F5 during a fight still does what it says.
**Limit**: a player who gives all heroes away on purpose gets one back at the next fight.
**Test**: `tools/dev/hero-fight-test.ps1 -Stages late`, one launch, six turns, this very case. Log: `coop_hero_shared`. Not seen in the game yet.

## D67 — A rest at an expedition flag counts for both (2027-01-01)
**Seen**: in the session on build 226 a rest healed the heroes and gave the healing item back on the PC of the player who rested. Only the item went to the other PC by itself; the health came along up to 39 s later with a hero's build.
The mod knows nothing about a rest, and doesn't compare `TransientBattledEnemies`, so enemies that came back on one PC only would go unnoticed.
**Decision**: a rest by either player heals all heroes and refills the healing items on both PCs, and the area is reset on both: beaten enemies come back as in the game alone,
those that never come back (bosses, one-time fights) stay gone. A player who is in a fight, a scene or a menu at that moment gets it right afterwards.
**What a rest is** (Dan's rest by hand on build 231, one PC): `AC_jRPG_InventoryManager_C:RefillConsumables`, `BP_jRPG_GI_Custom_C:ResetStateByRestPointUsed` (empties `TransientBattledEnemies` and the
saved places of the enemies, and every enemy of the loaded area looks up its state again), and 0.7 s later `AC_jRPG_CharactersManager_C:FullHealAllCharacters`. None takes a parameter. `BattledEnemies`, which holds the
one-time fights, stays as it is.
**How**: when the game resets the area, the part `rest` goes to the others in an `EconomyDelta` (`builds::on_rest`), and their mod calls the same three functions (`rest_tick`). Items and health wait for the end of a
fight or a loading screen, the area also for the end of a talk or a cutscene; an open menu is no reason to wait. The refilled items themselves are not sent, or they would come twice. A note says who rested.
**Limit**: a fight that begins within the same moment as the rest can leave its enemy on one of the two PCs only.
**Test**: `tools/dev/rest-test.ps1`, one launch by itself, both directions on the host's side and a rest during a fight. Log: `coop_rest_local`, `coop_rest_team`, `coop_rest_area`. Not seen in the game yet, nor between two
real PCs. The first version of that script said BAD about the healing items by mistake: it healed without using one up, so nothing was missing.

## D68 — Faults of the first whole area on two real PCs (2027-01-01, Spring Meadows, build 228)
**Seen**: 18 fights, 209 turns, no crash, every turn alike after small repairs. Four things went wrong besides the rest (D67):
1. The second player opened the pictos and character pages first. The game noted those tutorials as flags on that PC alone, the repair can't take a flag back, so that PC loaded the host's save again.
2. A chest opened by the second player in the very frame of the economy reading was opened on the host as well as sent as an item: the host had it twice, and the repair then gave it to the other PC too.
3. `HealParty` heals but doesn't take the item, the game's menu does. The replay on the other PC therefore kept it until the repair, about 30 s later.
4. The Volester's tutorial fight starts from a scene, on both PCs by itself. The second player's reached its first turn 0.15 s before the host's `BattleStart` and chose another target.
**Decision**: 1. flags with "Tutorial" in their name are left out of the comparison, the leader's are still mirrored. 2. an event up to 0.25 s before the last reading counts as after it. 3. after 4 s without the item being
taken, the mod takes it. 4. the host sends the early notice with the seed for every fight that starts by itself, as for enemies of the map; the second player waits for the host at the first turn.
**Limit**: a fight from a scene doesn't wait for the host's pictos at the start, as that would freeze the image for about 2 s; the first turn checks them.
**Open**: the gold markers beside Upgrade Attributes and Learn Skills stay on with all points spent. `coop_unspent_points` now logs each hero's points when a menu opens and closes.
**Test**: none of this seen in the game yet. Log: `coop_battle_notice` with "scene", `coop_setup_late_notice`, `coop_item_use_settled`.

## D69 — Wards: enemies' shield against frost and Shock (2027-01-01, Dan: "something like plates that shields an enemy from taking those kind of thresholds unless they are removed first", "I like the look. go for it.")
**Rules**: while a Ward is up, its owner takes no frost and no shock. Damage of any element wears it down and hurts as usual; physical hits don't touch it, and bleed ignores it. Each hit of a skill counts by itself, and what is more than a Ward can take
goes on to the next one. The hit that breaks the last Ward gives no frost or shock yet, the next one does. Gone for the fight; a boss gets one back once it comes out of a freeze (also by a thaw) and once Overloaded is over, never more than it began with.
**Numbers** (`common/ward.hpp`, `balance.txt`: `wards <enemy> = 1`, `ward = 35, 1`, `wards off`): a Ward takes 35 % of an ordinary enemy's health at the fight's level on Hard (level 3: 81, 8: 273, 12: 507, 16: 845, 19: about 1180), which is about one good
elemental hit of Lune's all through Act 1. Plates / Wards: Évêque 3/1, Goblu 3/2, Ultimate Sakapatate 3/2, François 3/1, Lampmaster 4/3. The names are found as for plates (`armor::plates_for`), also under the story's other names.
**The others of Act 1** (2027-01-01, Dan: "now the merchants and special bosses like the chromatic enemies"; the numbers are Claude's, by speed): Chromatics 2, but 1 for the slow ones (Bruler, Cruler, Bourgeon, Glaise, Jar, Cultist mage) and those of the meadows, the elemental Évêques too;
Curator 1, each merchant 1, Bourgeon 1, Hexga, Scavenger and the big Glaise 2, Orphelins 1 each, Troubadour, Pelerin and Benisseur 2. To the game merchants are no bosses, so theirs doesn't come back. The Gestral arena's fighters have a plate but no Ward on purpose: twice an ordinary enemy's health, no faster than one, and Wards are for the fast. Left out as with the plates: Petanks, mimes, the quests' friendly Nevrons, the Endless Tower.
**How**: `sync/ward.cpp` counts the health that a hit took, after plates and limit, the number that the player sees. Burn and what jumps from a shocked neighbor don't count, as for frost. It looks at a hit after `frost.cpp` and `shock.cpp`, which ask it before they give anything,
so that they still see the Ward that breaks. Shock that is there already goes on jumping when a Ward comes back. `Coop.Wards` and `Coop.WardWorn` are compared between the PCs each turn.
**Look** (approved by Dan): blue gems right of the plates, `ward_*.png` from `assets/plates/draw.js`; the light drains out as one wears down, it shatters, a dashed outline stays.
**Normal enemies of Act 1** (2027-01-01, Dan: "we need plates and stuff for the rest of act one normal enemies. Wards as well"), one each and never back: Luster, Catapult and Ranger Sakapatate (`AS_PotatoBag_Mage`, `_Ranger`), the Cultists with two swords, with the greatsword, the flying one and the mage, Rocher,
and all of Yellow Harvest but its Mime. None: the meadows, Demineur, Bruler, Cruler, Robust Sakapatate, Mimes.
**Seen in the game** (one PC, host's side): Évêque on build 237; Luster, both Cultists and the Lampmaster on build 245, with the plates of Cruler, the Cultists and the Lampmaster. A hit that the game's own shields swallow does no damage, so it neither wears a Ward
nor gives frost or Shock. Small health bars, with their plates and Wards, show only while an enemy is aimed at or hit. At level 19 a Ward (1172) took about two skills of a level 20 Lune without pictos, at levels 3 and 8 one Electrify.
**Not in yet**: enemy skills that give Wards, among them the Évêque's ground attack and the Abbest's shot of D63.
**Test**: `tools/dev/ward-test.ps1`, one fight against the story's Évêque. Not seen yet: the joining side and two real PCs.

**Burn too** (2027-01-02, Dan: "wards protect from burn stacks as well right?", then yes to the proposal): while a Ward is up, its owner gets no new Burn, from whatever it comes; the hit that breaks the last Ward gives none yet, the next one does. Burn that is there already goes on,
also when a Ward comes back, but Thermal Transfer doesn't double it then. Burn's damage still doesn't wear a Ward down. Bleed is the only ailment that goes past a Ward.
How: the game gives Burn itself (`ActivateBuff`, right after the hit), one status per cast with its stacks. The mod makes the game's roll for it fail (the same `RandomFloatInRange` that `coop_draws.cpp` replaces), so that nothing of it shows; should it stick all the same, it is taken off at once
(`burn_warded` in the log: `rolled`, `taken_off`). Test: `ward-test.ps1 -Stage burn`, about 10 turns.
**Seen** (build 268, one PC, host's side): Burn kept off twice by a Ward and once after the hit that broke it, each time by the failed roll; Burn stuck once the Ward was gone. That fight then stopped because of the ice look (D55), so the rest was seen on build 275: the Ward came back at the thaw, no new Burn, and the old one went on under it.

## D70 — Every normal fight has four enemies (2027-01-01, Dan: "make it happen four enemies no matter what")
**Before**: one more enemy, and only with four heroes. That condition was Claude's, not Dan's.
**Decision**: a normal fight with fewer than four enemies in the game's tables is filled up to four, in every act and with any number of heroes, as soon as co-op is ready (always, once a save is loaded). Stronger stats still need four heroes.
**Who joins** (`common/lineups.hpp`, 548 fights): a kind that the fight lacks, from the same area, light ones first. At most one heavy one (the game's "Strong") joins, where there is no light kind left and no heavy one yet, and in Spring Meadows never in a fight of one or two
light enemies. After that, a second light one. Color variants of an enemy get the same company as the enemy itself. Plates and Wards come by the enemy's own name.
**As before**: tutorials and the story's first fights under all their names (also those ending in NoTuto), scenes, the prologue, fights that are not about winning; the helpers of bosses, the Bourgeon, Chromatics, mimes, Petanks, merchants and the arena. Also left out: the Endless Tower, the one-hero doors of the Chosen Path, the quests' Nevrons.
**New in the list**: the first Robust Sakapatate of the Ancient Sanctuary, Coastal Cave, Flying Cemetery, the gold Ultimate Sakapatate of the Monolith.
**Is it fair for two?** In the two-PC session on build 228 (Gustave and Lune, level 3, Hard) about a third of the enemies' hits landed in normal fights, 60 to 120 health each, of about 190 to 210 a hero has. Light fights were over after one turn each. The Portier with Lancelier and Volester took 11 turns; an Abbest more is 23 %
more health. The same two also beat the Chromatic Lancelier with Portier, Abbest and Volester, on the fourth try. So nothing in the meadows looks unfair, but four enemies give up to four attacks a round, and whoever misses them all at first loses a hero. Flying Waters has not been measured.
**Side effect**: most likely more experience per fight, since every enemy gives its own.
**No jump attacks before the jump** (2027-01-02, Dan, playing build 276: "an enemy in the shallows has a jump attack skill. needs fixing"): the game teaches the jump at the end of the Manor in Flying Waters and refuses it before. The list put a Cruler in three fights there (`GO_Demineur*2`, `GO_Luster*1_Demineur*1`, `GO_Luster*2_Demineur*1`), and only a jump avoids some of its attacks (11 of 32 hits in the logs so far; none of about 1,600 of the other enemies of these two areas that join fights). Until the game's `HasUnlockedJump` says yes, a Demineur joins instead. The host asks and sends the answer with its rules (`jump off`), so both PCs get the same enemies. Fights that the game itself gives a Cruler stay as they are. Log: `balance_jump`.
**Tests by script** that count enemies pass `-e33rules=extra=off`. **Test**: `tools/dev/four-enemies-test.ps1`, one fight of two heroes against a Portier. Not seen in the game yet.

## D71 — Aimed shots don't use up the limit of the attack after them (2027-01-01)

**What was wrong**: the limit per attack (D46) counted everything that hit an enemy within one turn. In the two-PC run on build 228 one shot at a weak spot used all of it, and the
skill or basic attack after it did 0 damage, in 8 turns, among them two full Overcharges and an Immolation.

**Now**: the aimed shots of a turn share one limit, however many there are, and the turn's skill or basic attack has its own. Counterattacks count on their own as before. The numbers
are unchanged. The split is where the game starts the action (`RequestActionExecution`). In the logs of that run it came once per action on both PCs, after the last shot and before the
action's first hit. A plate can now come off for a Break by a shot and another for the skill after it, since those are two attacks.

**To check**: `armor_hit` lines have `shot`. After a shot with `cut` true, the line of the skill must have `allowed` above 0. Not yet seen in the game.

## D72 — A skill of Lune's that spends a Stain gives 1 AP back (2027-01-01, Dan: "small enough help but not large enough to compromise a larger data pool")

**Why**: in the two-PC run on build 228 Lune parried once, Gustave 74 times, and parries are what pays AP. 17 of Lune's 39 skills spent a Stain there.

**Rule**: 1 AP for Lune when the skill spends its first Stain, once however many it spends. Any kind counts, a Light Stain too. The second Stain for Conductive Shock, spent at the end of
the turn, pays nothing more. Thunderfall's and Electrify's AP for critical hits stays as it was. A second turn (Thermal Transfer, Mayhem) is a new skill and pays again. Damage, frost, shock and dodges are unchanged.

**How**: `stains_spent` in `sync/hero_skills.cpp`, on both PCs by itself, nothing is sent. In that run's logs the skill's cost is off 1.6 to 6.7 s before its Stain goes, so a full AP bar doesn't swallow the point.

**Texts**: "(+1 AP)" right after the Stains in every text of Lune's that says "Consumes", and Mayhem's. Revitalization has a whole text of its own for that now. All still fit six lines by the measure of D65.
**Limit**: Sky Break and Elemental Genesis don't say in the game's text whether they spend Stains. If they do so the way the other skills do, they pay too, but their text doesn't promise it.

**To check**: `hs_stain_ap` after each `hs_stains` line with something in `spent`, once per skill, `after` one above `before` unless the bar is full, alike in both PCs' logs. Not yet seen in the game.

## D73 — Enemies walking around are in the same place on both PCs (2027-01-01, Dan: "I also want to sync up enemies now")
**Before**: since players walk freely (D42) each PC ran all enemies by itself, so a patrol stood elsewhere on each, and a chase was seen only by the player who was chased.
**Why not simply the host's**: the game's enemies only know the hero who is played on that PC (`BP_jRPG_Character_World_C`; the other player's hero is a follower's body), and only the part of the level around that hero is loaded.
**Decision**: each enemy is run by one game at a time, and that one tells the others where it is (`EnemyStates`, 10 times a second while it moves, once a second while it stands). There its walking is switched off and it is put in place frame by frame, 0.2 s late, as with heroes (D44).
Its eyes and its mind stay awake, so it notices and can touch either player without anything being made up. The rules (`common/enemy_hold.hpp`, unit tests with a slow and lossy way):
1. An enemy that is after somebody belongs to that player's game. Who was first keeps it until it gives up.
2. Otherwise the closest hero's, with 8 m of margin and at least 2 s between two changes.
3. Who takes one counts its number up by one; the higher number wins, then the lower player id. Nothing heard for 2.5 s: free.
4. A game in a pause, a scene, a fight or a loading lets go of its enemies, and the others have them at once.
A new holder's enemy goes on from where it stands. Taken over somewhere else, it walks there within 0.3 to 3 s; more than 15 m off it is put there.
**Not synced**: enemies that the game makes while running (their names differ between PCs; `only_here` in `enemies_known` counts them), which point of its round a patrol goes to next (a patrol may turn around when it changes sides), growls.
**Fights**: as before, the first touch on either PC starts the fight for both (D34). Beaten enemies and rests already counted for both (D67). `enemy_only_there` in the log: alive on one PC, beaten on the other.
**Cost**: one search by class every 3 s (about 1 ms), none by path; `enemies` in the profile. Enemies further than 70 m are looked at once a second.
**First runs, leader's side, one PC with a stand-in** (builds 254 and 262): an enemy walked by the other game goes the same way here (34 m, never off its place), and after it was let go it noticed the hero, came and started the fight. `CurrentAiState`: 4 at its post, 6 notices somebody, 2 after the hero, 9 after its fight. `IsChasingPlayer` stayed false while it ran at the hero, so state 2 counts as well from the next build on. **Joining side** (build 267, stand-in as the host): an enemy that the host's game ran noticed the joining player after 0.2 s, was taken over there, ran over, caught that player after 6 s, and the host was asked for the fight.

**First session of two real PCs** (build 276, 2027-01-01, about 3 hours, leader's log): within 70 m of the hero 31 handovers, none a jump, and a shown enemy was never off its place. But a Bourgeon and a Mime of Flying Waters were gone.
The game puts enemies whose part of the level isn't loaded to sleep (`CurrentAiState` 10) and parks them at the level's zero point, all at the same one; awake again it puts them back where they were. The holder told the others that place. There the enemy
was put to the zero point, awake, fell out of the level and was deleted, and a rest didn't bring it back. Nothing of that is saved: loading the area anew does.
**Rule since**: a game holds no enemy that sleeps there, is parked at the zero point, falls faster than 10 m/s or is 30 m below its post. Such places are never followed: an enemy that was shown goes back to its last firm place.
One that sleeps here is left alone, and only walks again once the game has woken it. `enemy_astray` in the log: an awake one in such a place, or another game telling one.

**To find out**: Petanks. The joining player's side of a session, and whether all enemies are there with this rule.
**Test**: `tools/dev/enemies-test.ps1`, one launch on the host's side, where the stand-in also tells the zero point, with `-Joining 1` one on the joining side.

## D74 — A Mark is for the others (2027-01-01, Dan: "make it only an ally useable thing", "that mark has to come from somewhere else. coop baby")

**Why**: in the two-PC run on build 228 Gustave's own hits, mostly parry counters, used up 3 of 4 Marks from Marking Shot, so the ally got its AP once.

**Rule**: whoever places a Mark on an enemy hits as if it weren't there and leaves it on. That goes for basic attacks, skills, counterattacks, aimed shots and Burn, and for Marks from skills and pictos. Every other hero uses it as in the game. It goes by hero, not by player.
No exception for Maelle: Percée, Momentum Strike, Gustave's Memory and Mezzo Forte want a Mark of somebody else's, so does Immolation's 5 Burn. One exception: with every other hero down, one's own Mark works. Marks on heroes are unchanged.
**Marked twice**: whoever marked last is the one who placed it. Also where the game only makes the old Mark last longer.

**How** (`sync/marks.cpp`): the game never asks who placed a Mark, but notes it on the status (`SourceCharacterStats`), and StateSync compares that already. So the Mark leaves the enemy's `ActiveBattleBuffs` while its own hero's skill effect
(`ActivateActionEffect`, where the skills look for a Mark: logs of 2026-12-30) or hit (`ReceiveDamageFromObject`) runs, and returns to its place before the call is over. `IgnoreMarkedRemoval` is set for such a hit as well.
Nothing is sent. Rewarding Mark and Healing Mark look at the hit, so they follow by themselves.

**Texts**: the skills that want a Mark say "an ally's Mark"; Marking Shot, Marking Card, Mezzo Forte, Rewarding Mark and Healing Mark say who can use it. All still fit six lines by the measure of D65. Other pictos that speak of Marks keep the game's words.

**Test**: `tools/dev/mark-test.ps1`, one fight of three heroes, two turns each. Not seen in the game yet, as are the joining side and two real PCs.

## D75 — No more crash in the first seconds: threads are paused while UE4SS changes the game's code (2027-01-01)

**What happened**: now and then the game closed in its first seconds, before the main menu and before the mod's first log line: on 2026-12-31 (build 183) and 2027-01-01 (build 236).
Both crash reports are the same: the game thread at `SandFall-Win64-Shipping.exe+119e425`, which is 5 bytes into `FName::FName` (`+119e420` in every UE4SS.log). The bytes there are
already UE4SS's 6-byte jump (`ff 25 ...`), and the stack shows that the function's own first instruction (5 bytes) had run. So the thread stood between the first and second
instruction, and went on with the last byte of the jump as if it were code.

**Cause**: UE4SS hooks `FName::FName` about 3 s after the start, while the game runs. Its hook library, PolyHook, copies the jump over the function without stopping anyone.
It is not E33Coop's own code, but it is in the `UE4SS.dll` that we build and install, and the plain game doesn't have it.

**Now**: `native/common/live_patch.hpp` pauses the other threads for the copy and waits until none stands inside the bytes. `native/cmake/patch_polyhook.cmake` puts it into PolyHook at
build time, for every hook UE4SS sets or takes off. The RE-UE4SS submodule stays as it is. The build stops if PolyHook's source ever changes.

**Test**: `tools/tests/test_live_patch.cpp` does the same to a small function that starts with the same instructions, in every build. Without the pause ("unsafe") it is meant to crash. In build 252 the
unsafe one crashed, and with the pause 614 of 1551 copies first waited for a thread inside the bytes, with no crash and no wrong result.

**To check**: an install (setup.ps1) brings `UE4SS.dll` along, but the one-PC test scripts swap only `main.dll`, so they still run with the installed one. Launches with the new one; the crash was rare, so only many launches show that it is gone.

## D76 — Hero armor from pictos by kind, and the game's Defense as Magic Defense (2027-01-01, Dan: "I think it is a good starting place" and "make sure we change how defense works. can only work on everything that is not physical")

**Rule**: a hero's armor is the sum of the three worn pictos, nothing else. A picto is heavy, medium, light or none (`kPictos` in `common/armor.hpp`, Act 1's 51 pictos; one that isn't listed goes by its own Defense and health). Its armor is 18, 10, 5 or 0%
of the attack of a Regular enemy on Hard at the level where such a picto is found (three times its own level), and never less than the Defense it gives. A physical hit lets through 1 - armor / (armor + 25% of the hit before any protection).
Defense, from points, pictos or weapon, does nothing against a physical hit, not even as a floor: the old "never worse than in the game" is gone. All other hits are the game's own, with Defense as Magic Defense.
**What that changes in Act 1** (calculated): ordinary physical hits 8 to 31% smaller with three armor pictos, 18 to 23% bigger with none; the biggest slams up to 28% bigger for sets that had much Defense.
**Why the old floor went**: with builds up to 250, armor never changed a single hit, because the game's Defense always held back more.
**Shell** stays as in the game (Dan: "shell stays the same"). It takes a fifth off every hit by itself and doesn't go through Defense: in the data test the same hit on a hero with the same Defense went from 107 to 86, and enemies with 0 Defense took 20% less too.

**Menus** (`ui/armor_menu.cpp`): Defense is called Magic Defense, a picto's card has an Armor line, the hero's numbers have Armor beside Magic Defense. Made from the game's own parts, filled only when the game fills them, so no steady work.
**Logs**: `armor_hero` at the start of a fight (worn pictos with level, kind, armor and Defense), `armor_hit` for every hit on a hero of any element (power before protection, dealt, health, armor, Defense, critical, statuses on both sides).
**balance.txt**: `picto_armor 18 10 5 25` (the three shares and the curve), `picto HealingMark heavy` (or medium, light, none, or a number).

**Crashes in builds 260 and 266**, while the fight was being loaded: a label on a picto's card (`fill_picto`, by the list of functions below; most likely the number of a stat) is a plain text block, whose field `Text` is the text itself, while other labels are a part of the game's own with a text block called `Text` inside.
`block_of` took the text's data for an object. The first fix (266) went by what the content looks like, but a text's data begins like an object and comes in more than one shape. Now `get_object` goes by the kind of the field (`ue_no_object_field` in the log names each refused one).
Besides, a fault in `ui/armor_menu.cpp` is caught: its part switches itself off for the session and `armor_menu_fault` says where. Launch option `-e33armormenu=0` leaves the menus as in the game.
Every build now lists its functions by place (step "Where each function lies in main.dll"), to read crash files with.

**Seen in the game** (build 271, one PC, 42 turns against the Lampmaster, `magic-test.ps1`): all 97 hits on heroes came out as calculated. Physical: whole on Lune with 118 Defense and no armor, 21 to 29% on Gustave with 300 armor. Others: whole on Gustave, 77% on Lune.
Shell took a fifth off both kinds; Defenseless takes Shell off. The hero's numbers show Magic Defense and Armor, and three pictos' cards got their Armor line (by the log).
**Not seen yet**: a card of a picto that gives Defense, the page for attribute points, the joining side, two real PCs.

## D77 — Hooks found through an object are never searched for by path (2027-01-02, crash on the second PC on 2027-01-01, 20:37)

**Seen**: build 276, two PCs. The second PC crashed inside `HookBus::try_register`, in UE4SS's walk over all objects of the game, while looking for `BP_Battle_SkillScript_IceGust_C:OnActionEffect`. Since 20:09 both PCs made such a round every second, with a freeze of about 90 ms each time.
Most likely (not proven) the walk met an object that the game was just making or throwing away.
**Cause**: the fallback for silent enemy hooks (`coop_enemy_hooks_silent`) counted enemy turns without a seed. A frozen Cruler does nothing, so it seeds nothing: two such turns and all 246 moved hooks of the whole session were let go, 203 of them of classes that were no longer loaded. Those were then looked for again and again.
In that session 11 enemy turns had no seed; in none of them did the enemy hit a hero.
**Now**: a path that once came from a living object (`recheck(path, function)`) is hooked only through such an object. The function is kept (`ue::Kept`) while the game refuses it, and dropped once it is gone. The fallback counts only turns in which the enemy hit a hero without any seed, and lets go only hooks whose function is still there.
**To check in the logs**: no `coop_enemy_hooks_silent`, no `hooks_missing`, no `hooks` step in `frame_hitch` after the start; every `hook_error` has a later `hook_registered` for the same path. Not yet seen in the game.

## D78 — What the session on build 276 showed: a wheel without keys, jump counters, paint cages, area reloads (2027-01-02, both PCs' logs of 2027-01-01, 17:24 to 20:37)

**A turn that couldn't be played** (18:34): a hero was stunned, so that player's menu was "nothing". The other PC copies the menu and took "nothing" for "the first page": it opened the wheel for a hero who can't act. On that PC's next own turn the game then
left out the keys of the wheel (`IMC_Battle_MainWheel`); only Escape and skip turn worked. **Now** nothing is opened when neither PC shows a menu. Besides, `wheel_keys_tick` gives the keys back if the wheel of an own hero has been open for 0.7 s without them (`coop_wheel_keys`).

**Jumping against the Curator**: two faults on the joining side. The picture stands still at a hit (16 to 94 ms) until the other player's result is there, and a jump pressed in that moment was lost; a parry already had a rescue, a jump now has the same (`coop_jump_from_wait`).
And a press of one's own key right after the other hero's jump was taken for a stray defense of that hero and undone, together with the jump that had just been copied: 13 of Gustave's counterattacks never came on the other PC, whose boss got the right health one turn later.
Now a defense that was copied within the last 1.5 s is left alone (`coop_stray_defense_kept`).

**Paint cages and other targets**: the projectile's `OnCollision`, which shots were shared by, is never called in the world, so no hit was ever passed on. `sync/explore_shots.cpp` hooks the targets' own `FreeAimHit` instead. It finds the kinds of targets that are loaded
by one look through the game's classes: 3 s after a level comes up, every 30 s until there is one, then every 60 s (`coop_shot_targets`, with its `ms`).
In build 282 that look found nothing, ever: UE4SS's `FindAllOf` gives nothing for classes. It goes through all objects itself since (test: `enemies-test.ps1 -Shots 1`).
Build 286 found the kinds, but one that came after a look was noticed up to a minute late. One shoots standing still, so since then it also looks whenever the hero stops, 3 m or more from the last look. And at each shot in the world (Dan's idea, `coop_shot_look`), at most every 4 s: too late for that very shot perhaps, in time for the next. A hit goes to the other PC whoever leads, and waits there until the target is loaded.

**Area reloads**: the joining PC loaded the host's game again three times (17:47, 18:46, 19:21), 5 to 8 s each. Twice because something had been used on one PC only (a cage's target, a door in the Manor), once because of the name that the mod itself gives to a merchant's duel. Now:
a door or device waits behind the other player's talk (up to 300 s) instead of being dropped after 3 s; the duel's name doesn't count; and things used on one PC only are asked for, written down (`coop_interacted_differs`) and left alone. Only a chest that one PC alone has opened still loads the host's game.
The price: such a door stays closed on the other PC until somebody opens it there.

**Journals counted twice** on the joining PC: one reading was heard twice in the same moment and sent twice. Now once.

**Trying a lost fight again**: the joining PC began the first turn 0.1 s before the host's start message, because the lost fight was still marked as ending; another attack and other damage until the next turn. Now it waits there as in every other fight.

**To check in the logs**: `coop_shot_target_kind` and `coop_freeaim_world_hit` on the PC that shoots, `coop_freeaim_world_replayed` with `ok` on the other; no `coop_wheel_keys` (it would mean that the first fix missed a case); `coop_jump_from_wait`. Shots at targets passed on one PC with build 288 (20270102-075344-shots.zip), a real cage and two PCs not yet; the rest has not come up in the game yet.

## D79 — Shock: fewer stacks for big enemies, jumps that can be felt (2027-01-02, Dan: "the only change I want to make now is shock")
**What the log showed** (two PCs, build 276, 22 fights, 374 turns): 25 critical lightning hits of Lune's left shock on an enemy, nobody was Overloaded, and 30 jumps did 135 damage together. Two reasons. Brulers and Crulers have a Break bar of 80 % and so needed 27 stacks, while a critical hit gives them 2 or 3. And with so few stacks of 27 only 4 to 11 % of a hit jumped. In the Cruler fights the shock came when the Cruler was the last one alive: then nothing can jump, and only Overloaded pays.
1. **Overloaded**: an enemy takes 5 stacks and 1 more for every 10 % of health in its Break bar (was: a third of that percent). Cruler and Bruler 27 to 13, Simon 30 to 14, Lampmaster 20 to 11, Portier 13 to 9, Évêque and Goblu 10 to 8. Bosses whose bar says nothing 30 to 15. Small enemies and heroes stay at 13. It still grows with the enemy, and a critical hit still gives more the more of its health it takes.
2. **Jumps**: 25 % with the first stacks, growing to 60 % at full (was: 0 to 50 %). Last night's 30 jumps, worked out again: 135 before, about 620 now, from 880 damage dealt to the shocked ones. The same goes for shock on heroes.
Stacks still come only from critical hits, and nothing limits a turn. `shock` and `overload` in `balance.txt` each have one more number at the end (least share, stacks on top); without it they work as before.

## D80 — Three and four players: what there is, and the first test (2027-01-02, Dan: "look into designing test to simulate up to four")
**What there is**: the host takes two others (`kMaxClients`), the Steam lobby three people. Fights with three were played by the first developer (`tests/scenarios/p3_three_host.json`). Everything added since the fork has only ever run with two.
**The test**: `tools/dev/players-test.ps1`, one fight on one PC. The game hosts, a `fakepeer.exe` for each other player joins, each records what it is sent. Then the game joins that recording in the last seat. `-e33maxplayers=4` lets the fourth in, and only counts in a test launch: a normal game still stops at three.
**Found by reading, not seen in a run**: (1) with fewer heroes than players, the one without a hero isn't treated as watching while two others have some (`only_player`). (2) When a third player leaves, the other joining game isn't told to forget their scene or pause (`on_peer_left` runs on the host only). (3) The lead can be taken from a second player in the middle of something, as `grants` looks only at the host's own. (4) F4 goes to the leader, not to a chosen player. (5) The host compares one hash per turn, so of two joining players only the first is checked. (6) Duels take two heroes. (7) Some texts say "the other player".
