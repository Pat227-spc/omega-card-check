/* card_id.h: which EZ-Flash card is this? The kernel looks before it does anything else, and the card check names it. One set of rules for the kernel
   and the tool.
   Pure: no hardware in here. Who reads the facts: Card_ReadFacts() (kernel: card_guard.c, tool: tools/cardcheck).

   The cards, from EZ-Flash's own sources (Apache-2.0) and Torii's notes (E. Båvenstrand, Apache-2.0):
                         kernel file          kernel lives in                menu mode = ROM page register   firmware word
     Omega DE Rev A      ezkernelnew.bin      S71 (small chip), 0x08000000   bit 15 (0x8002)                 low byte 1-5, board nibble unknown
     Omega DE Rev B      ezkernelnew.bin      S71                            bit 15 (0x8002)                 nibble A or B (0xB007 measured)
     Omega DE B "BLUE"   ezbluekernel.bin     S98 (the game NOR chip)        bit 0  (0x0001)                 low byte 1-3, board nibble unknown
     original Omega      ezkernel.bin         S71                            bit 15 (0x8002)                 the plain number, up to 9 (99: test)
   Every card's boot loader opens its own kernel file by name, so the name inside the loader is the best proof there is. */
#ifndef CARD_ID_H
#define CARD_ID_H

enum card_kind { CARD_UNKNOWN = 0, CARD_DE_A, CARD_DE_B, CARD_DE_BLUE, CARD_OMEGA, CARD_KINDS };
enum card_loader { LOADER_UNREAD = 0, LOADER_NO_NAME, LOADER_DE, LOADER_BLUE, LOADER_OMEGA };	/* which kernel file the loader asks for */

struct card_facts
{
	unsigned short fpga;		/* firmware word (Read_FPGA_ver) */
	unsigned short kernel_id;	/* word 0x0E of the chip behind 0x08000000 in menu mode */
	unsigned short game_id;		/* word 0x0E of the chip behind 0x09000000 in menu mode */
	unsigned char loader;		/* enum card_loader */
};
struct card_verdict
{
	unsigned char kind;		/* enum card_kind */
	unsigned char sure;		/* 1: proven by a chip or the loader; 0: the likeliest one */
};

#define CARD_ID_PL064J 0x2202		/* S29PL064J */
#define CARD_ID_GL064A 0x2210		/* S29GL064A with boot sectors */
#define CARD_ID_GL064U 0x220C		/* S29GL064A, uniform sectors: EZ-Flash's loader says "Bad NOR ID" and installs nothing on it */
#define CARD_ID_S98 0x223D		/* S29WS512P: the game NOR of all of them, and on the blue card the kernel's too */

static inline int Card_IsS71(unsigned short id)
{
	return id == CARD_ID_PL064J || id == CARD_ID_GL064A || id == CARD_ID_GL064U;
}
static inline unsigned Card_Firmware(unsigned short fpga) { return fpga & 0xFFu; }
static inline int Card_IsLx16(unsigned short fpga) { return (fpga & 0xF000u) == 0xA000u || (fpga & 0xF000u) == 0xB000u; }

static inline struct card_verdict Card_Identify(const struct card_facts *f)
{
	struct card_verdict v = { CARD_UNKNOWN, 0 };
	unsigned fw = Card_Firmware(f->fpga);

	/* 1: the loader names its kernel file. Never against the kernel chip: a name that does not fit the chip is no proof. */
	if(f->loader == LOADER_BLUE && !Card_IsS71(f->kernel_id)) { v.kind = CARD_DE_BLUE; v.sure = 1; return v; }
	if(f->loader == LOADER_OMEGA && Card_IsS71(f->kernel_id)) { v.kind = CARD_OMEGA; v.sure = 1; return v; }
	if(f->loader == LOADER_DE && Card_IsS71(f->kernel_id)) { v.kind = Card_IsLx16(f->fpga) ? CARD_DE_B : CARD_DE_A; v.sure = 1; return v; }
	/* 2: the kernel's chip. The blue card has no S71: what answers there is the S98. */
	if(f->kernel_id == CARD_ID_S98) { v.kind = CARD_DE_BLUE; v.sure = 1; return v; }
	if(!Card_IsS71(f->kernel_id)) return v;
	/* 3: an S71 card, by the firmware word */
	if(f->fpga == 0xFFFFu || f->fpga == 0) return v;	/* nothing answered */
	if(Card_IsLx16(f->fpga)) { v.kind = CARD_DE_B; v.sure = 1; return v; }
	if((f->fpga & 0xFF00u) == 0 && (fw == 99 || (fw >= 6 && fw <= 20))) { v.kind = CARD_OMEGA; return v; }	/* Rev A's firmware ends at 5 */
	v.kind = CARD_DE_A;	/* or an original Omega with firmware 5 or older: the loader's name tells them apart */
	return v;
}

static inline const char *Card_Name(int kind)
{
	switch(kind)
	{
		case CARD_DE_A: return "Omega DE Rev A (black)";
		case CARD_DE_B: return "Omega DE Rev B (black)";
		case CARD_DE_BLUE: return "Omega DE B (blue)";
		case CARD_OMEGA: return "first Omega (not DE)";
	}
	return "unknown card";
}
static inline const char *Card_KernelFile(int kind)
{
	switch(kind)
	{
		case CARD_DE_A: case CARD_DE_B: return "ezkernelnew.bin";
		case CARD_DE_BLUE: return "ezbluekernel.bin";
		case CARD_OMEGA: return "ezkernel.bin";
	}
	return "";
}

/* Looks for a kernel file name that starts in p[0..n), p having n + CARD_NAME_ROOM readable bytes. Plain text, or UTF-16 (a zero after every
   letter); capitals count. Returns the names seen as bits: 1 ezkernelnew.bin, 2 ezbluekernel.bin, 4 ezkernel.bin. */
#define CARD_NAME_ROOM 40u
#ifndef CARD_FAST	/* the kernel puts the byte loop into IWRAM: 16 KB in some milliseconds */
#define CARD_FAST
#endif
static unsigned CARD_FAST __attribute__((noinline)) Card_NextE(const unsigned char *p, unsigned i, unsigned n)
{
	while(i < n && (p[i] | 32) != 'e')
		i++;
	return i;
}
static unsigned Card_LoaderNames(const unsigned char *p, unsigned n)
{
	static const char *const name[3] = { "ezkernelnew.bin", "ezbluekernel.bin", "ezkernel.bin" };
	unsigned i, k, m, step, found = 0;
	for(i = Card_NextE(p, 0, n); i < n; i = Card_NextE(p, i + 1, n))
	{
		step = p[i + 1] ? 1 : 2;
		if((p[i + step] | 32) != 'z')
			continue;
		for(k = 0; k < 3; k++)
		{
			for(m = 0; name[k][m]; m++)
			{
				unsigned char c = p[i + m * step];
				if(c >= 'A' && c <= 'Z')
					c += 32;
				if(c != (unsigned char)name[k][m] || (step == 2 && p[i + m * 2 + 1]))
					break;
			}
			if(!name[k][m])
				found |= 1u << k;
		}
	}
	return found;
}
static inline int Card_LoaderResult(unsigned found)	/* one name only; two different ones prove nothing */
{
	return found == 1 ? LOADER_DE : found == 2 ? LOADER_BLUE : found == 4 ? LOADER_OMEGA : LOADER_NO_NAME;
}
#endif
