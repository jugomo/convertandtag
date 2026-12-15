# ConvertAndTag

Batch MP3 converter (sample rate and bitrate) that **keeps every ID3 tag and the cover
art**. Native Qt 6 / C++ app for macOS, Windows and Linux, plus a command-line tool.

![ConvertAndTag main window converting a batch of MP3 files](docs/screenshot.png)

## Why use it

Most audio converters treat tags as an afterthought: they read a few common fields into
their own model and write them back, so lyrics, custom `TXXX` frames, comments or the
original ID3 version get lost. ConvertAndTag is built around the opposite idea: **the
audio changes, the metadata doesn't.**

- **Faithful tag copy.** ID3v2 frames are cloned one by one (including `TXXX`, `USLT`,
  `COMM` and `APIC` cover art), keeping the original 2.3/2.4 version, plus ID3v1.
- **Only valid metadata.** Frames that would be wrong after re-encoding (MLLT, SEEK, ASPI,
  ETCO, SYTC) are dropped, and a fresh Xing/LAME header gives exact durations and gapless
  playback.
- **Full control of the output.** Sample rate (8–48 kHz with high-quality libsoxr
  resampling), CBR/VBR/ABR bitrate and mono downmix, with warnings for combinations MP3
  can't do.
- **Safe by design.** Output goes to a `.part` file that is renamed only when the conversion
  succeeds, so a crash or cancel never leaves a broken MP3. Originals are only replaced if
  you ask for it.
- **Fast batches.** Whole folders and subfolders, drag and drop, several files converted in
  parallel, with per-file progress and a cancel button.
- **Native and cross-platform.** A small Qt app for macOS (universal), Windows and Linux,
  plus a command-line tool with the same engine for scripts and servers.
- **Free and open source** under the MIT License.

## Features

- Add files or whole folders (including subfolders), or drag and drop them.
- Shows each file's sample rate, bitrate, channels, duration and tags.
- Converts to:
  - **Sample rate**: original or 8,000 – 48,000 Hz (high-quality resampling with libsoxr).
  - **Bitrate**: CBR 8–320 kbps, VBR V0–V9 or ABR.
  - **Channels**: same as the original, or mono.
- Copies **ID3v2** tags frame by frame (title, artist, album, track, lyrics, comments,
  TXXX, APIC cover art…), keeping the original's 2.3/2.4 version, and also copies
  **ID3v1**. If the original only has ID3v1, an ID3v2 tag is added as well.
- Skips frames that are no longer valid after re-encoding (MLLT, SEEK, ASPI, ETCO, SYTC).
- Writes the Xing/LAME header, for an exact duration and gapless playback.
- Converts several files in parallel, with per-file progress and a cancel button.
- Output options: another folder (mirroring subfolders), next to the original with a
  suffix, or replacing the originals. If the file already exists: rename, overwrite or skip.
- Always writes to a `.part` file and renames it when finished, so a failed or cancelled
  conversion never leaves a half-written MP3.

> Re-encoding an MP3 always loses some quality. Lowering the bitrate (320 → 128) is the
> usual case; raising it doesn't bring quality back.

> MP3 format limits: at 32–48 kHz the bitrate can be 32 to 320 kbps; at 16–24 kHz, 8 to
> 160 kbps; and at 8–12 kHz, 8 to 64 kbps. If you pick an impossible combination, the app
> warns you and uses the closest valid value.

## Ownership & contributing

This project was created by @jugomo and is licensed under the MIT License. Anyone is
welcome to use this software at their own risk, copy or fork it as long as the original
author is credited, and contribute back, whether that's opening a pull request or simply
suggesting improvements via an issue. No warranty is provided.

## Libraries

| Purpose        | Library   | License  |
|----------------|-----------|----------|
| User interface | Qt 6      | LGPL     |
| MP3 decoding   | libmpg123 | LGPL     |
| Resampling     | libsoxr   | LGPL     |
| MP3 encoding   | LAME      | LGPL     |
| ID3 tags       | TagLib    | LGPL/MPL |

Because they are linked dynamically, the app can be distributed without publishing its
source code.

## Building

Requires CMake ≥ 3.21, a C++17 compiler and Qt ≥ 6.4.

### macOS

**Development build** (Homebrew, runs on your Mac only):

```sh
brew install cmake qt taglib mpg123 libsoxr lame
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$(brew --prefix qt)"
cmake --build build -j
open build/ConvertAndTag.app
```

Homebrew libraries are built only for your Mac's architecture and macOS version, so this
build is not suitable for distribution.

**Release build**: universal app (Apple Silicon + Intel) for macOS 12 or later. It uses the
official Qt (already universal) and builds the audio libraries with vcpkg for both
architectures, then merges them with `lipo`:

```sh
brew install autoconf automake libtool ninja
pip install aqtinstall && aqt install-qt mac desktop 6.9.2 clang_64 -O ~/Qt
git clone https://github.com/microsoft/vcpkg ~/vcpkg && ~/vcpkg/bootstrap-vcpkg.sh

QT_DIR=~/Qt/6.9.2/macos VCPKG_ROOT=~/vcpkg scripts/build-macos-universal.sh
# → dist/ConvertAndTag.app and dist/ConvertAndTag-<version>-macOS-universal.dmg
```

The `.app` is ad-hoc signed. To distribute it to other Macs without a Gatekeeper warning,
it must be signed with a *Developer ID* and notarized.

### Linux (Debian/Ubuntu 24.04)

```sh
sudo apt install build-essential cmake pkg-config qt6-base-dev libgl-dev \
                 libtag1-dev libsoxr-dev libmpg123-dev libmp3lame-dev
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
./build/ConvertAndTag
```

Fedora: `qt6-qtbase-devel taglib-devel soxr-devel libmpg123-devel lame-devel`.
To build an AppImage, see the `linux` job in `.github/workflows/build.yml`.

### Windows (Visual Studio 2022 + vcpkg)

Install Qt 6 (official installer, *MSVC 2022 64-bit* kit) and [vcpkg](https://vcpkg.io).
The C/C++ dependencies are installed automatically from `vcpkg.json`:

```bat
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 ^
      -DCMAKE_TOOLCHAIN_FILE=%VCPKG_ROOT%\scripts\buildsystems\vcpkg.cmake ^
      -DCMAKE_PREFIX_PATH=C:\Qt\6.9.2\msvc2022_64
cmake --build build --config Release
C:\Qt\6.9.2\msvc2022_64\bin\windeployqt build\Release\ConvertAndTag.exe
```

### Updating the screenshot

`docs/screenshot.png` is produced by the app itself, with fake songs and progress (no audio
files needed and your preferences are left untouched). Build with `-DCAT_DEMO=ON` and run:

```sh
cmake -S . -B build-demo -DCMAKE_BUILD_TYPE=Release -DCAT_DEMO=ON -DCMAKE_PREFIX_PATH="$(brew --prefix qt)"
cmake --build build-demo -j
build-demo/ConvertAndTag.app/Contents/MacOS/ConvertAndTag --screenshot docs/screenshot.png
```

### CI

`.github/workflows/build.yml` builds, tests and packages for all three platforms on every
push (universal macOS `.dmg`, Windows `.zip` and Linux `.AppImage` as artifacts). Pushing a `v*` tag creates a GitHub
release with the three packages.

## Command line

```sh
convertandtag-cli INPUTS... [options]

  -o, --output <folder>    output folder (mirrors subfolders)
  -r, --rate <hz>          sample rate (0 = original; default 44100)
  -b, --bitrate <kbps>     CBR/ABR bitrate (default 192)
  -V, --vbr <0-9>          VBR with this quality
      --abr                ABR instead of CBR
      --mono               convert to mono
  -q, --quality <0-9>      LAME quality (default 2)
      --no-tags            don't copy tags
      --no-cover           don't copy cover art
      --suffix <s>         without -o: save next to the original with a suffix (_conv)
      --replace            replace the original files
      --overwrite          overwrite existing files (default: rename)
  -j, --jobs <n>           simultaneous conversions
```

Example: `convertandtag-cli ~/Music/Album -o ~/Music/Converted -r 44100 -V 2`

## Layout

```
src/core/   conversion (mpg123 → soxr → LAME), tag copying and output paths; QtCore only
src/gui/    main window (Qt Widgets)
src/cli/    command-line tool
resources/  icons, Info.plist, .desktop and .rc files
scripts/    macOS packaging
```

## Technical notes

- `mpg123_new()`, `lame_init()` and libsoxr are not fully thread-safe: they initialize
  global tables. Those calls are serialized with mutexes (see `Mp3Converter.cpp`). Without
  this, parallel conversion crashed intermittently.
- As a precaution, conversion threads use an 8 MB stack instead of macOS's 512 KB default,
  because LAME and soxr allocate large buffers on the stack.

## License

ConvertAndTag is released under the [MIT License](LICENSE).

The third-party libraries it links against (Qt, libmpg123, libsoxr, LAME, TagLib) keep
their own licenses (LGPL/MPL); see the table in [Libraries](#libraries).
