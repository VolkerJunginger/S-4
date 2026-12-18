# S-4 project tempo and concurrent USB/Wi-Fi

Backend0.2.16 adds explicit **Tempo source** (Link / S-4) and **Link network**
(Prefer USB / USB + Wi-Fi). Existing settings default to Link and Prefer USB.
The physical USB role is independent: keep Host for the original OP-1 while
connecting the S-4 and Ableton to the same Wi-Fi network.

For S-4 tempo authority, enable Launcher Link/Sync, select Tempo source S-4,
and keep MIDI Clock In ON in the S-4's own settings (required for Start/Stop too). Return to the Factory
project and adjust its tempo. A read-only JACK client reads the documented
clock:out_1 phase ramp, validates fresh sample slopes and commits its stable
BPM through Link's application-thread SessionState.setTempo. There are no
returning MIDI-clock ticks to drive the Factory clock from itself. The MIDI
ownership filter remains active. This does not require MIDI Clock Out.

An estimate uses50ms of samples and two consistent windows; publication is
rounded to0.01BPM. Missing/flat/invalid input expires after300ms, and leaves
Link at its last tempo. The observer reconnects after Factory/JACK loss.
No device addresses, project files or system MIDI settings are rewritten.
Factory audio must be running; its clock ramp also runs while transport stops.

The ramp observer supplies tempo; it does not reconstruct the Factory's bar
counter/beat-phase. Backend0.2.18 additionally observes native MIDI output for
bidirectional Start/Stop independently of this ramp; see TRANSPORT.md. Hardware
phase, control binding and load remain separate tests; software tests do not
establish physical-device alignment.

USB + Wi-Fi bypasses the USB-only preference and lets the pinned SDK retain
all active interfaces. USB hotplug in this mode keeps the daemon/session alive.
This is not OS IP forwarding or an automatic Link Audio relay between the
OP-1's and Ableton's subnets. To send OP-1 audio to Live, receive it on S-4 and
advertise the required S-4 track/Main via Send. Verify both peers/audio routes
on the actual two networks; the three-participant CI test uses one CI network.

The terminal installer supports --host with the S-4 WLAN IP. SSH/SFTP use the
existing strict S-4 host-key pin under its verified USB alias; no new trust
or network settings are introduced. A restart is required if the hook bytes
change; a backend-only update with an identical hook does not require one.

Correction confirmed2026-12-13: MIDI Clock In ON also allows native S-4 tempo
editing in Tempo source S-4 mode. The former OFF instruction blocked incoming
MIDI Start/Stop; it was not needed for this tempo mode.
