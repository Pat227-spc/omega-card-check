> ⚠️ **OMEGA ONLY** ⚠️
> Card Check is made **only** for the EZ-Flash Omega and Omega Definitive Edition (black, blue, first-gen and Rev B).
> **Do not** run it on any other flashcart (EZ-Flash IV/3in1/Junior, EverDrive, SuperCard, ChisFlash, bootleg/repro carts, etc.) or in an emulator.
> On other carts it can read wrong, write to the wrong save chip and damage your saves.
> Back up your SD card and saves before running it.

# Card Check for EZ-Flash Omega

## What it is

- We made Card Check to help find out whether a problem comes from your Omega, your SD card or a game
- It is one file, `CARDCHECK.gba`, with nothing to install. It starts like a game from EZ-Flash's kernel, DS Style and others

## What it does

- Checks the Omega's RAM, storage, kernel, clock, light and rumble
- Checks save memory and save states
- Checks the SD card, games and save files
- Shows each problem and what you can do about it
- Can set the clock, for games that use one
- **Omega report** records how your Omega behaves
- **Sleep and start** checks whether the Omega's RAM keeps its data while the console sleeps, and records when a game starts

## How to use it

1. Back up your SD card and saves to a computer
2. Copy `CARDCHECK.gba` to the SD card
3. Start it like a game
4. Turn the pages with **Left / Right**, pick with **Up / Down**, and start with **(A)**

- Not sure what to pick? The first page, **Check everything**, takes about 1 minute
- To set the clock, go to the **Omega** page and pick **Set the clock**
- For **Sleep and start**, press **Left** once to open **Report**, then **Down**, then **(A)**. Each time the screen goes blank, wait at least 1 minute and press **START**. It ends with three restarts that show the Nintendo logo; don't press anything during those. This takes about 4 minutes
- The details go into `CARDCHECK.TXT` at the top level of the SD card. Each run is added after the earlier ones
- If your kernel asks about a save `CARDCHECK.sav` afterwards, press **(B)**. Card Check has no save

## Safety

- The **Sleep and start** test writes only `CARDCHECK.TXT`. If an earlier test was interrupted, it also clears out that test's leftover temporary files
- Some other menu tests, including **Check everything**, write to the save chip and put back what they test
- The save-state tests overwrite the Omega's separate save-state memory, which is lost when the power goes off
- Other tests use temporary files on the SD card and remove them afterwards. Card Check writes to free space on the SD card only if you say yes, and puts back what was there
- **Set the clock** changes the Omega's clock
- Card Check never writes to or erases game flash or kernel flash
- **Don't switch off during a test.** The only exception is **Sleep and start** getting stuck: if the screen stays blank for 10 seconds after you press START, or the restart never finishes, you can switch off. Earlier results are already saved
- If you find `CARDCHK.SAV` or `CARDCHK.OLD` on the SD card after an interrupted test, copy it to your computer before you run Card Check again
- Card Check can't prove that a card is good. Some faults come and go
- It remembers earlier runs on the SD card, so don't share one SD card between two Omegas while testing
- Use it at your own risk

## Tested on

- Two real black Omega DE (Rev B)
- Not yet on a blue card or a first Omega

## Help wanted / Send us your log

We especially need logs from **blue Omega DE** cards and **first Omega** cards. Logs from other Omegas are welcome too.

1. Back up your SD card and saves
2. Start `CARDCHECK.gba` and run **Sleep and start** (described above)
3. Open `CARDCHECK.TXT` from the top level of the SD card and glance through it
4. [Send us your log](https://github.com/Pat227-spc/omega-card-check/issues/new?template=card-log.yml) by dragging the file into the form

The log has no personal info, but it can include the names of games or files from your SD card.

## Build it yourself

You need devkitARM and libgba (from devkitPro) and Python 3.

```sh
export DEVKITPRO=/opt/devkitpro
export PATH=$DEVKITPRO/devkitARM/bin:$DEVKITPRO/tools/bin:$PATH
bash tools/cardcheck/build.sh CARDCHECK.gba
```

- On Linux, compare your file with ours using `sha256sum -c SHA256SUMS`
- A different compiler version can give a different file. We used devkitARM 16.1.0
- The build stops if it finds code that could erase or write the game or kernel flash (`tools/cardcheck/harmless.py`)

## Credits

- **EZ-Flash**, for their kernel source and font
- **FrankieT19 (DS Style)**, for DS Style and his help
- Other parts we use are listed in [CREDITS.md](CREDITS.md). Changes are in [CHANGELOG.md](CHANGELOG.md)

This is not an official EZ-Flash product.

Pat227
