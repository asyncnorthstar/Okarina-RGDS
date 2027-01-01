Okarina for Linux (BananaOS)
============================

Use Okarina.sh on RG DS or RG DS Plus running BananaOS.
If your RG DS runs Android, install Okarina.apk instead.

1. Download Okarina.sh. It contains no game data.
2. On a computer, copy Okarina.sh and your own decrypted game file (.cci
   or .3ds, USA / EUR / JPN) to roms/3ds on the handheld's
   card. Leave 256 MiB free after copying for setup and initial caches.
3. On the Nintendo 3DS shelf, open Okarina.
   Use Up or Down on the D-pad to select a row. The triangle
   points to the selected row. Press A to confirm.
4. If you see Game, select it and press A to see the next file.
   Make sure that the file name and region on the top screen are correct.
5. Select Install & Play and press A.
   Keep the device on while it checks your file and prepares graphics.
   The game starts automatically.

When you open Okarina again, press A on Play to start the game.
The top screen shows the free space on the card in GiB, if available.
If less than 1 GiB is available, the unit is MiB.
The start screen, Options and the in-game menu show the time and
battery level, if available. The battery level is red from 0% to 9%
and orange from 10% to 19%. At 20% or more, the battery level is light
green during charging.

If available, Continue shows the slot, date and time of the last save state.
When the triangle points to Continue, the right side of the row shows
the slot picture, if available.
Select Continue to see the confirmation screen.
To cancel before the game file and save state checks, select Back.
To load the state, select Continue again. Okarina examines the game file
and then the state before it prepares the graphics.
If the state is not compatible, Okarina can show a different slot.
Examine the slot and time before you select Continue again.

The default setting for Automatic start is Off.
If you set Automatic start to On in Options, the next start has a
two-second countdown. A thin line shows the countdown.
Press SELECT, Up or Down to pause the countdown.

These instructions use the English menu labels.
In Options, the Language row shows the selected language.
You can select English, German, French, Spanish or Italian.
The in-game menu, submenus, messages and confirmation prompts use
the same language. This does not change the game language.
Dates use YYYY-MM-DD in English, DD.MM.YYYY in German and DD/MM/YYYY
in French, Spanish and Italian. All languages use HH:MM for the time.

For Game, Language and Automatic start, press Left for the previous
value. Press Right or A for the next value.
In lists with five or more rows, hold Up or Down to move through the list.

To go back to the previous menu, press B or select Back and press A.
Back is the last row in Options. If you select a different game in
Options, go back to the start screen to select Play or Continue.
The triangle points to Options. Automatic start stays paused.
On the start screen, B or Exit goes to the shelf.

All three regions and all screen sizes use Vulkan. The private driver
and its notices are in /data/okarina/vulkan. Allow several minutes for
the first start to prepare graphics from your game. Later starts reuse
the cache. A new effect can still cause a short pause.

Open the menu with the Anbernic button. On Save state or Load state,
hold Left or Right to move through the slots. Press X to open the grid.
Hold a direction on the D-pad to move through the grid.
A short line identifies the last slot you used to save or load a state.
Okarina selects this slot when you start the game again.
If the slot is empty or unknown, the line identifies the last save state.
Select Quick or a slot from 1 to 99. Press A to go back to the row.
If the slot contains a state, examine the date and time.
Press A on the row.
To replace or load a state, press Right then A. B cancels.
Wait for the Saved message before turning off the device.
Keep using the game's own save function as well.

In the in-game menu, select Settings above Save and quit.
The options are Frames per Second, Frame counter, Game Language,
Screenshot, Controls, Info and Back. The top screen shows the menu path.
Select Screenshot to save a picture of the two screens without the menu.
If you change Game Language, start the game again.

In Controls or Settings, press B or select Back to go back.
From Controls, you go back to the Controls row in Settings.
From Settings, you go back to the Settings row in the in-game menu.
To go back to the Info row in Settings, press B or A, or tap the
Info page.

L3 and R3 (if available) show or hide the frame counter by default.
D-pad up opens View / Navi and down Ocarina.
In Controls, L2, R2, L3, R3 (if available) and all four directions on
the D-pad have the same options. You can select Off, Item slot I,
Item slot II, Ocarina, View / Navi, Quick save, Quick load or Frame
counter. In USA Rev 1, you can also select Iron Boots or Hover Boots.

To stop the game, select an option in the in-game menu.
- Save and quit writes the state to Quick. If Quick contains a state,
  the menu shows its date and time. To replace it, select Overwrite.
  The game stops only after Okarina writes the state.
- Before you select Back to launcher or Quit game, save in the game.
  For Back to launcher, select Return at the prompt. The launcher
  opens without the countdown.
  For Quit game, press Right and then A to select Quit at the prompt.
  You can also hold Home for 1.5 seconds to go back to the shelf.

If no game appears, check the folder, file format and region. Encrypted
files, .cia and .cxi are unsupported. Leave the game file on the card.

During automatic start, Okarina searches GitHub for stable releases only.
If the check is slow or offline, play continues.
In Options, select Check for updates below Check installation.
The manual check includes versions that you skipped.
At the prompt, select Update now, Later or Skip version. Press A to
confirm. Keep the handheld on until Okarina restarts. The previous
file stays beside the new one as Okarina.sh.bak. To restore it, replace
Okarina.sh with that backup and open Okarina again.

For a manual update, replace Okarina.sh in roms/3ds and confirm with A.
Both methods keep your saves.

In Options, select Uninstall above Back. Press A.
The prompt starts on Back. Press A to cancel.
To confirm, select Uninstall again and press A.
After removal, delete Okarina.sh to remove the shelf entry.
Your saves stay in /data/okarina. Back them up before deleting that folder.

Files in /data/okarina
  LICENSE and THIRD-PARTY.txt   license and runtime library notices
  <build>/save                  saves for each game version
  logs/install.log              installation and error messages
  logs/import-last.txt          last file check
  logs/okarina-*.log            last two game starts
