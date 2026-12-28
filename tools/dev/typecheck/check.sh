#!/bin/bash
# Quick type check of one file without Windows or the Unreal SDK (pip install ziglang): bash tools/dev/typecheck/check.sh sync/state.cpp [lines]
# The stubs are incomplete. Errors that only name FindAllOf, TFieldRange, EFieldIterationFlags, RegisterHook, CastField, F*Property,
# FName::ToString, FNAME_Add, FScriptMap or StaticConstructObject are expected. Compare with the same file before your change.
R=$(cd "$(dirname "$0")/../../.." && pwd)
python3 -m ziglang c++ -target x86_64-windows-gnu -std=c++23 -fsyntax-only -ferror-limit=0 -DE33COOP_VERSION="\"$(tr -d '\r\n' < "$R/VERSION")\"" -DUNICODE -D_UNICODE -I"$R/tools/dev/typecheck/stub" -I"$R/native/common" "$R/native/$1" 2>&1 | grep error | sed "s#$R/##" | grep -v 'failed to rename' | sort -u | head -"${2:-15}"
