/* card.h: how the card check talks to an EZ-Flash Omega. Register numbers and the order of the accesses come from EZ-Flash's kernels
   (Apache-2.0), the measured limits from Torii's notes (Erik Båvenstrand, Apache-2.0); thank you both.
   There is no code in this program that erases or programs a flash chip, and none that opens the FPGA's flash: tools/cardcheck/build.sh
   reads the finished file and fails if there is. The whole program runs from the console's memory, so the card may vanish behind it. */
#ifndef CARD_H
#define CARD_H
#include <gba_base.h>
#include <gba_dma.h>
#include <gba_input.h>
#include <gba_interrupt.h>
#include <gba_sound.h>
#include <gba_systemcalls.h>
#include <gba_timers.h>
#include <gba_video.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#ifndef REG_WAITCNT
#define REG_WAITCNT (*(vu16 *)0x04000204)
#endif
#define CARD_FAST __attribute__((section(".iwram"), long_call, noinline, target("arm"), optimize("O3")))
#include "../../source/card_id.h"
#define R16(a) (*(vu16 *)(u32)(a))
#define ROM16 ((vu16 *)0x08000000)
#define PSRAM_WIN 0x08800000u	/* menu mode: 8 MB of the 32 MB game memory */
#define NOR_WIN 0x09000000u	/* menu mode: 8 MB of the 64 MB game NOR */
#define SAVE_WIN 0x0E000000u
extern u16 page_game;		/* game mode: the game memory at 0x08000000, read only. 0x0200, blue card 0x0400 (EZ-Flash's ezbluekernel.c): its 0x0200 is in the middle of the installed games */
#define PAGE_GAME page_game
int save_pages_there(void);	/* 1 = this Omega has the 832 KB for save states behind the 128 KB of the save */
extern struct card_facts facts; extern struct card_verdict card;
extern u16 menu_page;		/* 0x8002, blue card 0x0001 */
extern u8 on_card;		/* an Omega answered */
void reg(u32 a, u16 v);
void rom_page(u16 p);
void psram_page(u16 p);
void save_page(u16 p);
u16 chip_word(u32 base, u32 word);
u16 lock_word(u32 bank, u32 off);
int card_find(void);		/* which card; leaves it in menu mode. 0 = no Omega */
int sd_read(u32 lba, u32 n, void *to);	/* 0 = fine, 1 = the card never answered */
int sd_write(u32 lba, u32 n, const void *from);
extern u32 sd_timeouts, sd_retries, sd_longest, sd_tries;
u32 ticks(void);	/* 1/65536 s */
void clock_run(void);
int fpga_copy(const u32 *pairs, u32 runs, u32 bytes, u32 csize);	/* the FPGA copies sectors to the game memory, as for every game start */
void loader_copy(u32 at, void *to, u32 n);
void clock_get(u8 t[7]);
u8 clock_status(void);
#define SPOTS 48u
struct spot { u32 at, want, got; };
struct bad { u32 count, bits, first, high, low, moving; struct spot *log; };	/* high: bits read 1 for 0; low: read 0 for 1; moving: right when read again; log: room for the first SPOTS places, or 0 */
void mem_fill(vu32 *p, u32 words, u32 v, u32 step) __attribute__((long_call));	/* fast.s */
u32 mem_scan(const vu32 *p, u32 words, u32 v, u32 step, u32 *diff) __attribute__((long_call));
u32 CARD_FAST bytes_wrong(const vu8 *at, const u8 *want, u32 n);
void mem_check(const vu32 *p, u32 words, u32 v, u32 step, struct bad *b, u32 at);
u32 CARD_FAST sum_rom(const vu32 *p, u32 words, u32 sum);
void CARD_FAST bytes_get(const vu8 *from, u8 *to, u32 n);
void CARD_FAST bytes_put(vu8 *to, const u8 *from, u32 n);
/* for "Measure this card" */
u32 cycles(void);	/* 16.78 million a second; runs over after 4 minutes */
void cycles_run(void);
void chip_words(u32 base, u16 *id4, u8 *cfi, u32 n);	/* the four ID words, and what the chip says about itself (CFI): reading only */
int sd_timed(u32 lba, u32 n, int write, u32 *took, u16 *seen);	/* one command; seen: [0] first status, [1] last one */
void game_table(u32 save, u32 mb);	/* the list the card gets at a game start, with nothing in it: no game, no save state file; save = the save chip a game would see, mb = the game's size */
extern u32 fpga_t[3]; extern u16 fpga_s[4];	/* the copy: cycles until the status changed, and the values it showed */
void clock_set(const u8 v[7]);
extern u32 fpga_save, fpga_state[64], fpga_states;
void leave(void) __attribute__((noreturn));
#endif
