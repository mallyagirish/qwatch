/*
 * detector.h - runaway-process detection state machine.
 *
 * Pure logic, no OS calls: the daemon feeds it one sample per process
 * per scan round and gets events back through a callback. A process is
 * declared a runaway after sustain_samples consecutive samples over
 * the CPU or memory threshold, and cleared after clear_samples
 * consecutive samples back under both. This hysteresis is the whole
 * point: short spikes are normal on an embedded target; a process that
 * stays hot is the fault you want paged about.
 */
#ifndef QW_DETECTOR_H
#define QW_DETECTOR_H

#include "qwatch.h"
#include "config.h"

typedef enum {
    QW_EV_RUNAWAY = 1,  /* sustained breach, incident opens */
    QW_EV_CLEARED,      /* back under threshold, incident closes */
    QW_EV_EXITED        /* process vanished while runaway */
} qw_det_event_type;

typedef struct {
    qw_det_event_type type;
    pid_t pid;
    char name[QW_NAME_MAX];
    double cpu_pct;              /* values from the latest sample */
    unsigned long rss_kb;
    double peak_cpu_pct;         /* peaks since the breach began */
    unsigned long peak_rss_kb;
    int breach_mask;             /* QW_BREACH_* of the latest sample */
    long first_over_ts;          /* when the current breach began */
    long event_ts;
} qw_det_event;

typedef void (*qw_event_fn)(const qw_det_event *ev, void *ctx);

typedef struct qw_detector qw_detector;

qw_detector *qw_detector_new(const qw_config *cfg, qw_event_fn cb,
                             void *ctx);
void qw_detector_free(qw_detector *det);

/* Feed one sample. now is seconds since the epoch. */
void qw_detector_update(qw_detector *det, const qw_sample *sample,
                        long now);

/*
 * Call once per scan round with the set of pids that are still alive.
 * Tracked processes missing from the set are closed out (a QW_EV_EXITED
 * event if they were runaway) and forgotten.
 */
void qw_detector_sweep(qw_detector *det, const pid_t *live, int nlive,
                       long now);

/* Number of processes currently tracked (for tests and stats). */
int qw_detector_tracked(const qw_detector *det);

#endif /* QW_DETECTOR_H */
