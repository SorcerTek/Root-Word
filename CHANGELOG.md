# Changelog

Root Word uses semantic versioning (MAJOR.MINOR.PATCH). The version is set in
one place, `custom_version` in `firmware/platformio.ini`.

## 0.3.2

- Scrolling is drawn at a steady ~60 frames a second.
- While scrolling, only the text area is sent to the display.
- Scroll timing is printed to the USB serial log (`[scroll] ...` lines) to help
  tune smoothness.

## 0.3.1

- Smoother scrolling: while you scroll, only the newly uncovered lines are drawn
  instead of the whole screen each frame.
- Text now follows your finger from the moment a drag starts (it used to lag by
  the first few pixels).
- The version number is shown under the boot logo.
- Builds are also saved as `dist/RootWord-<board>-v<version>.bin`.

## 0.3.0

- Verse numbers sit in a column along the left margin, one verse per line, like
  a printed Bible.
- Smoother boot animation (blended in-between frames).
