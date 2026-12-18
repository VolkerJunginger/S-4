# LINK AUDIO BRIDGE — native Pd class110

USER device for S-4 OS2.2.0 and the qualified float32 libpd0.56 ABI. The folder
LINK AUDIO BRIDGE.torsoplugin and main LINK AUDIO BRIDGE.pd have matching names.
Existing older receiver folders stay available to their saved projects.

| Knob | Function |
|---|---|
| 1 | Active: actual subscribed source |
| 2 | Latency:10,15,20,50,100,150,200,250,300,400,500ms |
| 3 | Network status |
| 4 | Receive status |
| 5 | Source browser |
| 6 | Send: Off / On; pass the slot input to the native track output |
| 8 | Buffer status |

Triangle SELECT confirms the selected source. No square action is declared or
handled; the user confirmed its removal on the S-4. Source Off plus SELECT
unsubscribes. The live list removes disappeared sources, and reordering never
retunes the active ID. At most32 live channels and eight instances are supported.
A missing active source stays silent until that same ID returns.

Link reception starts Off until SELECT is pressed: saved numeric positions must
not select an unrelated channel. Each instance has an independent delay. Native
latency starts100ms; a200ms startup gate then sets index4 and emits host default/
value4. There is no DEF100 option. Restored project/host behavior is distinct
from the native initial latency and should be checked when changing firmware.

Enable Link and Audio sharing in the Launcher. Send audio can remain enabled;
avoid sending the receiver's return back into its source. Tempo and transport
work without a Bridge and are handled by the central service.

Network reports USB/AUTO and missing-peer/backend states. Receive reports Off,
Connecting, Receiving, Source-missing, Waiting, DSP-paused or Backend-off.
Buffer reports Idle, Priming, OK, Net-gaps, Local-gaps or No-data. These are
status indicators, not meters; they never adjust audio automatically. Repeated
identical enum states make the indicator knobs inert.

check.py loads the real native external into libpd and verifies source identity,
SELECT, exactly one action, control positions, status transitions, initial100ms,
latency choices, stereo bus output and Off silence. host_check.py builds and
runs it locally with an explicit host libpd. Separate real-SDK network tests
exercise multiple subscriptions and independent source/latency changes.
Synthetic checks do not replace audible Factory-slot or physical-panel tests.

The user confirmed10ms and20ms in the existing setup, including Ableton10ms.
These are not acoustic round-trip measurements or guarantees for other networks.

## Native S-4 sends

Send defaults to Off. On mixes the slot's stereo input into its output with a
10 ms ramp. Choose the destination and level with SEND 1–4 in the native TRACK
view. The native send uses the entire track output, including received Link
audio and later effects; this is not a separate input-only tap. To forward just
the input, select Source Off and confirm SELECT. The Bridge does not change
host send levels, MIDI routing, or JACK connections. For a receiving FX track,
use the S-4's SENDS ONLY input configuration as appropriate. Sending back into
the originating track can form feedback.


Version 1.3 follows the global Launcher latency; the local Latency knob is removed.
The documented _torso_track symbol is forwarded to the native receiver. A private,
short-lived per-instance lease gives the Bridge priority over Launcher reception
on that track, including Source Off. Native TRACK sends retain normal passthrough
semantics and do not become independent input taps. Update the whole plugin and
restart; the native receiver binary has changed.
