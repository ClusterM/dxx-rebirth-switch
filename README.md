```
                         __________
__________/ DXX-Rebirth /
```

## -1. Nintendo Switch:

Yes, it's yet another AI-assisted port of Descent and Descent II to the Nintendo Switch (based on [DXX-Rebirth](https://github.com/dxx-rebirth/dxx-rebirth)). Unlike the others, this one comes with:

- controls that feel right, with sensible default bindings and motion controls (yes, you can bank the ship just by tilting the controller!);
- weapon wheels for both sticks;
- touchscreen support everywhere: in the menus, on the automap, and in the weapon wheels;
- HD Rumble for hits, homing locks and exploding mines;
- the Switch on-screen keyboard for text input;
- cross-platform multiplayer;
- MIDI music, the Jukebox, and CD soundtrack add-ons;
- and, because why not, stereoscopic 3D with head tracking for the Nintendo Labo VR Kit.

For installation, controls, and everything else Switch-specific, see [Documentation/switch.md](Documentation/switch.md).

### Screenshots

<img width="853" height="480" alt="image" src="https://github.com/user-attachments/assets/35fab5dd-4e60-4e0a-81a6-1c72e6620089" />

<img width="853" height="480" alt="image" src="https://github.com/user-attachments/assets/ede6b0ee-f598-402c-a31d-58fa073f6f75" />

<img width="853" height="480" alt="image" src="https://github.com/user-attachments/assets/81313f26-3a5c-45c9-bd19-a495b4adea1e" />

<img width="853" height="480" alt="image" src="https://github.com/user-attachments/assets/0b6494d7-bb5c-4f2f-89c5-3382072f93dc" />

<img width="853" height="480" alt="image" src="https://github.com/user-attachments/assets/2b075045-2bca-4634-9237-e76053b00e92" />

<img width="853" height="480" alt="image" src="https://github.com/user-attachments/assets/06bf8c5e-6a56-4391-b3d3-ee461b8a81d0" />

<img width="853" height="480" alt="image" src="https://github.com/user-attachments/assets/b5e039aa-de65-4ede-96a5-05128dd07984" />

<img width="853" height="480" alt="image" src="https://github.com/user-attachments/assets/f3d23d2f-d2b9-4d13-8b0a-22111de2f0e5" />

## 0. Introduction:

DXX-Rebirth is based on the late D1X and D2X source ports (which, in turn, were based on the original Descent source and LDescent). The Rebirth Team has spent a lot of time working to improve the source code by fixing old bugs and adding some improvements, while always staying true to our philosophy: Keep it Descent!

It is the goal of DXX-Rebirth to keep Descent 1 & 2 alive and well, updating them for modern PCs while also keeping them the same games you remember playing back in 1995!

> Now Material Defender...Prepare for Descent!

## 1. Features:

DXX-Rebirth has every little feature you may remember from the original Descent 1&2 and much more.

For example:

* Full compatibility with Descent and Descent 2, including all expansions and third-party levels.
* DXX-Rebirth runs on your favourite Operating System. We officially support Linux (and other \*NIXs), Mac OS X and Windows. The source code can also be compiled on many other systems!
* OpenGL provides fast and smooth rendering - even on low-end systems.
* Optionally you can enable several effects like Transparency, Colored Lighting, Texture Filtering, FSAA, etc.
* Thanks to SDL, a wide variety of Joysticks are supported. Also you can use more Joysticks, buttons and axes than you can ever operate in your state of evolution.
* Joystick, Keyboard and Mouse can be used simultaneously.
* The games can display all resolutions and aspects supported by your monitor, including an option for VSync.
* Besides MIDI and CD-Audio (Redbook), you can play your own custom Music from your hard drive or a separate AddOn.
* Both games can utilize special AddOn packs to replace or expand the original game content.
* Multiplayer via UDP protocol provides a fast and easy-to-use LAN and Online action. This includes reliable communication causing less glitches due to lost packets.
* The ingame Demo-recording system has been improved. Demos are less glitchy and smaller while still being backwards-compatible to earlier versions of the games.
* Higher game speed will not cause glitches such as unacceptable fast homing projectiles, incredible high damage caused by several collisions or Fusion cannon, etc.
* Player files, Savegames, Demos and Missions from DOS-Versions of the games can freely be used in DXX-Rebirth.
* Mac Command keys are now working - see F1 Help. Command-Q works much like a normal Mac program
* Even more ...


## 2. Installation:

See [INSTALL.markdown](INSTALL.markdown).


## 3. Multiplayer:

DXX-Rebirth supports Multiplayer over UDP/IP.  Using UDP/IP works over LAN and Internet. 

By default, each game communicates over UDP-Port 42424. This can be changed via the menus, command-line argument or .ini files. 

Please be aware that if you host a game and players want to join your game online via direct IP connection, your specified game port should be forwarded on your router. 

If you host your game on the Online Tracker and other players join via this method, port forwarding should not be necessary.

If you only want to join a game, or host a game on LAN (not online), port forwarding should not be necessary. If you do experience problems, please check your NAT settings and/or Firewall.


## 4. Legal stuff:

See [COPYING.txt](COPYING.txt) and [GPL-3.txt](GPL-3.txt)


## 5. Contact:

- https://github.com/dxx-rebirth/dxx-rebirth/

## 6. Issue Reporting

Use GitHub issues tab report a [new issue](https://github.com/dxx-rebirth/dxx-rebirth/issues/new), be sure to add as much detail as possible in the template provided.
