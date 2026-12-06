# DXX-Rebirth for Nintendo Switch

The two Homebrew Menu applications are independent: D1X runs Descent and D2X runs Descent II. This port targets single-player with a USB keyboard and mouse. No Joy-Con mapping is required. Use application mode in Homebrew Menu for the full application memory budget.

## Build and install

On Linux, install devkitPro's Switch toolchain, SCons, Python 3, `pkg-config`, and the Switch portlibs. SD staging also requires Debian/Ubuntu's `freepats` package. From the repository root:

```sh
sudo dkp-pacman -S --needed switch-dev switch-sdl2 switch-sdl2_image switch-sdl2_mixer switch-physfs switch-mesa
sudo apt-get install scons freepats
bash scripts/switch/build.sh
bash scripts/switch/stage-sd.sh
```

The staging command prepares `build/switch/sd`: two NROs in their own Homebrew Menu folders, and a shared TiMidity instrument bank. Copy the contents to your SD card. The package does not contain either game's retail files. Keep the `switch/dxx-rebirth/timidity` directory on the card for MIDI playback.

Install your own game data under `switch/dxx-rebirth/d1/` and/or `switch/dxx-rebirth/d2/`. For PC retail installations, the following copies just the relevant assets (including optional Descent II movies) and leaves the source installations untouched:

```sh
python3 scripts/switch/stage-data.py build/switch/test-sd \
    --d1 /path/to/DESCENT --d2 /path/to/DESCENT2
bash scripts/switch/stage-sd.sh build/switch/test-sd
```

Copy that combined tree to your **own** card, not into a distributable archive. Either `--d1` or `--d2` may be omitted. See [the data file list](../INSTALL.markdown) for other supported editions. On the Switch, select **d1x-rebirth** or **d2x-rebirth** in Homebrew Menu. Use the keyboard to enter a pilot name and start a new game. Mouse input is on for new Switch pilots; bindings can be changed in Options. Pilot files, saved games, settings and `gamelog.txt` are stored under each game's `saves/` directory.

## Testing

The accelerated renderer uses SDL2 with an explicit OpenGL ES 1.1 context. On Switch, the game takes its resolution from the system display mode at startup and checks for changes while running. Change the TV resolution in System Settings; there is no resolution or window mode picker in the Switch build. If the system query is unavailable, startup and dock transitions fall back to 1280×720 in handheld mode and 1920×1080 in docked mode.

The [fixed-function probe](../scripts/switch/gl-probe/README.md) passed at 1280×720 in Ryujinx with both ES 1.1 and an explicitly requested desktop compatibility profile. Merely asking for version 2.1 without setting the profile returned ES 3.2 and a black frame. The port uses ES 1.1 because the existing engine path links directly against the Switch Mesa portlib.

For a separate Ryujinx 1.4 test profile, create a fresh directory and point its virtual SD card at the staged test tree. This does not change the emulator's normal profile:

```sh
mkdir -p build/switch/ryujinx
ln -s "$PWD/build/switch/test-sd" build/switch/ryujinx/sdcard
Ryujinx --no-gui --root-data-dir "$PWD/build/switch/ryujinx" \
    --enable-keyboard --enable-mouse "$PWD/build/switch/d1x-rebirth.nro"
```

Run `d2x-rebirth.nro` the same way.

For a display regression test in Ryujinx 1.4, launch once with `--disable-docked-mode` and once without it. Check the `Switch drawable` line in the game's `saves/gamelog.txt` or the dimensions of an in-game screenshot (the host emulator window can stay the same size). The Switch game produced 1920×1080 docked and 1280×720 handheld in Ryujinx. A diagnostic build that substituted the system API's return values also resized from 1920×1080 to 720×480 in a level and back to 1280×720 with the automap open. On hardware, test dock/undock with the game open and compare a fixed TV resolution with Automatic in System Settings.

**Verified in Ryujinx 1.4.0 with PC retail data:** both games created a pilot using the emulated keyboard, rendered the first level, responded to flight controls and mouse fire, and loaded a saved game in a new emulator process. The staged FreePats bank was present during the audio tests; no external MIDI player or pre-rendered music files were used.

**Not tested on physical hardware:** USB enumeration in the dock, on-device audio output, and sustained frame rate. To repeat the smoke test on the console, create a pilot, start the first level, move and fire, check that the level music continues over the effects, save with Alt+F2, exit, relaunch and choose Load Game.

## Development on hardware with NXLink

Install the game data and MIDI bank on the SD card once. In Homebrew Menu, press **Y** to activate NetLoader. Then run this from the PC on the same network, replacing the address with the console's address:

```sh
nxlink -a SWITCH_IP -s build/switch/d1x-rebirth.nro
```

`-s` keeps a listener for the game's console logs. A successful connection starts with `DXX-Rebirth: NXLink logging connected.` Game logs use a dedicated socket; stdout and stderr remain attached to their original devices. Upload, logging and return to Homebrew Menu after quitting Descent were verified on a physical Switch. The `DXX-Rebirth: engine shutdown complete.` line only confirms engine cleanup; verify the loader return on the console. If upload succeeds but no logs appear, check whether the Switch can connect back to the PC on TCP port 28771. The SD `gamelog.txt` still works without a receiver. NXLink does not stream video or forward input.
