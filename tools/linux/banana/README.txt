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

When you start Okarina again, it selects Play. The last game starts
after two seconds. Press A to start immediately. Press Up or Down to pause
the countdown. To open Options from Play, press Down and then A.
In Options, press A on Language to change the launcher language.
Change the game language in the in-game menu.

To go back to the previous menu, press B or select Back and press A.
Back is the last row in Options. When you go back from Options,
automatic start stays paused. On the start screen, B or Back goes
to the shelf.

Save in the game and hold Home for 1.5 seconds to return to the menu.

All three regions and all screen sizes use Vulkan. The private driver
and its notices are in /data/okarina/vulkan. Allow several minutes for
the first start to prepare graphics from your game. Later starts reuse
the cache. A new effect can still cause a short pause.

Open the menu with the Anbernic button. On Save state or Load state,
press X to pick Quick or a slot from 1 to 99. Press A on the row.
To replace or load a state, press Right then A. B cancels.
L3 saves to Quick. Load Quick from the menu or assign Quick load to
L2, R2 or L3 in Controls. D-pad up opens View / Navi and down Ocarina.
Wait for the Saved message before turning off the device.
Keep using the game's own save function as well.

If no game appears, check the folder, file format and region. Encrypted
files, .cia and .cxi are unsupported. Leave the game file on the card.

During automatic start Okarina checks GitHub for newer Linux releases,
including pre-releases. If the check is slow or offline, play continues.
For a manual check, open Options. Select Check for updates and press A.
The manual check includes versions that you skipped.
At the prompt, select Update now, Later or Skip version. Press A to
confirm. Keep the handheld on until Okarina restarts. The previous
file stays beside the new one as Okarina.sh.bak. To restore it, replace
Okarina.sh with that backup and open Okarina again.

You can still replace Okarina.sh in roms/3ds by hand and confirm with A.
Both methods keep your saves.

To uninstall, open Options. Select Uninstall and press A.
The prompt starts on Back. Press A to cancel.
To confirm, select Uninstall again and press A.
After removal, delete Okarina.sh to remove the shelf entry.
Your saves stay in /data/okarina. Back them up before deleting that folder.
On older installations, BananaOS may still show the old shelf entries
until the next reboot.

Files in /data/okarina
  LICENSE and THIRD-PARTY.txt   license and runtime library notices
  <build>/save                  saves for each game version
  logs/install.log              installation and error messages
  logs/import-last.txt          last file check
  logs/okarina-*.log            last two game starts
