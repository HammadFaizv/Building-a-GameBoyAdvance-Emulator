#ifndef TEST_H
#define TEST_H

#include <stdio.h>
#include <string.h>
#include <stdlib.h>

extern int tests_run;
extern int tests_passed;
extern int tests_failed;
extern int _test_failed_flag;

#define TEST(name) static void test_##name(void)

#define RUN_TEST(name) do { \
    tests_run++; \
    _test_failed_flag = 0; \
    printf("  %-50s ", #name); \
    test_##name(); \
    if (_test_failed_flag) { \
        tests_failed++; \
    } else { \
        tests_passed++; \
        printf("PASS\n"); \
    } \
} while (0)

#endif