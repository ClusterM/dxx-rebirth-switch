# DXX-Rebirth Switch emulator testing

Run these commands from the repository root. The local Ryujinx binary is `/home/cluster/opt/ryujinx/Ryujinx`. This procedure uses Ryujinx 1.4.0, Xvfb, xdotool, ImageMagick and FFmpeg. It gives each test run its own X11 display, Ryujinx profile and virtual SD card. The game window has focus inside Xvfb while the real desktop remains available.

## Prepare the build and virtual SD card

```bash
bash scripts/switch/build.sh

ryujinx=/home/cluster/opt/ryujinx/Ryujinx
run=$(mktemp -d "$PWD/build/switch/emu-test.XXXXXX")
sd="$run/sd"
profile="$run/profile"
data="$sd/switch/dxx-rebirth-data"
mkdir -p "$profile"

python3 scripts/switch/stage-data.py "$sd" \
    --d1 /home/cluster/Games/Descent/DESCENT \
    --d2 /home/cluster/Games/Descent2/DESCENT2
bash scripts/switch/stage-sd.sh "$sd"
ln -s "$sd" "$profile/sdcard"

for game_dir in d1 d2; do
    mkdir -p "$data/$game_dir/saves"
    printf '%s\n' -safelog >"$data/$game_dir/saves/${game_dir}x.ini"
done
sha256sum "$sd/switch/"*.nro >"$run/nro.sha256"
printf 'Test artifacts: %s\n' "$run"
```

`-safelog` writes the guest log without buffering, so the startup check can read it while the game is still running. For an existing test card, add that line to its existing `d1x.ini` or `d2x.ini`. To reach the pilot menu faster in a test unrelated to intros, add `-notitles` and `-nomovies` as separate lines in the test INI. Keep the same profile and SD card for restart and persistence tests. Restage after rebuilding with `bash scripts/switch/stage-sd.sh "$sd"` while the emulator is stopped. Keep test cards with retail game data, pilots and saves out of distribution packages.

Pass both `--no-gui` and `--root-data-dir "$profile"` to Ryujinx, including when checking flags with `--help`. A bare `--help` or `--version` can open the usual GUI and load the desktop profile in this build. Start with an empty emulator profile for homebrew. If the host reports missing keys or firmware that blocks startup, set up the test profile with your own dumps.

## Start a private display

Run the following blocks in the same Bash session, or put the setup, test and cleanup in one Bash script. Keep the shell running while the emulator and any recorder are running. When using separate command invocations, use a persistent terminal or run the whole test as one script so the PIDs and shell variables stay available.

```bash
: >"$run/display"
Xvfb -displayfd 3 -screen 0 1920x1080x24 -nolisten tcp -noreset \
    3>"$run/display" >"$run/xvfb.log" 2>&1 &
xvfb_pid=$!
emu_pid=
audio_pid=
video_pid=
sink_module=

stop_game() {
    if [[ -n $emu_pid ]]; then
        kill -TERM "$emu_pid" 2>/dev/null || true
        wait "$emu_pid" 2>/dev/null || true
        emu_pid=
    fi
}

cleanup() {
    local pid
    for pid in "$audio_pid" "$video_pid"; do
        if [[ -n $pid ]]; then
            kill -INT "$pid" 2>/dev/null || true
            wait "$pid" 2>/dev/null || true
        fi
    done
    stop_game
    if [[ -n $sink_module ]]; then
        pactl unload-module "$sink_module" 2>/dev/null || true
    fi
    kill -TERM "$xvfb_pid" 2>/dev/null || true
    wait "$xvfb_pid" 2>/dev/null || true
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

for ((attempt = 0; attempt < 50; ++attempt)); do
    [[ -s $run/display ]] && break
    kill -0 "$xvfb_pid" 2>/dev/null || break
    sleep 0.1
done
if [[ ! -s $run/display ]]; then
    tail -n 30 "$run/xvfb.log" >&2
    exit 1
fi
export DISPLAY=":$(<"$run/display")"
xdpyinfo >/dev/null || exit 1
audio_env=()
```

`-displayfd` chooses a free display. Run every input and capture command with this `DISPLAY`. If running a command from another shell, read the saved display number and set `DISPLAY` there first. When a tool sandbox blocks local X11 sockets, run the harness in a host session that can open the private display and access Vulkan. Check `xvfb.log` before trying to send input.

### Optional audio routing

Before launching Ryujinx, create a dedicated null sink in the host's PulseAudio or PipeWire-Pulse session. The monitor captures the emulator alone and the user's desktop audio keeps its existing route.

```bash
pactl info >/dev/null || exit 1
sink="dxx_emu_$$"
sink_module=$(pactl load-module module-null-sink "sink_name=$sink" rate=48000 channels=2) || exit 1
audio_env=(SDL_AUDIO_DRIVER=pulseaudio SDL_AUDIODRIVER=pulseaudio PULSE_SINK="$sink")
```

If there is no PulseAudio server in the test session, run visual and input tests with `audio_env=(SDL_AUDIO_DRIVER=dummy)`. Use the null sink when checking sound.

## Launch the game and wait for a drawable

Define these helpers in the same shell. The input modes are `pad` for controller bindings or `usb` for USB keyboard and mouse. USB mode also assigns Player 1 a compatible controller so the game's controller check can pass. Test controller mappings in `pad` mode, where a host key follows only the controller mapping.

```bash
launch_game() {
    local game_dir=$1 input=$2 display_mode=$3 label=$4
    local -a options=(--input-id-1 0)
    [[ -z $emu_pid ]] || return 2
    case "$game_dir" in d1|d2) ;; *) return 2 ;; esac
    case "$input" in
        pad) ;;
        usb) options+=(--enable-keyboard --enable-mouse) ;;
        *) return 2 ;;
    esac
    case "$display_mode" in
        handheld) options+=(--disable-docked-mode) ;;
        docked) ;;
        *) return 2 ;;
    esac
    host_log="$run/$label.ryujinx.log"
    guest_log="$data/$game_dir/saves/gamelog.txt"
    if [[ -f $guest_log ]]; then
        mv "$guest_log" "$run/$label.previous.gamelog.txt" || return 1
    fi
    window_pattern="Ryujinx.*[Dd]${game_dir:1}[Xx]"
    env -u WAYLAND_DISPLAY SDL_VIDEODRIVER=x11 SDL_VIDEO_DRIVER=x11 \
        "${audio_env[@]}" "$ryujinx" --no-gui --root-data-dir "$profile" \
        "${options[@]}" "$sd/switch/${game_dir}x-rebirth.nro" \
        </dev/null >"$host_log" 2>&1 &
    emu_pid=$!
}

wait_for_game() {
    local attempt
    win=
    for ((attempt = 0; attempt < 180; ++attempt)); do
        kill -0 "$emu_pid" 2>/dev/null || break
        win=$(xdotool search --all --onlyvisible --pid "$emu_pid" --name "$window_pattern" |
            tail -n 1 || true)
        if [[ -n $win ]] &&
            rg -q 'Switch drawable:' "$guest_log" 2>/dev/null &&
            rg -q 'Switch controller: selected' "$guest_log"; then
            xdotool windowfocus --sync "$win"
            return
        fi
        sleep 0.5
    done
    tail -n 40 "$host_log" >&2
    return 1
}

launch_game d1 pad handheld d1-pad || exit 1
wait_for_game || exit 1
```

The window and log indicate that the game has initialized. The first capture can still be black or show an intro. Inspect the actual screenshot and wait for the intended menu or level before sending each sequence. The title screen and movie timing vary across the retail data and host GPU. If the game is waiting in controller selection, capture its window and inspect the host log before sending more keys. For a test that deliberately opens that applet, use the visible window and drawable as the initial readiness checks.

## Send input

Focus the render window with `windowfocus`. Bare Xvfb has no window manager for `windowactivate`. Use xdotool's default key target after setting focus, which sends XTEST events to the focused window. The `--window` option on xdotool's keyboard commands sends synthetic window events that SDL may discard. Typing into the emulator process's standard input has no effect on the game.

```bash
tap() {
    local key
    xdotool windowfocus --sync "$win"
    for key in "$@"; do
        xdotool keydown "$key"
        sleep 0.15
        xdotool keyup "$key"
        sleep 0.30
    done
}

hold() {
    local key=$1 duration=$2
    xdotool windowfocus --sync "$win"
    xdotool keydown "$key"
    sleep "$duration"
    xdotool keyup "$key"
}
```

Hold taps across several guest frames. On a slow system, increase the hold and release gap. Release every held key or mouse button, including when a scripted test fails. When testing two windows, assign `win` to the target before each input sequence and use `xdotool windowraise "$win"` if another window covers it.

| Ryujinx default Player 1 binding | Linux X11 key names |
| --- | --- |
| A, B, X, Y | `z`, `x`, `c`, `v` |
| Plus, Minus | `plus`, `minus` |
| D-pad | `Up`, `Down`, `Left`, `Right` |
| Left stick up, left, down, right and click | `w`, `a`, `s`, `d`, `f` |
| Right stick up, left, down, right and click | `i`, `j`, `k`, `l`, `h` |
| L, ZL, R, ZR | `e`, `q`, `u`, `o` |

In controller mode, use `tap z` to confirm and `tap x` to back out. Use `tap plus` on a focused text field to exercise the emulated system keyboard. This headless applet supplies `Ryujinx` for a text field. Try it separately on a numeric field to exercise rejection. For custom text, use USB mode and send individual keys, for example `tap n o v a Return` in the pilot name field. Clipboard paste and `xdotool type` do not exercise the guest's physical keyboard input path in the same way.

For live flight input in USB mode, send relative mouse movements over several frames. Use a press and release to test the laser. For USB shortcuts, verify the in-game result with a capture. A host emulator hotkey bound to the same function key can also fire.

```bash
xdotool windowfocus --sync "$win"
for ((step = 0; step < 12; ++step)); do
    xdotool mousemove_relative -- 12 0
    sleep 0.04
done
xdotool mousedown 1
sleep 0.25
xdotool mouseup 1

# In a level, with USB input enabled.
xdotool keydown Alt_L keydown F2
sleep 0.15
xdotool keyup F2 keyup Alt_L
```

### Touchscreen input

Without `--enable-mouse`, headless Ryujinx turns the host left mouse button into a single touch. Add `--disable-docked-mode` to match handheld play. Ryujinx learns the window size only from a resize event, so resize the window once after the game appears. Without the resize, no touch reaches the game or its coordinates are wrong.

```sh
xdotool windowsize "$win" 1290 730; sleep 0.6
xdotool windowsize "$win" 1280 720; sleep 0.6
xdotool mousemove --window "$win" 560 366 mousedown 1; sleep 0.15
xdotool mouseup 1
```

With `-debug`, `gamelog.txt` shows a menu touch as `Sending event EVENT_MOUSE_BUTTON_DOWN` with its coordinates. Two-finger input needs a console.

## Capture output and restart

Take screenshots by window ID so other desktops and windows stay out of the capture. For comparisons, keep the Xvfb size, emulator scaling and game settings the same. Record video from the same ID when timing or motion matters.

```bash
import -window "$win" "$run/d1-pad-menu.png"
xdotool getwindowgeometry "$win"
rg 'Switch drawable:|Switch controller:|Switch VR:|Switch VR calibration:' "$guest_log"

ffmpeg -nostdin -hide_banner -loglevel warning \
    -f x11grab -framerate 30 -window_id "$win" -draw_mouse 0 -i "$DISPLAY" \
    -t 8 -pix_fmt yuv420p "$run/d1-pad.mp4" >"$run/video.log" 2>&1 &
video_pid=$!
# Send the input sequence here while the video is recording.
wait "$video_pid"
video_pid=
```

Keep both the host log (`*.ryujinx.log`) and guest log (`d1/saves/gamelog.txt` or `d2/saves/gamelog.txt`). The host log covers Vulkan, guest applets, the emulated controller and startup errors. The guest log covers the game. The launch helper moves the previous guest log to the artifact directory so the readiness check only sees new entries. The window geometry describes the host window. Use `Switch drawable:` in the guest log to verify 1280×720 in handheld mode and 1920×1080 in docked mode. For save and config checks, quit via the game menu to flush pending writes, then stop the emulator with `stop_game` if it is still running.

```bash
# After quitting the game, stop the emulator before launching again.
stop_game
find "$data/d1/saves" -maxdepth 1 -type f -printf '%f %s bytes\n'
launch_game d1 pad handheld d1-pad-restart || exit 1
wait_for_game || exit 1
```

After restart, check the same pilot, load the named slot and compare the restored view with the saved one. Record the pilot, slot, exact NRO hash, input mode and display mode alongside the screenshots. When finished, exit the harness shell so the trap stops the emulator, recorders and Xvfb and unloads its audio sink. Logs, screenshots and SD data stay under `$run`.

### Capture and check audio

With the optional sink configured, wait until the game starts playing audio. Use `pactl` and `jq` to find the playback stream by the emulator PID. Ryujinx may start on the default output despite `PULSE_SINK`. Move only its stream to the test sink. If no matching stream appears, wait for playback and check the host log. Repeat the routing check after restarting the emulator. Begin capture before firing or switching tracks.

```bash
pactl --format=json list sink-inputs |
    jq -r --arg pid "$emu_pid" \
        '.[] | select(.properties["application.process.id"] == $pid) | .index' |
    while read -r stream_id; do
        pactl move-sink-input "$stream_id" "$sink"
    done
pactl list short sinks | rg -F "$sink"

ffmpeg -nostdin -hide_banner -loglevel warning -f pulse -i "$sink.monitor" \
    -t 6 -ar 48000 -ac 2 "$run/d1-music-and-effects.wav" >"$run/audio.log" 2>&1 &
audio_pid=$!
# Fire in the game while recording.
wait "$audio_pid"
audio_pid=
ffmpeg -nostdin -hide_banner -i "$run/d1-music-and-effects.wav" -af volumedetect -f null -
```

Run separate captures for built-in MIDI alone, effects alone and both together. Set both game sliders to zero for a silence baseline. Listen to the captures as well as checking peak levels. For Jukebox, stage a short known audio file or M3U playlist on the test SD card and verify the track change with both a capture and the selected path.

## Regression checks

Repeat the relevant cases with `d1` and `d2`, using separate artifact labels. Start broader changes with this checklist.

- **Startup and persistence.** Create a pilot, enter level 1, turn and fire, save a named slot, quit, restart the same NRO and load the slot. Check the cockpit view and the on-disk pilot and save.
- **Controls.** Run controller and USB cases separately. Exercise a bound button, both sticks, joystick binding clear and reset, automap open and close, and menu navigation. Verify weapon wheels on stick click and both directions of demo scrubbing with the D-pad or stick. Use separate screenshots for the neutral and selected states.
- **Menus and input.** Check the top `+` hint, entering and cancelling text, numeric input, the last save row, demo recording and playback, and Abort Game confirmation. In Descent II, test Guide-Bot goals and rename, both cockpit windows, marker creation and deletion.
- **Sound and SD browser.** Browse a directory outside `switch/dxx-rebirth-data/`, a playlist with a relative track path and a single audio file. Exercise L, R and D-pad left and right in a long listing. Confirm the `sdmc:/` path in `descent.cfg` and check audio independently of the browser. Check built-in MIDI when switching back from Jukebox.
- **Graphics and VR.** Start once in handheld and once in docked mode. Check `Switch drawable:`, HUD and menu layout. In handheld mode, test the **VR Settings** alignment, distortion and stereo depth screens, check a flight screenshot with both eye views and verify settings in the pilot's `.plx` after restart. Check normal display when VR is disabled or the run starts docked. Use [the GL probe](scripts/switch/gl-probe/README.md) to diagnose renderer startup without the game data.
- **VR head tracking.** Enable **Head tracking** and run **Calibrate gyro drift…**. The firmware-free Ryujinx profile returns libnx result `0x4b59` when the console IMU is opened. In this case expect the failure message once and the unavailable message in the calibration. In stereo flight, hold `minus`, tap `plus` and release `minus`. Check the recenter message or log and verify that the game and map menus stay closed. Test ordinary Plus and Minus separately. Restart with the same test SD card and read `vr_kit_head_tracking` in the pilot's `.plx`. A test NRO linked with synthetic console quaternions showed the reticle moving to the opposite side of the turn in both eyes, disappearing when looking back and returning to the centre after recentering. Use [a hardware check](#check-vr-head-tracking-on-switch) for the startup behaviour of the body IMU.
- **Multiplayer.** Add `--enable-internet-connection` to the Ryujinx options. Give the second game a separate profile and writable data tree, or run the desktop build with its own `D1X_REBIRTH_HOME` or `D2X_REBIRTH_HOME`. For a same-host test, use different UDP ports for host and guest and start with **Join Game Manually** at `127.0.0.1`. Set `-udp_myport`, `-udp_hostport` and `-udp_hostaddr` as needed in each game's INI or on the desktop command line. Select both players in the host lobby and confirm they reach the same level. Keep separate logs and captures of both peers. Check LAN discovery independently of manual joining.

Use the physical Switch for the real controller selection and keyboard applets, Joy-Con reconnection, accelerometer response, HD Rumble, touch behaviour and latency, live dock and undock, and Labo lens alignment and performance. An emulated check can cover the surrounding game logic and rendering.

### Check VR head tracking on Switch

Enable stereoscopic 3D and head tracking. Wait a few seconds in the menu before entering a level, then check that the view responds from the first frame. Enter a level immediately after enabling head tracking: the horizon must be level from the first frame, without shaking. Repeat with a restored save and after returning from HOME. Check yaw, pitch and roll, recenter while the Switch is tilted, and measure drift with the console still. To measure drift on the head, sit facing a fixed direction, recenter, play for five minutes, then face the same direction again and estimate how far the HUD moved; compare a run after **Calibrate gyro drift…** with one without it.

For comparison, build a version that hands the console's fused quaternion directly to the camera:

```sh
BUILD_DIR=build/switch/vr-imu-raw bash scripts/switch/build.sh CPPFLAGS=-DDXX_SWITCH_VR_IMU_RAW=1
```

This build uses the firmware quaternion without prediction, gravity or drift correction, and shows the initial tilt before the horizontal heading can be set.
