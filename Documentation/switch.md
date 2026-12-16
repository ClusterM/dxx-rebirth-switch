# DXX-Rebirth for Nintendo Switch

The two Homebrew Menu applications are independent. D1X runs Descent and D2X runs Descent II. The port supports single-player and UDP multiplayer with handheld controls, paired Joy-Con, a Pro Controller, or a USB keyboard and mouse. Use application mode in Homebrew Menu for the full application memory budget.

## Build and install

On Linux, install devkitPro's Switch toolchain, SCons, Python 3, `pkg-config`, ImageMagick, and the Switch portlibs. SD staging also requires Debian/Ubuntu's `freepats` package. From the repository root:

```sh
sudo dkp-pacman -S --needed switch-dev switch-sdl2 switch-sdl2_image switch-sdl2_mixer switch-physfs switch-mesa
sudo apt-get install scons imagemagick freepats
bash scripts/switch/build.sh
bash scripts/switch/stage-sd.sh
```

The build embeds a Homebrew Menu icon in each NRO using the PNG in the corresponding game's source directory. Staging puts `d1x-rebirth.nro` and `d2x-rebirth.nro` directly in `build/switch/sd/switch/`. Copy the contents of `build/switch/sd/` to your SD card. The shared TiMidity instrument bank lives in `switch/dxx-rebirth-data/timidity/`.

If you are upgrading, rename the existing `switch/dxx-rebirth/` directory to `switch/dxx-rebirth-data/` before copying the new package to preserve your game data, pilots, saves, and settings. Remove the old NRO copies in `switch/d1x-rebirth/` and `switch/d2x-rebirth/` once the new files are in place.

Install your own game data under `switch/dxx-rebirth-data/d1/` and/or `switch/dxx-rebirth-data/d2/`. The following command copies the relevant assets from PC retail installations, including optional Descent II movies.

```sh
python3 scripts/switch/stage-data.py build/switch/test-sd \
    --d1 /path/to/DESCENT --d2 /path/to/DESCENT2
bash scripts/switch/stage-sd.sh build/switch/test-sd
```

Copy that combined tree to your **own** card. Either `--d1` or `--d2` may be omitted. See [the data file list](../INSTALL.markdown) for other supported editions. On the Switch, select **d1x-rebirth** or **d2x-rebirth** in Homebrew Menu. Pilot files, saved games, settings and `gamelog.txt` are stored under each game's `saves/` directory.

## Controls

- Use the D-pad or left stick to navigate, **A** to confirm and **B** to go back. **−** opens the in-game menu, closes the map, and acts as Escape elsewhere. **B** also closes the map when it has no movement binding. Save and load from the in-game menu. On a briefing, **A** advances the text or page and **B** skips the briefing. Either button skips a title screen or movie.
- In **Game Menu**, select **Start Demo Recording** or **Stop Demo Recording**. When stopping, press **+** to enter the filename and **A** to save the demo. Select **Jukebox** to pause, resume, or step through the configured level tracks while the menu stays open. **Abort Game** is at the bottom and asks for confirmation with **No** selected by default.
- In Descent II, **Drop Marker** opens a name dialog while the game is paused. Press **+** to write the label and **A** to place the marker and resume play. **B** returns to **Game Menu**. **Windows** lets you set both cockpit windows. In **Guide-Bot**, select a goal or choose **Rename Guide-Bot**. The **Windows** and **Guide-Bot** choices apply as soon as you select them.
- When a text or number field is active, press **+** to open the Switch keyboard. Text fields use the system's QWERTY mode and accept printable ASCII. Number fields use the numeric keypad. To name a save, select the slot with **A** first. Confirm the keyboard entry, then press **A** in the game to submit the field. A USB keyboard can also fill in the fields directly.
- The music settings' **Browse** entries can navigate the SD card from `sdmc:/`. Select a directory or an M3U playlist for level music, or an individual track for the main menu, briefings, credits, escape sequence, or ending. Relative paths in an SD card playlist are resolved from the playlist's directory.
- In the file browser, **L/R** jump to the first or last entry. D-pad left or right moves one page back or forward.
- In **Options → Controls → Customize Joystick**, press **A** to start a binding, **X** to clear it, or hold **−** and press **X** to reset the screen's bindings. While assigning an input, press **−** to cancel. If you have a pilot from the keyboard-and-mouse build, check **Use joystick** in Controls and reset the joystick bindings to load the Switch defaults.
- **L3** and **R3** open the **Weapon Wheel** by default. Both bindings can be changed in **Customize Joystick**. Hold either button and aim the left stick to select a primary weapon and the right stick to select a secondary weapon. Release the last held button to confirm the highlighted sectors. Center a stick to cancel its selection. In handheld mode, touch the screen to open the wheels, drag to a sector, and lift your finger to select it. Two fingers can select from both wheels independently.
- The fight continues while the wheels are open by default. Enable **Pause Game in Weapon Wheel** under **Controls** to pause during selection in single-player mode. Multiplayer games always continue during selection. The sticks control the wheels while you hold a wheel button and control the ship when you use touch alone.
- To bind tilt in **Customize Joystick**, press **A** on an axis field, then tilt the controller. **AX** measures left and right tilt with the controller held level at zero. Check **Enable 2nd Accelerometer** in **Controls** while holding the controller in your usual grip to set the second tilt axis's zero. Select **Reset Zero position** whenever your grip changes. The zero angle is saved with the pilot and logged in `gamelog.txt` along with the sensor readings. Both axes reach full input at 45° in either direction. When using paired Joy-Con, tilt the right Joy-Con.
- The default left stick controls thrust and sideways movement. The right stick turns and pitches. **AX** controls roll. **AY** controls vertical movement once the second accelerometer is enabled, and **L/ZL** also move up and down. **ZR/R** fire the primary and secondary weapons, **+** opens the map, and **−** opens the game menu. D-pad left and right cycle primary and secondary weapons. In Descent II, **A** activates the afterburner, and D-pad up and down toggle the headlight and transfer energy to shields. Reset the joystick bindings to apply these defaults to an existing pilot.
- **X** opens the delete prompt for the selected pilot or demo. Hold **−** and press **X** to open the high-score reset prompt. In the weapon priority lists, hold **X** while pressing D-pad up or down to move one row, and left or right to move to the first or last row. The existing USB shortcuts also cover demo format conversion and Descent II marker deletion.
- During demo playback, the D-pad and left stick act as arrow keys. Up resumes playback, down pauses, and left or right steps one frame. Hold **L** with left or right to rewind or fast-forward. Hold **R** with left or right to jump to the beginning or end. **−** exits playback.

## Multiplayer

Switch and PC players can use the same UDP session. Launch the same game (D1X or D2X) on each device with matching Rebirth versions and game data. Install the same mission files on each device when playing an add-on mission.

1. On the host, choose **Multiplayer → Host Game**, select a mission and mode, then choose **Start Game** to open the lobby.
2. On each guest, choose **Multiplayer → Find LAN Games**, select the session, then choose **Join Game**. On Switch, **Y** rescans and D-pad left or right changes pages.
3. In the Switch host's lobby, use **A** to toggle player selection, then select **Start Game**. On a PC host, press **Enter** to begin.

If discovery fails, choose **Join Game Manually** and enter the host's IPv4 address. Press **+** on Switch to edit the address or port, then **A** to connect. Keep **Game Port** at **42424** unless the host changed it in **Advanced Options**. Outside your local network, use the host's public IPv4 address and forward the host's UDP game port on its router.

## Playing ripped CD audio

Since the Nintendo Switch lacks a CD drive, rip the audio tracks on a computer and play them from the SD card using Jukebox. Use Ogg Vorbis (`.ogg`) or MP3 (`.mp3`). If your rip is in WAV format, convert each audio track first. For example, use FFmpeg to convert a track to Ogg Vorbis.

```sh
ffmpeg -i 06.wav -c:a libvorbis -q:a 5 06.ogg
```

1. Copy the tracks to a folder on the SD card, such as `sdmc:/Music/Descent/`. Track filenames are arbitrary.
2. In **Options → Sound & Music**, set **Music type** to **Jukebox**.
3. In **Path for level music (Browse...)**, select a folder containing just the level tracks or select an M3U playlist. An M3U lists one track per line in playback order. Relative paths are resolved from the playlist's directory.
4. Select **One track per level** to play the first listed track on level 1, the second on level 2, and so on. The list wraps when there are more levels than tracks.
5. Assign the other tracks individually with **Main menu (Browse...)**, **Briefing (Browse...)**, **Credits (Browse...)**, **Escape sequence (Browse...)**, and **Game ending (Browse...)**.

### Example for the 14-track Descent Macintosh CD

Track 01 contains the game data. If your rip numbers only the audio files, its first file corresponds to CD track 02. The following example uses filenames that match the original CD track numbers.

| File | Music setting |
| --- | --- |
| `02.ogg` | Main menu |
| `03.ogg` | Briefing |
| `04.ogg` | Escape sequence |
| `05.ogg` | Credits |
| `06.ogg`–`13.ogg` | Level music |
| `14.ogg` | Game ending |

Save this as `levels.m3u` next to the tracks and select it in **Path for level music (Browse...)**.

```text
06.ogg
07.ogg
08.ogg
09.ogg
10.ogg
11.ogg
12.ogg
13.ogg
```

## Testing

The accelerated renderer uses SDL2 with an explicit OpenGL ES 1.1 context. On Switch, the game takes its resolution from the system display mode at startup and checks for changes while running. Change the TV resolution in System Settings; there is no resolution or window mode picker in the Switch build. If the system query is unavailable, startup and dock transitions fall back to 1280×720 in handheld mode and 1920×1080 in docked mode.

The [fixed-function probe](../scripts/switch/gl-probe/README.md) passed at 1280×720 in Ryujinx with both ES 1.1 and an explicitly requested desktop compatibility profile. Merely asking for version 2.1 without setting the profile returned ES 3.2 and a black frame. The port uses ES 1.1 because the existing engine path links directly against the Switch Mesa portlib.

For a separate Ryujinx 1.4 test profile, create a fresh directory and point its virtual SD card at the staged test tree. This does not change the emulator's normal profile:

```sh
mkdir -p build/switch/ryujinx
ln -s "$PWD/build/switch/test-sd" build/switch/ryujinx/sdcard
Ryujinx --no-gui --root-data-dir "$PWD/build/switch/ryujinx" \
    --enable-keyboard --enable-mouse "$PWD/build/switch/test-sd/switch/d1x-rebirth.nro"
```

Run `d2x-rebirth.nro` the same way.

For a display regression test in Ryujinx 1.4, launch once with `--disable-docked-mode` and once without it. Check the `Switch drawable` line in the game's `saves/gamelog.txt` or the dimensions of an in-game screenshot (the host emulator window can stay the same size). The Switch game produced 1920×1080 docked and 1280×720 handheld in Ryujinx. A diagnostic build that substituted the system API's return values also resized from 1920×1080 to 720×480 in a level and back to 1280×720 with the automap open. On hardware, test dock/undock with the game open and compare a fixed TV resolution with Automatic in System Settings.

**Verified in Ryujinx 1.4.0 with PC retail data:** both games created a pilot using the emulated keyboard, rendered the first level, responded to flight controls and mouse fire, and loaded a saved game in a new emulator process. The staged FreePats bank was present during the audio tests; no external MIDI player or pre-rendered music files were used.

The controller smoke test in Ryujinx 1.4.0 covered pilot creation through the emulated keyboard applet, both games' first levels, map entry and exit, saving from the game menu, and loading after restarting the emulator. For a controller-only emulator run, map a host device to Player 1 and omit `--enable-keyboard` and `--enable-mouse` to keep the guest USB devices disabled.

On hardware, the controller smoke test should cover handheld controls, paired Joy-Con, a Pro Controller, reconnecting, and confirming or cancelling the system keyboard. To check the USB path and audio, create a pilot, start the first level, move and fire, check that level music continues over the effects, save with Alt+F2, exit, relaunch and choose Load Game.

## Development on hardware with NXLink

Install the game data and MIDI bank on the SD card once. In Homebrew Menu, press **Y** to activate NetLoader. Then run this from the PC on the same network, replacing the address with the console's address:

```sh
nxlink -a SWITCH_IP -s build/switch/d1x-rebirth.nro
```

`-s` keeps a listener for the game's console logs. A successful connection starts with `DXX-Rebirth: NXLink logging connected.` Game logs use a dedicated socket; stdout and stderr remain attached to their original devices. Upload, logging and return to Homebrew Menu after quitting Descent were verified on a physical Switch. The `DXX-Rebirth: engine shutdown complete.` line only confirms engine cleanup; verify the loader return on the console. If upload succeeds but no logs appear, check whether the Switch can connect back to the PC on TCP port 28771. The SD `gamelog.txt` still works without a receiver. NXLink does not stream video or forward input.
