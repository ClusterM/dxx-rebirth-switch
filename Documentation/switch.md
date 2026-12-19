# DXX-Rebirth for Nintendo Switch

## Features

- **Hardware-accelerated graphics.** OpenGL ES 1.1 rendering with colored dynamic lighting, texture filtering, transparency effects, and optional 4× multisampling.
- **Automatic display resolution.** The game follows the system-selected resolution when docking or undocking during play. Docked resolution follows the Switch's TV output setting.
- **Built-in MIDI music.** Both games play their MIDI soundtracks through TiMidity using the included FreePats instrument bank. Optional Descent 1 music packs can replace that soundtrack under Built-in/Addon Music.
- **Custom soundtracks.** Jukebox plays music from a folder or an M3U playlist.
- **SD card music browser.** Browse from `sdmc:/` to select music files, folders, and playlists anywhere on the SD card.
- **Native on-screen keyboard.** Press **+** on an active menu field to open the Nintendo Switch keyboard.
- **Controller and USB input.** Play with handheld controls, paired Joy-Con controllers, a Pro Controller, or a USB keyboard and mouse. Controller buttons and axes can be remapped per pilot.
- **Controller-friendly menus.** Save and load, change settings, record and play back demos, and control Jukebox from the controller. Descent II also exposes Guide-Bot commands, cockpit windows, and marker placement in the in-game menu.
- **Tilt controls.** Bind left/right and forward/back tilt to flight controls using the accelerometer in the console or controller.
- **HD Rumble.** The controller vibrates when you take damage, when your ship explodes, during the escape-tunnel explosions at the end of a level, and while a homing missile has a lock on you.
- **VR Kit stereoscopic 3D.** Play both games through Nintendo Labo VR Kit lenses in handheld mode.
- **Weapon wheels.** Hold a wheel button and use the two sticks to select primary and secondary weapons. In handheld mode, you can also select weapons by touch.
- **Cross-platform multiplayer.** Host or join UDP games with other Switch consoles and compatible DXX-Rebirth builds on other platforms.
- **Add-on missions.** Load custom missions from the SD card alongside the original campaigns.


## Install and play

Download the **DXX-Rebirth-Switch** package from the [GitHub Releases page](https://github.com/ClusterM/dxx-rebirth-switch/releases/), a successful [GitHub Actions run](https://github.com/ClusterM/dxx-rebirth-switch/actions) or [build it from source](#build-from-source). Copy the package's `switch/` directory to the root of your SD card.

1. For **Descent**, put your game data in `sdmc:/switch/dxx-rebirth-data/d1/` and launch **d1x-rebirth** from Homebrew Menu.
2. For **Descent II**, put your game data in `sdmc:/switch/dxx-rebirth-data/d2/` and launch **d2x-rebirth** from Homebrew Menu.

Each NRO goes directly under `sdmc:/switch/`. Use Homebrew Menu in application mode for the full memory budget. The package supplies the engines and the MIDI bank. You provide the game data. See the [game data file list](../INSTALL.markdown) for supported editions and optional Descent II movies. Optional Descent 1 music packs, PlayStation movies, and hi-res menus are described under [Music](#music) and [Optional Descent 1 add-ons](#optional-descent-1-add-ons).

Put add-on mission files and their accompanying HOG archives in the `missions/` subdirectory of the corresponding game data folder. The games create a `saves/` directory in each data folder for pilots, saved games, settings, demos, and `gamelog.txt`. Keep the shared instrument bank in `sdmc:/switch/dxx-rebirth-data/timidity/` for MIDI playback.


## Controls

The game reads one controller at a time: the handheld controls, a pair of Joy-Con controllers, or a Pro Controller. If more than one controller is connected or the active one disconnects, the system controller selection screen opens. Single-player games pause until you choose a controller. Multiplayer games keep running.

### Menus and text entry

- Menus: navigate with the D-pad or left stick. Press **A** to confirm and **B** to go back.
- Game: **−** opens the game menu.
- Map: **−** closes the map. In Descent II, hold **−** and press **+** to open **Markers** menu.
- Briefings: **A** advances and **B** skips. Either button skips a title screen or movie.
- Text fields: **+** to edit a focused text field with the system keyboard.
- Control bindings: **X** to clear, hold **−** and press **X** to restore defaults, press **−** by itself to cancel an active binding.
- File browser (music): **L** or **R** to jump to the first or last entry. D-pad **Left** or **Right** changes pages.
- Pilot select: Press **X** to open the delete prompt for the selected pilot.
- Demo select: Press **X** to open the delete prompt for the selected demo.
- Demo playback: **Minus** or **B** to exit, **Down** to pause, **Up** to resume, **Left** or **Right** to step one frame backward or forward. Hold **L** and press **Left** or **Right** to rewind or fast-forward, or hold **R** and press **Left** or **Right** to jump to the start or end.
- High scores: hold **−** and press **X** to open the high-score reset prompt.
- Weapon priority lists: hold **X** and press Up or Down to move a weapon one row, or Left or Right to move it to the first or last row.
- Everywhere: **−** acts as the **Escape** key.

For USB keyboard shortcuts, see **Game System Keys**, **Netgame System Keys**, and **Demo System Keys** under **Options → Controls**.

### Default flight controls

| Control | Action |
| --- | --- |
| Left stick | Throttle and sideways movement |
| Right stick | Turn and pitch |
| **L** / **ZL** | Move up / down |
| **ZR** / **R** | Fire primary / secondary weapon |
| **Y** / **B** / **X** | Fire flare / drop bomb / rear view |
| D-pad Left / Right | Cycle primary / secondary weapon |
| **+** / **−** | Automap / game menu |
| **L3** or **R3** | Open the weapon wheels |
| **A** | Afterburner in Descent II |
| D-pad Up / Down | Headlight / energy-to-shield transfer in Descent II |

To remap controls, go to **Options → Controls → Customize Joystick**. Press **A** to start a binding, **X** to clear one, or hold **−** and press **X** to restore defaults. Press **−** by itself to cancel an active binding. For an existing pilot, enable **Use joystick** and restore the defaults to apply the Switch layout.

### Tilt controls

The default layout uses **AX** for roll and **AY** for vertical movement. **AX** reads left/right tilt with the controller level at zero. To use forward/back tilt, hold the controller in your normal playing position and turn on **Enable 2nd (AY) accelerometer** under **Options → Controls**, in **Nintendo Switch Features**. Select **Reset AY zero position** if you change how you hold it (vertical, horizontal or any other angle).

Both axes reach full input at 45° of tilt in either direction. With paired Joy-Con controllers, tilt the right Joy-Con. To reassign an axis, start a binding in **Customize Joystick** and tilt in the direction you want to use.

### Nintendo Labo VR Kit

Open **VR Settings**, the last entry under **Options**, and turn on **VR Kit stereoscopic 3D**. The option is off by default and is saved with the pilot. In handheld mode the game shows a view for each eye and corrects the image for the lenses. Flight keeps your cockpit mode and HUD settings, and **F3** switches the cockpit as usual. The world fills each lens behind the cockpit, and the reticle stays on the lens axis. You can read the map and operate the game menus through the goggles. Use your usual flight controls. The goggles only fit the console without its Joy-Con, so if you also play in handheld mode without the goggles, turn on **Off with Joy-Con attached**: stereo then pauses whenever a Joy-Con sits on the console rails and returns once both are removed. It is off by default. The lens calibration screens stay in stereo either way.

The game switches to a regular picture in the dock and resumes stereoscopic 3D when you undock with the option still on. The system keyboard and controller selection use the console's standard display.

The game selects the OLED or LCD lens profile based on the console's hardware type, shown in **VR Settings**. If detection is unavailable, it uses the LCD profile. **Reset to LCD lens centers** and **Reset to OLED lens centers** under **Lens alignment…** select a profile manually, and an existing manual OLED preset is retained.

Calibrate with one eye at a time. Both eye images stay on screen; close the other eye yourself. Under **Lens alignment…**, move **Lens spacing** and **Lens height** until the rings sit in the middle of that lens and the outer ring follows the lens rim. The rings are drawn on the screen itself, so they mark the lens centre used by the correction. The rest of the screen is black, including during a game. Spacing starts at 586 pixels on the LCD profile and 519 pixels on the OLED profile. Height is zero when the lenses sit on the screen centre. **Reset to LCD lens centers** and **Reset to OLED lens centers** restore those starting points. Each eye image is cut at the centre of the screen, with a narrow black gap, so the right lens does not cover the left lens.

Under **Lens distortion…**, keep one eye closed. **K1** straightens the inner field and **K2** the lines near the rim. Recheck the inner lines after changing **K2**. The numbers are the radial coefficients multiplied by 100. A new pilot starts at **K1** 7 and **K2** 30, the pair that was most even on the Labo lenses of an OLED console. Some curve can remain near the rim, and the lenses also separate red, green and blue. A pilot that already has saved coefficients keeps them. The correction does not rescale the centre of the image, so world scale stays a separate control. **Set correction to zero** resets both for a straight grid on the bare screen.

Under **Stereo depth…**, look with both eyes. Opened from the game menu during flight, the screen shows the live view with only the settings over it, and each setting changes the picture as you adjust it. This is the easiest way to tune them. Opened from the main menu, it shows test targets: the white cross is drawn at the same place for both eyes, so it should fuse without moving the lenses. Then increase **Stereo depth** and compare the green near marker with the amber far marker. About 20% to 30% is a comfortable range. **World scale** is the flight field of view seen through the lenses. The game's normal projection is made for the bare screen, and the Labo lenses magnify a circle of that picture, so 100% makes the world look too large. It starts at 50% and ranges from 1% to 150%. Lower values widen the field of view during flight. Stereo depth does not depend on the LCD or OLED panel. The HUD, messages, menus and the automap are drawn on one flat interface panel. **Interface size** scales it from 30% to 150%, and **Interface dist.** sets how far it hangs, from 2 to 200 game units or far. A game unit is the world's own scale: a standard mine cube is 20 units across. The distance only changes the stereo depth of the panel; its apparent size is set by **Interface size** alone. At 100% and far it looks as it did before these settings existed. Each slider has the same number of steps, so a value saved by an older version can lie between two steps; it stays until you move that slider. **Reset stereo defaults** restores depth 25%, world scale 50%, interface size 100% and a far interface. The calibration screens work in handheld mode even with the gameplay VR checkbox off. The on-screen keyboard prompt appears in regular display mode. Leaving a calibration screen saves the values with the pilot. Changes appear in `gamelog.txt` and in the terminal when the game is launched with `nxlink -s`.

Enable **Head tracking** in **VR Settings** to look around during stereo flight. It uses the IMU inside the Switch. The ship follows the flight controls, and the interface panel with the HUD and reticle is fixed relative to the ship. Turn back toward the nose to see the instruments again. Menus, briefings and movies also stay in place while you turn your head. When you fly with attached Joy-Con, their tilt inputs for roll and slide are suspended while stereoscopic head tracking is enabled. Sticks and buttons still control the ship.

The console IMU starts settling in the menus when both VR options are enabled. If you enter a level while the IMU is still settling, the accelerometer provides the initial pitch and roll. Once the console orientation has settled, the game uses its fused orientation with filtered gravity correction. To set the forward heading, look toward the horizon, hold **−**, then press **+**. This also works in menus, except on the Descent II automap, where the same buttons open the marker menu. The game centers the heading using a fresh sample after loading a level. If the view slowly turns while the Switch is still, choose **Calibrate gyro drift…**. Set the Switch or assembled VR Kit on a flat surface, start calibration and keep it still for three seconds. This menu is where the game measures the yaw correction it saves with the pilot. Put on the goggles and center the heading again before flying.

### HD Rumble

HD Rumble is on by default. Turn it off with **HD Rumble** under **Options → Controls**, in **Nintendo Switch Features**. The choice is saved with the pilot.

The controller vibrates in these situations:
- **Damage.** Each hit produces a short jolt. Stronger hits feel heavier and last longer. You feel hits even while invulnerable.
- **Ship explosion.** Your ship explodes with a powerfull rumble.
- **Missile lock.** A homing missile lock produces a light buzz. It gets higher and stronger as the missile approaches, in step with the LOCK warning.
- **Level exit.** In the escape tunnel, each explosion behind you rumbles.


### Weapon wheels

Hold **L3** or **R3** (by default), then tilt the left stick toward a primary weapon and the right stick toward a secondary weapon. Release the held wheel buttons to confirm the highlighted choices. Center a stick before releasing to keep the current weapon on that side.

On the handheld touchscreen, touch to open the wheels, drag to a weapon, and lift your finger to select it. Use two fingers to pick a weapon on each side independently.

Enable **Pause game in weapon wheels** under **Options → Controls**, in **Nintendo Switch Features**, if you prefer to pause during selection in single-player games. Multiplayer games run while the wheels are open.

### In-game menu

Press **−** in a level to open **Game Menu**.

Besides standard save/load/options/abort there are:
- **Jukebox** control - play/pause/previous/next (if enabled).
- **Start Demo Recording** or **Stop Demo Recording** to start/stop demo recording.

Additionally, in Descent II:
- **Guide-Bot** to pick a goal or rename it.
- **Windows** to set the left and right cockpit views.
- **Drop Marker** to drop a marker, don't forget to press **+** to enter a label.


## Graphics and display

The game resolution is fully automatic. The game uses the resolution reported by the system: 1280×720 in handheld mode or TV resolution in docked mode. You can switch between portable and docked modes seamlessly.

You can enable anisotropic filtering, colored dynamic light, transparency effects, VSync, 4× multisampling, and HUD options just like on the other platforms.


## Music

Under **Options → Sound & Music**, choose **Built-in/Addon Music** for the HOG MIDI soundtrack or a music `.dxa` pack, or **Jukebox** for tracks from a folder or M3U playlist. Use one of those modes at a time. A music pack under Built-in/Addon Music and a Jukebox path for the same soundtrack will not work together: the game follows only the selected mode.

### Built-in music packs

Copy **one** music `.dxa` into `sdmc:/switch/dxx-rebirth-data/d1/` and leave **Built-in/Addon Music** selected. The pack replaces the song list from `descent.hog`, so do not install more than one music `.dxa` at once. The packs below are hosted by [PuMo](https://pumosoftware.com/) and listed in the [Inferno engine readme](https://github.com/nbayazes/Inferno/blob/engine/readme.md).

| Pack | Download |
| --- | --- |
| SC-55 MIDI (recommended default) | [d1xr-sc55-music.dxa](https://pumosoftware.com/files/descent/dxa/d1xr-sc55-music.dxa) |
| OPL3 MIDI | [d1xr-opl3-music.dxa](https://pumosoftware.com/files/descent/dxa/d1xr-opl3-music.dxa) |
| Roland SC MIDI | [d1midi-rolandsc.dxa](https://pumosoftware.com/files/descent/dxa/d1midi-rolandsc.dxa) |
| AWE64 MIDI | [d1midi-awe64.dxa](https://pumosoftware.com/files/descent/dxa/d1midi-awe64.dxa) |
| Macintosh CD audio | [d1cda-mac.dxa](https://pumosoftware.com/files/descent/dxa/d1cda-mac.dxa) |

The Macintosh CD pack is the same soundtrack as the Jukebox Mac CD rip below, already mapped to levels. Prefer the `.dxa` under Built-in/Addon Music, or rip the CD for Jukebox; do not use both at once.

### Jukebox

1. Copy Ogg Vorbis (`.ogg`) or MP3 (`.mp3`) tracks to a folder on the SD card, such as `sdmc:/Music/Descent/`.
2. Open **Path for level music (Browse...)** and select an M3U playlist or open a folder and choose `<this directory>`.
3. Use the other **Browse...** entries to assign individual tracks for the main menu, briefings, credits, escape sequence, and ending.

In the file browser, press **L** or **R** to jump to the first or last entry. D-pad **Left** or **Right** changes pages. In a level, open **Game Menu → Jukebox** to play or pause, or select the previous or next track.

### Playing ripped CD audio through Jukebox

Since the Nintendo Switch lacks a CD drive, rip the audio tracks on a computer and play them from the SD card through Jukebox. Use Ogg Vorbis or MP3 so the music browser can list the tracks. For a WAV rip, you can convert each track with FFmpeg.

```sh
ffmpeg -i 06.wav -c:a libvorbis -q:a 5 06.ogg
```

On the 14-track Descent Macintosh CD, track 01 contains the game data. If your rip starts numbering at the first audio track, its first file corresponds to CD track 02. With filenames matching the CD track numbers, use the following mapping.

| File | Music setting |
| --- | --- |
| `02.ogg` | Main menu |
| `03.ogg` | Briefing |
| `04.ogg` | Escape sequence |
| `05.ogg` | Credits |
| `06.ogg`–`13.ogg` | Level music |
| `14.ogg` | Game ending |

For level music, save the following as `levels.m3u` next to the tracks and choose it in **Path for level music (Browse...)**.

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

Don't forget to select **One track per level**. If you already use [d1cda-mac.dxa](https://pumosoftware.com/files/descent/dxa/d1cda-mac.dxa) under Built-in/Addon Music, skip this Jukebox setup.


## Optional Descent 1 add-ons

These `.dxa` archives go in `sdmc:/switch/dxx-rebirth-data/d1/` next to the retail data. They are optional and independent of the music packs above. Downloads are from the [RHH-Ports Descent addons](https://github.com/JeodC/RHH-Ports/tree/main/ports/released/descent-1-2/addons/descent/other) tree used with D1X-Rebirth.

| Add-on | Download | Notes |
| --- | --- | --- |
| PlayStation intro and briefing movies | [d1x-psx-movies.dxa.001](https://github.com/JeodC/RHH-Ports/blob/main/ports/released/descent-1-2/addons/descent/other/d1x-psx-movies.dxa.001) and [.002](https://github.com/JeodC/RHH-Ports/blob/main/ports/released/descent-1-2/addons/descent/other/d1x-psx-movies.dxa.002) | Join the parts before use (see below). |
| PlayStation briefing voiceovers | [d1x-psx-briefing-audio.dxa](https://github.com/JeodC/RHH-Ports/blob/main/ports/released/descent-1-2/addons/descent/other/d1x-psx-briefing-audio.dxa) | Used when a text briefing runs. Some message numbers have no clip in this pack. |
| High-resolution menus and fonts | [d1xr-hires.dxa](https://github.com/JeodC/RHH-Ports/blob/main/ports/released/descent-1-2/addons/descent/other/d1xr-hires.dxa) | Mac-style hi-res UI assets. |
| Widescreen menu backgrounds | [d1xr-ws-menus.dxa](https://github.com/JeodC/RHH-Ports/blob/main/ports/released/descent-1-2/addons/descent/other/d1xr-ws-menus.dxa) | High-resolution title and briefing screens. |

The movies archive is split for GitHub. Join the parts into a single `.dxa` that Rebirth can mount:

```sh
cat d1x-psx-movies.dxa.001 d1x-psx-movies.dxa.002 > d1x-psx-movies.dxa
```

Copy only the combined `d1x-psx-movies.dxa` to the SD card. Rebirth mounts archives whose names end in `.dxa`; the `.001` / `.002` pieces alone are ignored.

When the movies are present, they play instead of the static title screens and instead of the level 1 text briefing. Without the movies, those screens come from `d1xr-ws-menus.dxa` or the retail HOG, and briefing voiceovers come from `d1x-psx-briefing-audio.dxa` when that pack is installed. You can keep the hi-res menu packs with or without the movies.


## Multiplayer

Use the same game (D1X or D2X), compatible Rebirth versions, and matching mission data on each device. For an add-on mission, install the same files for all players.

1. On the host, choose **Multiplayer → Host Game**, choose a mission and a mode such as **Cooperative** or **Anarchy**, then select **Start Game** to open the lobby.
2. On each guest, choose **Multiplayer → Find LAN Games**, select the session, then choose **Join Game**. On Switch, **Y** rescans and D-pad Left or Right changes pages.
3. In the Switch host's lobby, press **A** on a player to change their selection, then choose **Start Game** to start the level. On a PC host, press **Enter** to start.

If discovery fails, choose **Join Game Manually** and enter the host's IPv4 address. On Switch, press **+** to edit the address or port, then **A** to connect. **Game Port** defaults to **42424** and can be changed by the host in **Advanced Options**. For direct connections over the internet, connect to the host's public IPv4 address and forward the chosen UDP game port on the host's router.

Use a USB keyboard for in-game chat and message macros. **F8** opens chat.

**Do not suspend the game** (open the Nintendo Switch system menu, on-screen keyboard) during multiplayer.


## Build from source

On Debian or Ubuntu with devkitPro installed, run these commands from the repository root.

```sh
sudo dkp-pacman -S --needed switch-dev switch-sdl2 switch-sdl2_image switch-sdl2_mixer switch-physfs switch-mesa
sudo apt-get install scons python3 pkg-config imagemagick freepats
bash scripts/switch/build.sh
bash scripts/switch/stage-sd.sh
```

The build writes both NROs to `build/switch/` and embeds the Homebrew Menu icons. Staging assembles the installable SD layout in `build/switch/sd/`.

To prepare a local test card with PC retail data, point the script at your game installations. Either game may be omitted.

```sh
python3 scripts/switch/stage-data.py build/switch/test-sd \
    --d1 /path/to/DESCENT --d2 /path/to/DESCENT2
bash scripts/switch/stage-sd.sh build/switch/test-sd
```


## Development

### Testing in Ryujinx

Use a separate profile and point its virtual SD card at the test tree.

```sh
profile=$(mktemp -d "$PWD/build/switch/ryujinx-test.XXXXXX")
ln -s "$PWD/build/switch/test-sd" "$profile/sdcard"
Ryujinx --no-gui --root-data-dir "$profile" \
    "$PWD/build/switch/test-sd/switch/d1x-rebirth.nro"
```

Substitute `d2x-rebirth.nro` to test Descent II. Map a controller to Player 1 for controller testing. Add `--enable-keyboard --enable-mouse` to test USB input. To compare handheld and docked resolutions, launch with and without `--disable-docked-mode` and check the `Switch drawable` line in the game's `saves/gamelog.txt`.

### Testing on hardware with NXLink

Install the data and MIDI bank on the SD card first. Press **Y** in Homebrew Menu to open NetLoader. On a PC on the same network, replace `SWITCH_IP` with the console's IP address and run the following.

```sh
nxlink -a SWITCH_IP -s build/switch/d1x-rebirth.nro
```

The `-s` option listens for game logs. If the upload succeeds and no logs arrive, check the connection from the Switch back to the PC on TCP port 28771. Logs are also written to the game's `saves/gamelog.txt`.
