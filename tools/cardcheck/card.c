#include "card.h"
struct card_facts facts; struct card_verdict card; u16 menu_page = 0x8002; u8 on_card; u32 sd_timeouts, sd_retries;
u8 work[0x8000 + 64] __attribute__((section(".sbss"), aligned(4)));

void reg(u32 a, u16 v)
{
	u16 ime = REG_IME;
	REG_IME = 0;
	R16(0x9fe0000) = 0xd200; R16(0x8000000) = 0x1500; R16(0x8020000) = 0xd200; R16(0x8040000) = 0x1500;
	R16(a) = v;
	R16(0x9fc0000) = 0x1500;
	REG_IME = ime;
}
void rom_page(u16 p) { reg(0x9880000, p); }
void psram_page(u16 p) { reg(0x9860000, p); }
void save_page(u16 p) { reg(0x9C00000, p); }
u16 page_game = 0x0200;
/* The black cards have 1 MB there. Of the blue one and the first Omega nobody knows: with 128 KB alone, every page above would be the player's save once more. So one
   byte in each page is tried, and the two that could be the save's are put back first thing */
int save_pages_there(void)
{
	vu8 *b = (vu8 *)(SAVE_WIN + 0x123); u8 was[2]; int ok = 1, p;
	save_page(0x10); was[1] = *b; save_page(0); was[0] = *b;
	for(p = 0x20; p < 0xF0; p += 0x10) { save_page(p); *b = (u8)(was[(p >> 4) & 1] ^ (p | 5)); }
	for(p = 0x20; p < 0xF0; p += 0x10) { save_page(p); if(*b != (u8)(was[(p >> 4) & 1] ^ (p | 5))) ok = 0; }
	save_page(0x10); if(*b != was[1]) { ok = 0; *b = was[1]; }
	save_page(0); if(*b != was[0]) { ok = 0; *b = was[0]; }
	return ok;
}
static void sd_mode(u16 v) { reg(0x9400000, v); }
/* a chip's ID words: the read-ID command and the reset, nothing that changes the chip */
u16 __attribute__((noinline)) chip_word(u32 base, u32 word)	/* on its own, so harmless.py can read it on its own */
{
	u16 v, ime = REG_IME;
	REG_IME = 0;
	R16(base) = 0xF0; R16(base + 0xAAA) = 0xAA; R16(base + 0x554) = 0x55; R16(base + 0xAAA) = 0x90;
	v = R16(base + word * 2);
	R16(base) = 0xF0;
	REG_IME = ime;
	return v;
}
/* "is this block locked?": the same read-ID command, word 2 of the block. bank: start of the chip's bank (the kernel chip has four, asked one by one) */
u16 __attribute__((noinline)) lock_word(u32 bank, u32 off)
{
	u16 v, ime = REG_IME;
	REG_IME = 0;
	R16(bank) = 0xF0; R16(bank + 0xAAA) = 0xAA; R16(bank + 0x554) = 0x55; R16(bank + 0xAAA) = 0x90;
	v = R16(bank + off + 4);
	R16(bank) = 0xF0;
	REG_IME = ime;
	return v;
}
/* CFI: the chip's own description (sizes, sectors, times). Entered with 98 at word 55, left with F0, like the ID words: nothing is changed */
void __attribute__((noinline)) chip_words(u32 base, u16 *id4, u8 *cfi, u32 n)
{
	static const u8 at[4] = { 0, 1, 0xE, 0xF }; u32 i; u16 ime = REG_IME;
	for(i = 0; i < 4; i++) id4[i] = chip_word(base, at[i]);
	REG_IME = 0;
	R16(base) = 0xF0; R16(base + 0xAA) = 0x98;
	for(i = 0; i < n; i++) cfi[i] = (u8)R16(base + (0x10 + i) * 2);
	R16(base) = 0xF0;
	REG_IME = ime;
}
static u16 firmware_word(void)
{
	u16 v;
	reg(0x9660000, 1); v = R16(0x9E00000); reg(0x9660000, 0);
	return v;
}
void loader_copy(u32 at, void *to, u32 n)
{
	u32 i;
	rom_page(0x8000);
	for(i = 0; i < n / 2; i++) ((u16 *)to)[i] = ROM16[at / 2 + i];
	rom_page(menu_page);
}
static u32 head_sum(void) { u32 i, s = 0; for(i = 0; i < 0xC0 / 2; i++) s = s * 31 + ROM16[i]; return s; }
static int looks_like_a_program(void) { return (ROM16[1] >> 8) == 0xEA && (ROM16[0xB2 / 2] & 0xFF) == 0x96; }
/* Which card? Only the page register is written, and only the places read that every kernel reads. The black cards and the first Omega show their menu with
   page 0x8002, the blue one with page bit 0; the wrong one of the two shows game memory or a NOR game, which harms nothing. A menu is a program, and
   not what the game memory shows (this very program, when it was started like a game). */
int card_find(void)
{
	u32 game, at, found = 0;
	on_card = 0; facts.loader = LOADER_UNREAD;
	page_game = 0x0200; rom_page(PAGE_GAME); game = head_sum();
	rom_page(0x8002);
	if(head_sum() != game && looks_like_a_program()) { menu_page = 0x8002; on_card = 1; }
	else
	{
		rom_page(0x0001);
		if(head_sum() != game && looks_like_a_program()) { menu_page = 0x0001; on_card = 1; page_game = 0x0400; }
	}
	if(!on_card) { rom_page(PAGE_GAME); card.kind = CARD_UNKNOWN; card.sure = 0; return 0; }
	sd_mode(0);
	/* the card can write its save state memory to the SD card by itself, through the list a kernel sent at the start (what sets it off is not known,
	   Torii's notes): an empty list first, so there is no place it could go to */
	game_table(0, 1);
	facts.fpga = firmware_word();
	facts.game_id = chip_word(NOR_WIN, 0xE);
	facts.kernel_id = menu_page == 0x8002 ? chip_word(0x08000000, 0xE) : facts.game_id;
	if(menu_page == 0x8002)
	{
		for(at = 0; at < 0x10000 && !found; at += 0x4000)
		{
			loader_copy(at, work, 0x4000 + CARD_NAME_ROOM);
			found = Card_LoaderNames(work, 0x4000);
		}
		facts.loader = Card_LoaderResult(found);
	}
	card = Card_Identify(&facts);
	return 1;
}
/* ---- SD card ---- */
/* timers 2 and 3 count 1/65536 s while the program runs (clock_run); the longest wait for one answer is kept */
u32 sd_longest, sd_tries = 3;
u32 ticks(void) { u32 h, l; do { h = REG_TM3CNT_L; l = REG_TM2CNT_L; } while(h != REG_TM3CNT_L); return (h << 16) | l; }
void clock_run(void) { REG_TM2CNT_H = 0; REG_TM3CNT_H = 0; REG_TM2CNT_L = 0; REG_TM3CNT_L = 0; REG_TM3CNT_H = TIMER_START | TIMER_COUNT; REG_TM2CNT_H = TIMER_START | 2; }
/* An SD card must answer a read within 0.1 seconds and finish a write within 0.5 (its standard). Worn ones need longer: 0.7 and 3 seconds, then it counts as
   no answer. So a broken card can't hold the test up for minutes. */
static int sd_wait(u32 most)
{
	u32 t = ticks(), d;
	do { if(R16(0x9E00000) != 0xEEE1) { d = ticks() - t; if(d > sd_longest) sd_longest = d; return 0; } } while(ticks() - t < most);
	return 1;
}
static void sd_command(u32 lba, u16 n)
{
	R16(0x9fe0000) = 0xd200; R16(0x8000000) = 0x1500; R16(0x8020000) = 0xd200; R16(0x8040000) = 0x1500;
	R16(0x9600000) = (u16)lba; R16(0x9620000) = (u16)(lba >> 16); R16(0x9640000) = n; R16(0x9fc0000) = 0x1500;
}
u32 cycles(void) { u32 h, l; do { h = REG_TM1CNT_L; l = REG_TM0CNT_L; } while(h != REG_TM1CNT_L); return (h << 16) | l; }
void cycles_run(void) { REG_TM0CNT_H = 0; REG_TM1CNT_H = 0; REG_TM0CNT_L = 0; REG_TM1CNT_L = 0; REG_TM1CNT_H = TIMER_START | TIMER_COUNT; REG_TM0CNT_H = TIMER_START; }
int sd_timed(u32 lba, u32 n, int write, u32 *took, u16 *seen)	/* a write sends what lies in the card's buffer: the caller has read the same sectors just before */
{
	u32 t, i; u16 v = 0, ime = REG_IME;
	REG_IME = 0;
	sd_mode(1); if(write) sd_mode(3);
	t = cycles(); sd_command(lba, (write ? 0x8000 : 0) + n); if(!write) sd_mode(3);
	seen[0] = v = R16(0x9E00000);
	while(v == 0xEEE1 && cycles() - t < 16777216) for(i = 0; i < 64 && v == 0xEEE1; i++) v = R16(0x9E00000);	/* one second, then it counts as no answer */
	*took = cycles() - t; seen[1] = v;
	sd_mode(1); sd_mode(0); REG_IME = ime;
	return v == 0xEEE1;
}
static u16 even[256] __attribute__((section(".sbss"), aligned(4)));
int sd_read(u32 lba, u32 n, void *to)
{
	u32 i, k, tries; u8 *p = to;
	if((u32)to & 1) { for(i = 0; i < n; i++) { if(sd_read(lba + i, 1, even)) return 1; memcpy(p + i * 512, even, 512); } return 0; }
	sd_mode(1);
	for(i = 0; i < n; i += 4)
	{
		k = n - i < 4 ? n - i : 4;
		for(tries = 0; tries < sd_tries; tries++)
		{
			int late;
			sd_command(lba + i, k); sd_mode(3); late = sd_wait(45875); sd_mode(1);
			if(!late) break;
			sd_retries++;
		}
		if(tries == sd_tries) { sd_mode(0); sd_timeouts++; return 1; }
		dmaCopy((void *)0x9E00000, p + i * 512, k * 512);
	}
	sd_mode(0);
	return 0;
}
int sd_write(u32 lba, u32 n, const void *from)
{
	u32 i, k; const u8 *p = from;
	if((u32)from & 1) { for(i = 0; i < n; i++) { memcpy(even, p + i * 512, 512); if(sd_write(lba + i, 1, even)) return 1; } return 0; }
	sd_mode(1); sd_mode(3);
	for(i = 0; i < n; i += 4)
	{
		k = n - i < 4 ? n - i : 4;
		dmaCopy(p + i * 512, (void *)0x9E00000, k * 512);
		sd_command(lba + i, 0x8000 + k);
		if(sd_wait(3 * 65536)) { sd_mode(0); sd_timeouts++; return 1; }
	}
	for(i = 0; i < 3000; i++) __asm__("nop");
	sd_mode(0);
	return 0;
}
void game_table(u32 save, u32 mb)
{
	static u32 g[0x400 / 4] __attribute__((section(".sbss"), aligned(4)));
	memset(g, 0, sizeof g); g[0] = 0xFFFFFFFF; g[0x200 / 4] = 0xFFFFFFFF; g[0x300 / 4] = 0xFFFFFFFF; g[0x1F0 / 4] = mb << 20; g[0x1F4 / 4] = 2; g[0x1F8 / 4] = 1; g[0x1FC / 4] = save;
	reg(0x9420000, 1); dmaCopy(g, (void *)0x9E00000, 0x400); reg(0x9420000, 3); reg(0x9420000, 0);
}
/* what every game start from the SD card does: the FPGA copies the file by itself. No save chip, no state file (both lists end at once). */
u32 fpga_t[3]; u16 fpga_s[4];
u32 fpga_state[64], fpga_states;	/* where the card writes a save state: pairs as for the game, at 0x300 of the list */
u32 fpga_save;	/* the save chip the game will see; 0 = none */
int fpga_copy(const u32 *pairs, u32 runs, u32 bytes, u32 csize)
{
	static u32 t[0x400 / 4] __attribute__((section(".sbss"), aligned(4)));
	u32 i, at;
	memset(t, 0, sizeof t);
	for(i = 0; i < runs * 2; i++) t[i] = pairs[i];
	t[runs * 2] = 0xFFFFFFFF; t[0x200 / 4] = 0xFFFFFFFF; t[0x300 / 4] = 0xFFFFFFFF;
	if(fpga_states) { for(i = 0; i < fpga_states * 2; i++) t[0x300 / 4 + i] = fpga_state[i]; t[0x300 / 4 + i] = 0xFFFFFFFF; }
	t[0x1F0 / 4] = bytes; t[0x1F4 / 4] = 1; t[0x1F8 / 4] = csize; t[0x1FC / 4] = fpga_save;
	reg(0x9420000, 1);
	dmaCopy(t, (void *)0x9E00000, 0x400);
	i = cycles(); fpga_t[0] = fpga_t[1] = 0; reg(0x9420000, 3); fpga_s[0] = R16(0x9E00000);
	for(at = ticks(); R16(0x9E00000) == 0 && ticks() - at < 10 * 65536; ) ;	/* ten seconds, then it will never answer */
	fpga_t[0] = cycles() - i; fpga_s[1] = R16(0x9E00000);
	for(; R16(0x9E00000) == 1 && ticks() - at < 10 * 65536; ) ;
	fpga_t[1] = cycles() - i; fpga_s[2] = R16(0x9E00000);
	reg(0x9420000, 0);
	return ticks() - at >= 10 * 65536;
}
/* ---- clock (S-3511 over the cartridge's three pins), as in EZ-Flash's RTC.c ---- */
#define CK R16(0x080000C4)
#define CK_DIR R16(0x080000C6)
#define CK_ON R16(0x080000C8)
static void clock_out(u32 v) { int l; u16 b; v <<= 1; for(l = 7; l >= 0; l--) { b = (v >> l) & 2; CK = b | 4; CK = b | 4; CK = b | 4; CK = b | 5; } }
static u8 clock_in(void) { int j, l; u32 v = 0; for(l = 0; l < 8; l++) { for(j = 0; j < 5; j++) CK = 4; CK = 5; v |= (u32)(CK & 2) << l; } return (u8)(v >> 1); }
static u8 clock_ask(u32 command, u8 *t, int n)	/* the last of n bytes */
{
	int i; u16 ime = REG_IME; u8 v = 0;
	REG_IME = 0;
	reg(0x96A0000, 1); CK_ON = 1;
	CK = 1; CK_DIR = 7; CK = 1; CK = 5; clock_out((command << 1) | 0x61); CK_DIR = 5;
	for(i = 0; i < n; i++) { v = clock_in(); if(t) t[i] = v; }
	CK_ON = 0;
	REG_IME = ime;
	return v;
}
u8 clock_status(void);
void clock_get(u8 t[7]) { clock_ask(2, t, 7); }
/* sets it: 24 hours a day, then date and time (year, month, day, day of the week, hour, minute, second as numbers) */
static void clock_tell(u32 command, const u8 *b, int n)	/* bytes go out lowest bit first */
{
	int i, l; u16 ime = REG_IME;
	REG_IME = 0;
	reg(0x96A0000, 1); CK_ON = 1;
	CK = 1; CK_DIR = 7; CK = 1; CK = 5; clock_out((command << 1) | 0x60);
	for(i = 0; i < n; i++) for(l = 0; l < 8; l++) { u16 v = (b[i] >> l & 1) << 1; CK = v | 4; CK = v | 4; CK = v | 4; CK = v | 5; }
	CK = 1; CK_ON = 0;
	REG_IME = ime;
}
void clock_set(const u8 v[7]) { u8 b[7], day = 0x40; int i; for(i = 0; i < 7; i++) b[i] = v[i] / 10 << 4 | v[i] % 10; if(clock_status() & 0x80) clock_tell(0, 0, 0); clock_tell(1, &day, 1); clock_tell(2, b, 7); }
u8 clock_status(void) { return clock_ask(1, 0, 1); }	/* the clock chip's own word about itself: 80 = it was without power, 40 = counts 24 hours. Every game with a clock asks for it */
/* ---- fast loops, in the console's fast memory ---- */
void mem_check(const vu32 *p, u32 words, u32 v, u32 step, struct bad *b, u32 at)	/* judges what the first reading gave: a wrong bit that is right a moment later counts */
{
	u32 i, left, done, diff[8];
	while(words && (left = mem_scan(p, words, v, step, diff)) != 0)
	{
		done = words - left; p += done; at += done * 4; v += done * step;
		for(i = 0; i < 8; i++)
		{
			u32 want = v + i * step;
			if(!diff[i]) continue;
			if(!b->count) b->first = at + i * 4;
			if(b->log && b->count < SPOTS) { b->log[b->count].at = at + i * 4; b->log[b->count].want = want; b->log[b->count].got = want ^ diff[i]; }
			b->count++; b->bits |= diff[i]; b->high |= diff[i] & ~want; b->low |= diff[i] & want;
			if(p[i] == want) b->moving++;
		}
		p += 8; at += 32; v += 8 * step; words = left - 8;
	}
}
u32 CARD_FAST bytes_wrong(const vu8 *at, const u8 *want, u32 n) { u32 d = 0; while(n--) if(*at++ != *want++) d++; return d; }
u32 CARD_FAST sum_rom(const vu32 *p, u32 words, u32 sum)	/* order counts: a moved word shows */
{
	for(; words; words -= 4, p += 4)
	{
		sum = ((sum << 5) | (sum >> 27)) + p[0]; sum = ((sum << 5) | (sum >> 27)) + p[1];
		sum = ((sum << 5) | (sum >> 27)) + p[2]; sum = ((sum << 5) | (sum >> 27)) + p[3];
	}
	return sum;
}
void CARD_FAST bytes_get(const vu8 *from, u8 *to, u32 n) { while(n--) *to++ = *from++; }
void CARD_FAST bytes_put(vu8 *to, const u8 *from, u32 n) { while(n--) *to++ = *from++; }
/* back to the menu: the card's own kernel starts again, as after an in-game reset */
void __attribute__((section(".iwram"), long_call, noinline, target("arm"))) leave_now(u32 page)
{
	R16(0x9fe0000) = 0xd200; R16(0x8000000) = 0x1500; R16(0x8020000) = 0xd200; R16(0x8040000) = 0x1500; R16(0x9880000) = page; R16(0x9fc0000) = 0x1500;
	__asm__ volatile("mov r0, #0xFC\n swi 0x010000\n mov r1, #0x03000000\n add r1, r1, #0x8000\n mov r0, #0\n strb r0, [r1, #-6]\n swi 0x000000\n" : : : "r0", "r1", "r2", "r3");
	while(1) ;
}
void leave(void)
{
	if(on_card) { save_page(0); psram_page(0); sd_mode(0); }
	REG_IME = 0;
	leave_now(on_card ? menu_page : PAGE_GAME);
	while(1) ;
}
