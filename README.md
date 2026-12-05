# chordlist for CardputerZero

A read-only 320 × 170 LVGL app for chordlist Markdown song files. It reads `title`, `artist`, and `chords` from YAML frontmatter, and displays section headings, chord rows, and inline chords. Artist folders supply the artist name when song metadata omits it. UTF-8 German umlauts are rendered with the Unicode font. It also handles basic ChordPro directives and Tabdown metadata/headings.

## Use on the device

The app scans `~/chordlist` for `.md` files, including one artist-folder level. Set `CHORDLIST_DIR` to use another folder. The app does not edit song files. If the library folder is empty, the bundled `Harbour-Lights.md` demo is shown.

In the root list, **4/5** move up, **6** moves down, **7** opens the selected song, and **8** shuffles to a random song. **Tab** cycles between artist order, title order, and search. In search mode, type a query and press **Enter** to show matches. Search checks titles and artists, ignores case, and folds German umlauts, so `Gronemeyer` matches `Grönemeyer`.

In a song, **5/6** scroll up/down, **7** opens the previous song, and **8** skips to a random song. **4** or **Backspace** returns to the list; **Esc** also returns, and holding it exits. Arrow keys and **F/Z/X/C** provide directional navigation, and **Enter** opens the focused song.

**Space** toggles auto-scroll, which starts at 2.2 seconds per line. Press **R** or **−** to slow it down and **T** or **+** to speed it up; each press changes the interval by 100 ms.

The viewer uses a Unicode-capable font for non-ASCII song text so accents and curly punctuation render consistently.

## Share songs over HDMI

On a CardputerZero device build, the app opens a large song view on a connected HDMI display while the built-in screen stays available for navigation. It detects HDMI connections while running, so you can connect the display before or after launching **chordlist**. Selecting a song or scrolling on the Cardputer updates the HDMI view. The desktop simulator does not emulate HDMI hardware.

## Desktop simulator on Apple Silicon macOS

Install the desktop dependencies and build the simulator:

```sh
brew install cmake ninja pkgconf sdl2 libpng jpeg freetype fmt
cmake --preset darwin-arm64
cmake --build --preset darwin-arm64-rel
```

Launch it from the project root. To use your own song library, point `CHORDLIST_DIR` at its root folder:

```sh
CHORDLIST_DIR="$HOME/path/to/Artists" ./build/darwin-arm64/Release/chordlist_viewer
```

The simulator opens a CardputerZero mock window with an on-screen keyboard and a second HDMI presentation preview. Use **CHORDLIST_HDMI_SIMULATOR_CAPTURE** to save the presentation window as a PNG when its contents update:

```sh
CHORDLIST_DIR="$HOME/path/to/Artists" \
CHORDLIST_HDMI_SIMULATOR_CAPTURE="/tmp/chordlist-hdmi-preview.png" \
./build/darwin-arm64/Release/chordlist_viewer
```

Set `-DAPP_ENABLE_HDMI_SIMULATOR=OFF` to run only the Cardputer mock.

## Build a CardputerZero package

Install the project dependencies and a Linux AArch64 GNU cross compiler, then configure, build, and package:

```sh
brew install cmake ninja dpkg pkgconf
brew tap messense/macos-cross-toolchains
brew trust --formula messense/macos-cross-toolchains/aarch64-unknown-linux-gnu
brew install aarch64-unknown-linux-gnu
cmake --preset cp0-cross -DAPP_DISPLAY_NAME=chordlist -DAPP_DEBIAN_REVISION=revN
cmake --workflow --preset cp0-cross-package
```

The CardputerZero preset enables the HDMI song view by default. To build without it, add `-DAPP_ENABLE_HDMI_PRESENTER=OFF` to the configure command.

The first cross configure downloads the CardputerZero BSP/sysroot into `.cache/`. The package is written under `dist/`.

## Install the package

Enable SSH on the CardputerZero, find its IP, then copy and install the generated package:

```sh
scp dist/chordlist_0.1.0_revN_arm64.deb <user>@<device-ip>:/tmp/
ssh <user>@<device-ip> "sudo apt install /tmp/chordlist_0.1.0_revN_arm64.deb"
```

Open **chordlist** from APPLaunch after installation. No Store submission is required for a personal install.
