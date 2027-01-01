// Test runner only, for rest-test.ps1: what the game does when somebody rests at an expedition flag (D67). Reads and logs, changes nothing.
#pragma once

#include "../common/minijson.hpp"
#include "../hooks/hookbus.hpp"

namespace e33::testrunner::rest_watch {

// {"do":"rest","what":"calls"}     which functions of the game call which, from the flag and its menu on, and who touches the lists of beaten enemies: rest_calls_N.jsonl
// {"do":"rest","what":"hurt"}      every hero down to half health
// {"do":"rest","what":"watch"}     logs those functions as they run, and health, items and beaten enemies whenever they change, until F9
// True when it is over.
bool step(HookBus& bus, const json::Value& st, bool first, double t);

} // namespace e33::testrunner::rest_watch
