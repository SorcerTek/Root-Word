# Installing Root Word

Root Word is installed on the Tab5 with **M5 Launcher**, an app that installs other apps from the SD card. If your Tab5 does not have M5 Launcher yet, install that first by following its own instructions.

> **Important:** never flash Root Word over USB from a computer. That would overwrite M5 Launcher, and you would lose the easy way of installing and switching apps.

## Which file to download

On the [Releases page](https://github.com/SorcerTek/Root-Word/releases), each version has a firmware file named like `RootWord-m5stack-tab5-v0.5.0.bin`.

The **m5stack-tab5** build is for ESP32-P4 chips before revision 3, which is what most Tab5s have. Choose this one.

Newer Tab5 units with a revision 3 chip need the **m5stack-tab5-rev3** build instead. If the normal build will not start on your Tab5, that is the likely reason. The rev3 build is not attached to the 0.5.0 release; it can be built from the source (see the README).

## First install

1. Set up the SD card as described in [SD Card Setup](SD-Card-Setup.md).
2. Copy the `.bin` file into the `downloads` folder on the SD card.
3. Put the card back in the Tab5, open M5 Launcher, and install Root Word from the SD card.

## Updating to a new version

1. Turn the Tab5 off, take out the SD card and put it in your computer's card reader.
2. Copy the new `.bin` file into the card's `downloads` folder. If the new version's notes mention any new card files (such as `dailybread.txt` in 0.5.0), copy those into the `rootword` folder now too.
3. **Eject the card on the computer**, then put it back in the Tab5.
4. Open M5 Launcher and install the new `.bin` from the SD card.

Your place in the Bible and your settings are kept when you update.
