#ifndef PE_RE_STORY_FILES_H
#define PE_RE_STORY_FILES_H
/* Story packs on disk: every folder in re_story/ beside the preferences is a pack, its .txt files its
 * changes (docs/RE_STORY_PACKS.md). Packs are read by name, a later one winning. Files are only read. */

/* Reads them all again. */
void pe_re_story_files_load(void);
/* What the last read found, for the menu. */
void pe_re_story_files_text(char *out, unsigned size);

#endif
