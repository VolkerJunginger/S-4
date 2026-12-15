# LINK AUDIO BRIDGE for Torso S-4

[Website and installation guide](https://volkerjunginger.github.io/S-4/)

Ableton Link tempo, transport and stereo audio over USB and Wi-Fi.
Receive from Move or an original OP-1 running SYNC; send the S-4 main mix
or individual tracks to Live.

## Installation download

[Installation ZIP](downloads/LINK-AUDIO-BRIDGE-0.2.25-Install-EN.zip) ·
[English PDF manual](manuals/LINK-AUDIO-BRIDGE-Manual-EN.pdf)

The ZIP contains the adapted S4 Launcher and its dependencies, the Bridge
plugin, Optional/FORCE for an existing Launcher 1.4.2.92 installation, one
short English installation guide, and the PDF manual. Required component
licences and the installer's integrity checks remain included.
No development checkout is needed. Sources, build reports, the removal archive
and duplicate instructions are excluded.

Version: **Link 0.2.25 / Bridge 1.2**, **S-4 OS 2.2.0**.

- Launcher page 3: Receive Audio selects Bridge or Track 1–4. A track shows Source and Latency.
- Bridge knob 6: Send Off/On passes its stereo input; native TRACK SEND 1–4 choose destination and level.
- Default receive latency remains 100 ms. Native sends carry the entire track output, including received audio and later effects.
- The supplied English manual is included byte-for-byte, with the new controls and Launcher image.

ZIP SHA-256:

```
edc2c9490caefe0dcaf378f6017239cb733526f8f61d78cab5c449748ba1c84d
```

[Corresponding sources and dependency licences](sources/Link-0.2.25-Sources-EN.tar.gz)
are a separate download. Checksums are retained in the repository’s SHA256SUMS file.

## Credits

Volker Junginger / ESC_CODE. Built on
[s4tools](https://github.com/oneslywriter/s4tools),
[S4 Launcher](https://github.com/desolationjones/s4launcher),
[Ableton Link 4.1.1](https://github.com/Ableton/link/tree/Link-4.1.1) and
[Pure Data](https://puredata.info/).

Independent community extension. The monochrome site uses Helvetica and the
original ESC_CODE logo. Launcher screenshots are interface renders with example
values. No scripts, external fonts or trackers.
