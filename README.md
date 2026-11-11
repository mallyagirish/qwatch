# qwatch

A tiny process watchdog for embedded targets.

qwatch samples every process on the system and detects the ones that
have run away: CPU or resident memory over a threshold, *sustained*
over several samples. It writes what it finds to a JSON-lines event
log, and — only if you ask it to — stops the offender. A companion
host tool, `qwatch-report`, turns the log into a readable incident
summary.

```console
$ ./qwatch-report qwatch.jsonl

1 incident(s), 1 watchdog session(s)

INCIDENTS
  hog (pid 11981)
    detected  2026-11-11T19:59:55Z
    outcome   exited after 7s flagged as runaway
    peak cpu  103.7%   peak rss  161.8 MiB

Total time flagged runaway: 7s
```

## Why

Embedded systems fail quietly. A perception process on a vehicle
computer wedges at 100% CPU and the control loop starts missing
deadlines. An inference server on a factory gateway leaks memory
until the OOM pressure reaches something that matters. A medical
pump's UI task spins and the device gets warm in a way nobody
specified. The hardware watchdog gets kicked as long as *something*
is alive, so none of this pages anyone — until it does, in the field,
where you cannot ssh in.

Operating systems like QNX make this sharper, not softer: in a
microkernel system everything is a process — drivers, protocol
stacks, resource managers — so "one process is stuck" can mean
anything from an app to the disk stack. qwatch watches the process
table the way a hardware watchdog watches the CPU: cheaply, all the
time, with a memory of what "stuck" looks like.

The important design choice is *sustained*. Short CPU spikes are
normal: model loads, GC pauses, a burst of network traffic. qwatch
only declares a runaway after a process stays over threshold for a
configurable number of consecutive samples, and only clears it after
it stays back under. No alert fatigue, no killing a process for
having a busy second.

## How it works

```
            +------------------+        JSON lines        +---------------+
 processes  |      qwatch      |  ----------------------> | qwatch-report |
 ---------> |  sample -> detect|   qwatch.jsonl           |  (host tool)  |
            |  (hysteresis)    |                          +---------------+
            +------------------+
              ^ OS abstraction layer (src/os.h)
              |
     +--------+---------+
     | Linux: /proc     |
     | QNX: procfs +    |
     |      devctl      |
     +------------------+
```

* **Sampling.** One backend function call returns raw counters for
  every process: CPU ticks consumed and resident memory. The daemon
  converts tick deltas into CPU percentages; the detection core never
  sees an OS data structure.
* **Detection.** A per-process state machine (src/detector.c) counts
  consecutive over-threshold samples. At `sustain_samples` it emits
  `runaway_detected` with peak values; at `clear_samples` back under
  threshold it emits `runaway_cleared`; if the process vanishes
  mid-incident, `process_exited`.
* **Events.** One JSON object per line: timestamp, pid, name, current
  and peak CPU/RSS, which threshold was breached. Small enough to
  tail over a serial console, structured enough to analyse later.
* **Enforcement (off by default).** With `--enforce`, a runaway gets
  SIGTERM, a grace period, then SIGKILL, and an `action_taken` event.
  Watching is safe; killing is a decision, so it is never the default.

## Repository layout

```
src/qwatch.c        the daemon
src/detector.c      runaway state machine (portable, unit-tested)
src/config.c        config file parser (portable, unit-tested)
src/events.c        JSON-lines formatting (portable, unit-tested)
src/os.h            the OS abstraction interface
src/os_linux.c      Linux backend (/proc)
src/os_qnx.c        QNX backend (procfs + devctl, see PORTING.md)
tools/qwatch-report.c   host-side log summariser
tools/hog.c         synthetic runaway process, for demos
tests/              unit tests for the portable core
man/                man pages for both tools
demo.sh             end-to-end demo (Linux)
```

## Build

### Linux (host development)

```console
$ make            # qwatch + qwatch-report
$ make test       # unit tests for the portable core
$ make hog        # the demo's runaway process
$ make demo       # full end-to-end demo, about 25 seconds
```

C99 and libc/POSIX only. No dependencies to install.

### QNX 8.0

qwatch targets QNX 8.0 (QNX Everywhere, free for non-commercial use).
With the SDP installed:

```console
$ source ~/qnx800/qnxsdp-env.sh
$ make qnx                      # x86_64; QNX_CPU=aarch64 for Pi 5
```

This produces `qwatch-nto` and `qwatch-report-nto`. Copy them into
your QEMU image (or onto the target), write a config, and run:

```console
# on the target
./qwatch-nto -c qwatch.conf -v
```

**Status, honestly:** the portable core and the Linux backend are
built and tested (82 unit checks, plus the end-to-end demo). The QNX
backend is written against the documented procfs/devctl interfaces
but has not been compiled yet — it is waiting on an SDP install.
PORTING.md lists every assumption to verify on target, in order.
The code you flag in review is exactly the code that will run; there
is no second, secret QNX version.

## Usage

```console
$ cp qwatch.conf.example qwatch.conf   # edit thresholds to taste
$ ./qwatch -c qwatch.conf              # watch (add -v to see events live)
$ ./qwatch-report qwatch.jsonl         # later, on any machine
```

A minimal config:

```
interval_ms       = 250
cpu_threshold_pct = 50
mem_threshold     = 512M
sustain_samples   = 4
watch             = inference-server
```

See `qwatch.conf.example` for every key, and `man/qwatch.1` /
`man/qwatch-report.1` for the full reference.

## Design notes

* **One thread, fixed rhythm.** The daemon is a single loop with two
  small tables. Its own footprint is easy to bound and easy to
  explain to whoever reviews your system.
* **The core is portable on purpose.** Config parsing, the detection
  state machine and event formatting have no OS dependencies and are
  covered by unit tests that run anywhere. A new OS backend is one
  file implementing five functions (src/os.h).
* **The log is the interface.** JSON lines are the contract between
  target and host. qwatch-report parses forgivingly, so logs from
  different builds still summarise — useful when the unit in the
  field is three releases behind your laptop.

## License

MIT. See LICENSE.
