set(TARGET E33Coop)

add_library(${TARGET} SHARED
    src/dllmain.cpp
    ../hooks/ue.cpp
    ../hooks/log.cpp
    ../hooks/hookbus.cpp
    ../hooks/game.cpp
    ../hooks/reflect.cpp
    ../testrunner/runner.cpp
    ../testrunner/hero_walk.cpp
    ../testrunner/measure.cpp
    ../sync/coop.cpp
    ../sync/coop_draws.cpp
    ../sync/armor.cpp
    ../sync/frost.cpp
    ../sync/bleed.cpp
    ../sync/fixed_hit.cpp
    ../sync/shock.cpp
    ../sync/ward.cpp
    ../sync/duel.cpp
    ../sync/coop_turns.cpp
    ../sync/coop_defense.cpp
    ../sync/coop_battle_end.cpp
    ../sync/victory.cpp
    ../sync/coop_hooks.cpp
    ../sync/coop_steam.cpp
    ../sync/coop_remote.cpp
    ../sync/coop_tick.cpp
    ../sync/explore.cpp
    ../sync/explore_join.cpp
    ../sync/explore_follow.cpp
    ../sync/explore_own.cpp
    ../sync/explore_enemies.cpp
    ../sync/explore_free.cpp
    ../sync/explore_pose.cpp
    ../sync/explore_replay.cpp
    ../sync/explore_shots.cpp
    ../sync/explore_maps.cpp
    ../sync/explore_narrative.cpp
    ../sync/explore_together.cpp
    ../sync/explore_worldhash.cpp
    ../sync/explore_repair.cpp
    ../sync/explore_hooks.cpp
    ../sync/mount.cpp
    ../sync/builds.cpp
    ../sync/coopsave.cpp
    ../sync/intent.cpp
    ../sync/state.cpp
    ../sync/presence.cpp
    ../sync/four.cpp
    ../sync/camera_watch.cpp
    ../sync/balance.cpp
    ../sync/fight_stats.cpp
    ../sync/skills.cpp
    ../sync/landed.cpp
    ../sync/marks.cpp
    ../sync/hero_skills.cpp
    ../sync/pictos.cpp
    ../sync/update.cpp
    ../protocol/messages.cpp
    ../net/link.cpp
    ../net/udp.cpp
    ../net/steam.cpp
    ../ui/ui.cpp
    ../ui/overlay.cpp
    ../ui/options.cpp
    ../remote/remote.cpp
    ../remote/remote_proto.cpp
    ../ui/owners_ui.cpp
    ../ui/plates_ui.cpp
    ../ui/frozen_look.cpp
    ../ui/hero_menu.cpp
    ../ui/menu_lock.cpp
    ../ui/armor_menu.cpp
    ../ui/skill_texts.cpp
    ../ui/joinbutton.cpp
    ../common/version_name.cpp
)

# Version du mod : fichier VERSION à la racine (une seule source pour le build et la release).
file(STRINGS ${CMAKE_CURRENT_SOURCE_DIR}/../../VERSION E33COOP_VERSION LIMIT_COUNT 1)
string(STRIP "${E33COOP_VERSION}" E33COOP_VERSION)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/../../VERSION)
target_compile_definitions(${TARGET} PRIVATE E33COOP_VERSION="${E33COOP_VERSION}")

# The number of the GitHub build, only in the one file that needs it: everything else stays in the build cache.
if(DEFINED ENV{GITHUB_RUN_NUMBER})
    set(E33COOP_BUILD "b$ENV{GITHUB_RUN_NUMBER}")
else()
    set(E33COOP_BUILD "local")
endif()
set_source_files_properties(../common/version_name.cpp PROPERTIES COMPILE_DEFINITIONS "E33COOP_BUILD=\"${E33COOP_BUILD}\"")

target_compile_features(${TARGET} PRIVATE cxx_std_23)
target_include_directories(${TARGET} PRIVATE ../common ../hooks ../testrunner ../sync ../protocol ../net ../ui ../remote)
if(MSVC)
    target_compile_options(${TARGET} PRIVATE /utf-8)
endif()
target_link_libraries(${TARGET} PUBLIC UE4SS ws2_32 shell32 bcrypt winhttp)

# Names of the functions by place, for reading crash files. Goes next to the DLL in the build folder and isn't shipped.
target_link_options(${TARGET} PRIVATE /MAP)
