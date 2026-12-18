# LINK standalone app preview

LINK 0.2.27-dev.1 is an app-only package for the original S4 Launcher 1.4.2
and S-4 OS 2.2.0. This preview reuses the Link 0.2.26 ARM64 binaries and the
Bridge 1.3 USER plugin from the public installation ZIP.

1. Keep the original Launcher and its Audio Routing app installed.
2. Extract the preview. Copy its `apps` folder to a FAT32 USB stick. When the
   Launcher menu is visible, insert the stick, select LINK under **Install
   from USB**, and press HEXAGON.
3. For the optional Bridge, enable USER plugins. Copy the complete
   `S4-Drive/PLUGINS/LINK AUDIO BRIDGE.torsoplugin` folder to the S-4 data
   drive's `PLUGINS` directory, backing up an existing folder first.
4. To use tempo or Start/Stop on Launcher 1.4.2, disable Bluetooth MIDI first.
   With [upstream shared MIDI provider support](https://github.com/desolationjones/s4launcher/pull/2),
   Bluetooth MIDI can stay enabled. After enabling or disabling LINK Tempo
   Sync, restart the Factory app so it loads the selected MIDI library.

LINK Audio works independently of the MIDI provider. On the original Launcher,
if Bluetooth MIDI takes ownership of the MIDI slot while LINK is enabled, LINK
suspends tempo and transport while leaving audio enabled. Restart the Factory
app after disabling Bluetooth MIDI and restoring LINK Tempo Sync.

The USB stick installs the app only. Remove LINK from the Launcher to remove
its service and MIDI registration. Restart the Factory app after removal.

## Source and verification

The package recipe is [package_standalone.py](tools/s4/package_standalone.py).
The updated [Launcher app sources](development/integrations/s4launcher/link/)
are on the `feature/link-standalone` branch. For the unchanged native binaries,
see the [Link 0.2.26 corresponding source archive](Link-0.2.26-Sources-EN.tar.gz).
Third-party notices are supplied with the app.

Host tests cover installation and removal in an isolated launcher fixture,
MIDI provider selection, conflict handling and audio fallback. Physical S-4
validation is pending.
