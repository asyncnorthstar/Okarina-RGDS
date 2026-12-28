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

A native port of *The Legend of Zelda: Ocarina of Time 3D* for the Anbernic RG DS, RG DS Plus and RG DDS.

The game code runs directly on the device. It is not an emulator. This project contains no game data.

## Status

[v0.0.6 pre-release](https://github.com/asyncnorthstar/Okarina-RGDS/releases/tag/v0.0.6) · [Download and installation guide](https://asyncnorthstar.github.io/Okarina-RGDS/)

The game runs on the RG DS, the RG DS Plus and the RG DDS with picture, sound and saves. Nobody has played it from start to end on this port yet, so some places and effects are not tested.

If the game uses a graphics effect that the port does not have yet, the port leaves that effect out and shows a short note. The game continues.

## Choose your download

Choose the operating system installed on your handheld. **The RG DS can run either version.**

| Operating system | Download | Handhelds | Default settings |
| --- | --- | --- | --- |
| [Android](#android) | [Okarina.apk](https://github.com/asyncnorthstar/Okarina-RGDS/releases/download/v0.0.6/Okarina.apk) | RG DS, RG DDS | 60 FPS, 2× on RG DS and 3× on RG DDS |
| [Linux (BananaOS)](#linux-bananaos) | [Okarina.sh](https://github.com/asyncnorthstar/Okarina-RGDS/releases/download/v0.0.6/Okarina.sh) | RG DS, RG DS Plus | 60 FPS, 2× |

**Updating from v0.0.5?** On Android, install the new APK over the existing app. On BananaOS, replace only `Okarina.sh` and confirm the update at launch. Both systems now use Vulkan at every resolution. The first launch can take several minutes while shaders compile.

## Frame rate and resolution

All three regions support interpolation. Select 30 or 60 FPS in the [in-game menu](#settings). The top screen can show an extra frame between game updates. The game still runs at its original speed. On Linux, adaptive interpolation skips extra frames to protect audio playback. For steadier pacing in demanding scenes, choose 30 FPS.

## Features

- Both screens. The bottom screen is a touch screen.
- The default view uses the full top panel. On the RG DS and the RG DS Plus the view is widened to 4:3; the RG DDS's top panel has the 3DS screen's own shape.
- Motion aiming works on Android. On Linux the RG DS uses its IIO sensors. The RG DS Plus has no gyro.
- Configurable shortcuts on L2, R2, L3 and the D-pad. The in-game menu has 99 save state slots and a separate Quick slot.
- Save states. A state loads only on the kind of device that saved it: the RG DS and the RG DDS cannot load each other's.
- On Android, saves and save states are in the `Okarina-RGDS` folder. They stay when you remove the game. On Linux, saves are in `/data/okarina`.

## What you need

- A [supported handheld and operating system](#choose-your-download).
- Your own copy of the game, decrypted, as a `.cci` or `.3ds` file (USA Rev 1, EUR or JPN). Make this file from your own game card with your own 3DS.
- On Android, allow 1.5 GB for the import. On Linux, leave 256 MiB free after copying both files for setup and initial caches.

`.cia` and `.cxi` files are not accepted. On Android, the game uses the language of your device if your version has it: English, French or Spanish in the US version; English, French, German, Italian or Spanish in the European version. If your version does not have it, the game is in English. The Japanese version is always in Japanese. Choose **Game language** in the in-game menu and restart to apply a change. On Linux, the game defaults to English for US and European copies.

## Install

Choose [Android](#android) for `Okarina.apk` or [Linux (BananaOS)](#linux-bananaos) for `Okarina.sh`. On the RG DS, follow the guide for the operating system you booted.

### Android

1. **Install the app.** Download [Okarina.apk](https://github.com/asyncnorthstar/Okarina-RGDS/releases/download/v0.0.6/Okarina.apk) on the handheld. Open it and confirm installation. If prompted, allow installation from the app that opened the APK. Open **Okarina**. If Android opens **All files access**, turn on **Allow access to manage all files** and return to Okarina. If you went back without granting access, press **A** for **Allow access** to reopen settings.
2. **Choose storage.** If a writable SD card is available, use **L/R** to choose a location and **A** to confirm. Otherwise Okarina uses internal storage automatically. Press **Y** in the launcher to review storage. It creates `Okarina-RGDS` for you.
3. **Copy your game.** Use a file manager or USB to put your decrypted `.cci` or `.3ds` directly in the folder shown on screen. After copying, leave **510 MB free internally** or **500 MB on the SD card plus 10 MB internally**. Allow extra space for saves and graphics caches.
4. **Check the storage location, region and file name.** Return to Okarina. If the file is missing, press **A** or tap **Search again**. Use **L/R** to switch games. Press **A** or tap **Install & Play**.
5. **Wait for installation to finish.** Keep the handheld on through **Checking game** and **Finishing installation**. Okarina still needs to write the files after the progress bar disappears.
6. **Keep your original and play.** If prompted, press **A** for **Keep and play**. If Okarina cannot identify the original reliably, it keeps it. The first launch can take several minutes.

Captured on an RG DS using internal storage without an SD card. Select a screen to enlarge it.

| Top screen | Bottom screen |
| --- | --- |
| ![Allow file access for your game and saves](site/images/android-access-top.png) | ![A Allow access, B Back](site/images/android-access-bottom.png) |
| ![Internal storage selected, 510 MB required, no writable SD card](site/images/android-storage-top.png) | ![A Confirm, Y Refresh, X Language, B Back](site/images/android-storage-bottom.png) |
| ![Copy the file to Okarina-RGDS in internal storage](site/images/android-copy-top.png) | ![A Search again, Y Change storage, X Language, B Back](site/images/android-copy-bottom.png) |
| ![USA game oot3d.cci selected in internal storage](site/images/android-select-top.png) | ![A Install and Play, Y Storage, X Language, B Back](site/images/android-select-bottom.png) |

| Checking the game | Finishing installation |
| --- | --- |
| ![Checking game](site/images/android-check-top.png) | ![Finishing installation](site/images/android-finish-top.png) |

| Top screen | Bottom screen |
| --- | --- |
| ![Game installed, showing the original ROM and its size](site/images/android-keep-top.png) | ![A Keep and play, X Delete ROM...](site/images/android-keep-bottom.png) |

<details>
<summary>Free space by deleting the original ROM</summary>

Keep a backup for reinstalling. **X** opens **Delete ROM...** and **Y** confirms **Delete and play**. This permanently deletes the original file. Press **X** again to go back.

| Top screen | Bottom screen |
| --- | --- |
| ![Warning that deleting the original ROM is permanent](site/images/android-confirm-top.png) | ![A Keep and play, X Back, Y Delete and play](site/images/android-confirm-bottom.png) |

</details>

On later starts, press **SELECT** within two seconds to pause automatic play. Press **X** in the launcher to change its language.

<details>
<summary>Change storage or move your saves</summary>

Press **Y** in the launcher to change storage or **Y** in the storage picker to refresh free space. Each location has its own installation, saves and save states. Switching leaves the previous installation in place. Copy the ROM into the new `Okarina-RGDS` folder and run **Install & Play** there.

To move progress, close Okarina, back up any existing saves and copy `Okarina-RGDS/saves` and `Okarina-RGDS/states` to the new volume. Uninstalling the app removes the installation but leaves these shared folders in place.

With SD storage, the large game files go into the app folder on the card. The executable, settings and graphics caches stay on the device. Keep the card inserted during installation and play. If the card is missing at startup, reinsert it and press **Y** to refresh.

</details>

Android uses Vulkan at every resolution for all three regions.

### Linux (BananaOS)

1. **Copy both files to the card.** Download [Okarina.sh](https://github.com/asyncnorthstar/Okarina-RGDS/releases/download/v0.0.6/Okarina.sh) on a computer. Put it and your decrypted `.cci` or `.3ds` together in `BANANA/roms/3ds`. Leave **256 MiB free** after copying. **Keep both files on the card** for future starts. The example uses `oot3d.cci`. You can keep your own file name.

   ```text
   BANANA/
   └── roms/
       └── 3ds/
           ├── Okarina.sh
           └── oot3d.cci
   ```

2. **Open Nintendo 3DS → Okarina** on the handheld. Wait for **1/3 Checking Okarina.sh**. Check the region and file name on the top screen. Use **L/R** if several games appear. **X** changes the launcher language.
3. **Press A for Install & Play.** The bottom screen lists the controls. Keep the handheld on through **2/3 Checking game** and **3/3 Installing**. Graphics preparation can take several minutes. The game starts automatically.

| Top screen · check your file | Bottom screen · press A |
| --- | --- |
| ![USA game and file name](site/images/linux-top.png) | ![A for Install and Play, X for language, B for back](site/images/linux-bottom.png) |

| Before selection | After pressing A | Final step |
| --- | --- | --- |
| ![Checking Okarina.sh](site/images/linux-package.png) | ![Checking game](site/images/linux-check.png) | ![Installing](site/images/linux-install.png) |

These screens were captured on an RG DS Plus running BananaOS with a US copy of the game. Your file name and region may differ.

**Next launch.** Open **Okarina** again. Your last game starts after two seconds. Press **A** to play immediately, **SELECT** to pause automatic start or **B** to return to the shelf. To quit during play, save first and hold **Home** for 1.5 seconds.

<details>
<summary>Update or uninstall on BananaOS</summary>

| Top screen · automatic start | Bottom screen · press SELECT to pause |
| --- | --- |
| ![Your last game is starting automatically](site/images/linux-again.png) | ![A Play, X Language, B Back, Y Uninstall, SELECT Options](site/images/linux-options.png) |

The published v0.0.6 launcher needs a manual update. Replace `Okarina.sh`, open **Okarina**, check the version change and press **A**.

With the online updater installed, the launcher checks GitHub during automatic start, including pre-releases. A slow connection or missing Wi-Fi does not delay play. Press **SELECT** then **START** to check manually. At the prompt, **A** installs and restarts, **B** postpones and **X** skips this version. Manual checks still show skipped versions. Keep the device on until it restarts. The previous launcher stays beside the new one as `Okarina.sh.bak`.

To uninstall, press **Y** in the launcher before automatic start and confirm with **A**. Then delete `Okarina.sh` from the card. Both operations keep your saves in `/data/okarina`.

</details>

Linux uses Vulkan at every resolution for all three regions. You can load older version 1 save states. Later starts reuse the shader cache. An effect outside the prepared set can still pause the game briefly.

## Controls

The buttons, the stick and the touch screen work as on the 3DS. The port adds these functions:

| Buttons | Function |
| --- | --- |
| L2 | Use item slot I |
| R2 | Use item slot II |
| D-pad left | Put on the Iron Boots. Press again to take them off |
| D-pad right | Put on the Hover Boots. Press again to take them off |
| D-pad up | View / Navi |
| D-pad down | Ocarina |
| L3 (press the left stick) | Quick save |
| R3 (where available) | Show or hide the frame counter |

Press the **Anbernic key** and open **Controls** to change the shortcuts. L2, R2 and L3 each offer either item slot, Ocarina, View / Navi, Quick save, Quick load, Frame counter or off. For example, set L3 to Quick save and R2 to Quick load on the Plus. D-pad up and down can use either item slot, Ocarina, View / Navi or off. The D-pad still works in the game's own menus. The boots on left and right work in the US version only, and only when Link is an adult and has the boots.

If you open the menu while touching the lower screen or holding a shortcut, the game releases that touch. Lift your finger or release the button before using it again.

### Save states

For version 2, Okarina can load the state only at the [resolution](#settings) you used to save it.

In **Save state** or **Load state**, choose **Quick** or a numbered slot from 1 to 99. Quick save and Quick load always use Quick and leave the numbered selection alone. You can also load Quick from the menu without assigning a button.

- Press left or right to step by one, or L or R to jump by ten. The top screen shows the selected state's picture and time when available.
- Press **X** or tap **all slots** to see the grid. A star means the slot has a state. Pick one with **A** or a tap to return to the list. **B** goes back without changing the selection.
- Press **A** on the row to save or load. By touch, tap the row to select it first. An empty slot saves immediately. Replacing a state or loading one asks first, including with shortcuts. **Cancel** is selected. Press right then **A** to confirm, or **B** to cancel. You can also tap the button you want.

One more request can wait during a save. You cannot save over the slot while it is being written. Quitting finishes the current write and cancels the waiting request. If a replacement was interrupted, the previous state can still be loaded.

The game checks both parts of a state before loading it. If either part is incomplete or they come from different frames, the game tells you and you can keep playing. Loading a state keeps your current in-game saves. If a file was open when you saved the state, the game can load that state only if the file still exists and is at least as large as it was then.

When you quit, the game waits up to 30 seconds for an in-game save or a save state to finish. Leave the device on until the game closes. If you see an in-game save warning, check your progress the next time you start.

The game goes on while a state is saved. Leave the device on until the bottom screen says "Saved". On Linux, this can take several seconds depending on the memory card.

## Settings

Press the **Anbernic key** during play to change controls, game language or frame rate and to save or load states.

Motion aiming is enabled by default on Android. The RG DS starts at 2× in 4:3 and the RG DDS at 3× in 5:3. **Game language** is independent of the launcher language.

| Setting | Function |
| --- | --- |
| **Frames per Second** (**Pictures a second** in v0.0.6) | Select 30 or 60 FPS for the top screen. |
| **Frame counter** | Show or hide the frame rate. |

In v0.0.6, select **Top screen size**. Press the left or right D-pad button to change the resolution.
On the RG DS with Android, you can also select 4:3 or 5:3.
Start the game again to use the new setting.

The development version keeps your saved resolution and aspect ratio.
You cannot change them in the in-game menu.

## Problems

Open an issue. Include your handheld model and operating system. Tell us where in the game the problem occurred and what you did.

## Legal

This project contains no game data and no Nintendo code. You must use a copy of the game that you own.

Not affiliated with or endorsed by Nintendo.

## For developers: build with the CLI

For Linux, follow the [BananaOS package instructions](docs/toolchain.md#linux-bananaos).

For Android, you can build the game APK on a Linux computer. Then you install it with `adb`.

### What you need

- `cmake`, `ninja`, `glslangValidator` and a C++20 compiler.
- Python 3.11 or newer, with the package `cryptography`.
- The Android SDK and NDK. See [docs/toolchain.md](docs/toolchain.md).
- `adb`, and USB debugging on the RG DS or RG DDS.
- Your game file, as given in [What you need](#what-you-need).

### Steps

1. Build the tools:

   ```bash
   cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
   cmake --build build
   ```

2. Build the template APK. The template contains no game data:

   ```bash
   sh app/build.sh --template build/template
   ```

3. Build the game APK. The builder does a check of your game file first:

   ```bash
   python3 builder/oot3d-builder build --rom game.cci --out okarina.apk
   ```

4. The CLI keeps its own signing key on your computer (by default in
   `~/.config/oot3d-builder/`). Keep it for updates. If the installed game was
   signed with another key, back up
   `Okarina-RGDS` and [uninstall the game](docs/development.md#signing-key) first.
   Leave the shared folder in place for your saves and save states.

   Install the game APK on the handheld:

   ```bash
   adb install -r okarina.apk
   ```

Vulkan builds its caches on the device. The first launch prepares shaders for the handheld’s GPU.

The options of the `build` command and the signing key: [docs/development.md](docs/development.md#build-the-game-apk-with-the-cli).

### Tests

Run the full test gate before you send a change:

```bash
sh tools/preflight.sh
```

More information: [docs/development.md](docs/development.md). How the port works, from the 3DS hardware to the renderer: [docs/architecture/](docs/architecture/README.md).

For developers porting a renderer to another device, [Vulkan on Linux and Android](docs/architecture/12-vulkan.md)
explains how the player presents both screens, prepares pipelines and measures frame pacing and audio.

## License

GPL-3.0-or-later. See [LICENSE](LICENSE).

Open Okarina.apk, the builder APK or the game template as a ZIP and look in
`assets/licenses/` for `LICENSE` and `THIRD-PARTY.txt`. On Linux both files
are in `/data/okarina/` after installation.

- [Android runtime notices](licenses/Android.txt) apply to the template, the
  builder (including its embedded template) and the Linux guest. Packaging
  copies the NDK's `sysroot/NOTICE` and LLVM `NOTICE` from
  `toolchains/llvm/prebuilt/linux-x86_64/`. Keep the build NDK available
  when packaging prebuilt programs with `tools/linux/package.sh --bin`.
- The Linux package also includes [GCC runtime notices](licenses/Linux.txt) and the
  [runtime library exception](licenses/GCC-exception.txt). BananaOS provides
  glibc, DRM and ALSA dynamically. The package includes a private Vulkan loader,
  PanVK and their notices in `vulkan/NOTICES.txt`. Android provides its
  platform APIs. Neither package ships these system libraries.

For the matching build scripts and sources, follow the source link next
to the download or check out the release tag. Only the game-free Android launcher
and Linux installer are release downloads. Keep locally generated game APKs
private.
