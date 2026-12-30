// État du combat partagé par toutes les instances : instantané, hash, comparaison et réparation (D11).
// Le hash est calculé sur l'instantané (même code chez l'hôte et chez les clients).
#pragma once

#include <cstdint>
#include <string>

#include "../protocol/messages.hpp"

namespace RC::Unreal { class UObject; }

namespace e33::sync {

// Instantané de tous les combattants (héros puis ennemis, triés par emplacement) et de la jauge gradient.
proto::StateSync snapshot(uint32_t battle_id, uint32_t turn);
// Hash : PV et PA arrondis, bouclier, brise, mort, buffs (hors agrégateurs), mécanique propre des héros
// (perfection, posture, taches…), jauge gradient, combattant actif. with_parts : zones de visée libre des ennemis en plus
// (D37), seulement quand les deux états les portent (sans : hash identique à celui d'avant, pairs et enregistrements anciens).
// with_enemy_state : champs propres des ennemis (phase d'un boss…), seulement quand les deux états les portent.
uint64_t hash(const proto::StateSync& st, proto::Unit actor, bool with_parts = false, bool with_enemy_state = false);
bool enemy_state_known(const proto::StateSync& st);
// Différences champ par champ (JSON, pour les logs) ; vide si identiques au sens du hash.
std::string diff(const proto::StateSync& local, const proto::StateSync& host);

struct RepairStats { int hp = 0, ap = 0, shield = 0, breakbar = 0, death = 0, buffs = 0, details = 0, mech = 0, shared = 0, enemy = 0, gradient = 0, parts = 0, party = 0, initiative = 0, failed = 0; };
// Applique l'état de l'hôte là où il diffère. Renvoie ce qui a été corrigé (et les échecs).
// values_only : seconde passe après coup (un statut remis déclenche les pictos d'ici : PA, bonus en plus) ; ni mort, ni
// expulsion, ni zones.
RepairStats repair(const proto::StateSync& local, const proto::StateSync& host, bool values_only = false);
std::string repair_json(const RepairStats& r);
// Zones de visée libre d'un ennemi vivant différentes (seulement si les deux états les portent, D37).
bool parts_differ(const proto::StateSync& local, const proto::StateSync& host);
// Initiative d'un combattant vivant différente (seulement si les deux états la portent) : l'ordre des tours finirait par différer.
bool initiative_differs(const proto::StateSync& local, const proto::StateSync& host);
// Détail des bonus différent (qui l'a posé, picto déjà utilisé, compteurs) ou bonus d'engagement différent, seulement si
// les deux états le portent. Hors hash, comme l'initiative : le hash annoncé reste celui des anciens enregistrements.
bool details_differ(const proto::StateSync& local, const proto::StateSync& host);

// Statut posé ici juste avant le début du tour et chez l'hôte juste après (réanimation à la limite de deux tours, 2026-12-29) :
// ce n'est pas un écart. Ajoute à host ceux de fresh que local a en plus ; renvoie leur nombre.
int keep_early_buffs(const proto::StateSync& local, proto::StateSync& host, const std::vector<std::pair<proto::Unit, std::string>>& fresh);

proto::Unit unit_of(RC::Unreal::UObject* character);

} // namespace e33::sync
