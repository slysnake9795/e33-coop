#include "hookbus.hpp"

#include <algorithm>
#include <exception>

#include "../common/jsonlog.hpp"
#include "log.hpp"
#include "ue.hpp"

using namespace RC;
using namespace RC::Unreal;

namespace e33 {

namespace {

void dispatch_pre(HookCtx& ctx, void* custom)
{
    auto* e = static_cast<HookBus::Entry*>(custom);
    for (auto& f : e->pre) {
        try { f(ctx, e->fn); } catch (const std::exception& ex) {
            log().write("hook_exception", JsonObj().add("path", ue::to_utf8(e->path)).add("phase", "pre").add("what", ex.what()));
        } catch (...) {
            log().write("hook_exception", JsonObj().add("path", ue::to_utf8(e->path)).add("phase", "pre"));
        }
    }
}

void dispatch_post(HookCtx& ctx, void* custom)
{
    auto* e = static_cast<HookBus::Entry*>(custom);
    for (auto& f : e->post) {
        try { f(ctx, e->fn); } catch (const std::exception& ex) {
            log().write("hook_exception", JsonObj().add("path", ue::to_utf8(e->path)).add("phase", "post").add("what", ex.what()));
        } catch (...) {
            log().write("hook_exception", JsonObj().add("path", ue::to_utf8(e->path)).add("phase", "post"));
        }
    }
}

} // namespace

HookBus& HookBus::get()
{
    static HookBus bus;
    return bus;
}

HookBus::Entry& HookBus::entry(const std::wstring& path)
{
    for (auto& e : entries_) if (e->path == path) return *e;
    entries_.push_back(std::make_unique<Entry>());
    entries_.back()->path = path;
    return *entries_.back();
}

// Abonné ajouté à une fonction déjà accrochée : le dispatcher le voit tout de suite (même vecteur). Nouvelle fonction :
// enregistrée au prochain try_register.
void HookBus::pre(const std::wstring& path, HookFn fn) { Entry& e = entry(path); e.pre.push_back(std::move(fn)); if (!e.registered) pending_ = true; }
void HookBus::post(const std::wstring& path, HookFn fn) { Entry& e = entry(path); e.post.push_back(std::move(fn)); if (!e.registered) pending_ = true; }
void HookBus::post_first(const std::wstring& path, HookFn fn) { Entry& e = entry(path); e.post.insert(e.post.begin(), std::move(fn)); if (!e.registered) pending_ = true; }

bool HookBus::try_register()
{
    bool all = true;
    for (auto& up : entries_) {
        Entry& e = *up;
        if (e.registered) continue;
        // An enemy brings some 50 functions, refused by the game for a moment while it appears: kept and tried again. Gone with its class: nothing to
        // do until a living object brings it again. Never a search: 203 such paths, looked for each second, froze the game and then crashed it (D77).
        auto* offered = static_cast<UFunction*>(e.offered.get());
        if (e.by_object && !offered) { e.offered = {}; continue; }
        e.fn = offered ? offered : UObjectGlobals::StaticFindObject<UFunction*>(nullptr, nullptr, e.path.c_str());
        if (!e.fn) { all = false; continue; }
        if (std::find(e.hooked.begin(), e.hooked.end(), e.fn) != e.hooked.end()) {   // toujours accrochée : rien à refaire
            e.registered = true;
            log().write("hook_kept", JsonObj().add("path", ue::to_utf8(e.path)));
            continue;
        }
        try {
            // Jamais de callback nul : une std::function vide casse le dispatcher global d'UE4SS.
            e.ids = UObjectGlobals::RegisterHook(e.fn, &dispatch_pre, &dispatch_post, &e);
            e.registered = true;
            e.hooked.push_back(e.fn);
            log().write("hook_registered", JsonObj().add("path", ue::to_utf8(e.path)));
        } catch (const std::exception& ex) {
            if (!e.error_logged) log().write("hook_error", JsonObj().add("path", ue::to_utf8(e.path)).add("what", ex.what()));
            e.error_logged = true;
            e.fn = nullptr;
            all = false;
        }
    }
    pending_ = !all;
    return all;
}

std::string HookBus::missing() const
{
    std::string out;
    for (auto& e : entries_) if (!e->registered) out += (out.empty() ? "" : " ") + ue::to_utf8(e->path);
    return out;
}

void HookBus::recheck(const std::wstring& path, UFunction* now)
{
    for (auto& up : entries_) {
        if (up->path != path) continue;
        if (!up->registered) {
            if (now) { up->offered = ue::Kept(now); up->by_object = true; }
            return;
        }
        if (!now) now = UObjectGlobals::StaticFindObject<UFunction*>(nullptr, nullptr, path.c_str());
        if (now && up->moved) up->offered = ue::Kept(now);   // for rebind_moved()
        if (!now || now == up->fn) return;
        // Pas de nouvel accrochage : « Réessayer » (2026-12-28), l'ancien passait déjà sur la fonction rechargée avant qu'on
        // l'ait reposé. Reposé, chaque étape comptait double, d'un seul côté selon l'instant : graines différentes.
        if (!up->moved) log().write("hook_moved", JsonObj().add("path", ue::to_utf8(path)));
        up->moved = true;
        up->offered = ue::Kept(now);
        up->fn = now;
        return;
    }
}

int HookBus::rebind_moved()
{
    int n = 0;
    for (auto& up : entries_) {
        if (!up->moved || !up->registered || !up->offered.get()) continue;
        up->moved = false;
        up->by_object = true;   // hooked through the function at hand, not by a search
        up->registered = false;
        pending_ = true;
        ++n;
    }
    return n;
}

void HookBus::unregister_all()
{
    for (auto& up : entries_) {
        if (up->registered && up->fn) {
            try { UObjectGlobals::UnregisterHook(up->fn, up->ids); } catch (...) {}
        }
        up->registered = false;
    }
}

} // namespace e33
