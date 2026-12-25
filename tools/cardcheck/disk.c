/* disk.c: FatFs on the card's SD port */
#include "card.h"
#include "ff.h"
#include "diskio.h"
DSTATUS disk_status(BYTE d) { (void)d; return 0; }
DSTATUS disk_initialize(BYTE d) { (void)d; return 0; }
DRESULT disk_read(BYTE d, BYTE *b, LBA_t s, UINT n) { (void)d; return sd_read(s, n, b) ? RES_ERROR : RES_OK; }
DRESULT disk_write(BYTE d, const BYTE *b, LBA_t s, UINT n) { (void)d; return sd_write(s, n, b) ? RES_ERROR : RES_OK; }
DRESULT disk_ioctl(BYTE d, BYTE c, void *b) { (void)d; (void)b; return c == CTRL_SYNC ? RES_OK : RES_PARERR; }
DWORD get_fattime(void)
{
	u8 t[7]; u32 y, m, da, h, mi, s;
#define N(v) (((v) & 15) + ((v) >> 4) * 10)
	clock_get(t); y = N(t[0]); m = N(t[1]); da = N(t[2]); h = N(t[4] & 0x3F); mi = N(t[5]); s = N(t[6]);
	if(m < 1 || m > 12 || da < 1 || da > 31 || h > 23 || mi > 59 || s > 59 || y > 99) return ((DWORD)(2026 - 1980) << 25) | (1 << 21) | (1 << 16);
	return ((DWORD)(y + 20) << 25) | (m << 21) | (da << 16) | (h << 11) | (mi << 5) | (s >> 1);
}
