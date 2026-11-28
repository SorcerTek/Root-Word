# Daily Bread

## Where the name comes from

Daily Bread was inspired by a little box of verse cards that Marvin's grandparents kept, shaped like a loaf of bread. Each day you would draw a card and read the verse on it. Root Word does the same thing.

## How it works

Each time Root Word starts, it draws one verse at random and shows it on a card above the chapter you were reading. The card comes in one of six soft colours.

- **Tap the card** to open that verse in the reader.
- **Tap ×** to put the card away and carry on where you stopped reading.

The same verse is never drawn twice in a row.

To turn Daily Bread off, go to **Settings** and switch off **Daily Bread**.

## Hand-picked verses or any verse

By default, Daily Bread draws from `dailybread.txt` on the SD card, which comes with **382 hand-picked verses**.

If you would rather be surprised by any verse at all, turn on **Settings > Any verse in the Bible**. Daily Bread then draws from the whole King James Bible instead of the file.

## Choosing your own verses

`dailybread.txt` is a plain text file in the `rootword` folder on the SD card, and you are welcome to change it: add your favourite verses, remove some, or replace the whole list.

To edit it, use **Settings > Copy files over USB** to see the card on your computer (or take the card out), open `dailybread.txt` in any plain text editor (such as TextEdit in plain text mode, or Notepad), save it, then eject the drive.

### The rules

- Put **one reference per line**.
- Write a single verse as `Book chapter:verse`, for example `John 3:16`.
- Write a few verses together as `Book chapter:verse-verse`, for example `Proverbs 3:5-6`. The verses must be in the same chapter.
- Use the book names from Root Word's book list. Short names work too, and both `Psalm` and `Psalms` are fine.
- A line starting with `#` is a note for yourself and is ignored.
- If Root Word cannot read a line, it simply skips it.

The verse text itself comes from the King James Bible on the card, so you only write the reference.

### Example

```
# My favourite verses
John 3:16
Psalm 23:1-6
Proverbs 3:5-6
Isaiah 40:31
Romans 8:28
1 John 4:19

# Verses for hard days
Matthew 11:28-30
Philippians 4:6-7
```

If `dailybread.txt` is missing or has no verses Root Word can read, no card is shown at startup and Root Word opens straight at your chapter. Copy the file back (it is on the [0.5.0 release](https://github.com/SorcerTek/Root-Word/releases/tag/v0.5.0)), or turn on **Any verse in the Bible**.
