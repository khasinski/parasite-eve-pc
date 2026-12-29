/* The "main_menu_rows" service (main_menu_rows_api.h) on the main menu's extra rows (pe_main_menu.c). */
#include "main_menu_rows_api.h"
#include "pe_main_menu.h"
#include "pe_mod_api.h"

static const PeMainMenuRowsApi s_api = {sizeof(PeMainMenuRowsApi), pe_main_menu_set_aside, pe_main_menu_aside};

void pe_main_menu_rows_install(void) {
    pe_service_publish(PE_MAIN_MENU_ROWS_SERVICE, PE_MAIN_MENU_ROWS_VERSION, &s_api, NULL);
}
