/**
 * @file Ports/sdl2/giac_global_x86_64_shim.h
 * @brief Host x86_64 shim for upstream KhiCAS global.cc:7607.
 *
 * Pre-includes giacPCH.h so every Giac header sees the exact same x86_64 ABI
 * (ref_count_t, DOUBLEVAL, alias_type) as all other translation units, then
 * undefines `x86_64` before global.cc's body so line 7607 dereferences
 * `*builtin_lexer_functions_[pos]` matching the `-DKHICAS` table at line 8765.
 */
#pragma once
#include "giacPCH.h"
#undef x86_64
