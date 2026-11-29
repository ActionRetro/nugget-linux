/* Mac floppies, through the file manager (fmclient.c) */
extern char fmc_data[32], fmc_why[128];
extern int fmc_vn, fmc_drive[2], fmc_locked[2];
extern char fmc_name[2][32];

int fmc_ask(char c, int drive, const char *path);
void fmc_lines(void (*fn)(char *));
int fmc_vols(void);
int fmc_get(const char *folder, const char *file);
int fmc_put(int i, const char *folder, const char *file);
void fmc_cleanup(void);
