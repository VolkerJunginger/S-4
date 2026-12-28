# S-4 effects 1.0.0

[Browser installer](https://volkerjunginger.github.io/S-4/plugins/) · [Credits and licenses](CREDITS.md)

The editable Pd graphs, GLSL, control definitions and release metadata are in plugins.
The C++ adapters, original DSP sources, SDK headers and build recipes are included.
No ROMs, device firmware, system font or Factory hook are distributed.

## Rebuilding

Run from this directory on a Docker host with ARM64 support. Use one matching
toolchain per effect. For BEADS or BUBBLER replace both instances of the name
in the first example, keeping the directory lowercase and target uppercase.

```sh
docker build --platform linux/arm64 -t s4-effect development/devices/clouds/build
docker run --rm --platform linux/arm64 -v "$PWD:/src" -w /src s4-effect python3 build.py CLOUDS
docker build --platform linux/arm64 -t s4-midi midi/midiverb/build
docker run --rm --platform linux/arm64 -v "$PWD:/src" -w /src s4-midi python3 build.py MIDIREVERB
```

Start from a fresh output directory. Each build creates one folder in out.
The native.json hashes identify the binaries distributed by the installer.
The --host option generates local test binaries only.
CLOUDS and BEADS compile temporary portable overlays without editing upstream.
The legacy browser interface names in shared headers preserve the ABI for
existing setups. Only the live effects are supported by this USB installation.

MIDIREVERB requires three original ROMs. Use the installer to validate them.
Its program-names.mvtxt is rendered label data. The optional macOS generator
midi/midiverb/build_names.py accepts --font and --out for owners of the original
system font. It is not needed to compile the native external.

Native DSP binaries are unchanged from the tested candidates. The 1.0.0 packages
update metadata, notices and documentation. Host tests do not establish device CPU
usage or compatibility with firmware other than the target S-4 OS 2.2.0.
