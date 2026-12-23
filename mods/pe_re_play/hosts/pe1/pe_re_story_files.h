#ifndef PE_RE_STORY_FILES_H
#define PE_RE_STORY_FILES_H
/* Story packs on disk: every folder in re_story/ beside the preferences is a pack, its .txt files its
 * changes (docs/RE_STORY_GUIDE.md). Packs are read by name, a later one winning. A pack's own files are only
 * read; beside them go turned_off.txt (the packs switched off), check.txt (what a check found) and the lists of
 * names (names_<game>.txt). */
#include "pe_imp.h"

/* Reads them all again. */
void pe_re_story_files_load(void);
/* What the last read found, for the menu. */
void pe_re_story_files_text(char *out, unsigned size);

/* The menu's page: the packs found, and the one chosen there. */
unsigned pe_re_story_files_count(void);
const char *pe_re_story_files_name(unsigned pack);
int *pe_re_story_files_chosen(void);
int pe_re_story_files_used(void);                  /* the chosen one is on */
int pe_re_story_files_use(int on);                 /* 1 when it is so now */
void pe_re_story_files_about(char *out, unsigned size);
void pe_re_story_files_mistake(char *out, unsigned size);

/* Reads the packs again and tries every change against the import; the findings go to check.txt. */
void pe_re_story_files_check(void);
/* What the host can draw, for the check. */
void pe_re_story_files_check_with(int (*drawable)(const PeImpModel *));
/* names_<game>.txt for every imported game. */
void pe_re_story_files_names(void);
void pe_re_story_files_open(void);                 /* the folder, in the computer's file manager */

#endif
