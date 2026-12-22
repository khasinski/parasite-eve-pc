#ifndef PE_RE_UI_PE1_H
#define PE_RE_UI_PE1_H
/* PE1 GPU overlay renderer for RE-Play Phase C: renders PeReUiFrame (Two-Column Item Box,
 * Status, Submenus, Key Picker, Map, Pause) and the Field Context Prompt Pill via pe_ui.h. */
struct PeReUiFrame;
struct PeReFieldPrompt;

void pe_re_ui_pe1_init(const char *mod_id);
void pe_re_ui_pe1_shutdown(void);

int  pe_re_ui_pe1_present(const struct PeReUiFrame *frame);
int  pe_re_ui_pe1_poll(int *out_delta, int *out_pane);
void pe_re_ui_pe1_hide(void);
void pe_re_ui_pe1_prompt_show(const struct PeReFieldPrompt *prompt);
void pe_re_ui_pe1_caption_show(const char *text);

#endif
