/* test.h - minimal test scaffolding shared by the test files. */
#ifndef QW_TEST_H
#define QW_TEST_H

#include <stdio.h>
#include <string.h>

extern int qw_checks;
extern int qw_failures;

#define CHECK(cond) do { \
        qw_checks++; \
        if (!(cond)) { \
            qw_failures++; \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        } \
    } while (0)

#define CHECK_STR(got, want) do { \
        qw_checks++; \
        if (strcmp((got), (want)) != 0) { \
            qw_failures++; \
            printf("FAIL %s:%d: got \"%s\", want \"%s\"\n", \
                   __FILE__, __LINE__, (got), (want)); \
        } \
    } while (0)

void test_config(void);
void test_detector(void);
void test_events(void);

#endif /* QW_TEST_H */
