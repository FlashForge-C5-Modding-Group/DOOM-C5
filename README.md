# Doom for the Creator 5

Doom on the touchscreen, with sound on the buzzer. It runs as a plugin of [HappyScreen](https://opencreatorcfw.github.io/happyscreen/plugins/), also on a Raspberry Pi or a K1, or by itself on a Creator 5. It's built on [doomgeneric](https://github.com/ozkl/doomgeneric) (GPLv2) and uses the free [Freedoom](https://freedoom.github.io/) game data (BSD).

## On HappyScreen

You need HappyScreen 0.9.0 or newer. On OpenCreator:

```sh
oc-plugin install doom
```

Then turn it on under Settings, HappyPlugins, and add its tile to a home page. Elsewhere, copy the `happyscreen` folder to `plugins/doom` next to the `happyscreen` program and run `get-game.sh` in it, which downloads Freedoom (25 MB).

- **Continue** goes on where you left, with the × in the corner or Quit Game. If you die, it's the start of the level.
- **New game** asks for the difficulty and the episode.
- **Change game** is there with more than one game file. Put a `doom1.wad`, `doom2.wad` or another one next to `freedoom1.wad`. Each has its own saves and settings.
- **Sound** switches the buzzer, on a Creator 5.

It doesn't start during a print, and closes when one starts.

`happyscreen/main.lua` is the launcher, `src/doomgeneric_happy.c` the game's picture and touches, and `src/happy_list.c` finds the game files and saves. `build.sh happy mips` builds it for the Creator 5 and K1; `arm64`, `arm32` and `x64` are the others. The compilers are the musl ones from [toolchains.bootlin.com](https://toolchains.bootlin.com), in `$TOOLCHAINS`.

## By itself

Build the package with `package.sh`, copy `dist/c5doom/` to `/usr/data/doom/` on the printer, then run:

```sh
/usr/data/doom/doom.sh
```

To use another game file, put it in the same folder and run `DOOM_WAD=doom1.wad /usr/data/doom/doom.sh`.

`doom.sh` stops GrumpyScreen while the game runs and brings it back on exit. It won't start during a print, and it quits the game if a print starts. To exit, use MENU > Quit Game > YES.

## Controls

The game fills the screen, and the controls are drawn over it:

```
                                 +------+-----+-----+
       +----+                    | MENU | MAP | YES |
       | ^  |                    +------+-----+-----+
  +----+----+----+               |  OK  | WPN | USE |
  | <  |    | >  |               +------+-----+-----+
  +----+----+----+               |       FIRE       |
       | v  |                    +------------------+
       +----+
```

- **Cross:** up and down walk, left and right turn. Its corners press two directions at once, so you can slide a finger across it.
- **WPN:** picks the next weapon slot on each press.
- **Menus:** the cross moves, OK selects, and YES answers prompts.

What the touch panel sends is recorded in `/tmp/c5doom-touch.log`, up to its first 20,000 events. Set `DOOM_TOUCH_LOG` to use another path.

## Keyboard

USB keyboards work, plugged in before or during the game. The keys are classic Doom:

| Key | Action |
|---|---|
| Arrows | Walk and turn |
| Ctrl | Fire |
| Space | Use |
| Shift | Run |
| Alt + left or right | Strafe |
| `,` and `.` | Strafe left and right |
| 1 to 7 | Pick a weapon |
| Tab | Map |
| Esc | Menu |
| Enter | Select in menus |
| Y and N | Answer prompts |

## Sound

Sound is mixed in software and played through the buzzer at 16 kHz over a 64 kHz PWM carrier, the method FastDoom uses on a PC speaker. Music plays every instrument as a square wave, with noise for drums, and effects use the game file's PC speaker sounds mixed on top. A real-time thread on the second CPU core writes each sample straight to the PWM driver.

## Settings

For the version by itself, set these as environment variables before `doom.sh`:

| Variable | Default | Meaning |
|---|---|---|
| `DOOM_ROTATE` | `1` | `3` turns the picture and touch upside down |
| `DOOM_BEEP_LEVEL` | `100` | Buzzer loudness, 0 to 100 |
| `DOOM_WAD` | `freedoom1.wad` | Game file |

## Build

`package.sh` runs on Linux or WSL. It needs the `mips32el--musl--stable-2024.02-1` toolchain in `~/toolchains`, and `python3` and `curl`. It builds with `build.sh`, downloads Freedoom, and puts everything in `dist/c5doom/`. The doomgeneric source is in `third_party/`, with `i_sound.c` changed to drop SDL and turn music on.

To run on the PC with a simulated screen instead, use `build.sh host`.
