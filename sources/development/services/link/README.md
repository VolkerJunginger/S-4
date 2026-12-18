# S-4 Link service — 0.2.21-dev.1

Native development implementation for Ableton Link Sync and Link Audio. Runs
alongside the factory application; it is not a USER plugin or firmware patch.
The host build is a development validation binary, **not an S-4 executable**.
The S-4 cross-build requires an independently pinned compatible toolchain/sysroot.
The Launcher UI, controller, startup service and shared MIDI-hook integration
now live in [the Launcher app](../../integrations/s4launcher/link/README.md).
Complete ARM USB test packages use `esc.link.usb` and its fixed native ARM
container. Actual device qualification and installation remain separate.

## Implemented

- One LinkAudio participant using Ableton Link 4.1.1. Tempo follows the shared
  timeline; the service never publishes local tempo or transport changes.
- Optional 24 PPQN MIDI-clock output to an explicitly selected ALSA raw MIDI
  device. Clock continues when transport is stopped or no peers are present.
  Optional incoming start/stop, quantized to a configurable 1–16 beat quantum.
  Exact grid boundaries launch immediately. Late starts wait for the next grid;
  obsolete ticks are counted and discarded. A write failure stops the service.
  The Launcher uses `--midi-inject` instead, delivering complete MIDI messages to
  its verified abstract socket. MIDI-hook source and ownership are pinned.
- Independently selectable stereo sends: Main and Track 1–4, from the documented
  `mix:out_1..10` pairs. Five streams/ten channels are implemented but unqualified.
  No CPU/channel limit has been measured on the S-4.
- One mono/stereo receive subscription resolved once by unique peer/channel
  names, then held by SDK channel ID. Bounded SPSC queue, same-session checks,
  silence and 1 ms fades on loss/recovery, timestamp-based interpolation for
  sample rate and hardware-clock differences. Tempo changes repitch the audio.
- Explicit JACK routing to mix or track USB inputs. Existing connections are
  never disconnected. An occupied receive destination causes an error rather
  than an implicit mix/replacement. Rechecks every second detect graph conflicts.
  Closing the client removes only its own ports/connections.
- Text diagnostics for peers, tempo, missed ticks, JACK xruns, sent buffers,
  invalid/overflow/stale receive packets and silent output frames.
  `--status-file` publishes atomic JSON snapshots from the application thread.
  `--session` enables sync discovery without an audio server; `--audio` enables
  channel discovery; `--receive-id` selects a stable SDK channel ID.

Wi-Fi and existing USB ECM IP use the same SDK network discovery. The service
does not create addresses, alter gadgets, select a specific interface or claim
automatic failover. Direct USB requires working IP/multicast on both ends.
The documented xHCI host mode removes the S-4 gadget and USB Ethernet.

## Build and verification

Dependencies are cached outside versioned source and verified against every Git
blob in `DEPENDENCIES.json`: Link 4.1.1, its exact Asio submodule and official JACK
headers. No OP-1 source/toolchain is used. On an unrestricted network:

```sh
python3 tools/s4/link.py fetch-deps --deps /ABSOLUTE/CACHE/s4-link
python3 tools/s4/link.py verify-deps --deps /ABSOLUTE/CACHE/s4-link
```

Set `link_deps` in unversioned `local.json` to that absolute cache directory. Host
builds use the installed C++17 compiler and record its hash/version. Regular flow:

```sh
python3 tools/s4/dev.py check --full
python3 tools/s4/version.py checkpoint "Describe completed Link changes" --only development/services/link --only tools/s4 --only tests --only docs/s4
python3 tools/s4/dev.py build --profile esc.link.host --out outputs/devkit-cache/link-host-NEW
python3 tools/s4/dev.py verify-build outputs/devkit-cache/link-host-NEW
outputs/devkit-cache/link-host-NEW/bin/s4-linkd --sdk-check
```

Builds export a clean fixed source commit, run full host checks, verify external
dependency bytes, compile twice and compare executable bytes. A native manifest
records source commit/tree, compiler, dependency pins, test results and hashes.
`verify-build` checks the resulting files and architecture. Native packages are
development artifacts and are not release/license-complete distributions.

For `esc.link.s4`, configure `link_cxx` (absolute cross-compiler), its executable
`link_cxx_sha256`, `link_cxx_flags` (JSON argument array), `link_sysroot`,
`link_sysroot_manifest` (JSON relative-path → SHA256 for sysroot files) and the
manifest's SHA256 as `link_sysroot_sha256`. The compiler must target aarch64 Linux
and a libc/libstdc++ compatible with the **actual** device. Native compilation
checks aarch64 ELF64; runtime symbol/ABI checks on the device remain mandatory.
The separate `esc.link.usb` path pins a native ARM container for the complete
Launcher; it does not migrate the CLAP or direct cross-compiler configuration.

## Explicit device-test workflow

First run `python3 probe.py` on the S-4 as a separate authorized device step. It
prints `/version`, hardware version, JACK ports/latencies, IP routes, ALSA MIDI
and USB state without changing configuration. Keep the report outside the source
tree; do not infer the installed version from the phrase “current firmware”.

Commands below assume a validated **S-4 cross-build** already on the device:

```sh
./s4-linkd --list
./s4-linkd --send main
./s4-linkd --send track1 --send track2 --send track3 --send track4
./s4-linkd --receive-peer 'REMOTE PEER' --receive-channel 'REMOTE CHANNEL'
```

Without `--receive-to`, received audio appears only at `s4-link:receive_L/R`;
there is no automatic monitor connection. `--receive-to mix` targets
`mix:in_11/12`; `--receive-to track1` targets `track1:in_3/4` (likewise 2–4).
The destination must be explicitly made exclusive first, coordinating with USB
Audio Routing services. The daemon does not perform that system change.
Sending and receiving together requires `--allow-feedback` and graph inspection.

Sync additionally requires an already configured, verified virtual/raw MIDI
path into the factory application, e.g. a user-identified `/dev/snd/midiC…D…`:

```sh
./s4-linkd --midi-device /dev/snd/VERIFIED_DEVICE --follow-start-stop
```

Replace the placeholder with the actual raw MIDI character device. No port
number, bridge installation, `modprobe`, preload hook or factory restart is
assumed. Enable factory MIDI clock reception manually as appropriate. Competing
clock/transport sources must be disabled/routed out; **automatic arbitration is
not implemented**. Notes/CC are not read or rewritten by this service.
The daemon stops owned transport on orderly exit/error if MIDI remains writable;
SIGKILL/power loss cannot guarantee Stop. Local S-4 transport is not sent to peers.

`--offset-ms` positive delays MIDI relative to Link; negative advances it.
`--latency-ms` defaults to 100 and schedules receive playback after packet time.
`--tap-latency-ms` subtracts measured upstream capture/DSP age from send timestamps.
Initial JACK playback latency is included on receive; changing hardware latency
requires a restart. No setting replaces onset/latency measurement.

## Current limits and acceptance

Host tests execute the shared C++ timing/audio code (including 128/256-frame
rendering and 44.1/48 kHz resampling with simulated clock drift). These are not
factory-DSP, JACK, multicast interoperability or hardware tests. The scheduler
uses a dedicated application worker with deadline-based waits, separate from
status-file writes, logging, channel discovery and JACK routing. It refreshes the
Link mapping with a target refresh interval of 1 ms and shortens the final wait to the next tick.
Rounded microsecond deadlines are compared directly; a beat-floor rounding
disagreement no longer delays a due tick. Host tests hold the control thread for
300 ms while the real worker continues sending, and check error propagation and
shutdown. Status includes `clock_sent`, `missed_ticks` and `clock_max_late_us`
(sender-side, cumulative since service start). End-to-end S-4 jitter remains
**unmeasured**; OS scheduling and the existing untimestamped MIDI hook still apply.
It is not a timestamp-aware injection hook or a sample-accurate engine clock.

JACK shutdown, rate changes and oversized periods fail silent and require a
restart. SDK channel IDs remain selected until restart; a stream recreated with
a new ID requires rediscovery/restart. Receive interpolation is a development
resampler with no antialias filter or time stretching. Stale/session-mismatched
packets are discarded; overload drops new packets without unbounded growth.

Before qualification: verify firmware/ABI and MIDI path; measure tempo/onset at
60/120/180 BPM, transport cancellation/late join, loaded scheduler jitter, notes
and CC coexistence, and failure recovery. Record real peer audio both ways for
60 minutes, 44.1/48 kHz, packet loss/reconnect/session switches, Wi-Fi-only,
USB-only and dual interfaces; measure CPU, xruns, latency and all five streams.
Clock arbitration and full routing ownership integration remain open before
unattended qualification. Launcher settings that restart streams ask first and
explain that Link-controlled playback stops. No frozen audio references change.

## Sources and license

API: `Ableton/link` commit `5ba907ae027a8c2ec8824463e37296dcefc5e9be`,
`include/ableton/LinkAudio.hpp`, `Link.hpp`, `LinkAudio.ipp`; network/ABI/routing:
the project's locked s4tools Device Map §§7–11, 16 and plugin host observations.
The earlier implementation plan is a design input, not a verified device API.

This service is GPL-2.0-or-later; see LICENSE. Link has the same GPL option and
a separate proprietary licensing route. Asio carries the Boost Software License;
JACK header notices must be retained. The dependency cache includes those source
notices. Any binary distribution must include the complete corresponding source
and all required notices; no release is produced by this development task.

## Factory attachment recovery in 0.2.3

Link and Link Audio discovery stay enabled even when the factory MIDI endpoint
or JACK ports are absent. MIDI and audio recover independently at one-second
retry intervals. Opening the foreground settings UI no longer tears down the
network participant because the factory app is stopped. Audio sinks are created
only after the required factory send ports exist. Existing routing ownership
checks remain in force; occupied receive destinations are not replaced.

Status distinguishes `link only` from `running`, and reports `midi_state`,
`audio_state`, individual errors and attachment attempt counts. `sending` means
MIDI datagrams are being accepted; it does not prove factory SYNC IN is enabled.
`connected` describes JACK attachment, not measured audible output. Factory
SYNC IN and a selected Send/Receive remain necessary. Stream selection is not
changed automatically. Clock counters accumulate across MIDI retries.

Disposable Linux CI additionally runs the actual SDK daemon with an isolated
abstract MIDI endpoint and forced missing JACK library. A synthetic SDK peer
advertises a test channel; the test checks persistent Link Audio discovery while
MIDI is absent, arrives, disappears and returns, without restarting the daemon.
The shim redirects only this test process's MIDI socket and prevents any real
JACK connection. The test requires explicit CI opt-in and does not run on the
user's S-4. Actual Live/S-4 interoperability and audio/CPU qualification remain
separate device tests.

## Clock-loss candidate 0.2.4

The live 0.2.3 report confirms actual Link Audio streaming after selecting Send
main. Factory SYNC IN is enabled, physical MIDI receive counters are zero, Link
stays at 120 BPM, but the S-4 display varies from 85 to 123 BPM. The sender drops
2-3 ms late pulses because of its fixed 2 ms cutoff. That creates doubled pulse
intervals even though the entire 24-PPQN period has not elapsed.

0.2.4 preserves delayed pulses up to half of their current Link-derived period;
older ticks are still discarded, with no catch-up burst. Linux requests FIFO
priority 1 only for the sleeping sender, below audio realtime threads, and
reduces that thread's timer slack. It always yields at least 20 us to prevent
an overrun turning into an unbounded FIFO loop. Scheduling failure is nonfatal
and explicit in clock_rt / clock_rt_error; clock_timer_slack_ns reports the
observed timer slack. clock_late_ticks counts sent pulses over 2 ms late instead
of hiding their jitter. These are sender metrics; the shared MIDI hook is still
untimestamped (device ALSA inputs explicitly report Clock type none). No guessed
ALSA timestamp protocol is introduced. Device tempo/onset stability is pending.

Regression tests simulate alternating 2.5/3.5 ms wake delays at 60/120/180 BPM:
24 pulses per beat are preserved without duplicate pulses at a wake. Long stalls
and stale pulses are still dropped. Host tests do not prove factory timing.

## Receive diagnosis and duplex (0.2.6)

A live device report confirms the 0.1.0 plugin is mapped into S4, destination
plugin is selected and the bus runs at48kHz. The renderer discards incoming
packets and reports almost all frames silent. A user test at500ms receive
latency still produces no audio. This is not a successful receive qualification.
New JSON status separates rx_session_dropped, rx_expired_dropped and
rx_malformed_dropped; reports packet/local audio/app session IDs, packet time
offset, JACK cycle age, sample rate/frame size, rendered/silent/future frames
and input/output peak levels. It does not collect or save audio samples.

Simultaneous send/receive is now supported with --duplex (legacy
--allow-feedback remains an alias). Launcher enables this when both selections
are active; the existing Apply prompt explains the return path. Use a dedicated
Live source track whose input does not contain the S-4 return. Receive mix/track
routes still require unoccupied inputs. No arbitrary routes are disconnected.
The receiver plugin/bus ABI and working clock worker are unchanged.

SDK validation now uses real Info/session/beat mappings offline and, in
explicit disposable Linux CI, real Link Audio sinks and sources streaming in
both directions through the production resampler. This is stronger than channel
discovery but still does not test Live13, JACK or the factory slot. Until fresh
device measurements identify the drop reason, no receive fix is claimed.

## 0.2.11 numeric IPv6 multicast scope fix

Device kernel stacks place Link Main in synchronous module autoload from a
network ioctl. Pinned Link4.1.1 creates `ff12::8080%<numeric-index>` as text;
pinned Asio tries `if_nametoindex()` even for a numeric scope before falling
back to its numeric value. Linux can try module loading for that nonexistent
interface name, blocking both receive and send on the one network thread.

`numeric_multicast.hpp` constructs the same16 address bytes, port20808 and
scope directly. Linux only replaces the inline multicast endpoint helper;
SDK/Asio/JACK files and pins remain unchanged. Named-interface resolution
elsewhere, IPv4, Linux thread priorities and device settings are unchanged.
The regression program interposes name lookup in its own test process only:
the original helper must make one lookup, the replacement zero across1000 calls.
It also checks scope0/1/2/7/UINT32_MAX and all address bytes/port. Actual SDK
network/duplex tests run in separate unmodified processes.

Kernel evidence: docs/s4/validation/LINK-IPV6-SCOPE-FIX-2026-12-12.json.
A target rebuild plus on-device deadline/stack measurement is still needed
before claiming that50ms is stable. No global module-loading or IPv6 setting
is changed by this fix.

Public Link peer name is S-4. Stable SDK4.1.1 remains pinned. Factory reports
are authenticated by executable identity; its main thread is named GUI. Keep
Factory MIDI Clock In ON even in S-4 tempo mode, to accept MIDI Start/Stop.
The user confirmed tempo editing remains available with this setting ON.
