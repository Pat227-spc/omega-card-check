/* eeprom.h: what the card check and its tiny game tell each other */
#ifndef EEPROM_GAME_H
#define EEPROM_GAME_H
#define EE_JOB_AT 0xC4	/* in the game: where the address of the job stands */
struct ee_job
{
	void (*home)(void);	/* where to go at the end */
	unsigned short *bits;	/* room for 96 half words, in the console's fast memory */
	unsigned long port, before, between, after;	/* the EEPROM's address; pauses in 1/65536 s: before the first question, between writing and reading, before the end */
	unsigned short wait, known, fresh;	/* the card's speed; the block to read, the block to write */
	unsigned char width, ran, data[8];	/* address bits; 1 = the game got to its end; what to write */
	unsigned char raw[2][9];	/* the 68 bits of the two answers: of the known block, of the written one */
	unsigned char task;	/* 0: ask the EEPROM; 1: fill the save state memory and have the card write it to the SD card */
	unsigned long seed, ready;	/* cycles until it said that the writing is done */
};
#endif
