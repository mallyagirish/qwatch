# qwatch - a tiny process watchdog for embedded targets.
#
#   make        build qwatch + qwatch-report for this (Linux) host
#   make test   build and run the unit tests for the portable core
#   make hog    build the synthetic runaway process used by the demo
#   make demo   end-to-end demo: watchdog vs. hog, then the report
#   make qnx    cross-build for QNX 8.0 with the SDP's qcc
#               (source qnxsdp-env.sh first; see PORTING.md)

CC       ?= cc
CFLAGS   ?= -O2 -g
CPPFLAGS += -Iinclude -Isrc -D_POSIX_C_SOURCE=200809L -D_DEFAULT_SOURCE
WARN      = -std=c99 -Wall -Wextra

CORE = src/config.c src/detector.c src/events.c

all: qwatch qwatch-report

qwatch: src/qwatch.c src/os_linux.c $(CORE)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -o $@ $^

qwatch-report: tools/qwatch-report.c
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -o $@ $^

hog: tools/hog.c
	$(CC) $(CFLAGS) $(WARN) -o $@ $^

test: test-qwatch
	./test-qwatch

test-qwatch: tests/test_main.c tests/test_config.c tests/test_detector.c \
             tests/test_events.c $(CORE)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -o $@ $^

# --- QNX 8.0 ---------------------------------------------------------
# qcc variant names look like gcc_ntox86_64 / gcc_ntoaarch64.
QNX_CPU ?= x86_64

qnx:
	@command -v qcc >/dev/null 2>&1 || { \
	    echo "error: qcc not found in PATH."; \
	    echo "Install QNX SDP 8.0 (free via QNX Everywhere) and run:"; \
	    echo "    source ~/qnx800/qnxsdp-env.sh"; \
	    echo "then re-run 'make qnx'. See PORTING.md."; exit 1; }
	@if [ -z "$$QNX_TARGET" ]; then \
	    echo "error: QNX_TARGET is not set - qnxsdp-env.sh not sourced."; \
	    echo "See PORTING.md."; exit 1; fi
	qcc -Vgcc_nto$(QNX_CPU) $(CPPFLAGS) $(WARN) -O2 \
	    -o qwatch-nto src/qwatch.c src/os_qnx.c $(CORE)
	qcc -Vgcc_nto$(QNX_CPU) $(CPPFLAGS) $(WARN) -O2 \
	    -o qwatch-report-nto tools/qwatch-report.c
	@echo "Built qwatch-nto and qwatch-report-nto for nto-$(QNX_CPU)."

demo: all hog
	./demo.sh

clean:
	rm -f qwatch qwatch-report hog test-qwatch qwatch-nto qwatch-report-nto

.PHONY: all test qnx demo clean
