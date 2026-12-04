/* Minimal test harness: CHECK counts failures, TEST_MAIN reports the result. */
#ifndef AMB_TESTLIB_H
#define AMB_TESTLIB_H

#include <stdio.h>

static int t_failed, t_checks;

#define CHECK(cond)                                                                                \
    do {                                                                                           \
        t_checks++;                                                                                \
        if (!(cond)) {                                                                             \
            t_failed++;                                                                            \
            fprintf(stderr, "%s:%d: FAIL: %s\n", __FILE__, __LINE__, #cond);                       \
        }                                                                                          \
    } while (0)

#define CHECK_EQ(a, b)                                                                             \
    do {                                                                                           \
        long _a = (long)(a), _b = (long)(b);                                                       \
        t_checks++;                                                                                \
        if (_a != _b) {                                                                            \
            t_failed++;                                                                            \
            fprintf(stderr, "%s:%d: FAIL: %s == %ld, expected %ld\n", __FILE__, __LINE__, #a,      \
                    _a, _b);                                                                       \
        }                                                                                          \
    } while (0)

#define RUN(fn)                                                                                    \
    do {                                                                                           \
        int _before = t_failed;                                                                    \
        fn();                                                                                      \
        printf("%s %s\n", t_failed == _before ? "ok  " : "FAIL", #fn);                             \
    } while (0)

#define TEST_DONE()                                                                                \
    do {                                                                                           \
        printf("%s: %d checks, %d failures\n", __FILE__, t_checks, t_failed);                      \
        return t_failed ? 1 : 0;                                                                   \
    } while (0)

#endif
