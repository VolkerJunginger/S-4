# Torso S-4 · ESC_CODE

## Plugins 1.0

[Install plugins over USB or download a ZIP](https://volkerjunginger.github.io/S-4/plugins/) · [Source code](plugins/source/) · [Source ZIP](plugins/S4-Plugins-1.0.0-Source.zip) · [Credits and licenses](plugins/source/CREDITS.md)

| Effect | Version | Description |
| --- | --- | --- |
| CLOUDS | 1.0.0 | Stereo texture processor based on Mutable Instruments Clouds |
| BEADS | 1.0.0 | Stereo granular processing based on Mutable Instruments Beads |
| BUBBLER | 1.0.0 | Granular delay based on Tom Erbe’s +bubbler~ |
| MIDIREVERB | 1.0.0 | Port of the MIDIVerb emulator with 227 programs |

**MIDIREVERB requires your own original Alesis MIDIVerb, MIDIVerb II and MIDIFEX ROMs.**
The installer checks all three locally before enabling installation. No ROMs are distributed.
Keep any personal ZIP containing your ROMs private.

Target S-4 OS 2.2.0. Back up your work before installing. The installer uses experimental mode.
CLOUDS and BEADS work as live effects without the optional extension below.
In desktop Chrome or Edge, select the S-4 drive once.
The browser remembers the drive if permitted. Install on S-4 skips current plugins,
updates recognized older versions and protects unrecognized files. Keep the drive
connected until verification completes. On a reported write failure the installer
attempts to restore the previous files. Back up before installing. The USB procedure has been tested on
a simulated drive. Physical verification of this release is pending.

### Sample Browser 1.0.0 for CLOUDS and BEADS

[Installation guide](https://volkerjunginger.github.io/S-4/plugins/#samples) · [Launcher package](https://volkerjunginger.github.io/S-4/plugins/Sample-Browser-1.0.0.zip) · [Source code](plugins/sample-browser/) · [Source ZIP](https://volkerjunginger.github.io/S-4/plugins/Sample-Browser-1.0.0-Source.zip) · [Checksums](plugins/SHA256SUMS.txt)

This optional experimental extension enables WAV loading in MATERIAL on S-4 OS 2.2.0.
It uses the existing Factory hook mechanism of [S4 Launcher](https://github.com/desolationjones/s4launcher)
1.3.0 or later. LINK is optional. Use a separate FAT32 USB stick and the Launcher’s
**Install from USB** menu. The browser installer only copies the effects.
Installation and removal were tested with the Launcher package manager in a
simulated environment. Physical verification is pending.

---

# LINK AUDIO BRIDGE for Torso S-4

[Website and installation guide](https://volkerjunginger.github.io/S-4/)

Ableton Link tempo, transport and stereo audio over USB and Wi-Fi.
Receive from Move or an original OP-1 running SYNC; send the S-4 main mix
or individual tracks to Live.

## Installation download

[Installation ZIP](https://github.com/VolkerJunginger/S-4/releases/download/v0.2.27/LINK-AUDIO-BRIDGE-0.2.27-Install-EN.zip) ·
[English PDF manual (0.2.26 reference)](manuals/LINK-AUDIO-BRIDGE-Manual-EN.pdf)

The ZIP contains the adapted S4 Launcher and its dependencies, the Bridge
plugin, Optional/FORCE for an existing Launcher 1.4.2.92 installation, one
English installation and update guide, and the previous PDF manual (0.2.26 reference; the current guide supersedes changed controls). Required component
licences and the installer's integrity checks remain included.
No development checkout is needed. Sources, build reports, the removal archive
and duplicate instructions are excluded.

Version: **Link 0.2.27 (Launcher/daemon 0.2.27-dev.17) / Bridge 1.7.0-dev.6**, **S-4 OS 2.2.0**. ARM, isolated Link Audio and host UI checks passed. All manual Launcher/Bridge tests were reported passed by the hardware tester on 2026-12-28; individual measurements were not supplied. The release preserves the exact tested runtime bytes.

- Independent LINK Tempo Sync and LINK Audio switches. Page 2 contains sync options; Audio Off hides the audio settings.
- Receive Track 1–4 select sources independently. Missing selections stay saved. Bridge is the default.
- All receivers share one Launcher latency, default 100 ms. Bridge takes priority on its own track, including Source Off. Removing it restores the direct source.
- The terminal updater backs up and replaces the complete native Bridge. Fully restart after updating.
- The new English installation guide documents USB-stick installation and current controls. The 0.2.26 PDF is retained as a reference only.

ZIP SHA-256:

```
91f5f66a7704a834c6b0ebe51a788f293aaeafd7139f85152910fbacba1b0bef
```

[Historical 0.2.26 source tree](sources/README.md) ·
[Complete corresponding sources and dependency licences](https://github.com/VolkerJunginger/S-4/releases/download/v0.2.27/Link-0.2.27-Sources-EN.tar.gz).
Checksums are retained in the repository’s SHA256SUMS file.

## Update an existing installation with a USB stick

This procedure updates both the adapted Launcher/Link service and the Bridge
plugin to Link 0.2.27 (Launcher/daemon 0.2.27-dev.17) / Bridge 1.7.0-dev.6. Link audio stops during the update. A computer,
a USB data cable and a separate FAT32 USB stick with a suitable adapter are needed.
USER plugins must already be enabled. For a first installation, follow the
[installation guide](https://volkerjunginger.github.io/S-4/#install).

### 1. Save and prepare

1. Save your S-4 project and back up your projects and samples. Note your Link
   connection, tempo, transport and audio settings so you can check them afterward.
2. Download and fully extract the current installation ZIP. Use a fresh folder;
   do not combine files from different releases. Read the current README.html; the older PDF is a reference.
3. Check your installed Launcher version. This package contains Launcher
   **1.4.2.92**. If the installed version is newer, stop and check compatibility;
   do not use FORCE to downgrade it.

### 2. Update the Bridge on the S-4 data drive

1. Save the project and unload any LINK AUDIO BRIDGE instances before replacing
   plugin files. If USB port is Host, select **Link → Connection → USB port =
   Computer** in the Launcher and restart the S-4.
2. Connect the S-4 to your computer with a USB data cable and enable USB storage
   mode. The **S-4 data drive** is the drive containing PROJECTS and SAMPLES.
3. Back up the existing `PLUGINS/LINK AUDIO BRIDGE.torsoplugin` folder outside
   PLUGINS. Replace that complete folder with `LINK AUDIO BRIDGE.torsoplugin`
   from the extracted package's `S4-Drive/PLUGINS` folder. Keep its exact name and
   copy all its contents; do not copy only the Pd patch or merge old and new files.
4. Keep older `ESC_LINK_RECEIVER` folders if saved projects still use them.
5. Safely eject the S-4 data drive on the computer, leave USB storage mode,
   switch off the S-4 and disconnect it from the computer.

### 3. Prepare the separate installer stick

1. Use a separate FAT32 USB stick. Back up any files before formatting it.
2. Copy the **contents** of the extracted `USB-Installer` folder onto the stick.
   `s4diagnostics` and the `launcher` folder must be directly at the stick's
   top level, not inside USB-Installer or another enclosing folder.
3. If Launcher **1.4.2.92 is already installed**, copy `Optional/FORCE` from the
   extracted package into `launcher` on the stick. The resulting path must be
   **launcher/FORCE**, not Optional/FORCE on the stick. FORCE is intentionally
   empty; its presence requests reinstallation. Without it, the same Launcher
   version is skipped, including this Link update. Do not rename it to FORCE.txt.
4. If the installed Launcher is older, FORCE is not normally needed. Never force
   this package over a newer Launcher. Safely eject the stick from the computer.

### 4. Run the update

1. Power on the S-4 and insert the prepared installer stick using a suitable
   adapter. The supplied installer runs automatically and shows progress.
2. Wait until installation finishes and the Launcher menu returns. Do not remove
   the stick or switch off the S-4 during installation.
3. Remove the stick after completion, then fully restart the S-4 before loading
   the Bridge again. Reusing the stick with FORCE present requests installation
   again, so remove FORCE before storing or reusing the stick for normal use.

### 5. Restore the connection and check the update

1. In the Launcher, open Link and check **LINK Tempo Sync**, **LINK Audio**, your network
   selection and your sync options. For OP-1 or Move, restore **USB port = Host**
   and perform any requested restart. Use Move's USB-C port. For USB and Live
   together, choose **Link network = USB + Wi-Fi**.
2. On Link page 3, check each **Receive Track 1–4** selector.
   Start with the global **Latency** at **100 ms** when checking reception.
3. Load **MATERIAL → USER → LINK AUDIO BRIDGE**. Select the desired Source and
   press triangle **SELECT**; check Active and listen for audio. Check the Send
   control on knob 6. Send passes the Bridge's stereo input; destination and level
   are set with native **TRACK → SEND 1–4**. Those sends carry the entire track
   output, including received audio and later effects.
4. Test tempo and start/stop in your usual setup. For transport, check S-4
   **MIDI Clock In**, **Clock Out** and **Start/Stop**, the Launcher **Start / stop**
   setting and the peer's start/stop sync option. Clock In is needed even when
   Tempo source is S-4. Keep audio returns out of their own send path.

### If the update does not complete

- If it says the Launcher is already installed, check **launcher/FORCE** and
  confirm the installed version is 1.4.2.92 before retrying.
- If nothing starts, check FAT32 formatting, the adapter and the top-level
  `s4diagnostics` file and `launcher` folder. Installer files belong on the
  separate stick, **not on the S-4 data drive**.
- Check `launcher-preflight.log` and `launcher-install.log` at the stick's top
  level. Keep both logs when reporting a failure. Do not bypass a failed preflight.
- If the Bridge still shows old controls, check that its complete folder was
  replaced at the correct PLUGINS path and fully restart the S-4. Do not change
  plugin files while the Bridge is loaded.

## What's new in 0.2.27

- USB Computer mode claims a conflict-checked IPv4 link-local address automatically. On Mac disable Internet Sharing and keep the S-4 USB network service enabled with IPv4 automatic. Prefer USB is sync only when audio is enabled.
- Stabilized S-4 tempo publication and Sync to Incoming Audio (one monitoring peer, Tempo source Link, sync and audio enabled).
- Natural source sorting, stable Change/Done interaction, exact-name source rebinding, restored direct reception after Bridge removal.
- Global latency (100 ms default) can be changed in Launcher or Bridge; streams briefly reconnect. For native Track sends use SENDS ONLY on the destination where appropriate.

[Changelog](CHANGELOG.md) · [Release notes](https://github.com/VolkerJunginger/S-4/releases/tag/v0.2.27)

## Licences

The ESC_CODE software for LINK AUDIO BRIDGE, including the Link service and
the Bridge plugin, is licensed under the GNU General Public License, version 2
or any later version (`GPL-2.0-or-later`). See [LICENSE](LICENSE) for the full
GPL version 2 text.

- The upstream [S4 Launcher](https://github.com/desolationjones/s4launcher),
  including its original MIDI Routing code, retains its MIT licence and
  copyright notice (© 2026 desolationjones).
- Upstream [s4tools](https://github.com/oneslywriter/s4tools) retains its MIT
  licence and copyright notice (© 2026 s4tools).
- [Ableton Link 4.1.1](https://github.com/Ableton/link/blob/Link-4.1.1/LICENSE.md)
  is used under its GPL version 2 or later terms.

Third-party notices are included with the installation package and the
[corresponding source archive](https://github.com/VolkerJunginger/S-4/releases/download/v0.2.27/Link-0.2.27-Sources-EN.tar.gz).
The GPL notice above applies to software. The manual, website content and
ESC_CODE logo are outside its scope.

## Credits

Volker Junginger / ESC_CODE. Built on
[s4tools](https://github.com/oneslywriter/s4tools),
[S4 Launcher](https://github.com/desolationjones/s4launcher),
[Ableton Link 4.1.1](https://github.com/Ableton/link/tree/Link-4.1.1) and
[Pure Data](https://puredata.info/).

Independent community extension. The monochrome site uses Helvetica and the
original ESC_CODE logo. Launcher screenshots are interface renders with example
values. The LINK guide uses no scripts, external fonts or trackers.
