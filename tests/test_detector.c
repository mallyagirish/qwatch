/* test_detector.c - the runaway state machine, fed synthetic samples. */
#include <string.h>

#include "test.h"
#include "detector.h"

#define MAX_EV 32

static qw_det_event g_ev[MAX_EV];
static int g_nev;

static void collect(const qw_det_event *ev, void *ctx)
{
    (void)ctx;
    if (g_nev < MAX_EV)
        g_ev[g_nev++] = *ev;
}

static qw_sample sample(pid_t pid, const char *name, double cpu,
                        unsigned long rss)
{
    qw_sample s;
    memset(&s, 0, sizeof s);
    s.pid = pid;
    strncpy(s.name, name, QW_NAME_MAX - 1);
    s.cpu_pct = cpu;
    s.rss_kb = rss;
    return s;
}

static qw_detector *make_det(void)
{
    qw_config cfg;
    qw_config_defaults(&cfg);
    cfg.cpu_threshold_pct = 50.0;
    cfg.mem_threshold_kb = 100000;
    cfg.sustain_samples = 3;
    cfg.clear_samples = 2;
    g_nev = 0;
    return qw_detector_new(&cfg, collect, NULL);
}

void test_detector(void)
{
    qw_detector *det;
    qw_sample s;
    int i;

    /* quiet process: nothing happens */
    det = make_det();
    for (i = 0; i < 10; i++) {
        s = sample(42, "idle", 5.0, 1000);
        qw_detector_update(det, &s, 1000 + i);
    }
    CHECK(g_nev == 0);
    CHECK(qw_detector_tracked(det) == 1);

    /* needs all 3 sustained samples to trip, then stays quiet */
    s = sample(42, "idle", 90.0, 1000);
    qw_detector_update(det, &s, 2000);
    qw_detector_update(det, &s, 2001);
    CHECK(g_nev == 0);
    qw_detector_update(det, &s, 2002);
    CHECK(g_nev == 1);
    CHECK(g_ev[0].type == QW_EV_RUNAWAY);
    CHECK(g_ev[0].pid == 42);
    CHECK(g_ev[0].breach_mask == QW_BREACH_CPU);
    CHECK(g_ev[0].first_over_ts == 2000);
    qw_detector_update(det, &s, 2003);
    qw_detector_update(det, &s, 2004);
    CHECK(g_nev == 1);  /* no duplicate events while it stays hot */

    /* one cool sample is not enough; two clear it */
    s = sample(42, "idle", 5.0, 1000);
    qw_detector_update(det, &s, 2005);
    CHECK(g_nev == 1);
    qw_detector_update(det, &s, 2006);
    CHECK(g_nev == 2);
    CHECK(g_ev[1].type == QW_EV_CLEARED);

    /* and it can trip again afterwards */
    s = sample(42, "idle", 90.0, 1000);
    for (i = 0; i < 3; i++)
        qw_detector_update(det, &s, 3000 + i);
    CHECK(g_nev == 3);
    CHECK(g_ev[2].type == QW_EV_RUNAWAY);
    qw_detector_free(det);

    /* memory-only breach */
    det = make_det();
    s = sample(7, "leaky", 2.0, 250000);
    for (i = 0; i < 3; i++)
        qw_detector_update(det, &s, 4000 + i);
    CHECK(g_nev == 1);
    CHECK(g_ev[0].breach_mask == QW_BREACH_MEM);
    CHECK(g_ev[0].peak_rss_kb == 250000);
    qw_detector_free(det);

    /* unknown CPU (-1) never trips on its own */
    det = make_det();
    s = sample(9, "new", -1.0, 10);
    for (i = 0; i < 10; i++)
        qw_detector_update(det, &s, 5000 + i);
    CHECK(g_nev == 0);
    qw_detector_free(det);

    /* a runaway that exits gets an EXITED event at sweep time */
    det = make_det();
    s = sample(11, "hog", 95.0, 10);
    for (i = 0; i < 3; i++)
        qw_detector_update(det, &s, 6000 + i);
    CHECK(g_nev == 1);
    {
        pid_t live[] = { 999 };  /* 11 is gone */
        qw_detector_sweep(det, live, 1, 6010);
    }
    CHECK(g_nev == 2);
    CHECK(g_ev[1].type == QW_EV_EXITED);
    CHECK(qw_detector_tracked(det) == 0);
    qw_detector_free(det);

    /* a live runaway survives the sweep untouched */
    det = make_det();
    s = sample(12, "hog", 95.0, 10);
    for (i = 0; i < 3; i++)
        qw_detector_update(det, &s, 7000 + i);
    {
        pid_t live[] = { 12 };
        qw_detector_sweep(det, live, 1, 7010);
    }
    CHECK(g_nev == 1);
    CHECK(qw_detector_tracked(det) == 1);
    qw_detector_free(det);

    /* pid reuse: same pid, new name closes the old incident */
    det = make_det();
    s = sample(13, "hog", 95.0, 10);
    for (i = 0; i < 3; i++)
        qw_detector_update(det, &s, 8000 + i);
    CHECK(g_nev == 1);
    s = sample(13, "sshd", 1.0, 10);
    qw_detector_update(det, &s, 8010);
    CHECK(g_nev == 2);
    CHECK(g_ev[1].type == QW_EV_EXITED);
    CHECK_STR(g_ev[1].name, "hog");
    qw_detector_free(det);
}
