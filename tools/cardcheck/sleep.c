/* sleep.c: "Sleep and start". Two questions that only a real console with a real Omega can answer:
   1. Does the Omega's RAM keep a game while the console is in its deep sleep? Players of other kernels report a white screen after 30 seconds. Once with the cartridge
      left alone, once as games do it: from the game's own code, with the console reading ahead from the cartridge (prefetch) at the moment it falls asleep.
   2. On which line of the picture does the console start a game? The BIOS runs from its very beginning, Nintendo logo and all, and starts a tiny program in the
      Omega's RAM, which looks at the line first of all. This program lies in the Omega's RAM meanwhile, comes back from there and goes on.
   Nothing here writes to a flash chip, to the save memory or to the SD card. */
#include "card.h"
#include "ui.h"
extern u8 cart_header[0xC0]; extern int cart_logo;	/* main.c: this file's own header, as the kernel put it into the Omega's RAM */
extern u32 *line_seen(void) __attribute__((long_call)); extern const u32 tiny_game[], tiny_game_end[];	/* fast.s */
#define KEEP 0x100000	/* where in the Omega's RAM the console's memory waits: 256 KB, then 32 KB */
static u32 seconds(void) { u8 c[7]; clock_get(c); return ((c[4] >> 4 & 3) * 10 + (c[4] & 15)) * 3600 + ((c[5] >> 4) * 10 + (c[5] & 15)) * 60 + (c[6] >> 4 & 7) * 10 + (c[6] & 15); }
void console_keep(void)	/* called by line_seen, with everything that must come back already in the console's memory */
{
	psram_page(0);
	DMA_Copy(3, (void *)0x02000000, (void *)(PSRAM_WIN + KEEP), DMA32);
	DMA_Copy(3, (void *)0x03000000, (void *)(PSRAM_WIN + KEEP + 0x40000), DMA32 | 0x2000);
	rom_page(PAGE_GAME);
}
static int start_line(u32 nr)
{
	u32 n[4], i, *seen, h[4] = { REG_TM0CNT_L, REG_TM1CNT_L, REG_TM2CNT_L, REG_TM3CNT_L };
	psram_page(0);
	for(i = 0; i < 0xC0; i += 2) R16(PSRAM_WIN + i) = i < 4 ? (i ? 0xEA00 : 0x002E) : cart_header[i] | cart_header[i + 1] << 8;	/* b 0xC0, then the logo */
	for(i = 0; tiny_game + i < tiny_game_end; i++) { R16(PSRAM_WIN + 0xC0 + i * 4) = tiny_game[i]; R16(PSRAM_WIN + 0xC2 + i * 4) = tiny_game[i] >> 16; }
	REG_IME = 0; seen = line_seen();	/* the console starts anew in here */
	for(i = 0; i < 4; i++) n[i] = seen[i];
	/* back: the BIOS has cleared every register */
	REG_WAITCNT = 0; rom_page(menu_page);
	REG_TM0CNT_H = REG_TM1CNT_H = REG_TM2CNT_H = REG_TM3CNT_H = 0; REG_TM0CNT_L = h[0]; REG_TM1CNT_L = h[1]; REG_TM2CNT_L = h[2]; REG_TM3CNT_L = h[3];
	REG_TM1CNT_H = TIMER_START | TIMER_COUNT; REG_TM0CNT_H = TIMER_START; REG_TM3CNT_H = TIMER_START | TIMER_COUNT; REG_TM2CNT_H = TIMER_START | 2;
	REG_TM0CNT_L = REG_TM1CNT_L = REG_TM2CNT_L = REG_TM3CNT_L = 0;	/* and from now on they begin at 0 again when they run over */
	SetMode(MODE_3 | BG2_ON); REG_BG2PA = 0x100; REG_BG2PB = 0; REG_BG2PC = 0; REG_BG2PD = 0x100; REG_BG2X = 0; REG_BG2Y = 0;
	irqEnable(IRQ_VBLANK); REG_IME = 1;
	say("M start_line run=%lu line=%lu status=%04lX rounds_to_next_line=%lu", nr, n[0], n[1], n[2]);
	return n[0];
}
static void nap(int as_game, struct bad *b, u32 *slept)
{
	u16 w = REG_WAITCNT, lcd = REG_DISPCNT, ie = REG_IE; u32 t0, t1;
	if(as_game) { u32 i; psram_page(0); for(i = 0; i < 32; i += 2) R16(PSRAM_WIN + 0x200 + i) = i == 0 ? 0xDF03 : i == 2 ? 0x4770 : 0x46C0; }	/* swi 3 (Stop); bx lr */
	do { VBlankIntrWait(); scanKeys(); } while(keysHeld());
	t0 = seconds();
	VBlankIntrWait(); REG_DISPCNT = lcd | 0x80; REG_IME = 0; REG_IE = IRQ_KEYPAD; REG_KEYCNT = KEY_START | 0x4000; REG_IF = 0xFFFF;
	rom_page(PAGE_GAME);
	if(as_game) { REG_WAITCNT = 0x4317; ((void (*)(void))0x08000201)(); }
	else __asm__ volatile("swi 3" : : : "r0", "r1", "r2", "r3", "lr", "memory");
	REG_WAITCNT = w; rom_page(menu_page);
	REG_IF = 0xFFFF; REG_KEYCNT = 0; REG_IE = ie; REG_IME = 1; REG_DISPCNT = lcd;
	t1 = seconds(); *slept = t1 >= t0 ? t1 - t0 : t1 + 86400 - t0;
	if(as_game) { u32 i; psram_page(0); for(i = 0; i < 32; i += 2) { u16 v = i == 0 ? 0xDF03 : i == 2 ? 0x4770 : 0x46C0; if(R16(PSRAM_WIN + 0x200 + i) != v) b->count++; } for(i = 0; i < 8; i++) { u32 v = 0x69C3A55A + (0x80 + i) * STEP; ((vu32 *)(PSRAM_WIN + 0x200))[i] = v; } }	/* its place gets the pattern back */
}
int sleep_test(void)	/* how many words the RAM forgot */
{
	static const char *const how[2] = { "alone", "as_game" }; u32 i, slept, wrong = 0; int l[3];
	/* the sleep */
	for(i = 0; i < 2; i++)
	{
		struct bad b = { 0 };
		const char *name = i ? "Sleep, as in a game" : "Sleep";
		test(name); limit = ticks() + 900 * 65536; mem_step = 0; mem_all = 64;
		if(!mem_write(0x69C3A55A, STEP)) { end(3, "stopped"); return wrong; }
		head(i ? "Sleep test 2 of 2" : "Sleep test 1 of 2");
		text_at("Press (A): the screen goes blank.", 8, 30, WHITE); text_at("Then wait at least 1 minute.", 8, 48, WHITE); text_at("Then press START.", 8, 66, WHITE);
		text_at("Leave the console on all the time.", 8, 94, GREY);
		if(!yes_no("(A) Sleep now   (B) Leave out")) { test_line(name); say("M sleep how=%s left_out", how[i]); end(3, "left out"); continue; }
		nap(i, &b, &slept); test_line(name); mem_step = 32;
		mem_game(&b, 0x69C3A55A, STEP); wrong += b.count;
		say("M sleep how=%s seconds=%lu wrong=%lu bits=%08lX high=%08lX low=%08lX moving=%lu first=%07lX", how[i], slept, b.count, b.bits, b.high, b.low, b.moving, b.first);
		end(b.count ? 2 : slept < 50 ? 1 : 0, b.count ? "%lu wrong" : "%lu s", b.count ? b.count : slept); report_now();
	}
	/* the start */
	test("Start of a game");
	if(!cart_logo) { say("M start_line none: not started from the Omega's RAM"); end(3, "not possible"); return wrong; }
	head("Start of a game"); text_at("The console starts 3 times now.", 8, 30, WHITE); text_at("You'll see the Nintendo logo.", 8, 48, WHITE); text_at("Just wait, press nothing.", 8, 66, WHITE);
	if(!yes_no("(A) Go on   (B) Leave out")) { test_line("Start of a game"); say("M start_line left_out"); end(3, "left out"); return wrong; }
	do { VBlankIntrWait(); scanKeys(); } while(keysHeld());
	say("(if this is the last line, the console did not come back from its start)"); report_now(); report_back();
	for(i = 0; i < 3; i++) l[i] = start_line(i + 1);
	test_line("Start of a game"); end(l[0] == l[1] && l[1] == l[2] ? 0 : 1, l[0] == l[1] && l[1] == l[2] ? "line %d" : "%d, %d, %d", l[0], l[1], l[2]);
	return wrong;
}
