# Porting qwatch

qwatch is split into a portable core and a per-OS backend, so that
"porting" means "write one file", not "untangle the daemon".

| Part | Files | OS contact |
| --- | --- | --- |
| Daemon | `src/qwatch.c` | POSIX only (signals, nanosleep, stdio) |
| Detection state machine | `src/detector.c` | none |
| Config parser | `src/config.c` | none (file reading) |
| Event formatting | `src/events.c` | none |
| Backend interface | `src/os.h` | — |
| Linux backend | `src/os_linux.c` | `/proc/<pid>/stat` |
| QNX backend | `src/os_qnx.c` | procfs + `devctl()` |

A backend implements five functions: open/close, scan (report raw
CPU ticks + RSS for every process), ticks-per-second, and terminate.
Everything else — percentages, thresholds, hysteresis, events — is
shared, tested code.

## Building for QNX 8.0

You need the QNX Software Development Platform 8.0, free for
non-commercial use through QNX Everywhere (https://qnx.software):

1. Create a QNX account and download/install SDP 8.0.
2. Source the environment and build:

   ```console
   $ source ~/qnx800/qnxsdp-env.sh
   $ make qnx                    # x86_64 QEMU target
   $ make qnx QNX_CPU=aarch64    # Raspberry Pi 5 / aarch64 targets
   ```

   `make qnx` refuses to run without `qcc` in PATH and `QNX_TARGET`
   set, and tells you what is missing.
3. Put `qwatch-nto` in a QNX image (the SDP Quick Start Guide covers
   building and booting an x86_64 QEMU image), boot it, and run the
   same demo as on Linux: a config with low thresholds, a CPU hog,
   watch the JSONL events appear.
4. Work through the VERIFY list below; fix what the target tells you.

## The QNX backend, interface by interface

The backend follows the QNX Neutrino Programmer's Guide ("Controlling
processes via the /proc filesystem", "Finding out information about
the process"):

| Need | Linux | QNX |
| --- | --- | --- |
| Enumerate processes | readdir `/proc`, numeric names | same — procfs exposes one directory per pid |
| Process name | `/proc/<pid>/stat` comm | read `/proc/<pid>/cmdline` argv[0] |
| CPU time | utime+stime from stat | `devctl(DCMD_PROC_TIDSTATUS)` on `/proc/<pid>/as`, sum `procfs_status.sutime` over threads |
| Memory | rss field from stat | `devctl(DCMD_PROC_MAPINFO)`, sum segment sizes |
| Terminate | `kill()` SIGTERM/SIGKILL | same — POSIX signals |

Design decisions worth knowing:

* **CPU ticks are nanoseconds on QNX.** `qw_os_ticks_per_sec()`
  returns 1e9 from the QNX backend (100 from Linux), and the daemon's
  percentage math does not care.
* **RSS on QNX is "mapped KiB", not strict RSS.** MAPINFO sums every
  mapped segment (text, heap, stacks, shared libraries), so values
  read higher than a resident-only figure and are not comparable
  1:1 with the Linux backend's numbers. For threshold detection that
  bias is safe, and thresholds are per-deployment config anyway. If
  exact resident accounting is ever needed, `DCMD_PROC_PAGEDATA` is
  the documented refinement — it returns per-page data for the
  segments MAPINFO reports.
* **Per-thread CPU reads stop at the first ESRCH.** Threads come and
  go; a thread that exits mid-scan just ends the sum early. The next
  sample, 250 ms later, is complete again. The detector's sustain
  window makes this noise irrelevant.

## VERIFY on target (in order)

The QNX backend was written from the documentation without an SDP on
the build machine, so it has not been compiled yet. These are the
assumptions to check, roughly in the order the compiler and runtime
will complain about them:

1. **Headers/struct names.** `<sys/procfs.h>` provides
   `procfs_status`, `procfs_mapinfo`, and the `DCMD_PROC_TIDSTATUS` /
   `DCMD_PROC_MAPINFO` command names, and `devctl()` comes from
   `<devctl.h>`. If a name differs in SDP 8.0, this is where it shows.
2. **`sutime` units.** The code treats `procfs_status.sutime` as
   nanoseconds of user+system time per thread. Sanity check against
   `pidin`'s CPU reporting for a known busy process.
3. **TIDSTATUS iteration.** The loop asks for tid 1, then
   `returned_tid + 1`, until `devctl()` fails (ESRCH). Confirm the
   returned-tid semantics match ("the next higher existing tid").
4. **MAPINFO walk.** Each call is seeded with `iaddr` and returns the
   segment at/after it; the walk advances past `iaddr + size` and
   stops when the call fails or a zero-size segment comes back.
5. **Permissions.** Reading another process's `as` file can require
   privileges depending on the image's security policy. If scans come
   back empty for non-owned processes, run qwatch as root in the
   test image and note the requirement for production images.
6. **End-to-end numbers.** Run a known hog on the target and compare
   qwatch's CPU% against `pidin` / `top` equivalents; expect
   agreement within a few points at a 250 ms interval.

Nothing else in the tree is QNX-specific: if the backend compiles and
the numbers in step 6 look right, the daemon, detector, events, and
report tool are the same code that passes the unit tests and the
demo on Linux.

## Adding another backend

Implement the five functions in `src/os.h` in a new `src/os_<name>.c`:

* report raw counters, never percentages — the daemon owns the math;
* `cpu_ticks` can be in any unit you like, as long as
  `qw_os_ticks_per_sec()` matches it;
* name strings are truncated to 63 chars; the basename is fine;
* processes that vanish mid-scan should be skipped, not errors.

Then add a Makefile rule mirroring the Linux one.
