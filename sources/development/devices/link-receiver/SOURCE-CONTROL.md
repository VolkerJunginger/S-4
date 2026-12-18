# Source selection inside LINK Receiver

## Receiver0.7.0 / backend0.2.15

Live-only Source browser removes disconnected/historical entries. Square SELECT
applies the displayed channel ID; Active indicates the actual subscribed source.
Browsing, compacting and reordering never silently change the active ID.
070 starts Off until SELECT is pressed; a saved numeric browser position is not
a safe persistent source identity. Older receiver/catalog formats are retained.
Actual libpd checks cover pruning, float/bang SELECT, reordered IDs, missing
active source and Off. The backend adds expiring single-process MIDI-clock
ownership, including physical and credential-identified injected clock filtering.
Notes remain merged; loading the new MIDI hook requires a Factory/S-4 restart.

## Receiver0.6.0 / backend0.2.14

Adds15ms and sorts explicit values10/15/20/50/100/150/200/250/300/400/500ms.
Initial DEF100ms and native default are100ms; Launcher default is also100ms.
A separate060 folder/native class avoids changing saved050 parameter indices.
The checksum-pinned older10ms installer still detects its050 archive.
User confirms10ms and20ms in the current setup, including Ableton10ms.

## Receiver 0.4.0 / backend 0.2.9

Adds three display-only indicators on the first page through the measured
parameter states interface: Network, Receive and Buffer. Details, thresholds
and limitations are in pd/README.md. No audio, latency or clock changes.
The optional status files are revision-tagged and heartbeat-checked; older
receivers ignore them. A new native class/folder avoids cached Pd code.


## Receiver 0.3.0 / backend 0.2.8 candidate

Adds the second knob Latency, with DEF250ms as the safe first-load minimum
and explicit 20/50/100/150/200/250/300/400/500 ms choices. Every instance sends
its own delay as an optional fourth request field. Three-field requests from
0.2.0 remain valid and inherit the Launcher setting. Delay changes re-prime
only the requesting receiver, with a new acknowledged generation; other
instances, sends and the clock remain attached. This is a buffer setting,
not an audio-rate modulation control. Project USER parameters store its state.

The new folder is ESC_LINK_RECEIVER_030. Its external is separately named
esc_link_receive_v030~ so an already registered 0.2.0 Pd class cannot mask the
updated implementation. Existing installed folders and projects are untouched.
The isolated device preflight checks actual Source and Latency bindings plus
100/250/500 ms control requests before installation.

USB preference uses the pinned SDK's LINK_API_CONTROLLER customization guard
with the same clock, random generator, Asio context and thread factory, but a
scanner that prefers up/running usb0 addresses once IPv4 is usable. SDK files
are unchanged. The SDK rescans every five seconds, so later connection and
removal take effect without restarting Link. USB IPv6 backup is retained.
Without a USB Link peer for 20 seconds, other interfaces reopen for 30 seconds
before retrying USB. No Wi-Fi interface or system route is disabled/changed.
Launcher shows USB for the preferred USB gateways, AUTO for the normal set.

Policy boundary tests cover add/remove and no-peer fallback/retry. Disposable
Linux lifecycle tests simulate interface-name changes using the real CI IP
to check that the running SDK rescans, the PID persists and clock output
advances. They do not prove physical USB/Wi-Fi routing or gap-free handover.
Actual knob binding, latency behavior and physical hotplug remain device tests.

## Device evidence

Backend 0.2.6 and CLAP Receiver 0.1.0 now receive audible Live Main audio
with 250 ms receive delay. Sending is also user-confirmed. Keep that working
installation available while testing the next plugin under a new folder name.

The pinned S-4 OS 2.2.0 host probe shows that CLAP parameter discovery works,
but parameter values are always zero and the host binds no knob controls.
Adding a CLAP Source parameter alone cannot meet the user requirement.
Source: `vendor/s4tools/device/user-plugins/README.md`, CLAP plugins section.

## Implementation path

Use the measured Pd USER parameter interface for the plugin front end, with
a native Pd external for the existing shared-memory stereo reader. A single
USER device should contain both; a second control device is not the target.
Keep the current daemon's Link connection, clock scheduler and send routing.
Audio samples must stay out of Pd control messages and network control APIs.

The next dependency is the actual device libpd ABI and external-loader support.
`tools/s4/access.py probe-pd` inspects exported functions, Pd version and float
size in a separate Python process, without opening a patch or initializing
audio. Symbol presence is a prerequisite, not proof that an external loads.
Do not install an unverified external or hook the Factory process as a shortcut.

After the version/ABI check, pin the matching official Pd header and license,
build the external with the existing ARM toolchain, and test it through the
device's own libpd before a Factory test. The Pd patch declares Source through
`_torso_param` and reads its actual value; the external reads audio through
the existing bus reader. The callback must not perform filesystem/network I/O,
allocate memory, wait for a worker or invoke host UI callbacks.

Source discovery and subscription changes belong on a control worker. The
source list must include Off, show peer and channel names, and identify
channels by ID rather than their position in an unordered discovery list.
A missing source must stay missing and silent; it must not silently select
another channel. Reloading a project must preserve source identity rather
than mapping an old numeric position onto a newly discovered channel.
Per-instance selection requires separate subscriptions/audio buses; it must
not retune the current global receiver behind other instances' backs.

## Acceptance

1. Actual libpd loads the native external and processes the existing bus.
2. Factory binds the Source control and real knob changes reach the external.
3. Source labels and IDs agree with the daemon discovery list.
4. Selecting two distinct sources produces the respective audio; missing,
   disconnected and reappearing sources behave predictably.
5. Saving/reloading and multiple instances preserve their selected identities.
6. Switching sources leaves the working Link clock and audio sends running.

## Candidate implementation (backend 0.2.7 / Receiver 0.2.0)

Device probe: Pd 0.56.0, float size 4 bytes, libpd SHA-256
`980ec5e13ea2624aa23e9f9aa491caeb9f527eb7981858dc9aa5292eac1edf4a`.
The official 0.56-0 header and BSD license are pinned by commit and blob hashes
in `pd/sdk/LOCK.json`.

The candidate is `ESC_LINK_RECEIVER_020.torsoplugin`: a Pd front end with the
native `esc_link_receive~` external, two signal outlets and one Source-state
metadata outlet. A control worker handles discovery, selection and mapping.
The DSP routine only renders from the shared ring. Source index zero is Off.

The daemon manages at most eight separate subscribers/buses. Source changes
exchange a prepared receiver on the JACK thread; hazard pointers defer old
receiver destruction. A new bus generation and revision acknowledgment prevent
the plugin from playing the previous source during a switch. Clock and sends
remain attached. Plugin IPC files live in a private tmpfs directory; dead
instances are reclaimed after their worker/owning process has gone away.

The first native Linux network test exposed a pinned SDK limitation:
`link_audio/MainProcessor.hpp::receiveAudioBuffer` routes packets to the first
matching channel ID, so multiple SDK Sources for one channel cannot be used.
`receive_hub.hpp` now owns one SDK subscription per channel and fans out to
the independent queues of the legacy receiver and the Pd instances. The
revised network check covers shared-channel reception, changing one instance
onto the other's channel, and turning it Off while the other continues.

The root-owned persistent catalog reserves up to 32 source indices, never
reassigning a missing channel ID. This prototype's saved numeric selections
depend on that catalog staying on the same S-4. Cross-device project transfer
and re-identifying channels after Live changes their IDs are not implemented.
At capacity, new IDs are omitted; no automatic deletion/reindexing is performed.

`access.py install-pd-receiver` runs `pd/check.py` through the actual device
libpd against an isolated synthetic two-source IPC fixture before any permanent
installation or service restart. It then installs the new folder alongside the
working 0.1.0 CLAP receiver. No Factory restart or project edit is performed.
Host tests do not establish native loading or knob binding in Factory; device
preflight and subsequent USER-slot testing remain required.
