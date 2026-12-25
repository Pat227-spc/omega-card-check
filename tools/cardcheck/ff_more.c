
/* ---- added by tools/cardcheck/build.sh to its copy of ff.c ---------------------------------------------------------------------------------- */
/* f_nextopen: f_readdir, and the file it found is open for reading at once. f_open would look its name up from the start of the folder:
   in a folder with 800 games that is most of the time. */
FRESULT f_nextopen (DIR* dp, FILINFO* fno, FIL* fp)
{
	FRESULT res;
	FATFS *fs;
	DEF_NAMBUF

	fp->obj.fs = 0;
	res = validate(&dp->obj, &fs);
	if (res != FR_OK) LEAVE_FF(fs, res);
	INIT_NAMBUF(fs);
	res = DIR_READ_FILE(dp);
	if (res == FR_NO_FILE) { fno->fname[0] = 0; FREE_NAMBUF(); LEAVE_FF(fs, FR_OK); }
	if (res == FR_OK) {
		get_fileinfo(dp, fno);
		memset(fp, 0, sizeof *fp);
#if FF_FS_EXFAT
		if (fs->fs_type == FS_EXFAT) {
			init_alloc_info(fs, &fp->obj);
		} else
#endif
		{
			fp->obj.sclust = ld_clust(fs, dp->dir);
			fp->obj.objsize = ld_dword(dp->dir + DIR_FileSize);
		}
		fp->obj.fs = fs; fp->obj.id = fs->id; fp->flag = FA_READ;
		res = dir_next(dp, 0);
		if (res == FR_NO_FILE) res = FR_OK;
	}
	FREE_NAMBUF();
	LEAVE_FF(fs, res);
}
/* f_pieces: in how many pieces the file lies on the card, from its map alone (one sector for every 4 MB with 32 KB blocks). 0: the map ends too early or
   points off the card. *last = the last block. */
UINT f_pieces (FIL* fp, DWORD* last)
{
	FATFS *fs = fp->obj.fs; DWORD c = fp->obj.sclust, nx; UINT n = 1; FSIZE_t left = fp->obj.objsize, bcs = (FSIZE_t)fs->csize * SS(fs);

	*last = c;
	if (!left || c < 2 || c >= fs->n_fatent) return 0;
#if FF_FS_EXFAT
	if (fs->fs_type == FS_EXFAT && fp->obj.stat == 2) { *last = c + (DWORD)((left - 1) / bcs); return *last < fs->n_fatent; }	/* in one piece, says the folder */
#endif
	for ( ; left > bcs; left -= bcs, c = nx) {
		nx = get_fat(&fp->obj, c);
		if (nx < 2 || nx >= fs->n_fatent) return 0;
		if (nx != c + 1) n++;
	}
	*last = c;
	return n;
}
