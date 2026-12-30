/* ui.h: what main.c and measure.c share */
#ifndef UI_H
#define UI_H
#include "ff.h"
#define WHITE 0x7FFF
#define GREY RGB5(18,19,21)
#define BLUE RGB5(12,22,30)	/* fine (no green) */
#define ORANGE RGB5(31,20,10)
#define RED RGB5(31,9,7)
#define DARK RGB5(2,3,5)
#define BAR RGB5(6,10,17)
#define TMP "/CARDCHK.TMP"
#define SAVE_COPY "/CARDCHK.SAV"	/* the second 64 KB of the save memory, as long as the save chip is measured */
#define SAVE_KEPT "/CARDCHK.OLD"
#define STATE_TMP "/CARDCHK.STA"	/* 448 KB: the card itself writes a save state into it */
#define STEP 0x9E3779B1u
extern u8 work[], save_was[]; extern FATFS fs; extern FIL fil; extern int sd_ok; extern u32 limit; extern u16 first_waitcnt;
void say(const char *f, ...);			/* a line in the report */
void test(const char *name);			/* a line on the screen, with a bar */
int bar(u32 done, u32 all);
void end(int level, const char *f, ...);	/* 0 fine, 1 look, 2 bad, 3 not tested */
int time_up(void);
void head(const char *t);
u32 pair(const char *name, const char *value, u32 y, u16 c);
int yes_no(const char *yes);
int ask(const char *title, const char *question);
/* the whole game memory: write it (0: (B) is held), read it as a game does, keep it busy with long copies */
extern u32 mem_step, mem_all; int mem_write(u32 seed, u32 step); void mem_game(struct bad *g, u32 seed, u32 step); void mem_drain(u32 seconds);
void text_at(const char *s, u32 x, u32 y, u16 c);
/* sleep.c */
int sleep_test(void);
void report_now(void); void report_back(void); void test_line(const char *name);
/* measure.c */
void measure(void);
void light(u16 v);
void rumble(int on);
#endif
