# Volume Plus

![Volume Plus](images/cover.png)

Separate volumes for podcasts, talk shows and music in GTA VI. The game has a single slider for all three.

## Features

- **Podcasts, talk shows and music** each keep their own level.
- **Five steps** on the radio wheel's Volume button: very low, low, medium, high, max.
- **Page Up and Page Down** change the volume without the wheel.
- **Each car** has its own music level until you close the game. The other levels are remembered.

## Install

You need GTA VI build 1.0.2.1 on a launcher such as Vodka or Tequila, and [VISE](https://github.com/letilav0/VISE/releases) 0.9.10 or later. Download the zip from [Releases](https://github.com/nemojinn/volume-plus/releases).

**With the installer:** close the game, unpack the whole zip and double-click `Install.cmd`. It finds VISE, copies the mod into the `plugins` folder, and asks before it switches off a mod that clashes with this one.

**By hand:**

1. Close the game.
2. Find VISE's `plugins` folder. It's next to `vise_core.dll`: usually beside `vodka.exe` or `tequila.exe`, sometimes in the `mods` folder there.
3. Copy `VolumePlus.asi` into it.
4. If you have `VolumeTiers.asi`, remove it. Both mods use the same button.

To uninstall, run `Uninstall.cmd` or delete `VolumePlus.asi` and `VolumePlus.ini`.

## How to use it

Open the radio wheel and press Triangle (Y on an Xbox controller). The volume goes up one step at a time, and from max back to very low.

On the On Demand tab the button only appears if the game leaves that spot free. Page Up and Page Down always work.

The levels and the two keys are in `VolumePlus.ini`, which appears next to `VolumePlus.asi` at the first start.

## Good to know

Volume Plus moves the game's Media slider while you listen and puts yours back when you stop, so a TV nearby changes along with it. On any other build of the game the mod switches itself off.

If something is wrong, open an issue and add the lines with "Volume Plus" from `vise.log`.

## Building

With mingw-w64 (g++ 13 or later):

```sh
sh build.sh VolumePlus.asi
sh tests/run.sh VolumePlus.asi   # needs Wine
sh package.sh VolumePlus.asi
```

## Credits and license

Made by nemo, with code and research by Claude (Anthropic). The Volume button and the idea of moving the Media slider come from [VolumeTiers](https://github.com/realdegrees/VolumeTiers) by realdegrees. See [credits.txt](credits.txt).

GNU GPL, version 3. An unofficial fan mod, not affiliated with Rockstar Games or Take-Two.
