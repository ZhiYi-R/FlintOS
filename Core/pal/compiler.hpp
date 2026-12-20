/**
 * @file Core/pal/compiler.hpp
 * @brief Architecture-safe compiler optimization macros (C++11-compatible).
 */
#pragma once

#if defined(__arm__) && defined(__ARM_ARCH_ISA_ARM) && defined(__GNUC__)
#define FLINT_HOT_ARM          __attribute__((target("arm"), optimize("O2")))
#define FLINT_HOT_ARM_NOINLINE __attribute__((noinline, target("arm"), optimize("O2")))
#define FLINT_HOT_ARM_NODIST   __attribute__((target("arm"), optimize("O2", "no-tree-loop-distribute-patterns")))
#else
#define FLINT_HOT_ARM
#define FLINT_HOT_ARM_NOINLINE
#define FLINT_HOT_ARM_NODIST
#endif
