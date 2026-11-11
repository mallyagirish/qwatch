# Devpost submission draft — QNX Global Hackathon

*Draft for review. Nothing here has been submitted. Deadline:
**December 15, 2026, 2:00 pm ET**. Judging: Jan 15–29, 2027;
winners ~Feb 4, 2027.*

## Project name

**qwatch**

## Tagline

A tiny process watchdog for QNX targets: catches runaway processes,
logs the evidence as JSON, and only kills when you tell it to.

## Category: Developer Tooling & Host Tools

Chosen deliberately, and worth explaining because a second category
looks tempting:

* **Developer Tooling & Host Tools** fits what qwatch is: a
  development and diagnostics tool for people building on QNX. Half
  of it runs on the target (the watchdog), half on the host
  (`qwatch-report`) — the category text explicitly covers tools "on
  the host or the target".
* **Open-Source Contribution & Ports** does *not* fit, even though
  qwatch is open source in a new repository. That category is for
  porting an existing upstream project, and its submission form asks
  for the upstream URL. qwatch is original software with no upstream;
  entering it there would misdescribe the project.

## Description (paste-ready)

### What it does

qwatch is a process watchdog for embedded targets. It samples every
process on the system and detects runaways — CPU or resident memory
over a configurable threshold, *sustained* over a configurable number
of samples — then writes structured JSON-lines events that a host
tool, `qwatch-report`, turns into a readable incident summary. With
`--enforce` it can also stop the offender (SIGTERM, grace period,
SIGKILL); enforcement is off by default, because watching is safe and
killing is a decision.

### Why it matters

Embedded systems fail quietly. A perception process wedges at 100%
CPU and the control loop starts missing deadlines. A gateway's
inference server leaks memory until the pressure reaches something
that matters. The hardware watchdog still gets kicked, so nothing
pages anyone — the failure surfaces in the field, where you cannot
ssh in. On a microkernel OS like QNX this is sharper still:
everything is a process — drivers, stacks, resource managers — so
"one process is stuck" can mean almost anything. qwatch watches the
process table the way a hardware watchdog watches the CPU.

The sustained-breach design is the point: spikes are normal (model
loads, traffic bursts), so qwatch only declares a runaway after the
breach persists, and only clears it after the process stays back
under threshold. No alert fatigue, no killing a process for having a
busy second.

### How it's built

C99, libc/POSIX only, no dependencies. A portable core — config
parser, detection state machine, JSON event formatting — is covered
by 82 unit checks and never touches the OS. All OS contact goes
through a five-function abstraction (src/os.h) with two backends:
Linux `/proc` for host development, and QNX procfs + devctl —
`DCMD_PROC_TIDSTATUS` for per-thread CPU time, `DCMD_PROC_MAPINFO`
for memory segments — for the target. The daemon is a single thread
with two small tables: a footprint you can bound on paper.

### Evidence of QNX use

* `src/os_qnx.c` — QNX backend using documented procfs/devctl
  interfaces (DCMD_PROC_TIDSTATUS, DCMD_PROC_MAPINFO)
* `Makefile` — `make qnx` cross-builds with the SDP's `qcc`
  (x86_64 and aarch64 variants)
* `PORTING.md` — the Linux↔QNX interface mapping and the on-target
  verification checklist
* `tools/qwatch-report.c` — the host half: a Linux/macOS tool for
  analysing logs from QNX targets

### Honest status

The portable core and Linux backend are built and tested today
(unit tests + an end-to-end demo script, `demo.sh`, where the
watchdog catches a synthetic runaway process, with and without
enforcement). The QNX backend is written against the documented
interfaces and is queued for SDP compilation and a QEMU run; the
exact verification steps are listed in PORTING.md, and the demo
video will show the QNX run.

## Built with

C99 · POSIX · QNX 8.0 procfs/devctl · QNX SDP (qcc) · GNU Make ·
JSON Lines

## Build and run instructions (for the submission form)

* **QNX version:** QNX SDP 8.0 (QNX Everywhere)
* **Target:** QEMU x86_64 (also builds for aarch64, e.g. Raspberry
  Pi 5: `make qnx QNX_CPU=aarch64`)
* **Toolchain:** `qcc` from SDP 8.0
* **Build:** `source ~/qnx800/qnxsdp-env.sh && make qnx`
* **Run on target:** `./qwatch-nto -c qwatch.conf -v`, then read the
  log anywhere with `qwatch-report`
* **Host development / demo:** `make && make test && make demo`
  on any Linux machine

## Demo video outline (must be < 3 minutes, public on YouTube)

1. (0:00–0:25) The problem in one breath; qwatch's idea: sustained
   breach, JSON evidence, enforce only on request.
2. (0:25–1:15) On the QNX QEMU target: start `hog`, start
   `qwatch-nto -v`; the `runaway_detected` event appears live with
   CPU/RSS peaks.
3. (1:15–1:50) Kill the hog; `process_exited` closes the incident.
   Show `qwatch-report` summarising the log.
4. (1:50–2:30) Second run with `--enforce`: the watchdog terminates
   the hog itself; `action_taken` event; report shows "terminated".
5. (2:30–2:50) Close on the architecture slide: portable core, two
   backends, one file to port. Mention `make test` (82 checks).

## What remains before submitting

- [ ] **Girish:** create the free QNX Everywhere account and install
      SDP 8.0 (qnx.software — the account step is the only part that
      cannot be prepared in advance).
- [ ] **Girish:** join the hackathon on Devpost (qnx.devpost.com)
      with his own account.
- [ ] Build with the SDP: `source qnxsdp-env.sh && make qnx`; work
      through the VERIFY list in PORTING.md and fix whatever the
      compiler/target flags (this is the one genuinely unknown
      quantity in the project — the QNX backend is written from
      documentation and has not been compiled yet).
- [ ] Boot the QEMU x86_64 image, run the demo scenario on QNX,
      confirm the CPU numbers against `pidin` (PORTING.md step 6).
- [ ] Record the demo video per the outline above; upload to
      YouTube as public. No third-party trademarks or music.
- [ ] Publish the repository (GitHub/GitLab/Bitbucket), public, with
      the MIT LICENSE at the top level (already in the repo) so the
      license is detectable on the repo page.
- [ ] Fill in the Devpost form: repo URL, category (Developer
      Tooling & Host Tools), description and build/run instructions
      from this file, video link. Submit before **Dec 15, 2026,
      2:00 pm ET**.
- [ ] Optional polish if time allows: run the aarch64 build for the
      Raspberry Pi 5 target and mention it in the description.

## Prize targets (for calibration, not the form)

Grand Prize ($10,000), Best of Developer Tooling & Host Tools
($4,000) / Runner-Up ($2,000), Honorable Mention ($1,000). Judged
equally on technological implementation, design, potential impact,
and innovation — the description above is written to those four.
