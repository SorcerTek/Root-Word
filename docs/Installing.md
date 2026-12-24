# Installing Root Word

This page is for the Tab5. For a Mac, see [the Mac app](Mac-App.md).

Root Word is installed on the Tab5 with **M5 Launcher**, an app that installs other apps from the SD card. If your Tab5 does not have M5 Launcher yet, install that first by following its own instructions.

> **Important:** never flash Root Word over USB from a computer. That would overwrite M5 Launcher, and you would lose the easy way of installing and switching apps.

## Which file to download

On the [Releases page](https://github.com/SorcerTek/Root-Word/releases), each version has a firmware file named like `RootWord-m5stack-tab5-v1.2.2.bin`, and the SD card files in `rootword-sdcard-v1.2.2.zip`.

The **m5stack-tab5** build is for ESP32-P4 chips before revision 3, which is what most Tab5s have. Choose this one.

The **m5stack-tab5-rev3** build is for boards with a revision 3 chip. Use it only if the normal build will not start on your Tab5; it has not been tried on such a board yet.

## First install

1. Unzip `rootword-sdcard-v1.2.2.zip` and copy its `rootword` folder to the top of a FAT32 card, as described in [SD Card Setup](SD-Card-Setup.md). Add any Shema voices you want the same way.
2. Copy the `.bin` file into the `downloads` folder on the SD card.
3. Put the card back in the Tab5, open M5 Launcher, and install Root Word from the SD card.

## Updating to a new version

1. Turn the Tab5 off, take out the SD card and put it in your computer's card reader.
2. Copy the new `.bin` file into the card's `downloads` folder. If the new version's notes mention any new card files (such as the seven Waymarks files in 1.2.2), copy those into the `rootword` folder now too.
3. **Eject the card on the computer**, then put it back in the Tab5.
4. Open M5 Launcher and install the new `.bin` from the SD card.

Your place in the Bible, your settings, and your bookmarks, notes and highlights are kept when you update.
