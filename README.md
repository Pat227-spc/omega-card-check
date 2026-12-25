# Card check for EZ-Flash Omega

White screen? Lost saves? Freezes? Find out whether it is the Omega, the SD card or the game.

![The menu](screens/menu.png)

## What it is

- One file, `CARDCHECK.gba`. Nothing to install
- It starts like a game, from any kernel: EZ-Flash's own, DS Style and others
- It tells you what it found and what to do about it

## What it checks

| Part | What it can find |
|---|---|
| **Omega RAM** (runs games started from SD) | Dead, loose, a worn chip, faults that come and go |
| **Omega storage** (NOR: games installed on the Omega) | Faults |
| **Omega kernel** | Kernel, boot loader or old firmware trouble |
| **Saves on the Omega** | Save file and save state faults |
| **Clock, light, rumble** | One of them does nothing |
| **SD card** | Fake, worn, slow, wrong format, full, not removed safely |
| **Games** | Damaged, still zipped, in too many pieces, a kind the Omega can't play |
| **Save files** | Damaged |

It can also **set the clock**, for games like Pokemon.

## How to use it

1. Copy your SD card to a computer
2. Copy `CARDCHECK.gba` to the SD card
3. Start it like a game
4. Turn the pages with **Left / Right**
5. Pick with **Up / Down**, start with **(A)**

Not sure what to pick? The first page checks everything in about 1 minute.

To set the clock, go to the **Omega** page and pick the third line.

### Your results

![The results](screens/results.png)

- You see one page, or two when something was found
- It shows what it is, what you may notice, what is still safe, how sure it is and what to do
- All details are in `CARDCHECK.TXT` on the SD card
- Some faults come and go. It may ask you to run the test again
- It remembers earlier runs and says how sure it is: "Not certain yet", "Likely", "Quite sure"

If your kernel asks about a save `CARDCHECK.sav` afterwards, press **(B)**. The tool has no save.

## Safety

**Copy your SD card to a computer first. Don't switch off while a test runs. Use it at your own risk.**

It does write some things:

| Where | What happens |
|---|---|
| SD card | Writes its report and test files, then removes the test files |
| SD card free space | Written only if you say yes. What was there is put back |
| Save chip on the Omega | Tested only where no save is in it. What was there is put back |
| Clock | Changed only when you use **Set the clock** |

It never erases or writes the game flash or the kernel flash.

### Measure this Omega does more

- It starts a tiny EEPROM game in Omega RAM
- It lets the Omega write `CARDCHK.STA` to the SD card, then removes it
- It runs save flash commands, including erase, only when the first 64 KB of the save chip are empty
- An erase can clear the whole save chip. Older data in the second 64 KB is first copied to the SD card as `CARDCHK.SAV`, then checked and put back if needed

**If the Omega switches off during this test:** copy `CARDCHK.SAV` (if it is there) to a computer **before you run the tool again**. The next run removes it.

### What it can't do

- It can't prove that a card is good. A fault that comes and goes can hide
- Some fake SD cards only show when they are written full. That takes hours on a computer: H2testw (Windows) or F3 (Mac, Linux)
- It remembers earlier runs per SD card, so don't share one SD card between two Omegas while testing

## Tested on

| Omega | How to tell | Tested on a real one |
|---|---|---|
| Omega DE, Rev B | Black board | Yes, two, up to version 1.4 |
| Omega DE, Rev A | Black board | Not yet |
| Omega DE B | **Blue board, marked EZODE-B** | Not yet. **Can you help?** |
| Omega, the first one | No rumble | Not yet. **Can you help?** |

- All four were tested on an emulator, with many simulated cards, most of them broken on purpose, and power cuts at random moments
- One of the two real ones has a worn RAM chip, and the check found it

## Help wanted: measure your Omega

**Measure this Omega** records timings, chips and how your Omega answers. These measurements help an emulator act like real Omegas. It takes about 2 minutes.

1. Copy your SD card to a computer. This matters most with a blue card or a first Omega: nobody has tried those yet
2. Start `CARDCHECK.gba`, press **Left** once, then **(A)**
3. Take `CARDCHECK.TXT` from the SD card
4. Look through it: names of damaged games or other files can be in it
5. Open an issue here and attach it. Tell us which Omega and which kernel you have

## Build it yourself

### You need

- devkitARM and libgba (from devkitPro)
- Python 3

### Steps

    export DEVKITPRO=/opt/devkitpro
    export PATH=$DEVKITPRO/devkitARM/bin:$DEVKITPRO/tools/bin:$PATH
    bash tools/cardcheck/build.sh CARDCHECK.gba

- The build stops if code that could erase or write the game or kernel flash gets in (`tools/cardcheck/harmless.py`)
- Changed it? Try it only with your SD card copied to a computer

## Credits

- **EZ-Flash**: kernel source and font
- **FrankieT19**: DS Style kernel, and for his help
- **Torii** by Erik Båvenstrand: measurements of a real Omega DE
- **FatFs** by ChaN
- **libgba** and **devkitARM** by devkitPro

Details are in [CREDITS.md](CREDITS.md). Changes are in [CHANGELOG.md](CHANGELOG.md). This is not an official EZ-Flash product.

Pat227
