> ⚠️ **OMEGA ONLY** ⚠️
> Card Check is made **only** for the EZ-Flash Omega and Omega Definitive Edition (black, blue, first-gen and Rev B).
> **Do not** run it on any other flashcart (EZ-Flash IV/3in1/Junior, EverDrive, SuperCard, ChisFlash, bootleg/repro carts, etc.) or in an emulator.
> On other carts it can read wrong, write to the wrong save chip and damage your saves.
> Back up your SD card and saves before running it.

# Card Check 1.6

## New

- **Sleep and start**: checks whether the Omega's RAM keeps its data while the console sleeps, and records when a game starts. Open it by pressing **Left** once, then **Down**, then **(A)**
- Every Omega now gets a check of its save memory size before the save-state tests, which better protects saves
- Includes everything from 1.5, which we didn't release: better RAM and save checks for blue and first-gen cards, a clock battery warning, and one page per problem

## Tested on

- Two real black Omega DE (Rev B)
- Not yet on a blue card or a first Omega

## Help wanted

We especially need logs from **blue Omega DE** cards and **first Omega** cards. Run **Sleep and start**, open `CARDCHECK.TXT` from the top level of your SD card, and [send us your log](https://github.com/Pat227-spc/omega-card-check/issues/new?template=card-log.yml).

## Safety

- **Sleep and start** writes only `CARDCHECK.TXT` (and clears leftover temporary files if an earlier test was interrupted)
- Some other menu tests write to the save chip and put back what they test
- Card Check never writes to game flash
- It can't prove that a card is good
- Don't switch off during a test

## Thanks

- **EZ-Flash**
- **FrankieT19 (DS Style)**

## Check your download

SHA-256 of `CARDCHECK.gba`:

```
8e5de9429064d02e0b0c89b73600ec14d6023353032e61ab3d0fc2f9428f58d3
```

Pat227
