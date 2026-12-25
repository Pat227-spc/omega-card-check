/* eeprom.c: a tiny game that asks the EEPROM, from its own code in the cartridge, as every game does. The card check has the card's own chip load it from the
   SD card, starts it as kernels do, and finds the answers in the console's memory (eeprom.h). No interrupts, no picture, nothing of the card but the EEPROM and, as the second task, the save state memory.
   Built on its own (build.sh), for 0x08000000. */
#include "eeprom.h"
typedef unsigned long u32; typedef unsigned short u16; typedef unsigned char u8;
#define IO16(a) (*(volatile u16 *)(0x04000000 + (a)))
#define IO32(a) (*(volatile u32 *)(0x04000000 + (a)))
__asm__("\t.arm\n\t.global _start\n_start:\tb start\n\t.space 0xC0 - 4\n\tb start\njob:\t.word 0\nstart:\tldr r0, job\n\tldr r1, =game\n\tbx r1\n\t.pool\n\t.thumb\n");	/* the reset has set the stack to 0x03007F00; it reaches down to 0x03007E00 */
static u32 clock(u32 at) { u32 h, l; do { h = IO16(at + 4); l = IO16(at); } while(h != IO16(at + 4)); return h << 16 | l; }	/* the card check's: 0x100 cycles, 0x108 1/65536 s */
static void pause(u32 t) { u32 s = clock(0x108); while(clock(0x108) - s < t) ; }
static void move(const void *from, void *to, u32 n)	/* DMA 3, half words */
{
	__asm__ volatile("" ::: "memory");
	IO32(0xD4) = (u32)from; IO32(0xD8) = (u32)to; IO32(0xDC) = 0x80000000 | n; while(IO32(0xDC) & 0x80000000) ;
	__asm__ volatile("" ::: "memory");
}
static u32 ask(struct ee_job *j, u32 second, u32 block)	/* the start bit, the kind of question, the block's number */
{
	u32 n = 0, i;
	j->bits[n++] = 1; j->bits[n++] = second;
	for(i = j->width; i-- > 0; ) j->bits[n++] = block >> i & 1;
	return n;
}
static void read(struct ee_job *j, u32 block, u8 *raw)
{
	u32 n = ask(j, 1, block), i;
	j->bits[n++] = 0; move(j->bits, (void *)j->port, n); move((void *)j->port, j->bits, 68);
	for(i = 0; i < 9; i++) raw[i] = 0;
	for(i = 0; i < 68; i++) if(j->bits[i] & 1) raw[i / 8] |= 0x80 >> i % 8;
}
static void save_page(u16 p)
{
	*(volatile u16 *)0x09FE0000 = 0xD200; *(volatile u16 *)0x08000000 = 0x1500; *(volatile u16 *)0x08020000 = 0xD200; *(volatile u16 *)0x08040000 = 0x1500;
	*(volatile u16 *)0x09C00000 = p; *(volatile u16 *)0x09FC0000 = 0x1500;
}
static void state(struct ee_job *j)	/* what the kernels' in-game menu does for a save state: 448 KB into the pages from 0x40 on, the mark last, back to page 0 */
{
	static const char mark[16] = "EZ-OmegaRTCFILE."; volatile u8 *s = (volatile u8 *)0x0E000000; u32 p, i, v = j->seed;
	IO16(0x204) = 0x4317;
	for(p = 0x40; p < 0xB0; p += 0x10)
	{
		save_page(p);
		for(i = 0; i < 0x10000; i += 4) { u32 a = v; v += 0x9E3779B1; if(p == 0xA0 && i >= 0xFFF0) continue; s[i] = a; s[i + 1] = a >> 8; s[i + 2] = a >> 16; s[i + 3] = a >> 24; }
	}
	for(i = 0; i < 16; i++) s[0xFFF0 + i] = mark[i];
	save_page(0); pause(j->after);
}
__attribute__((used)) void game(struct ee_job *j)
{
	u32 n, i, c;
	if(j->task) { state(j); j->ran = 1; j->home(); }
	IO16(0x204) = j->wait; pause(j->before);
	read(j, j->known, j->raw[0]);
	n = ask(j, 0, j->fresh); for(i = 0; i < 64; i++) j->bits[n++] = j->data[i / 8] >> (7 - i % 8) & 1;
	j->bits[n++] = 0; move(j->bits, (void *)j->port, n);
	c = clock(0x100); while(clock(0x100) - c < 600) ;	/* games are not faster either; asked at once, the last byte may get lost (Torii) */
	while(!(*(volatile u16 *)j->port & 1) && clock(0x100) - c < 1677721) ;
	j->ready = clock(0x100) - c; pause(j->between);
	read(j, j->fresh, j->raw[1]);
	pause(j->after); j->ran = 1; j->home();
}
