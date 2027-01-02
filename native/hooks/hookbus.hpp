// Registre de hooks sur des fonctions Blueprint/natives, par chemin complet.
// Plusieurs abonnés par fonction ; l'enregistrement est réessayé tant que la classe n'est pas chargée.
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <Unreal/UObjectGlobals.hpp>
#include <Unreal/UFunction.hpp>
#include <Unreal/FFrame.hpp>

#include "ue.hpp"

namespace e33 {

using HookCtx = RC::Unreal::UnrealScriptFunctionCallableContext;
using HookFn = std::function<void(HookCtx&, RC::Unreal::UFunction*)>;

class HookBus {
public:
    static HookBus& get();

    // Abonne un callback avant (pre) / après (post) l'exécution de la fonction.
    void pre(const std::wstring& path, HookFn fn);
    void post(const std::wstring& path, HookFn fn);
    // Passe avant les abonnés déjà inscrits (test runner : pictos du test posés avant que le mod les compare).
    void post_first(const std::wstring& path, HookFn fn);

    // À appeler régulièrement : enregistre les hooks dont la fonction est désormais chargée.
    // Renvoie true quand tout est enregistré.
    bool try_register();
    // Classe d'un ennemi rechargée entre deux combats : la fonction de ce chemin a changé d'adresse. Le crochet posé avant
    // marche encore sur la nouvelle (vu le 2026-12-28) ; le poser de nouveau le ferait passer deux fois. Adresse mise à jour seulement.
    // "now": the function itself, where the caller has it from a living object. Without it, every object of the game is searched for the path.
    // A function not hooked yet is kept and hooked by the next try_register() that the game lets through. Once given this way, a path is never searched for
    // again: its class may not be loaded for the rest of the session, and each search goes through every object of the game (docs/DECISIONS.md D77).
    void recheck(const std::wstring& path, RC::Unreal::UFunction* now = nullptr);
    // Secours, si les crochets de ces fonctions ne passent plus du tout : posés de nouveau. Renvoie leur nombre.
    // Only for functions that are still there. Those of earlier fights stay as they are: the next recheck() takes care of them.
    int rebind_moved();
    void unregister_all();
    // Abonnements pas encore enregistrés (ajoutés après coup : rôle décidé en jeu, D18).
    bool pending() const { return pending_; }
    // Chemins jamais trouvés : chacun coûte une recherche dans tous les objets du jeu à chaque essai.
    std::string missing() const;

    struct Entry {
        std::wstring path;
        RC::Unreal::UFunction* fn = nullptr;
        std::pair<int, int> ids{-1, -1};
        bool registered = false;
        bool error_logged = false;
        ue::Kept offered;                 // given by recheck(): the function to hook, gives nothing once the game has thrown it away
        bool by_object = false;           // was offered once: comes from its object, never searched for by path
        bool moved = false;               // adresse changée depuis l'accrochage
        std::vector<RC::Unreal::UFunction*> hooked;   // fonctions déjà accrochées pour ce chemin : jamais deux fois la même (elle serait appelée deux fois)
        std::vector<HookFn> pre, post;
    };

private:
    Entry& entry(const std::wstring& path);
    std::vector<std::unique_ptr<Entry>> entries_;
    bool pending_ = false;
};

} // namespace e33
