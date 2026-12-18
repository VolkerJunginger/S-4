# LINK Receiver — 0.1.0-dev.1

Native stereo USER device for the S-4 MATERIAL slot, firmware v2.2.0.
Requires the Link backend 0.2.5. Source and network receive latency remain in
the Launcher. This prototype exposes zero parameters because the observed
firmware host sends every CLAP control as zero. It does not depend on host
transport, note events, state serialization or an audio-port scan.

## Signal path

The existing daemon subscribes to the selected Link Audio source and renders
its timestamped packets at the JACK sample rate, using the existing receiver.
With Receive to **plugin**, it publishes the rendered stereo float32 samples
to a versioned, root-owned shared memory ring. No USB input route is changed.
Each plugin instance independently reads this same stream. The plugin ignores
the slot's input; it is a source, not a dry passthrough. Further S-4 devices
process its output normally, subject to the actual factory-slot test.

The IPC ABI uses native, lock-free 64-bit atomic words shared on one machine.
Stereo frames are packed into a single atomic word. Publication, overwrite
reservation and generations guard torn/overwritten/stale windows. A single
writer holds an exclusive nonblocking file lock outside the audio callback.
Readers map read-only on a control worker; process() performs no filesystem,
network, allocation, locking or thread creation. Missing data, stopped producer
or mismatched sample rates fade to silence. A daemon restart advances generation
without replacing the mapped inode. Two instances receive the same source;
independent per-track source selection is not part of this prototype.

The extra plugin buffer is at least 512 frames (10.67 ms at 48 kHz), in addition
to the configured network receive latency. Audio block scheduling may change
the effective alignment; sample-accurate phase and end-to-end latency need device
measurement. If the bus file is manually removed/replaced, reload the plugin.

## Installation and first test

Use the prepared Mac-terminal command, which runs
`tools/s4/access.py install-receiver PACKAGE.zip --sha256 EXPECTED_HASH`.
It verifies transfer/payload/loader hashes, runs the actual CLAP processing
check on the S-4 with a synthetic isolated source, backs up the old backend,
and installs the versioned folder:

`/data/PLUGINS/ESC_LINK_RECEIVER_010.torsoplugin/`

An existing identical folder is left untouched; different bytes require a NEW
version folder. Never rewrite a mapped CLAP binary. Experimental USER mode is
enabled if absent; the factory app is not automatically restarted. No saved
projects, MIDI settings, clock implementation or USB audio routes are changed.

1. In Launcher Link, go to AUDIO (MOD + square).
2. Set **Send = off**, **Receive from = Live: Main** (or another Live stream),
   **Receive to = plugin**, latency initially **250 ms**. Confirm Apply.
3. Return to S-4 (factory). If USER was previously unavailable, restarting the
   factory app is required for experimental mode to take effect.
4. In a new/test project, choose USER in MATERIAL and load
   **ESC_LINK_RECEIVER_010**. The first prototype has no on-device controls.
5. Play the source in Ableton. Monitor the chosen S-4 track. Run the live
   diagnosis to record plugin mapping, bus state and clock/audio status.

From backend0.2.6, send and receive can run together; use a separate Live source track and keep the returned S-4 audio out of it. The stable 0.2.4 clock scheduler
and MIDI injection hook are unchanged. This receiver is not a sampler/recorder.

## Evidence and limits

Pinned official CLAP headers: tag 1.2.11, commit
`e0657772aac32bb40ab383d9bc2e342ee77aab6a`; 17 header/license blobs verified
against `sdk/LOCK.json`. MIT notices retained. Plugin and bus code: GPL-2.0-or-later.

Host tests load the actual shared library through the CLAP entry/factory and
the observed minimal S-4 host contract (CLAP 1.2.5), call its real process()
with silent and nonzero slot input, and verify injected stereo audio, two
instances, silence before a source, producer restart and teardown. A forked
producer/reader stress test exercises actual interprocess mappings. Unit cases
cover stale/rate mismatch silence, overrun and writer exclusion. ARM packaging
runs this same DSP test natively before delivery. These are synthetic-source
tests. On 2026-12-11, the user confirmed audible Live Main reception inside
the S-4 MATERIAL slot with backend 0.2.6 and 250 ms receive delay. The matching
device report has nonzero input/output levels, advancing rendered frames, zero
JACK xruns and zero missed clock ticks during the observation. Silent-frame
counters still increase, so dropout-free playback, loaded CPU and end-to-end
latency remain unqualified. Send all was configured, but this report does not
confirm simultaneous audible reception in Ableton. See
`docs/s4/validation/LINK-RECEIVE-026-AUDIBLE-2026-12-11.json`.
