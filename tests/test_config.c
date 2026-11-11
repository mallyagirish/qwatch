/* test_config.c - config parser and quantity/filter helpers. */
#include "test.h"
#include "config.h"

void test_config(void)
{
    qw_config cfg;
    char err[256];
    unsigned long kb;

    /* empty text = defaults */
    CHECK(qw_config_parse_string(&cfg, "", err, sizeof err) == 0);
    CHECK(cfg.interval_ms == 1000);
    CHECK(cfg.cpu_threshold_pct == 90.0);
    CHECK(cfg.mem_threshold_kb == 0);
    CHECK(cfg.sustain_samples == 5);
    CHECK(cfg.enforce == 0);
    CHECK_STR(cfg.log_path, "qwatch.jsonl");

    /* a full file, with comments and loose spacing */
    CHECK(qw_config_parse_string(&cfg,
        "# a comment\n"
        "interval_ms = 250\n"
        "cpu_threshold_pct=55.5\n"
        "mem_threshold = 512M\n"
        "sustain_samples = 4\n"
        "clear_samples = 2\n"
        "enforce = on\n"
        "log_file = /tmp/events.jsonl\n"
        "watch = hog, vllm\n"
        "ignore = qwatch\n",
        err, sizeof err) == 0);
    CHECK(cfg.interval_ms == 250);
    CHECK(cfg.cpu_threshold_pct == 55.5);
    CHECK(cfg.mem_threshold_kb == 512UL * 1024UL);
    CHECK(cfg.sustain_samples == 4);
    CHECK(cfg.clear_samples == 2);
    CHECK(cfg.enforce == 1);
    CHECK_STR(cfg.log_path, "/tmp/events.jsonl");
    CHECK(cfg.watch_count == 2);
    CHECK_STR(cfg.watch[0], "hog");
    CHECK_STR(cfg.watch[1], "vllm");
    CHECK(cfg.ignore_count == 1);

    /* watch/ignore decisions */
    CHECK(qw_config_watched(&cfg, "hog") == 1);
    CHECK(qw_config_watched(&cfg, "other") == 0);
    CHECK(qw_config_watched(&cfg, "qwatch") == 0);

    /* with no watch list, everything but the ignore list is watched */
    CHECK(qw_config_parse_string(&cfg, "ignore = self\n",
                                 err, sizeof err) == 0);
    CHECK(qw_config_watched(&cfg, "anything") == 1);
    CHECK(qw_config_watched(&cfg, "self") == 0);

    /* errors: unknown key, bad number, missing '=' */
    CHECK(qw_config_parse_string(&cfg, "bogus_key = 1\n",
                                 err, sizeof err) == -1);
    CHECK(strstr(err, "line 1") != NULL);
    CHECK(qw_config_parse_string(&cfg, "interval_ms = soon\n",
                                 err, sizeof err) == -1);
    CHECK(qw_config_parse_string(&cfg, "interval_ms 250\n",
                                 err, sizeof err) == -1);
    CHECK(qw_config_parse_string(&cfg, "enforce = maybe\n",
                                 err, sizeof err) == -1);

    /* quantities */
    CHECK(qw_parse_kb("1024", &kb) == 0 && kb == 1024);
    CHECK(qw_parse_kb("10K", &kb) == 0 && kb == 10);
    CHECK(qw_parse_kb("512M", &kb) == 0 && kb == 512UL * 1024UL);
    CHECK(qw_parse_kb("2G", &kb) == 0 && kb == 2UL * 1024UL * 1024UL);
    CHECK(qw_parse_kb("", &kb) == -1);
    CHECK(qw_parse_kb("lots", &kb) == -1);
    CHECK(qw_parse_kb("12X", &kb) == -1);
    CHECK(qw_parse_kb("12MB", &kb) == -1);
}
