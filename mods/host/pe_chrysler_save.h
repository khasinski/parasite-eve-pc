#ifndef PE_CHRYSLER_SAVE_H
#define PE_CHRYSLER_SAVE_H
void pe_chrysler_save_install(void);
int pe_chrysler_save_capture(void);
void pe_chrysler_save_restore(void);
int pe_chrysler_save_admit_quickload(const unsigned char *block);
#endif
