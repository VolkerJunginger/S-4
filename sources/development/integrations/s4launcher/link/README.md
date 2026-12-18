# Link — S-4 Launcher integration

Link shares tempo, transport and audio over USB networking or Wi-Fi. Stable
Ableton Link4.1.1 stays pinned. Public peer name: S-4. The user confirmed the
0.2.22 Move USB, OP-1 and Wi-Fi setup works; later audit changes need regression
confirmation on the physical device.

## Pages

- Connection: Link, Link network, USB port, USB connection; restart only when needed.
- Sync: Tempo sync, Tempo source, Start / stop, Start grid, Clock offset.
- Audio: Audio sharing, Send audio, Receive Audio (Bridge or Track 1–4).
  Selecting a track reveals Source and Latency (ms). Bridge keeps per-instance
  source/latency controls. Switching back to Bridge disables only the direct
  receiver and preserves its selected source for later use.

Select/HEXAGON edits and accepts; CIRCLE cancels or exits. MOD+TRIANGLE/SQUARE
changes pages. New installations start with Link, Sync and Audio off.
Settings are saved atomically. Applying stream changes asks for confirmation;
restart playback afterward if necessary.

## USB and Wi-Fi

USB port Host connects an original OP-1 or Move2.0+ through its USB-C port.
A role change requires a restart. Computer restores the S-4 connection to a Mac.
One USB network peer at a time; USB + Wi-Fi also permits Ableton over Wi-Fi.

OP-1 keeps CDC-ECM and separately supervised IPv4LL conflict resolution. Move
uses USB-NCM and supervised DHCP. Only its assigned IP/netmask are applied;
DNS and the standard route stay unchanged. Foreign addresses and overlapping
subnets are not taken over. Disconnection removes only owned addresses.
See MOVE-USB.md in the development sources for implementation and diagnostics.

## Tempo and transport

Tempo and transport run centrally without a receiver. Keep S-4 MIDI Clock In,
Clock Out and Start/Stop enabled for bidirectional transport. Clock In is needed
also when Tempo source is S-4. Notes, CC and SysEx remain available; competing
clock/transport inputs are filtered while Link owns sync. Link does not carry
MIDI notes/CC between peers. See TRANSPORT.md.

## Audio

Receive Audio defaults to Bridge. Select Track 1–4 to feed a remote stereo
stream directly into that track, without loading a Bridge. Choose Source and
Latency on the same page (default 100 ms). The track USB input must be free;
existing JACK connections are not disconnected. Use the track input/monitor
settings appropriate for USB audio. Legacy direct track settings migrate.


Send Main, any track, all tracks or tracks plus Main. A physical input can be
sent through a track with MATERIAL BYPASS; track effects remain in the path.
There is no dedicated raw-input send choice.

Load LINK AUDIO BRIDGE in MATERIAL/USER. Active is knob1, Latency2, Network3,
Receive4, Source5, Send6 and Buffer8. Turn Source then press triangle SELECT to bind
that exact channel ID. The square has no action declaration. Each instance has
its own source and latency. Loading does not restore an unrelated source by index.
Avoid returning the received signal into the sending source.

## Installation and maintenance

The standalone package uses S-4 Tools for experimental mode and the adapted
S4 Launcher USB installer; no development checkout or compiler is required.
Follow LIESMICH.html. S-4 OS2.2.0 is the qualified reference. Kernel, loader and
package checks run before installation. Existing settings and older plugin
folders are retained; mapped native libraries are not overwritten.

The terminal update uses the pinned SSH setup and verified archive SHA, backs
up replaced files and rolls back on failure. No automatic Factory restart.
Runtime status: /tmp/s4-link.status, /tmp/s4-link.engine.json and
/tmp/s4-link.usb-host.json. Detailed logs are bounded. Source/dependency pins
and build evidence are in BUILD-MANIFEST.json and SOURCE.tar.gz.

## Development

Pinned upstream Launcher1.4.2 commit dab05b09a9772257aebaad81925962162f747a6b.
Own integration version1.4.2.92; immutable vendor excerpts stay unchanged.
Export through tools/s4/launcher.py. Build profile esc.link.usb runs complete
checks and repeated byte-identical ARM builds. Linux CI additionally tests real
SDK peers, MIDI ownership/transport, IPv4LL conflicts and a real DHCP client/server
in isolated namespaces. Host libpd tests cover actual Pd control/DSP; physical
panel, audible routing and performance still need device acceptance.

Integration and service: GPL-2.0-or-later. Upstream Launcher/MIDI sources retain
MIT; accompanying dependency notices and corresponding sources are included.

Bridge Send Off/On enables stereo slot-input passthrough with a 10 ms ramp.
Choose native SEND 1–4 targets/levels in the S-4 TRACK view. These sends carry
the complete track output, including received Link audio and later effects.
The Bridge does not program native send settings or create another JACK route.


## Launcher controls from Link 0.2.26

Connection page: LINK Tempo Sync controls MIDI tempo synchronisation. It is
independent of LINK Audio. Sync page retains Tempo source, Start / stop,
Start grid and Clock offset; there is no duplicate tempo-sync switch.
The Link service runs when either tempo sync or audio is enabled.

Audio page: LINK Audio Off hides all following controls without deleting their
saved settings. When On, Latency is global (100 ms by default), followed by
Send audio and Receive Track 1–4. Each receive selector starts at Bridge and
then lists current Link Audio sources. A selected missing source remains saved
by channel ID with its last saved label and a missing indication. Unselected
missing sources are removed from the selectors.

Each Bridge can choose its own source regardless of Launcher routing. Its
_torso_track host message establishes a heartbeat lease for that track, even
with Source Off. While leased, the Launcher receiver on that track is muted;
removing the Bridge restores the saved Launcher source. An unknown track identity
conservatively mutes direct track receivers until the host identifies the track.
The Bridge has no local latency knob: all receiver streams use the global value.
Direct reception uses each track's free JACK USB input; existing external JACK
connections are preserved, and an occupied input remains an explicit error.
Updating this version requires the complete Bridge plugin and a full restart,
because its native receiver has changed. A text-only Bridge update is insufficient.
