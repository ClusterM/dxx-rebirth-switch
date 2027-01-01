# DXX-Rebirth for Nintendo Switch (by Cluster)

## Features

- **Graphics.** The game supports colored dynamic lighting, texture filtering, transparency effects, and 4× multisampling.
- **Display resolution.** The game uses the resolution that the system selects and follows docking and undocking.
- **Controllers.** Play in handheld mode, with a pair of Joy-Con, with a Pro Controller, or with a USB keyboard and mouse. To switch controllers during play, connect another one and select it in the system controller screen. Each pilot has its own layout.
- **No keyboard needed.** Functions that use fixed keyboard keys on a PC, such as the Jukebox, demo recording, markers, and Guide-Bot commands, have controller buttons or entries in the [game menu](#game-menu).
- **Tilt controls.** Bind the tilt of the console or the controller to flight controls. You can even bank the ship just by tilting the controller!
- **HD Rumble.** By default, the controller vibrates when you take damage, when your ship explodes, and when a homing missile locks on.
- **On-screen keyboard.** Press **+** on a text field to type with the Switch on-screen keyboard.
- **MIDI music.** Both games play their MIDI soundtracks with the included instrument bank.
- **Jukebox.** Jukebox plays your own tracks from the SD card. You can browse the SD card and pick folders, playlists, or single files right from the game.
- **Weapon wheels.** Pick a weapon with either stick or by touch.
- **Touchscreen.** Tap, scroll, and drag sliders in the menus. On the [automap](#automap), drag the map with one finger, or use two fingers to zoom, roll, and turn it.
- **Cross-platform multiplayer.** Play with other Switch consoles and with DXX-Rebirth on other platforms.
- **Add-ons.** Install music packs, CD soundtracks, high-resolution menus, movies, and add-on missions.
- **Nintendo Labo VR Kit.** Play in stereoscopic 3D through the VR Kit lenses. Head tracking works too: turn your head to look around.

## Install and play

You provide the game data. The [game data file list](../INSTALL.markdown) shows the supported editions and the optional Descent II movies.

1. Download the **DXX-Rebirth-Switch** package from the [GitHub Releases page](https://github.com/ClusterM/dxx-rebirth-switch/releases/). You can also take it from a successful [GitHub Actions run](https://github.com/ClusterM/dxx-rebirth-switch/actions), or [build it from source](#build-from-source).
2. Copy the `switch/` directory from the package to the root of your SD card.
3. Copy the Descent data to `sdmc:/switch/dxx-rebirth-data/d1/`.
4. Copy the Descent II data to `sdmc:/switch/dxx-rebirth-data/d2/`.
5. Hold **R** while you start any game on the console. Homebrew Menu opens in application mode, which gives the game all of its memory.
6. Start **d1x-rebirth** for Descent or **d2x-rebirth** for Descent II.

Each game keeps pilots, saved games, settings, and demos in the `saves/` directory of its data folder. To watch other demos, copy their `.dem` files to `saves/demos/`. To install music packs, graphics, or add-on missions, see [Add-ons](#add-ons).


## Controls

Play with Joy-Con attached to the console, a pair of detached Joy-Con, or a Pro Controller. A single Joy-Con is not supported.

You can also play with a USB keyboard and mouse. For USB keyboard shortcuts, open **Options → Controls** and see **Game System Keys**, **Netgame System Keys**, and **Demo System Keys**.

### Flight controls

#### Default flight controls

| Control | Action |
| --- | --- |
| Left stick | Throttle and sideways movement |
| Right stick | Turn and pitch |
| **L** | Move up |
| **ZL** | Move down |
| **ZR** | Fire the primary weapon |
| **R** | Fire the secondary weapon |
| **Y** | Fire a flare |
| **B** | Drop a bomb |
| **X** | Rear view |
| **D-pad Left** | Next primary weapon |
| **D-pad Right** | Next secondary weapon |
| **+** | Automap |
| **−** | Game menu |
| **L3** or **R3** | Weapon wheels |
| **A** | Afterburner in Descent II |
| **D-pad Up** | Headlight in Descent II |
| **D-pad Down** | Energy-to-shield transfer in Descent II |

#### Tilt controls

The default layout uses two tilt axes:

- **AX** reads the left and right tilt and controls roll. Zero is the controller held level.
- **AY** reads the forward and back tilt and controls vertical movement. It is off by default.

To turn on **AY**:

1. Hold the controller in your normal playing position.
2. Open **Options → Controls**.
3. In **Nintendo Switch Features**, turn on **Enable 2nd (AY) accelerometer**.

If you change how you hold the controller, select **Reset AY zero position**.

Both axes reach full input at 45° of tilt in either direction. With a pair of Joy-Con, tilt the right Joy-Con. To assign tilt to another action, start a binding in **Customize Joystick** and tilt the controller in the direction that you want.

#### Remap flight controls

Open **Options → Controls → Customize Joystick**. In the binding list, use these buttons:

| Control | Action |
| --- | --- |
| **A** | Start a binding |
| **X** | Clear a binding |
| Hold **−** and press **X** | Restore the default layout |
| **−** during a binding | Cancel the binding |

You cannot remap **−**. If a pilot from an older version does not use the Switch layout, turn on **Use joystick** and restore the default layout.

### Other controls

#### Everywhere

| Control | Action |
| --- | --- |
| **−** | Escape key |
| Hold **−** and press **+** | Set the forward direction for VR head tracking |

#### Any menu

| Control | Action |
| --- | --- |
| **D-pad** or either stick | Move the selection |
| **A** | Confirm |
| **B** | Go back |

In handheld mode, you can also use the touchscreen. Tap an item to select it, drag to scroll or to move a slider, and tap outside the menu to go back.

#### Any text field

| Control | Action |
| --- | --- |
| **+** | Open the Switch on-screen keyboard |

#### Automap

| Control | Action |
| --- | --- |
| **−** or **B** | Close the automap |
| Hold **−** and press **A** | Open the **Markers** menu in Descent II |
| Hold **−** and press **Y** or **X** | Show fewer or more of the map around you |
| Drag one finger on the touchscreen | Move the map |
| Pinch or spread two fingers | Zoom out or in |
| Rotate two fingers | Roll the map |
| Drag two fingers together | Turn the map |

#### Briefings and movies

| Control | Action |
| --- | --- |
| **A** | Show the next page |
| **B** | Skip the briefing |
| **A**, **B**, or a tap on a title screen or movie | Skip it |

#### Pilot list and demo list

| Control | Action |
| --- | --- |
| **X** | Delete the selected item after you confirm |

#### High scores

| Control | Action |
| --- | --- |
| Hold **−** and press **X** | Reset the high scores after you confirm |

#### Weapon priority list

| Control | Action |
| --- | --- |
| Hold **X** and press **D-pad Up** or **D-pad Down** | Move the weapon one row |
| Hold **X** and press **D-pad Left** or **D-pad Right** | Move the weapon to the first or the last row |

#### Music file browser

| Control | Action |
| --- | --- |
| **L** or **R** | Jump to the first or the last entry |
| **D-pad Left** or **D-pad Right** | Show the previous or the next page |

#### Demo playback

| Control | Action |
| --- | --- |
| **B** or **−** | Stop playback |
| **D-pad Down** | Pause |
| **D-pad Up** | Resume |
| **D-pad Left** or **D-pad Right** | Step one frame back or forward |
| Hold **L** and press **D-pad Left** or **D-pad Right** | Rewind or fast-forward |
| Hold **R** and press **D-pad Left** or **D-pad Right** | Jump to the start or the end |

### Weapon wheels

1. Hold **L3** or **R3**, the default wheel buttons.
2. Tilt the left stick toward a primary weapon.
3. Tilt the right stick toward a secondary weapon.
4. Release the buttons to select the highlighted weapons.

To keep the current weapon on one side, center that stick before you release the buttons.

In handheld mode, you can also use the touchscreen. Touch the screen to open the wheels, drag to a weapon, and lift your finger to select it. To select a weapon on each side, use two fingers.

By default, the wheels do not pause the game. To pause a single-player game while the wheels are open, turn on **Pause game in weapon wheels** under **Options → Controls**, in **Nintendo Switch Features**. A multiplayer game never pauses.

### Game menu

On a PC, many functions use fixed keyboard keys. A controller does not have enough buttons for all of them, so the game menu gives access to these functions.

Press **−** in flight to open the game menu. Besides **Save Game...**, **Load Game...**, **Options...**, and **Abort Game**, the menu has these entries:

- **Jukebox...** plays, pauses, and changes Jukebox tracks.
- **Start Demo Recording** starts a demo. During recording, the entry changes to **Stop Demo Recording**.

Descent II adds these entries:

- **Guide-Bot...** sends the Guide-Bot to a goal or renames it.
- **Windows...** sets the left and the right cockpit views.
- **Drop Marker...** drops a marker. To type its label, press **+**.
- **Drop Primary Weapon** and **Drop Secondary Weapon** drop the selected weapon.

Also, Konami Code.

### HD Rumble

HD Rumble is on by default. To turn it off, open **Options → Controls** and turn off **HD Rumble** in **Nintendo Switch Features**.

The controller vibrates in these situations:

- **Damage.** Each hit gives a short jolt. A stronger hit gives a heavier and longer jolt.
- **Ship explosion.** The rumble is strong and fades over one second.
- **Missile lock.** A homing missile lock gives a light buzz. The buzz gets higher and stronger as the missile approaches, in step with the LOCK warning.
- **Level exit.** Each explosion behind you in the escape tunnel gives a jolt.


## Music

Open **Options → Sound & Music** and choose the music type:

- **Built-in/Addon Music** plays the game's MIDI soundtrack or an installed [music pack](#music-packs).
- **Jukebox** plays your own tracks.

The game plays only the selected type.

### Jukebox

1. Copy Ogg Vorbis (`.ogg`) or MP3 (`.mp3`) tracks to a folder on the SD card, such as `sdmc:/Music/Descent/`.
2. Select **Path for level music (Browse...)**.
3. Select an M3U playlist, or open a folder and choose `<this directory>`.
4. To assign a track to the main menu, the briefings, the credits, the escape sequence, or the ending, use the other **Browse...** entries.

In flight, open the game menu and select **Jukebox...** to play, pause, or change tracks.


## Add-ons

An add-on is a `.dxa` archive with replacement music, graphics, or movies. Copy add-ons to the data folder of the game:

- Descent: `sdmc:/switch/dxx-rebirth-data/d1/`
- Descent II: `sdmc:/switch/dxx-rebirth-data/d2/`

The game loads every `.dxa` file in that folder when it starts. Some add-ons come as `.7z` archives or in numbered parts. Unpack or join them on a computer, and copy only the resulting `.dxa` file. The RHH-Ports project lists more add-ons for [Descent](https://github.com/JeodC/RHH-Ports/blob/main/ports/released/descent-1-2/addons/descent/README.md) and for [Descent II](https://github.com/JeodC/RHH-Ports/blob/main/ports/released/descent-1-2/addons/descent2/README.md).

### Music packs

A music pack replaces the soundtrack of **Built-in/Addon Music**. Install only one pack in each data folder. The SC-55 packs are a good first choice.

| Game | Pack | Download |
| --- | --- | --- |
| Descent | SC-55 MIDI | [d1xr-sc55-music.dxa](https://pumosoftware.com/files/descent/dxa/d1xr-sc55-music.dxa) |
| Descent | OPL3 MIDI | [d1xr-opl3-music.dxa](https://pumosoftware.com/files/descent/dxa/d1xr-opl3-music.dxa) |
| Descent | Roland SC MIDI | [d1midi-rolandsc.dxa](https://pumosoftware.com/files/descent/dxa/d1midi-rolandsc.dxa) |
| Descent | AWE64 MIDI | [d1midi-awe64.dxa](https://pumosoftware.com/files/descent/dxa/d1midi-awe64.dxa) |
| Descent | Macintosh CD audio | [d1cda-mac.dxa](https://pumosoftware.com/files/descent/dxa/d1cda-mac.dxa) |
| Descent II | SC-55 MIDI | [d2xr-sc55-music.dxa](https://github.com/JeodC/RHH-Ports/blob/main/ports/released/descent-1-2/addons/descent2/music/d2xr-sc55-music.dxa) |
| Descent II | OPL3 MIDI | [d2xr-opl3-music.dxa](https://github.com/JeodC/RHH-Ports/blob/main/ports/released/descent-1-2/addons/descent2/music/d2xr-opl3-music.dxa) |
| Descent II | Roland SC MIDI | [d2midi-rolandsc.dxa](https://github.com/JeodC/RHH-Ports/blob/main/ports/released/descent-1-2/addons/descent2/music/d2midi-rolandsc.dxa) |
| Descent II | AWE64 MIDI | [d2midi-awe64.dxa](https://github.com/JeodC/RHH-Ports/blob/main/ports/released/descent-1-2/addons/descent2/music/d2midi-awe64.dxa) |

[PuMo](https://pumosoftware.com/) hosts the Descent packs. The CD audio packs for Descent II come from the Macintosh release, Descent Maximum, and The Definitive Collection. They are split `.7z` archives in the [Descent II music folder](https://github.com/JeodC/RHH-Ports/tree/main/ports/released/descent-1-2/addons/descent2/music).

### Graphics and movies

| Game | Add-on | Download |
| --- | --- | --- |
| Descent | High-resolution menus, briefing images, and fonts | [d1xr-hires.dxa](https://github.com/JeodC/RHH-Ports/blob/main/ports/released/descent-1-2/addons/descent/other/d1xr-hires.dxa) |
| Descent | Widescreen menu backgrounds | [d1xr-ws-menus.dxa](https://github.com/JeodC/RHH-Ports/blob/main/ports/released/descent-1-2/addons/descent/other/d1xr-ws-menus.dxa) |
| Descent | PlayStation intro and briefing movies | [d1x-psx-movies.dxa.001](https://github.com/JeodC/RHH-Ports/blob/main/ports/released/descent-1-2/addons/descent/other/d1x-psx-movies.dxa.001) and [d1x-psx-movies.dxa.002](https://github.com/JeodC/RHH-Ports/blob/main/ports/released/descent-1-2/addons/descent/other/d1x-psx-movies.dxa.002) |
| Descent | PlayStation briefing voiceovers | [d1x-psx-briefing-audio.dxa](https://github.com/JeodC/RHH-Ports/blob/main/ports/released/descent-1-2/addons/descent/other/d1x-psx-briefing-audio.dxa) |
| Descent II | Widescreen menu backgrounds | [d2xr-ws-menus.dxa](https://github.com/JeodC/RHH-Ports/blob/main/ports/released/descent-1-2/addons/descent2/other/d2xr-ws-menus.dxa) |

The PlayStation movies come in two parts. Join them into one file before you copy it:

```sh
cat d1x-psx-movies.dxa.001 d1x-psx-movies.dxa.002 > d1x-psx-movies.dxa
```

The movies replace the static title screens and the text briefing of level 1.

### Add-on missions

Copy add-on missions to the `missions/` directory in the data folder of the game:

- Descent: `sdmc:/switch/dxx-rebirth-data/d1/missions/`
- Descent II: `sdmc:/switch/dxx-rebirth-data/d2/missions/`

A mission is a `.msn` file for Descent or a `.mn2` file for Descent II, with a `.hog` file of the same name. For example, the Descent II expansion Vertigo is `d2x.mn2` and `d2x.hog`. You can put missions in subdirectories. Each subdirectory appears as a folder in the mission list.

To play a mission, select it in **New Game**. The [Descent Mission Archive](https://sectorgame.com/dxma/) has many more missions.


## Multiplayer

Every player needs the same game, a recent DXX-Rebirth build, and the same mission files.

Do not suspend the game during a multiplayer match. The HOME menu and the Switch on-screen keyboard both suspend it.

1. On the host, choose **Multiplayer → Host Game**.
2. Choose a mission and a mode, such as **Cooperative** or **Anarchy**.
3. Select **Start Game** to open the lobby.
4. On each guest, choose **Multiplayer → Find LAN Games**. To scan again, press **Y**. To change the page, press **D-pad Left** or **D-pad Right**.
5. Select the session and choose **Join Game**.
6. On a Switch host, press **A** on a player to change the selection of that player, and then choose **Start Game**. On a PC host, press **Enter**.

If the guest does not find the host, choose **Join Game Manually** and enter the IPv4 address of the host. On Switch, press **+** to edit the address or the port, and press **A** to connect. The default game port is 42424. The host can change it in **Advanced Options**. To connect over the internet, use the public IPv4 address of the host, and forward the UDP game port on the router of the host.

Chat and message macros need a USB keyboard. Press **F8** to open the chat.


## VR

It is hard to believe, but the Nintendo Switch can give you a pretty decent VR experience if you set everything up correctly. Simple VR games for it already exist, and so does an official cardboard headset, the Nintendo Labo VR Kit. The main rule of using the Nintendo Labo VR Kit is... do not use the Nintendo Labo VR Kit! Seriously, it is terrible:

- You cannot adjust the distance between the lenses to match your eyes.
- You cannot adjust the focus to your eyesight.
- The lenses have a horrible, unnatural curvature.
- It has no head strap.
- It has no soft padding, so it digs into your skin.

Luckily, third-party VR headsets for the Switch are easy to find. I recommend the **Devaso VR Headset**: it is well made and comfortable. Start with these settings for it:

- **K1** and **K2**: 15 and 0. To set both, select **Reset to Devaso VR Headset** in **Lens distortion…**.
- **Lens spacing**: match the lens distance that you set on the headset. That distance must match the distance between your own pupils. A caliper and a prescription from your eye doctor will help. Take your time with this setting, because comfortable play depends on it.
- Everything else: to your taste.

The sections below explain how to set everything up. Once again, do not rush the setup: a careful one is what lets you play without discomfort and enjoy the game.

### Turn on stereoscopic 3D

Open **Options → VR Settings** and turn on **VR Kit stereoscopic 3D**. In handheld mode, the game shows one image for each eye and corrects the images for the lenses. In the dock, the game shows the regular picture.

If you also play in handheld mode without the goggles, turn on **Off with Joy-Con attached**. Stereoscopic 3D then pauses while a Joy-Con is attached to the console.

### Calibrate the lenses

All the initial settings are for the Nintendo Labo VR Kit and your console model (LCD or OLED), which the game detects by itself. Calibrate each lens with your other eye closed.

1. Open **Lens alignment…**.
2. Move **Lens spacing** and **Lens height** until the rings are centered in the lens. The outer ring must follow the lens rim.
3. Open **Lens distortion…**.
4. Adjust **K1** until the inner lines of the grid are straight.
5. Adjust **K2** until the lines near the rim are straight.
6. Check the inner lines again.

### Set the depth and the interface

The interface is the HUD, the messages, the menus, and the automap. The game draws it on one flat panel in front of you.

Open **Stereo depth…** and look with both eyes. To see the result in flight, open the screen from the game menu. The settings then appear over the live view and change it while you adjust them. From the main menu, the screen shows test targets instead. The white cross must look like one cross without lens movement. The green marker is near, and the amber marker is far.

The screen has four settings:

- **Stereo depth** sets the strength of the 3D effect. The default is 50%.
- **World scale** sets the field of view in flight. The lenses magnify the picture, so at full scale the world looks too large. A lower value widens the view. The default is 50%.
- **Interface size** sets the size of the interface.
- **Interface dist.** sets the distance to the interface in game units. A standard mine cube is 20 units across. The distance changes the depth of the interface, not its size.

**Reset stereo defaults** restores all four settings.

### Head tracking

> [!WARNING]
> Descent supported VR headsets back in 1995, but head tracking was barely there. Head tracking in this port is very experimental, so use it with care. A game like Descent can make you motion sick even in a good modern VR headset, and the cardboard VR Kit is far from that. You can look all the way around, but if you are new to VR, keep head turns small unless you want to see your breakfast again.

Turn on **Head tracking** in **VR Settings** to look around in flight. The game reads the motion sensor in the console. The HUD stays in front of the ship. Menus and briefings stay in place while you turn your head. While head tracking is on, the game ignores the tilt of attached Joy-Con.

To set the forward direction, look toward the horizon. Then hold **−** and press **+**. The game also resets the forward direction when a level loads.

The motion sensor drifts, so the view can slowly turn away while you hold your head still. To prevent this, it is highly recommended to calibrate the gyro drift every time you start the game:

1. Select **Calibrate gyro drift…** in **VR Settings**.
2. Put the console or the VR Kit down on a table. Any side can face up.
3. Select **Start calibration** and do not touch the console for three seconds.
4. Set the forward direction again before you fly.

The calibration lasts until you exit the game.

Even after the calibration, a little drift can remain, so over time the forward direction can move away from the front of your head. **Auto-center** in **VR Settings** corrects this. It slowly turns the forward direction toward where you look. Most of the time you look ahead, so the forward direction stays in front of you. However, high **Auto-center** values can cause severe discomfort in menus and on the automap.

The setting is the turn speed in degrees per minute, from 0 to 400. It is off by default. At 100 degrees per minute, less than 2 degrees per second, you barely notice the turn when you look around in flight. A higher value corrects drift faster, but the HUD follows your glance more. A lower value keeps the HUD steadier, but corrects drift slower. Select **off** to keep the forward direction fixed. You then reset it yourself with **−** and **+**.

If you play leaning back in a chair, set **Seat recline** in **VR Settings** to the angle of the chair back. The view then looks straight ahead when your head is tilted back by that angle.


## Build from source

On Debian or Ubuntu with devkitPro installed, run these commands from the repository root:

```sh
sudo dkp-pacman -S --needed switch-dev switch-sdl2 switch-sdl2_image switch-sdl2_mixer switch-physfs switch-mesa
sudo apt-get install scons python3 pkg-config freepats
bash scripts/switch/build.sh
bash scripts/switch/stage-sd.sh
```

`build.sh` writes both NROs with their Homebrew Menu icons to `build/switch/`. `stage-sd.sh` assembles the SD card layout in `build/switch/sd/`.

To prepare a test card with the PC retail data, give the script the directories of your game installations. You can leave out either game.

```sh
python3 scripts/switch/stage-data.py build/switch/test-sd \
	--d1 /path/to/DESCENT --d2 /path/to/DESCENT2
bash scripts/switch/stage-sd.sh build/switch/test-sd
```


## Development

### Test in Ryujinx

Create a separate Ryujinx profile, and link its virtual SD card to the test card:

```sh
profile=$(mktemp -d "$PWD/build/switch/ryujinx-test.XXXXXX")
ln -s "$PWD/build/switch/test-sd" "$profile/sdcard"
Ryujinx --no-gui --root-data-dir "$profile" \
	"$PWD/build/switch/test-sd/switch/d1x-rebirth.nro"
```

- To test Descent II, use `d2x-rebirth.nro`.
- To test a controller, map it to Player 1.
- To test USB input, add `--enable-keyboard --enable-mouse`.
- To compare the handheld and the docked resolution, start once with `--disable-docked-mode` and once without it. Then compare the `Switch drawable` line in `saves/gamelog.txt`.

### Test on the console with NXLink

1. Install the game data and the MIDI bank on the SD card.
2. In Homebrew Menu, press **Y** to open NetLoader.
3. On a computer in the same network, run this command with the IP address of the console:

	```sh
	nxlink -a SWITCH_IP -s build/switch/d1x-rebirth.nro
	```

With `-s`, `nxlink` shows the game log. If the upload succeeds but no log arrives, check that the console can reach the computer on TCP port 28771. The game also writes the log to `saves/gamelog.txt`.
