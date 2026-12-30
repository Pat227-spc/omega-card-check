/* measure.c: "Omega report". It reads and takes times. What it writes: the game memory and the save state memory (both
   forget when the power goes), its own test file on the SD card, and the save memory only when no save is in it, which is then put back. */

#include "card.h"
#include "ui.h"
static u32 *const t = (u32 *)save_was;	/* room for 8,000 times */
static int by_size(const void *a, const void *b) { u32 x = *(const u32 *)a, y = *(const u32 *)b; return x < y ? -1 : x > y; }
static void spread(const char *what, u32 n, u32 count)	/* of count times: least, middle, 90 and 99 of 100, most */
{
	unsigned long long sum = 0; u32 i;
	if(!count) { say("M %s n=%lu count=0", what, n); return; }
	for(i = 0; i < count; i++) sum += t[i];
	qsort(t, count, 4, by_size);
	say("M %s n=%lu count=%lu avg=%lu min=%lu p50=%lu p90=%lu p99=%lu max=%lu", what, n, count, (u32)(sum / count), t[0], t[count / 2], t[count * 9 / 10], t[count * 99 / 100], t[count - 1]);
}
static void hex(char *s, const u8 *b, u32 n) { u32 i; for(i = 0; i < n; i++) siprintf(s + i * 2, "%02X", b[i]); s[n * 2] = 0; }
static u32 hash(u32 a, u32 n) { u32 i, h = 0x811C9DC5; for(i = 0; i < n; i += 2) h = (h ^ R16(a + i)) * 0x01000193; return h; }

/* ---- the chips: who they are, how they describe themselves, which of their blocks are locked ---- */
static void locks(const char *name, u32 chip)	/* chip 0: kernel chip through page 0x8000 (from its first byte, boot loader included); 1: game chip */
{
	char s[190]; u32 n = 0, i, run = 0, count = 0, blocks = chip ? 518 : 142; u16 was = 0xFFFF; s[0] = 0;
	for(i = 0; i < blocks; i++)
	{
		u32 at, base, off; u16 v;
		if(chip) { at = i < 4 ? i * 0x8000 : i < 514 ? (i - 3) * 0x20000 : 0x3FE0000 + (i - 514) * 0x8000; off = at & 0x7FFFFF; rom_page(menu_page == 0x8002 ? 0x8002 + (at >> 23) * 0x1000 : 1 + (at >> 23) * 0x1000); base = NOR_WIN; }
		else { at = i < 8 ? i * 0x2000 : i < 134 ? (i - 7) * 0x10000 : 0x7F0000 + (i - 134) * 0x2000; off = at; rom_page(0x8000); base = 0x08000000; }
		v = lock_word(base + (off & ~0xFFFFFu), off & 0xFFFFF);
		if(v & 1) count++;
		if(v != was) { if(n < 150) n += siprintf(s + n, "%s%lu:%04X", n ? "," : "", i, v); was = v; run++; }
	}
	rom_page(menu_page);
	say("M locks %s blocks=%lu locked=%lu runs=%lu %s", name, blocks, count, run, s);
}
static void m_chips(void)
{
	u16 id[4]; u8 cfi[80]; char h[164]; u32 k; static const char *const name[2] = { "kernel", "game" };
	test("Chips");
	for(k = menu_page == 0x8002 ? 0 : 1; k < 2; k++)
	{
		chip_words(k ? NOR_WIN : 0x08000000, id, cfi, 80); hex(h, cfi, 80);
		say("M id %s=%04X,%04X,%04X,%04X", name[k], id[0], id[1], id[2], id[3]); say("M cfi %s=%s", name[k], h); bar(k * 2 + 1, 4); locks(name[k], k); bar(k * 2 + 2, 4);
	}
	say("M card kind=%d sure=%d fpga=%04X loader=%d", card.kind, card.sure, facts.fpga, facts.loader);
	end(0, "");
}
/* ---- the boot loader: does it hold its file's name as plain text? (the card is told apart by that) ---- */
static void m_loader(void)
{
	u32 at, i, k, n = 0; char s[40];
	test("Loader's file name");
	if(menu_page != 0x8002) { end(3, ""); return; }
	for(at = 0; at < 0x40000; at += 0x4000)
	{
		loader_copy(at, work, 0x4000 + 40);
		if(at < 0x10000 || work[0] != 0xFF) { u32 h = 0x811C9DC5; for(i = 0; i < 0x4000; i++) h = (h ^ work[i]) * 0x01000193; if(at < 0x10000) say("M loader at=%05lX hash=%08lX", at, h); }
		for(i = 1; i < 0x4000 && n < 6; i++) if(!strncasecmp((char *)work + i, ".bin", 4) || !strncasecmp((char *)work + i, "kernel", 6))
		{
			for(k = i; k > 0 && i - k < 20 && work[k - 1] > 32 && work[k - 1] < 127; k--) ;
			for(u32 c = 0; c < 36; c++) { s[c] = work[k + c] > 31 && work[k + c] < 127 ? work[k + c] : 0; if(!s[c]) break; } s[36] = 0;
			say("M loader_text at=%05lX %s", at + k, s); n++; i += 12;
		}
		bar(at, 0x40000);
	}
	end(0, "");
}
/* ---- what the pages of the card show: page register against the first bytes of three windows. Only values that EZ-Flash's own kernels use, and the
   steps between them. No made-up ones: a value that switches on two chips at once could make them work against each other. 0x0201 to 0x0280: the page of the
   game memory with other low bits, which only say where in a chip, never which chip. If they move the start, a game could be put where a weak chip is good. ---- */
static void m_pages(void)
{
	static const u16 black[] = { 0x8000, 0x8001, 0x8002, 0x8003, 0x8004, 0x8010, 0x8020, 0x803E, 0x9002, 0xA002, 0xB002, 0xC002, 0xD002, 0xE002, 0xF002, 0x0200, 0x0201, 0x0208, 0x0240, 0x0280, 0x0000, 0x0001, 0x0002, 0x0010, 0x0040, 0x0100, 0x01FF, 0 };
	static const u16 blue[] = { 0x0001, 0x1001, 0x2001, 0x3001, 0x4001, 0x5001, 0x6001, 0x7001, 0x8001, 0x9001, 0xF001, 0x0400, 0x0401, 0x0200, 0x0000, 0x0002, 0x0010, 0x0040, 0x0100, 0 };
	const u16 *page = menu_page == 0x8002 ? black : blue; u32 i, k, n = menu_page == 0x8002 ? 27 : 17;
	test("Pages");
	for(k = 0; k < 4; k++) { psram_page(k * 0x1000); for(i = 0; i < 8; i++) mem_fill((vu32 *)(PSRAM_WIN + i * 0x100000), 64, 0xC0DE0000 + k * 256 + i * 16, 1); } psram_page(0);	/* the game memory: every megabyte says where it is */
	for(i = 0; i < n; i++)
	{
		u32 a, b, c, d; rom_page(page[i]);
		a = hash(0x08000000, 64); b = hash(0x08020000, 64); c = hash(0x08800000, 64); d = hash(0x09000000, 64);
		rom_page(menu_page); say("M page %04X 0800=%08lX 0802=%08lX 0880=%08lX 0900=%08lX", page[i], a, b, c, d); bar(i + 1, n);
	}
	end(0, "");
}
/* ---- the lock in front of the card's registers: which of its writes does the card check? Tried on the game memory's page, which harms nothing ---- */
static void m_lock(void)
{
	static const struct { const char *what; u32 a[4]; u16 v[4]; u8 commit; } way[] = {
		{ "none", { 0, 0, 0, 0 }, { 0, 0, 0, 0 }, 0 }, { "right", { 0x9fe0000, 0x8000000, 0x8020000, 0x8040000 }, { 0xD200, 0x1500, 0xD200, 0x1500 }, 1 }, { "no_end", { 0x9fe0000, 0x8000000, 0x8020000, 0x8040000 }, { 0xD200, 0x1500, 0xD200, 0x1500 }, 0 },
		{ "no_1st", { 0, 0x8000000, 0x8020000, 0x8040000 }, { 0, 0x1500, 0xD200, 0x1500 }, 1 }, { "no_2nd", { 0x9fe0000, 0, 0x8020000, 0x8040000 }, { 0xD200, 0, 0xD200, 0x1500 }, 1 }, { "no_3rd", { 0x9fe0000, 0x8000000, 0, 0x8040000 }, { 0xD200, 0x1500, 0, 0x1500 }, 1 },
		{ "no_4th", { 0x9fe0000, 0x8000000, 0x8020000, 0 }, { 0xD200, 0x1500, 0xD200, 0 }, 1 }, { "value", { 0x9fe0000, 0x8000000, 0x8020000, 0x8040000 }, { 0xD201, 0x1500, 0xD200, 0x1500 }, 1 }, { "order", { 0x8000000, 0x9fe0000, 0x8020000, 0x8040000 }, { 0x1500, 0xD200, 0xD200, 0x1500 }, 1 },
		{ "place", { 0x9fe0000, 0x8000002, 0x8020000, 0x8040000 }, { 0xD200, 0x1500, 0xD200, 0x1500 }, 1 } };
	u32 i, k; vu32 *w = (vu32 *)PSRAM_WIN; char s[160]; u32 n = 0; u16 ime;
	test("Register lock"); s[0] = 0;
	for(i = 0; i < sizeof way / sizeof *way; i++)
	{
		psram_page(0x1000); w[0] = 0x22222222; psram_page(0); w[0] = 0x11111111;
		ime = REG_IME; REG_IME = 0;
		for(k = 0; k < 4; k++) if(way[i].a[k]) R16(way[i].a[k]) = way[i].v[k];
		R16(0x9860000) = 0x1000; if(way[i].commit) R16(0x9fc0000) = 0x1500;
		k = w[0]; R16(0x9fc0000) = 0x1500; REG_IME = ime; psram_page(0);
		n += siprintf(s + n, " %s=%s", way[i].what, k == 0x22222222 ? "opens" : k == 0x11111111 ? "locked" : "other");
	}
	say("M lock%s", s); end(0, "");
}
/* ---- how the other memory windows answer ---- */
static void m_bus(void)
{
	u32 i, k, n; u16 a[6]; static const u32 place[] = { 0x08000000, 0x08000200, 0x08012340, 0x08800000, 0x09000000, 0x09400000, 0x09E00000, 0x09E00800 }; vu16 *w = (vu16 *)PSRAM_WIN; char s[190];
	test("Bus corners");
	say("M eeprom_window menu=%04X,%04X,%04X", R16(0x0D000000), R16(0x0D800000), R16(0x0DFFFF00));
	reg(0x96A0000, 0); a[0] = R16(0x080000C4); a[1] = R16(0x080000C6); a[2] = R16(0x080000C8); reg(0x96A0000, 1); a[3] = R16(0x080000C4); a[4] = R16(0x080000C6); a[5] = R16(0x080000C8);
	say("M clock_port off=%04X,%04X,%04X on=%04X,%04X,%04X", a[0], a[1], a[2], a[3], a[4], a[5]); bar(1, 5);
	/* the card in SD mode: what do the other windows show? The buffer gets a pattern of its own first (nothing is sent to the SD card) */
	for(i = 0; i < 1024; i++) ((u16 *)work)[i] = 0x4000 + i;
	reg(0x9400000, 1); dmaCopy(work, (void *)0x9E00000, 2048);
	for(n = 0, i = 0; i < 8; i++) { u16 v = R16(place[i]); n += siprintf(s + n, " %08lX=%04X", place[i], v); }
	for(k = i = 0; i < 1024; i++) if(R16(0x9E00000 + i * 2) != 0x4000 + i) k++;
	reg(0x9400000, 0); say("M sd_mode%s buffer_wrong=%lu", s, k);
	reg(0x9400000, 3); for(n = 0, i = 0; i < 8; i++) { u16 v = R16(place[i]); n += siprintf(s + n, " %08lX=%04X", place[i], v); } reg(0x9400000, 1); reg(0x9400000, 0); say("M sd_mode3%s", s);	/* the mode in which it says busy or ready */
#ifdef FOR_TORII	
	k = 0x4444;
#else
	w[8] = 0x3333; reg(0x9400000, 1); w[8] = 0x4444; reg(0x9400000, 0); k = w[8];	/* does a write into the game memory land while the card is in SD mode? */
#endif
	reg(0x9400000, 1); R16(0x9E00000) = 0x1111; R16(0x9E00002) = 0x2222; *(vu8 *)0x9E00001 = 0xAB; *(vu8 *)0x9E00002 = 0xCD; a[0] = R16(0x9E00000); a[1] = R16(0x9E00002); reg(0x9400000, 0);
	say("M sd_mode_write psram=%s byte_in_buffer=%04X,%04X", k == 0x4444 ? "lands" : k == 0x3333 ? "lost" : "other", a[0], a[1]); bar(2, 5);
	/* single bytes into the game memory; and a DMA from the card to the card */
	w[0] = 0x1111; w[1] = 0x2222; *(vu8 *)(PSRAM_WIN + 1) = 0xAB; *(vu8 *)(PSRAM_WIN + 2) = 0xCD; say("M byte_write psram=%04X,%04X", w[0], w[1]);
	/* a copy from the card to the card by DMA: measured once, the target stayed as it was, so its words went somewhere else. Here both ends lie in the
	   game memory: wherever they go, no flash chip is near */
	for(i = 0; i < 256; i++) { w[i] = 0x7700 + i; w[0x8000 + i] = 0x6600 + i; }
	DMA_Copy(3, (void *)(PSRAM_WIN + 0x10000), (void *)PSRAM_WIN, DMA16 | 64);
	for(n = k = 0, i = 0; i < 256; i++) { if(w[i] != 0x7700 + i) n++; if(w[i] == 0x6600 + i) k++; }
	a[0] = n; a[1] = k; for(n = 0, k = 256, i = 0; i < 256; i++) if(w[0x8000 + i] != 0x6600 + i) { if(!n) k = i; n++; }
	say("M dma_card_to_card target_changed=%u right=%u source_changed=%lu from=%lu target=%04X,%04X,%04X source=%04X,%04X,%04X", a[0], a[1], n, k, w[0], w[1], w[2], w[0x8000], w[0x8001], w[0x8002]); bar(3, 5);
	/* the save memory's pages: two of its bits are not wired? Only in the part without battery */
	if(!save_pages_there()) { say("M save_pages none"); end(0, ""); return; }
	for(i = 0x20; i < 0x100; i += 0x10) { save_page(i); *(vu8 *)(SAVE_WIN + 0x123) = i | 5; }
	for(n = 0, i = 0x20; i < 0x130; i += 0x10) { save_page(i); n += siprintf(s + n, "%s%02X", n ? "," : "", *(vu8 *)(SAVE_WIN + 0x123)); }
	save_page(0x21); n = *(vu8 *)(SAVE_WIN + 0x123); save_page(0x28); k = *(vu8 *)(SAVE_WIN + 0x123); save_page(0); say("M save_pages 20..120=%s odd21=%02lX half28=%02lX", s, n, k); end(0, "");
}
/* ---- what a game sees: behind its own end, in the EEPROM window, at the clock's port, and can it write over itself? The game memory holds marks (5000 + the
   number of the 64 KB they lie in), nothing is loaded ---- */
static int eeprom_there(u32 save, u32 off)	/* does the EEPROM answer at this place, or the game's own data? */
{
	u16 v; u32 page = (off >> 23) * 0x1000;
	psram_page(page); R16(PSRAM_WIN + (off & 0x7FFFFE)) = 0x5A5A; psram_page(0); game_table(save, 32); rom_page(PAGE_GAME); v = R16(0x08000000 + off); rom_page(menu_page); return v != 0x5A5A;
}
static void m_window(void)
{
	static const struct { const char *what; u32 save, mb; } as[] = { { "none_1M", 0, 1 }, { "sram_1M", 0x11008000, 1 }, { "eeprom6_1M", 0x21000200, 1 }, { "eeprom14_16M", 0x22002000, 16 }, { "eeprom14_32M", 0x22002000, 32 }, { "flash_32M", 0x31020000, 32 }, { "eeprom23_1M", 0x23002000, 1 }, { "eeprom23_32M", 0x23002000, 32 } };
	static const u32 at[] = { 0x08000010, 0x080FFFE0, 0x08100000, 0x08200000, 0x08800000, 0x08FFFFE0, 0x09000000, 0x09800000, 0x09FFFEE0, 0x0A000000, 0x0C100000, 0x0D000000, 0x0D800000, 0x0DFFFEE0, 0x0DFFFF00 };
	u32 i, k, n, count = sizeof at / sizeof *at; char s[170]; u16 a[15];
	test("What a game sees");
	for(k = 0; k < count; k++) { n = at[k] & 0x1FFFFFF; psram_page((n >> 23) * 0x1000); for(i = 0; i < 16; i++) R16(PSRAM_WIN + (n & 0x7FFFFF) + i * 2) = 0x5000 | n >> 16; }
	psram_page(0); for(i = 0; i < 8; i++) R16(PSRAM_WIN + 0xC0 + i * 2) = 0x5AC0 + i * 2;
	R16(PSRAM_WIN + 0x100) = 0x5B00; psram_page(0x2000); R16(PSRAM_WIN + 0x100) = 0x5B01; psram_page(0);
	for(k = 0; k < sizeof as / sizeof *as; k++)
	{
		game_table(as[k].save, as[k].mb); rom_page(PAGE_GAME); for(i = 0; i < count; i++) a[i] = R16(at[i]); rom_page(menu_page);
		for(n = 0, i = 0; i < count; i++) n += siprintf(s + n, "%s%04X", i ? "," : "", a[i]); say("M window %s=%s", as[k].what, s); bar(k + 1, 10);
	}
	/* how far does the EEPROM's window go? E = it answers there, R = the game's own data shows. Both ways to ask for it: 0x09000000 up and 0x0D000000 up */
	{
		static const u32 off[] = { 0x1000000, 0x1000100, 0x1000FFE, 0x1002000, 0x1008000, 0x100FFFE, 0x1010000, 0x1020000, 0x1040000, 0x1100000, 0x1400000, 0x1800000, 0x1FF0000, 0x1FFFE00, 0x1FFFEFE, 0x1FFFF00, 0x1FFFFFE };
		u32 m = sizeof off / sizeof *off;
		for(i = 0; i < m; i++) { psram_page((off[i] >> 23) * 0x1000); R16(PSRAM_WIN + (off[i] & 0x7FFFFE)) = 0x5A5A; } psram_page(0);
		for(k = 0; k < 5; k++)
		{
			static const u32 t[5][2] = { { 0x21000200, 1 }, { 0x22002000, 1 }, { 0x22002000, 32 }, { 0x23002000, 1 }, { 0x23002000, 32 } }; char e[2][20];
			game_table(t[k][0], t[k][1]); rom_page(PAGE_GAME); for(n = 0; n < 2; n++) { for(i = 0; i < m; i++) { u16 v = R16((n ? 0x0C000000 : 0x08000000) + off[i]); e[n][i] = v == 0x5A5A ? 'R' : v < 2 ? 'E' : '?'; } e[n][m] = 0; } rom_page(menu_page);
			say("M eeprom_at %02lX_%luM 09=%s 0D=%s", t[k][0] >> 24, t[k][1], e[0], e[1]);
		}
		/* and where exactly it begins and ends: halfway between a place that is the game's and one that is the EEPROM's, again and again */
		for(k = 0; k < 3; k++)
		{
			static const u32 save[3] = { 0x21000200, 0x22002000, 0x23002000 }; u32 lo = k < 2 ? 0x0FFF000 : 0x1800000, mid = k < 2 ? 0x1000100 : 0x1FFFF00, hi = k < 2 ? 0x1400000 : 0x1FFFFFE, a = mid, b = mid;
			while(a - lo > 2) { u32 m = (lo + a) / 2 & ~1u; if(eeprom_there(save[k], m)) a = m; else lo = m; }
			if(eeprom_there(save[k], hi)) b = hi; else while(hi - b > 2) { u32 m = (hi + b) / 2 & ~1u; if(eeprom_there(save[k], m)) b = m; else hi = m; }
			say("M eeprom_range %02lX from=%07lX to=%07lX", save[k] >> 24, a, b + 2);
		}
	}
	game_table(0x11008000, 1);
	for(k = 0; k < 2; k++)	/* the clock off, on; its port closed, open */
	{
		reg(0x96A0000, k); rom_page(PAGE_GAME); for(i = 0; i < 3; i++) a[k * 6 + i] = R16(0x080000C4 + i * 2); R16(0x080000C8) = 1; for(i = 0; i < 3; i++) a[k * 6 + 3 + i] = R16(0x080000C4 + i * 2); R16(0x080000C8) = 0; rom_page(menu_page);
	}
	for(n = 0, i = 0; i < 12; i++) n += siprintf(s + n, "%s%04X", i % 3 ? "," : i == 0 ? " off=" : i == 3 ? " off_open=" : i == 6 ? " on=" : " on_open=", a[i]);
	say("M clock_port_game%s", s);
	rom_page(PAGE_GAME); R16(0x08000100) = 0x1234; R16(0x09000100) = 0x1234; a[0] = R16(0x08000100); a[1] = R16(0x09000100); rom_page(menu_page);
	say("M game_write 0800=%04X 0900=%04X", a[0], a[1]); say("M clock_status %02X", clock_status());
	game_table(0, 1); end(0, "");
}
/* ---- which speeds does every part take without mistakes? ---- */
static void m_speeds(void)
{
	static const u8 first[4] = { 4, 3, 2, 8 }; u32 c, k, sum[4]; u16 was = REG_WAITCNT;
	test("Speeds"); say("M waitcnt start=%04X", first_waitcnt); limit = ticks() + 60 * 65536;
	psram_page(0); mem_fill((vu32 *)PSRAM_WIN, 0x40000, 0x5A5A3C3C, STEP); mem_fill((vu32 *)(PSRAM_WIN + 0x100000), 0x40000, ~0x5A5A3C3Cu, 0u - STEP);
	sum[0] = sum_rom((vu32 *)0x08000000, 0x40000, 0); sum[1] = sum_rom((vu32 *)NOR_WIN, 0x40000, 0);
	for(c = 0; c < 8; c++)
	{
		struct bad b = { 0 }, g = { 0 }; u32 r;
		for(r = 0; r < 3; r++)
		{
			REG_WAITCNT = c << 2; mem_check((vu32 *)PSRAM_WIN, 0x40000, 0x5A5A3C3C, STEP, &b, 0); mem_check((vu32 *)(PSRAM_WIN + 0x100000), 0x40000, ~0x5A5A3C3Cu, 0u - STEP, &b, 0);
			REG_WAITCNT = was; rom_page(PAGE_GAME); REG_WAITCNT = c << 2; mem_check((vu32 *)0x08000000, 0x40000, 0x5A5A3C3C, STEP, &g, 0); mem_check((vu32 *)0x08100000, 0x40000, ~0x5A5A3C3Cu, 0u - STEP, &g, 0); REG_WAITCNT = was; rom_page(menu_page);
		}
		REG_WAITCNT = c << 2; sum[2] = sum_rom((vu32 *)0x08000000, 0x40000, 0); sum[3] = sum_rom((vu32 *)NOR_WIN, 0x40000, 0); REG_WAITCNT = was;
		say("M speed %u/%u menu_wrong=%lu moving=%lu bits=%08lX game_wrong=%lu moving=%lu bits=%08lX words=1572864 kernel_chip=%s game_chip=%s", first[c & 3], c & 4 ? 1 : 2, b.count, b.moving, b.bits, g.count, g.moving, g.bits, sum[0] == sum[2] ? "same" : "differs", sum[1] == sum[3] ? "same" : "differs");
		if(bar(c + 1, 12)) break;
	}
	for(c = 0; c < 4; c++)	/* save memory and state memory: read at every speed, against the slowest */
	{
		u32 wrong[2] = { 0, 0 }, p, i;
		for(p = 0; p < 2; p++) for(k = 0; k < 4; k++)
		{
			save_page(p ? 0x20 : 0); REG_WAITCNT = 3; bytes_get((vu8 *)SAVE_WIN, work, 0x4000); REG_WAITCNT = c; bytes_get((vu8 *)SAVE_WIN, work + 0x4000, 0x4000); REG_WAITCNT = was;
			for(i = 0; i < 0x4000; i++) if(work[i] != work[0x4000 + i]) wrong[p]++;
		}
		save_page(0); say("M save_speed %u save_wrong=%lu state_wrong=%lu bytes=65536", first[c], wrong[0], wrong[1]); bar(9 + c, 12);
	}
	end(0, "");
}
/* ---- the clock cycles of plain work ---- */
u32 CARD_FAST loop_rom(const vu16 *p, u32 n) { u32 s = 0; while(n--) s += *p++; return s; }
static volatile u32 sink;
static u32 __attribute__((noinline)) loop_ram(const vu16 *p, u32 n) { u32 s = 0; while(n--) s += *p++; return s; }
#define TIMED(name, work_) { u16 ime = REG_IME; u32 c; REG_IME = 0; c = cycles(); work_; c = cycles() - c; REG_IME = ime; say("M time %s=%lu", name, c); }
static void m_times(void)
{
	u16 was = REG_WAITCNT; u32 a, i; vu16 *line = (vu16 *)0x04000006;
	test("Clock cycles");
	TIMED("nothing", ;)
	TIMED("dma32_ewram_to_vram_4K", DMA_Copy(3, work, (void *)0x06014000, DMA32 | 1024))
	for(i = 0; i < 3; i++)
	{
		static const u16 w[3] = { 0, 0x14, 0x4014 }; static const char *const n[3] = { "4/2", "3/1", "3/1+prefetch" }; char s[48]; REG_WAITCNT = w[i];
		siprintf(s, "dma16_psram_to_ewram_8K_%s", n[i]); TIMED(s, DMA_Copy(3, (void *)PSRAM_WIN, work, DMA16 | 4096))
		siprintf(s, "cpu_psram_4K_%s", n[i]); TIMED(s, sink = loop_rom((vu16 *)PSRAM_WIN, 2048))
		siprintf(s, "cpu_kernel_chip_4K_%s", n[i]); TIMED(s, sink = loop_rom((vu16 *)0x08000000, 2048))
	}
	REG_WAITCNT = was;
	TIMED("code_in_ewram_4K", sink = loop_ram((vu16 *)work, 2048))
	TIMED("save_bytes_2K", bytes_get((vu8 *)SAVE_WIN, work, 2048))
	TIMED("bios_divide_100", for(i = 0; i < 100; i++) a = Div(1000000 + i, 7); (void)a)
	while(*line != 160) ; while(*line == 160) ; while(*line != 160) ;
	TIMED("one_picture", { while(*line == 160) ; while(*line != 160) ; })
	say("M console bios=%08lX", BiosCheckSum()); end(0, "");
}
/* ---- SD card ---- */
#define GIVE_UP 8u	/* that many requests without an answer: enough seen */
static void m_sd(void)
{
	u32 n, i, c, all = fs.database + (fs.n_fatent - 2) * fs.csize, lba, late = 0; u16 seen[2], v[6] = { 0 }; UINT w; FRESULT r; char s[60]; u32 nv = 0;
	test("SD card times");
	if(!sd_ok) { end(3, ""); return; }
#define SEEN(x) { u32 q; for(q = 0; q < nv && v[q] != (x); q++) ; if(q == nv && nv < 6) v[nv++] = (x); }
	for(n = 1; n <= 4; n++)
	{
		for(c = i = 0; i < 500 && late < GIVE_UP; i++) { if(sd_timed((u32)(((unsigned long long)((i + n * 1000) * 2654435769u) * (all - 4)) >> 32), n, 0, &t[c], seen)) late++; else c++; SEEN(seen[0]) SEEN(seen[1]) }
		spread("sd_read_anywhere", n, c); bar(n, 14);
	}
	for(c = i = 0; i < 1500 && late < GIVE_UP; i++) if(!sd_timed(fs.database + i * 4, 4, 0, &t[c], seen)) c++; else late++;
	spread("sd_read_in_order", 4, c); bar(5, 14);
	for(c = i = 0; i < 300 && late < GIVE_UP; i++) if(!sd_timed(fs.database, 1, 0, &t[c], seen)) c++; else late++;
	spread("sd_read_same", 1, c); bar(6, 14);
	r = f_open(&fil, TMP, FA_CREATE_ALWAYS | FA_READ | FA_WRITE);
	for(i = 0; r == FR_OK && i < 64; i++) { memset(work, i, 0x2000); r = f_write(&fil, work, 0x2000, &w); if(w != 0x2000) r = FR_DENIED; }
	if(r == FR_OK) r = f_sync(&fil);
	if(r == FR_OK) for(n = 1; n <= 5; n++)	/* 5: again 4 sectors, but in order */
	{
		u32 z = n > 4 ? 4 : n;
		for(c = i = 0; i < 250 && late < GIVE_UP; i++)
		{
			u32 at = (n > 4 ? i : i * 37) % 250;
			if(f_lseek(&fil, at * 2048 + 1) != FR_OK) break;
			if(fil.clust < 2 || fil.clust >= fs.n_fatent) break;	/* only ever into this test's own file */
			lba = fs.database + (fil.clust - 2) * fs.csize + (at * 4 & (fs.csize - 1)); if(fs.csize < 4 && z > fs.csize) break;
			if(sd_read(lba, z, work)) break;	/* the card's buffer now holds these sectors: they are written back as they are */
			if(!sd_timed(lba, z, 1, &t[c], seen)) c++; else late++;
			SEEN(seen[0]) SEEN(seen[1])
		}
		spread(n > 4 ? "sd_write_in_order" : "sd_write_anywhere", z, c); bar(6 + n, 14);
	}
	/* how long is the SD card busy after a write, when the next thing is a read? */
	if(r == FR_OK) { for(c = i = 0; i < 100 && late < GIVE_UP; i++) { u32 x; if(f_lseek(&fil, (i * 37 % 250) * 2048 + 1) != FR_OK || fil.clust < 2 || fil.clust >= fs.n_fatent) break; lba = fs.database + (fil.clust - 2) * fs.csize; if(sd_read(lba, 1, work)) break; if(sd_timed(lba, 1, 1, &x, seen)) late++; if(!sd_timed(fs.database + i * 8, 1, 0, &t[c], seen)) c++; } spread("sd_read_after_write", 1, c); }
	f_close(&fil); f_unlink(TMP);
	for(n = 0, i = 0; i < nv; i++) n += siprintf(s + n, "%s%04X", i ? "," : "", v[i]);
	say("M sd_status seen=%s late=%lu", s, late); if(late >= GIVE_UP) end(2, "no answer %lu times", late); else end(0, "");
}
static void m_loading(void)	/* the card fills the game memory by itself, as at every game start: only reads the SD card */
{
	static const u16 kb[6] = { 32, 256, 1024, 4096, 16384, 4096 }; u32 pairs[128], i, k, bad;
	test("Loading speed");
	if(!sd_ok || (fs.n_fatent - 2) * fs.csize < 90000) { end(3, ""); return; }
	for(i = 0; i < 6; i++)
	{
		u32 n = i < 5 ? 1 : 60, size = kb[i], part = (size * 2 / n) & ~7u;
		for(k = 0; k < n; k++) { pairs[k * 2] = k * part; pairs[k * 2 + 1] = fs.database + (n > 1 ? k * ((part / fs.csize + 2) * fs.csize) : 0); }
		if(n > 1 && pairs[n * 2 - 1] + size * 2 > fs.database + (fs.n_fatent - 2) * fs.csize) break;
		bad = fpga_copy(pairs, n, size * 1024, fs.csize);
		say("M load kb=%lu pieces=%lu first=%lu done=%lu status=%04X,%04X,%04X%s", size, n, fpga_t[0], fpga_t[1], fpga_s[0], fpga_s[1], fpga_s[2], bad ? " never_finished" : ""); bar(i + 1, 7);
	}
	{	/* does a list that begins at 4 MB put the file there and leave the start alone? */
		vu16 *w = (vu16 *)PSRAM_WIN; u32 a = 0, b = 0; pairs[0] = 0x2000; pairs[1] = fs.database; psram_page(0);
		for(i = 0; i < 0x4000; i++) { w[i] = 0x1234 + i; w[0x200000 + i] = 0x4321 ^ i; }
		bad = fpga_copy(pairs, 1, 0x400000 + 0x8000, fs.csize);
		for(k = 0; k < 64 && !sd_read(fs.database + k, 1, work); k++) for(i = 0; i < 256; i++) if(w[0x200000 + k * 256 + i] != ((u16 *)work)[i]) a++;
		for(i = 0; i < 0x4000; i++) if(w[i] != (u16)(0x1234 + i)) b++;
		say("M load_at_4M wrong=%lu start_changed=%lu done=%lu%s", a, b, fpga_t[1], bad ? " never_finished" : "");
	}
	end(0, "");
}
/* ---- the save chip as a game sees it. Only when the save memory is empty, and it is put back ---- */
#define S(a) (*(vu8 *)(SAVE_WIN + (a)))
static void flash_command(u8 c) { S(0x5555) = 0xAA; S(0x2AAA) = 0x55; S(0x5555) = c; }
static u32 until(u32 at, u8 want, u32 most) { u32 c = cycles(); while(S(at) != want && cycles() - c < most) ; return cycles() - c; }
static int save_empty(u32 halves) { u32 h, i, k; for(h = 0; h < halves; h++) for(k = 0; k < 4; k++) { save_page(h * 0x10); bytes_get((vu8 *)(SAVE_WIN + k * 0x4000), work, 0x4000); for(i = 0; i < 0x4000; i++) if(work[i] != 0xFF && work[i] != 0) { save_page(0); return 0; } } save_page(0); return 1; }
/* the first 64 KB as they were (32 KB kept in work, 32 KB in save_was): everything below only touches the first 32 */
static u32 save_back(void) { u32 i, d = 0; for(i = 0; i < 0x8000; i++) if(S(i) != work[i]) { d++; S(i) = work[i]; } for(i = 0; i < 0x8000; i++) if(S(0x8000 + i) != save_was[i]) { d++; S(0x8000 + i) = save_was[i]; } return d; }
/* the second 64 KB may hold an older game's data. Nothing below writes there; still, a copy lies on the SD card as long as this runs */
static u32 half_hash(void) { u32 h = 0x811C9DC5, i; save_page(0x10); for(i = 0; i < 0x10000; i++) h = (h ^ S(i)) * 0x01000193; save_page(0); return h; }
static int half_copy(int back)	/* 0 = done */
{
	u32 k; UINT n; FRESULT r = f_open(&fil, SAVE_COPY, back ? FA_READ : FA_CREATE_ALWAYS | FA_WRITE);
	for(k = 0; r == FR_OK && k < 8; k++)
	{
		if(!back) { save_page(0x10); bytes_get((vu8 *)(SAVE_WIN + k * 0x2000), work, 0x2000); save_page(0); }
		r = back ? f_read(&fil, work, 0x2000, &n) : f_write(&fil, work, 0x2000, &n); if(r == FR_OK && n != 0x2000) r = FR_DENIED;
		if(back && r == FR_OK) { save_page(0x10); bytes_put((vu8 *)(SAVE_WIN + k * 0x2000), work, 0x2000); save_page(0); }
	}
	if(f_close(&fil) != FR_OK && r == FR_OK) r = FR_DISK_ERR;
	return r != FR_OK;
}
/* an erase in a game: does it clear the save memory, or does the card only say so? (an erase can leave a byte unchanged) */
static void m_erase(void)
{
	static const u8 old[4] = { 0x11, 0x22, 0x33, 0x44 }; u8 r[12], m[5]; u32 i, c; u16 ime = REG_IME;
	for(i = 0; i < 4; i++) S(0x3000 + i) = old[i]; S(0x4000) = 0x55; S(0x3FFF) = 0x66;
	game_table(0x31020000, 1); REG_IME = 0; rom_page(PAGE_GAME);
	r[0] = S(0x3001); flash_command(0xA0); S(0x3000) = 0x5A; c = cycles(); while(cycles() - c < 2000) ; r[1] = S(0x3000);	/* a byte programmed without an erase before: 5A, or only the bits that both have? */
	flash_command(0x80); S(0x5555) = 0xAA; S(0x2AAA) = 0x55; S(0x3000) = 0x30; r[2] = S(0x3001); until(0x3000, 0xFF, 33554432); r[3] = S(0x3000); r[4] = S(0x3001); r[5] = S(0x3FFF); r[6] = S(0x4000);
	S(0x5555) = 0xF0; c = cycles(); while(cycles() - c < 2000) ; r[7] = S(0x3001); c = cycles(); while(cycles() - c < 1677721) ; r[8] = S(0x3001);
	flash_command(0xA0); S(0x3002) = 0x77; c = cycles(); while(cycles() - c < 2000) ; r[9] = S(0x3002); r[10] = S(0x3001); r[11] = S(0x3003);
	S(0x5555) = 0xF0; rom_page(menu_page); REG_IME = ime; for(i = 0; i < 4; i++) m[i] = S(0x3000 + i); m[4] = S(0x4000);
	say("M flash_erase before=%02X over=%02X at_once=%02X erased=%02X,%02X,%02X next=%02X after_F0=%02X later=%02X program=%02X others=%02X,%02X menu=%02X,%02X,%02X,%02X next=%02X", r[0], r[1], r[2], r[3], r[4], r[5], r[6], r[7], r[8], r[9], r[10], r[11], m[0], m[1], m[2], m[3], m[4]);
}
/* what an erase looks like while it goes on: every change of a byte that is read again and again, with its time; first the erased place, then another one of its block */
static void m_erase_seen(void)
{
	char l[2][80]; u32 k;
	for(k = 0; k < 2; k++)
	{
		u32 at = k ? 0x3001 : 0x3000, n = 0, c, t = 0, o = 0; u8 was = 0, now; u16 ime = REG_IME;
		S(0x3000) = 0x5A; S(0x3001) = 0x22; game_table(0x31020000, 1); REG_IME = 0; rom_page(PAGE_GAME);
		flash_command(0x80); S(0x5555) = 0xAA; S(0x2AAA) = 0x55; S(0x3000) = 0x30; c = cycles();
		while(t < 60000 && n < 7) { now = S(at); t = cycles() - c; if(!n || now != was) { o += siprintf(l[k] + o, "%s%02X@%lu", n ? "," : "", now, t); was = now; n++; } }
		S(0x5555) = 0xF0; rom_page(menu_page); REG_IME = ime; save_back();
	}
	say("M flash_busy erased_place=%s beside=%s", l[0], l[1]);
}
extern void start_as_game(void) __attribute__((long_call)); extern void game_resume(void);	/* fast.s: the BIOS resets the CPU and starts what lies at 0x08000000; that comes back through game_resume */
static void waste(u32 n) { u32 c = cycles(); while(cycles() - c < n) ; }
/* The EEPROM. Earlier versions asked it from the console's memory, right after the page had changed or after a reset, and two cards gave no right answer. A real game is loaded by the
   card's own chip, runs from the cartridge, and asks later. So a tiny real game does it now (game/eeprom.c), with every one of these three things on its own */
#include "eeprom.h"
extern const u8 ee_game[], ee_game_end[];
static u16 ee_bits[96]; static struct ee_job job __attribute__((section(".sbss")));
struct ee_how { const char *name; u8 chip, more; u32 before, between, after; };	/* chip: loaded from the SD card by the card's chip; else put there by the CPU */
static const struct ee_how ee_how[] = { { "chip_1s", 1, 0, 65536, 6554, 6554 }, { "chip_100ms", 1, 0, 6554, 6554, 6554 }, { "chip_10ms", 1, 0, 655, 655, 655 }, { "chip_1ms", 1, 0, 66, 66, 66 }, { "chip_0", 1, 0, 0, 0, 0 }, { "chip_1s_leave_at_once", 1, 0, 65536, 0, 0 },
	{ "cpu_1s", 0, 0, 65536, 6554, 6554 }, { "cpu_10ms", 0, 0, 655, 655, 655 }, { "cpu_0", 0, 0, 0, 0, 0 },
	/* only when none of those got a right answer: what the kernels do besides (1 = clock on, 2 = the flash bank command, 4 = the console's registers reset), and more time */
	{ "chip_clock", 1, 1, 65536, 6554, 6554 }, { "chip_bank", 1, 2, 65536, 6554, 6554 }, { "chip_reset", 1, 4, 65536, 6554, 6554 }, { "chip_all", 1, 7, 65536, 6554, 6554 }, { "chip_all_4s", 1, 7, 4 * 65536, 65536, 65536 } };
#define EE_FIRST 9u
#define EE_HOWS (sizeof ee_how / sizeof *ee_how)
static const u8 ee_data[8] = { 0x12, 0x34, 0x56, 0x78, 0x9A, 0xBC, 0xDE, 0xF1 };
static u32 ee_pairs[34], ee_runs, ee_task, ee_seed;
static void ee_file(void)	/* the tiny game as a file on the SD card, and the sectors it lies in */
{
	u32 at, n = ee_game_end - ee_game; UINT w; FRESULT r = f_open(&fil, TMP, FA_CREATE_ALWAYS | FA_READ | FA_WRITE);
	ee_runs = 0; if(r == FR_OK) r = f_write(&fil, ee_game, n, &w); if(r == FR_OK && w != n) r = FR_DENIED; if(r == FR_OK) r = f_sync(&fil);
	for(at = 0; r == FR_OK && at < n / 512 && ee_runs < 16; at += fs.csize)
	{
		u32 lba; if(f_lseek(&fil, at * 512 + 1) != FR_OK) { ee_runs = 0; break; }
		lba = fs.database + (fil.clust - 2) * fs.csize;
		if(ee_runs && ee_pairs[ee_runs * 2 - 1] + (at - ee_pairs[ee_runs * 2 - 2]) == lba) continue;
		ee_pairs[ee_runs * 2] = at; ee_pairs[ee_runs * 2 + 1] = lba; ee_runs++;
	}
	f_close(&fil);
}
static int ee_run(const struct ee_how *h, u32 save, u32 mb, u32 port, u32 width, u32 known, u32 fresh)	/* 1 = the game ran to its end. The menu's page is back */
{
	vu16 *g = (vu16 *)PSRAM_WIN; u32 i, n = ee_game_end - ee_game, ok = 1; u16 ime = REG_IME, was = REG_WAITCNT;
	psram_page(0); for(i = 0; i < n / 2; i++) g[i] = h->chip ? 0 : ((const u16 *)ee_game)[i];
	if(h->chip) { if(!ee_runs) return 0; fpga_save = save; i = fpga_copy(ee_pairs, ee_runs, n, fs.csize); fpga_save = 0; if(i) return 0; } else game_table(save, mb);
	g[EE_JOB_AT / 2] = (u16)(u32)&job; g[EE_JOB_AT / 2 + 1] = (u32)&job >> 16;
	memset(&job, 0, sizeof job); job.home = game_resume; job.bits = ee_bits; job.port = port; job.before = h->before; job.between = h->between; job.after = h->after; job.wait = 0x4317; job.known = known; job.fresh = fresh; job.width = width;
	memcpy(job.data, ee_data, 8); job.task = ee_task; job.seed = ee_seed;
	if(h->more & 2) { S(0x5555) = 0xAA; S(0x2AAA) = 0x55; S(0x5555) = 0xB0; S(0) = 0; S(0x5555) = work[0x5555]; S(0x2AAA) = work[0x2AAA]; S(0) = work[0]; }
	REG_IME = 0; rom_page(PAGE_GAME);
	for(i = 0; i < n / 2 && ok; i++) if(i * 2 != EE_JOB_AT && i * 2 != EE_JOB_AT + 2 && R16(0x08000000 + i * 2) != ((const u16 *)ee_game)[i]) ok = 0;	/* not whole: not started */
	if(*(vu32 *)(0x08000000 + EE_JOB_AT) != (u32)&job) ok = 0;
	if(ok)
	{
		u16 lcd = REG_DISPCNT;
		if(h->more & 1) reg(0x96A0000, 1);
		if(h->more & 4) RegisterRamReset(0x20 | 0x40);	/* link and sound; the rest would stop this program's clocks */
		start_as_game(); REG_DISPCNT = lcd; if(h->more & 1) reg(0x96A0000, 0);
	}
	REG_WAITCNT = was; rom_page(menu_page); REG_IME = ime; return ok && ((volatile struct ee_job *)&job)->ran;
}
static u32 ee_right(const u8 *a, const u8 *b, int turned) { u32 i, n = 0; for(i = 0; i < 8; i++) n += a[i] == b[turned ? 7 - i : i]; return n; }
static u32 ee_score(char *s, const char *name, const u8 *a, const u8 *b)	/* "name=8/8" or, when the eight bytes come the other way round, "name=8/8turned" */
{
	u32 x = ee_right(a, b, 0), y = ee_right(a, b, 1); siprintf(s, " %s=%lu/8%s", name, x >= y ? x : y, y > x ? "turned" : ""); return x >= y ? x : y;
}
static void ee_bytes(const u8 *raw, u8 *b) { u32 i; for(i = 0; i < 8; i++) b[i] = raw[i] << 4 | raw[i + 1] >> 4; }	/* behind the first four bits */
static u32 ee_changed(char *s, u32 room)	/* what is not as it was in the first 64 KB of the save memory */
{
	u32 b, n = 0, k = 0; s[0] = 0;
	for(b = 0; b < 0x10000; b++) { u8 v = S(b); if(v != (b < 0x8000 ? work[b] : save_was[b - 0x8000])) { k++; if(n + 9 < room) n += siprintf(s + n, "%s%04lX:%02X", n ? "," : "", b, v); } }
	return k;
}
static u32 m_eeprom_game(void)	/* the first way that works; 0 when none does */
{
	u32 i, k, best = EE_HOWS;
	if(sd_ok) ee_file();
	for(i = 0; i < EE_HOWS && (i < EE_FIRST || best == EE_HOWS); i++)
	{
		u8 known[8], got[8], back[8], st[8]; char s[3][24], l[80], raw[2][20]; u32 a, b, c;
		for(k = 0; k < 8; k++) { known[k] = 0xA7 ^ (i * 16 + k * 29); S(0x28 + k) = known[k]; S(0x30 + k) = 0xFF; }	/* block 5: put there from the menu; block 6: written by the game */
		if(!ee_run(&ee_how[i], 0x22002000, 1, 0x0D000000, 14, 5, 6)) { save_back(); say("M eeprom_game %s not_started", ee_how[i].name); continue; }
		ee_bytes(job.raw[0], got); ee_bytes(job.raw[1], back); for(k = 0; k < 8; k++) { st[k] = S(0x30 + k); S(0x28 + k) = work[0x28 + k]; }
		a = ee_score(s[0], "known", got, known); b = ee_score(s[1], "back", back, ee_data); c = ee_score(s[2], "stored", st, ee_data); k = ee_changed(l, sizeof l);
		hex(raw[0], job.raw[0], 9); hex(raw[1], job.raw[1], 9); save_back();
		say("M eeprom_game %s%s%s%s ready=%lu raw=%s,%s changed=%lu at=%s", ee_how[i].name, s[0], s[1], s[2], job.ready, raw[0], raw[1], k, l);
		if(best == EE_HOWS && a == 8 && b == 8 && c == 8) best = i;
	}
	return best == EE_HOWS ? 0 : best;
}
/* a save state: the game fills 448 KB of the card's memory, and the card writes them to the SD card by itself, into the file the list names. Here that is this test's own file. Does all
   of it arrive when the game stays for three seconds, and when it is left a tenth of a second later? Nobody asks the SD card meanwhile */
#define STATE_KB 448u
static void m_state_file(void)
{
	static const struct ee_how stay[2] = { { "stay_3s", 1, 0, 0, 0, 3 * 65536 }, { "leave_after_100ms", 1, 0, 0, 0, 6554 } };
	static u32 sector[128] __attribute__((section(".sbss"))); u32 k, i, at, runs; UINT n; FRESULT r; int ok; char s[60];
	if(!ee_runs) { say("M state_file not_tried=no_SD_card"); return; }
	r = f_open(&fil, STATE_TMP, FA_CREATE_ALWAYS | FA_READ | FA_WRITE);
	for(i = 0; r == FR_OK && i < STATE_KB * 1024; i += n) { u32 z = ee_game_end - ee_game; if(z > STATE_KB * 1024 - i) z = STATE_KB * 1024 - i; r = f_write(&fil, ee_game, z, &n); if(r == FR_OK && n != z) r = FR_DENIED; }
	if(r == FR_OK) r = f_sync(&fil);
	for(runs = at = 0; r == FR_OK && at < STATE_KB * 2; at += fs.csize)
	{
		u32 lba; if((r = f_lseek(&fil, at * 512 + 1)) != FR_OK) break;
		if(fil.clust < 2 || fil.clust >= fs.n_fatent) { r = FR_INT_ERR; break; }
		lba = fs.database + (fil.clust - 2) * fs.csize;
		if(runs && fpga_state[runs * 2 - 1] + (at - fpga_state[runs * 2 - 2]) == lba) continue;
		if(runs == 30) { r = FR_NOT_ENOUGH_CORE; break; }
		fpga_state[runs * 2] = at; fpga_state[runs * 2 + 1] = lba; runs++;
	}
	if(r != FR_OK || !runs || f_size(&fil) != STATE_KB * 1024) { f_close(&fil); f_unlink(STATE_TMP); say("M state_file not_tried=error_%d", r); return; }
	for(k = 0; k < 2; k++)
	{
		u32 right = 0, first = 0xFFFF, last = 0, v, c;
		ee_task = 1; ee_seed = 0x1357ACE1 + k * 0x01010101; fpga_states = runs;
		ok = ee_run(&stay[k], 0x11008000, 1, 0x0D000000, 14, 5, 6);
		fpga_states = 0; ee_task = 0;
		for(c = ticks(); ticks() - c < 3 * 65536; ) ;	/* it may still be writing: leave the SD card alone */
		save_page(0xA0); S(0xFFF0) = 0xFF; save_page(0); game_table(0, 1);	/* the mark is gone, then the list: nothing can start it again */
		for(v = ee_seed, at = 0; ok && at < STATE_KB * 2; at++)
		{
			u32 good = 1; for(i = 0; i < runs - 1 && fpga_state[i * 2 + 2] <= at; i++) ;
			if(sd_read(fpga_state[i * 2 + 1] + at - fpga_state[i * 2], 1, sector)) good = 0;
			for(i = 0; i < 128; i++, v += 0x9E3779B1) if((at < STATE_KB * 2 - 1 || i < 124) && sector[i] != v) good = 0;	/* the last 16 bytes: the mark */
			if(good) { right++; if(first == 0xFFFF) first = at; last = at; }
		}
		siprintf(s, "first=%lu last=%lu", first, last);
		say("M state_file %s ran=%d right=%lu/%u pieces=%lu %s", stay[k].name, ok, right, (unsigned)(STATE_KB * 2), runs, right ? s : "first=- last=-");
	}
	f_close(&fil); f_unlink(STATE_TMP);
}
static void m_savechip(void)
{
	static const struct { u8 type; const char *name; } kind[] = { { 0x31, "flash128K" }, { 0x33, "flash64K_33" }, { 0x32, "flash64K_32" }, { 0x11, "sram" } }; u32 i, k, n, half, old; char s[100];
	test("Omega save file in game");
	if(!save_empty(1)) { say("M save_chip not_tried=a_save_is_in_it"); end(3, "a save is in it"); return; }
	old = !save_empty(2); half = half_hash();
	if(old && (!sd_ok || half_copy(0))) { say("M save_chip not_tried=no_copy_on_the_SD_card"); end(3, "no copy possible"); return; }
	bytes_get((vu8 *)SAVE_WIN, work, 0x8000); bytes_get((vu8 *)(SAVE_WIN + 0x8000), save_was, 0x8000);
	for(i = 0; i < 4; i++)
	{
		u8 id[2], raw[2]; u32 erase = 0, program = 0, wait = 0; u16 ime = REG_IME;
		game_table((u32)kind[i].type << 24 | (kind[i].type == 0x31 ? 0x20000 : kind[i].type == 0x11 ? 0x8000 : 0x10000), 1);
		REG_IME = 0; rom_page(PAGE_GAME); id[0] = id[1] = 0;
		if(kind[i].type != 0x11)
		{
			flash_command(0x90); for(k = 0; k < 2000; k++) __asm__("nop"); id[0] = S(0); id[1] = S(1); flash_command(0xF0); for(k = 0; k < 2000; k++) __asm__("nop"); wait = S(0);
			flash_command(0xA0); S(0x3000) = 0x5A; program = until(0x3000, 0x5A, 16777216);
			flash_command(0x80); S(0x5555) = 0xAA; S(0x2AAA) = 0x55; S(0x3000) = 0x30; erase = until(0x3000, 0xFF, 33554432);
			S(0x5555) = 0xF0;
		}
		else { S(0x3000) = 0x5A; program = until(0x3000, 0x5A, 16777216); }
		rom_page(menu_page); REG_IME = ime; raw[0] = S(0x3000); raw[1] = S(0x5555);
		n = save_back();
		say("M save_chip %s id=%02X,%02X after=%02lX program=%lu erase=%lu raw=%02X,%02X changed=%lu", kind[i].name, id[0], id[1], wait, program, erase, raw[0], raw[1], n); bar(i + 1, 6);
	}
	m_erase(); save_back(); m_erase_seen(); bar(5, 6);
	{
		u32 best = m_eeprom_game();
		for(i = 0; i < 6; i++)	/* both widths, both places a game may look for it, all three save types */
		{
			static const struct { u32 save, port; u8 mb, width; const char *name; } ee[] = { { 0x21000200, 0x0D000000, 1, 6, "eeprom6" }, { 0x22002000, 0x0D000000, 1, 14, "eeprom14" }, { 0x21000200, 0x0D000000, 1, 14, "eeprom14_as_21" },
				{ 0x22002000, 0x0D000000, 1, 6, "eeprom6_as_22" }, { 0x23002000, 0x0DFFFF00, 1, 14, "eeprom23_top_1M" }, { 0x23002000, 0x0DFFFF00, 32, 14, "eeprom23_top_32M" } };
			u8 back[8]; char l[80];
			if(!ee_run(&ee_how[best], ee[i].save, ee[i].mb, ee[i].port, ee[i].width, 5, 5)) { say("M save_chip %s not_started", ee[i].name); continue; }
			ee_bytes(job.raw[1], back); ee_score(s, "right", back, ee_data); k = ee_changed(l, sizeof l); save_back(); say("M save_chip %s%s ready=%lu changed=%lu at=%s", ee[i].name, s, job.ready, k, l); bar(5 + i, 10);
		}
		m_state_file(); if(ee_runs) f_unlink(TMP);
	}
	{	/* "erase the whole chip", as a game's "delete all save data" may ask for */
		u8 r[3]; u32 c; u16 ime = REG_IME; S(0x3000) = 0x5A; S(0x3001) = 0x22; game_table(0x31020000, 1); REG_IME = 0; rom_page(PAGE_GAME);
		flash_command(0x80); S(0x5555) = 0xAA; S(0x2AAA) = 0x55; S(0x5555) = 0x10; c = until(0x3000, 0xFF, 33554432); r[0] = S(0x3000); waste(1677721); r[1] = S(0x3000); r[2] = S(0x3001);
		S(0x5555) = 0xF0; rom_page(menu_page); REG_IME = ime; say("M flash_erase_all time=%lu then=%02X later=%02X,%02X menu=%02X,%02X", c, r[0], r[1], r[2], S(0x3000), S(0x3001)); save_back();
	}
	game_table(0, 1); k = save_back(); i = half_hash() != half;
	if(old && i && !half_copy(1) && half_hash() == half) say("M save_chip second_half=CHANGED,put_back"); else say("M save_chip second_half=%s", i ? "CHANGED" : "same");
	i = half_hash() != half; if(old && !i) f_unlink(SAVE_COPY);	/* not the same? Then the copy stays on the SD card */
	say("M save_chip put_back=%s", k || i ? "NO" : "yes"); end(k || i ? 2 : 0, "");
}
/* ---- does the game memory keep what is in it? After two seconds of long copies out of it, and after five seconds in which nobody touches it ---- */
static void m_hold(void)
{
	struct bad a = { 0 }, b = { 0 }; u32 w = ticks();
	test("Omega RAM under load"); mem_step = 0; mem_all = 96;
	if(!mem_write(0x3C3C5A5A, STEP)) { end(3, "stopped"); return; }
	mem_drain(2); mem_game(&a, 0x3C3C5A5A, STEP);
	for(w = ticks(); ticks() - w < 5 * 65536; ) VBlankIntrWait();
	mem_game(&b, 0x3C3C5A5A, STEP);
	say("M hold after_copies=%lu bits=%08lX after_rest=%lu bits=%08lX first=%07lX", a.count, a.bits, b.count, b.bits, a.count ? a.first : b.first); end(a.count || b.count ? 2 : 0, a.count || b.count ? "%lu wrong" : "", a.count + b.count);
}
void light(u16 v) { reg(0x96E0000, v); }
void rumble(int on)	/* the motor runs only while the clock's port is on and the page is not the menu's (measured by Torii) */
{
	u16 ime = REG_IME;
	REG_IME = 0;
	if(on) { reg(0x96A0000, 1); rom_page(PAGE_GAME); reg(0x9E20000, 0xF1); R16(0x08001000) = 2; }
	else { R16(0x08001000) = 0; rom_page(menu_page); }
	REG_IME = ime;
}
void measure(void)
{
	cycles_run(); say("M format 7");
	m_chips(); m_loader(); m_pages(); m_lock(); m_bus(); m_window(); m_speeds(); m_hold(); m_times(); m_sd(); m_loading(); m_savechip();
}
