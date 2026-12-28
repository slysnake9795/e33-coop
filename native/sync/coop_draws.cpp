// Tirages de gameplay communs (D10) et mise en place du combat (D30).
#include "coop_internal.hpp"

#include <Unreal/UClass.hpp>
#include <Unreal/CoreUObject/UObject/UnrealType.hpp>

namespace e33::coop::detail {

// --- Tirages de gameplay (D10) ------------------------------------------------------------

bool on_game_thread() { return s.game_thread != 0 && GetCurrentThreadId() == s.game_thread; }

// Appelant Blueprint d'une fonction native hookée. Le cadre fourni par UE4SS est celui de la fonction
// elle-même (objet = CDO de KismetMathLibrary, vérifié en jeu le 2026-10-19) : on remonte PreviousFrame
// jusqu'au premier objet qui n'est pas ce CDO.
UObject* script_caller(HookCtx& ctx, UFunction** node_out)
{
    RC::Unreal::FFrame* f = &ctx.TheStack;
    for (int depth = 0; f && depth < 4; ++depth) {
        UObject* o = f->Object();
        if (o && o != ctx.Context) {
            if (node_out) *node_out = f->Node();
            return o;
        }
        RC::Unreal::FFrame* prev = f->PreviousFrame();
        if (prev == f) break;
        f = prev;
    }
    return nullptr;
}

// Fenêtre de mise en place ouverte (D30). Sécurité : jamais plus de 120 s (un combat annulé ne la laisse pas ouverte
// en exploration, où les tirages ne doivent jamais être touchés).
bool setup_window()
{
    return s.setup.open && s.now - s.setup.opened_at < 120.0;
}

// Cadres de script (objet, fonction, emplacement d'ennemi) en tableau JSON, du plus récent au plus ancien.
std::string trace_frames(RC::Unreal::FFrame* f, int max_depth)
{
    std::string frames = "[";
    for (int depth = 0; f && depth < max_depth; ++depth) {
        if (frames.size() > 1) frames += ",";
        frames += JsonObj().add("o", ue::full_name(f->Object())).add("n", ue::short_name(f->Node())).add("enemy", cached_enemy_spot(f->Object())).str();
        RC::Unreal::FFrame* prev = f->PreviousFrame();
        if (prev == f) break;
        f = prev;
    }
    return frames + "]";
}

// Diagnostic D39 (2026-10-25) : le budget de 600 traces par combat est épuisé dès les premiers tours (combat 1 de la
// session du 25/10 : épuisé vers 01:12:20, ThunderFall de Lune au tour 7 à 01:13:30, sans aucune trace). Budget à part
// pour les tours des héros, sans les appelants cosmétiques connus ni les flux déjà synchronisés (critiques, Luminas) :
// le choix des cibles des rebonds (ThunderFall) doit y apparaître s'il passe par KismetMathLibrary.
void trace_hero_turn(HookCtx& ctx, const std::string& fname)
{
    auto& b = s.battle;
    if (!b.active || b.turn == 0 || s.enemy_turn || b.traced_hero_draws >= 300) return;
    UObject* caller = script_caller(ctx);
    if (!caller) return;
    const std::string cls = game::char_class(caller);
    static const char* const cosmetic[] = {"Audio", "Cloud", "AnimBP", "ABP_", "AnimBlueprint", "BTTask", "RandomVariation", "AN_ENM", "BP_BattleDamages_C", "BP_LU_"};
    for (const char* c : cosmetic) if (cls.find(c) != std::string::npos) return;
    ++b.traced_hero_draws;
    bump("hero_turn_draws_traced");
    log().write("rng_trace_hero", JsonObj().add("fn", fname).add("caller", cls).raw("frames", trace_frames(&ctx.TheStack, 7)), b.turn);
}

// Diagnostic : chaîne des cadres de script d'un tirage (5 premiers appels par fonction, puis 600 par combat, et 400
// pendant la mise en place ; au-delà, budget des tours des héros).
void trace_random(HookCtx& ctx, const std::string& fname)
{
    static std::map<std::string, int> seen;
    const bool early = seen[fname]++ < 5;
    const bool in_battle = s.battle.active && s.battle.traced_draws < 600;
    const bool in_setup = !in_battle && setup_window() && s.setup.traced < 400;
    if (!early && !in_battle && !in_setup) { trace_hero_turn(ctx, fname); return; }
    if (in_battle) ++s.battle.traced_draws;
    if (in_setup) ++s.setup.traced;
    log().write("rng_trace", JsonObj().add("fn", fname).add("battle", s.battle.active).add("setup", setup_window() && !(s.battle.active && s.battle.turn > 0)).raw("frames", trace_frames(&ctx.TheStack, 4))
                                 .add("has_result", ctx.RESULT_DECL != nullptr), s.battle.turn);
}

uint64_t splitmix64(uint64_t x)
{
    x += 0x9E3779B97F4A7C15ull;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
    return x ^ (x >> 31);
}

// Uniforme dans [0, 1), identique sur toutes les instances pour (graine, tour, flux, rang).
double derived_uniform_seed(uint64_t seed, uint32_t turn, uint32_t key, uint16_t rank)
{
    const uint64_t h = splitmix64(seed ^ splitmix64((static_cast<uint64_t>(turn) << 32) | key) ^ splitmix64(0x5EED0000ull + rank));
    return static_cast<double>(h >> 11) * (1.0 / 9007199254740992.0);
}

double derived_uniform(uint32_t turn, uint32_t key, uint16_t rank) { return derived_uniform_seed(s.battle.rng_seed, turn, key, rank); }

uint32_t fnv32(const std::string& str)
{
    uint32_t h = 2166136261u;
    for (unsigned char c : str) { h ^= c; h *= 16777619u; }
    return h;
}

// Prochain tirage d'un flux : rang dans le tour, valeur uniforme.
double next_uniform(const std::string& stream, uint32_t& key, uint16_t& rank)
{
    key = fnv32(stream);
    rank = s.battle.draw_rank[key]++;
    s.battle.stream_names.emplace(key, stream);
    return derived_uniform(s.battle.turn, key, rank);
}

void record_draw(const std::string& stream, uint32_t key, uint16_t rank, double v, double a, double b)
{
    bump("gameplay_draws");
    s.battle.local_draws[s.battle.turn][(static_cast<uint64_t>(key) << 16) | rank] = v;
    log().write("coop_draw", JsonObj().add("stream", stream).add("rank", static_cast<int>(rank)).add("value", v).add("a", a).add("b", b), s.battle.turn);
    if (s.role == Role::Host) broadcast(proto::Draws{s.battle.id, s.battle.turn, {{key, rank, v}}});
}

// Nom du flux si le tirage vient du gameplay (premier appelant BP), vide sinon.
// Gameplay (traces du 2026-10-19, GAME-INTERNALS §15) : IA d'un ennemi, critiques, Luminas (BP_LU_*), activation de
// buffs, effets de buffs, scripts de compétence, récompenses (RollBattleRewards + système de butin), mécaniques propres
// des héros (composants *Mechanic* / StainHolder : roue de Monoco, taches de Lune…, D30).
// setup : mise en place du combat (avant le tour 1) : le cache des ennemis est celui du combat précédent chez l'hôte,
// il n'est pas consulté (même nom de flux partout).
std::string gameplay_stream(HookCtx& ctx, const std::string& fname, bool setup)
{
    UFunction* node = nullptr;
    UObject* caller = script_caller(ctx, &node);
    if (!caller) return {};
    const int es = setup ? -1 : cached_enemy_spot(caller);
    const std::string cls = game::char_class(caller);
    const std::string fn = ue::short_name(node);
    // Mise en place : les ennemis ne sont pas encore dans le cache (rempli au tour 1). Vu en vrai le 2026-10-24 : le
    // Portier tire un RandomBool à son OnBattleStart qui décide de ses attaques (zone chez l'hôte, un seul héros chez le
    // client). Flux par classe, sans emplacement (peut-être pas encore attribué) : l'ordre des appels départage.
    const bool setup_enemy = setup && ue::is_a(caller, STR("BP_jRPG_Enemy_Battle_Base_C"));
    if (setup_enemy) bump("setup_enemy_draws");
    const bool gameplay = es >= 0 || setup_enemy || cls == "BP_BattleDamages_C" || cls.rfind("BP_LU_", 0) == 0 || cls == "AC_jRPG_CharacterBattleStats_C" ||
                          cls.rfind("BP_BattleBuff", 0) == 0 || cls.rfind("BP_LootSystemComponent", 0) == 0 ||
                          cls.find("Mechanic") != std::string::npos || cls.find("StainHolder") != std::string::npos ||
                          (cls == "AC_jRPG_BattleManager_C" && fn == "RollBattleRewards") || ue::is_a(caller, STR("BP_Battle_SkillScript_C"));
    if (!gameplay) return {};
    std::string name = cls + ":" + fn + ":" + fname;
    if (es >= 0) name += "#" + std::to_string(es);   // un flux par ennemi (même classe possible)
    return name;
}

// Tirage de la mise en place (D30) : graine de la fenêtre, « tour 0 », rang propre à la fenêtre.
double next_setup_uniform(const std::string& stream, uint32_t& key, uint16_t& rank)
{
    key = fnv32(stream);
    rank = s.setup.rank[key]++;
    s.setup.names.emplace(key, stream);
    return derived_uniform_seed(s.setup.seed, 0, key, rank);
}

void record_setup_draw(const std::string& stream, uint32_t key, uint16_t rank, double v, double a, double b)
{
    bump("setup_draws_replaced");
    s.setup.draws[(static_cast<uint64_t>(key) << 16) | rank] = v;
    log().write("coop_draw", JsonObj().add("stream", stream).add("rank", static_cast<int>(rank)).add("value", v).add("a", a).add("b", b).add("setup", true), 0);
}

// Remplace la valeur de retour par la valeur dérivée ; l'hôte la publie pour vérification (mise en place : publiée
// avec le BattleStart, voir host_turn_start).
void replace_draw(HookCtx& ctx, UFunction* f, RandomKind kind, const std::string& stream, bool setup)
{
    uint32_t key = 0;
    uint16_t rank = 0;
    const double u = setup ? next_setup_uniform(stream, key, rank) : next_uniform(stream, key, rank);
    auto num = [&](const wchar_t* name, double& out) {
        int size = 0;
        void* p = ue::param_address(ctx, f, name, &size);
        if (!p) return false;
        if (kind == RandomKind::IntInRange || kind == RandomKind::Int) out = size == 4 ? *static_cast<int32_t*>(p) : static_cast<double>(*static_cast<int64_t*>(p));
        else out = size == 4 ? *static_cast<float*>(p) : *static_cast<double*>(p);
        return true;
    };
    double v = 0, a = 0, b = 0;
    bool ok = true;
    switch (kind) {
    case RandomKind::IntInRange: {
        ok = num(STR("Min"), a) && num(STR("Max"), b);
        const int64_t range = static_cast<int64_t>(b) - static_cast<int64_t>(a) + 1;   // FMath::RandRange : bornes incluses
        v = a + (range > 0 ? std::min<int64_t>(static_cast<int64_t>(u * range), range - 1) : 0);
        if (ok) *static_cast<int32_t*>(ctx.RESULT_DECL) = static_cast<int32_t>(v);
        break;
    }
    case RandomKind::Int:
        ok = num(STR("Max"), b);
        v = b > 0 ? std::min(std::floor(u * b), b - 1) : 0;
        if (ok) *static_cast<int32_t*>(ctx.RESULT_DECL) = static_cast<int32_t>(v);
        break;
    case RandomKind::Float:
        v = u;
        *static_cast<double*>(ctx.RESULT_DECL) = v;
        break;
    case RandomKind::FloatInRange:
        ok = num(STR("Min"), a) && num(STR("Max"), b);
        v = a + (b - a) * u;
        if (ok) *static_cast<double*>(ctx.RESULT_DECL) = v;
        break;
    case RandomKind::Bool:
        v = u < 0.5 ? 1 : 0;
        *static_cast<uint8_t*>(ctx.RESULT_DECL) = static_cast<uint8_t>(v);
        break;
    case RandomKind::BoolWeight:
        ok = num(STR("Weight"), a);
        v = (a > 0 && u <= a) ? 1 : 0;
        if (ok) *static_cast<uint8_t*>(ctx.RESULT_DECL) = static_cast<uint8_t>(v);
        break;
    }
    if (!ok) {
        bump("draw_errors");
        log().write("coop_draw_param_missing", JsonObj().add("stream", stream), s.battle.turn);
        return;
    }
    if (setup) record_setup_draw(stream, key, rank, v, a, b);
    else record_draw(stream, key, rank, v, a, b);
}

bool draw_allowed(const std::string& stream)
{
    if (s.draw_filter.empty()) return true;
    for (auto& f : s.draw_filter) {
        if (f == "none") return false;
        if (stream.find(f) != std::string::npos) return true;
    }
    return false;
}

double natural_value(HookCtx& ctx, RandomKind kind)
{
    switch (kind) {
    case RandomKind::IntInRange: case RandomKind::Int: return *static_cast<int32_t*>(ctx.RESULT_DECL);
    case RandomKind::Float: case RandomKind::FloatInRange: return *static_cast<double*>(ctx.RESULT_DECL);
    default: return *static_cast<uint8_t*>(ctx.RESULT_DECL) ? 1.0 : 0.0;
    }
}

// --- Cibles des coups des héros (diagnostic D39) ------------------------------------------------
// Session du 25/10, combat 1 tour 7 : ThunderFall de Lune (rebonds sur des ennemis au hasard), mêmes tirages rang par
// rang des deux côtés mais ordre des cibles différent (client : Luster, Portier, Luster x2… ; hôte : Portier, Luster x2…)
// -> PV du Portier 463 / 638. Aucun tirage synchronisé ne couvre ce choix (Array_Random du script de compétence, non
// hookable, ou appelant non reconnu). Chaque coup d'un héros sur un ennemi est noté comme un pseudo-tirage du flux
// « HeroHitTargets#<héros> » (rang = n° du coup dans le tour, valeur = emplacement de l'ennemi), publié par l'hôte avec
// ses tirages (message Draws, pas de nouveau type) et comparé chez le client en fin de tour. Rien n'est corrigé ici :
// l'état de l'hôte répare les PV au tour suivant.
constexpr int kHitTargetSpots = 8;

std::string hit_targets_stream(int hero_spot) { return "HeroHitTargets#" + std::to_string(hero_spot); }

// --- Générateur du moteur (Array_Random) ---------------------------------------------------
// Array_Random (choix d'attaque de Renoir, cibles des rebonds de ThunderFall…) ne doit pas être hooké (GAME-INTERNALS §15).
// Il finit dans rand() de la CRT, dont l'état est propre au thread : fixer la graine juste avant le choix donne le même
// résultat partout sans toucher à la fonction. Constat du 2026-12-28 : même graine de combat, six lancements de
// MM_MirrorRenoir, attaque du tour 1 différente à chaque fois (2 à 10 coups).
using SrandFn = void(__cdecl*)(unsigned);
SrandFn engine_srand()
{
    static const SrandFn fn = [] {
        HMODULE crt = GetModuleHandleW(L"ucrtbase.dll");   // la CRT partagée par le jeu, pas celle du mod si elle différait
        return crt ? reinterpret_cast<SrandFn>(GetProcAddress(crt, "srand")) : nullptr;
    }();
    return fn;
}

void seed_engine_random(const std::string& why, int spot)
{
    auto& b = s.battle;
    if (!s.engine_rand || s.role == Role::Solo || !b.active || b.turn == 0 || s.repairing || !on_game_thread() || !engine_srand()) return;
    const uint32_t key = fnv32("Engine:" + why + "#" + std::to_string(spot));
    const uint16_t rank = b.engine_rank[key]++;
    const uint64_t h = splitmix64(b.rng_seed ^ splitmix64((static_cast<uint64_t>(b.turn) << 32) | key) ^ splitmix64(0xE5EED000ull + rank));
    engine_srand()(static_cast<unsigned>(h >> 32));
    bump("engine_rand_seeds");
    if (++b.engine_seed_logs <= 400) log().write("coop_engine_seed", JsonObj().add("why", why).add("spot", spot).add("rank", static_cast<int>(rank)), b.turn);
}

namespace {

// Une fois par lancement : la graine posée ici est-elle bien celle que lit le jeu ?
void probe_engine_random()
{
    static bool done = false;
    if (done) return;
    done = true;
    UObject* lib = ue::find_object(L"/Script/Engine.Default__KismetMathLibrary");
    std::vector<int64_t> v;
    if (engine_srand() && lib) {
        for (int pass = 0; pass < 2; ++pass) {
            engine_srand()(33033);
            for (int i = 0; i < 4; ++i) {
                ue::Call c(lib, STR("RandomIntegerInRange"));
                if (!c || !c.set_int(STR("Min"), 0).set_int(STR("Max"), 30000).invoke()) break;
                v.push_back(c.out_int(STR("ReturnValue"), -1));
            }
        }
        engine_srand()(GetTickCount());
    }
    const bool ok = v.size() == 8 && std::equal(v.begin(), v.begin() + 4, v.begin() + 4) && !(v[0] == v[1] && v[1] == v[2]);
    if (!ok) bump("engine_rand_unseedable");
    std::string vals = "[";
    for (size_t i = 0; i < v.size(); ++i) vals += (i ? "," : "") + std::to_string(v[i]);
    log().write("coop_engine_rand", JsonObj().add("crt", engine_srand() != nullptr).add("seedable", ok).raw("values", vals + "]"), s.battle.turn);
}

} // namespace

namespace {

std::wstring function_path(UFunction* f)
{
    const std::string full = ue::full_name(f);   // « Function /Game/…:Nom »
    const auto sp = full.find(' ');
    return sp == std::string::npos ? std::wstring{} : ue::from_utf8(full.substr(sp + 1));
}

// Étapes d'un script (compétence de héros ou ennemi) où un choix au hasard peut se faire (ThunderFall : OnActionEffect choisit la cible puis
// frappe, dans le même appel). Écartés : l'ubergraph (celui de StandardSkill tourne à chaque image pendant la compétence,
// 368 fois par ThunderFall : le rang de ses graines dépendrait du nombre d'images), ce que l'interface interroge en continu,
// seulement chez le joueur qui choisit (sauf « Random »), le tick et les signatures de délégués.
bool script_step(const std::string& name)
{
    if (name.find("__") != std::string::npos ||   // chronologies (à chaque image), délégués
         name.rfind("ExecuteUbergraph", 0) == 0 || name == "ReceiveTick" || name == "UserConstructionScript") return false;
    if (name.find("Random") != std::string::npos) return true;
    for (const char* p : {"Validate", "Get", "Is", "Can", "Has", "Should"}) if (name.rfind(p, 0) == 0) return false;
    return true;
}

// Accroche les fonctions voulues d'une classe et de ses parentes jusqu'à stop (exclue) ; journalise ses fonctions une fois.
template <class Want, class Make>
bool watch_class(UObject* o, const std::set<std::string>& stop, Want want, Make make)
{
    static std::set<std::wstring> watched;
    static std::set<std::string> logged;
    bool changed = false;
    int depth = 0;
    for (RC::Unreal::UStruct* st = o->GetClassPrivate(); st && depth < 12; st = st->GetSuperStruct(), ++depth) {
        const std::string cls = ue::short_name(st);
        if (stop.count(cls)) break;
        std::string names;
        std::vector<std::pair<std::string, UFunction*>> fns;
        for (UFunction* f : RC::Unreal::TFieldRange<UFunction>(st, RC::Unreal::EFieldIterationFlags::IncludeDeprecated)) fns.emplace_back(ue::short_name(f), f);
        for (const auto& [name, f] : fns) {
            if (names.size() < 6000) names += (names.empty() ? "" : " ") + name;
            if (!want(cls, name)) continue;
            const std::wstring path = function_path(f);
            if (path.empty()) continue;
            changed = true;
            if (watched.insert(path).second) HookBus::get().pre(path, make(name));
            else HookBus::get().recheck(path);
        }
        if (logged.insert(cls).second && cls.rfind("BP_jRPG_", 0) != 0) log().write("coop_random_class", JsonObj().add("class", cls).add("functions", names), s.battle.turn);
    }
    return changed;
}

// Diagnostic : héros effacé du combat par Renoir (Skill_5). Il quitte PlayerCharacters et DeadPlayerCharacters sans être mort,
// et la réparation ne sait pas le retirer (« extra », fixed false, vu le 2026-12-28). Fonctions candidates du gestionnaire de
// combat, des personnages et de leurs stats : journalisées une fois avec leurs paramètres, puis à chaque appel.
void probe_hero_removal()
{
    static bool done = false;
    if (done) return;
    done = true;
    UObject* hero = nullptr;
    for (UObject* h : game::players()) { hero = h; break; }
    const std::vector<std::string> needles = {"remove", "banish", "vanish", "erase", "exile", "eject", "unspawn", "despawn", "disappear", "leave", "withdraw", "gommage"};
    for (UObject* o : {game::battle_manager(), hero, game::stats(hero)}) {
        if (!o) continue;
        std::string list;
        for (const auto& name : game::function_names(o, needles, 120)) {
            UFunction* f = o->GetFunctionByNameInChain(ue::from_utf8(name).c_str());
            if (!f) continue;
            std::string params;
            for (RC::Unreal::FProperty* p : RC::Unreal::TFieldRange<RC::Unreal::FProperty>(f, RC::Unreal::EFieldIterationFlags::IncludeDeprecated)) {
                const std::string pn = ue::to_utf8(p->GetName());
                if (pn.rfind("CallFunc", 0) == 0 || pn.rfind("K2Node", 0) == 0 || pn.rfind("Temp", 0) == 0 || pn.rfind("local", 0) == 0) continue;
                params += (params.empty() ? "" : ",") + pn;
            }
            list += (list.empty() ? "" : " ") + name + "(" + params + ")";
            const std::wstring path = function_path(f);
            if (path.rfind(L"/Game/", 0) != 0 || name.find("Buff") != std::string::npos || name.find("Input") != std::string::npos || name.find("Widget") != std::string::npos) continue;
            HookBus::get().pre(path, [name](HookCtx& ctx, UFunction*) {
                auto& b = s.battle;
                if (s.role == Role::Solo || !b.active || b.turn == 0 || !on_game_thread() || ++b.removal_logs > 60) return;
                log().write("coop_removal_call", JsonObj().add("fn", name).add("self", game::char_class(ctx.Context)).raw("frames", trace_frames(ctx.TheStack.PreviousFrame(), 6)), b.turn);
            });
        }
        log().write("coop_removal_functions", JsonObj().add("class", game::char_class(o)).add("functions", list), s.battle.turn);
    }
    HookBus::get().try_register();
}

bool watch_enemy(UObject* e)
{
    if (!e || !s.battle.ai_classes.insert(game::char_class(e)).second) return false;
    // Classes de base (BP_jRPG_*) : le choix d'action seulement. Classes propres à l'ennemi : chaque étape, car certains
    // choisissent leur attaque bien après PerformActionByAI (Gardien des masques : SkillBehavior ≈ 5 s plus tard, après
    // l'action de son masque ; 8 coups chez l'hôte, 6 chez le client le 2026-12-28).
    const auto want = [](const std::string& cls, const std::string& n) { return n == "PerformActionByAI" || (cls.rfind("BP_jRPG_", 0) != 0 && script_step(n)); };
    return watch_class(e, {"Character", "Pawn", "Actor"}, want, [](const std::string& name) -> HookFn {
        const std::string why = name == "PerformActionByAI" ? "ai" : "enemy:" + name;
        return [why](HookCtx& ctx, UFunction*) { if (const int spot = cached_enemy_spot(ctx.Context); spot >= 0) seed_engine_random(why, spot); };
    });
}

// Scripts de compétence des héros (cibles des rebonds de ThunderFall : choisies pendant l'animation, pas au lancement).
bool watch_skill(UObject* script)
{
    if (!script || !s.battle.ai_classes.insert(game::char_class(script)).second) return false;
    return watch_class(script, {"BP_Battle_SkillScript_C", "Actor"}, [](const std::string&, const std::string& n) { return script_step(n); }, [](const std::string& name) -> HookFn {
        const std::string why = "skill:" + name;
        return [why](HookCtx&, UFunction*) { if (!s.enemy_turn) seed_engine_random(why, -1); };
    });
}

} // namespace

// Accroche les fonctions où se font les choix par Array_Random. Dès la mise en place du combat : un ennemi qui joue en
// premier choisit ≈ 0,03 s après son début de tour (accroché au tour 1 : trop tard, vu sur Renoir le 2026-12-28), et
// BM.Enemies n'est rempli qu'une image avant ; ses acteurs existent plus d'une seconde avant. Puis à chaque tour
// (invocations) et après le lancement d'une compétence encore jamais vue.
void enemy_ai_hooks_tick()
{
    auto& b = s.battle;
    if (s.role == Role::Solo || !s.engine_rand) return;
    static double next_scan = 0;
    bool changed = false, scan_skills = false;
    if (b.active && b.turn > 0) {
        if (b.skill_scan) { b.skill_scan = false; scan_skills = true; }
        if (b.ai_hooks_turn != b.turn) {
            b.ai_hooks_turn = b.turn;
            if (b.turn == 1) { probe_engine_random(); probe_hero_removal(); scan_skills = true; }
            for (UObject* e : game::enemies()) changed |= watch_enemy(e);
        } else if (!scan_skills) return;
    } else {
        if (!setup_window()) return;
        for (UObject* e : game::enemies()) changed |= watch_enemy(e);
        if (s.now >= next_scan || next_scan > s.now + 5.0) {
            next_scan = s.now + 0.2;
            if (HookBus::get().pending()) changed = true;   // classe trouvée mais pas encore prête : réessayer sans attendre
            for (UObject* e : game::instances_of(STR("BP_jRPG_Enemy_Battle_Base_C"))) changed |= watch_enemy(e);
        }
    }
    if (scan_skills) for (UObject* k : game::instances_of(STR("BP_Battle_SkillScript_C"))) changed |= watch_skill(k);
    if (changed) HookBus::get().try_register();
}

void record_hit_target(int hero_spot, int enemy_spot, const std::string& frames)
{
    auto& b = s.battle;
    if (hero_spot < 0 || hero_spot >= kHitTargetSpots || enemy_spot < 0) return;
    const std::string stream = hit_targets_stream(hero_spot);
    const uint32_t key = fnv32(stream);
    const uint16_t rank = b.draw_rank[key]++;
    b.stream_names.emplace(key, stream);
    b.local_draws[b.turn][(static_cast<uint64_t>(key) << 16) | rank] = enemy_spot;
    bump("hero_hits_recorded");
    if (++b.hit_target_logs <= 400)
        log().write("coop_hero_hit", JsonObj().add("hero", hero_spot).add("hit", static_cast<int>(rank)).add("enemy", enemy_spot).raw("frames", frames), b.turn);
    if (s.role == Role::Host) broadcast(proto::Draws{b.id, b.turn, {{key, rank, static_cast<double>(enemy_spot)}}});
}

// Client : séquences de cibles d'un tour comparées à celles de l'hôte, puis retirées des tirages (ni tirages faux ni
// écarts de nombre dans compare_draws).
void compare_hit_targets(uint32_t turn, std::map<uint64_t, double>& mine, std::map<uint64_t, double>& host)
{
    for (int spot = 0; spot < kHitTargetSpots; ++spot) {
        const uint32_t key = fnv32(hit_targets_stream(spot));
        auto take = [key](std::map<uint64_t, double>& m) {
            std::vector<int> seq;   // dans l'ordre des rangs (clé = flux << 16 | rang)
            for (auto it = m.lower_bound(static_cast<uint64_t>(key) << 16); it != m.end() && static_cast<uint32_t>(it->first >> 16) == key;) {
                seq.push_back(static_cast<int>(it->second));
                it = m.erase(it);
            }
            return seq;
        };
        const std::vector<int> l = take(mine), h = take(host);
        if (l.empty() && h.empty()) continue;
        bump("hero_hit_sequences_checked");
        if (l == h) continue;
        auto arr = [](const std::vector<int>& v) {
            std::string r = "[";
            for (size_t i = 0; i < v.size(); ++i) r += (i ? "," : "") + std::to_string(v[i]);
            return r + "]";
        };
        std::vector<int> ls = l, hs = h;
        std::sort(ls.begin(), ls.end());
        std::sort(hs.begin(), hs.end());
        bump("skill_target_mismatches");
        log().write("coop_skill_targets_mismatch", JsonObj().add("hero", spot).raw("local", arr(l)).raw("host", arr(h))
                                                       .add("same_count", l.size() == h.size()).add("same_set", ls == hs), turn);
    }
}

// Client : compare les tirages de gameplay d'un tour terminé avec ceux de l'hôte (même flux, même rang, même valeur).
void compare_draws(uint32_t turn)
{
    auto& mine = s.battle.local_draws[turn];
    auto& host = s.battle.host_draws[turn];
    compare_hit_targets(turn, mine, host);
    auto name = [](uint64_t k) {
        auto it = s.battle.stream_names.find(static_cast<uint32_t>(k >> 16));
        return it != s.battle.stream_names.end() ? it->second : std::to_string(k >> 16);
    };
    // Nombre de tirages par flux de chaque côté : un tirage au-delà du dernier rang de l'autre côté vient d'un
    // coup en plus (le nombre de coups d'une compétence varie d'un run à l'autre, même en solo : GAME-INTERNALS §15),
    // pas d'un tirage faux. Compté à part (draw_count_diffs) ; l'état complet de l'hôte corrige ses effets.
    std::map<uint32_t, uint16_t> mine_n, host_n;
    for (auto& [k, v] : mine) { auto& n = mine_n[static_cast<uint32_t>(k >> 16)]; n = std::max<uint16_t>(n, static_cast<uint16_t>((k & 0xFFFF) + 1)); }
    for (auto& [k, v] : host) { auto& n = host_n[static_cast<uint32_t>(k >> 16)]; n = std::max<uint16_t>(n, static_cast<uint16_t>((k & 0xFFFF) + 1)); }
    auto tail = [](const std::map<uint32_t, uint16_t>& other, uint64_t k) {
        auto it = other.find(static_cast<uint32_t>(k >> 16));
        return (k & 0xFFFF) >= (it == other.end() ? 0u : it->second);
    };
    for (auto& [k, v] : mine) {
        auto it = host.find(k);
        if (it == host.end() && tail(host_n, k)) {
            bump("draw_count_diffs");
            log().write("coop_draw_count_diff", JsonObj().add("stream", name(k)).add("rank", static_cast<int>(k & 0xFFFF)).add("extra", "local"), turn);
        } else if (it == host.end() || std::fabs(it->second - v) > 1e-9) {
            bump("draw_mismatches");
            log().write("coop_draw_mismatch", JsonObj().add("stream", name(k)).add("rank", static_cast<int>(k & 0xFFFF)).add("local", v)
                                                  .add("host_has", it != host.end()).add("host", it != host.end() ? it->second : 0.0), turn);
        }
    }
    for (auto& [k, v] : host) {
        if (mine.count(k)) continue;
        if (tail(mine_n, k)) {
            bump("draw_count_diffs");
            log().write("coop_draw_count_diff", JsonObj().add("stream", name(k)).add("rank", static_cast<int>(k & 0xFFFF)).add("extra", "host"), turn);
            continue;
        }
        bump("draw_mismatches");
        log().write("coop_draw_mismatch", JsonObj().add("stream", name(k)).add("rank", static_cast<int>(k & 0xFFFF)).add("local_has", false).add("host", v), turn);
    }
    s.battle.local_draws.erase(turn);
    s.battle.host_draws.erase(turn);
}

// --- Mise en place du combat (D30) ---------------------------------------------------------

void setup_reset(uint64_t seed, bool seeded, const std::string& source)
{
    s.setup = SetupDraws{};
    s.setup.open = true;
    s.setup.opened_at = s.now;
    s.setup.seed = seed;
    s.setup.seeded = seeded;
    s.setup.source = source;
    log().write("coop_setup_open", JsonObj().add("seeded", seeded).add("source", source).add("seed", std::to_string(seed)).add("enabled", s.setup_draws));
}

// Hôte : graine du prochain combat choisie dès son lancement (avis précoce d'un combat de la carte, ou StartBattleNEW,
// commun à tous les lancements). host_turn_start la reprend pour le BattleStart : mise en place et tours, même graine.
void host_setup_open(bool notice)
{
    const auto& u = s.setup;
    const bool recent = u.open && s.now - u.opened_at < 30.0;
    // Avis précoce : StartBattleNEW a pu passer juste avant (même combat). StartBattleNEW : fenêtre gardée seulement si
    // elle vient de l'avis précoce de ce combat.
    const bool keep = recent && (notice ? true : (u.from_notice && !u.bm_started));
    if (!keep) {
        const uint64_t seed = s.fixed_seed ? *s.fixed_seed
                                           : splitmix64((static_cast<uint64_t>(GetTickCount64()) << 20) ^ s.session_id ^ (static_cast<uint64_t>(s.next_battle_id) << 40));
        setup_reset(seed, true, notice ? "host notice" : "host StartBattleNEW");
        s.setup.from_notice = notice;
    }
    if (!notice) s.setup.bm_started = true;
}

// Client : graine du combat de l'hôte, si elle est déjà connue au lancement du combat ici (combat lancé par le mod après
// le BattleStart, ou engagé par le pion suiveur après l'avis précoce). Sinon tirages laissés au jeu (réparés au tour 1).
void client_setup_open()
{
    const proto::BattleStart* p = nullptr;
    std::string src = "none";
    if (s.pending_start) { p = &*s.pending_start; src = "pending BattleStart"; }
    else if (s.last_start && s.last_start->battle_id == s.battle.id && s.battle.turn == 0 && !s.battle.finalized) { p = &*s.last_start; src = "BattleStart"; }
    else if (s.early_start && s.now - s.early_start_at < 30.0 && s.early_start->rng_seed != 0) { p = &*s.early_start; src = "notice"; }
    setup_reset(p ? p->rng_seed : 0, p && p->rng_seed != 0, src);
    s.setup.bm_started = true;
}

// Fin de la mise en place (tour 1, ou fin de combat) : ses tirages deviennent ceux du « tour 0 » du combat.
void setup_close()
{
    if (!s.setup.open) return;
    s.setup.open = false;
    for (auto& [k, v] : s.setup.draws) s.battle.local_draws[0][k] = v;
    for (auto& [k, n] : s.setup.names) s.battle.stream_names.emplace(k, n);
    log().write("coop_setup_closed", JsonObj().add("draws", static_cast<int>(s.setup.draws.size())).add("seeded", s.setup.seeded)
                                         .add("source", s.setup.source), s.battle.turn);
}

// Client, tour 1 : tirages de la mise en place comparés à ceux de l'hôte (publiés avec son BattleStart). Un hôte plus
// ancien (ou un enregistrement d'avant D30) n'en publie pas : rien à comparer.
void compare_setup_draws()
{
    auto& b = s.battle;
    if (!b.host_draws.count(0) || !s.setup_draws || !s.setup.seeded) {
        log().write("coop_setup_draws_unverified", JsonObj().add("local", static_cast<int>(b.local_draws[0].size())).add("host_published", b.host_draws.count(0) > 0)
                                                       .add("seeded", s.setup.seeded).add("enabled", s.setup_draws), b.turn);
        b.local_draws.erase(0);
        b.host_draws.erase(0);
        return;
    }
    compare_draws(0);
}

// Client, tour 1 : mécaniques propres des héros (roue de Monoco, taches de Lune…) comparées à l'hôte avant toute
// réparation. Chaque champ différent compte (start_mech_diffs) ; position de départ de la roue journalisée des deux côtés.
void check_start_mech(const proto::StateSync& mine, const proto::StateSync& host)
{
    for (const auto& h : host.units) {
        const proto::UnitState* m = nullptr;
        for (const auto& x : mine.units) if (x.unit.kind == h.unit.kind && x.unit.spot == h.unit.spot) { m = &x; break; }
        if (!m || h.unit.kind != proto::ActorKind::Hero) continue;
        for (const auto& hf : h.mech) {
            const proto::MechField* mf = nullptr;
            for (const auto& x : m->mech) if (x.name == hf.name) { mf = &x; break; }
            const bool differs = !mf || mf->value != hf.value;
            if (differs) bump("start_mech_diffs");
            if (differs || hf.name.find("Starting_Position") != std::string::npos || hf.name.find("CurrentMeter") != std::string::npos)
                log().write("coop_start_mech", JsonObj().add("unit", h.cls).add("field", hf.name).add("host", hf.value)
                                                   .add("local", mf ? mf->value : -1).add("same", !differs), 1);
        }
    }
}

// Mécanique propre (champs des composants *Mechanic* / StainHolder) différente pour au moins un héros.
bool mech_differs(const proto::StateSync& mine, const proto::StateSync& host)
{
    for (const auto& h : host.units) {
        if (h.unit.kind != proto::ActorKind::Hero) continue;
        for (const auto& m : mine.units) {
            if (m.unit.kind != h.unit.kind || m.unit.spot != h.unit.spot) continue;
            if (m.mech.size() != h.mech.size()) return true;
            for (size_t i = 0; i < h.mech.size(); ++i)
                if (m.mech[i].name != h.mech[i].name || m.mech[i].value != h.mech[i].value) return true;
        }
    }
    return false;
}

// Tirage hors des tours d'un combat. Dans la fenêtre de mise en place, avec la graine : valeur dérivée (D30). Sinon,
// tirage de gameplay laissé au jeu, compté (setup_draws_natural) : il peut différer d'une machine à l'autre.
// Hors combat et hors fenêtre (exploration) : jamais touché ni compté.
void offturn_draw(HookCtx& ctx, UFunction* f, RandomKind kind, const std::string& fname)
{
    const bool window = setup_window();
    if (!window && !s.battle.active) return;
    const std::string stream = gameplay_stream(ctx, fname, true);
    if (stream.empty()) return;
    if (window && s.setup.seeded && s.setup_draws && draw_allowed(stream)) { replace_draw(ctx, f, kind, stream, true); return; }
    bump("setup_draws_natural");
    if (++s.setup.natural_logs <= 40)
        log().write("coop_draw_offturn", JsonObj().add("stream", stream).add("value", natural_value(ctx, kind)).add("window", window)
                                             .add("seeded", s.setup.seeded).add("enabled", s.setup_draws), s.battle.turn);
}

} // namespace e33::coop::detail
