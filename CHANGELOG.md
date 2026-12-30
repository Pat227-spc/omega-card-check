# Changelog

## 1.6

- New **Sleep and start** test: checks the Omega's RAM across sleep and records when a game starts
- The save memory size is now checked on every Omega before the save-state tests, to protect saves on cards that are hard to tell apart
- Clear warning that Card Check is only for the EZ-Flash Omega and Omega DE

## 1.5

- Fixed the RAM check giving false errors on blue Omega DE cards
- Save-state tests skip memory that blue cards and first Omega cards may not have, to protect saves
- Warns when the clock battery is likely empty
- Each problem has its own page: what is wrong, what you notice and what to do
- "Measure this Omega" is now called "Omega report"

## 1.4

- Set the clock of your Omega in the tool (12 hours, AM and PM)
- Clear names: SD card, Omega storage, Omega RAM, Omega kernel, save file
- Tells a worn RAM chip apart from dirt or a weak battery, and says what still works
- "Measure this Omega" now also covers EEPROM saves and save states
- Source code included

## 1.1

- First public release
- Checks the Omega, the SD card, the games and the save files
- Starts like a game, from any kernel: EZ-Flash's own, DS Style and others
