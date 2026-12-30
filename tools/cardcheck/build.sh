#!/bin/bash
# build.sh OUT.gba : the card check, a program that runs from the console's memory. ENVSH = the devkitARM environment.
set -e
H="$(cd "$(dirname "$0")" && pwd)"; R="$(cd "$H/../.." && pwd)"; O="$(realpath -m "$1")"; [ -z "$ENVSH" ] || . "$ENVSH"; : "${DEVKITPRO:?set DEVKITPRO (with devkitARM and libgba), or ENVSH to a file that does}"; T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
F="$R/source/ff15"; cp "$F/ff.c" "$F/ff.h" "$F/ffunicode.c" "$F/diskio.h" "$T/"   # the kernel's FatFs, with its sector record off and a small code page (this runs in 256 KB)
sed -e 's/^#define FF_CODE_PAGE.*/#define FF_CODE_PAGE\t437/' -e 's/^#define FF_USE_STRFUNC.*/#define FF_USE_STRFUNC\t0/' "$F/ffconf.h" > "$T/ffconf.h"
cat "$H/ff_more.c" >> "$T/ff.c"; cp "$H"/[!f]*.c "$H"/*.h "$H/fast.s" "$T/"; sed -i "s|\"../../source/|\"$R/source/|" "$T"/*.c "$T"/*.h
C="-mthumb -mthumb-interwork -mcpu=arm7tdmi -Os -fomit-frame-pointer -ffunction-sections -Wall -Wno-format -Wno-unused-function -Wno-misleading-indentation -DOMEGA_SECTJNL=0 -I$T -I$DEVKITPRO/libgba/include $CCDEFS"	# CCDEFS: extra compiler flags, optional
python3 "$H/texts.py" "$H/main.c"
# the tiny game that asks the EEPROM: code for 0x08000000, taken in as data
arm-none-eabi-gcc -mthumb -mthumb-interwork -mcpu=arm7tdmi -Os -fomit-frame-pointer -Wall -ffreestanding -nostdlib -Wl,-Ttext=0x08000000 -Wl,-e,_start "$H/game/eeprom.c" -lgcc -o "$T/eegame.elf"
arm-none-eabi-objcopy -O binary "$T/eegame.elf" "$T/eegame.bin"; truncate -s %512 "$T/eegame.bin"; cp "$H/game/eeprom.h" "$T/"
printf '\t.section .rodata\n\t.align 2\n\t.global ee_game\nee_game:\t.incbin "eegame.bin"\n\t.global ee_game_end\nee_game_end:\n' > "$T/eegame.s"
cd "$T"; 
for f in main measure sleep card disk ff ffunicode; do arm-none-eabi-gcc $C -c $f.c -o $f.o; done; arm-none-eabi-as -mcpu=arm7tdmi -mthumb-interwork fast.s -o fast.o; arm-none-eabi-as -mcpu=arm7tdmi eegame.s -o eegame.o
arm-none-eabi-gcc -mthumb -mthumb-interwork -specs=gba_mb.specs -Wl,--gc-sections -Wl,-Map,cc.map main.o measure.o sleep.o fast.o eegame.o card.o disk.o ff.o ffunicode.o -L"$DEVKITPRO/libgba/lib" -lgba -o cc.elf
arm-none-eabi-objcopy -O binary cc.elf program.bin; truncate -s %16 program.bin
arm-none-eabi-gcc -nostdlib -Wl,-Ttext=0 -Wa,--defsym,PROGRAM_BYTES=$(stat -c %s program.bin) -x assembler "$H/start.s" -o start.elf; arm-none-eabi-objcopy -O binary start.elf start.bin; [ "$(stat -c %s start.bin)" = 512 ]
cat start.bin program.bin > cc.gba; gbafix cc.gba -tCARDCHECK -cCCHK -mEZ > /dev/null
# no code that could harm a card may be in here: no erase (80 ... 30 / 10), no program (A0), no buffer write (25 / 29), no FPGA flash (0x09680000)
arm-none-eabi-nm main.o measure.o sleep.o fast.o card.o disk.o ff.o ffunicode.o | awk 'NF==3&&$2~/[tT]/{print $3}' | sort -u > ours.txt; python3 "$H/harmless.py" cc.elf ours.txt eegame.elf
END=$(arm-none-eabi-nm cc.elf | awk '$3=="__end__"||$3=="__sbss_end__"{print $1}' | sort | tail -1); mkdir -p "$(dirname "$O")"; cp cc.gba "$O"; cp cc.map "${O%.gba}.map"; cp cc.elf "${O%.gba}.elf"
echo "$(basename "$O"): $(stat -c %s "$O") bytes, console memory used up to 0x$END of 0x02040000 ($((0x02040000 - 0x$END)) free), sha1 $(sha1sum < "$O" | cut -c1-40)"
