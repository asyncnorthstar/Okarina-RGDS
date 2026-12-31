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

[v0.0.7 pre-release](https://github.com/asyncnorthstar/Okarina-RGDS/releases/tag/v0.0.7) | [Installation guide with screenshots](https://asyncnorthstar.github.io/Okarina-RGDS/#install)

You can play the game with graphics, sound and in-game saves on all three models.
Tests do not include a full playthrough. Some areas and graphics effects have no test results.

The RG DS and RG DS Plus run the 32-bit game code directly.
The RG DDS uses a translator to run the code on its 64-bit processor.
The port runs without a 3DS emulator.

<a id="choose-your-download"></a>

## Select your download

For these downloads, use the [v0.0.7 installation guide](https://github.com/asyncnorthstar/Okarina-RGDS/blob/v0.0.7/README.md#install).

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
- On **BananaOS**, [replace only `Okarina.sh`](https://github.com/asyncnorthstar/Okarina-RGDS/blob/v0.0.7/README.md#update-on-bananaos). Keep the game file on the card.

<a id="what-you-need"></a>

## Game file and storage

Use your Nintendo 3DS and your game card to make a decrypted `.cci` or `.3ds` file.
You can use **USA Rev 1, EUR and JPN**. You cannot use encrypted files, `.cia` files or `.cxi` files.

On Android, keep 1.5 GB available for the import. Keep more space available for saves and graphics caches.

| Installation | Space to keep available after you copy the game file |
| --- | --- |
| Android, internal storage | 510 MB in internal storage |
| Android, SD card | 500 MB on the SD card **and** 10 MB in internal storage |
| BananaOS | 256 MiB on the card after you copy the game file and `Okarina.sh` |

## Install

These instructions are for the **development version after v0.0.7**.
For the controls in v0.0.7, refer to the [installation guide](https://github.com/asyncnorthstar/Okarina-RGDS/blob/v0.0.7/README.md#install).
The screenshots show the English launcher with example data.

### Launcher controls

The menu labels in these instructions are in English.
The screenshots can show a previous version of the menu.
The in-game menu, submenus, messages and confirmation prompts use the launcher language.

Use **Up** or **Down** on the D-pad to move the triangle to a row.
In lists with five or more rows, hold **Up** or **Down** to move through the rows.
Press **A** to select the row. On Android, you can also tap the row.
Press **B** or select **Back** to go back.
On the start screen, **B** or **Exit** closes the launcher.

In **Options**, arrows identify the settings you can change with the D-pad.
For **Game**, **Language** and **Automatic start**, press **Left** for the previous value.
Press **Right** or **A** for the next value.
On Android, tap the left arrow for the previous value.
The **Language** row shows the name of the selected language.
When you go back, the triangle points to the row you selected.

The default setting for **Automatic start** is **Off**.
The screenshots show the **On** setting.
A thin line shows the countdown.

| Task | Instructions |
| --- | --- |
| Start immediately | Select **Play**. A network connection is not necessary. |
| Automatic start and update checks | In **Options**, set **Automatic start** to **On**. |
| Pause the two-second countdown | Press **SELECT** to keep **Play** selected. To pause the countdown and change the selection, press **Up** or **Down**. |
| Load a [save state](#save-states) | If **Continue** is available, select it. Make sure that the slot, date and time are correct. Examine the picture if available. Select **Continue** again to load the state. |
| Change the launcher and menu language | In **Options**, select **Language**. You can select English, German, French, Spanish or Italian. This does not change the [game language](#game-language). |
| Select a game file | If the launcher shows more than one file, use **Game** in **Options**. |
| Check for updates | In **Options**, select **Check for updates** below **Check installation**. |

The start screen shows the slot, date and time of the last save state below **Continue**, if available.
When you select **Continue**, Okarina examines **Quick** and slots **1 to 99** for the last compatible state.
This state can be in a different slot.
**Play** and automatic start always start the game without a state.
When you go back from **Options**, the countdown stays paused.
If you set **Automatic start** to **On**, the countdown starts the next time you open Okarina.

### First start

**Keep the handheld on until the game starts.**
At the first start, Okarina compiles Vulkan shaders. This can add minutes to the start time.
On the RG DS with Android, this version also makes a new graphics cache.
With the shader cache, the game usually starts more quickly.

| Task | Android | BananaOS |
| --- | --- | --- |
| Package check | — | **1/5 Checking Okarina.sh** |
| Game file check | **1/4 Checking game** | **2/5 Checking game** |
| Install | **2/4 Installing game** | **3/5 Installing Okarina** |
| Prepare Vulkan shaders | **3/4 Preparing graphics** | **4/5 Preparing graphics** |
| Start the game | **4/4 Starting game** | **5/5 Starting game** |

At each step, the top screen shows the animated Okarina logo, the version and the handheld model.
The step number and name are below the logo.
The task and the progress bar stay on the bottom screen.
The percentage is for this task only. If the total is unknown, part of the bar moves.

On Android, the app icon shows a blue shield on a black background before you select a game file.
After Okarina imports the game on BananaOS, it uses the game icon to make a cover and a cartridge label.
Okarina does not replace PNG or JPG covers or labels.
If the menu shows the previous picture, restart the handheld.

On Android and BananaOS, the start screen shows the handheld model, installed Okarina version and game region.
The storage location is **SD card** on BananaOS and **Internal storage** or **SD card** on Android.
The top screen shows the free space in GiB, if available.
If less than 1 GiB is available, the unit is MiB.
If an in-game save is available, **Last save** shows the local date and time.
The date format is `YYYY-MM-DD` in English, `DD.MM.YYYY` in German and `DD/MM/YYYY` in French, Spanish and Italian.
All languages use `HH:MM` for the time.

The start screen, **Options** and the in-game menu show the time and battery level, if available.
The battery level is red from 0% to 9% and orange from 10% to 19%.
At 20% or more, the battery level is light green during charging.

### Saves and backups

Okarina keeps one local backup for in-game saves and one for save states.
On Android, you can also copy files between internal storage and the SD card.
First, select the destination in **Storage**. A change of location does not move your files.

1. In **Options**, select **Saves & backups**. Make sure that the game version and storage location are correct.
2. Select **In-game saves** or **Save states**. For a new location, copy the in-game saves first.
3. Select **Back up**, **Restore** or, on Android, **Copy from** the other location.
4. Compare the source and destination dates. **Replace** removes all files of the selected type at the destination.
   To keep the files at the destination, select **Cancel**.
5. Select **Copy** or **Replace**. Wait for **Copy verified**. Okarina keeps the source files.

If a state is not compatible, examine the game version, display resolution and in-game saves.
If the SD card is missing, put the same card back in the handheld. Then try again.

### Android

#### Install the app

1. Copy the [development version of `Okarina.apk`](docs/toolchain.md#standalone-android-launcher) to the handheld.
2. Open `Okarina.apk`. If Android shows a prompt, give the app that opened the APK permission to install it.
3. Confirm the installation.
4. Open **Okarina**.
5. If Android opens **All files access**, enable **Allow access to manage all files**.
   Go back to Okarina. To open the settings again, press **A** for **Allow access**.

#### Import the game

If you use an SD card, keep it in the handheld during installation and while you play.
Without a writable SD card, Okarina selects internal storage at the initial start.

1. If the menu shows two locations, select **Storage** to change the selection. Select **Confirm**.
2. Select **Choose ROM**. In the Android file picker, select your decrypted `.cci` or `.3ds` file.
   **Selected ROM** shows the file name and region. **Install to** shows the destination and necessary space.
   Okarina keeps the source file.
3. If Android cannot open the file, use USB to copy it to the `Okarina-RGDS` folder that the launcher shows.
   Go back to Okarina. If the file is missing, select **Search again**.
   If the launcher shows more than one file, select **Game** to see the next file.
4. Make sure that the storage location, region and file name are correct. Select **Install & Play**.
5. Wait for the [game check and installation](#first-start). During **Checking game**, you can select **Cancel**.
   To start again, select the ROM and then **Install & Play**.
6. After an import from `Okarina-RGDS`, Okarina can show **Game installed**.
   If you see this prompt, select **Keep and play**.
   If Okarina cannot identify the source file, it keeps the file.

<details>
<summary>Android screenshots on the RG DS</summary>

| Top screen | Bottom screen |
| --- | --- |
| ![File access for the game and saves](site/images/android-access-top.png) | ![Allow access and Back](site/images/android-access-bottom.png) |
| ![Internal storage selected, SD card available](site/images/android-storage-top.png) | ![Storage changes the selection. Confirm saves it.](site/images/android-storage-bottom.png) |
| ![Choose ROM or copy the file to Okarina-RGDS](site/images/android-copy-top.png) | ![Choose ROM below Search again](site/images/android-copy-bottom.png) |
| ![Selected ROM and installation in internal storage](site/images/android-select-top.png) | ![Install & Play and Back](site/images/android-select-bottom.png) |
| ![1/4 Checking game](site/images/android-check-top.png) | ![Checking game file, 40%, Cancel](site/images/android-check-bottom.png) |
| ![2/4 Installing game](site/images/android-finish-top.png) | ![Installing game files, Internal storage](site/images/android-finish-bottom.png) |
| ![3/4 Preparing graphics](site/images/android-graphics-top.png) | ![Compiling shaders, 39%](site/images/android-graphics-bottom.png) |
| ![Game region, storage location and last in-game save](site/images/android-home-top.png) | ![Play, Continue, Options and Back. SELECT pauses the countdown.](site/images/android-home-bottom.png) |

</details>

<details>
<summary>Delete the source ROM after a folder import</summary>

**Keep a backup for a new installation.** The **Delete and play** command permanently deletes the source game file.
This option is available only after an import from `Okarina-RGDS`.

1. On the **Game installed** screen, select **Delete ROM...**
2. Make sure that the file name is correct. The launcher selects **Back**.
3. To delete the file and start the game, select **Delete and play**.

| Top screen | Bottom screen |
| --- | --- |
| ![Game installed, name and size of the source file](site/images/android-keep-top.png) | ![Keep and play or Delete ROM...](site/images/android-keep-bottom.png) |
| ![Permanently delete the original ROM?](site/images/android-confirm-top.png) | ![Back selected above Delete and play](site/images/android-confirm-bottom.png) |

</details>

<details>
<summary>Replace an installed game on Android</summary>

**To install the previous version again, you must use its ROM.**

1. In **Options**, select **Choose ROM**. Select the new file.
2. Select **Install & Play**. Compare the file names and regions.
   The launcher selects **Cancel**. To go back, press **B**.
3. To continue, select **Replace & Play**. Okarina keeps your in-game saves and save states.

If Android stops the app during a game replacement, Okarina examines the previous installation at the next start.
The countdown does not start. If **Play** is available, select it to use the previous installation.

</details>

<details>
<summary>Change storage or copy saves on Android</summary>

Each location has a different installation, in-game saves and save states.
On an SD card, Okarina stores the large game files in the app folder.
The executable, settings and graphics caches stay in internal storage.
If you uninstall the app, Android removes the installation. The shared folders for saves and save states stay on the device.

1. In **Options**, select **Storage**.
2. If the SD card is missing, put it back in the handheld. Then select **Refresh**.
3. Select **Storage** to change the destination. Select **Confirm**.
4. If necessary, [import the game](#import-the-game) at the new location.
5. To copy your progress, use [Saves & backups](#saves-and-backups). Copy in-game saves before save states.

![Saves & backups in Options](site/images/android-options.png)

</details>

<details>
<summary>Online updates on Android</summary>

During automatic start, Okarina searches GitHub for stable releases only.
For a manual check, select **Check for updates** in **Options**.

Select **Later** to keep the installed version for this start.
Select **Skip version** to stop automatic prompts for this version.

1. To install the update, select **Update now**.
2. If Android opens **Install unknown apps**, select **Allow from this source** for Okarina.
   Go back to Okarina.
3. In Android, select **Update** to install the new version.

</details>

### Linux (BananaOS)

1. On a computer, [build the development version of `Okarina.sh`](docs/toolchain.md#linux-bananaos).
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
   After **1/5 Checking Okarina.sh**, the top screen shows the game file.
4. If the launcher shows more than one file, select **Game** to see the next file.
   Make sure that the region and file name on the top screen are correct.
5. Select **Install & Play**. Wait for Okarina to [complete the installation and prepare the graphics](#first-start).
   The game starts automatically.

<details>
<summary>BananaOS screenshots on the RG DS Plus</summary>

| Top screen | Bottom screen |
| --- | --- |
| ![1/5 Checking Okarina.sh](site/images/linux-package.png) | ![Checking package files](site/images/linux-package-bottom.png) |
| ![Ocarina of Time 3D, USA, oot3d.cci](site/images/linux-top.png) | ![Install & Play, Language and Back](site/images/linux-bottom.png) |
| ![2/5 Checking game](site/images/linux-check.png) | ![Checking game file, 40%](site/images/linux-check-bottom.png) |
| ![3/5 Installing Okarina](site/images/linux-install.png) | ![Installing program files](site/images/linux-install-bottom.png) |
| ![4/5 Preparing graphics](site/images/linux-graphics-top.png) | ![Compiling shaders, 39%](site/images/linux-graphics-bottom.png) |
| ![Game region, storage location and last in-game save](site/images/linux-again.png) | ![Play, Continue, Options and Back. SELECT pauses the countdown.](site/images/linux-menu.png) |

![Automatic start is on](site/images/linux-options.png)

</details>

#### Start and stop the game

Open **Okarina** and select **Play**. Refer to [Launcher controls](#launcher-controls).

Before you go back to the shelf, save your progress.
Then hold **Home** for **1.5 seconds**.

In the BananaOS development version, you can cancel the step that prepares the shaders.
Hold **Home** for **1.5 seconds**. Keep the handheld on until you see the shelf.
Okarina prepares the shaders again at the next start.

If an error stops the game, the BananaOS development version shows a message on the two screens.
If the bottom screen shows **Quick**, press the **Anbernic key** to load it without a confirmation prompt.
To go back to the shelf without a save state, hold **Home** for **1.5 seconds**.

#### Update on BananaOS

Manual and online updates keep your saves in `/data/okarina`.

1. Replace only `Okarina.sh` in `BANANA/roms/3ds`.
2. Open **Okarina**.
3. Make sure that **Replace version** shows the correct versions.
4. Select **Install & Play** to install the update.

<details>
<summary>Online updates on BananaOS</summary>

During automatic start, Okarina searches GitHub for stable releases only.
If Wi-Fi is slow or not available, the game does not wait for the result.
For a manual check, select **Check for updates** in **Options**.
A manual check also shows versions for which you selected **Skip version**.

**Keep the handheld on until Okarina starts again after an update.**

| Selection | Function |
| --- | --- |
| **Update now** | Install the update and start Okarina again. |
| **Later** | Keep the installed version for this start. |
| **Skip version** | Stop automatic prompts for this version. |

The updater saves the previous launcher as `Okarina.sh.bak` in the same folder.

</details>

<details>
<summary>Uninstall Okarina on BananaOS</summary>

1. Open **Okarina**.
2. In **Options**, select **Uninstall** above **Back**. The prompt opens with **Back** selected.
   To confirm, select **Uninstall** again.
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
| **L3** (press the left stick) | Show or hide the frame counter |
| **R3** (if available) | Show or hide the frame counter |
| **D-pad up** | View / Navi |
| **D-pad down** | Ocarina |
| **D-pad left** | Iron Boots (USA Rev 1 only) |
| **D-pad right** | Hover Boots (USA Rev 1 only) |

The D-pad also operates in the game menus.
The shortcuts for the boots operate only if adult Link has the boots and can use them.
Press the same button again to remove the boots.

When you open the in-game menu, Okarina releases the active touch input.
Before you use the input again, lift your finger or release the shortcut button.

<details>
<summary>Change the shortcuts</summary>

In the in-game menu, select [**Settings**](#settings). Then select **Controls**.
**L2**, **R2**, **L3**, **R3** (if available) and all four directions on the **D-pad** have the same options.
The rows have the same sequence as the buttons in the table. The last two rows are **Stick dead zone** and **Back**.
Use **Left** or **Right** to change a shortcut. Okarina keeps your shortcuts after an update.

| Game version | Shortcut options |
| --- | --- |
| All versions | Off, Item slot I, Item slot II, Ocarina, View / Navi, Quick save, Quick load, Frame counter |
| USA Rev 1 only | Iron Boots, Hover Boots |

For example, set **D-pad up** to **Quick save**.

</details>

### Save states

A save state lets you continue from the same point in the game.
When you load a state, Okarina keeps your in-game saves.
**Quick save** and **Quick load** always use **Quick**.
These shortcuts do not change the numbered slot selection while you play.
When you start the game again, Okarina selects the last slot you used to save or load a state.
If this slot is empty, the selection starts at **Slot 1**.

1. Press the **Anbernic key**.
2. Select **Save state** or **Load state**.
3. Select **Quick** or a slot from **1 to 99**.
   On the D-pad, press **Left** or **Right** to move one slot. Press **L** or **R** to move ten slots.
   Hold **Left** or **Right** to move through the slots.
   The top screen shows the slot preview and local date and time, if available.
4. To save or load, press **A** or tap the label of the selected row.
   If you tap a different row, the initial tap selects it. Tap the label again to save or load.

Okarina saves to an empty slot immediately.
Before you load or overwrite a state, Okarina shows a confirmation prompt. Shortcuts use the same prompt.
**Overwrite** replaces the state in the selected slot. **Load** discards unsaved progress.
The initial selection is **Cancel**.

- To cancel, press **B**.
- To continue, press **Right** on the D-pad and then **A**.
- On the touch screen, tap the applicable button.

You can continue to play while Okarina writes the state.
**Keep the handheld on until the top screen shows `Saved` and the slot name**, for example `Saved: quick`.
On BananaOS, Okarina can write to the memory card for seconds after you continue to play.

<details>
<summary>Select a slot from the grid</summary>

1. On the **Save state** or **Load state** row, press **X** or tap **All slots**.
   A green dot identifies each slot with a save state.
   A short line identifies the last slot you used to save or load a state.
   If this slot is empty or unknown, the line identifies the last save state.
2. Select a slot with the D-pad and **A**, or tap the slot.
   Hold a direction on the D-pad to move through the grid.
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
  Okarina cannot load the state if the file is missing or smaller than when you saved the state.
- If you load a state and see an erase prompt, go back to file selection.
  Select the file again before you erase it.
  In the development version, Okarina compares the save file on the handheld with the copy in the state.
  If the files are different, the prompt from the state cannot erase the file on the handheld.
  Previous versions cannot load a state that contains this protection.
- A save state contains game data and graphics data. Okarina examines the two parts before a load.
  If data is missing or the parts are from different frames, Okarina shows a message.
  You can continue to play.

</details>

### Stop the game

While Okarina writes a state, one more request can wait.
You cannot overwrite the same slot during the write.
If Okarina cannot replace a state, you can load the state in the slot.

**Keep the handheld on until the game closes.**

| In-game menu | Instructions |
| --- | --- |
| **Save and quit** | Okarina always saves to **Quick**. If **Quick** contains a state, the menu shows its date and time. To replace it, select **Overwrite** at the prompt. The game closes only after Okarina saves the state. |
| **Back to launcher** | This option is available only if you started the game from the Okarina launcher. Save in the game first. At the prompt, select **Return**. The launcher opens without the countdown. |
| **Quit game** | Save in the game first. At the prompt, press **Right** and then **A**, or tap **Quit**. |

Okarina cancels the request in the queue.
It waits a maximum of 30 seconds for an in-game save or a save state in progress.
If you see an in-game save warning, examine your progress at the next start.

## Settings

While you play, press the **Anbernic key** to open the in-game menu.
Select **Settings** between **Load state** and **Save and quit**.
The top screen shows the menu path.
To save a picture of the two screens without the menu, select **Screenshot** below **Game Language**.
To change the [shortcuts](#controls), select **Controls** below **Screenshot**.
**Info** is between **Controls** and **Back**.

| Page | To go back | Selected row |
| --- | --- | --- |
| **Controls** | Press **B** or select **Back**. | **Controls** in **Settings** |
| **Info** | Press **B** or **A**, or tap the page. | **Info** in **Settings** |
| **Settings** | Press **B** or select **Back**. | **Settings** in the in-game menu |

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
The default view uses the full top screen.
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

For USA Rev 1 and EUR, you can change the game language in [**Settings**](#settings).

1. On the **Game Language** row, select the language.
2. Start the game again. The launcher and the in-game menu keep their language.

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

To build the Android or BananaOS development version, install Cairo, FreeType and HarfBuzz on the build computer.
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
