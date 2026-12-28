# Changelog

## 0.2.27 — forthcoming (hardware-qualified 2026-12-28)

- Automatic IPv4 link-local networking in USB Computer mode without Internet Sharing; preserved existing USB addressing and safe role transitions.
- Stable S-4 tempo authority with filtered clock estimates; Sync to Incoming Audio aligns local monitoring to the shared global receive latency.
- Independent direct Track 1–4 receivers and Bridge priority on the same track (including Source Off); removing a Bridge restores the saved direct source. Unique peer/channel rebind on source changes.
- Natural source ordering shared by Launcher and Bridge; Main last within each peer. Change/Done remains responsive during background refresh.
- Native SEND routing and simultaneous multi-stream receive/send, USB/Wi-Fi lifecycle, CPU and endurance tests qualified on hardware by the tester. Linux qualification: 134 tests passed, zero skips; reproducible ARM64 build passed.
- Distribution version 0.2.27 packages the exact tested Launcher/daemon 0.2.27-dev.17 and LINK AUDIO BRIDGE 1.7.0-dev.6. No runtime rebuild or version-string changes. Updated English installation guide; prior PDF retained as reference. Individual hardware measurement values were not supplied.

## 0.2.26 — 2026-12-17

- Independent LINK Tempo Sync and LINK Audio switches. Page 2 contains sync options; Audio Off hides the audio settings.
- Receive Track 1–4 select sources independently. Missing selections stay saved. Bridge is the default.
- All receivers share one Launcher latency, default 100 ms. Bridge 1.3 takes priority on its own track, including Source Off.
- The terminal updater backs up and replaces the complete native Bridge. Fully restart after updating.
- The 13-page English manual documents the new controls and full USB-stick and terminal update procedures.

- Verified the ARM package, four simultaneous stereo sources, Bridge override and recovery, and Launcher rendering. Physical S-4 regression testing is pending.

## 0.2.25 — 2026-12-15

- Expand the English USB-stick update procedure in the repository README and the ZIP guide, including FORCE, full Bridge replacement, restart and troubleshooting. Runtime files and manual are unchanged.

- Restore Launcher page 3 Receive Audio: Bridge or Track 1–4. Selecting a track reveals Source and Latency; Bridge retains per-instance selection.
- Add Send Off/On on Bridge knob 6 for stereo input passthrough with a short level ramp. Native TRACK SEND 1–4 set destination and level.
- Keep Active on knob 1, Source on 5, Buffer on 8, triangle SELECT and default latency 100 ms.
- Include the updated English PDF manual and refresh the Audio-page image.
- Include the 0.2.24 failure-isolation fixes for per-instance audio IPC, USB ownership and source-catalog persistence.
- Retain stable Ableton Link 4.1.1. The installation ZIP contains the runtime, required licences, one guide and the manual; corresponding sources remain separate.

## 0.2.23 installation-only edition — 2026-12-14

- Reduce the installation ZIP to required files and manual.
- Publish the concise monochrome English website with Helvetica and ESC_CODE branding.
