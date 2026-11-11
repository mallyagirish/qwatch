/*
 * config.h - qwatch configuration file parsing.
 *
 * The file is a flat list of "key = value" lines. '#' starts a comment.
 * See qwatch.conf.example for the full list of keys.
 */
#ifndef QW_CONFIG_H
#define QW_CONFIG_H

#include <stddef.h>
#include "qwatch.h"

#define QW_MAX_WATCH 16

typedef struct {
    int interval_ms;                 /* scan interval, default 1000 */
    double cpu_threshold_pct;        /* default 90.0 */
    unsigned long mem_threshold_kb;  /* default 0 = memory check off */
    int sustain_samples;             /* over-threshold samples before
                                        a process is declared runaway,
                                        default 5 */
    int clear_samples;               /* back-under samples before a
                                        runaway is declared cleared,
                                        default 3 */
    int enforce;                     /* terminate runaways, default 0 */
    int term_grace_ms;               /* SIGTERM grace before SIGKILL,
                                        default 2000 */
    char log_path[256];              /* default "qwatch.jsonl",
                                        "-" means stdout */
    char watch[QW_MAX_WATCH][QW_NAME_MAX];   /* if non-empty, only
                                                these process names */
    int watch_count;
    char ignore[QW_MAX_WATCH][QW_NAME_MAX];  /* never these names */
    int ignore_count;
} qw_config;

void qw_config_defaults(qw_config *cfg);

/*
 * Parse config text into cfg (which is reset to defaults first).
 * Returns 0 on success. On failure returns -1 and writes a message of
 * the form "line N: ..." into err.
 */
int qw_config_parse_string(qw_config *cfg, const char *text,
                           char *err, size_t errlen);

/* Load and parse a config file. Same return contract as above. */
int qw_config_load(qw_config *cfg, const char *path,
                   char *err, size_t errlen);

/* Should a process with this name be watched, per watch/ignore lists? */
int qw_config_watched(const qw_config *cfg, const char *name);

/*
 * Parse a byte quantity: plain number = KiB, or with a K/M/G suffix
 * (KiB/MiB/GiB). Returns 0 and sets *out_kb on success, -1 on junk.
 */
int qw_parse_kb(const char *s, unsigned long *out_kb);

#endif /* QW_CONFIG_H */
