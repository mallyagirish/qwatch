/* test_main.c - run all unit tests for the portable core. */
#include <stdio.h>

#include "test.h"

int qw_checks = 0;
int qw_failures = 0;

int main(void)
{
    test_config();
    test_detector();
    test_events();
    printf("%d checks, %d failure(s)\n", qw_checks, qw_failures);
    if (qw_failures == 0)
        printf("ALL TESTS PASSED\n");
    return qw_failures ? 1 : 0;
}
