# Open points

Earlier point numbers in code and docs
refer to the [measurement history](open-points-history.md).

## Linux (BananaOS)

Unless stated otherwise, measurements in this section are from RG DS Plus.

- **Check the Plus data card before more writes.** The [storage check after the replays](experiments/09-performance.md#storage-check-after-the-replays)
  found directory entries in one 512-byte block of a previously intact
  Kokiri test log. The kernel reported an unclean exFAT unmount at boot.
  On 2026-12-31, before the Nachtlicht installation, `fsck.exfat -n` found
  no errors in an offline copy of the metadata from `exfat2img`. The card
  stayed mounted. Its partition write counter did not change during the copy.
  The main save matched both backups before and after the installation.
  Check the unmounted volume. The cause and extent of the discrepancy
  are still unknown.
- **Check the [HUD lettering](experiments/12-vulkan.md#text-only-hud)
  and [vector minimaps](experiments/12-vulkan.md#vector-minimaps) on the Plus.**
  Check the alignment of the red and yellow arrows both separately and
  when they overlap. Check the translucent frame and first use on entry
  into a dungeon. Measure audio and cache use across consecutive rooms.
  Earlier runs used different art for buttons, maps
  and status icons. Compare the original backgrounds with the new
  lettering on both screens. The [Items replay](experiments/12-vulkan.md#button-transparency-with-vector-lettering)
  confirmed transparent button edges at frame 2860. Check the other
  tabs, VIEW and the ocarina buttons on the Plus. Check the timestamps and all
  four keyboards in name entry. Measure first use, memory and audio
  when opening name entry, the ocarina and the dungeon map. Check
  [serif area and boss titles](experiments/12-vulkan.md#serif-lettering)
  during fades. Trigger Jump and Drop in play.
  The [Items replay from 2801](experiments/09-performance.md#inventory-audio-on-the-plus)
  with the original icons had no silence in three warm runs. With empty
  caches it logged 907 ms of silence, 10.44 ms of it in the windows
  starting at 2802. Check the first opening from normal play and measure
  uploads and pipeline creation when changing equipment. Check other maps, languages
  and cache use across area transitions. Compare
  long rides and cold starts without capture. Investigate the intermittent
  audio gaps in the separate screenshot runs.
- **Check other resolutions on the Plus.** The [nine full routes](experiments/09-performance.md#full-plus-replays-on-2026-12-31)
  used 2×. On 2026-12-28 the
  [warm Kokiri comparison](../tools/linux/vulkan/README.md#vulkan-only-presentation-on-the-plus)
  covered the first 6,000 frames at 2×. The Vulkan-only `Okarina.sh` matched
  the control at 59.047 upper and 29.829 lower FPS without logged audio loss
  or timeouts. The longest upper gap grew from 116.673 to 133.345 ms at startup.
  The package also loaded a diagnostic state at frame 3,250 and reached 3,700.
- **Reproduce the file selection stalls on the Plus.** In a separate 700-frame
  run with `--shot 500` after the save and restore tests, long waits occurred
  before and after capture. The log showed 4.33 s of inserted silence and
  13 pipeline calls. The longest GPU fence wait was 131 ms. A repeat with
  the same options produced identical images, no pipeline calls and all
  2,383 audio blocks without underruns, inserted silence or timeouts.
  Compare runs with and without capture after the same sequence of starts.

- **Check the release on RG DS.** Install the same `Okarina.sh` used on RG DS Plus.
  Verify both 640×480 panels, touch, buttons, sound and save loading.
  The maintainer confirmed bow aiming on the RG DS with BananaOS on 2026-12-28
  after applying the [same rotation to both sensors](architecture/08-boundary-and-app.md#aiming-by-motion).
- **Check the update dialog on both panels.** In the [update test on 2026-12-28](experiments/03-rg-ds.md#bananaos-launcher-updates),
  the Plus downloaded and started an internal build from GitHub. Scripted controls covered
  automatic detection, skip, manual retry, offline start and an interrupted
  download. The test used a simulated game launch. With the next stable release,
  do a check of the physical buttons and text layout. Make sure that play
  continues after the update.
- **Check the physical SELECT key.** The [launcher tests on 2026-12-30](experiments/03-rg-ds.md#launcher-controls-and-warm-starts)
  covered simulated input, the save time and the automatic start setting.
  Repeat on the RG DS with BananaOS. Make sure that the launcher waits for input by default.
  Set **Automatic start** to **On**. Check that **Play** stays selected
  when you press **SELECT** during the countdown.
- **Check the physical launcher buttons and the smaller panels.** On the
  Plus the countdown took 2.01 s with the input device open and 2.11 s
  including display setup. On 2026-12-29 simulated gamepad input through
  evdev moved the selection with Up and Down, including across both ends
  of the list. Down paused automatic start. SELECT had no effect.
  With the revised controls, B returned from Options with Play or
  Uninstall selected. A on Back, now the last row, did the same.
  The start screen stayed paused. B cancelled a simulated uninstall
  prompt and returned to Options. B on the start screen returned to
  the BananaOS shelf.
  The [launcher animation](experiments/03-rg-ds.md#launcher-animation)
  test on the Plus gave 30 FPS.
  A recording showed the arrow moving 16 pixels horizontally on each
  row. The preview did not start a game. Repeat on the RG DS
  at 640×480 and check the wordmark and lights. Check language selection
  and the uninstall prompt in Options. The maintainer tested the
  clean Install & Play flow on the Plus on 2026-12-25. On 2026-12-27 an
  isolated US installation on the Plus reached the first frame both after
  Install & Play and on automatic restart. SELECT paused automatic start,
  X switched to German and B returned to the shelf. Vulkan preparation
  took 120.38 s cold and 2.11 s warm. The [2026-12-30 launcher tests](experiments/03-rg-ds.md#first-start-and-restart)
  covered both screens in English and German on the Plus and Android
  RG DS, including cancellation and restart on the Plus. Repeat with
  the physical **Home** key on BananaOS. Make sure that the progress bar
  stays on the bottom screen at each step. Check uninstall separately and
  confirm the storage reserve after a cold start with empty Vulkan caches.
- **Play through the game.** No one has played from start to finish on the port.
  Check first visits, boss fights, inventory and song effects. Keep the recording
  and logs for any missing draw, pause or audio gap. The [dungeon checks](experiments/11-limits-and-risks.md#dungeon-checks-on-2026-12-30)
  covered entrances and short sections. The [room lighting replays](experiments/11-limits-and-risks.md#room-lighting-on-the-rg-ds-plus)
  exercised the six materials flagged by the static check. The
  [effect replays](experiments/11-limits-and-risks.md#enemy-item-and-puzzle-effects-on-the-rg-ds-plus)
  covered selected encounters, magic, bombs, the fire column and rising
  water. The [overlap tests](experiments/11-limits-and-risks.md#overlapping-effects-on-the-rg-ds-plus)
  covered eight combinations in the Fire and Water Temples. The
  [puzzle replays](experiments/11-limits-and-risks.md#dungeon-puzzle-activation-on-the-rg-ds-plus)
  covered pressure switches, the hammer, a crystal and two torches.
  [Further puzzle tests](experiments/11-limits-and-risks.md#eye-switches-blocks-reflections-and-ocarina-puzzles)
  covered an eye switch, a block, the Mirror Shield and a recorded
  ocarina input in the Spirit Temple. Check the Water Temple symbols
  with recorded song inputs and follow the routes between puzzles
  during a full playthrough.
- **Check long sessions.** Track available memory, app RSS, temperature and
  throttling over several hours, including in a warm room. Find out whether
  the [RSS increase](open-points-history.md#12-memory-growth) seen on an older
  build recurs and levels off. The [Vulkan heat tests](open-points-history.md#11-heat-and-battery)
  covered about 27 minutes per power source.
- **Reproduce the Kokiri audio gaps on battery.** Check the first 20 seconds
  separately from steady play. The [warm opening on external power](experiments/09-performance.md#full-plus-replays-on-2026-12-31)
  still had 68 ms of silence in the windows at 370–429 and 549–608
  without any pipeline creation. The [two warm-ups](open-points-history.md#11-heat-and-battery)
  had 231.8 ms and 33.5 ms of inserted silence. A [short restore](experiments/12-vulkan.md#texture-uploads-at-scene-changes)
  reproduced 10.54 ms around record 945 once in four runs on external
  power. [Guest timing](experiments/09-performance.md#kokiri-reads-between-audio-writes)
  traced gaps at 945 and 2920 to a large RomFS read. At 2920 a private
  copy removed 38.33 ms of silence in both comparisons. The guest now
  warms the file cache without retaining the copy. In a controlled
  [cold read of the second archive](experiments/09-performance.md#the-second-actor-archive)
  before play, 186.52 ms of silence at 3003 fell to zero twice.
  Check residence over longer routes and under memory pressure.
  A [slow first upload](experiments/12-vulkan.md#the-first-upload-and-the-sound-reserve)
  after a restore at 4300 outlasted the old ALSA startup limit.
  The longer limit covered an injected repeat. Check for further
  delayed calls and short reserves on real starts. At a separate
  [fixed-pose readback](experiments/12-vulkan.md#package-confirmation-on-the-plus)
  the app waited 1,315 ms for the first frame. Check that delay in
  adaptive play without the readback.
- **Trace the second door in the boss recording.** The [replay from 2841](experiments/09-performance.md#the-second-door-near-frame-3418)
  showed a 214 ms pipeline call at 3413 on first use. Five warm repeats
  had no silence. The older 203.65 ms parse interval at 3418 had no
  pipeline creation. Capture per-record renderer time if it recurs.
- **Check an early exit during Quick save.** The [Quick shortcut on the Plus](experiments/09-performance.md#quick-save-at-frame-9779)
  kept sound continuous after the copy at 9779. Without the audio hold
  the two stress runs lost 122 and 128 ms. The background writer finished
  before exit in every trial. Exit while the write is still pending and
  check the wait and sound separately.
- **Reduce Vulkan startup time.** Measure cold and warm starts separately and
  check for shader compilation on first visits. Cold preparation took 183.52 s
  in the [played run](open-points-history.md#19-interpolation-and-vulkan).
  With warm Mesa and an empty application cache, [parallel stage compilation](experiments/12-vulkan.md#schedule-the-work)
  cut preparation from 28.5–28.9 to 12.7–13.1 s on the Plus. Check the
  [fully cold comparison](experiments/12-vulkan.md#schedule-the-work) again
  under sustained load. The first pair took 187.7 and 125.7 s with both
  caches empty. Reading the shader cache during catalogue creation
  cut mean warm preparation on the Plus from 2.122 to 2.046 s in
  eight Kokiri starts without tracing. Scheduling the first job
  for each material before its other jobs cut cold preparation by
  4.41 and 2.75 s in two more pairs on the Plus. Warm restarts
  averaged 2.043 and 2.045 s. See the [Android RG DS comparison](experiments/12-vulkan.md#rg-ds-vertex-compilation).
  Measure the RG DDS separately.
  Refresh the [automated P5 report](open-points-history.md#2-first-start), which
  still quotes an older build. The maintainer already accepted P5 manually.
- **Check controls in play.** The previous menu and both evdev tests passed with simulated
  input on the RG DS Plus. Host tests cover the [Nachtlicht menu](architecture/08-boundary-and-app.md#the-menu)
  at all three lower panel sizes. Check legibility, touch targets and slot
  previews on both BananaOS handhelds. Measure available memory before opening
  the menu, while it is open and after closing it.
  Check D-pad up (View / Navi) and down (Ocarina) in
  play, on the file screen and in the inventory. Equip and remove both pairs of
  boots. With the default settings, press L3 to show the frame counter.
  Press L3 again to hide it. If R3 is available, do the same test with R3.
  Change the [button mappings](architecture/08-boundary-and-app.md#keys-of-the-port)
  for L2, R2, L3, R3 and all four D-pad directions. Try Quick save and Quick load,
  cancel an overwrite, then confirm a load by touch. Check the same prompts on Android.
  With a separate test save, check **Save and quit** with Quick empty and occupied.
  Check that the saving message stays visible until **Quitting game...** appears on the top screen.
  Check that **Back to launcher** pauses automatic start and that the next game starts normally.
  Verify that a second press of **A** cancels **Quit game**. Check **Settings** >
  **Screenshot**, the menu path, the last slot marker and the transition back to play.
  On 2027-01-01 the maintainer confirmed that the updated **Continue** flow worked on the RG DS
  with BananaOS (package `7a563bcf2212`). On the Plus, move the triangle to **Continue**.
  Compare the picture with the slot and time.
  Select **Continue**, then **Back**. Make sure that the game file and save state checks do not start.
  Use a different display resolution for the last state. Keep a compatible state in a different slot.
  Select **Continue** on the start screen and again on the confirmation screen.
  Make sure that the launcher shows the compatible slot for confirmation.
  Restart after you load an older slot. Check the selection and the Quick time next to
  **Save and quit**. Hold the D-pad in **Controls** and the slot grid. Check the focus when
  you return to **Options**. Compare the clock and battery colours in both menus.
  Listen for sounds that end early after the
  [voice buffer fix](open-points-history.md#20-voice-buffers) on the Plus and RG DS.

## Android

- **Check shared screenshots on RG DS and RG DDS.** The [RG DS test on 2027-01-01](experiments/03-rg-ds.md#shared-screenshots-on-rg-ds)
  verified the folder in **Settings** > **Info**, the confirmation after capture,
  MediaStore indexing, display in Gallery, USB transfer by ADB and export of private PNGs after an update
  on internal storage. Repeat with an SD card on RG DS and with both storage
  locations on RG DDS. Check USB file transfer by MTP on both devices.

- **Check longer routes on RG DS.** The [vertex compiler comparison](experiments/12-vulkan.md#rg-ds-vertex-compilation)
  covered the title. Check first visits, lighting and instanced effects
  in play. Measure audio underruns and guest timeouts separately from
  pipeline preparation on cold and warm starts.

- **Saves & backups on Android.** On RG DS Plus and RG DS, the files after **Restore** had the same SHA-256 checksums as the source files.
  The RG DS test used two directories in internal storage.
  On 2026-12-30, [the transfer test](../tests/app/t_progress.cpp) passed on
  the Plus (exFAT) and on RG DS (both shared storage and a private test directory).
  It used synthetic files and two directories on one volume. A simulated
  disconnect during the state check used to report an incompatible state.
  It now reports a storage error, keeps both copies and succeeds on retry.
  On RG DS and RG DDS, copy the in-game saves and save states to an SD card and back.
  Remove the card after the confirmation screen opens. Examine the destination if the copy stops.
  Put the same card back and try again. Load an in-game save and a compatible state.

- **Continue on RG DDS and SD card.** On RG DS Plus, **Continue** loaded slot 7 at frame 118.
  On RG DS, it loaded slot 7 at frame 212.
  Do a test of **Continue** on RG DDS. Do the test again with an SD card on each Android device.
  Compare the picture on the right side of the **Continue** row with the slot and time.
  Use a different display resolution for the compatibility check.

- **Installation repairs.** Do the [repair and graphics cache tests](experiments/03-rg-ds.md#installation-checks-and-repairs)
  on RG DDS with internal storage. Use an SD card on RG DS and RG DDS.
  Remove the card before the check. Put the same card back and select **Refresh**.

- **Check the new launcher controls on RG DS and RG DDS.** The APK builds
  and host tests cover selection, confirmation and B. On each device,
  check the moving arrow, Up and Down, A and touch. Make sure that the launcher
  waits for input by default. Set **Automatic start** to **On**. During the game check,
  tap **Cancel** below the progress bar. Use B to go from
  Storage to Options and then to the start screen. Check that Back is
  last in Options and that both ways back keep automatic start paused.
  After touch input on RG DS, only the second `KEYCODE_DPAD_DOWN`
  from ADB moved the selection from **Cancel** to **Replace & Play**.
  With `setFocusable(false)` on the launcher panel, the first event
  moved the selection in two tests. Do the test with the D-pad
  (`HAT_Y`) on the handheld.
  The [2026-12-30 tests](experiments/03-rg-ds.md#launcher-controls-and-warm-starts)
  covered the RG DS with internal storage. On RG DDS, check the storage
  label, **Last save**, **SELECT** and **Automatic start** on both panels.
  Repeat with an SD card and confirm that the time changes with the volume.

- **Choose ROM on RG DS and RG DDS.** The 2026-12-30 RG DS test used
  Android 14 without an SD card. The test APK `dev.okarina.issue62`
  used internal app directories without **All files access**.
  We canceled the picker. The launcher rejected a `.cia` file.
  For USA Rev 1 (512 MiB, Downloads), the preview showed the correct
  file name and 510 MB in internal storage. The native import time was
  11.532 s. The SHA-256 value of the ROM did not change.
  The replacement prompt selected **Cancel**. When we pressed **B** at
  24 MiB, the app removed the `.part` file. The launcher rejected a
  4 MiB ROM and could not read a file that we moved after the preview.
  Each time, **Play** was available. The four installation files and two
  test files for saves and states kept the same SHA-256 values.
  **Search again** found the renamed ROM in the game folder as the
  second game. We moved the ROM out of the folder. Automatic start in
  a new process (`--ei frames 120`) showed the first frame after
  213.587 s of Vulkan preparation. The log showed `END ok` after
  121 frames, no guest or app timeouts and 48 audio underruns.
  In a second RG DS test, we changed the modification time of the
  selected file after the preview. Before the change to the launcher,
  the temporary file contained 152 MiB after 2 seconds.
  After the change, the launcher stopped the import before the first write.
  We selected the file again. The import time was 10.605 s.
  We did the test again with an installed game. The four installation files
  kept the same SHA-256 values. We removed the ROM from Downloads.
  For each of the next two starts, the log showed 121 frames and two guest timeouts.
  The logs showed 241 and 236 audio underruns.
  Do an audio check at the start of the game on RG DS.
  Do these tests on RG DDS. On each handheld, use an SD card as the
  source and as the installation location.

- **Replace USA Rev 1 with EUR on Android.** The 2026-12-30 tests on
  RG DS (Android 14) used an isolated APK in internal storage without
  an SD card. A double tap on **Install & Play**, **Cancel**, **B** and
  Android **Back** did not start an import. The launcher rejected the
  EUR ROM with missing data. During file writes, we used **B** in one
  test and stopped the process in the other. The SHA-256 values for
  the four installation files and the test files in `saves/savedata` and
  `states/quick` did not change. After we tapped **Replace & Play**, the
  launcher showed EUR. The two test files kept the same SHA-256 values.
  In a second RG DS test, we stopped the app during replacement.
  Before the change, the launcher kept a 92 MiB `romfs.bin.part` file and started the countdown.
  After the change, the launcher removed the file and examined the previous installation before it showed **Play**.
  The six SHA-256 values did not change.
  We changed seven bytes in a copy of `romfs.bin` without a change in file size.
  The launcher showed the repair menu.
  In the [host gesture test](../tests/app/LauncherTest.java), releasing a
  touch outside the side of the panel started the replacement. The launcher
  now cancels the gesture when it leaves the row or panel. Repeat on the
  handheld with both a folder ROM and a file from **Choose ROM**.
  Do these tests on RG DDS and with an SD card on each handheld.
  Make sure that the installation on the other volume does not change.

- **Measure audio underruns at startup on RG DS.** After the rejected
  import, **Play** started USA Rev 1 with a warm Vulkan cache. The log
  showed two guest timeouts and 242 audio underruns. For EUR, compilation
  time was 8.270 s. The log showed one guest timeout and 185 audio underruns.
  Each cold start used wireless ADB (`--ei frames 120`) and a new process.
  Each log showed `END ok` after 121 frames.
  The [warm start after repair](experiments/03-rg-ds.md#installation-checks-and-repairs)
  also showed two guest timeouts and 244 audio underruns with wireless ADB.
  Do the tests again without wireless ADB.

- **Android updates on RG DS and RG DDS.** Do a test with the next
  stable Android release from GitHub. On 2026-12-28, the RG DS did an
  automatic search and a manual search. After the download of internal build v0.0.6,
  the launcher rejected a different APK signature. Android installed
  a local test update from v0.0.5 to v0.0.6. The SHA-256 values for
  the save files and the state files were the same before and after the test.

- **Check both Vulkan swapchains on hardware.** The new presentation path has
  build and host simulation coverage only. On RG DS and RG DDS check orientation,
  the Nachtlicht menu at panel resolution, pause and resume, and frame pacing
  on both displays. Check the touch targets after a resize. Record
  whether the counter uses display timing or counts submissions.

- **Test the standalone Okarina.apk on both handhelds.** On 2026-12-26
  a clean RG DDS install with a card opened the picker. L/R switched
  between 510 MB internal and 500 MB on SD plus 10 MB internal. Both
  choices showed 75.5 GB free internally and 247.9 GB on SD.
  The RG DDS SD test on `0902ddd` recreated the missing folder, found
  a USA Rev 1 copy on manual rescan and imported it in 18.296 s. A second
  tap on the same row cancelled deletion. X then Y deleted the 512 MiB
  copy. SHA-256 confirmed the library original was unchanged and the
  installed RomFS matched its source range. Vulkan at 2x reached file
  selection. From run start to first frame took 171.801 s initially and
  1.833 s after automatic launch in a fresh process, excluding the launcher
  countdown. Both runs ended cleanly through Quit game.
  On the RG DDS replacement test, Install & Play showed the volume above
  the long name. The animated finishing message replaced 100% while
  `romfs.bin.part` was still on the card. Import took 17.989 s. After
  deleting the copy, both hashes matched the first test. With cached
  shaders the first frame took 2.901 s and 1.826 s on automatic restart.
  On 2026-12-27, after a UID permission reset on RG DS, Allow access
  reopened Android settings. Without an SD card, a separate test package
  showed the internal folder, found the file on Search again and reached
  Game installed. X followed by X cancelled deletion. The original ROM,
  saves and states had unchanged hashes.
  Repeat with an SD card on RG DS. Check that the launcher
  creates `Okarina-RGDS` only on the chosen volume. Switch with Y, verify
  separate saves and states, then remove or swap the card while the app
  is closed. Check that the picker returns and reinserting the original
  card restores access to its saves. Check automatic detection on
  return from the file manager and manual search after a USB transfer.
  Compare the free space shown before and after a ROM transfer against
  each volume. Check the warning and import refusal with either volume
  low on space, then launch an existing game.
  Verify internal free space after Vulkan preparation on SD.
  With a spare ROM copy, verify keep, cancel and confirmed removal on both
  volumes, including a double tap and a file replaced during confirmation.
  Check Play, Options and Back by touch and buttons. Verify the three
  touch rows after a pause and on return from Options. Check both panels
  on RG DDS, where they have different widths. Check game selection, import, the animation
  on both panels, automatic start and recovery after a cancelled import.
  Verify the existing shared saves with the previous app fully closed.
  Check 60 FPS and motion aiming on first start, 2x in 4:3 on RG DS and 3x in
  5:3 on RG DDS. After an update, change the frame rate and frame counter.
  Start the app again. Make sure that the app keeps the new settings and
  the previous resolution and aspect ratio.

- **RG DS Vulkan at 2×.** Extend the [78-second sword test](open-points-history.md#26-android-vulkan)
  to longer gameplay. Investigate the audio underrun, compare upper-screen
  differences with the earlier title captures and test Vulkan savestates.
- **RG DS Vulkan at 60 FPS.** The maintainer confirmed the [lightning audio fix](experiments/07-audio.md#lightning-on-the-rg-ds).
  Check sound timing against button presses and switching back to 30 FPS
  in the menu on the handheld.
- **RG DDS Vulkan at 3×.** Measure warm launch time and sustained frame rate
  with sound in demanding scenes. The [live samples](open-points-history.md#26-android-vulkan)
  cover less than 20 seconds each.
- **Both devices.** Load an earlier savestate and measure the first minute
  after resume. The [display clock fix](open-points-history.md#24-display-clock-after-loading)
  was measured only on the Plus. Also check [frame timing across load pauses](open-points-history.md#1-frame-timing)
  and whether writes to the [shared boundary file](open-points-history.md#16-sd-card-stalls)
  block either device under storage load.
- **RG DS player APK.** Check [interrupted menu touches](open-points-history.md#7-menu-and-touch)
  and saving to shared storage on the device. Verify [language selection](open-points-history.md#8-language-selection)
  through the device language, builder and in-game menu. Check a cold start
  and Vulkan cache replacement after an update.

## In-game saves on Linux and Android

On 2026-12-30 the USA Rev 1 guest ran on the RG DS Plus with disposable
saves on exFAT, without the renderer. Repeat these checks in the app on
Android and check the file list after leaving and reopening the menu.

- **Erase across two loads.** Save at frame 650 in file selection, erase
  file 1, load with `--state-saves live` and save again at 685. Confirm
  again after loading that second state. Previously the game erased a
  replacement or stopped after GX checkpoint 903 with an empty slot.
  The [slot protection](architecture/05-hle-kernel-and-services.md#fsuser)
  kept the replacement byte for byte and left an empty slot empty.
  Both loads reached 1160 with the same GX hashes as the first pass.
  A second state made by an older guest may already have lost the
  information needed to identify an obsolete prompt. Reopen file selection
  before erasing from such a state.
- **Uppercase save names.** With `SAVE00.BIN` the first load used to
  stop after checkpoint 903. Both the missing and replacement cases
  reached 1160 with matching GX hashes. The other slot and settings
  kept their original bytes.
- **Kokiri file copy.** In recording 20261213-165552, adding
  `save00 (1).bin` or a 1,048,577-byte `backup.zip` used to stop the
  guest after checkpoint 585. Both cases and a 1,048,576-byte control
  matched the clean run through 1050 at every GX checkpoint. The two
  slots matched the clean run and the extra files kept their bytes.

Repeat the [host save checks](architecture/05-hle-kernel-and-services.md#fsuser)
on the Plus and Android with disposable copies. The USA Rev 1 host replays
on 2026-12-30 previously stopped with exit code 3 in all five cases.

- **Erase after a live load.** Save a state at the second confirmation,
  erase file 1, reload and confirm again. The Vulkan replay resumed at
  frame 850 and reached 1160. It previously stopped at 904. The screen
  checksums matched the first pass on all 214 frames from 850 to 1063.
  The deleted slot stayed absent. The other slot and settings kept their
  original bytes. Check the file list after reopening it, including a
  replacement in the same slot.
- **Short files.** With one byte missing from `system.dat` or `save00.bin`,
  the boss input reached frame 680. The earlier stops were at frames 5
  and 433 respectively. Check how the game presents damaged data.
  See the [launcher backup tests](#launcher-backups) below.
- **Other entries in `savedata/`.** With a hidden `.nomedia` file or a
  `backup/` directory, the [new game input](input/new-game.input) reached
  frame 1500 and wrote the same save bytes as the empty-folder control.
  Check preservation across an interrupted commit on shared storage.

### Launcher backups

On 2027-01-01 a host test exercised the [shared backup menu](../app/jni/progress_menu.h)
from v0.1.0 with both the BananaOS and Android directory layouts. The Linux
guest from the release ran the [save input](input/save-files.input) for
3,000 frames with an empty USA Rev 1 profile. The tests used disposable
copies of the resulting 5,340-byte `save00.bin` and the 34-byte `system.dat`
from the Boss recording of 2026-12-13.

- **Short files.** After confirmation, **Back up** replaced a full backup with
  a 5,339-byte copy. **Restore** then replaced a complete slot with that
  shorter copy after a second confirmation. The same test with a 33-byte
  `system.dat` and a complete slot gave the same result. Both operations
  reported **Copy verified**. The [checksum](../app/jni/progress.h) verifies
  the transfer. Check the source file lengths before replacing either copy.
- **Empty files and Android volume copies.** In a separate v0.1.0 host test
  with synthetic files, Android **Copy from** also accepted a 5,339-byte
  slot or a 33-byte `system.dat`. With a 5,340-byte `save01.bin` present,
  **Back up**, **Restore** and **Copy from** each replaced a 5,340-byte
  `save00.bin` with an empty file after confirmation. With only the empty
  slot, the launcher refused the transfer. Check each source file even
  when the folder contains another complete slot.
- **Slot names and extra files.** With only `SAVE00.BIN`, **Back up** reported
  **No data at the source**. With `save00.bin` and an extra `save00 (1).bin`,
  it reported **Incomplete or damaged data**. A separate synthetic test with
  `.nomedia` gave the same error. Check slot counting and preservation of
  unrelated files on exFAT and Android shared storage.

## European and Japanese versions

The supported EUR and JPN builds produce the same Vulkan pipeline catalogue
as USA Rev 1. Only USA has been checked on the Plus with Vulkan-only presentation.

- Verify preparation, first play and warm restart for both regions.
- Check accented letters and Japanese dialogue on the devices. All regional
  font masks passed the host checks. The [display resolution test](experiments/12-vulkan.md#dialogue-at-display-resolution)
  used an English dialogue on the Plus.
- Test interpolation during gameplay on both Linux and both Android configurations.
  The [Plus measurements](open-points-history.md#19-interpolation-and-vulkan)
  used the earlier renderer without input. Investigate why the Japanese version skipped so many
  extra pictures. Compare the same route at 30 and 60 FPS.
- Locate and verify the [boots hook](open-points-history.md#21-button-mappings)
  for each version. L2 and R2 already work.

## Adaptive 60 FPS

- **Check other transitions at 60 FPS.** The [circular wipe at two shop entrances](experiments/04-native-execution.md#picture-in-between-lever)
  passed the recorded Plus comparison. Check other houses and area boundaries
  for flicker, especially transitions that use a different effect.

- **Plus.** In the [nine full replays on 2026-12-31](experiments/09-performance.md#full-plus-replays-on-2026-12-31),
  Ganondorf (58.431) and Boss Rush (58.760) fell short of 58.8 upper FPS.
  The earlier build missed that target on six routes. Check first-use
  shader compilation and pipeline creation. Inserted silence rose from
  1.992 to 8.341 s. Start with Boss Rush at 55405–55465 and the
  ending at 53839–53888. In [short Plus replays](experiments/12-vulkan.md#short-plus-replays-on-2026-12-27)
  the upper rate on `232821` rose from 53.4–53.6 to 59.2 FPS over
  11601–12640 with the same [audio reserve](../tools/linux/vulkan/README.md#combined-plus-check).
  With [adjacent instances](experiments/12-vulkan.md#adjacent-draws-in-free-play)
  the combined player reached 59.37 FPS through 13600. [Two further fights](experiments/12-vulkan.md#package-confirmation-on-the-plus)
  reached 57.59–57.75 and 59.83–59.91 FPS. The 13251–13504 interval
  of `020004` reached 56.40–58.33 after grouping. Handling an
  [isolated dip in the audio reserve](experiments/09-performance.md#an-isolated-dip-in-the-audio-reserve)
  reached 58.80 twice and 59.17 through 13762 with the faster
  [audio mixer](experiments/09-performance.md#cpu-time-in-the-audio-mixer).
  Requiring two ready steps before the dip gave 59.04 / 58.08 FPS
  at 13251–13504. [Holding an unchanged lower picture](experiments/12-vulkan.md#lower-screen-composition-after-a-framebuffer-switch)
  saved render CPU time in the short smoke replay and cost a little in
  Hyrule Field. Check the audio reserve at the long upper gaps in the full runs.
  Kokiri draws at 50, 968 and 2948 got faster but the opening still
  averaged 57.46 FPS. [Narrower DMA permission changes](experiments/09-performance.md#dma-during-the-kokiri-transition)
  cut a guest pause in the fade near 2930 to 25 ms. [Repeated-write tracking](experiments/09-performance.md#repeated-writes-during-dma)
  brought it to 18 ms. The [combined renderer](experiments/12-vulkan.md#compact-texture-uploads)
  reached 59.91 upper FPS twice in the later lightning window of
  `024458` through 15988. The [longer check](experiments/09-performance.md#combined-player-after-the-command-and-memory-changes)
  through 16394 reached 59.83. The earlier attack at 9901–10082
  reached 58.66–58.99 FPS after [skipping redundant shadow writes](experiments/09-performance.md#recording-a-memory-range).
  [Sampler bias](experiments/12-vulkan.md#sampler-bias-in-live-materials)
  raised the menu rate from 52.55 to 55.49–55.69 FPS over 20471–20780.
  [Grouping contiguous triangles](experiments/12-vulkan.md#contiguous-triangle-lists-on-the-plus)
  brought that interval to 59.61 FPS in two runs. The [live queue](experiments/09-performance.md#repeated-command-lists-in-the-live-queue)
  reduced guest CPU in three fights. In the [combined player](experiments/09-performance.md#short-checks-of-the-combined-vulkan-player)
  two `121725` intervals reached 59.87 and 59.93 FPS. The attack in
  `020004` at 13251–13504 reached 57.60 FPS and in a later package
  58.80 FPS. [Constant colour through smoke](experiments/12-vulkan.md#constant-colour-through-smoke)
  brought Boss Rush at 63960–64320 from 56.13 to 57.98 FPS and
  64096–64210 from 46.61 to 53.03–53.57. Check the 50 ms interval
  at 57726, more song effects and sound and motion in play.
- **RG DS.** Replay `20261220-013112` to investigate sound loss under load.
  Compare against the [30 FPS control](experiments/09-performance.md#the-rg-ds-at-60-2026-12-20)
  and isolate the [vertex cache](open-points-history.md#23-vertex-cache) in the boss fight.
- **Visual checks.** Check camera cuts and jumps outside the boss recording,
  faster lightning flicker and the 30 Hz HUD, particles and texture animations.
  With the [saved pose](../tools/linux/vulkan/README.md#first-pose-after-loading-on-the-plus),
  16 of 16 upper images matched after a Plus restore with fixed pose selection,
  up from 14. Check adaptive play through a save and reload under sustained load.
  Formats 3 and 4 still start without the previous pose.

## Deferred

Keep the [full Vulkan ending replay](../tools/linux/vulkan/README.md#gx-4-colour-readback-on-the-plus)
as a regression check. The maintainer deferred the sepia readback and inverted
RGB shader near frame 100678 while the ending still completes.
