<p align="center">
  <img src="docs/images/logo.png" alt="Okarina RGDS" width="640">
</p>

<p align="center">
  <img src="https://img.shields.io/badge/platforms-Android%20%C2%B7%20Linux%20%28BananaOS%29-8b8ed8?style=flat-square" alt="Android and Linux (BananaOS)">
  <img src="https://img.shields.io/badge/status-pre--release-a5a7ae?style=flat-square" alt="Status: pre-release">
  <img src="https://img.shields.io/badge/frame%20rate-30%20%2F%2060%20fps-8b8ed8?style=flat-square" alt="Frame rate: 30 or 60 fps">
  <img src="https://img.shields.io/badge/game%20data-none%20included-a5a7ae?style=flat-square" alt="Game data: none included">
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-GPL--3.0--or--later-8b8ed8?style=flat-square" alt="License: GPL-3.0-or-later"></a>
</p>

Okarina RGDS is a native port of *The Legend of Zelda: Ocarina of Time 3D* for Anbernic handhelds.
**You must supply [your game file](#game-file-and-storage).** The downloads contain no game data.

## Status

[v0.0.7 pre-release](https://github.com/asyncnorthstar/Okarina-RGDS/releases/tag/v0.0.7) | [Installation guide with screenshots](https://asyncnorthstar.github.io/Okarina-RGDS/)

You can play the game with graphics, sound and in-game saves on all three models.
Tests do not include a full playthrough. Some areas and graphics effects have no test results.

The RG DS and RG DS Plus run the 32-bit game code directly.
The RG DDS uses a translator to run the code on its 64-bit processor.
The port runs without a 3DS emulator.

<a id="choose-your-download"></a>

## Select your download

**The RG DS can run Android or BananaOS.** Select the download for the operating system on your handheld.

| Operating system | Download | Handheld | Default frame rate and resolution |
| --- | --- | --- | --- |
| [Android](#android) | [Okarina.apk](https://github.com/asyncnorthstar/Okarina-RGDS/releases/download/v0.0.7/Okarina.apk) | RG DS, RG DDS | 60 FPS. RG DS at 2×, RG DDS at 3× |
| [Linux (BananaOS)](#linux-bananaos) | [Okarina.sh](https://github.com/asyncnorthstar/Okarina-RGDS/releases/download/v0.0.7/Okarina.sh) | RG DS, RG DS Plus | 60 FPS at 2× |

### Update from v0.0.6

**Before you update**, make sure that you can load your [save states](#save-states) at the selected resolution.
In v0.0.6, use **Top screen size** to change the resolution if necessary.
Start the game again after a change.
Okarina keeps your resolution and aspect ratio. You cannot change them in the v0.0.7 menu.

Download v0.0.7 for your operating system. After this update, Okarina searches GitHub for new versions during automatic start.

- On **Android**, install the new `Okarina.apk` as an update to the app.
- On **BananaOS**, [replace only `Okarina.sh`](#update-on-bananaos). Keep the game file on the card.

<a id="what-you-need"></a>

## Game file and storage

Use your Nintendo 3DS and your game card to make a decrypted `.cci` or `.3ds` file.
Okarina accepts **USA Rev 1, EUR and JPN**. You cannot use encrypted files, `.cia` files or `.cxi` files.

On Android, keep 1.5 GB available for the import. Keep more space available for saves and graphics caches.

| Installation | Space to keep available after you copy the game file |
| --- | --- |
| Android, internal storage | 510 MB in internal storage |
| Android, SD card | 500 MB on the SD card **and** 10 MB in internal storage |
| BananaOS | 256 MiB on the card after you copy the game file and `Okarina.sh` |

## Install

When you first start the game, Okarina compiles Vulkan shaders for your handheld.
This step can add minutes to the start time.
**Keep the handheld on until the game starts.**
Subsequent starts are usually faster because Okarina uses the shader cache.

The Android and BananaOS instructions show the launcher controls for **v0.0.7**.

**Development version only (after v0.0.7).**
On Android, the app icon shows a blue shield on a black background before you select a game file.
On BananaOS, Okarina makes a cover and a cartridge label from the game icon after a successful import.
If you already have a PNG or JPG cover, Okarina skips this step.
It also keeps existing PNG and JPG labels.
If the menu still shows the old picture, restart the handheld.

On Android and BananaOS, the start screen shows the handheld model, installed Okarina version and game region.
The storage location is **SD card** on BananaOS and **Internal storage** or **SD card** on Android.
If an in-game save is available, **Last save** shows the local date and time (`YYYY-MM-DD HH:MM`).
When Okarina prepares the shaders, the bottom screen shows the version and the handheld model.

At the initial start, this development version makes a new graphics cache for the RG DS with Android.

At the first start, the launcher shows five steps on BananaOS and four on Android.
Only BananaOS starts with a check of `Okarina.sh`.
Each percentage is for the task on the screen.
During installation, the dots show that Okarina continues to write files.

- In the launcher menus, use **Up** or **Down** on the D-pad to select a row.
  The triangle points to the selected row. Press **A** to confirm. On Android, you can also tap the row.
- To start the game immediately, press **A** on **Play**. A network connection is not necessary.
  To pause the two-second countdown and keep **Play** selected, press **SELECT**.
  **Up** or **Down** also pauses the countdown and changes the selection.
- To load a [save state](#save-states) from the start screen, select **Continue**.
  Okarina examines **Quick** and slots **1 to 99** to find the last compatible state.
  Make sure that the slot, date and time are correct. The top screen also shows the picture if available.
  Select **Continue** again to load the state.
  **Play** and automatic start always start the game without a state.
- Use **Down** to select **Options**, then **A**.
  To change the launcher language, press **A** on **Language** in **Options**.
- In **Options**, press **A** on **Automatic start** to change the setting.
  The initial setting is **On**. Okarina keeps your selection.
  With **Off**, the launcher opens without the countdown or the automatic update check.
  If you select **On** again, the countdown starts the next time you open Okarina.
- To go back to the previous menu, press **B** or select **Back** and press **A**.
  **Back** is the last row in **Options**. When you go back from **Options**, automatic start stays paused.
  On the start screen, **B** or **Back** closes the launcher.
- To see the next file, press **A** on **Game**.
  In the Android storage menu, press **A** on **Storage** to see the next location.
- On Android, select **Choose ROM** before the first installation or in **Options**.
  In the Android file picker, select a decrypted `.cci` or `.3ds` file from **Downloads** or an SD card.
  Make sure that **Selected ROM** shows the correct file name and region.
  **Install to** shows the storage location and the necessary space.
  Select **Install & Play**. Okarina keeps the source file.
  If Okarina cannot read the file, copy it to `Okarina-RGDS` with USB. Then select **Search again**.
- If you replace a game on Android, compare the file names and regions.
  **To install the previous version again, you must use its ROM.**
  The launcher selects **Cancel**. To go back to the previous screen, press **B**.
  To continue, select **Replace & Play** and press **A**. Okarina keeps your in-game saves and save states.
  If Android stops the app during replacement, Okarina examines the previous installation at the next start.
  The countdown does not start. If **Play** is available, select it to use the previous installation.
- On Android, you can select **Cancel** during **Checking game**.
  To start the import again, select the ROM and then **Install & Play**.

**Saves & backups (development version only)**

Okarina keeps one local backup for in-game saves and one for save states.
On Android, you can also copy files between internal storage and the SD card.
In **Storage**, select the destination first. A change of location does not move your files.

1. In **Options**, select **Saves & backups**. Make sure that the game version and storage location are correct.
2. Select **In-game saves** or **Save states**. For a new location, copy the in-game saves first.
3. Select **Back up**, **Restore** or, on Android, **Copy from** the other location.
4. Compare the source and destination dates. **Replace** removes all previous files of the selected type at the destination.
   To keep those files, select **Cancel**.
5. Select **Copy** or **Replace**. Wait for **Copy verified**. Okarina keeps the source files.

If a state is not compatible, examine the game version, display resolution and in-game saves.
If the SD card is missing, put the same card back in the handheld and try again.

### Android

#### Install the app

1. Download [Okarina.apk](https://github.com/asyncnorthstar/Okarina-RGDS/releases/download/v0.0.7/Okarina.apk) on the handheld.
2. Open `Okarina.apk`. If Android shows a prompt, give the app that opened the APK permission to install it.
3. Confirm the installation.
4. Open **Okarina**.
5. If Android opens **All files access**, enable **Allow access to manage all files**.
   Go back to Okarina. To open the settings again, press **A** for **Allow access**.

#### Import the game

If you use an SD card, keep it in the handheld during installation and play.
Without a writable SD card, Okarina selects internal storage at the initial start.

1. If Okarina shows a storage menu, select a location with **L** or **R**.
   Press **A** to confirm. Okarina makes the `Okarina-RGDS` folder.
2. Use a file manager or USB to copy your game file directly into the `Okarina-RGDS` folder that Okarina shows.
3. Go back to Okarina. If the game is missing, press **A** or tap **Search again**.
4. If the launcher shows more than one game, use **L** or **R** to select your game.
   Make sure that the storage location, region and file name are correct.
5. Press **A** or tap **Install & Play**.
6. Wait while Okarina shows **Checking game** and **Finishing installation**.
   Okarina continues to write files after the progress bar goes out of view.
7. If Okarina shows **Game installed**, press **A** for **Keep and play**.
   If Okarina cannot identify the original game file, it keeps the file.

<details>
<summary>Android screenshots on the RG DS with internal storage</summary>

| Top screen | Bottom screen |
| --- | --- |
| ![File access for the game and saves](site/images/android-access-top.png) | ![A Allow access, B Back](site/images/android-access-bottom.png) |
| ![Internal storage, 510 MB, no writable SD card](site/images/android-storage-top.png) | ![A Confirm, Y Refresh, X Language, B Back](site/images/android-storage-bottom.png) |
| ![Folder for the game file in internal storage](site/images/android-copy-top.png) | ![A Search again, Y Change storage, X Language, B Back](site/images/android-copy-bottom.png) |
| ![USA game file oot3d.cci in internal storage](site/images/android-select-top.png) | ![A Install & Play, Y Storage, X Language, B Back](site/images/android-select-bottom.png) |

| File check | Installation |
| --- | --- |
| ![Checking game](site/images/android-check-top.png) | ![Finishing installation](site/images/android-finish-top.png) |

| Top screen | Bottom screen |
| --- | --- |
| ![File name and size of the original ROM](site/images/android-keep-top.png) | ![A Keep and play, X Delete ROM...](site/images/android-keep-bottom.png) |

</details>

<details>
<summary>Optional deletion of the original ROM after installation</summary>

**Keep a backup for a new installation.** The **Delete and play** command permanently deletes the original game file.

1. On the **Game installed** screen, press **X** for **Delete ROM...**
2. Make sure that the file name is correct. To go back, press **X** again.
3. To delete the file and start the game, press **Y** for **Delete and play**.

| Top screen | Bottom screen |
| --- | --- |
| ![Permanently delete the original ROM?](site/images/android-confirm-top.png) | ![A Keep and play, X Back, Y Delete and play](site/images/android-confirm-bottom.png) |

</details>

#### Start the game again

Open **Okarina**. To pause the automatic start, press **SELECT** during the two-second countdown.
To change the launcher language, press **X** in the launcher.

<details>
<summary>Online updates on Android</summary>

In the development version, Okarina searches GitHub for stable releases only.
For a manual check, select **Check for updates** in **Options**.

In v0.0.7, the automatic check also includes pre-releases.
For a manual check, press **SELECT** and then **START**.
Press **B** for **Later** or **X** for **Skip version**.

1. To download the update, press **A** for **Update now**.
2. If Android opens **Install unknown apps**, select **Allow from this source** for Okarina.
   Go back to Okarina.
3. In Android, select **Update**.

</details>

<details>
<summary>Change storage or copy saves on Android</summary>

Each location has a different installation, in-game saves and save states.
When you change locations, Okarina keeps the files in the previous location.
If you uninstall the app, Android removes the installation. The shared folders for saves and save states stay on the device.

On an SD card, Okarina stores the large game files in the app folder.
The executable, settings and graphics caches stay in internal storage.

1. In the launcher, press **Y** to open the storage menu.
2. If the SD card is missing, put it back in the handheld.
   Press **Y** to update the list of locations and the available space.
3. Select the new location with **L** or **R**. Press **A** to confirm.
4. [Import the game](#import-the-game) in the new `Okarina-RGDS` folder.

**To copy your progress**

1. Close Okarina.
2. Make a backup of the saves and save states in the new location.
3. Copy `Okarina-RGDS/saves` and `Okarina-RGDS/states` from the previous location to the new location.

</details>

### Linux (BananaOS)

1. On a computer, download [Okarina.sh](https://github.com/asyncnorthstar/Okarina-RGDS/releases/download/v0.0.7/Okarina.sh).
2. Copy `Okarina.sh` and your game file to `BANANA/roms/3ds` on the card.
   Keep **256 MiB** available for installation and the initial caches.
   **Keep the two files on the card** for subsequent starts.
   The example uses `oot3d.cci`. You can keep your file name.

   ```text
   BANANA/
   └── roms/
       └── 3ds/
           ├── Okarina.sh
           └── oot3d.cci
   ```

3. On the handheld, open **Okarina** on the **Nintendo 3DS** shelf.
   After **1/3 Checking Okarina.sh**, the top screen shows the game file.
4. If the launcher shows more than one game, use **L** or **R** to select your game.
   Make sure that the region and file name on the top screen are correct.
5. Press **A** for **Install & Play**.
   Keep the handheld on during **2/3 Checking game** and **3/3 Installing**.
   The game starts automatically.

<details>
<summary>BananaOS screenshots on the RG DS Plus with the USA game file</summary>

| Top screen | Bottom screen |
| --- | --- |
| ![USA game file oot3d.cci](site/images/linux-top.png) | ![A Install & Play, X Language, B Back](site/images/linux-bottom.png) |

| Package check | Game file check | Installation |
| --- | --- | --- |
| ![1/3 Checking Okarina.sh](site/images/linux-package.png) | ![2/3 Checking game](site/images/linux-check.png) | ![3/3 Installing](site/images/linux-install.png) |

| Top screen | Bottom screen |
| --- | --- |
| ![Starting automatically...](site/images/linux-again.png) | ![A Play, X Language, B Back, Y Uninstall, SELECT Options](site/images/linux-options.png) |

</details>

#### Start and stop the game

Open **Okarina**. If the launcher finds the last game, it starts the game after two seconds.

| Launcher button | Function |
| --- | --- |
| **A** | Start the game without the two-second countdown. |
| **SELECT** | Pause the automatic start. |
| **X** | Change the launcher language. |
| **B** | Go back to the shelf. |

To go back to the shelf during play, save your progress first.
Then hold **Home** for **1.5 seconds**.

In the BananaOS development version, you can also hold **Home** for **1.5 seconds** to cancel shader preparation.
Wait for the shelf to appear before you switch off the handheld.
Okarina prepares the shaders again at the next start.

In the BananaOS development version, the screens show an error message if the game stops unexpectedly.
If the bottom screen offers **Quick**, press the **Anbernic key** to load it without a confirmation prompt.
To exit instead, hold **Home** for **1.5 seconds**.

#### Update on BananaOS

Manual and online updates keep your saves in `/data/okarina`.

1. Replace only `Okarina.sh` in `BANANA/roms/3ds`.
2. Open **Okarina**.
3. Make sure that **Replace version** shows the correct versions.
4. Press **A** to install the update.

<details>
<summary>Online updates on BananaOS</summary>

In the development version, Okarina searches GitHub for stable releases only.
For a manual check, select **Check for updates** in **Options**.
If Wi-Fi is slow or not available, the game does not wait for the result.

In v0.0.7, the automatic check also includes pre-releases.
To do a manual check, press **SELECT** and then **START**.
A manual check also shows versions that you skipped.

Keep the handheld on until Okarina starts again after an update.

| Button at the update prompt | Function |
| --- | --- |
| **A** | **Update now** installs the update and starts Okarina again. |
| **B** | **Later** keeps the installed version for this start. |
| **X** | **Skip version** stops automatic prompts for this version. |

The updater saves the previous launcher as `Okarina.sh.bak` in the same folder.

</details>

<details>
<summary>Uninstall Okarina on BananaOS</summary>

1. Open **Okarina**.
2. Use the controls for your version.
   - **v0.0.7** — Before the game starts, press **Y** for **Uninstall**. Press **A** to confirm or **B** to cancel.
   - **Development version** — Open **Options**. Select **Uninstall** and press **A**.
     The prompt starts on **Back**. To confirm, select **Uninstall** again and press **A**.
3. When the launcher shows **Uninstalled**, delete `Okarina.sh` from the card to remove the shelf entry.

Your saves stay in `/data/okarina`.
In the development version, the cover and cartridge label also stay on the card.
For `Okarina.sh`, the files are `media/box/Okarina.png` and `media/label/Okarina.png` in `BANANA/roms/3ds`.

</details>

<a id="features"></a>

## Controls

Use the buttons, stick and bottom touch screen as on the Nintendo 3DS.
To open the in-game menu, press the **Anbernic key**.

| Button | Default shortcut |
| --- | --- |
| **L2** | Item slot I |
| **R2** | Item slot II |
| **L3** (press the left stick) | Quick save |
| **R3** (if available) | Show or hide the frame counter |
| **D-pad up** | View / Navi |
| **D-pad down** | Ocarina |
| **D-pad left** | Iron Boots (USA Rev 1 only) |
| **D-pad right** | Hover Boots (USA Rev 1 only) |

The D-pad also operates in the game menus.
The boots shortcuts operate only when adult Link has the boots and can use them.
Press the same button again to remove the boots.

When you open the in-game menu, Okarina releases the active touch input.
Before you use the input again, lift your finger or release the shortcut button.

<details>
<summary>Change the shortcuts</summary>

In the in-game menu, select **Controls**.
On the RG DS Plus, for example, set **L3** to **Quick save** and **R2** to **Quick load**.

| Button | Available settings |
| --- | --- |
| **L2**, **R2**, **L3** | Item slot I, Item slot II, Ocarina, View / Navi, Quick save, Quick load, Frame counter, off |
| **D-pad up**, **D-pad down** | Item slot I, Item slot II, Ocarina, View / Navi, off |
| **D-pad left**, **D-pad right** (USA Rev 1) | Iron Boots, Hover Boots, off |

</details>

### Save states

A save state lets you continue from the same point in the game.
When you load a state, Okarina keeps your in-game saves.
**Quick save** and **Quick load** always use **Quick**. They do not change the numbered slot selection.

1. Press the **Anbernic key**.
2. Select **Save state** or **Load state**.
3. Select **Quick** or a slot from **1 to 99**.
   Press left or right to move one slot. Press **L** or **R** to move ten slots.
   The top screen shows the picture and time for the slot if available.
4. To save or load, press **A** or tap the label of the selected row.
   If you tap a different row, the initial tap selects it. Tap the label again to save or load.

Okarina saves to an empty slot immediately.
Before you load or overwrite a state, Okarina shows a confirmation prompt. Shortcuts use the same prompt.
**Overwrite** replaces the previous state. **Load** discards unsaved progress.
The initial selection is **Cancel**.

- To cancel, press **B**.
- To continue, press right and then **A**.
- On the touch screen, tap the applicable button.

You can continue to play while Okarina writes the state.
**Keep the handheld on until the top screen shows `Saved` and the slot name**, for example `Saved: quick`.
On BananaOS, Okarina can write to the memory card for seconds after you continue to play.

<details>
<summary>Select a slot from the grid</summary>

1. On the **Save state** or **Load state** row, press **X** or tap **all slots**.
   An asterisk identifies a slot with a save state.
2. Select a slot with the D-pad and **A**, or tap the slot.
   To go back without a change, press **B**.
3. On the selected row, press **A** to save or load.

</details>

<details>
<summary>Save state compatibility and file checks</summary>

- Load a state on the same type of handheld that you used for the save.
  Save states for the RG DS and RG DDS are not compatible.
- Android and BananaOS read version 1 of the renderer data and write version 2.
  For version 2, Okarina can load the state only at the [resolution](#frame-rate-and-resolution) you used to save it.
- If the game had a save file open when you saved the state, keep this file.
  Okarina cannot load the state if the file is missing or smaller than at the time of the save.
- If you load a state and see an erase prompt, go back to file selection.
  Select the file again before you erase it.
  In the development version, Okarina compares the save file on the handheld with the copy in the state.
  If the files are different, the previous prompt cannot erase the file on the handheld.
  Previous versions cannot load a state that contains this protection.
- A save state contains game data and graphics data. Okarina examines the two parts before a load.
  If data is missing or the parts are from different frames, Okarina shows a message.
  You can continue to play.

</details>

### Stop the game

While Okarina writes a state, one more request can wait.
You cannot overwrite the same slot during the write.
If Okarina cannot complete a replacement, you can load the previous state.

1. Save your progress in the game.
2. In the in-game menu, select **Quit game**.
3. Press **A** again to confirm.
4. **Keep the handheld on until the game closes.**

Okarina cancels the request in the queue.
It waits a maximum of 30 seconds for an in-game save or a save state in progress.
If you see an in-game save warning, examine your progress at the next start.

## Settings

Press the **Anbernic key** during play to open the in-game menu.

### Frame rate and resolution

| Setting | Function |
| --- | --- |
| **Frames per Second** | Select 30 or 60 FPS for the top screen. |
| **Frame counter** | Show or hide the frame rate. |

The game updates 30 times a second in all three regions.
At 60 FPS, interpolation can add one frame between updates on the top screen.
The game speed stays the same. On BananaOS, Okarina can skip these frames to prevent audio interruptions.
If the frame rate changes frequently in a scene, select 30 FPS for more stable frame pacing.

Android and BananaOS use Vulkan at all resolutions.
The default view fills the top screen.
The RG DS and RG DS Plus use a 4:3 view. The RG DDS uses the 5:3 aspect ratio of the Nintendo 3DS.

After an update, Okarina keeps your saved resolution and aspect ratio.
You cannot change them in the in-game menu.

**Development version only (after v0.0.7).** On Android and BananaOS, Okarina shows dialogue text at a higher resolution.
On BananaOS, Okarina also uses vector graphics for English menu labels, counters, area names and boss names in USA Rev 1.
These graphics include the minimaps and their red and yellow arrows.
Item icons, hearts and the large maps in the menu keep their 3DS graphics.

### Game language

| Game version | Available languages |
| --- | --- |
| USA Rev 1 | English, French, Spanish |
| EUR | English, French, German, Italian, Spanish |
| JPN | Japanese only |

For USA Rev 1 and EUR, Android uses the device language if it is available in the game.
If it is not available, the game uses English. On BananaOS, the default is English for these versions.

To change the game language in USA Rev 1 or EUR, use the in-game menu.

1. Select the language in **Game language**.
2. Start the game again. The launcher language does not change.

### Motion aiming

On Android, the default setting for motion aiming is **on**.
On BananaOS, the RG DS uses its IIO sensors for motion aiming.
The RG DS Plus has no gyroscope.

## Problems

| Problem | Information and instructions |
| --- | --- |
| The launcher does not show the game. | Make sure that the [file format and region](#game-file-and-storage) are correct. On [Android](#android), use **Search again**. On [BananaOS](#linux-bananaos), keep the game file in `BANANA/roms/3ds`. |
| Okarina shows `Part of the picture is missing.` | Okarina cannot draw a graphics effect. The game continues without this effect. |
| The game pauses for a short time in a new scene. | Okarina can pause to prepare a graphics effect that is not in the shader cache. |
| Okarina cannot load a save state. | Refer to [Save states](#save-states) for the device, resolution and file requirements. |

**Installation repair and graphics cache reset (development version only).**
In **Options**, select **Check installation**.
On Android, you can also do this check before installation.
The launcher selects **Cancel** at the repair prompt.
The repair keeps your ROM, in-game saves, save states and settings.

- On BananaOS, keep the ROM on the card. The game reads data directly from it.
  If the ROM is missing or damaged, copy a decrypted ROM of the same version to `BANANA/roms/3ds`.
  Use the file name on the screen. Then select **Search again**.
  If `Okarina.sh` is damaged, copy a new `Okarina.sh` to the same folder.
  To replace missing or damaged installation files, select **Repair**.
- If Android cannot find the SD card, put the same card back in the handheld.
  In **Storage**, select **Refresh**.
- If the Android app files are missing or damaged, install `Okarina.apk` as an update.
- For missing or damaged game files on Android, select **Choose ROM** to use a decrypted `.cci` or `.3ds` file.
  If the launcher finds a compatible ROM in the game folder, you can also select **Use folder ROM**.
  Make sure that the ROM has the correct region. Select **Repair** to install the game again from this ROM.
  After the repair, select **Play**.

**A graphics cache reset can add minutes to the next start.**
In **Options**, select **Reset graphics cache**. The launcher selects **Cancel**.
To remove the cache, select **Reset** on BananaOS or **Reset graphics cache** on Android.

[Open an issue on GitHub](https://github.com/asyncnorthstar/Okarina-RGDS/issues).
Include the handheld model, operating system and Okarina version.
Give the location in the game and the steps before the problem occurred.

## Legal

This project contains no game data or Nintendo code.
You must use a copy of the game that you own.
This project has no affiliation with Nintendo. Nintendo does not endorse it.

<a id="for-developers-build-with-the-cli"></a>

## For developers

| Document | Contents |
| --- | --- |
| [Porting wiki](docs/architecture/README.md) | Nintendo 3DS hardware and the port for the RG DS and RG DS Plus |
| [Experiments and test results](docs/experiments/index.md) | Test procedures, device measurements and performance comparisons |
| [Vulkan on Linux and Android](docs/architecture/12-vulkan.md) | Screen presentation, pipeline preparation and frame pacing |
| [Development](docs/development.md) | Build and test procedures |

To build the development version for either system, install Cairo, FreeType and HarfBuzz on the build computer.
For the BananaOS package, also install the Nimbus Sans font.
Refer to the [Linux package instructions](docs/toolchain.md#linux-bananaos) for the other tools and the build steps.

### Build the Android game APK with the CLI

The CLI builds `okarina.apk` with your [game file](#game-file-and-storage).
Do not distribute this APK. The release downloads contain only the Android launcher and the BananaOS installer.

<a id="what-you-need-1"></a>

Use a Linux computer with the [host and Android tools](docs/toolchain.md).

- `cmake`, `ninja`, `glslangValidator` and a C++20 compiler
- Python 3.11 or newer with `cryptography`
- A JDK, the Android SDK and the Android NDK
- `adb` and a connected RG DS or RG DDS with USB debugging enabled

<a id="steps"></a>

Run the commands from the repository root.

1. Build the host tools.

   ```bash
   cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
   cmake --build build
   ```

2. Build the template APK. The template contains no game data.

   ```bash
   sh app/build.sh --template build/template
   ```

3. Replace `game.cci` with the path to your game file.
   In the development version, the CLI makes a temporary copy of your game file.
   Make sure that the temporary directory has sufficient disk space for this copy.
   The CLI validates the file before it builds the APK.

   ```bash
   python3 builder/oot3d-builder build --rom game.cci --out okarina.apk
   ```

   The default location for the signing key is `~/.config/oot3d-builder/`.
   Keep the key for updates.

4. If the installed `dev.okarina.game` APK has a different signing key, do these two steps.
   1. Make a backup of `Okarina-RGDS`.
   2. [Uninstall the game APK](docs/development.md#signing-key). Keep the shared folder for your saves and save states.
5. Install the game APK on the handheld.

   ```bash
   adb install -r okarina.apk
   ```

At the initial start, Vulkan prepares shaders for the GPU on the handheld.
For `build` options and signing keys, refer to the [CLI instructions](docs/development.md#build-the-game-apk-with-the-cli).

### Tests

Before you send a change, run the full test suite.

```bash
sh tools/preflight.sh
```

## License

Okarina RGDS uses the [GPL-3.0-or-later license](LICENSE).
For the source code and build scripts, use the source link for the download or check out the release tag.

| Package | Location of `LICENSE` and `THIRD-PARTY.txt` |
| --- | --- |
| `Okarina.apk`, builder APK or template APK | Open the APK as a ZIP archive. The files are in `assets/licenses/`. |
| BananaOS | `/data/okarina/` after installation |

The [Android runtime notices](licenses/Android.txt) are for the template, the builder with its embedded template and the Linux guest.
The packaging script copies `sysroot/NOTICE` and the LLVM `NOTICE` from `toolchains/llvm/prebuilt/linux-x86_64/`.
For `tools/linux/package.sh --bin`, keep the build NDK available.

The Linux package includes the [GCC runtime notices](licenses/Linux.txt) and the [runtime library exception](licenses/GCC-exception.txt).
It also contains a private Vulkan loader, PanVK and their notices in `vulkan/NOTICES.txt`.
BananaOS supplies glibc, DRM and ALSA at runtime. Android supplies the platform APIs.
The packages do not contain these system libraries.
