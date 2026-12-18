# LINK AUDIO BRIDGE source

This branch also contains the [standalone app preview](STANDALONE.md) and its
[test ZIP](../downloads/LINK-0.2.27-dev.1-App-Only.zip). The LINK app control
scripts on this branch include the preview changes. The corresponding source
archive below is for the original 0.2.26 release.

These directories contain the reviewable source for **Link 0.2.26 / Bridge 1.3**.
The app and Bridge files come from the corresponding source archive published
with that release. The ARM build used source commit
`b704981866dc1e4d3da41437192a40679d469891`.

| Component | Source |
| --- | --- |
| LINK Launcher app, screen UI and service scripts | [App integration](development/integrations/s4launcher/link/) |
| Link Audio, tempo and transport daemon | [Native service](development/services/link/) |
| LINK AUDIO BRIDGE USER plugin | [Bridge source](development/devices/link-receiver/pd/) |
| Changes to the original Launcher | [Launcher integration patch](launcher-patches/s4launcher-integration.patch) |
| Launcher patch generator and MIDI changes | [Exporter](tools/s4/launcher.py) and [MIDI splice](tools/s4/clock_hook.py) |
| Pinned ARM build files | [Build configuration](development/integrations/s4launcher/build/) |

The Launcher integration patch shows the changes to the existing Launcher files
relative to [upstream commit `dab05b0`](https://github.com/desolationjones/s4launcher/tree/dab05b09a9772257aebaad81925962162f747a6b).
The app source itself is in the app integration directory above.

For a reproducible build, use the [complete corresponding source archive](Link-0.2.26-Sources-EN.tar.gz).
It includes the pinned SDKs, the upstream Launcher inputs, runtime sources and
the build instructions. See the [licence and third-party notices](../README.md#licences).
