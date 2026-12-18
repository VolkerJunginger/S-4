# Bidirectional Start/Stop — current backend

Tempo and transport operate in the central Link service, independently of any
receiver or selected audio source. LINK AUDIO BRIDGE uses triangle SELECT;
there is no square action.

Enable Launcher Sync and Start / stop, Live Start Stop Sync, and the S-4 MIDI
Clock Out / Start-Stop settings. Keep MIDI Clock In ON in both tempo modes:
Factory gates MIDI Start/Stop on this setting too. In S-4 tempo mode the Link
sender sends no MIDI clock and filters other input clocks while owning sync;
the user confirmed native tempo remains editable with MIDI Clock In ON.
The native MIDI
output provides actual Start/Continue/Stop observations; it must remain enabled.
No external MIDI cable, virtual MIDI port, Receiver or audio subscription is needed.

The preloaded MIDI hook observes successful native raw-MIDI write() calls without
changing the output bytes. At port setup it maps private root-owned telemetry;
the write callback only records state edges in that mapping. A bounded atomic
snapshot is polled on the daemon control thread. Initial port setup is not a
Start/Stop. A dead Factory process or missing observation is not a Stop.
Daemon restart ignores retained old edges; Factory restart clears the baseline.
Duplicate reports from multiple MIDI ports are collapsed by playing state.

S-4-to-Link uses SessionState.setIsPlaying on the application thread. Incoming
Link changes retain the existing MIDI injection path and launch quantum. A
coherent native playing-state snapshot prevents returning MIDI Start/Stop when
the S-4 already follows the desired state. Matching Link state is not republished.
Managed shutdown does not insert an automatic Stop. Raw-MIDI CLI cleanup keeps
its previous policy. Detailed transport readiness and send counters remain in
the engine status and read-only diagnosis; the cleaned Launcher has no debug
monitor row. Factory may require a
restart after installing a changed native hook; the installer reports this.

This is not seek, arrangement sync or sample-accurate phase alignment. Native
MIDI acceptance and launch-boundary timing still require device verification.
The current original OP-1 SYNC is follower-only: originating OP-1 Link transport
requires a separate OP-1 SYNC change. S-4 and capable Link peers can originate
commands regardless of which device supplies tempo.

0.2.18 identifies the Factory by /proc/PID/exe, not /proc/PID/comm. The real
Factory renames its main thread GUI; 0.2.17 incorrectly rejected its reports.
Regression tests run an executable named S4 with a GUI main thread, and reject
an unrelated executable even if its thread is named S4. Public Link name: S-4.
SDK remains pinned to stable Link4.1.1 at the user's explicit request.
