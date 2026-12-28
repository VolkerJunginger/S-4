# Sample Browser 1.0.0 for CLOUDS and BEADS

Optional experimental extension by Volker Junginger / ESC_CODE. Targets the
verified Torso S-4 OS 2.2.0 Factory and Pd binaries. Requires S4 Launcher 1.3.0
or newer with its standard Factory hooks directory. No LINK dependency.
Launcher integration follows https://github.com/desolationjones/s4launcher.
No Launcher, Factory executable, firmware, ROMs or private DSP included.

1. Back up your work. Install CLOUDS or BEADS using the plugin page.
2. Extract this ZIP on your computer. Copy the apps folder to the top level
   of a separate FAT32 USB stick. Preserve other apps. Use a stick without
   s4diagnostics. Do not copy it to the internal S-4 drive.
3. Connect the stick to the S-4 in USB host mode while the Launcher menu is
   visible. Under Install from USB select Sample Browser and press HEXAGON.
   Wait for success. Remove the stick and start S-4 (factory) from Launcher.
4. Insert CLOUDS or BEADS in MATERIAL > USER. Press triangle to load a WAV.
   Start transport for playback. Square clears the sample.
5. The installed Sample Browser entry checks compatibility. No separate app
   launch is required for playback. Remove it using the Launcher removal
   action and restart Factory before a firmware change.

The installer registers one library using the existing Launcher mechanism.
A matching standalone installation stays in place, even on uninstall.
Conflicting hooks are refused. No existing hook is replaced. The internal
hook filename and symbol names retain compatibility with earlier plugins.
In case of installation failure check /opt/launcher/log/launcher.log.
Tested with the package manager in a simulated environment. Physical USB
installation and panel operation of this package still require testing.
