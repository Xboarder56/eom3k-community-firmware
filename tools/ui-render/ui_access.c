/* The tree's ui.c, compiled with four read-only accessors for render.c. */
#include UIRENDER_UI_C
const ui_input_t* uitest_current_input(void) { return UI.current_input; }
const ui_menu_t* uitest_current_menu(void) { return UI.menu_history[UI.menu_history_depth]; }
const ui_page_t* uitest_current_page(void) { return UI.current_page; }
size_t uitest_menu_depth(void) { return UI.menu_history_depth; }
