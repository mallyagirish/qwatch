/*
 * config.c - see config.h.
 */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "config.h"

void qw_config_defaults(qw_config *cfg)
{
    memset(cfg, 0, sizeof *cfg);
    cfg->interval_ms = 1000;
    cfg->cpu_threshold_pct = 90.0;
    cfg->mem_threshold_kb = 0;
    cfg->sustain_samples = 5;
    cfg->clear_samples = 3;
    cfg->enforce = 0;
    cfg->term_grace_ms = 2000;
    strcpy(cfg->log_path, "qwatch.jsonl");
}

static char *trim(char *s)
{
    char *end;
    while (*s && isspace((unsigned char)*s))
        s++;
    end = s + strlen(s);
    while (end > s && isspace((unsigned char)end[-1]))
        *--end = '\0';
    return s;
}

int qw_parse_kb(const char *s, unsigned long *out_kb)
{
    char *end;
    unsigned long long v;
    unsigned long long mult = 1;

    if (!s || !*s)
        return -1;
    v = strtoull(s, &end, 10);
    if (end == s)
        return -1;
    if (*end) {
        switch (*end) {
        case 'K': case 'k': mult = 1; break;
        case 'M': case 'm': mult = 1024ULL; break;
        case 'G': case 'g': mult = 1024ULL * 1024ULL; break;
        default: return -1;
        }
        end++;
        if (*end)
            return -1;
    }
    *out_kb = (unsigned long)(v * mult);
    return 0;
}

static int parse_bool(const char *s, int *out)
{
    if (!strcmp(s, "on") || !strcmp(s, "true") ||
        !strcmp(s, "yes") || !strcmp(s, "1")) {
        *out = 1;
        return 0;
    }
    if (!strcmp(s, "off") || !strcmp(s, "false") ||
        !strcmp(s, "no") || !strcmp(s, "0")) {
        *out = 0;
        return 0;
    }
    return -1;
}

static int parse_long(const char *s, long *out)
{
    char *end;
    long v = strtol(s, &end, 10);
    if (end == s || *end)
        return -1;
    *out = v;
    return 0;
}

static int parse_double(const char *s, double *out)
{
    char *end;
    double v = strtod(s, &end);
    if (end == s || *end)
        return -1;
    *out = v;
    return 0;
}

/* Split a comma-separated list of process names into cfg list slots. */
static int parse_names(const char *s, char list[][QW_NAME_MAX], int *count)
{
    char buf[512];
    char *tok, *save = NULL;

    if (strlen(s) >= sizeof buf)
        return -1;
    strcpy(buf, s);
    *count = 0;
    for (tok = strtok_r(buf, ",", &save); tok;
         tok = strtok_r(NULL, ",", &save)) {
        char *name = trim(tok);
        if (!*name)
            continue;
        if (*count >= QW_MAX_WATCH || strlen(name) >= QW_NAME_MAX)
            return -1;
        strcpy(list[*count], name);
        (*count)++;
    }
    return 0;
}

static int set_key(qw_config *cfg, const char *key, const char *val,
                   char *err, size_t errlen, int lineno)
{
    long lv;
    double dv;

#define BAD(...) do { \
        snprintf(err, errlen, "line %d: ", lineno); \
        snprintf(err + strlen(err), errlen - strlen(err), __VA_ARGS__); \
        return -1; \
    } while (0)

    if (!strcmp(key, "interval_ms")) {
        if (parse_long(val, &lv) || lv < 10)
            BAD("interval_ms must be an integer >= 10");
        cfg->interval_ms = (int)lv;
    } else if (!strcmp(key, "cpu_threshold_pct")) {
        if (parse_double(val, &dv) || dv <= 0.0)
            BAD("cpu_threshold_pct must be a positive number");
        cfg->cpu_threshold_pct = dv;
    } else if (!strcmp(key, "mem_threshold_kb") ||
               !strcmp(key, "mem_threshold")) {
        if (qw_parse_kb(val, &cfg->mem_threshold_kb))
            BAD("mem_threshold must be a size like 524288, 512M or 1G");
    } else if (!strcmp(key, "sustain_samples")) {
        if (parse_long(val, &lv) || lv < 1)
            BAD("sustain_samples must be an integer >= 1");
        cfg->sustain_samples = (int)lv;
    } else if (!strcmp(key, "clear_samples")) {
        if (parse_long(val, &lv) || lv < 1)
            BAD("clear_samples must be an integer >= 1");
        cfg->clear_samples = (int)lv;
    } else if (!strcmp(key, "enforce")) {
        if (parse_bool(val, &cfg->enforce))
            BAD("enforce must be on or off");
    } else if (!strcmp(key, "term_grace_ms")) {
        if (parse_long(val, &lv) || lv < 0)
            BAD("term_grace_ms must be an integer >= 0");
        cfg->term_grace_ms = (int)lv;
    } else if (!strcmp(key, "log_file")) {
        if (strlen(val) >= sizeof cfg->log_path)
            BAD("log_file path too long");
        strcpy(cfg->log_path, val);
    } else if (!strcmp(key, "watch")) {
        if (parse_names(val, cfg->watch, &cfg->watch_count))
            BAD("watch list is too long or has an over-long name");
    } else if (!strcmp(key, "ignore")) {
        if (parse_names(val, cfg->ignore, &cfg->ignore_count))
            BAD("ignore list is too long or has an over-long name");
    } else {
        BAD("unknown key '%s'", key);
    }
    return 0;

#undef BAD
}

int qw_config_parse_string(qw_config *cfg, const char *text,
                           char *err, size_t errlen)
{
    char *copy, *p, *save = NULL;
    int lineno = 0, rc = 0;

    qw_config_defaults(cfg);
    if (errlen)
        err[0] = '\0';

    copy = malloc(strlen(text) + 1);
    if (!copy) {
        snprintf(err, errlen, "out of memory");
        return -1;
    }
    strcpy(copy, text);

    for (p = strtok_r(copy, "\n", &save); p;
         p = strtok_r(NULL, "\n", &save)) {
        char *hash, *eq, *key, *val;
        lineno++;
        hash = strchr(p, '#');
        if (hash)
            *hash = '\0';
        p = trim(p);
        if (!*p)
            continue;
        eq = strchr(p, '=');
        if (!eq) {
            snprintf(err, errlen, "line %d: expected 'key = value'",
                     lineno);
            rc = -1;
            break;
        }
        *eq = '\0';
        key = trim(p);
        val = trim(eq + 1);
        if (set_key(cfg, key, val, err, errlen, lineno)) {
            rc = -1;
            break;
        }
    }
    free(copy);
    return rc;
}

int qw_config_load(qw_config *cfg, const char *path,
                   char *err, size_t errlen)
{
    FILE *f;
    char *buf;
    long size;
    int rc;

    f = fopen(path, "rb");
    if (!f) {
        snprintf(err, errlen, "cannot open %s", path);
        return -1;
    }
    fseek(f, 0, SEEK_END);
    size = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (size < 0)
        size = 0;
    buf = malloc((size_t)size + 1);
    if (!buf) {
        fclose(f);
        snprintf(err, errlen, "out of memory");
        return -1;
    }
    if (size > 0 && fread(buf, 1, (size_t)size, f) != (size_t)size) {
        free(buf);
        fclose(f);
        snprintf(err, errlen, "cannot read %s", path);
        return -1;
    }
    buf[size] = '\0';
    fclose(f);
    rc = qw_config_parse_string(cfg, buf, err, errlen);
    free(buf);
    return rc;
}

int qw_config_watched(const qw_config *cfg, const char *name)
{
    int i;
    for (i = 0; i < cfg->ignore_count; i++)
        if (!strcmp(cfg->ignore[i], name))
            return 0;
    if (cfg->watch_count == 0)
        return 1;
    for (i = 0; i < cfg->watch_count; i++)
        if (!strcmp(cfg->watch[i], name))
            return 1;
    return 0;
}
