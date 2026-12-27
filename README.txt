VOLUME PLUS 1.0.0
Separate volumes for podcasts, talk shows and music in GTA VI.


INSTALL

You need GTA VI build 1.0.2.1 on a launcher such as Vodka or Tequila, and VISE
0.9.10 or later (https://github.com/letilav0/VISE/releases).

With the installer:

1. Close the game and unpack the whole zip.
2. Double-click Install.cmd. It finds VISE, copies the mod into its plugins
   folder, and asks before it switches off a mod that clashes with this one.

Windows may warn about a file from the internet. Install.cmd and
installer\install.ps1 are plain text, so you can read what they do.

By hand:

1. Close the game.
2. Find VISE's plugins folder. It's next to vise_core.dll: usually beside
   vodka.exe or tequila.exe, sometimes in the mods folder there.
3. Copy VolumePlus.asi from this zip's plugins folder in there.
4. If you have VolumeTiers.asi, remove it. Both mods use the same button.

To uninstall, start Uninstall.cmd or delete VolumePlus.asi and VolumePlus.ini.


HOW TO USE IT

Open the radio wheel and press Triangle (Y on an Xbox controller). The volume
goes up one step at a time: very low, low, medium, high, max, and back to very
low. Page Up and Page Down do the same without the wheel.

    Podcasts      Everything on the wheel's On Demand tab.
    Talk shows    WKTT Talk Radio and The Wipe.
    Music         All other stations. Each car has its own level until you
                  close the game, and headphones have one level.

The levels for podcasts, talk shows and headphones are remembered. TVs keep
their own volume.

On the On Demand tab the button only appears if the game leaves that spot free.
Page Up and Page Down always work.


SETTINGS

VolumePlus.ini appears next to VolumePlus.asi the first time the game starts. In
it you can change the levels and the two keys, or turn the messages off.


GOOD TO KNOW

The game has a single slider for the radio, podcasts and TV: Media, in its audio
settings. Volume Plus moves that slider while you listen and puts yours back when
you stop. So a TV nearby changes along with it.

On any other build of the game the mod switches itself off. If something is
wrong, look for lines with "Volume Plus" in vise.log and add them when you report
a bug.


Source code and bug reports: https://github.com/nemojinn/volume-plus
Licensed under the GNU GPL, version 3: see LICENSE.txt. Credits: credits.txt.
An unofficial fan mod, not affiliated with Rockstar Games or Take-Two.
