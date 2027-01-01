# Okarina RGDS quick start

The downloads contain no game data.
Use your game card for *The Legend of Zelda: Ocarina of Time 3D* (**USA Rev 1**, **EUR** or **JPN**).
On your Nintendo 3DS, make a decrypted `.cci` or `.3ds` file from the card.

## Compatibility

Select the operating system on your handheld.

| Device | System | Test result |
| --- | --- | --- |
| RG DDS | [Android](#android) | Tested and working |
| RG DS | [Android](#android) | Tested and working |
| RG DS | [BananaOS](#linux-bananaos) | Tested and working |
| RG DS Plus | Android | Not tested |
| RG DS Plus | [BananaOS](#linux-bananaos) | Tested and working |

## Android

Keep **1.5 GB** available for the import.
If you install the game on an SD card, keep the card in the handheld during installation and play.

1. Copy your game file to the handheld.
2. Download [Okarina.apk] on the handheld. Open the file.
3. If Android shows a prompt, give the app that opened the APK permission to install it.
   Confirm the installation.
4. Open **Okarina**. If Android opens **All files access**, enable **Allow access to manage all files**.
   Go back to Okarina.
5. If you see two locations, use **Storage** to select the destination. Select **Confirm**.
6. Select **Choose ROM**. Select your game file in the Android file picker.
   If Android cannot open the file, use USB to copy it to the `Okarina-RGDS` folder that Okarina shows.
   Go back to Okarina. If the file is missing, select **Search again**.
7. Make sure that the file name, region and destination are correct. Select **Install & Play**.
   If you see **Game installed**, select **Keep and play**.

## Linux (BananaOS)

1. On a computer, download [Okarina.sh].
2. Copy `Okarina.sh` and your game file to `BANANA/roms/3ds` on the SD card.
   Keep **256 MiB** available after you copy the files.
   **Keep the two files in this folder.** Okarina reads the game file during play.
3. Put the card in the handheld. Open **Okarina** on the **Nintendo 3DS** shelf.
4. If necessary, select **Game** to show the next file.
   Make sure that the file name and region on the top screen are correct.
5. Select **Install & Play**.

## First start

**Keep the handheld on until the game starts.**
Okarina can show **Preparing graphics** for minutes before it starts the game.

The next time you open **Okarina**, select **Play**.

[Okarina.apk]: https://github.com/asyncnorthstar/Okarina-RGDS/releases/latest/download/Okarina.apk
[Okarina.sh]: https://github.com/asyncnorthstar/Okarina-RGDS/releases/latest/download/Okarina.sh
