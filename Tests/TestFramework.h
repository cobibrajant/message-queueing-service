#pragma once

#include <stdio.h>

// CHECK: beleži grešku i nastavlja; REQUIRE: beleži grešku i izlazi iz testa; RUN_TEST: pokreće void fn() i ispisuje PASS/FAIL.
// Brojači su definisani u Tests.cpp.

extern int g_testsRun;
extern int g_testsFailed;
extern int g_failedChecks;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            printf("    FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);           \
            g_failedChecks++;                                                    \
        }                                                                        \
    } while (0)

#define REQUIRE(cond)                                                            \
    do {                                                                         \
        if (!(cond)) {                                                           \
            printf("    FAIL %s:%d: %s (test prekinut)\n", __FILE__, __LINE__, #cond); \
            g_failedChecks++;                                                    \
            return;                                                              \
        }                                                                        \
    } while (0)

#define RUN_TEST(fn)                                                             \
    do {                                                                         \
        int before_ = g_failedChecks;                                            \
        fn();                                                                    \
        g_testsRun++;                                                            \
        if (g_failedChecks == before_) {                                         \
            printf("  [PASS] %s\n", #fn);                                        \
        } else {                                                                 \
            printf("  [FAIL] %s\n", #fn);                                        \
            g_testsFailed++;                                                     \
        }                                                                        \
    } while (0)
