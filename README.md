# Child of Eden for PlayStation 5

A native PS5 port of *Child of Eden* (Xbox 360, 2011). The game's code is statically recompiled with
[ReXGlue](https://github.com/rexglue/rexglue-sdk) and runs as an installed title at 60 fps.

**This repository has no game code and no game data.** You need your own disc image of the game (title ID `5553084C`).
The app has nothing of the game in it either: on its first start it converts and compiles the game's code from the image
next to it, on the console, and keeps the result. That takes about seven minutes, once.

## State

It runs on a jailbroken PS5. There is no release yet.

| | |
|---|---|
| Matrix and Evolution | played to the end |
| Beauty, Passion, Journey, Hope | not tried on the console yet |
| Sound, saves, vibration | work |
| 1440p | the default, 60 fps |
| 4K | for testing, with `scale=3` in `args.txt`: 60 fps in the garden, the stages are not measured yet |
| Online leaderboards | work, on a server of your own |

## What is different from the Xbox 360 version

The stages, enemies, scoring and music are the original's. These things around them are changed:

- **No Kinect.** It plays with the controller only. The Kinect entries are gone from the main menu, the pause menu, the
  leaderboards and the button hints. Kinect staff are still named in the credits.
- **PlayStation instead of Xbox.** The button symbols, the controls page, the garden's help and the controller pictures in
  the options show a PS5 controller. Texts about Xbox LIVE, gamertags and memory units are reworded, in all six languages.
- **No tutorials in the middle of a stage.** The original stops the first stages several times to explain things. The
  tutorial in Options stays, and `tutorial=1` brings back the others.
- **An intro that can be skipped.** Cross or Options skips each warning, each logo, the story text and the opening movie.
  With `skip_intro=1` only the warnings are left.
- **Higher resolution.** It draws in 1440p in place of 720p, or in 4K for testing.
- **New leaderboards.** They run on a server of your own instead of Xbox LIVE. The friends list is left out.
- **Additions.** The port's logo plays between the two original ones, and the credits have a few lines for the port.

Your disc image is not changed. The console makes the changed menu files from it at the start.

## Settings

`userdata/args.txt` next to `eboot.bin`, one per line:

- `scale=1`, `2` or `3`: draws in 720p, 1440p (the default) or 4K
- `skip_intro=1`: leaves out the logos, the story text and the opening movie
- `tutorial=1`: brings back the tutorials in the middle of a stage
- `rumble=0` to `100`: vibration strength in percent
- `online=0`: no leaderboards, and nothing is sent
- `server=https://games.example.org/eden/api.php`: another leaderboard server than the one the app was built for
- `test_menu=1`: a menu for testing, on L1 + R1 + Options. It starts any stage or area, turns damage off, and records what
  a frame draws. It also records by itself when a single frame turns white (`flash-1.bin` and so on). Results made with its
  help are not sent to the leaderboards.

**The leaderboards send your PS5 profile name and your scores** to the server the app was built for. The name is public
there.

This repository does not name a server, so a build from it has no leaderboards until you give it yours.
[server/README.md](server/README.md) tells how to run one. Then copy `.env.example` to `.env`, fill it in, and build.
Git ignores `.env`. The address ends up in the app, where anyone who has the app can find it.

## Building

These are the steps used on Debian. They have not been tried from nothing on another computer.

You need Clang 22 with lld, CMake, Ninja and Python 3. The PS5 build also needs Clang 18 and a set up checkout of
`super-odyssey-ps5` next to this folder: its PS5 SDK, graphics driver and title tools are used from there, and LLVM 18
built by its `ps5/tools/build-llvm-ps5.sh`.

### 1. ReXGlue

```sh
git clone --recursive https://github.com/rexglue/rexglue-sdk.git
git -C rexglue-sdk checkout $(cat rexglue-commit.txt)
git -C rexglue-sdk submodule update --init --recursive
git -C rexglue-sdk apply ../patches/rexglue-ps5.patch
git -C rexglue-sdk/thirdparty/FFmpeg apply ../../../patches/ffmpeg-ps5.patch
```

The patches are for both Linux and the PS5.

### 2. The game

```sh
python3 tools/xiso.py <your image>.iso game
```

### 3. Linux

```sh
cmake -S . -B build/linux -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_CXX_COMPILER=clang++-22 -DREXSDK_DIR=$PWD/rexglue-sdk
ninja -C build/linux
build/linux/eden --title.game_root=<your image>.iso
```

This also writes the recompiled code to `generated/`. The PS5 build reads the names of functions and headers there, and
puts none of the code into the app.

### 4. PS5

[Mbed TLS](https://github.com/Mbed-TLS/mbedtls) 3.6.7 goes in `thirdparty/mbedtls-3.6.7`. Then:

```sh
ps5/configure.sh && ninja -C build/ps5-rex
ps5/build-title.sh
python3 ondevice/check-clean.py build/ps5-title/eboot.elf game
```

The last command looks for pieces of the game in the app. Alphabets, counting tables and messages of common libraries
are in both and mean nothing.

Copy `build/ps5-title/dist/PPSA58411` to a `homebrew` folder on the console, and your disc image next to its `eboot.bin`.

## What is where

- `src/eden_hooks.cpp`: skipping, tutorials, the test menu, menus without Kinect
- `src/online.cpp`, `src/https.cpp`: leaderboards
- `src/logo.cpp`: the logo between the game's own
- `ondevice/`: converts, compiles and links the game's code on the console, and makes the changed menu files
- `ps5/`: the PS5 program start, the first start's screens, and build scripts
- `server/`: the leaderboards, in PHP
- `patches/`: changes to ReXGlue and its FFmpeg
- `art/`: scripts that draw the pictures in `ps5/`
- `tools/`: scripts for looking into the disc and the program
- `tests/`: the console's first start and the changed menu files, tried on the PC, and a test of the memory shared with the GPU

## License

GPL-3.0-or-later, see [LICENSE](LICENSE). The patches change ReXGlue and FFmpeg and follow those projects' licenses.
`src/cacert.pem` is Mozilla's list of certificate authorities (MPL-2.0). The zefie picture and logo are © zefie.

This is a fan project. It is not connected with Q Entertainment, Ubisoft, Microsoft or Sony.
