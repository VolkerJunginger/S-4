# Changelog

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
