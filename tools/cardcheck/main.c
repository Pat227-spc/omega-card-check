/* Card check for EZ-Flash Omega cards. Starts like a game from any kernel, moves into the console's memory, switches the card to its menu mode
   and looks at every part of it: which card it is, what could be wrong, what that means for the player and what to do.
   What it writes: /CARDCHECK.TXT (the report) and, for the SD test, /CARDCHK.TMP, which it removes again; patterns in memory that forgets when the
   power goes; the save memory only when nothing is in it. It never writes a flash chip: the code for that is not in here. */
#include "card.h"
#include "ff.h"
#include "../../source/asc126_old.h"
#ifdef NOR_TIMES
#define VERSION "1.6N"	/* optional build: it also times the game chip (nor_times.c) */
#else
#define VERSION "1.6"
#endif
#include "ui.h"
FATFS fs; FIL fil; u16 first_waitcnt;
static char report[28000] __attribute__((section(".sbss"))); static u32 report_n;

/* ---- screen ---- */
static void CARD_FAST box(u32 x, u32 y, u32 w, u32 h, u16 c)
{
	u32 i, j; vu16 *v = (vu16 *)0x06000000 + y * 240 + x;
	for(j = 0; j < h; j++, v += 240) for(i = 0; i < w; i++) v[i] = c;
}
static void CARD_FAST text(const char *s, u32 x, u32 y, u16 c)
{
	u32 i, b; vu16 *v;
	for(; *s && x < 235; s++, x += 6)
		for(i = 0, v = (vu16 *)0x06000000 + y * 240 + x; i < 12; i++, v += 240)
			for(b = 0; b < 6; b++) if(ASC_DATA_OLD[(u8)*s * 12 + i] & (0x80 >> b)) v[b] = c;
}
void text_at(const char *s, u32 x, u32 y, u16 c) { text(s, x, y, c); }
static void CARD_FAST large(const char *s, u32 x, u32 y, u16 c)
{
	u32 i, b; vu16 *v;
	for(; *s && x < 230; s++, x += 12)
		for(i = 0; i < 24; i++) for(b = 0, v = (vu16 *)0x06000000 + (y + i) * 240 + x; b < 12; b++) if(ASC_DATA_OLD[(u8)*s * 12 + i / 2] & (0x80 >> (b / 2))) v[b] = c;
}
/* tick, "!", cross, line: 9 x 9 dots */
static const u16 symbol[4][9] = { { 0x001, 0x003, 0x006, 0x00C, 0x118, 0x1B0, 0x0E0, 0x040, 0 }, { 0x038, 0x038, 0x038, 0x038, 0x010, 0x010, 0, 0x038, 0x038 }, { 0x101, 0x183, 0x0C6, 0x06C, 0x038, 0x06C, 0x0C6, 0x183, 0x101 }, { 0, 0, 0, 0, 0x0FE, 0, 0, 0, 0 } };
static const u16 symbol_colour[4] = { BLUE, ORANGE, RED, GREY };
static void sign(int kind, u32 x, u32 y)
{
	u32 i, b; vu16 *v = (vu16 *)0x06000000 + y * 240 + x;
	for(i = 0; i < 9; i++, v += 240) for(b = 0; b < 9; b++) if(symbol[kind][i] & (0x100 >> b)) v[b] = symbol_colour[kind];
}
#define COLUMN 56
u32 pair(const char *name, const char *value, u32 y, u16 c) { text(name, 8, y, BLUE); text(value, COLUMN, y, c); return y + 14; }	/* "Why     Dirty contacts" */
void head(const char *t) { box(0, 0, 240, 160, DARK); box(0, 0, 240, 16, BAR); text(t, 6, 2, WHITE); }
static u16 key(void) { u16 k; do { VBlankIntrWait(); scanKeys(); k = keysDown(); } while(!k); return k; }
void say(const char *f, ...)
{
	va_list a; int n;
	if(report_n > sizeof report - 200) return;
	va_start(a, f); n = vsniprintf(report + report_n, 198, f, a); va_end(a);
	report_n += n < 198 ? n : 197; report[report_n++] = '\r'; report[report_n++] = '\n'; report[report_n] = 0;
}

/* ---- findings. Each one says what it means for the player: what he may see, what is still safe, why it could be, how sure that is, what to do.
   Causes: EZ-Flash's repair guide and owners' reports ---- */
enum { F_NONE, F_FIRMWARE, F_LOADER, F_CHIP_220C, F_KERNEL_CHIP, F_GAME_CHIP, F_PSRAM, F_PSRAM_MOVE, F_PSRAM_ALL, F_PSRAM_FAST, F_PSRAM_ONCE, F_COPY, F_SAVE, F_STATE, F_SD_NONE, F_SD_READ, F_SD_UNSTABLE,
	F_SD_WRITE, F_SD_FULL, F_SD_FAKE, F_SD_FORMAT, F_SD_SPOT, F_SD_SLOW, F_SD_PAUSE, F_SD_LAYOUT, F_SD_BIG, F_SD_DIRTY, F_PIECES, F_GAMES, F_KIND, F_ZIP, F_SAVES, F_CLOCK_STOP, F_CLOCK_JUMP, F_CLOCK_DATE, F_CLOCK_UNSET, F_NOR, F_LIGHT, F_RUMBLE, F_BATTERY, F_SLEEP, F_COUNT };	/* new ones at the end: the report's H lines count on the order */
enum { LOOK = 1, BAD = 2 };
enum { MAYBE, AGAIN, FACT_ };	/* AGAIN: a fault that can come and go: another run makes it surer. MAYBE: the cause is a guess, but another run would say the same. FACT_: read from the card or a file */
#define SAVES "your saves"
#define ON_SD "games and saves on the SD"
static const struct { u8 level, sure; const char *title, *see[2], *safe, *why[2], *fix[4]; } finding[F_COUNT] = {
 [F_FIRMWARE] = { LOOK, FACT_, "Your Omega needs an update", { "Some games may freeze until then." }, ON_SD, { "it was never updated" }, { "Get the newest kernel from EZ-Flash", "Follow the instructions with it", "Don't turn it off while it updates" } },
 [F_LOADER] = { BAD, MAYBE, "The Omega's startup is damaged", { "It works now, but it may not start", "again after you turn it off." }, ON_SD, { "could be an update that went", "wrong" }, { "Keep it on for now, if you can", "Take a photo of this screen", "Ask EZ-Flash how to restore it" } },
 [F_CHIP_220C] = { LOOK, FACT_, "This Omega can't be updated", { "Updating stops with \"Bad NOR ID\"." }, "everything else", { "EZ-Flash's loader does not", "know its chip (220C)" }, { "You can keep playing with it", "Don't try to update it again", "Ask the seller or EZ-Flash for help" } },
 [F_KERNEL_CHIP] = { BAD, AGAIN, "The Omega's kernel has read errors", { "The Omega's menu may freeze." }, ON_SD, { "could be dirty contacts, or", "a loose chip (S71)" }, { "Clean the Omega's gold contacts", "Run this check again", "Don't update it until this is gone", "Still there? It needs a repair" } },
 [F_GAME_CHIP] = { BAD, AGAIN, "Omega storage is not working", { "Installed games won't start." }, SAVES, { "could be a loose or broken", "chip (S98)" }, { "Clean the Omega's gold contacts", "Run this check again", "Still there? It needs a repair", "Until then, play from the SD card" } },
 [F_PSRAM] = { BAD, AGAIN, "Omega RAM has bad spots", { "Games from the SD card run in it, so", "they may freeze." }, "saves, installed games", { "could be dirty contacts, or", "a loose chip (S98)" }, { "Clean the Omega's gold contacts", "Charge the GBA, or use new AAs", "Run this check again", "Still there? It needs a repair" } },
 [F_PSRAM_MOVE] = { BAD, AGAIN, "Omega RAM has random errors", { "Games from the SD card run in it, so", "they may freeze." }, "saves, installed games", { "could be dirty contacts, a low", "battery or a loose chip" }, { "Clean the Omega's gold contacts", "Charge the GBA, or use new AAs", "Run this check again", "Still there? It needs a repair" } },
 [F_PSRAM_ALL] = { BAD, AGAIN, "Omega RAM is not working", { "Games from the SD card run in it.", "They only show a white screen." }, "saves, installed games", { "could be a loose or broken", "chip (S98)" }, { "Clean the Omega's gold contacts", "Run this check again", "Still there? It needs a repair", "Until then, play installed games" } },
 [F_PSRAM_FAST] = { BAD, AGAIN, "Omega RAM fails at full speed", { "Games from the SD card run in it, so", "they may freeze." }, "saves, installed games", { "could be a low battery in the", "console, or a weak joint" }, { "Charge the GBA, or use new AAs", "Clean the Omega's gold contacts", "Run this check again", "Still there? It needs a repair" } },
 [F_PSRAM_ONCE] = { LOOK, AGAIN, "Omega RAM had one error", { "A game may freeze once in a while.", "It could also be nothing." }, SAVES, { "could be a low battery in the", "console, or dirty contacts" }, { "Charge the GBA, or use new AAs", "Clean the Omega's gold contacts", "Check again in a few days" } },
 [F_COPY] = { BAD, AGAIN, "Games load with errors", { "Games may freeze, or the screen", "stays white." }, 0, { "could be the SD card, or the", "game chip (S98)" }, { "Try another SD card", "Run this check again", "Still there? It needs a repair" } },
 [F_SAVE] = { BAD, AGAIN, "The Omega may lose your saves", { "Your save can get damaged while you", "play." }, 0, { "could be dirty contacts, or", "a broken chip for the save" }, { "Copy your saves to a computer now", "Clean the Omega's gold contacts", "Run this check again", "Still there? It needs a repair" } },
 [F_STATE] = { BAD, AGAIN, "Save states are not safe", { "Loading a save state may freeze", "the game." }, "normal saves, all games", { "could be a weak chip (S71)" }, { "Save inside the game instead", "A repair can fix it (chip S71)" } },
 [F_SD_NONE] = { BAD, AGAIN, "The SD card doesn't answer", { "The game list stays empty." }, 0, { "could be loose, dirty", "contacts, or broken" }, { "Take the SD card out and back in", "Try it in a computer or phone", "Not there either? Use another one" } },
 [F_SD_FORMAT] = { BAD, FACT_, "The SD card has the wrong format", { "The Omega can't read it, so the", "game list stays empty." }, 0, { "it needs FAT32 or exFAT" }, { "Copy your files to a computer", "Format it: FAT32, 32 KB clusters", "Copy your files back" } },
 [F_SD_SPOT] = { BAD, AGAIN, "The SD card has bad spots", { "Games may freeze, and saves may be", "lost. It is probably worn out." }, 0, { "could be worn out: always the", "same places fail" }, { "Copy your files to a computer now", "Use a new SD card" } },
 [F_SD_SLOW] = { LOOK, AGAIN, "The SD card is slow", { "Games take long to load." }, ON_SD, { "could be old or cheap, or not", "formatted well" }, { "It works, you can keep using it", "For faster loading, try another", " SD card" } },
 [F_SD_PAUSE] = { LOOK, AGAIN, "The SD card stops now and then", { "Saving may fail. It may be worn out", "or a fake." }, 0, { "could be worn, or a fake" }, { "Copy your files to a computer now", "Use another SD card" } },
 [F_SD_LAYOUT] = { LOOK, FACT_, "The SD card could be faster", { "Games take a bit longer to load." }, ON_SD, { "small blocks, or an odd start" }, { "You can leave it as it is", "Or copy your files to a computer,", " format it (FAT32, 32 KB clusters)", " and copy them back" } },
 [F_SD_BIG] = { LOOK, FACT_, "The SD card is very big", { "EZ-Flash only promises that up to", "128 GB works. Yours may be fine." }, 0, { "EZ-Flash names up to 128 GB" }, { "Do your games work? Leave it", "If not, try 128 GB or smaller" } },
 [F_PIECES] = { LOOK, FACT_, "Some games are in too many pieces", { "They won't start. Their files are", "scattered all over the SD card." }, "saves and other games", { "the Omega loads a game from 62", "pieces at most" }, { "Open CARDCHECK.TXT for the names", "Copy those games to a computer", "Delete them from the SD card", "Copy them back" } },
 [F_SD_READ] = { BAD, AGAIN, "The SD card has read errors", { "Games may freeze or be missing." }, 0, { "could be dirty contacts, or", "a bad SD card" }, { "Copy your files to a computer now", "Clean the SD card's contacts", "Run this check again", "Still there? Use another SD card" } },
 [F_SD_UNSTABLE] = { BAD, AGAIN, "The SD card gives wrong data", { "Games may freeze or look wrong." }, 0, { "could be dirty contacts, or", "a bad SD card" }, { "Copy your files to a computer now", "Clean the SD card's contacts", "Run this check again", "Still there? Use another SD card" } },
 [F_SD_WRITE] = { BAD, AGAIN, "The SD card can't be written to", { "New saves are not kept." }, 0, { "could be its lock switch, a", "full card, or worn out" }, { "Slide its lock switch to unlocked", "Make sure it isn't full", "Run this check again", "Still there? Use another SD card" } },
 [F_SD_FULL] = { LOOK, FACT_, "The SD card is almost full", { "There is no room for new saves." }, 0, { "saves need free space" }, { "Delete games you don't play" } },
 [F_SD_FAKE] = { BAD, AGAIN, "The SD card is smaller than it says", { "It is probably a fake. New files", "overwrite your old ones." }, 0, { "could be a fake SD card" }, { "Don't put anything more on it", "Copy your files to a computer now", "Use another SD card", "To be sure: H2testw on a computer" } },
 [F_SD_DIRTY] = { LOOK, FACT_, "The SD card needs a quick repair", { "It was pulled out or turned off too", "early. Some files may be missing." }, 0, { "pulled out or switched off", "while writing" }, { "Put it in a Windows computer", "Copy your saves off it", "Right-click it: Properties, Tools", "Click Check, then repair it" } },
 [F_GAMES] = { LOOK, MAYBE, "Some game files are damaged", { "These games won't start." }, "saves and other games", { "could be a bad copy, or still", "zipped" }, { "Open CARDCHECK.TXT for the names", "Unzip them if they are zipped", "Copy those games again" } },
 [F_KIND] = { LOOK, FACT_, "Some NES games won't start", { "The Omega can't open their type of", "file (UNIF)." }, "saves and other games", { "they are UNIF files, the Omega", "needs iNES files" }, { "Open CARDCHECK.TXT for the names", "Replace them with iNES (.nes) files" } },
 [F_ZIP] = { LOOK, FACT_, "Some games are still zipped", { "The Omega can't open .zip files." }, "saves and other games", { "the kernel can't open a .zip" }, { "Unzip them on a computer", "Copy the unzipped games back" } },
 [F_SAVES] = { LOOK, MAYBE, "Some save files are damaged", { "These games may start from the", "beginning." }, "your other saves", { "could be switched off while", "saving, or a bad SD card" }, { "Open CARDCHECK.TXT for the names", "Look for an older copy (.bak)", "From now on: save, go back to the", " Omega's menu, then turn it off" } },
 [F_CLOCK_STOP] = { BAD, AGAIN, "The clock has stopped", { "Games with a clock, like Pokemon,", "show the wrong time." }, ON_SD, { "could be the clock's battery", "or a broken clock part" }, { "Replace the clock battery", "Run this check again", "Still there? It needs a repair" } },
 [F_CLOCK_JUMP] = { BAD, AGAIN, "The clock skips time", { "Games with a clock, like Pokemon,", "show the wrong time." }, ON_SD, { "could be a broken clock part" }, { "You can still play everything", "To fix it, it needs a repair" } },
 [F_CLOCK_DATE] = { LOOK, MAYBE, "The clock has a wrong date", { "Games with a clock, like Pokemon,", "show the wrong time." }, ON_SD, { "never set, or could be an", "empty clock battery" }, { "Go to the Omega page of the menu", "Choose \"Set the clock\"", "Wrong again later? Replace the", " clock battery" } },
 [F_CLOCK_UNSET] = { LOOK, FACT_, "The clock was never set", { "Games with a clock, like Pokemon,", "show the wrong time." }, ON_SD, { "it still counts from 2000" }, { "Go to the Omega page of the menu", "Choose \"Set the clock\"" } },
 [F_LIGHT] = { LOOK, FACT_, "The light is not working", { "Only the light. Games work normally." }, 0, { "could be a broken light" }, { "You can leave it, or get it repaired" } },
 [F_RUMBLE] = { LOOK, FACT_, "Rumble is not working", { "Some Omegas have no rumble part." }, 0, { "could be a broken motor, or", "this one has none" }, { "You can leave it, or get it repaired" } },
 [F_BATTERY] = { LOOK, MAYBE, "Clock battery likely empty", { "Games with a clock, like Pokemon,", "show the wrong time." }, SAVES, { "the clock started over at 2000", "when you switched on" }, { "To retest: set the clock, turn it", " off, wait a minute, check again", "Same message? Replace the battery" } },
 [F_SLEEP] = { LOOK, AGAIN, "Omega RAM forgets in sleep", { "A game may go white or freeze when", "the console wakes up from sleep." }, SAVES, { "the RAM isn't refreshed", "while the console sleeps" }, { "Save before you use sleep", "Installed games aren't affected" } },
 [F_NOR] = { BAD, AGAIN, "Omega storage has read errors", { "Installed games may freeze." }, SAVES, { "could be dirty contacts, or", "a loose chip (S98)" }, { "Clean the Omega's gold contacts", "Run this check again", "Still there? It needs a repair", "Until then, play from the SD card" } },
};
static u8 found[F_COUNT]; static char detail[F_COUNT][40];
static void find(int f, const char *fmt, ...)
{
	va_list a;
	if(found[f]) return;
	found[f] = 1; va_start(a, fmt); vsniprintf(detail[f], sizeof detail[f], fmt, a); va_end(a);
	say("  FOUND: %s (%s)", finding[f].title, detail[f]);
}

/* ---- one line per test, with a bar while it runs ---- */
static u32 row, test_at; u32 limit; static int save_ok;
void test(const char *name)
{
	if(row == 8) { row = 0; box(0, 16, 240, 144, DARK); }
	text(name, 22, 22 + row * 15, WHITE); say("%s", name); test_at = ticks(); limit = test_at + 60 * 65536;
}
static u32 began;	/* 1/65536 s: when the whole run and when this test must end */
int time_up(void) { return (int)(ticks() - limit) >= 0; }
int bar(u32 done, u32 all)	/* 1: (B) is held, stop */
{
	u32 w = all ? done * 60 / all : 0, t = (ticks() - began) >> 16; static u32 shown; static char s[12];
	if(t != shown) { shown = t; box(196, 2, 40, 12, BAR); siprintf(s, "%lu:%02lu", t / 60, t % 60); text(s, 208, 2, WHITE); }
	box(172, 27 + row * 15, 60, 3, BAR); box(172, 27 + row * 15, w > 60 ? 60 : w, 3, BLUE);
	scanKeys();
	return (keysHeld() & KEY_B) != 0;
}
void end(int level, const char *f, ...)
{
	char s[40]; va_list a; u32 at = test_at; static const char *const word[4] = { "fine", "look", "BAD", "-" };
	va_start(a, f); vsniprintf(s, sizeof s, f, a); va_end(a);
	box(0, 22 + row * 15, 20, 14, DARK); box(165, 22 + row * 15, 75, 14, DARK); sign(level, 7, 24 + row * 15);
	if(s[0]) text(s, 232 - 6 * strlen(s), 22 + row * 15, GREY);
	at = (ticks() - at) / 6554; say("  -> %s%s%s, %lu.%lu s", word[level], s[0] ? ", " : "", s, at / 10, at % 10); row++;
}

/* ---- the tests ---- */
static u32 newest(int kind) { return kind == CARD_DE_B ? 7 : kind == CARD_DE_A ? 5 : kind == CARD_DE_BLUE ? 3 : kind == CARD_OMEGA ? 9 : 0; }
static void t_card(void)
{
	u32 fw = Card_Firmware(facts.fpga);
	test("Omega");
	say("  %s%s", card.sure ? "" : "likely: ", Card_Name(card.kind));
	say("  kernel file: %s", *Card_KernelFile(card.kind) ? Card_KernelFile(card.kind) : "?");
	say("  kernel chip %04X, game chip %04X, firmware word %04X, loader asks for %s", facts.kernel_id, facts.game_id, facts.fpga,
	    facts.loader == LOADER_DE ? "ezkernelnew.bin" : facts.loader == LOADER_BLUE ? "ezbluekernel.bin" : facts.loader == LOADER_OMEGA ? "ezkernel.bin" : "(no name found)");
	if(facts.kernel_id == CARD_ID_GL064U) find(F_CHIP_220C, "chip %04X", facts.kernel_id);
	if(facts.game_id != CARD_ID_S98) find(F_GAME_CHIP, "answers %04X, not 223D", facts.game_id);
	end(found[F_GAME_CHIP] ? 2 : found[F_CHIP_220C] ? 1 : 0, "");
	test("Firmware");
	if(newest(card.kind) && fw < newest(card.kind)) { find(F_FIRMWARE, "%lu, newest known is %lu", fw, newest(card.kind)); end(1, "V%lu", fw); }
	else end(0, "V%lu", fw);
}
static void t_loader(void)
{
	u32 i, sum = 0, again = 0, blank = 1;
	test("Boot loader");
	if(menu_page != 0x8002) { end(3, ""); return; }
	loader_copy(0, work, 0x4000);
	for(i = 0; i < 0x4000; i++) { sum = sum * 33 + work[i]; if(work[i] != work[0]) blank = 0; }
	loader_copy(0, work, 0x4000);
	for(i = 0; i < 0x4000; i++) again = again * 33 + work[i];
	say("  sum %08lX, then %08lX", sum, again);
	if(blank || work[3] != 0xEA) { find(F_LOADER, "%s", blank ? "it is empty" : "no start code"); end(2, ""); }
	else if(sum != again) { find(F_KERNEL_CHIP, "in the boot loader"); end(2, ""); }
	else end(0, "");
}
static void t_kernel_chip(void)
{
	u32 k, a = 0, b = 0, n = 0x200000;
	test("Omega kernel reading");
	for(k = 0; k < 32; k++) { a = sum_rom((vu32 *)(0x08000000 + k * (n / 32)), n / 128, a); bar(k, 64); }
	for(k = 0; k < 32; k++) { b = sum_rom((vu32 *)(0x08000000 + k * (n / 32)), n / 128, b); bar(32 + k, 64); }
	say("  2 MB: sum %08lX, then %08lX", a, b);
	if(a != b) { find(F_KERNEL_CHIP, "two readings of 2 MB"); end(2, ""); } else end(0, "");
}
static int psram_ok = -1;	/* -1 not tested */
static void bits(char *s, u32 b)
{
	u32 i, m = (b | (b >> 16)) & 0xFFFF; s[0] = 0;
	for(i = 0; i < 16; i++) if(m & (1u << i)) { if(strlen(s) > 24) { strcat(s, ".."); return; } siprintf(s + strlen(s), "%sD%lu", s[0] ? " " : "", i); }
}
static int long_mem;
/* Something wrong in the game memory: is it always the same place, or did it happen once? Then two more rounds follow at once, and every wrong place goes into
   the report. */
static struct { u32 rounds, fails, logged, same, kept, misread, menu, worst, bits, line, picks, pick[4], all; } mem;	/* worst: wrong words in the worst round; pick: places for the next run to compare; all: in at_all */
static struct spot spot1[SPOTS], spot2[SPOTS]; static u32 at_all[SPOTS * 4], mem_start; u32 mem_step, mem_all;
static int mem_bar(void) { return long_mem ? bar((ticks() - mem_start) >> 16, 128) : bar(mem_step++, mem_all); }
int mem_write(u32 seed, u32 step)	/* 0: (B) is held. The whole 32 MB, menu mode */
{
	u32 p, k;
	for(p = 0; p < 4; p++) { psram_page(p * 0x1000); for(k = 0; k < 8; k++) { mem_fill((vu32 *)(PSRAM_WIN + k * 0x100000), 0x40000, seed + (p * 0x200000 + k * 0x40000) * step, step); if(mem_bar()) return 0; } }
	psram_page(0); return 1;
}
static int mem_menu(struct bad *b, u32 seed, u32 step)
{
	u32 p, k;
	for(p = 0; p < 4; p++)
	{
		psram_page(p * 0x1000);
		for(k = 0; k < 8; k++) { mem_check((vu32 *)(PSRAM_WIN + k * 0x100000), 0x40000, seed + (p * 0x200000 + k * 0x40000) * step, step, b, p * 0x800000 + k * 0x100000); if(mem_bar()) return 0; if(b->count > 0x80000) return 1; }	/* more than half a megaword wrong: no need to look at every single one */
	}
	psram_page(0); return 1;
}
void mem_game(struct bad *g, u32 seed, u32 step)	/* the same memory as a game sees it: other address, and the speed most games use */
{
	u16 w = REG_WAITCNT; u32 k;
	rom_page(PAGE_GAME); REG_WAITCNT = 0x4317;
	for(k = 0; k < 32 && g->count <= 0x80000; k++) { mem_check((vu32 *)(0x08000000 + k * 0x100000), 0x40000, seed + k * 0x40000 * step, step, g, k * 0x100000); (void)mem_bar(); }
	REG_WAITCNT = w; rom_page(menu_page);
}
void mem_drain(u32 seconds)	/* what games do all the time: long copies out of their memory. The memory gets no pause then to refresh itself */
{
	static vu16 sink; u32 k, end = ticks() + seconds * 65536; u16 w = REG_WAITCNT;
	rom_page(PAGE_GAME); REG_WAITCNT = 0x4317;
	for(k = 0; (int)(ticks() - end) < 0; k++) DMA_Copy(3, (void *)(0x08000000 + (k & 255) * 0x20000), (void *)&sink, DMA16 | DMA_DST_FIXED | 0xFFF0);
	REG_WAITCNT = w; rom_page(menu_page);
}
static void mem_places(const struct bad *x, int now)	/* now: the memory still holds what was read. Is it wrong in there, or was it only read wrong? */
{
	u32 i, slow = 0, menu = 0; u16 w = REG_WAITCNT;
	for(i = 0; i < x->count && i < SPOTS; i++)
	{
		const struct spot *s = &x->log[i];
		if(now)
		{
			rom_page(PAGE_GAME); REG_WAITCNT = 0; slow = *(vu32 *)(0x08000000 + s->at); REG_WAITCNT = w; rom_page(menu_page);
			psram_page((s->at >> 23) * 0x1000); menu = *(vu32 *)(PSRAM_WIN + (s->at & 0x7FFFFF)); psram_page(0);
			if(menu == s->want) mem.misread++; else mem.kept++;
		}
		if(i < 24) { if(now) say("  place %07lX: wrote %08lX, read %08lX; slowly %08lX, in menu mode %08lX", s->at, s->want, s->got, slow, menu); else say("  place %07lX: wrote %08lX, read %08lX", s->at, s->want, s->got); }
	}
}
/* the same place: within 1 KB. A weak row of cells loses only the bits that were 1 (or 0), so with other data the next cell of that row is the wrong one */
#define NEAR(a, b) ((a) >> 10 == (b) >> 10)
/* A line of the chip: the same data line at the same low address bits, in one row after the other, and the wrong value stays wrong when it is read again. Dirt or
   a weak battery hit any place; this is the chip itself. Up to 24 lines are counted */
#define LINE(a) ((a) & 0x7FC)
static struct { u16 low; u8 bit; u32 n; } line[24]; static u32 lines, line_all;
static void mem_lines(const struct bad *x)	/* one round's places: count their lines, and keep them. Every round has its own fixed data, so in the next run the same weak cells fail again */
{
	u32 i, k, b, n = x->count < SPOTS ? x->count : SPOTS;
	if(x->count > mem.worst) mem.worst = x->count;
	mem.bits |= x->bits; if(n && mem.picks < 4) mem.pick[mem.picks++] = x->log[n / 2].at;
	for(i = 0; i < n && mem.all < SPOTS * 4; i++) at_all[mem.all++] = x->log[i].at;
	for(i = 0; i < x->count && i < SPOTS; i++)
	{
		u32 d = x->log[i].want ^ x->log[i].got; if(!d) continue;
		for(b = 0; !(d >> b & 1); b++) ;
		line_all++; for(k = 0; k < lines; k++) if(line[k].low == LINE(x->log[i].at) && line[k].bit == b) { line[k].n++; break; }
		if(k == lines && lines < 24) { line[k].low = LINE(x->log[i].at); line[k].bit = b; line[k].n = 1; lines++; }
	}
}
static u32 mem_in_lines(void) { u32 k, n = 0; for(k = 0; k < lines; k++) if(line[k].n > 2) n += line[k].n; return line_all > 5 && n * 4 >= line_all * 3 && mem.kept > mem.misread; }	/* three of four places lie in a line with two more */
static u32 mem_same(const struct bad *x)	/* how many of its places were wrong the first time too? */
{
	u32 i, k, n = 0;
	for(i = 0; i < x->count && i < SPOTS; i++) for(k = 0; k < mem.logged; k++) if(NEAR(x->log[i].at, spot1[k].at)) { n++; break; }
	return n;
}
static void t_psram(void)
{
	struct bad b = { 0 }, g = { 0 }, c, d; u32 pass, round = 0, seed = 0, step = 0, n; char s[40];
	test(long_mem ? "Omega RAM, long" : "Omega RAM 32 MB"); mem_start = ticks(); limit = mem_start + (long_mem ? 100 : 60) * 65536; mem_step = 0; mem_all = 160;
	memset(&mem, 0, sizeof mem); lines = line_all = 0; b.log = spot1; g.log = spot2;
	do
	{
		for(pass = 0; pass < 2 && b.count <= 0x80000; pass++)	/* the second pattern is the first one turned round: every bit is tested as 0 and as 1 */
		{
			seed = 0x5A5A3C3Cu + round * 0x1234567u; step = STEP + round * 0x2468ACEu; if(pass) { seed = ~seed; step = 0u - step; }
			if(!mem_write(seed, step) || !mem_menu(&b, seed, step)) goto stop;
		}
		psram_page(0); if(b.count <= 0x80000) mem_game(&g, seed, step);
		round++;
	} while(long_mem && !b.count && !g.count && !time_up());
	bits(s, b.bits | g.bits);
	say("  %lu round(s). Menu mode: %lu wrong words, %lu of them right when read again, first at %07lX, lines %s", round, b.count, b.moving, b.first, b.count ? s : "-");
	if(b.count <= 0x80000) say("  game mode, fast: %lu wrong words, %lu right when read again, first at %07lX, lines %s", g.count, g.moving, g.first, g.count ? s : "-");
	psram_ok = !b.count && !g.count; n = b.count + g.count;
	if(n && b.count <= 0x80000 && g.count <= 0x80000)
	{
		say("  bits that read 0 for 1: %08lX, 1 for 0: %08lX", b.low | g.low, b.high | g.high);
		if(b.count) { mem_places(&b, 0); mem_lines(&b); }
		if(g.count) { mem_places(&g, 1); mem_lines(&g); if(!b.count) memcpy(spot1, spot2, sizeof spot1); }
		mem.logged = b.count ? b.count : g.count; if(mem.logged > SPOTS) mem.logged = SPOTS; mem.rounds = 3; mem.fails = 1; mem.menu = b.count;
		end(1, "once more"); mem_step = 0; mem_all = 192; test("Omega RAM once more");
		for(pass = 0; pass < 2; pass++)	/* two rounds more. The last one with long copies before it, as games do them */
		{
			u32 same;
			memset(&c, 0, sizeof c); memset(&d, 0, sizeof d); c.log = d.log = spot2; seed = pass ? ~0x3C3C5A5Au : 0x3C3C5A5Au; step = pass ? 0u - STEP : STEP;
			if(!mem_write(seed, step)) goto stop;
			if(pass) mem_drain(2);
			mem_game(&c, seed, step); same = mem_same(&c); if(c.count) { mem_places(&c, 1); mem_lines(&c); } n = c.count < SPOTS ? c.count : SPOTS;
			if(!mem_menu(&d, seed, step)) goto stop;
			if(!c.count && d.count) { same = mem_same(&d); mem_places(&d, 1); mem_lines(&d); n = d.count < SPOTS ? d.count : SPOTS; }
			if(c.count && d.count > c.count) { if(d.count > mem.worst) mem.worst = d.count; mem.bits |= d.bits; }
			psram_page(0); mem.menu += d.count; if(c.count || d.count) mem.fails++; mem.same += same && same * 2 >= n;	/* one near miss among many is chance */
			say("  round %lu%s: game mode %lu wrong, menu mode %lu wrong, %lu of %lu places as in round 1", pass + 2, pass ? ", after 2 seconds of long copies" : "", c.count, d.count, same, n);
		}
		if((mem.line = mem_in_lines()) != 0) { char l[64]; u32 k, o = 0; for(k = 0; k < lines && k < 4; k++) o += siprintf(l + o, " %03X/D%u:%lu", line[k].low, line[k].bit, line[k].n); say("  %lu of the chip's lines are weak:%s%s", lines, l, lines > 4 ? " .." : ""); }
	}
	n = b.count + g.count; if(mem.worst && n <= 0x80000) { n = mem.worst; bits(s, mem.bits); }
	if(b.count > 0x80000) { find(F_PSRAM_ALL, "more than %lu words wrong", n); end(2, ""); }
	else if(g.count > 0x80000) { find(F_PSRAM_FAST, "more than %lu wrong, %s", n, s); end(2, ""); }
	else if(!n) end(0, "");
	else if(mem.line) { find(F_PSRAM, "%lu wrong, %s", n, s); end(2, ""); }
	else if(mem.fails == 1) { find(F_PSRAM_ONCE, "%lu wrong, %s", n, s); end(1, ""); }
	else if(!mem.menu && !mem.kept) { find(F_PSRAM_FAST, "%lu wrong, %s", n, s); end(2, ""); }
	else if(mem.same) { find(F_PSRAM, "%lu wrong, %s", n, s); end(2, ""); }
	else { find(F_PSRAM_MOVE, "%lu wrong, %s", n, s); end(2, ""); }
	return;
stop:
	psram_page(0); say("  stopped"); end(3, "stopped");
}
u8 save_was[0x8000] __attribute__((section(".sbss")));
static void t_save(void)
{
	u32 half, k, i, r, wrong = 0, wrote = 0, unstable = 0;
	test("Omega save file 128 KB");
	for(half = 0; half < 2; half++)
		for(k = 0; k < 2; k++)
		{
			vu8 *at = (vu8 *)(SAVE_WIN + k * 0x8000); u32 same = 1;
			save_page(half * 0x10); bytes_get(at, save_was, 0x8000);
			for(r = 0; r < 3; r++) { bytes_get(at, work, 0x8000); if(memcmp(work, save_was, 0x8000)) unstable++; }
			for(i = 1; i < 0x8000 && same; i++) same = save_was[i] == save_was[0];
			if(same && (save_was[0] == 0xFF || save_was[0] == 0))	/* empty: nobody's save. Only then it is written, and put back */
				for(r = 0; r < 2; r++)
				{
					for(i = 0; i < 0x8000; i++) work[i] = (u8)(i * 37 + (i >> 8) + half * 2 + k) ^ (r ? 0xFF : 0);
					bytes_put(at, work, 0x8000);
					for(i = 0; i < 0x8000; i++) if(at[i] != work[i]) wrong++;
					bytes_put(at, save_was, 0x8000); wrote++;
				}
			bar(half * 2 + k + 1, 4);
		}
	save_page(0);
	say("  %lu of 32 readings differ, %lu bytes wrong, %s", unstable, wrong, wrote ? "written and put back" : "a save is in it: only read");
	if(unstable || wrong) { find(F_SAVE, "%lu readings, %lu bytes wrong", unstable, wrong); end(2, ""); } else { save_ok = 1; end(0, wrote ? "" : "read only"); }
}
static void t_state(void)
{
	u32 p, i, r, wrong = 0; static const u8 zero[16]; u8 *base = work;	/* 32 KB + 64 */
	test("Omega save states");
	if(!save_pages_there()) { say("  this Omega has no memory of its own for them: not tested"); end(3, ""); return; }
	save_page(0xA0); bytes_put((vu8 *)(SAVE_WIN + 0xFFF0), zero, 16);	/* EZ-Flash's flag: the card would copy this memory to the SD card */
	for(r = 0; r < 2; r++)
	{
		for(i = 0; i < 0x8000 + 64; i++) base[i] = (u8)(i * 73 + (i >> 8) * 5) ^ (r ? 0xFF : 0);
		for(p = 0x20; p < 0xF0; p += 0x10) { save_page(p); for(i = 0; i < 2; i++) bytes_put((vu8 *)(SAVE_WIN + i * 0x8000), base + (p >> 4) * 2 + i, 0x8000); if(bar(r * 0x1A0 + p - 0x20, 0x340)) goto stop; }
		for(p = 0x20; p < 0xF0; p += 0x10) { save_page(p); for(i = 0; i < 2; i++) wrong += bytes_wrong((vu8 *)(SAVE_WIN + i * 0x8000), base + (p >> 4) * 2 + i, 0x8000); if(bar(r * 0x1A0 + 0xD0 + p - 0x20, 0x340)) goto stop; }
	}
stop:
	save_page(0xA0); bytes_put((vu8 *)(SAVE_WIN + 0xFFF0), zero, 16); save_page(0);
	say("  832 KB, %lu bytes wrong", wrong);
	if(wrong) { find(F_STATE, "%lu bytes wrong", wrong); end(2, ""); } else end(0, "");
}
int sd_ok;
/* everything known about the SD card, for its own page and the report */
static struct { char format[24], size[16], room[16], block[16], start[20], read[20], write[20], wait[16], errors[32], games[24], saves[24], real[24]; u8 any; } sdf;
static void fact(char *to, u32 size, const char *f, ...) { va_list a; va_start(a, f); vsniprintf(to, size, f, a); va_end(a); sdf.any = 1; }
#define FACT(field, ...) fact(sdf.field, sizeof sdf.field, __VA_ARGS__)
static const char *sd_raw(void)	/* no file system found: what is on it? */
{
	static char what[32]; u32 i, all = 1;
	if(sd_read(0, 1, work)) return 0;
	for(i = 1; i < 512; i++) if(work[i] != work[0]) all = 0;
	if(all) return "empty, never formatted";
	if(!memcmp(work + 3, "NTFS    ", 8)) return "NTFS (Windows disk)";
	if(work[510] == 0x55 && work[511] == 0xAA && work[450] == 0xEE) return "GPT (needs MBR)";
	if(work[510] == 0x55 && work[511] == 0xAA)
	{
		u8 t = work[450]; u32 at = work[454] | work[455] << 8 | work[456] << 16 | (u32)work[457] << 24;
		if(!sd_read(at, 1, work + 512) && !memcmp(work + 512 + 3, "NTFS    ", 8)) return "NTFS (Windows disk)";
		if(t == 0x83) return "Linux (ext)"; if(t == 0xAF) return "Mac (HFS+)";
		siprintf(what, "unknown, type %02X", t); return what;
	}
	return "unknown";
}
static void t_sd_find(void)
{
	FRESULT r; DWORD fc = 0; FATFS *f; u32 mb, fr, dirty = 0; const char *raw;
	test("SD card");
	sd_ok = 0; memset(&sdf, 0, sizeof sdf); sd_longest = 0; sd_retries = 0; r = f_mount(&fs, "", 1);
	if(r != FR_OK)
	{
		raw = sd_raw(); say("  mount: error %d, on the card: %s", r, raw ? raw : "no answer");
		if(!raw || r == FR_DISK_ERR || r == FR_NOT_READY) { find(F_SD_NONE, "error %d", r); FACT(format, "no answer"); }
		else { find(F_SD_FORMAT, "%s", raw); FACT(format, "%s", raw); }
		end(2, ""); return;
	}
	sd_ok = 1; f_unlink(TMP); f_unlink(STATE_TMP);	/* switched off in the middle of an earlier test */
	if(f_stat(SAVE_COPY, 0) == FR_OK) { f_unlink(SAVE_KEPT); if(f_rename(SAVE_COPY, SAVE_KEPT) == FR_OK) say("  a copy of a save from an earlier test is kept: %s", SAVE_KEPT); }
	f_getfree("", &fc, &f);
	mb = (u32)(((unsigned long long)(fs.n_fatent - 2) * fs.csize) >> 11); fr = (u32)(((unsigned long long)fc * fs.csize) >> 11);
	FACT(format, "%s", fs.fs_type == FS_EXFAT ? "exFAT" : fs.fs_type == FS_FAT32 ? "FAT32" : fs.fs_type == FS_FAT16 ? "FAT16" : "FAT12");
	FACT(size, mb > 1024 ? "%lu GB" : "%lu MB", mb > 1024 ? (mb + 512) / 1024 : mb); FACT(room, fr > 1024 ? "%lu GB" : "%lu MB", fr > 1024 ? fr / 1024 : fr);
	FACT(block, fs.csize > 1 ? "%u KB" : "512 bytes", fs.csize / 2); FACT(start, "sector %lu", (u32)fs.volbase);
	say("  %s, %lu MB, %lu MB free, blocks of %u sectors, starts at sector %lu, data at %lu", sdf.format, mb, fr, fs.csize, (u32)fs.volbase, (u32)fs.database);
	if(fs.fs_type == FS_FAT32 && !sd_read(fs.fatbase, 1, work)) dirty = (((u32 *)work)[1] >> 26 & 3) ^ 3;	/* 2: not taken out safely, 1: the computer met a bad place */
	if(fs.fs_type == FS_EXFAT && !sd_read(fs.volbase, 1, work)) dirty = (work[106] & 2) | (work[106] >> 2 & 1);
	if(dirty) find(F_SD_DIRTY, dirty & 1 ? "marked: bad places" : "marked: not removed safely");
	if(fr < 8) find(F_SD_FULL, "%lu MB free", fr);
	if(mb > 130 * 1024) find(F_SD_BIG, "%lu GB", (mb + 512) / 1024);
	if(mb > 2048 && ((fs.database & 7) || fs.csize < 16)) say("  layout: %s: only matters if this SD card is slow", (fs.database & 7) ? "odd start" : "small blocks");
	end(found[F_SD_FULL] || found[F_SD_BIG] || found[F_SD_DIRTY] ? 1 : 0, "%s %s", sdf.format, sdf.size);
}
/* reads places all over the card twice, spread evenly however early it ends. A place that fails is asked again: always the same one is a bad spot,
   changing ones point to contacts. Quick: 200 places of 4 KB. Long, for people without a computer: 32 KB each until 110 seconds are over. */
static int long_sd;
static void t_sd_read(void)
{
	u32 i, k, bad = 0, spot = 0, diff = 0, all = fs.database + (fs.n_fatent - 2) * fs.csize, t, kb = 0, n = long_sd ? 32 : 8, places = long_sd ? 100000 : 200, start; u8 *again = work + n * 512;
	test(long_sd ? "SD card reading, long" : "SD card reading");
	if(!sd_ok) { end(3, ""); return; }
	start = ticks(); limit = start + (long_sd ? 110 : 20) * 65536;
	for(i = 0; i < places && !time_up(); i++)
	{
		u32 at = i < 8 ? i * 8 : (u32)(((unsigned long long)(i * 2654435769u) * (all - n)) >> 32);	/* the start, where the folders are, then everywhere */
		if(sd_read(at, n, work))
		{
			bad++; sd_tries = 1; for(k = 0, t = 0; k < 2; k++) t += sd_read(at, n, work); sd_tries = 3; if(t == 2) spot++;
			say("  sector %lu: no answer%s", at, t == 2 ? ", three times" : ", then fine");
			if(bad > 4) break;
			continue;
		}
		if(sd_read(at, n, again)) { bad++; continue; }
		if(memcmp(work, again, n * 512)) { diff++; if(diff < 6) say("  sector %lu: two readings differ", at); if(diff > 50) break; }
		if(long_sd ? bar((ticks() - start) >> 16, 112) : bar(i, places + 32)) { i++; break; }
	}
	t = ticks(); for(k = 0; k < 32 && !bad; k++) { if(sd_read(fs.database + k * 64, 64, work)) { bad++; break; } kb += 32; if(!long_sd) bar(places + k, places + 32); } t = ticks() - t;
	if(kb && t) { kb = (u32)((unsigned long long)kb * 65536 / t); FACT(read, "%lu KB/s", kb); }
	say("  %lu places of %lu KB, twice: %lu failed (%lu always), %lu differ, %lu needed another try, %lu KB/s", i, n / 2, bad, spot, diff, sd_retries, kb);
	FACT(errors, bad || diff || sd_retries ? "%lu failed, %lu differ, %lu late" : "none, %lu places", bad || diff || sd_retries ? bad : i, diff, sd_retries);
	if(spot && spot == bad) { find(F_SD_SPOT, "%lu of %lu places", spot, i); end(2, ""); }
	else if(bad) { find(F_SD_READ, "%lu of %lu places", bad, i); end(2, ""); }
	else if(diff) { find(F_SD_UNSTABLE, "%lu of %lu places", diff, i); end(2, ""); }
	else if(sd_retries > 2) { find(F_SD_READ, "%lu needed another try", sd_retries); end(1, ""); }
	else if(kb < 500) { find(F_SD_SLOW, "reads %lu KB/s, usual 1700", kb); end(1, "%lu KB/s", kb); }	/* 1,710 KB/s measured on a real card (Torii) */
	else end(0, "%lu KB/s", kb);
}
/* Fake cards say 128 GB and hold 8. Many of them simply start again from the front: the first sector then shows up again further back. Only reading. */
static void t_sd_fake(void)
{
	u32 all = fs.database + (fs.n_fatent - 2) * fs.csize, at, i, same = 0, first = 0;
	test("SD card: real size");
	if(!sd_ok) { end(3, ""); return; }
	/* the front of the card: partition table and the first file system sectors are never empty and never the same twice */
	if(sd_read(fs.volbase, 1, work)) { end(3, ""); return; }
	for(at = 0x8000; at && at + fs.volbase < all; at <<= 1)	/* 16 MB, 32 MB ... 1 GB, 2 GB ... behind the front */
	{
		if(sd_read(at + fs.volbase, 1, work + 512)) continue;
		for(i = 0; i < 512 && work[i] == work[512 + i]; i++) ;
		if(i == 512) { if(!same) first = at >> 11; same++; }
	}
	say("  front of the card seen again: %lu times%s", same, same ? "" : " (a card that only drops data needs the write test)");
	if(same) { find(F_SD_FAKE, first >= 1024 ? "real size about %lu GB" : "real size about %lu MB", first >= 1024 ? first / 1024 : first); FACT(real, "about %s", detail[F_SD_FAKE] + 16); end(2, ""); } else end(0, "");
}
/* Game files, fast: the first 512 bytes and the file's map on the SD card, two or three short reads for each. Is it a game at all, still zipped, empty, or cut off?
   Not the whole content: 32 GB would take hours. 15 seconds at most (60 in the long test). */
FRESULT f_nextopen(DIR *dp, FILINFO *fno, FIL *fp); UINT f_pieces(FIL *fp, DWORD *last);	/* ff_more.c */
static u32 games, games_bad, games_cut, games_zip, games_kind, games_sum; static int games_all;
#define PIECES 62u	/* the list the card loads a game by has room for 62 pieces (0x1F0 bytes, 8 each) */
enum { NO_GAME, G_GBA, G_GB, G_NES, G_NGP, G_OTHER, G_ZIP };
static int game_type(const char *name)
{
	static const struct { char ext[5]; u8 type; } T[] = { { "gba", G_GBA }, { "agb", G_GBA }, { "gb", G_GB }, { "gbc", G_GB }, { "nes", G_NES }, { "ngp", G_NGP }, { "ngc", G_NGP }, { "sms", G_OTHER }, { "gg", G_OTHER }, { "sg", G_OTHER },
		{ "ws", G_OTHER }, { "wsc", G_OTHER }, { "pce", G_OTHER }, { "col", G_OTHER }, { "a26", G_OTHER }, { "sv", G_OTHER }, { "zip", G_ZIP }, { "7z", G_ZIP }, { "rar", G_ZIP } };
	const char *e = strrchr(name, '.'); u32 i;
	if(e) for(i = 0; i < sizeof T / sizeof *T; i++) if(!strcasecmp(e + 1, T[i].ext)) return T[i].type;
	return NO_GAME;
}
static const char OTHER_KIND[] = "a UNIF file: the Omega's NES emulator plays iNES files", SUM_ONLY[] = "";
static const char *game_wrong(int type, UINT n)	/* the first n bytes are in work */
{
	static char what[56]; u32 i; u8 sum = 0; static const u8 logo[8] = { 0xCE, 0xED, 0x66, 0x66, 0xCC, 0x0D, 0x00, 0x0B };
	for(i = 1; i < n && work[i] == work[0]; i++) ;
	if(i >= n && (work[0] == 0 || work[0] == 0xFF)) return "nothing in it";
	if(!memcmp(work, "PK\3\4", 4) || !memcmp(work, "Rar!", 4) || !memcmp(work, "7z\xBC\xAF", 4)) return "still zipped, only the name was changed";
	if(type == G_GBA)
	{
		if(n < 192) return "too short";
		for(i = 0xA0; i < 0xBD; i++) sum -= work[i];
		sum -= 0x19;
		if(work[3] != 0xEA) return "not a GBA game, or damaged";
		if(sum != work[0xBD]) return work[0xB2] == 0x96 ? SUM_ONLY : "header damaged";	/* the sum alone: a translation or hack that did not renew it. The card starts it all the same */
	}
	if(type == G_GB)
	{
		if(n < 0x150) return "too short";
		for(i = 0x134; i < 0x14D; i++) sum = sum - work[i] - 1;
		if(sum != work[0x14D]) return memcmp(work + 0x104, logo, 8) ? "header damaged, or not a GB game" : SUM_ONLY;
	}
	if(type == G_NES && memcmp(work, "NES\x1A", 4))
	{
		if(!memcmp(work, "UNIF", 4)) return OTHER_KIND;
		siprintf(what, "not an iNES file: starts with %02X %02X %02X %02X", work[0], work[1], work[2], work[3]); return what;
	}
	if(type == G_NGP && memcmp(work, "COPYRIGHT BY SNK", 16) && memcmp(work, " LICENSED BY SNK", 16)) return "not a Neo Geo Pocket game, or damaged";
	return 0;
}
static int games_in(char *path, u32 depth)	/* 0: stopped */
{
	static FILINFO fi[4]; DIR d; u32 len = strlen(path), l; const char *why; FILINFO *f = &fi[depth]; int type, go = 1; UINT n, p; DWORD last;
	if(depth > 3 || f_opendir(&d, len ? path : "/") != FR_OK) return 1;
	while(go && f_nextopen(&d, f, &fil) == FR_OK && f->fname[0])
	{
		l = strlen(f->fname);
		if(len + l > 240 || f->fname[0] == '.') continue;
		path[len] = '/'; strcpy(path + len + 1, f->fname);
		if(f->fattrib & AM_DIR) { if(strcasecmp(f->fname, "SYSTEM") && strcasecmp(f->fname, "SAVER")) go = games_in(path, depth + 1); path[len] = 0; continue; }
		type = game_type(f->fname);
		if(type == G_ZIP) { if(++games_zip <= 10) say("  %s: zipped", path); }
		else if(type)
		{
			games++; n = 0; why = 0; p = 1;
			if(!f->fsize) why = "0 bytes";
			else if(f_read(&fil, work, 512, &n) != FR_OK || !n) why = "can't be read";
			else if(!(why = game_wrong(type, n)) || why == SUM_ONLY)
			{
				if(why == SUM_ONLY && ++games_sum <= 10) say("  %s: header sum not renewed, as in many translations and hacks: fine", path);
				why = 0;
				p = f_pieces(&fil, &last);
				if(!p) why = "cut off: its map on the SD card ends too early";
				else if(sd_read(fs.database + (last - 2) * fs.csize, 1, work)) why = "its end can't be read";
			}
			if(why == OTHER_KIND) { if(++games_kind <= 40) say("  %s: %s", path, why); }
			else if(why) { if(++games_bad <= 40) say("  %s: %s", path, why); }
			else if(type == G_GBA && p > PIECES) { if(++games_cut <= 20) say("  %s: in %u pieces", path, p); }
		}
		path[len] = 0;
		if(!(games & 7) && bar(games % 160, 160)) go = 0;
		if(time_up()) go = 0;
	}
	f_closedir(&d);
	return go;
}
static void t_games(void)
{
	static char path[260];
	test("Game files");
	if(!sd_ok) { end(3, ""); return; }
	limit = ticks() + (long_sd ? 30 : 15) * 65536;
	games = games_bad = games_cut = games_zip = games_kind = games_sum = 0; path[0] = 0; games_all = games_in(path, 0);
	say("  %lu game files looked at%s: %lu damaged, %lu of another kind, %lu in too many pieces, %lu zipped", games, games_all ? "" : ", then it was stopped or the time was up", games_bad, games_kind, games_cut, games_zip);
	FACT(games, games_all ? "%lu, %lu damaged" : "first %lu, %lu damaged", games, games_bad);
	if(games_bad) find(F_GAMES, "%lu of %lu", games_bad, games);
	if(games_cut) find(F_PIECES, "%lu of %lu", games_cut, games);
	if(games_kind) find(F_KIND, "%lu NES games", games_kind);
	if(games_zip) find(F_ZIP, "%lu files", games_zip);
	if(games_bad || games_cut || games_zip || games_kind) end(1, "%lu of %lu", games_bad + games_cut + games_zip + games_kind, games + games_zip); else end(0, games_all ? "%lu" : "first %lu", games);
}
/* save files: a save with 0 bytes or a size no game uses did not get to the card whole */
static u32 saves, saves_bad, saves_empty;
static void saves_in(const char *dir)
{
	static FILINFO fi; DIR d; UINT n; u32 l, i, same, z;
	if(f_opendir(&d, dir) != FR_OK) return;
	while(!time_up() && f_nextopen(&d, &fi, &fil) == FR_OK && fi.fname[0])
	{
		l = strlen(fi.fname); z = (u32)fi.fsize;
		if(fi.fattrib & AM_DIR || l < 5 || l > 200 || strcasecmp(fi.fname + l - 4, ".sav")) continue;
		saves++; bar(saves % 100, 100);
		if(z == 0x22000) say("  %s/%s: a RetroArch save (139264 bytes); not every kernel finds an EEPROM game's save in it", dir, fi.fname);
		else if(!z || z > 131072 + 64 || (z & 511) > 64)	/* 512 bytes to 128 KB; some tools add a few bytes for the clock */
		{ if(++saves_bad <= 40) say("  %s/%s: %lu bytes", dir, fi.fname, z); continue; }
		for(same = 1; same && f_read(&fil, work, 0x4000, &n) == FR_OK && n; ) for(i = 0; i < n && same; i++) same = work[i] == work[0] && (work[0] == 0xFF || !work[0]);
		if(same) { saves_empty++; if(saves_empty <= 20) say("  %s/%s: nothing in it (normal if never saved)", dir, fi.fname); }
	}
	f_closedir(&d);
}
static void t_saves(void)
{
	test("Save files (.sav)");
	if(!sd_ok) { end(3, ""); return; }
	limit = ticks() + 15 * 65536; saves = saves_bad = saves_empty = 0; saves_in("/SAVER"); saves_in("/SYSTEM/SAVER");
	say("  %lu save files, %lu damaged, %lu with nothing in them", saves, saves_bad, saves_empty); FACT(saves, "%lu, %lu damaged", saves, saves_bad);
	if(saves_bad) { find(F_SAVES, "%lu of %lu", saves_bad, saves); end(1, "%lu of %lu", saves_bad, saves); } else end(0, "%lu", saves);
}
/* Fake SD cards, second kind: they forget what lies behind their real size, or write it over the front. 64 places spread over the whole card, in space
   that belongs to no file: read what is there, write a pattern to all, write something else so the SD card can't answer from its own memory, read all
   back, then put the old content back from the last to the first (so a card that wraps ends up exactly as it was). */
#define PLACES 64u
static int cluster_free(u32 c)
{
	static u8 sec[512] __attribute__((aligned(4))); static u32 have; u32 k;
	if(fs.fs_type == FS_EXFAT) k = fs.bitbase + (c - 2) / 4096; else if(fs.fs_type == FS_FAT32) k = fs.fatbase + c / 128; else if(fs.fs_type == FS_FAT16) k = fs.fatbase + c / 256; else return 0;
	if(k != have) { have = 0; if(sd_read(k, 1, sec)) return 0; have = k; }
	return fs.fs_type == FS_EXFAT ? !(sec[(c - 2) / 8 & 511] >> ((c - 2) & 7) & 1) : fs.fs_type == FS_FAT32 ? !(((u32 *)sec)[c & 127] & 0x0FFFFFFF) : !((u16 *)sec)[c & 255];
}
static void mark(u32 i, u32 lba) { u32 k; for(k = 0; k < 128; k++) ((u32 *)work)[k] = (lba + k) * STEP ^ (i * 0x01010101u); }
static void space_test(const u32 *spare, u32 spares, u32 round)	/* spare: sectors of the test's own file, written over in between */
{
	static u32 at[PLACES]; static u8 ok[PLACES]; u32 i, j, k, c, n = 0, lost = 0, twice = 0, back = 0, all = fs.n_fatent - 2, step = all / PLACES, last = 0, claim, real;
	if(!round) test("SD card: real space");
	for(i = 0; i < PLACES; i++)
		for(c = 2 + i * step + round * (step / 4), k = 0; k < step && k < 40000; k++, c++)
			if(c > last && cluster_free(c)) { at[n++] = fs.database + (c - 2) * fs.csize; last = c; break; }
	for(i = j = 0; i < n; i++) if(!sd_read(at[i], 1, save_was + j * 512)) at[j++] = at[i]; else lost++;
	if(j < 16) { say("  too full for this test: %lu free places", n); end(3, "too full"); return; }
	for(n = j, i = 0; i < n; i++) { mark(i, at[i]); ok[i] = !sd_write(at[i], 1, work); bar(i, PLACES * 4); }
	for(i = 0; i < spares; i += 16) { memset(work, i, 0x2000); if(sd_write(spare[0] + i, 16, work)) break; bar(PLACES + i * PLACES / spares, PLACES * 4); }
	for(i = 0; i < n; i++)
	{
		if(sd_read(at[i], 1, work + 512)) ok[i] = 0;
		mark(i, at[i]);
		if(ok[i] && memcmp(work, work + 512, 512))
		{
			ok[i] = 0;
			for(k = 0; k < n; k++) { mark(k, at[k]); if(!memcmp(work, work + 512, 512)) { twice++; break; } }
		}
		if(!ok[i]) lost++;
		bar(PLACES * 2 + i, PLACES * 4);
	}
	for(i = n; i-- > 0; ) if(sd_write(at[i], 1, save_was + i * 512)) back++;
	for(i = 0; i < n; i++) { if(sd_read(at[i], 1, work) || (ok[i] && memcmp(work, save_was + i * 512, 512))) back++; bar(PLACES * 3 + i, PLACES * 4); }
	claim = (u32)(((unsigned long long)all * fs.csize) >> 11); real = (u32)((unsigned long long)claim * (n - (lost > n ? n : lost)) / n);
	say("  %lu places written and read: %lu lost, %lu of them came back as another place's; %lu not put back", n, lost, twice, back);
	if(twice || lost > n / 8) { find(F_SD_FAKE, real > 1024 ? "real size about %lu GB" : "real size about %lu MB", real > 1024 ? (real + 512) / 1024 : real); FACT(real, "about %s", detail[F_SD_FAKE] + 16); end(2, ""); }
	else if(lost) { find(F_SD_SPOT, "%lu of %lu places", lost, n); end(2, ""); }
	else if(long_sd && round < 3) space_test(spare, spares, round + 1);
	else { FACT(real, "no sign, %lu places", n * (round + 1)); end(0, ""); }
}
#define TMP_KB 256u
static void pattern(u32 at) { u32 i; for(i = 0; i < 0x2000 / 4; i++) ((u32 *)work)[i] = (at + i) * STEP + 0x1357; }
static void t_sd_write(int space)
{
	u32 at, i, runs = 0, bad = 0, wrong = 0, slow; UINT n; static u32 pairs[128]; FRESULT r; const char *why = "";
	test("SD card writing");
	if(!sd_ok) { end(3, ""); test("Loading like a game"); end(3, ""); return; }
	r = f_open(&fil, TMP, FA_CREATE_ALWAYS | FA_READ | FA_WRITE); slow = ticks();
	for(at = 0; r == FR_OK && at < TMP_KB / 8; at++) { pattern(at * 0x800); r = f_write(&fil, work, 0x2000, &n); if(r == FR_OK && n != 0x2000) { r = FR_DENIED; why = "full"; } bar(at, TMP_KB / 4); }
	if(r == FR_OK) r = f_sync(&fil);
	slow = ticks() - slow; slow = slow ? TMP_KB * 65536 / slow : 0; i = sd_longest * 1000 / 65536; FACT(write, "%lu KB/s", slow); FACT(wait, "%lu ms", i);
	for(at = 0; r == FR_OK && at < TMP_KB / 8; at++)
	{
		r = f_lseek(&fil, at * 0x2000); if(r == FR_OK) r = f_read(&fil, work + 0x4000, 0x2000, &n);
		pattern(at * 0x800); if(memcmp(work, work + 0x4000, 0x2000)) bad++;
		bar(TMP_KB / 8 + at, TMP_KB / 4);
	}
	say("  256 KB written and read back: %s, %lu of 32 pieces wrong %s, %lu KB/s, longest wait %lu ms", r == FR_OK ? "fine" : "error", bad, why, slow, i);
	if(r != FR_OK || bad) { if(r != FR_OK) find(F_SD_WRITE, "error %d %s", r, why); else find(F_SD_WRITE, "%lu pieces came back wrong", bad); end(2, ""); test("Loading like a game"); end(3, ""); goto out; }
	if(i > 400) find(F_SD_PAUSE, "%lu ms for one answer", i);
	if(slow < 50) find(F_SD_SLOW, "writes %lu KB/s, usual 200", slow);	/* 200 KB/s measured on a real card (Torii) */
	if((slow < 100 || found[F_SD_SLOW]) && fs.n_fatent / 2048 * fs.csize > 2048 && ((fs.database & 7) || fs.csize < 16)) find(F_SD_LAYOUT, "%s", (fs.database & 7) ? "odd start" : "small blocks");
	end(i > 400 || slow < 50 ? 1 : 0, "%lu KB/s", slow);
	/* the FPGA copies that file into the game memory by itself, as at every game start; then it is compared here */
	test("Loading like a game");
	for(at = 0; at < TMP_KB * 2 && runs < 60; at += fs.csize)
	{
		u32 lba;
		if(f_lseek(&fil, at * 512 + 1) != FR_OK) break;
		lba = fs.database + (fil.clust - 2) * fs.csize;
		if(runs && pairs[runs * 2 - 1] + (at - pairs[runs * 2 - 2]) == lba) continue;	/* goes on where the last one ended */
		pairs[runs * 2] = at; pairs[runs * 2 + 1] = lba; runs++;
	}
	psram_page(0); mem_fill((vu32 *)PSRAM_WIN, TMP_KB * 256, 0, 0);
	i = fpga_copy(pairs, runs, TMP_KB * 1024, fs.csize);
	for(at = 0; at < TMP_KB / 8; at++) { u32 k; pattern(at * 0x800); for(k = 0; k < 0x800; k++) if(((vu32 *)PSRAM_WIN)[at * 0x800 + k] != ((u32 *)work)[k]) wrong++; bar(at, TMP_KB / 8); }
	say("  256 KB in %lu piece(s): %s, %lu words wrong", runs, i ? "the card never finished" : "copied", wrong);
	if(i || wrong) { if(psram_ok != 0) find(F_COPY, i ? "never finished" : "%lu words wrong", wrong); end(2, ""); } else end(0, "");
	if(space && !found[F_SD_FAKE]) space_test(pairs + 1, runs > 1 ? pairs[2] : TMP_KB * 2, 0);
out:
	f_close(&fil); r = f_unlink(TMP); if(r != FR_OK) say("  the test file /CARDCHK.TMP could not be removed: error %d", r);
}
static u32 from_bcd(u8 v) { return (v & 15) + (v >> 4) * 10; }
static int bcd(u8 v, u8 top) { return (v & 15) <= 9 && (v >> 4) <= 9 && from_bcd(v) <= top; }
static int clock_at_zero(const u8 c[7]) { return !c[0] && c[1] == 1 && c[2] == 1 && !(c[4] & 0x3F) && bcd(c[5], 59); }	/* the first hour of 2000: clock_battery */
static void t_clock(void)
{
	u8 t[7], w[7]; u32 f, steps = 0, odd = 0, early = 0, last;
	test("Clock");
	clock_get(t);
	say("  20%02X-%02X-%02X %02X:%02X:%02X, status %02X, mark %02X", t[0], t[1], t[2], t[4] & 0x3F, t[5], t[6] & 0x7F, clock_status(), t[6] & 0x80);	/* mark: seen on a black Omega without its battery, not on two with it. What sets and clears it is not known */
	last = 0;
	for(f = 0; f < 60 * 5; f++)	/* five seconds against the picture's 59.73 per second */
	{
		VBlankIntrWait(); clock_get(w);
		if((w[6] ^ t[6]) & 0x7F)
		{
			u32 d = (from_bcd(w[6] & 0x7F) + 60 - from_bcd(t[6] & 0x7F)) % 60;
			if(d != 1) odd++;
			if(steps && (f - last < 50 || f - last > 70)) early++;
			last = f; steps++; memcpy(t, w, 7);
		}
		bar(f, 300);
	}
	say("  5 seconds: %lu ticks, %lu jumps, %lu uneven", steps, odd, early);
	if(!steps) { find(F_CLOCK_STOP, "no tick in 5 seconds"); end(2, ""); }
	else if(odd || early > 1) { find(F_CLOCK_JUMP, "%lu jumps, %lu uneven", odd, early); end(2, ""); }
	else if(!bcd(t[0], 99) || !bcd(t[1], 12) || !t[1] || !bcd(t[2], 31) || !t[2] || !bcd(t[4] & 0x3F, 23)) { find(F_CLOCK_DATE, "%02X-%02X-%02X", t[0], t[1], t[2]); end(1, ""); }
	else if(clock_at_zero(t)) end(1, "2000");
	else if(from_bcd(t[0]) < 22) { find(F_CLOCK_UNSET, "20%02X-%02X-%02X", t[0], t[1], t[2]); end(1, "20%02X", t[0]); }	/* the clock year is before this card existed */
	else end(0, "");
}
static void light_and_rumble(void)
{
	int yes;
	test("Light"); light(0xB8); yes = ask("Light", "Does the Omega's light glow?"); light(0); say("  light seen: %s", yes ? "yes" : "no");
	head("Clock, light, rumble"); row = 0; test("Light"); if(!yes) find(F_LIGHT, "you saw none"); end(yes ? 0 : 1, "");
	if(card.kind != CARD_OMEGA) { rumble(1); yes = ask("Rumble", "Do you feel it rumble?"); rumble(0); say("  rumble felt: %s", yes ? "yes" : "no"); head("Clock, light, rumble"); row = 0; test("Rumble"); if(!yes) find(F_RUMBLE, "you felt none"); end(yes ? 0 : 1, ""); }
}
static void t_nor(void)
{
	u32 p, k, used = 0, differ = 0, first = 0, pages = card.kind == CARD_DE_BLUE ? 16 : 8;
	test("Omega storage (NOR)");
	for(p = 0; p < pages; p++)
	{
		rom_page(menu_page == 0x8002 ? menu_page + p * 0x1000 : 1 + p * 0x1000);
		for(k = 0; k < 64; k++)
		{
			vu32 *at = (vu32 *)(NOR_WIN + k * 0x20000); u32 a;
			if(at[0] == 0xFFFFFFFF && at[0x1000] == 0xFFFFFFFF && at[0x4000] == 0xFFFFFFFF && at[0x7FFF] == 0xFFFFFFFF) continue;	/* empty block */
			used++; a = sum_rom(at, 0x8000, 0);
			if(a != sum_rom(at, 0x8000, 0)) { if(!differ) first = p * 64 + k; differ++; }
		}
		if(bar(p + 1, pages)) { p++; break; }
	}
	rom_page(menu_page);
	say("  %lu blocks of 128 KB in use, read twice: %lu differ, first %lu", used, differ, first);
	if(differ) { find(F_NOR, "%lu of %lu blocks", differ, used); end(2, ""); } else end(0, used ? "%lu MB" : "empty", (used + 7) / 8);
}

/* ---- what is wrong? ---- */
enum { T_CARD = 1, T_LOADER = 2, T_KERNEL = 4, T_PSRAM = 8, T_SPACE = 16, T_SAVE = 32, T_STATE = 64, T_SD = 128, T_SDW = 256, T_CLOCK = 512, T_NOR = 1024, T_GAMES = 2048, T_SAVES = 4096, T_ALL = 8191, T_MEASURE = 8192, T_LIGHT = 16384, T_SLEEP = 32768 };
static const struct { const char *name, *title, *under; u16 tests; } trouble[] = {	/* name: in the report */
	{ "Check everything", "Check everything", "All parts, 1 minute", T_ALL },
	{ "Game won't start", "Game won't start", "White or black screen", T_CARD | T_PSRAM | T_SD | T_SDW | T_GAMES },
	{ "Saves get lost", "Saves get lost", "After switching off", T_CARD | T_SAVE | T_SD | T_SDW | T_SAVES },
	{ "Game freezes", "Game freezes", "Or wrong pictures", T_CARD | T_KERNEL | T_PSRAM },
	{ "Save states", "Save states", "They won't load right", T_CARD | T_STATE | T_SD | T_SDW },
	{ "Installed games", "Installed games", "They won't start, or freeze", T_CARD | T_NOR },
	{ "SD card problems", "SD card problems", "Errors, slow, maybe fake", T_CARD | T_SD | T_SDW | T_SPACE | T_GAMES | T_SAVES },
	{ "Clock, light or rumble", "Clock, light, rumble", "One is not working", T_CARD | T_CLOCK | T_LIGHT },
	{ "Can't update", "Can't update", "Or stuck in safe mode", T_CARD | T_LOADER | T_KERNEL | T_SD },
	{ "Set the clock", "Set the clock", "Date and time for games", T_CARD },	/* set_clock, no test */
	{ "Omega report", "Omega report", "For kernel makers, 2 minutes", T_CARD | T_LOADER | T_PSRAM | T_MEASURE },	/* with the memory test: one run answers everything */
	{ "Sleep and start", "Sleep and start", "For kernel makers, 4 minutes", T_CARD | T_SLEEP },
};
#define SET_CLOCK 9	/* its place in trouble[] */
/* left and right turn the pages, at most three choices on each: ten lines in one list read like a wall of text */
static const struct { const char *title; u8 n, pick[3]; } page[] = { { "Everything", 1, { 0 } }, { "Games", 3, { 1, 3, 5 } }, { "Saves", 2, { 2, 4 } }, { "SD card", 1, { 6 } }, { "Omega", 3, { 7, 8, SET_CLOCK } }, { "Report", 2, { SET_CLOCK + 1, SET_CLOCK + 2 } } };
#define PAGES (sizeof page / sizeof *page)
static void arrow(int right, u32 x, u32 y, u16 c)	/* 7 x 13 */
{
	u32 i, w; vu16 *v = (vu16 *)0x06000000 + y * 240 + x;
	for(i = 0; i < 13; i++, v += 240) { u32 k; w = i < 7 ? i + 1 : 13 - i; for(k = 0; k < w; k++) v[right ? k : 6 - k] = c; }
}
static void menu_box(u32 pg, u32 i, int on)
{
	u32 y = 60 + i * 28; const char *t = trouble[page[pg].pick[i]].title;
	box(20, y, 200, 26, on ? RGB5(9,16,26) : RGB5(4,6,10)); if(on) box(20, y, 3, 26, BLUE);
	text(t, 32, y + 1, WHITE); text(trouble[page[pg].pick[i]].under, 32, y + 13, on ? RGB5(24,26,29) : GREY);
}
static void menu_page_draw(u32 pg, u32 at)
{
	u32 i, w = strlen(page[pg].title) * 12;
	box(0, 16, 240, 130, DARK); large(page[pg].title, 120 - w / 2, 20, WHITE); arrow(0, 10, 26, BLUE); arrow(1, 223, 26, BLUE);
	for(i = 0; i < PAGES; i++) box(120 - PAGES * 5 + i * 10, 48, 5, 5, i == pg ? BLUE : BAR);
	for(i = 0; i < page[pg].n; i++) menu_box(pg, i, i == at);
	if(!pg) text("Not sure? Start here.", 32, 96, GREY);
}
#define REPORT_FILE "/CARDCHECK.TXT"
static u32 run_from;	/* where this run begins in it */
/* Earlier runs on this SD card. Every run leaves a line in the report file, "H 1 ...": which tests ran, what was found, where the memory was wrong. So a fault that
   was there before as well becomes likely, and one that is gone this time is not forgotten. The numbers are the order of the findings above: change that,
   and the 1 becomes a 2 */
#define PAST 24u
static struct { u32 tests, found[2], spot[4]; } past[PAST]; static u32 pasts;
static u32 past_clock; static char past_date[11];	/* the clock at the run before, 0 = there was none */
static u32 clock_minutes(u32 y, u32 m, u32 d, u32 h, u32 i) { return ((((y * 13 + m) * 32 + d) * 24 + h) * 60 + i) + 1; }	/* only to tell which is later */
static void past_line(const char *l)
{
	char *e; u32 v[7], i;
	if(!strncmp(l, "card clock: 20", 14) && strlen(l) >= 28)	/* 20YY-MM-DD HH:MM */
	{
#define TWO(i) ((u32)(l[i] - '0') * 10 + (u32)(l[(i) + 1] - '0'))
		past_clock = clock_minutes(TWO(14), TWO(17), TWO(20), TWO(23), TWO(26)); memcpy(past_date, l + 12, 10); past_date[10] = 0; return;
#undef TWO
	}
	if(strncmp(l, "H 1 ", 4)) return;
	for(l += 4, i = 0; i < 7; i++, l = e) { while(*l == ' ' || *l == ',') l++; v[i] = strtoul(l, &e, 16); if(e == l) return; }
	if(pasts == PAST) { memmove(past, past + 1, sizeof past - sizeof *past); pasts--; }
	memcpy(&past[pasts++], v, sizeof v);
}
static void past_read(int longer)	/* longer: a longer look at the run before; its text stays where that one is */
{
	UINT n; u32 have = 0, i, a;
	pasts = 0; past_clock = 0;
	if(!sd_ok && f_mount(&fs, "", 1) != FR_OK) return;
	if(f_open(&fil, REPORT_FILE, FA_READ) != FR_OK) { if(!longer) run_from = 0; return; }
	if(!longer) run_from = f_size(&fil) > 200000 ? 0 : (u32)f_size(&fil);	/* above 200 KB it starts over */
	while(f_read(&fil, work + have, 0x4000, &n) == FR_OK && n)
	{
		u32 end = have + n;
		for(i = a = 0; i < end; i++) if(work[i] == '\n') { work[i] = 0; past_line((char *)work + a); a = i + 1; }
		have = end - a; if(have > 0x400) have = 0; else memmove(work, work + a, have);
	}
	f_close(&fil);
}
static u32 save_report(void)	/* one file with every run in it, the newest last */
{
	static const char line[] = "\r\n========================================\r\n\r\n"; UINT n = 0; FRESULT r;
	if(!sd_ok && f_mount(&fs, "", 1) != FR_OK) return 0;
	r = f_open(&fil, REPORT_FILE, FA_OPEN_ALWAYS | FA_WRITE);
	if(r != FR_OK) return 0;
	if(run_from > f_size(&fil)) run_from = (u32)f_size(&fil);
	r = f_lseek(&fil, run_from); if(r == FR_OK) r = f_truncate(&fil);
	if(r == FR_OK && run_from) r = f_write(&fil, line, sizeof line - 1, &n);
	if(r == FR_OK) { r = f_write(&fil, report, report_n, &n); if(n != report_n) r = FR_DISK_ERR; }
	if(f_close(&fil) != FR_OK) r = FR_DISK_ERR;
	return r == FR_OK;
}
void report_now(void) { (void)save_report(); }
void report_back(void) { do report_n--; while(report_n && report[report_n - 1] != '\n'); report[report_n] = 0; }	/* takes the last line out again */
void test_line(const char *name) { head("Sleep and start"); text(name, 22, 22 + row * 15, WHITE); }	/* the page was in use for something else */
static int sd_blamed(void) { static const u8 f[] = { F_COPY, F_SD_NONE, F_SD_READ, F_SD_UNSTABLE, F_SD_WRITE, F_SD_FAKE, F_SD_FORMAT, F_SD_SPOT, F_SD_SLOW, F_SD_PAUSE }; u32 i; for(i = 0; i < sizeof f; i++) if(found[f[i]]) return 1; return 0; }
static void wait_ab(const char *bar_text) { u16 k; box(0, 146, 240, 14, BAR); text(bar_text, 8, 147, WHITE); do k = key(); while(!(k & (KEY_A | KEY_B))); }
static void start_page(void)
{
	u32 y;
	head("EZ-Flash Omega"); text(VERSION, 212, 2, WHITE); large("Card check", 8, 24, WHITE);
	y = pair("Finds", "broken parts, bad SD cards,", 58, WHITE); y = pair("", "damaged games", y, WHITE);
	y = pair("Time", "seconds to 1 minute", y + 4, WHITE); pair("Limit", "can't prove a card is good", y + 4, WHITE);
	wait_ab("(A) Go on");
}
int yes_no(const char *yes) { u16 k; box(0, 146, 240, 14, BAR); text(yes, 8, 147, WHITE); do k = key(); while(!(k & (KEY_A | KEY_B))); return (k & KEY_A) != 0; }
int ask(const char *title, const char *question) { head(title); text(question, 8, 60, WHITE); return yes_no("(A) Yes   (B) No"); }
static int ask_space(void)	/* 1: test the free space too */
{
	head("Look for a fake SD card?"); pair("Does", "writes into free space,", 30, WHITE); pair("", "puts back what was there", 44, WHITE); pair("Time", "5 seconds: don't switch off", 66, WHITE);
	return yes_no("(A) Yes   (B) No");
}
/* what is still safe: only said when nothing in this run speaks against it */
/* the text of a finding. Bad spots in lines of the chip get their own words: the chip itself is weak there */
static const char *why_of(u32 f, u32 i) { static const char *const t[2] = { "a weak spot in the RAM chip", "itself, hardly dirt or battery" }; return f == F_PSRAM && mem.line ? t[i] : finding[f].why[i]; }
/* the steps; one that begins with a space goes on with the one before. A RAM chip whose own lines are weak is not helped by cleaning */
static const char *fix_of(u32 f, u32 i) { static const char *const t[4] = { "Install your games to the Omega", "Is it new? Ask for an exchange", "Or have the RAM replaced (chip S98)", 0 }; return i > 3 ? 0 : f == F_PSRAM && mem.line ? t[i] : finding[f].fix[i]; }
static const char *safe_line(u32 i)
{
	const char *t = finding[i].safe;
	if(t && strstr(t, "installed games") && (found[F_NOR] || found[F_GAME_CHIP])) t = SAVES;
	if(!t || (strstr(t, "save") && (found[F_SAVE] || sd_blamed()))) return 0;
	return save_ok && !strcmp(t, SAVES) ? "your saves: chip tested fine" : t;
}
/* findings that are the same fault seen in another way, and the tests that can see it */
#define B(f) (1ull << (f))
static const struct { unsigned long long family; u16 tests; } kin[] = {
	{ B(F_PSRAM) | B(F_PSRAM_MOVE) | B(F_PSRAM_ALL) | B(F_PSRAM_FAST) | B(F_PSRAM_ONCE), T_PSRAM }, { B(F_KERNEL_CHIP), T_KERNEL }, { B(F_GAME_CHIP), T_CARD }, { B(F_COPY), T_SDW }, { B(F_SAVE), T_SAVE }, { B(F_STATE), T_STATE },
	{ B(F_SD_NONE) | B(F_SD_READ) | B(F_SD_UNSTABLE) | B(F_SD_SPOT), T_SD }, { B(F_SD_SLOW), T_SD }, { B(F_SD_PAUSE), T_SDW }, { B(F_SD_WRITE), T_SDW }, { B(F_SD_FAKE), T_SD }, { B(F_CLOCK_STOP) | B(F_CLOCK_JUMP), T_CLOCK }, { B(F_NOR), T_NOR }, { B(F_SLEEP), T_SLEEP } };
#define KINS (sizeof kin / sizeof *kin)
static u32 ran;	/* the tests of this run */
static u32 kin_tests(int k) { return kin[k].family == B(F_SD_FAKE) && (ran & T_SPACE) ? T_SPACE : kin[k].tests; }	/* some fakes only show when the free space is written */
static int kin_of(u32 f) { u32 i; for(i = 0; i < KINS; i++) if(kin[i].family & B(f)) return i; return -1; }
static u32 kin_found(int k) { u32 f; for(f = 1; f < F_COUNT; f++) if(found[f] && (kin[k].family & B(f))) return f; return 0; }
static u32 seen_in(int k, u32 *of, int *same, u32 *last)	/* in how many of the runs that looked for it, this one included? */
{
	u32 i, a, b, have, hit, n = kin_found(k) != 0; *of = (ran & kin_tests(k)) != 0; *same = 0; *last = 0;
	for(i = 0; i < pasts; i++) if(past[i].tests & kin_tests(k))
	{
		unsigned long long f = (past[i].found[0] | (unsigned long long)past[i].found[1] << 32) & kin[k].family;
		(*of)++; if(!f) continue;
		n++; for(a = 0; a < F_COUNT; a++) if(f & B(a)) *last = a;
		for(a = have = hit = 0; !k && a < 4; a++) if(past[i].spot[a] != 0xFFFFFFFF)	/* the same place; or, when the chip's lines are weak, at least half of them in the same lines */
		{
			u32 in = 0; have++;
			for(b = 0; b < mem.all; b++) { if(NEAR(past[i].spot[a], at_all[b])) *same = 1; if(LINE(past[i].spot[a]) == LINE(at_all[b])) in = 1; }
			hit += in;
		}
		if(mem.line && have && hit * 2 >= have) *same = 1;
	}
	return n;
}
static const char *sure_line(u32 f)	/* 0: nothing to doubt */
{
	static char t[48]; int k = kin_of(f), same; u32 of, n, last;
	if(finding[f].sure == FACT_) return 0;
	if(finding[f].sure == MAYBE || k < 0) return "the cause is a guess";
	n = seen_in(k, &of, &same, &last);
	if(of < 2) { if(!k && mem.rounds && (mem.same || mem.line)) siprintf(t, "Seen %lu times in this check", mem.fails); else return "Seen in this check only"; }
	else if(n == of) siprintf(t, "Seen in %lu of %lu checks%s", n, of, same ? ", same place" : "");
	else siprintf(t, "Comes and goes: %lu of %lu checks", n, of);
	return t;
}
static const char *gone_line(u32 *f)	/* found earlier, looked for again and not found this time */
{
	static char t[32]; u32 k, of, n; int same;
	for(k = 0; k < KINS; k++) if((ran & kin_tests(k)) && !kin_found(k) && (n = seen_in(k, &of, &same, f)) != 0) { siprintf(t, "in %lu of %lu checks", n, of); return t; }
	return 0;
}
static u32 in_order(u32 n)	/* the n-th finding, the bad ones first; 0 = no more */
{
	u32 l, f; for(l = BAD; l >= LOOK; l--) for(f = 1; f < F_COUNT; f++) if(found[f] && finding[f].level == l && !n--) return f;
	return 0;
}
static u16 colour_of(u32 f) { return finding[f].level == BAD ? RED : ORANGE; }
static int last_page(const char *offer, const char *button)	/* 1: (START) was pressed */
{
	u16 k; char t[40];
	box(0, 146, 240, 14, BAR); if(offer) { text(offer, 8, 131, BLUE); siprintf(t, "(A) Done   (START) %s", button); } else strcpy(t, "(A) Done");
	text(t, 8, 147, WHITE); do k = key(); while(!(k & (KEY_A | KEY_B | (offer ? KEY_START : 0)))); return (k & KEY_START) != 0;
}
/* one problem, one screen (it must say in simple words what is wrong and how to fix it): what is wrong, what you notice, what is
   still fine, what to do, how often it was seen */
static void problem(u32 f, u32 nr, u32 n)
{
	u32 y = 21, i, k; char t[48]; const char *l;
	head("Card check"); if(n > 1) { siprintf(t, "Problem %lu of %lu", nr, n); text(t, 232 - strlen(t) * 6, 2, WHITE); }
	text(finding[f].title, 8, y, colour_of(f)); y += 15;
	for(i = 0; i < 2 && finding[f].see[i]; i++, y += 12) text(finding[f].see[i], 8, y, WHITE);
	if((l = safe_line(f)) != 0) { siprintf(t, "Still fine: %s", l); text(t, 8, y, GREY); y += 12; }
	y += 4; text("What to do", 8, y, BLUE); y += 13;
	for(i = k = 0; fix_of(f, i); i++, y += 12) { l = fix_of(f, i); if(*l != ' ') { siprintf(t, "%lu", ++k); if(fix_of(f, 1)) text(t, 8, y, BLUE); } else l++; text(l, fix_of(f, 1) ? 20 : 8, y, WHITE); }
}
/* the result: nothing found: one page. One problem: its page. More: a list, then their pages. Everything else is in the report */
static int results(u32 n, int saved, const char *offer, const char *button)
{
	u32 y, i, f; char t[48]; const char *l;
	if(!n)
	{
		l = gone_line(&f); head("Result"); sign(0, 8, 24); text(l ? "Nothing found this time" : "No problems found", 24, 22, BLUE); y = 42;
		if(l) { y = pair("Before", finding[f].title, y, ORANGE); y = pair("", l, y, WHITE) + 4; }
		if(sdf.size[0]) { siprintf(t, "%s, %s", sdf.format, sdf.size); y = pair("SD card", t, y, WHITE); if(sdf.read[0]) { siprintf(t, "reads %s", sdf.read); y = pair("", t, y, WHITE); } if(sdf.real[0]) y = pair("Fake?", sdf.real, y, WHITE); y += 4; }
		if(!l) y = pair("Note", "some faults come and go", y, WHITE);
		y = pair("Report", saved ? "CARDCHECK.TXT" : "none: SD card can't take it", y, saved ? WHITE : ORANGE);
		return last_page(offer, button);
	}
	if(n > 1)
	{
		siprintf(t, "%lu problems found", n); head(t);
		for(y = 26, i = 0; (f = in_order(i)) != 0 && y < 130; i++, y += 15) { sign(finding[f].level, 8, y + 2); text(finding[f].title, 24, y, colour_of(f)); }
		if(i < n) { siprintf(t, "and %lu more", n - i); text(t, 24, y, GREY); }
		if(!yes_no("(A) What to do   (B) Menu")) return 0;
	}
	for(i = 0; (f = in_order(i)) != 0; i++)
	{
		int last = i + 1 == n; problem(f, i + 1, n);
		l = finding[f].sure == AGAIN ? sure_line(f) : 0; if(l && !(last && offer)) text(l, 8, 132, GREY);
		if(last) return last_page(offer, button);
		if(!yes_no("(A) Next problem   (B) Menu")) return 0;
	}
	return 0;
}
/* A battery that is empty or out: the clock chip begins at 2000-01-01, midnight, whenever the power comes on (measured on a black Omega DE without its battery; its status byte says nothing about it). A clock that nobody ever set goes on counting through the nights, so it is far from there. Sure sign: earlier than
   at the run before. Costs no time: the clock is read at every start anyway */
static void clock_battery(const u8 c[7])
{
	if(!clock_at_zero(c) || found[F_CLOCK_STOP] || found[F_CLOCK_JUMP]) return;
	if(past_clock > clock_minutes(0, 1, 1, 0, from_bcd(c[5]))) find(F_BATTERY, "was %s at the check before", past_date); else find(F_BATTERY, "20%02X-%02X-%02X %02X:%02X", c[0], c[1], c[2], c[4] & 0x3F, c[5]);
}
#define DONE (*(vu32 *)0x0203FFF0)	/* for the tests: 1 while the tests run, "DONE" when the report is written */
static u32 again;	/* tests to do once more, because a fault that comes and goes was found */
static int run(u32 pick)	/* 1: once more, or longer */
{
	u32 t = again ? again | T_CARD : long_mem ? T_PSRAM : long_sd ? T_SD | T_SDW | T_SPACE | (games_all ? 0 : T_GAMES) : trouble[pick].tests, i, n = 0, saved, of, last; u8 c[7]; int longer = long_mem || long_sd, space, same, next = 0; const char *offer = 0, *button = 0; static int space_ok;
	if(!longer && !again) space_ok = 0;
	if((t & T_SPACE) && !space_ok) space_ok = ask_space();
	space = space_ok; ran = space ? t : t & ~T_SPACE;
	DONE = 1; memset(found, 0, sizeof found); memset(&sdf, 0, sizeof sdf); clock_run(); began = ticks(); if(!longer) report_n = 0; else say(""); row = 0; psram_ok = -1; sd_ok = 0; save_ok = 0; memset(&mem, 0, sizeof mem);
	clock_get(c); if(!longer) games_all = 1;
	say("EZ-Flash Omega card check " VERSION); say("%s%s", trouble[pick].name, longer ? ", a longer look" : again ? ", once more" : ""); say("card clock: 20%02X-%02X-%02X %02X:%02X:%02X, mark %02X", c[0], c[1], c[2], c[4] & 0x3F, c[5], c[6] & 0x7F, c[6] & 0x80); say("");
	head(trouble[pick].title);
	t_card();
	if(t & T_LOADER) t_loader();
	if(t & T_KERNEL) t_kernel_chip();
	if(t & T_PSRAM) t_psram();
	if(t & T_SAVE) t_save();
	if(t & T_STATE) t_state();
	if(t & T_MEASURE) { t_sd_find(); measure(); }
	if(t & T_LIGHT) light_and_rumble();
	if(t & T_SLEEP) { u32 w; t_sd_find(); past_read(0); report_now(); w = (u32)sleep_test(); if(w) find(F_SLEEP, "%lu wrong words", w); }	/* saved after every step: the console starts anew in there */
	if(t & T_SD) { t_sd_find(); t_sd_read(); t_sd_fake(); }
	if(t & T_GAMES) t_games();
	if(t & T_SAVES) t_saves();
	if(t & T_SDW) t_sd_write(space);
	if(t & T_CLOCK) t_clock();
	if(t & T_NOR) t_nor();
	if(!(t & T_SLEEP)) past_read(longer);
	if(card.sure) clock_battery(c);
	for(i = 1; i < F_COUNT; i++) n += found[i];
	say(""); say("RESULT: %lu problem(s) found", n);
	for(i = 1; i < F_COUNT; i++) if(found[i])
	{
		u32 j; const char *t; say(""); say("%s %s: %s", finding[i].level == BAD ? "BAD " : "LOOK", finding[i].title, detail[i]);
		say("  What it does: %s%s%s", finding[i].see[0], finding[i].see[1] ? " " : "", finding[i].see[1] ? finding[i].see[1] : ""); if((t = safe_line(i))) say("  Still fine:   %s", t);
		say("  Why:          %s%s%s", why_of(i, 0), why_of(i, 1) ? " " : "", why_of(i, 1) ? why_of(i, 1) : ""); if((t = sure_line(i))) say("  How sure:     %s", t);
		{ u32 k = 0; for(j = 0; fix_of(i, j); j++) if(fix_of(i, j)[0] == ' ') { report_n -= 2; say("%s", fix_of(i, j)); } else say("  %lu. %s", ++k, fix_of(i, j)); }
	}
	{ u32 f; const char *g = gone_line(&f); if(g) { say(""); say("BEFORE %s: %s, not this time", finding[f].title, g); } }
	if(sdf.any) { say(""); say("SD card: %s", sd_blamed() ? "could be the problem" : "probably not the problem"); }
	say(""); say("Limits: this test can't prove that a card is good. A fault that comes and goes can hide.");
	say("Some fake SD cards only show when written full: H2testw (Windows) or F3 (Mac, Linux).");
	{
		u32 lo = 0, hi = 0, sp[4] = { ~0u, ~0u, ~0u, ~0u };
		for(i = 1; i < F_COUNT; i++) if(found[i]) { if(i < 32) lo |= 1u << i; else hi |= 1u << (i - 32); }
		for(i = 0; i < mem.picks; i++) sp[i] = mem.pick[i];
		say(""); say("For the next run to compare:"); say("H 1 %04lX %08lX %08lX %lX,%lX,%lX,%lX", ran, lo, hi, sp[0], sp[1], sp[2], sp[3]);
	}
	saved = save_report(); DONE = 0x454E4F44;
	/* is there a reason to look again, or longer? Only then it is offered: a fact stays a fact, however often one looks */
	for(again = 0, i = 0; i < KINS; i++) if((kin_found(i) || ((ran & kin_tests(i)) && seen_in(i, &of, &same, &last))) && (seen_in(i, &of, &same, &last), of < 3)) again |= kin_tests(i);
	if(again & (T_SDW | T_SPACE)) again |= T_SD | T_SDW;
	if(!longer && sd_ok && !found[F_SD_SPOT] && !found[F_SD_FAKE] && (sd_retries || found[F_SD_READ] || found[F_SD_UNSTABLE] || found[F_SD_SLOW] || found[F_SD_PAUSE])) { next = 1; offer = "Check longer to be sure (3 minutes)"; button = "Longer"; again = 0; }
	else if(again) { next = 3; offer = again & T_PSRAM ? "Check again to be sure (1 minute)" : "Check again to be sure (20 seconds)"; button = "Again"; }
	else if(!longer && !n && sd_ok && (t & (T_SPACE | T_SAVES)) && t != T_ALL) { next = 1; offer = "Check longer to be sure (3 minutes)"; button = "Longer"; }
	else if(!longer && !n && (t & T_KERNEL) && (t & T_PSRAM) && t != T_ALL) { next = 2; offer = "Check longer to be sure (2 minutes)"; button = "Longer"; }
	long_sd = long_mem = 0;
	wait_ab(n ? "(A) What was found" : "(A) Result");
	if(!results(n, saved, offer, button)) { again = 0; return 0; }
	long_sd = next == 1; long_mem = next == 2;
	return 1;
}
/* the clock: left and right pick a field, up and down change it. It is read again after writing, so "set" means the chip took it */
static u32 month_days(u32 y, u32 m) { return m == 2 ? (y % 4 ? 28 : 29) : m == 4 || m == 6 || m == 9 || m == 11 ? 30 : 31; }
static u32 week_day(u32 y, u32 m, u32 d) { static const u8 t[12] = { 0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4 }; y += 2000; if(m < 3) y--; return (y + y / 4 - y / 100 + y / 400 + t[m - 1] + d) % 7; }	/* 0 = Sunday */
static void set_clock(void)
{
	static const u8 x[6] = { 24, 102, 156, 42, 96, 138 }; static const char *const name[6] = { "year", "month", "day", "hour", "minute", "AM or PM" }; static const char *const days[7] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };
	u8 t[7]; u32 v[5], at = 0, i, max, min; u16 k; char s[24]; int left = 1;
	clock_get(t); v[0] = from_bcd(t[0]); v[1] = from_bcd(t[1] & 0x1F); v[2] = from_bcd(t[2] & 0x3F); v[3] = from_bcd(t[4] & 0x3F); v[4] = from_bcd(t[5] & 0x7F);
	if(v[0] < 24 || v[0] > 99 || v[1] < 1 || v[1] > 12 || v[2] < 1 || v[2] > month_days(v[0], v[1]) || v[3] > 23 || v[4] > 59) { v[0] = 26; v[1] = v[2] = 1; v[3] = 12; v[4] = 0; }	/* never set, or nonsense */
	head("Set the clock"); box(0, 146, 240, 14, BAR); text("(A) Set it   (B) Back", 8, 147, WHITE);
	while(1)
	{
		if(left)
		{
			box(0, 20, 240, 122, DARK);
			for(i = 0; i < 6; i++)	/* shown with AM and PM; the chip counts to 24 */
			{
				u32 y = i < 3 ? 32 : 76; if(i == 5) strcpy(s, v[3] < 12 ? "AM" : "PM"); else siprintf(s, i ? i == 3 ? "%2lu" : "%02lu" : "20%02lu", i == 3 ? (v[3] + 11) % 12 + 1 : v[i]);
				if(i == at) { box(x[i] - 4, y - 3, strlen(s) * 12 + 8, 24, RGB5(9,16,26)); box(x[i] - 4, y + 21, strlen(s) * 12 + 8, 2, BLUE); }
				large(s, x[i], y, WHITE);
			}
			large("-", 82, 32, GREY); large("-", 136, 32, GREY); large(":", 76, 76, GREY);
			text(days[week_day(v[0], v[1], v[2])], 184, 38, GREY); text(name[at], 184, 82, BLUE); text("Left, Right: pick   Up, Down: change", 12, 122, GREY); left = 0;
		}
		do { VBlankIntrWait(); scanKeys(); k = keysDown() | (keysDownRepeat() & (KEY_UP | KEY_DOWN)); } while(!(k & (KEY_A | KEY_B | KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT)));
		if(k & KEY_B) return;
		if(k & KEY_A) break;
		if(k & KEY_LEFT) at = (at + 5) % 6; else if(k & KEY_RIGHT) at = (at + 1) % 6;
		else if(at == 5) v[3] = (v[3] + 12) % 24;
		else
		{
			min = at == 0 ? 0 : at < 3; max = at == 0 ? 99 : at == 1 ? 12 : at == 2 ? month_days(v[0], v[1]) : at == 3 ? 23 : 59;
			v[at] = k & KEY_UP ? (v[at] >= max ? min : v[at] + 1) : (v[at] <= min ? max : v[at] - 1);
			if(v[2] > month_days(v[0], v[1])) v[2] = month_days(v[0], v[1]);
		}
		left = 1;
	}
	t[0] = v[0]; t[1] = v[1]; t[2] = v[2]; t[3] = week_day(v[0], v[1], v[2]); t[4] = v[3]; t[5] = v[4]; t[6] = 0;
	clock_set(t); clock_run(); { u32 w = ticks(); while(ticks() - w < 98304) ; } clock_get(t);	/* a second and a half later: the same minute, and it runs */
	i = from_bcd(t[0]) == v[0] && from_bcd(t[1] & 0x1F) == v[1] && from_bcd(t[2] & 0x3F) == v[2] && from_bcd(t[4] & 0x3F) == v[3] && from_bcd(t[5] & 0x7F) == v[4];
	head("Set the clock"); sign(i && t[6] ? 0 : 2, 8, 34); text(!i ? "The clock did not take it" : t[6] ? "The clock is set and runs" : "Set, but it stands still", 24, 32, i && t[6] ? BLUE : RED);
	if(i && t[6]) { pair("Games", "read it when they start", 58, WHITE); } else pair("Could be", "its battery or crystal", 58, WHITE);
	wait_ab("(A) Done");
}
u8 cart_header[0xC0]; int cart_logo;	/* for sleep.c */
int main(void)
{
	u32 pick, i; u16 k; char s[48];
	for(i = 0; i < 0xC0; i++) cart_header[i] = ((vu16 *)0x08000000)[i / 2] >> (i & 1) * 8;
	cart_logo = cart_header[4] == 0x24 && cart_header[5] == 0xFF && cart_header[0xAC] == 'C' && cart_header[0xAD] == 'C' && cart_header[0xB2] == 0x96;	/* over the cable there is another game */
	/* A kernel may have changed the address of the interrupt handler inside this program (its in-game menu and cheats hang on there) and sit in the
	   card's memory, which goes away when the card changes to its menu mode. So the handler goes in by an address the kernel can't have found. */
	vu32 top = 0x03008000; REG_IME = 0; first_waitcnt = REG_WAITCNT; irqInit(); *(vu32 *)(top - 4) = (u32)IntrMain;
	irqEnable(IRQ_VBLANK); REG_IME = 1; REG_WAITCNT = 0; SetMode(MODE_3 | BG2_ON); setRepeat(20, 5);
#ifdef ALL_PAGES	/* for reading: every problem's screen, one after the other */
	for(i = 1; i < F_COUNT; i++) { problem(i, 1, 1); yes_no("(A) What to do   (B) Menu"); }
#endif
	head("Card check " VERSION); text("Looking which Omega this is ...", 8, 30, WHITE);
	if(!card_find())
	{
		head("Card check " VERSION); text("No EZ-Flash Omega found", 8, 30, RED); text("- This tool is for Omega cards:", 8, 52, WHITE); text("  Omega, Omega DE, Omega DE B", 8, 66, WHITE); text("- Nothing was tested", 8, 84, WHITE);
		while(1) VBlankIntrWait();
	}
	start_page();
	while(1)
	{
		static u32 pg, at;
		head("Card check"); siprintf(s, "%s%s", Card_Name(card.kind), card.sure ? "" : "?"); text(s, 236 - 6 * strlen(s), 2, WHITE);
		box(0, 146, 240, 14, BAR); text("(A) Start    (B) Exit", 32, 147, WHITE); text("page", 200, 147, WHITE); arrow(0, 188, 147, WHITE); arrow(1, 228, 147, WHITE);
		menu_page_draw(pg, at);
		while(1)
		{
			do { VBlankIntrWait(); scanKeys(); k = keysDown() | (keysDownRepeat() & (KEY_UP | KEY_DOWN)); } while(!(k & (KEY_A | KEY_B | KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT | KEY_L | KEY_R)));
			if(k & KEY_A) break;
			if(k & KEY_B) leave();
			if(k & (KEY_LEFT | KEY_L)) { pg = (pg + PAGES - 1) % PAGES; at = 0; menu_page_draw(pg, at); }
			else if(k & (KEY_RIGHT | KEY_R)) { pg = (pg + 1) % PAGES; at = 0; menu_page_draw(pg, at); }
			else if(page[pg].n > 1) { i = at; at = (at + (k & KEY_DOWN ? 1 : page[pg].n - 1)) % page[pg].n; menu_box(pg, i, 0); menu_box(pg, at, 1); }
		}
		pick = page[pg].pick[at];
		if(pick == SET_CLOCK) { set_clock(); continue; }
		long_sd = long_mem = 0; again = 0; while(run(pick)) ;
	}
}
