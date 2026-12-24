/* ui-render: draws every on-device menu of the firmware, using the firmware's own UI code.
 *
 * build.sh compiles src/ui/*.c, src/menus/*.c, src/pages/*.c and helpers from the tree against
 * a u8g2 frame buffer (128x64, the SSD1306 layout) and the stubs in stubs/. Buttons and the knob
 * go in through the handlers ui.c registers with the HAL, so every screen is one the device
 * draws for the same presses.
 *
 * Nothing here knows which menus exist. From the main screen it presses each button; any menu
 * that opens is walked: the knob moves the cursor one row at a time (one screen per row), OK is
 * pressed once on each row and the result recorded (an input screen, a submenu, which is walked
 * in turn, a page, a message), then BACK. Inputs are left with BACK, so nothing is saved. Menus
 * the walk never reaches (gen.py lists every DYNAMIC_MENU) are opened directly.
 * Then the same walk runs in a few other device states (states[] below); a menu is drawn again
 * only if its rows differ from the default state.
 *
 * Writes into <out>: shots/<sheet>-NN.pbm and shots/index.tsv, rows.tsv, roots.tsv, font.pbm.
 * --check: the same walk, nothing written. Exit status: 0 ok, 1 a screen was blank or the walk
 * lost its way, 3 the walk did not finish (timeout).
 *
 * Usage: render [--check] <out>
 */
#include "config.h"
#include "eom-hal.h"
#include "ui/control_lock.h"
#include "ui/input.h"
#include "ui/menu.h"
#include "ui/page.h"
#include "ui/toast.h"
#include "util/wifi_join.h"
#include "ui/ui.h"
#include "config_defs.h"
#include "system/plugin_update.h"
#include "update_manager.h"
#include "esp_err.h"
#include "host.h"
#include <signal.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

config_t Config;
#include "config_gen.inc"
#include "menus_gen.inc"

/* Other device states. Each entry: config keys (key=value, from src/config.c) and pretend-device
 * state (host:recording, host:wifi, host:plugins). A key the tree does not have skips the state
 * with a note; it is never an error. */
static const struct { const char* name; const char* set; } states[] = {
    { "recording", "host:recording=1" },
    { "wifi-on", "wifi_on=1 wifi_ssid=HomeNetwork" },
    { "wifi-connected", "wifi_on=1 wifi_ssid=HomeNetwork host:wifi=1" },
    { "bt-on", "bt_on=1" },
    { "phone-link", "bt_on=1 phone_link_on=1" },
    { "plugins", "host:plugins=2" },
};

extern const ui_page_t PAGE_EDGING_STATS __attribute__((weak)); /* the main screen */
void version_init(void) __attribute__((weak));
/* ui_access.c */
const ui_input_t* uitest_current_input(void);
const ui_menu_t* uitest_current_menu(void);
const ui_page_t* uitest_current_page(void);
size_t uitest_menu_depth(void);

static bool check_only;
static const char* outdir = ".";
static FILE *index_f, *rows_f, *roots_f;
static int problems;
static const char* state_name = "default";
#define PROBLEM(...) do { problems++; fprintf(stderr, "ui-render: PROBLEM: "); fprintf(stderr, __VA_ARGS__); fprintf(stderr, "\n"); } while (0)

/* ---- driving the UI ---- */
static void pass(void) { host_clock_us += 10000; ui_inputs_polled(); ui_tick(); } /* as the main loop */
static void run_ms(unsigned long t) { for (unsigned long i = 0; i < t; i += 10) pass(); }
static void click(eom_hal_button_t b) { host_button_cb(b, EOM_HAL_BUTTON_DOWN); run_ms(80); host_button_cb(b, EOM_HAL_BUTTON_PRESS); run_ms(60); }
static void turn(int d) { host_encoder_cb(d); run_ms(40); }
static void dismiss_toast(void) {
    for (int i = 0; i < 4 && ui_toast_is_active(); i++) {
        if (ui_toast_is_dismissable()) click(EOM_HAL_BUTTON_OK); else { ui_toast_clear(); run_ms(30); }
    }
}
static void cursor_to(int r) {
    for (int i = 0; i < 200 && (int)ui_menu_get_idx() < r; i++) turn(1);
    for (int i = 0; i < 200 && (int)ui_menu_get_idx() > r; i++) turn(-1);
}

/* ---- screens ---- */
static bool pixel(int x, int y) { return (u8g2_GetBufferPtr(&host_display)[(y / 8) * 128 + x] >> (y % 8)) & 1; }
static int lit(void) { int n = 0; for (int y = 0; y < 64; y++) for (int x = 0; x < 128; x++) n += pixel(x, y); return n; }
static void write_pbm(const char* path) {
    FILE* f = fopen(path, "w");
    if (!f) { PROBLEM("cannot write %s", path); return; }
    fprintf(f, "P1\n128 64\n");
    for (int y = 0; y < 64; y++) { for (int x = 0; x < 128; x++) fputc(pixel(x, y) ? '1' : '0', f); fputc('\n', f); }
    fclose(f);
}
#define MAX_SHEETS 128
static struct { char slug[64]; int n; } sheets[MAX_SHEETS]; static int sheets_n;
static int shots_total;
static void shot(const char* slug, const char* title, const char* fmt, ...) {
    char caption[200], file[100], path[1200];
    va_list a; va_start(a, fmt); vsnprintf(caption, sizeof caption, fmt, a); va_end(a);
    int k; for (k = 0; k < sheets_n && strcmp(sheets[k].slug, slug); k++) {}
    if (k == sheets_n && sheets_n < MAX_SHEETS) { snprintf(sheets[k].slug, sizeof sheets[k].slug, "%s", slug); sheets_n++; }
    ui_redraw_all(); run_ms(20);
    snprintf(file, sizeof file, "%s-%02d", slug, ++sheets[k].n);
    shots_total++;
    if (lit() < 20) PROBLEM("blank screen: %s (%s)", file, caption);
    if (check_only) return;
    snprintf(path, sizeof path, "%s/shots/%s.pbm", outdir, file);
    write_pbm(path);
    fprintf(index_f, "%s.pbm\t%s\t%s\t%s\n", file, slug, title, caption);
}

/* ---- describing rows ---- */
static const char* key_of(const void* p) {
    const char* base = (const char*)&Config;
    const char* q = (const char*)p;
    if (!p || q < base || q >= base + sizeof Config) return NULL;
    for (size_t i = 0; i < sizeof cfg_fields / sizeof cfg_fields[0]; i++)
        if ((size_t)(q - base) == cfg_fields[i].off) return cfg_fields[i].key;
    return NULL;
}
static const void* input_value(const ui_input_t* in) {
    switch (in->type) {
    case INPUT_TYPE_NUMERIC: return ((const ui_input_numeric_t*)in)->value;
    case INPUT_TYPE_BYTE: return ((const ui_input_byte_t*)in)->value;
    case INPUT_TYPE_TOGGLE: return ((const ui_input_toggle_t*)in)->value;
    case INPUT_TYPE_SELECT: return ((const ui_input_select_t*)in)->value;
    default: return NULL;
    }
}
static const char* type_name(const ui_input_t* in) {
    static const char* n[] = { "numeric", "byte", "toggle", "select", "multiselect", "text" };
    return (unsigned)in->type < sizeof n / sizeof n[0] ? n[in->type] : "input";
}
static const char* visible_label(const ui_menu_item_t* it, int* box) {
    *box = (it->label[0] > 0 && it->label[0] < 0x10) ? it->label[0] : 0;
    return *box ? it->label + 1 : it->label; /* as _render_menu_item draws it: the icon byte dropped */
}
static void slug_of(const char* title, char* out, size_t n) {
    size_t j = 0;
    for (size_t i = 0; title[i] && j + 1 < n; i++) {
        char c = title[i];
        if (c >= 'A' && c <= 'Z') c += 32;
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) out[j++] = c;
        else if (j && out[j - 1] != '-') out[j++] = '-';
    }
    while (j && out[j - 1] == '-') j--;
    out[j] = 0;
    if (!j) snprintf(out, n, "untitled");
}
static void clean(char* s) { for (; *s; s++) if (*s == '\n' || *s == '\t') *s = ' '; }

/* ---- menus seen, their sheets and row signatures ---- */
#define MAX_MENUS 128
static struct { const ui_menu_t* m; char slug[64]; char sig[4096]; } known[MAX_MENUS]; static int known_n;
static int menu_id(const ui_menu_t* m) {
    for (int i = 0; i < known_n; i++) if (known[i].m == m) return i;
    if (known_n == MAX_MENUS) return MAX_MENUS - 1;
    known[known_n].m = m;
    char s[48]; slug_of(m->title, s, sizeof s);
    int dup = 0; for (int i = 0; i < known_n; i++) if (!strncmp(known[i].slug, s, strlen(s))) dup++;
    if (dup) snprintf(known[known_n].slug, sizeof known[known_n].slug, "%s-%d", s, dup + 1);
    else snprintf(known[known_n].slug, sizeof known[known_n].slug, "%s", s);
    return known_n++;
}
static void signature(const ui_menu_t* m, char* out, size_t n) {
    const ui_menu_item_t* it; out[0] = 0;
    for (size_t r = 0; (it = ui_menu_get_nth_item(m, r)); r++) {
        char row[160]; snprintf(row, sizeof row, "%s|%d|%s\n", it->label, it->on_select != NULL, it->select_str);
        strlcat(out, row, n);
    }
    if (!out[0]) strlcpy(out, "(no rows)", n);
}

/* ---- the walk ---- */
enum walk_mode { SURVEY, DRAW };
static enum walk_mode mode;
static bool focus[MAX_MENUS];                 /* DRAW: the menus to draw */
static bool visited[MAX_MENUS];               /* this pass */
static struct { int kind; eom_hal_button_t button; const ui_menu_t* menu; } root; /* how the walk began */
static struct { const ui_menu_t* m; int row; } path[16]; static int path_n;
static long steps;

static void open_main_screen(void) {
    dismiss_toast(); ui_close_all();
    if (&PAGE_EDGING_STATS) ui_open_page(&PAGE_EDGING_STATS, NULL);
    run_ms(100);
}
static void open_root(void) {
    open_main_screen();
    if (root.kind == 0) click(root.button); else { ui_open_menu(root.menu, NULL); run_ms(50); }
}
/* Back to the menu at path[0..n-1], the cursor on each row, the way a person gets there. */
static bool reopen(int n) {
    open_root();
    for (int i = 0; i < n; i++) {
        if (uitest_current_menu() != path[i].m) return false;
        cursor_to(path[i].row);
        if (i + 1 < n) { click(EOM_HAL_BUTTON_OK); dismiss_toast(); }
    }
    return true;
}
static void row_line(const char* sheet, const ui_menu_t* m, int r, size_t n, const ui_menu_item_t* it,
                     const char* kind, const char* target, const char* key, const char* result) {
    int box; const char* l = visible_label(it, &box);
    u8g2_SetFont(&host_display, UI_FONT_DEFAULT);
    int x = box ? 8 : 1, w = u8g2_GetUTF8Width(&host_display, l);
    // A row that opens a submenu ends in ">" (menu.c): its label must end before it.
    if (it->flags.opens_menu && strlen(l) < 20 && x + w > UI_MENU_MARKER_X - 1)
        PROBLEM("%s: \"%s\" runs into the submenu marker (ends at x=%d, marker at %d)", m->title, l, x + w, UI_MENU_MARKER_X);
    if (check_only) return;
    fprintf(rows_f, "%s\t%s\t%s\t%d\t%zu\t%s\t%s\t%s\t%s\t%s\t%s\t%zu\t%d\t%d\t%s\t%s\t%s\n", state_name, sheet, m->title, r, n,
            box ? (box == MENU_ICON_CHECKBOX_ON ? "[x]" : "[ ]") : "", l, kind, target ? target : "", key ? key : "",
            it->on_select == NULL ? "DEAD" : "", strlen(l), w, x + w, it->select_str[0] ? it->select_str : "ENTER",
            it->option_str, result ? result : "");
}

static void walk(void);
static void enter_submenu(const ui_menu_t* m, int r) {
    path[path_n].m = m; path[path_n].row = r; path_n++;
    walk();
    path_n--;
    dismiss_toast();
    if (uitest_current_menu() != m) { click(EOM_HAL_BUTTON_BACK); dismiss_toast(); }
}
static void walk(void) {
    const ui_menu_t* m = uitest_current_menu();
    if (!m) return;
    int id = menu_id(m);
    if (visited[id]) return;
    visited[id] = true;
    if (mode == SURVEY) signature(m, known[id].sig, sizeof known[id].sig);
    bool draw = mode == DRAW && focus[id];
    char sheet[100];
    if (strcmp(state_name, "default")) snprintf(sheet, sizeof sheet, "%s-%s", state_name, known[id].slug);
    else snprintf(sheet, sizeof sheet, "%s", known[id].slug);
    size_t n = 0; while (ui_menu_get_nth_item(m, n)) n++;
    if (draw && n == 0) {
        shot(sheet, m->title, "%s  (no rows)", m->title);
        if (!check_only) fprintf(rows_f, "%s\t%s\t%s\t-1\t0\t\t(no rows)\t\t\t\t\t0\t0\t0\t\t\t\n", state_name, sheet, m->title);
    }
    for (int r = 0; r < (int)n; r++) {
        if (++steps > 20000) { PROBLEM("walk too long, stopped in %s", m->title); return; }
        /* A row may also have put others in their place (Update): opened afresh. */
        if (uitest_current_menu() != m || !ui_menu_get_nth_item(m, n - 1)) {
            path[path_n].m = m; path[path_n].row = r;
            if (!reopen(path_n + 1)) { PROBLEM("%s: lost the menu at row %d", m->title, r + 1); return; }
        }
        cursor_to(r);
        if ((int)ui_menu_get_idx() != r) { PROBLEM("%s: cursor did not reach row %d", m->title, r + 1); return; }
        n = 0; while (ui_menu_get_nth_item(m, n)) n++;
        const ui_menu_item_t* p = ui_menu_get_nth_item(m, r);
        if (!p) break;
        ui_menu_item_t it = *p;
        if (draw) shot(sheet, m->title, "%s  row %d/%zu", m->title, r + 1, n);
        bool is_menu = it.on_select == ui_menu_cb_open_menu;
        if (it.on_select == NULL) {
            click(EOM_HAL_BUTTON_OK);
            if (ui_toast_is_active()) shot(sheet, m->title, "%s  row %d: OK on a row with no handler", m->title, r + 1);
            row_line(sheet, m, r, n, &it, "none", NULL, NULL, "no handler");
            dismiss_toast();
            continue;
        }
        size_t depth = uitest_menu_depth();
        click(EOM_HAL_BUTTON_OK); run_ms(100);
        const ui_input_t* in = uitest_current_input();
        const ui_menu_t* now = uitest_current_menu();
        char res[300] = "";
        if (in) {
            if (draw) {
                shot(sheet, m->title, "%s  row %d: %s input", m->title, r + 1, type_name(in));
                if (in->type == INPUT_TYPE_SELECT) {
                    const ui_input_select_t* s = (const ui_input_select_t*)in;
                    strlcat(res, "choices:", sizeof res);
                    for (size_t i = 0; i < s->option_count; i++) { strlcat(res, i ? " | " : " ", sizeof res); strlcat(res, (*s->options)[i].label, sizeof res); }
                } else if (in->type == INPUT_TYPE_NUMERIC) {
                    const ui_input_numeric_t* nu = (const ui_input_numeric_t*)in;
                    snprintf(res, sizeof res, "%d..%d step %d %s", nu->min, nu->max, nu->step, nu->unit ? nu->unit : "");
                } else if (in->type == INPUT_TYPE_BYTE) {
                    const ui_input_byte_t* b = (const ui_input_byte_t*)in;
                    snprintf(res, sizeof res, "%d..%d step %d %s (byte)", b->min, b->max, b->step, b->unit ? b->unit : "");
                }
                if (!in->help || !in->help[0]) strlcat(res, res[0] ? "; no help" : "no help", sizeof res);
                row_line(sheet, m, r, n, &it, type_name(in), in->title, key_of(input_value(in)), res);
            }
            click(EOM_HAL_BUTTON_BACK); /* leaves the input; nothing saved */
        } else if (now && now != m && uitest_menu_depth() > depth) {
            if (draw) row_line(sheet, m, r, n, &it, "submenu", now->title, NULL, visited[menu_id(now)] ? "drawn elsewhere" : "");
            enter_submenu(m, r);
        } else if (!now) {
            const ui_page_t* pg = uitest_current_page();
            if (draw) {
                if (ui_toast_is_active()) { snprintf(res, sizeof res, "message \"%s\"", ui_toast_get_str()); clean(res); }
                shot(sheet, m->title, "%s  row %d: OK -> %s", m->title, r + 1, pg && pg->title ? pg->title : "(no page)");
                row_line(sheet, m, r, n, &it, "page", pg && pg->title ? pg->title : "", NULL, res[0] ? res : "closes the menus, shows the page");
            }
            dismiss_toast();
            click(EOM_HAL_BUTTON_BACK); run_ms(100); /* most pages lead back; otherwise reopen() below */
        } else {
            bool changed = false;
            const ui_menu_item_t* after = ui_menu_get_nth_item(m, r);
            if (ui_toast_is_active()) {
                snprintf(res, sizeof res, "%smessage \"%s\"", is_menu ? "opens, then " : "", ui_toast_get_str());
                if (draw) shot(sheet, m->title, "%s  row %d: OK", m->title, r + 1);
            } else if (after && strcmp(after->label, it.label)) {
                int b; snprintf(res, sizeof res, "row becomes \"%s\"", visible_label(after, &b)); changed = true;
                if (draw) shot(sheet, m->title, "%s  row %d: after OK", m->title, r + 1);
            } else {
                size_t n2 = 0; while (ui_menu_get_nth_item(m, n2)) n2++;
                if (n2 != n) { snprintf(res, sizeof res, "menu now has %zu rows", n2); if (draw) shot(sheet, m->title, "%s  row %d: after OK", m->title, r + 1); }
                else strlcpy(res, "no visible effect", sizeof res);
            }
            clean(res);
            if (draw && is_menu) row_line(sheet, m, r, n, &it, "submenu", it.arg ? ((const ui_menu_t*)it.arg)->title : "", NULL, res);
            if (draw && !is_menu) row_line(sheet, m, r, n, &it, "action", NULL, NULL, res);
            dismiss_toast();
            after = ui_menu_get_nth_item(m, r);
            if (uitest_current_menu() == m && after && strcmp(after->label, it.label)) changed = true;
            if (changed && uitest_current_menu() == m) { cursor_to(r); click(EOM_HAL_BUTTON_OK); dismiss_toast(); } /* undo a toggle-like action */
        }
        dismiss_toast();
        if (uitest_current_menu() != m || (int)ui_menu_get_idx() != r) {
            path[path_n].m = m; path[path_n].row = r;
            if (!reopen(path_n + 1)) { PROBLEM("%s: could not get back after row %d", m->title, r + 1); return; }
        }
    }
}

/* ---- passes ---- */
/* set_config_value() ends here (src/config.c is not built): the one text setting a menu writes. */
static char host_update_url[200]; static bool host_config_full;
bool _config_defs(enum _config_def_operation op, cJSON* root, config_t* cfg, const char* key, const char* in, char* out, size_t len, bool* restart) {
    if (op != CFG_SET || !key || strcmp(key, "remote_update_url")) return false;
    if (!host_config_full) { strlcpy(host_update_url, in, sizeof host_update_url); cfg->remote_update_url = host_update_url; }
    return true;
}
static void reset_device(void) {
    dismiss_toast(); ui_close_all();
    cfg_defaults(&Config); Config.remote_update_url = (char*)REMOTE_UPDATE_URL; host_config_full = false;
    host_mode = 0; host_motor = 0; host_arousal = 0; host_recording = false; host_wifi_connected = false; host_bt_linked = false; host_plugins = 0; host_arousal_still = false; host_sensor_fault = false; host_pause_ms = -1;
}
static bool apply_state(const char* set) {
    char buf[300]; strlcpy(buf, set, sizeof buf);
    for (char* tok = strtok(buf, " "); tok; tok = strtok(NULL, " ")) {
        char* eq = strchr(tok, '='); if (!eq) continue; *eq = 0; const char* v = eq + 1;
        if (!strncmp(tok, "host:", 5)) {
            if (!strcmp(tok + 5, "recording")) host_recording = atoi(v);
            else if (!strcmp(tok + 5, "wifi")) host_wifi_connected = atoi(v);
            else if (!strcmp(tok + 5, "toy")) host_bt_linked = atoi(v);
            else if (!strcmp(tok + 5, "plugins")) host_plugins = atoi(v);
            continue;
        }
        size_t i; for (i = 0; i < sizeof cfg_fields / sizeof cfg_fields[0] && strcmp(cfg_fields[i].key, tok); i++) {}
        if (i == sizeof cfg_fields / sizeof cfg_fields[0]) { printf("  (state skipped: no setting %s in this tree)\n", tok); return false; }
        char* p = (char*)&Config + cfg_fields[i].off;
        if (cfg_fields[i].kind == 's') strlcpy(p, v, cfg_fields[i].size);
        else if (cfg_fields[i].kind == 'b') *(bool*)p = atoi(v);
        else if (cfg_fields[i].size == 1) *(uint8_t*)p = (uint8_t)atoi(v);
        else if (cfg_fields[i].size == 2) *(uint16_t*)p = (uint16_t)atoi(v);
        else *(int*)p = atoi(v);
    }
    return true;
}
static const eom_hal_button_t root_buttons[] = { EOM_HAL_BUTTON_MENU, EOM_HAL_BUTTON_BACK };
static const char* button_name(eom_hal_button_t b) { return b == EOM_HAL_BUTTON_MENU ? "MENU" : b == EOM_HAL_BUTTON_BACK ? "BACK" : "?"; }
/* One pass over everything reachable: from each button of the main screen, then (DRAW in the
 * default state) the menus nothing reached. set==NULL: default state. */
static void pass_all(enum walk_mode md, const char* set) {
    mode = md;
    memset(visited, 0, sizeof visited);
    for (size_t b = 0; b < sizeof root_buttons / sizeof root_buttons[0]; b++) {
        reset_device(); if (set) apply_state(set);
        root.kind = 0; root.button = root_buttons[b];
        open_root();
        if (!uitest_current_menu()) continue;
        if (md == DRAW && !strcmp(state_name, "default")) {
            printf("  %s on the main screen opens %s\n", button_name(root.button), uitest_current_menu()->title);
            if (!check_only) fprintf(roots_f, "%s on the main screen\t%s\n", button_name(root.button), uitest_current_menu()->title);
        }
        path_n = 0; walk();
    }
    for (int i = 0; i < all_menus_n; i++) {
        int id = menu_id(all_menus[i]);
        if (visited[id]) continue;
        reset_device(); if (set) apply_state(set);
        root.kind = 1; root.menu = all_menus[i];
        open_root();
        if (uitest_current_menu() != all_menus[i]) continue;
        if (md == DRAW && focus[id] && !strcmp(state_name, "default")) {
            printf("  not reachable from the main screen: %s\n", all_menus[i]->title);
            if (!check_only) fprintf(roots_f, "not reachable from the main screen at defaults (opened directly)\t%s\n", all_menus[i]->title);
        }
        path_n = 0; walk();
    }
}

/* STOP (MID on the main screen) stops the motor as it goes down, however long it is held (the HAL
 * sends DOWN, then PRESS up to half a second, HOLD after that, nothing for a very short tap), also
 * with a message on screen, and once stopped it stays so through the rest of the push. */
static void check_stop_button(void) {
    static const int rest[] = { -1, EOM_HAL_BUTTON_PRESS, EOM_HAL_BUTTON_HOLD };
    static const char* rest_name[] = { "a very short tap", "a press", "a hold" };
    for (int toast = 0; toast < 3; toast++) {
        for (int i = 0; i < 3; i++) {
            reset_device(); open_main_screen();
            if (toast == 1) ui_toast("%s", "Message");
            if (toast == 2) ui_toast_blocking("%s", "Busy");
            run_ms(50);
            host_mode = 1; host_motor = 200;
            host_button_cb(EOM_HAL_BUTTON_MID, EOM_HAL_BUTTON_DOWN);
            bool at_once = host_mode == 0 && host_motor == 0;
            run_ms(80);
            if (rest[i] >= 0) host_button_cb(EOM_HAL_BUTTON_MID, (eom_hal_button_event_t)rest[i]);
            run_ms(60);
            if (!at_once || host_mode != 0 || host_motor != 0)
                PROBLEM("STOP: %s%s leaves the motor at %d in mode %d%s", rest_name[i],
                        toast == 1 ? " with a message up" : toast == 2 ? " with a blocking message up" : "",
                        host_motor, host_mode, at_once ? "" : " (not stopped as it went down)");
            ui_toast_clear();
        }
    }
    /* The button beside STOP goes down with it and is let go last: the motor stays off. A push of it
     * after that works again. */
    reset_device(); open_main_screen();
    host_mode = 1; host_motor = 200;
    host_button_cb(EOM_HAL_BUTTON_MID, EOM_HAL_BUTTON_DOWN); host_buttons = EOM_HAL_BUTTON_MID;
    host_button_cb(EOM_HAL_BUTTON_OK, EOM_HAL_BUTTON_DOWN); host_buttons |= EOM_HAL_BUTTON_OK;
    run_ms(150);
    host_button_cb(EOM_HAL_BUTTON_MID, EOM_HAL_BUTTON_PRESS); host_buttons = EOM_HAL_BUTTON_OK;
    host_button_cb(EOM_HAL_BUTTON_OK, EOM_HAL_BUTTON_PRESS); host_buttons = 0;
    run_ms(60);
    if (host_mode != 0 || host_motor != 0)
        PROBLEM("STOP together with OK leaves mode %d, motor %d", host_mode, host_motor);
    click(EOM_HAL_BUTTON_OK);
    if (host_mode != 1) PROBLEM("OK does not start automatic mode after STOP together with OK");
    reset_device();
}

/* A button's release counts only on the screen it went down on. BACK and OK pushed together in a menu
 * or on the chart page: BACK leaves it, and the release of OK must not start automatic mode on the
 * main screen, nor end a session there. A message that comes up while a button is down stays. */
static void both(eom_hal_button_t first, eom_hal_button_t second, eom_hal_button_event_t end) {
    host_button_cb(first, EOM_HAL_BUTTON_DOWN); host_buttons = first;
    run_ms(30);
    host_button_cb(second, EOM_HAL_BUTTON_DOWN); host_buttons |= second;
    run_ms(100);
    host_button_cb(first, end); host_buttons = second;
    host_button_cb(second, end); host_buttons = 0;
    run_ms(60);
}
extern const ui_page_t EDGING_CHART_PAGE;
extern const ui_menu_t UPDATE_MENU, BLUETOOTH_SCAN_MENU, NETWORKING_MENU, UI_LANGUAGE_MENU, CONNECTED_ACCESSORIES_MENU, ACCESSORY_PORT_MENU;
static void check_press_screen(void) {
    for (int start = 0; start < 3; start++) for (int m = 0; m < 2; m++) {
        static const char* from[] = { "the Main Menu", "the Edging Menu", "the chart page" };
        reset_device(); open_main_screen();
        if (start == 2) { ui_open_page(&EDGING_CHART_PAGE, NULL); run_ms(50); }
        else click(start == 0 ? EOM_HAL_BUTTON_MENU : EOM_HAL_BUTTON_BACK);
        host_mode = m; host_motor = m ? 120 : 0;
        both(EOM_HAL_BUTTON_BACK, EOM_HAL_BUTTON_OK, EOM_HAL_BUTTON_PRESS);
        if (uitest_current_menu() || uitest_current_page() != &PAGE_EDGING_STATS) PROBLEM("BACK with OK does not leave %s", from[start]);
        if (host_mode != m) PROBLEM("BACK with OK in %s: mode %d became %d", from[start], m, host_mode);
        click(EOM_HAL_BUTTON_OK);
        if (host_mode == m) PROBLEM("OK does nothing on the main screen after BACK with OK in %s", from[start]);
    }
    static const eom_hal_button_t bs[] = { EOM_HAL_BUTTON_BACK, EOM_HAL_BUTTON_MID, EOM_HAL_BUTTON_OK, EOM_HAL_BUTTON_MENU };
    for (int i = 0; i < 4; i++) for (int before = 0; before < 2; before++) {
        reset_device(); open_main_screen();
        if (before) { ui_toast("%s", "First"); run_ms(50); }
        host_mode = 1; host_motor = 120;
        host_button_cb(bs[i], EOM_HAL_BUTTON_DOWN); run_ms(50);
        ui_toast("%s", "Second"); run_ms(30);
        if (bs[i] == EOM_HAL_BUTTON_MID) { host_mode = 1; host_motor = 120; } /* started again meanwhile */
        host_button_cb(bs[i], EOM_HAL_BUTTON_PRESS); run_ms(30);
        if (!ui_toast_is_active()) PROBLEM("button %d closes a message that came up while it was down", bs[i]);
        if (uitest_current_menu()) PROBLEM("button %d opens a menu behind a message", bs[i]);
        if (bs[i] == EOM_HAL_BUTTON_MID && (host_mode || host_motor)) PROBLEM("STOP let go over a new message leaves the motor on");
        click(bs[i]);
        if (ui_toast_is_active()) PROBLEM("button %d does not close the message at the next press", bs[i]);
    }
    reset_device();
}

/* Two buttons caught together on a dark screen only wake it, whichever is let go first; STOP still
 * stops the motor, also as the second one; and BACK with OK for 5 s still unlocks. */
static void go_dark(void) { Config.screen_timeout_seconds = 1; run_ms(3000); Config.screen_timeout_seconds = 0; }
static void check_dark_grab(void) {
    static const eom_hal_button_t b[] = { EOM_HAL_BUTTON_BACK, EOM_HAL_BUTTON_OK, EOM_HAL_BUTTON_MENU };
    for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) for (int m = 0; m < 2; m++) {
        if (i == j) continue;
        reset_device(); open_main_screen(); host_mode = m; host_motor = m ? 120 : 0;
        go_dark();
        both(b[i], b[j], EOM_HAL_BUTTON_PRESS);
        if (host_mode != m || uitest_current_menu()) PROBLEM("dark screen, buttons %d and %d together: mode %d became %d%s", b[i], b[j], m, host_mode, uitest_current_menu() ? ", a menu opened" : "");
        click(EOM_HAL_BUTTON_OK);
        if (host_mode == m) PROBLEM("dark screen, after buttons %d and %d together: OK does nothing", b[i], b[j]);
    }
    for (int i = 0; i < 3; i++) {
        reset_device(); open_main_screen(); host_mode = 1; host_motor = 120;
        go_dark();
        host_button_cb(b[i], EOM_HAL_BUTTON_DOWN); host_buttons = b[i]; run_ms(30);
        host_button_cb(EOM_HAL_BUTTON_MID, EOM_HAL_BUTTON_DOWN); host_buttons |= EOM_HAL_BUTTON_MID;
        if (host_mode || host_motor) PROBLEM("dark screen, button %d then STOP: the motor runs on", b[i]);
        run_ms(100);
        host_button_cb(EOM_HAL_BUTTON_MID, EOM_HAL_BUTTON_PRESS); host_buttons = b[i];
        host_button_cb(b[i], EOM_HAL_BUTTON_PRESS); host_buttons = 0; run_ms(60);
        if (host_mode || host_motor) PROBLEM("dark screen, button %d with STOP: the motor starts again", b[i]);
    }
    reset_device(); open_main_screen(); control_lock_engage("test"); go_dark();
    host_button_cb(EOM_HAL_BUTTON_BACK, EOM_HAL_BUTTON_DOWN); host_button_cb(EOM_HAL_BUTTON_OK, EOM_HAL_BUTTON_DOWN);
    host_buttons = EOM_HAL_BUTTON_BACK | EOM_HAL_BUTTON_OK; run_ms(5200); host_buttons = 0; run_ms(60);
    if (control_lock_is_locked()) PROBLEM("dark screen: BACK and OK held for 5 s do not unlock");
    if (host_mode || uitest_current_menu()) PROBLEM("dark screen: unlocking does something else too");
    control_lock_release();
    reset_device();
}

/* The main screen in manual mode with the motor off: the control loop has nothing new to report, but
 * what changes must still be drawn at once: the pressure, the inflation check, and a message, also
 * one posted by another task just then. */
static void check_drawn(const char* what) {
    uint8_t before[1024], *buf = u8g2_GetBufferPtr(&host_display);
    run_ms(30);
    memcpy(before, buf, sizeof before);
    ui_redraw_all(); run_ms(30);
    if (memcmp(before, buf, sizeof before)) PROBLEM("idle main screen: %s is not drawn until something else is", what);
}
static void post_while_drawing(void) { host_on_draw = NULL; ui_toast("%s", "Posted meanwhile"); }
static void check_idle_screen(void) {
    uint16_t pressure = host_pressure;
    reset_device(); Config.inflation_target_percent = 78; open_main_screen(); run_ms(5000);
    host_arousal_still = true; run_ms(100);
    check_drawn("nothing");
    host_pressure = 3000; check_drawn("a pressure change");
    host_inflation_percent = 80; host_inflation_status = 3; check_drawn("the inflation check");
    host_inflation_status = 1; check_drawn("the inflation mark");
    ui_toast("%s", "Message"); check_drawn("a message");
    ui_toast_clear(); check_drawn("the end of a message");
    ui_toast_multiline("Help\ntext"); check_drawn("a long message");
    ui_toast_clear(); run_ms(30);
    host_on_draw = post_while_drawing; ui_redraw_all(); run_ms(10); host_on_draw = NULL;
    check_drawn("a message posted while the screen is drawn");
    host_pressure = pressure; host_inflation_percent = host_inflation_status = 0;
    reset_device();
}

/* A pressure sensor fault: the main screen shows no pressure (the last one is old: a change of it
 * must not show), and AUTO, which the control loop stops again, says why. */
static void check_sensor_fault(void) {
    uint8_t shown[1024], *buf = u8g2_GetBufferPtr(&host_display);
    uint16_t pressure = host_pressure;
    reset_device(); Config.inflation_target_percent = 78; host_inflation_percent = 70; host_inflation_status = 2;
    open_main_screen(); run_ms(5000);
    host_arousal_still = true; run_ms(100); memcpy(shown, buf, sizeof shown);
    host_sensor_fault = true; check_drawn("a sensor fault");
    if (!memcmp(shown, buf, sizeof shown)) PROBLEM("sensor fault: the main screen looks the same");
    shot("main-screen", "Main screen", "Main screen  pressure sensor fault");
    memcpy(shown, buf, sizeof shown);
    host_pressure = 1000; host_inflation_percent = 24; ui_redraw_all(); run_ms(30);
    if (memcmp(shown, buf, sizeof shown)) PROBLEM("sensor fault: the main screen still shows a pressure");
    for (int i = 0; i < 2; i++) {
        host_mode = 0; click(EOM_HAL_BUTTON_OK);
        if (!strstr(ui_toast_get_str(), "sensor fault")) PROBLEM("sensor fault: AUTO is refused without a message");
        dismiss_toast();
    }
    host_sensor_fault = false; host_mode = 0; click(EOM_HAL_BUTTON_OK);
    if (ui_toast_is_active()) PROBLEM("AUTO shows \"%s\" without a sensor fault", ui_toast_get_str());
    host_pressure = pressure; host_inflation_percent = host_inflation_status = 0;
    reset_device();
}

/* While the controls are locked a message closes by itself after 5 s; a blocking one stays. */
static void check_locked_message(void) {
    reset_device(); open_main_screen();
    ui_toast("%s", "Message"); run_ms(20000);
    if (!ui_toast_is_active()) PROBLEM("a message closes by itself although the controls are not locked");
    control_lock_engage("test"); run_ms(4500);
    if (!ui_toast_is_active()) PROBLEM("locked: the message closes too soon");
    run_ms(1000);
    if (ui_toast_is_active()) PROBLEM("locked: the message stays");
    ui_toast_blocking("%s", "Busy"); run_ms(20000);
    if (!ui_toast_is_active()) PROBLEM("locked: a blocking message closes by itself");
    ui_toast_clear();
    Config.screen_timeout_seconds = 1; run_ms(3000);
    ui_toast("%s", "Message"); run_ms(20000);
    if (!ui_toast_is_active()) PROBLEM("locked, screen off: the message closes unseen");
    Config.screen_timeout_seconds = 0; click(EOM_HAL_BUTTON_OK); run_ms(5500);
    if (ui_toast_is_active()) PROBLEM("locked, screen on again: the message stays");
    control_lock_release();
    reset_device();
}

/* The pause after a stop is shown with its seconds, and only in automatic mode. */
static void check_pause(void) {
    uint8_t running[1024], shown[1024], *buf = u8g2_GetBufferPtr(&host_display);
    reset_device(); open_main_screen(); host_mode = 1; run_ms(15000); /* the arousal peak mark fades */
    host_arousal_still = true; run_ms(100); memcpy(running, buf, sizeof running);
    host_pause_ms = 3000; check_drawn("the pause after a stop");
    shot("main-screen", "Main screen", "Main screen  pause after a stop");
    memcpy(shown, buf, sizeof shown);
    if (!memcmp(running, shown, sizeof shown)) PROBLEM("the pause after a stop is not shown");
    host_pause_ms = 2001; check_drawn("the pause");
    if (memcmp(shown, buf, sizeof shown)) PROBLEM("pause: 3 s changes too early");
    host_pause_ms = 2000; check_drawn("the pause's next second");
    if (!memcmp(shown, buf, sizeof shown)) PROBLEM("pause: the seconds stand still");
    host_pause_ms = -1; check_drawn("the end of the pause");
    if (memcmp(running, buf, sizeof running)) PROBLEM("the pause is still shown after it has ended");
    reset_device();
}

/* In automatic mode and in plugin control the right button switches to manual, and says so. */
static void check_right_label(void) {
    static bool label[2][43][9];
    for (int m = 1; m <= 2; m++) {
        reset_device(); open_main_screen(); host_mode = m; ui_redraw_all(); run_ms(30);
        for (int x = 0; x < 42; x++) for (int y = 0; y < 9; y++) label[m - 1][x][y] = pixel(86 + x, 55 + y);
        click(EOM_HAL_BUTTON_OK);
        if (host_mode != 0) PROBLEM("the right button does not switch from mode %d to manual", m);
    }
    if (memcmp(label[0], label[1], sizeof label[0])) PROBLEM("plugin control: the right button does the same as in automatic mode but reads differently");
    reset_device();
}

/* A bar never gets shorter as its value grows, and is full from full scale on. Nothing is drawn left of
 * it but its letter. */
static int bar_length(int y) { int n = 0; for (int x = 8; x < 127 && pixel(x, y + 1); x++) n++; return n; }
static void check_bars(void) {
    static const int limits[] = { 10, 158, 200, 600 }; /* full scale up to 3162 */
    for (size_t i = 0; i < sizeof limits / sizeof limits[0]; i++) {
        int last = 0;
        reset_device(); Config.sensitivity_threshold = limits[i]; Config.motor_max_speed = 255;
        open_main_screen(); host_mode = 1; host_motor = 0; run_ms(100);
        bool letter[7][9];
        for (int x = 0; x < 7; x++) for (int y = 0; y < 9; y++) letter[x][y] = pixel(x, 10 + y);
        for (int a = 0; a <= 4095; a += 15) {
            host_arousal = a; host_motor = a / 16; ui_redraw_all(); run_ms(10);
            int n = bar_length(EOM_DISPLAY_HEIGHT - 18);
            if (n < last) { PROBLEM("limit %d: the arousal bar shrinks from %d to %d px at arousal %d", limits[i], last, n, a); break; }
            last = n;
        }
        if (last != 119) PROBLEM("limit %d: the arousal bar is %d px long at arousal 4095, not 119", limits[i], last);
        for (int x = 0; x < 7; x++) for (int y = 0; y < 9; y++) if (letter[x][y] != pixel(x, 10 + y)) { PROBLEM("the speed bar draws over its letter"); x = 7; break; }
    }
    reset_device();
}

/* An input that applies each turn of the knob at once (Sensor Sensitivity, LED Brightness) puts the
 * saved value back in when it closes without SAVE, whichever way it closes, and keeps the new one
 * after SAVE. Also if a settings change from a client or a plugin has written the saved value to the
 * hardware meanwhile (`others_write`). */
static bool keep_message; /* press_row() leaves the row's message on screen */
static bool press_row(const char* label) {
    for (int i = 0; i < all_menus_n; i++) {
        open_main_screen(); ui_open_menu(all_menus[i], NULL); run_ms(50);
        if (uitest_current_menu() != all_menus[i]) continue;
        const ui_menu_item_t* it;
        for (int r = 0; (it = ui_menu_get_nth_item(all_menus[i], r)); r++) {
            if (strcmp(it->label, label)) continue;
            cursor_to(r); click(EOM_HAL_BUTTON_OK);
            if (!keep_message) dismiss_toast();
            return true;
        }
    }
    return false;
}
static bool open_row(const char* label) { return press_row(label) && uitest_current_input() != NULL; }
/* Rows that make the main task wait stop toys and wired accessories first, not only the motor. */
static void check_menu_wait(const char* label, const char* set) {
    reset_device();
    if (!apply_state(set)) return;
    host_motor = 150; host_toy = 150; host_waits = 0; host_wait_toy = 0;
    if (!press_row(label)) { PROBLEM("%s: no such row", label); return; }
    if (!host_waits || host_wait_toy || host_motor) PROBLEM("%s: %d waits, toys at %d meanwhile, motor %d", label, host_waits, host_wait_toy, host_motor);
    host_toy = 0;
    reset_device();
}
/* Check for Updates tells a failed online check from an answer that there is nothing newer. */
static void check_update_messages(void) {
    static const struct { int online; const char* want; } c[] = {
        { UM_UPDATE_NOT_AVAILABLE, "No updates found." }, { UM_UPDATE_NOT_CHECKED, "Online check failed." } };
    for (int i = 0; i < 2; i++) {
        reset_device(); host_online_update = c[i].online;
        open_main_screen(); ui_open_menu(&UPDATE_MENU, NULL); run_ms(50);
        cursor_to(0); click(EOM_HAL_BUTTON_OK);
        if (strncmp(ui_toast_get_str(), c[i].want, strlen(c[i].want))) PROBLEM("Check for Updates: \"%s\" where \"%s\" was expected", ui_toast_get_str(), c[i].want);
        if (i) shot("update", "Update", "Update  the online check failed");
    }
    host_online_update = UM_UPDATE_NOT_AVAILABLE;
    reset_device();
}
/* The Arousal Chart: however high the arousal, its line stays within the chart, at the top. */
static void check_chart_top(void) {
    static const int times[] = { 2, 5, 9, 10, 12, 20, 60 };
    for (int i = 0; i < 7; i++) {
        reset_device(); Config.sensitivity_threshold = 200; host_arousal_still = true; host_arousal = 200 * times[i];
        open_main_screen(); ui_open_page(&EDGING_CHART_PAGE, NULL); run_ms(1000);
        int y = 0; while (y < 64 && !pixel(125, y + UI_BUTTON_HEIGHT + 2)) y++;
        if (y != 0) PROBLEM("Arousal Chart: at %d times the limit the line is %d pixels below the top", times[i], y);
        if (i == 6) shot("arousal-chart", "Arousal Chart", "Arousal Chart  far above the limit");
    }
    host_arousal = 0; host_arousal_still = false;
    reset_device();
}
/* The limit's message on the main screen ends, also when the device has been on for longer than 32 bits of ms. */
static int notice_pixels(void) { int n = 0; for (int y = 20; y < 44; y++) for (int x = 0; x < 24; x++) n += pixel(x, y); return n; } /* where the plug is without it */
static void check_notice_ends(void) {
    static const double days[] = { 0.01, 25, 49.7, 49.8, 60 };
    int64_t was = host_clock_us;
    for (int i = 0; i < 5; i++) {
        host_clock_us = (int64_t)(days[i] * 86400e6);
        reset_device(); open_main_screen(); host_mode = 1; host_arousal_still = true; run_ms(3000);
        int before = notice_pixels();
        turn(1); run_ms(100);
        if (!before || notice_pixels() == before) PROBLEM("%.1f days on: the knob shows no message with the limit", days[i]);
        run_ms(4000);
        if (notice_pixels() != before) PROBLEM("%.1f days on: the message with the limit does not go", days[i]);
    }
    host_clock_us = was; reset_device();
}
/* Beta Updates: shows and changes which of the project's two addresses is set, and leaves any other alone. */
static void check_beta_updates(void) {
    static const struct { const char* suffix; bool on; } two[] = { { "", false }, { "/test", true }, { "/", false }, { "/test/", true } };
    char url[200];
    for (int i = 0; i < 4; i++) for (int full = 0; full < 2; full++) {
        snprintf(url, sizeof url, "%s%s", REMOTE_UPDATE_URL, two[i].suffix);
        reset_device(); Config.remote_update_url = url; host_config_full = full;
        open_main_screen(); ui_open_menu(&UPDATE_MENU, NULL); run_ms(50);
        const ui_menu_item_t* it = ui_menu_get_nth_item(&UPDATE_MENU, 2);
        const char* rows[] = { "\x04 Beta Updates", "\x05 Beta Updates" };
        if (!it || (it->label[0] == rows[0][0]) == two[i].on || strcmp(it->label + 1, rows[0] + 1)) { PROBLEM("Beta Updates: at \"%s\" the row is \"%s\"", two[i].suffix, it ? it->label : "missing"); continue; }
        char before = it->label[0];
        cursor_to(2); click(EOM_HAL_BUTTON_OK);
        if (i < 2 && !full) shot("update", "Update", "Update  Beta Updates %s", two[i].on ? "on" : "off");
        click(EOM_HAL_BUTTON_MID);
        if (i == 0 && !full) shot("update", "Update", "Update  Beta Updates, HELP");
        dismiss_toast(); turn(two[i].on ? -1 : 1); click(EOM_HAL_BUTTON_OK);
        const char* want = full ? "Not changed:\nlow memory." : "Saved!";
        if (strcmp(ui_toast_get_str(), want)) PROBLEM("Beta Updates from \"%s\" says \"%s\", not \"%s\"", two[i].suffix, ui_toast_get_str(), want);
        dismiss_toast(); run_ms(50);
        if (!full) snprintf(url, sizeof url, "%s%s", REMOTE_UPDATE_URL, two[i].on ? "" : "/test");
        if (strcmp(Config.remote_update_url, url)) PROBLEM("Beta Updates from \"%s\" sets \"%s\"", two[i].suffix, Config.remote_update_url);
        click(EOM_HAL_BUTTON_BACK); run_ms(50);
        ui_close_all(); ui_open_menu(&UPDATE_MENU, NULL); run_ms(50);
        it = ui_menu_get_nth_item(&UPDATE_MENU, 2);
        if (!it || (it->label[0] == before) != full) PROBLEM("Beta Updates from \"%s\": the row then says \"%s\"", two[i].suffix, it ? it->label : "missing");
    }
    static const struct { char* url; const char* want; } other[] = {
        { "https://example.org/feed", "Your own update\naddress is set." }, { "", "Online updates are\nturned off." }, { NULL, "Online updates are\nturned off." } };
    for (int i = 0; i < 3; i++) {
        reset_device(); Config.remote_update_url = other[i].url;
        open_main_screen(); ui_open_menu(&UPDATE_MENU, NULL); run_ms(50);
        cursor_to(2); click(EOM_HAL_BUTTON_OK);
        if (strcmp(ui_toast_get_str(), other[i].want)) PROBLEM("Beta Updates with another address says \"%s\"", ui_toast_get_str());
        if (i < 2) shot("update", "Update", "Update  Beta Updates, %s", i ? "updates off" : "an address of one's own");
        if (Config.remote_update_url != other[i].url) PROBLEM("Beta Updates changes an address the user set");
    }
    reset_device();
}
/* Update Plugins: what it does not interrupt, what it finds, and how it ended. */
static void update_plugins_row(void) {
    open_main_screen(); ui_open_menu(&UPDATE_MENU, NULL); run_ms(50);
    cursor_to(1); click(EOM_HAL_BUTTON_OK);
}
static void check_update_plugins(void) {
    static const struct { const char* set; int mode, motor; bool lock; size_t heap; int error, updates; const char* want; } c[] = {
        { "host:wifi=1", 0, 0, false, 0, 0, 0, "No plugins loaded" },
        { "host:plugins=6", 0, 0, false, 0, 0, 0, "No Wi-Fi." },
        { "host:plugins=6 host:wifi=1", 1, 120, false, 0, 0, 1, "Stop the motor or\nsession first." },
        { "host:plugins=6 host:wifi=1", 0, 60, false, 0, 0, 1, "Stop the motor or\nsession first." },
        { "host:plugins=6 host:wifi=1 host:recording=1", 0, 0, false, 0, 0, 1, "Stop the recording\nfirst." },
        { "host:plugins=6 host:wifi=1", 0, 0, false, 49999, 0, 1, "Low memory.\nRestart the device\nand try again." },
        { "host:plugins=6 host:wifi=1", 0, 0, false, 0, PLUGIN_UPDATE_NO_ANSWER, 1, "No answer from\nGitHub." },
        { "host:plugins=6 host:wifi=1", 0, 0, false, 0, PLUGIN_UPDATE_REFUSED, 1, "Not found on\nGitHub." },
        { "host:plugins=6 host:wifi=1", 0, 0, false, 0, PLUGIN_UPDATE_BROKEN, 1, "Damaged download." },
        { "host:plugins=6 host:wifi=1", 0, 0, false, 0, PLUGIN_UPDATE_NEWER, 1, "Update the\nfirmware first." },
        { "host:plugins=6 host:wifi=1", 0, 0, false, 0, 0, 0, "All plugins are\nup to date." },
        { "host:plugins=6 host:wifi=1", 0, 0, false, 0, 0, 2, "No update here.\nSelect one to see\nwhy." },
    };
    for (size_t i = 0; i < sizeof c / sizeof c[0]; i++) {
        reset_device(); apply_state(c[i].set);
        host_mode = c[i].mode; host_motor = c[i].motor; host_waits = 0;
        host_free_heap = c[i].heap ? c[i].heap : 1 << 20; host_list_error = c[i].error; host_list_updates = c[i].updates;
        update_plugins_row();
        if (strcmp(ui_toast_get_str(), c[i].want)) PROBLEM("Update Plugins: \"%s\" where \"%s\" was expected", ui_toast_get_str(), c[i].want);
        /* What runs goes on: nothing was stopped, nothing waited for. */
        if (c[i].motor && (host_motor != c[i].motor || host_mode != c[i].mode || host_waits)) PROBLEM("Update Plugins touches a running session: motor %d, mode %d, %d waits", host_motor, host_mode, host_waits);
        if (strstr(c[i].set, "recording") && !host_recording) PROBLEM("Update Plugins stops a recording");
        char said[80]; strlcpy(said, c[i].want, sizeof said); clean(said);
        shot("update-plugins", "Update Plugins", "Update Plugins  %s", said);
        host_motor = 0; host_mode = 0;
    }
    reset_device(); open_main_screen(); ui_open_menu(&UPDATE_MENU, NULL); run_ms(50);
    ui_toast_blocking("%s", "Updating 1/2\nPost-Orgasm Torture"); ui_toast_set_progress(5000, 8000);
    shot("update-plugins", "Update Plugins", "Update Plugins  under way");
    ui_toast_clear();
    /* What it found, each row's message, then the update with every end it can have. */
    for (int end = 0; end < 3; end++) {
        reset_device(); apply_state("host:plugins=6 host:wifi=1"); host_free_heap = 1 << 20;
        host_list_error = 0; host_list_updates = 1; host_run_ends = end == 1; host_loads_fail = end == 2;
        update_plugins_row();
        const ui_menu_item_t* it = ui_menu_get_nth_item(&UPDATE_MENU, 0);
        if (!it || strcmp(it->label, "Update now (2)") || !ui_menu_get_nth_item(&UPDATE_MENU, 5) || ui_menu_get_nth_item(&UPDATE_MENU, 6)) PROBLEM("Update Plugins: not two updates and three that are not made here");
        for (int phase = 0; phase < 2; phase++) {
            const char* when = !phase ? "found" : end == 0 ? "done" : end == 1 ? "done, the connection broke" : "done, one waits for a restart";
            if (phase) {
                cursor_to(0); click(EOM_HAL_BUTTON_OK);
                const char* want = end == 0 ? "Updated: 2\nNot updated: 3" : end == 1 ? "Updated: 1\nNot updated: 4" : "Updated: 2\nAfter a restart: 1\nNot updated: 3";
                if (strcmp(ui_toast_get_str(), want)) PROBLEM("Update Plugins ended with \"%s\", not \"%s\"", ui_toast_get_str(), want);
                if (strncmp(host_wait_text, "Updating 2/2\nDG-Lab", 19)) PROBLEM("Update Plugins says \"%s\" at the second plugin", host_wait_text);
                shot("update-plugins", "Update Plugins", "Update Plugins  %s", when);
                dismiss_toast();
            }
            if (end && !phase) continue;
            for (int r = 0; (it = ui_menu_get_nth_item(&UPDATE_MENU, r)); r++) {
                cursor_to(r); run_ms(50);
                if (r % 3 == 0) shot("update-plugins", "Update Plugins", "Update Plugins  %s, row %d", when, r + 1);
                if (it->arg == NULL) continue;
                click(EOM_HAL_BUTTON_OK);
                if (!ui_toast_is_active()) PROBLEM("Update Plugins: row \"%s\" says nothing", it->label);
                shot("update-plugins", "Update Plugins", "%s: %s", when, it->label);
                dismiss_toast();
            }
        }
        /* BACK leaves it, and the menu is as before when it is opened again. */
        click(EOM_HAL_BUTTON_BACK);
        if (uitest_current_menu()) PROBLEM("BACK does not leave Update Plugins");
        ui_open_menu(&UPDATE_MENU, NULL); run_ms(50);
        it = ui_menu_get_nth_item(&UPDATE_MENU, 0);
        if (!it || strcmp(it->label, "Check for Updates")) PROBLEM("the Update menu does not start afresh");
    }
    host_list_updates = host_run_ends = host_loads_fail = 0;
    reset_device();
}
static void check_port_scan(void) {
    reset_device(); open_main_screen(); ui_open_menu(&ACCESSORY_PORT_MENU, NULL); run_ms(50);
    host_mode = 1; host_motor = 150; host_toy = 150; host_waits = 0; host_wait_toy = 0;
    cursor_to(0); click(EOM_HAL_BUTTON_OK);
    if (!host_waits || host_wait_toy || host_motor || host_mode) PROBLEM("Accessory Port scan: %d waits, toys at %d meanwhile, motor %d, mode %d", host_waits, host_wait_toy, host_motor, host_mode);
    if (!strstr(host_wait_text, "Motor stopped") || !strstr(host_wait_text, "Scanning")) PROBLEM("Accessory Port scan during a session says \"%s\"", host_wait_text);
    host_toy = 0;
    reset_device();
}
/* What Networking > Connect says when it fails: the reason the driver gave, if it told one. */
static void check_connect_message(void) {
    static const struct { int error, failure; const char* text; } cases[] = {
        { ESP_FAIL, WIFI_JOIN_WRONG_PASSWORD, "Wrong password?" },
        { ESP_ERR_TIMEOUT, WIFI_JOIN_WRONG_PASSWORD, "Wrong password?" },
        { ESP_FAIL, WIFI_JOIN_NOT_FOUND, "Network not found." },
        { ESP_FAIL, WIFI_JOIN_NEEDS_PASSWORD, "The network needs a password." },
        { ESP_FAIL, WIFI_JOIN_SECURITY, "Network has no WPA2 or WPA3." },
        { ESP_ERR_TIMEOUT, WIFI_JOIN_NO_FAILURE, "No connection yet, still trying." },
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        reset_device(); apply_state("wifi_on=1 wifi_ssid=HomeNetwork");
        host_wifi_error = cases[i].error; host_wifi_failure = cases[i].failure;
        keep_message = true;
        if (!press_row("Connect to HomeNetwork")) PROBLEM("Connect: no such row");
        keep_message = false;
        char want[80]; snprintf(want, sizeof want, "Failed to connect:\n%s", cases[i].text);
        const char* got = ui_toast_is_active() ? ui_toast_get_str() : "";
        if (strcmp(got, want)) PROBLEM("Connect failing with %d, %d says \"%s\"", cases[i].error, cases[i].failure, got);
        run_ms(100);
        shot("connect-message", "Networking", "Connect failed: %s", cases[i].text);
        dismiss_toast();
    }
    host_wifi_error = host_wifi_failure = 0;
    reset_device();
}
static void hold(eom_hal_button_t b) { host_button_cb(b, EOM_HAL_BUTTON_DOWN); run_ms(600); host_button_cb(b, EOM_HAL_BUTTON_HOLD); run_ms(60); }
/* Holding a button does what pressing it does where nothing can start the motor (a row's ENTER, EDIT
 * and HELP, an input's SAVE and HELP, closing a message, BACK on a page), and nothing elsewhere. */
static void check_hold(void) {
    static const eom_hal_button_t right[] = { EOM_HAL_BUTTON_OK, EOM_HAL_BUTTON_MENU };
    reset_device(); open_main_screen();
    hold(EOM_HAL_BUTTON_OK);
    if (host_mode != 0) PROBLEM("holding AUTO starts automatic mode");
    hold(EOM_HAL_BUTTON_BACK);
    if (uitest_current_menu()) PROBLEM("holding MENU opens a menu");
    ui_toast("%s", "Message"); run_ms(50); hold(EOM_HAL_BUTTON_OK);
    if (ui_toast_is_active() || host_mode != 0) PROBLEM("holding OK over a message: message %s, mode %d", ui_toast_is_active() ? "stays" : "closed", host_mode);
    ui_toast_blocking("%s", "Busy"); run_ms(50); hold(EOM_HAL_BUTTON_OK);
    if (!ui_toast_is_active()) PROBLEM("holding OK closes a blocking message");
    ui_toast_clear();
    ui_open_page(&EDGING_CHART_PAGE, NULL); run_ms(50); hold(EOM_HAL_BUTTON_BACK);
    if (uitest_current_page() != &PAGE_EDGING_STATS) PROBLEM("holding BACK does not leave the chart page");
    for (int i = 0; i < 2; i++) {
        reset_device(); open_main_screen(); click(EOM_HAL_BUTTON_MENU);
        const ui_menu_t* m = uitest_current_menu();
        hold(right[i]);
        if (!uitest_current_menu() || uitest_current_menu() == m) PROBLEM("holding button %d on a menu row does not open it", right[i]);
        reset_device();
        if (!open_row("Cooldown Delay")) { PROBLEM("no Cooldown Delay row"); return; }
        int before = Config.cooldown_delay_ms;
        turn(1); hold(EOM_HAL_BUTTON_MID);
        if (!ui_toast_is_active()) PROBLEM("holding HELP shows nothing");
        dismiss_toast(); hold(right[i]);
        if (uitest_current_input() || Config.cooldown_delay_ms == before) PROBLEM("holding button %d does not save the input", right[i]);
        dismiss_toast();
        /* BACK and OK together (as to unlock), BACK let go early: OK alone is no SAVE. */
        reset_device(); open_row("Cooldown Delay"); before = Config.cooldown_delay_ms; turn(1);
        host_button_cb(EOM_HAL_BUTTON_BACK, EOM_HAL_BUTTON_DOWN); host_buttons = EOM_HAL_BUTTON_BACK; run_ms(50);
        host_button_cb(right[i], EOM_HAL_BUTTON_DOWN); host_buttons |= right[i]; run_ms(450);
        host_button_cb(EOM_HAL_BUTTON_BACK, EOM_HAL_BUTTON_HOLD); run_ms(10); host_buttons = right[i]; run_ms(40);
        host_button_cb(right[i], EOM_HAL_BUTTON_HOLD); run_ms(50); host_buttons = 0; run_ms(50);
        if (!uitest_current_input() || Config.cooldown_delay_ms != before) PROBLEM("BACK with button %d, BACK let go first: the input was left or saved", right[i]);
    }
    /* A row with a button of its own (START) needs a press. */
    reset_device(); ui_open_menu(&BLUETOOTH_SCAN_MENU, NULL); run_ms(50);
    const ui_menu_item_t* it = ui_menu_get_nth_item(&BLUETOOTH_SCAN_MENU, 0);
    hold(EOM_HAL_BUTTON_OK);
    if (!it || strcmp(it->select_str, "START") || ui_menu_get_nth_item(&BLUETOOTH_SCAN_MENU, 0) != it) PROBLEM("holding START starts the scan");
    reset_device();
}
/* "Allow this phone?" lets a phone control the motor: only a click that began on the question allows it,
 * never a long push, a push from before it, one for another phone's question or one on a message. */
static void phone_asks(uint32_t question) { host_phone_question = question; host_phone_answer = -1; run_ms(50); }
static void down(eom_hal_button_t b) { host_button_cb(b, EOM_HAL_BUTTON_DOWN); run_ms(50); }
static void up(eom_hal_button_t b) { host_button_cb(b, EOM_HAL_BUTTON_PRESS); run_ms(50); }
static void check_phone_question(void) {
    static const eom_hal_button_t allow[] = { EOM_HAL_BUTTON_OK, EOM_HAL_BUTTON_MENU };
    for (int i = 0; i < 2; i++) {
        const char* b = i ? "the knob" : "ALLOW";
        reset_device(); phone_asks(0); open_main_screen();
        down(allow[i]); ui_open_page(&PAGE_PAIR_PHONE, NULL); phone_asks(1); up(allow[i]);
        if (host_phone_answer != -1) PROBLEM("Allow this phone?: %s, pushed on the main screen, answers it", b);
        phone_asks(0); down(allow[i]); phone_asks(2); run_ms(600); up(allow[i]);
        if (host_phone_answer != -1) PROBLEM("Allow this phone?: %s, pushed before the question, answers it", b);
        phone_asks(0); phone_asks(3); click(allow[i]);
        if (host_phone_answer != -1) PROBLEM("Allow this phone?: %s answers it before it could be read", b);
        run_ms(600); hold(allow[i]);
        if (host_phone_answer != -1) PROBLEM("Allow this phone?: holding %s answers it", b);
        up(allow[i]);
        if (host_phone_answer != -1) PROBLEM("Allow this phone?: the release after holding %s answers it", b);
        down(allow[i]); phone_asks(4); up(allow[i]);
        if (host_phone_answer != -1) PROBLEM("Allow this phone?: a push of %s on one phone's question answers another's", b);
        run_ms(600); down(allow[i]); ui_toast("%s", "Message"); run_ms(50); up(allow[i]);
        if (host_phone_answer != -1) PROBLEM("Allow this phone?: %s, let go under a message, answers it", b);
        click(allow[i]);
        if (host_phone_answer != -1 || ui_toast_is_active()) PROBLEM("Allow this phone?: %s on a message: answer %d", b, host_phone_answer);
        down(allow[1 - i]); up(allow[i]);
        if (host_phone_answer != -1) PROBLEM("Allow this phone?: another button's push with %s's release answers it", b);
        run_ms(30000);
        if (host_phone_answer != -1) PROBLEM("Allow this phone?: answers itself");
        if (!i) shot("phone-link", "Phone Link", "Pair a Phone  a phone asks");
        click(allow[i]);
        if (host_phone_answer != 1) PROBLEM("Allow this phone?: a click of %s does not allow it", b);
    }
    for (int i = 0; i < 2; i++) {
        reset_device(); phone_asks(5); ui_open_page(&PAGE_PAIR_PHONE, NULL); run_ms(50);
        if (i) hold(EOM_HAL_BUTTON_BACK); else click(EOM_HAL_BUTTON_BACK);
        if (host_phone_answer != 0 || uitest_current_page() == &PAGE_PAIR_PHONE) PROBLEM("Allow this phone?: %s BACK does not refuse", i ? "holding" : "pressing");
        dismiss_toast();
    }
    reset_device(); phone_asks(6); ui_open_page(&PAGE_PAIR_PHONE, NULL); run_ms(600);
    control_lock_engage("Test"); run_ms(600);
    click(EOM_HAL_BUTTON_OK); click(EOM_HAL_BUTTON_MENU);
    if (host_phone_answer != -1) PROBLEM("Allow this phone?: answered while the controls are locked");
    dismiss_toast(); shot("phone-link", "Phone Link", "Pair a Phone  a phone asks, controls locked");
    control_lock_release(); phone_asks(0);
    reset_device();
}
/* Networking: the Wi-Fi row says what it does although the link comes and goes by itself, and a press
 * never does the opposite; a switch leaves the cursor on its row and says "Connecting..." */
static bool row_reads(int r, const char* text) {
    const ui_menu_item_t* it = ui_menu_get_nth_item(uitest_current_menu(), r);
    return it && !strcmp(it->label, text);
}
static void check_wifi_row(void) {
    enum { WIFI_ROW = 1, LINK_ROW = 2 };
    reset_device(); apply_state("wifi_on=1 wifi_ssid=HomeNetwork");
    open_main_screen(); ui_open_menu(&NETWORKING_MENU, NULL); run_ms(200); cursor_to(LINK_ROW);
    if (!row_reads(LINK_ROW, "Connect to HomeNetwork")) PROBLEM("Networking: row 3 is not \"Connect to ...\"");
    host_wifi_connected = true; host_waits = 0; /* by itself, just before the press */
    host_button_cb(EOM_HAL_BUTTON_OK, EOM_HAL_BUTTON_DOWN); host_button_cb(EOM_HAL_BUTTON_OK, EOM_HAL_BUTTON_PRESS);
    if (!host_wifi_connected) PROBLEM("Networking: \"Connect to ...\" disconnects");
    run_ms(200); dismiss_toast();
    if (!row_reads(LINK_ROW, "Disconnect from HomeNetwork") || (int)ui_menu_get_idx() != LINK_ROW) PROBLEM("Networking: the row still says \"Connect to ...\" once connected");
    host_wifi_connected = false;
    host_button_cb(EOM_HAL_BUTTON_OK, EOM_HAL_BUTTON_DOWN); host_button_cb(EOM_HAL_BUTTON_OK, EOM_HAL_BUTTON_PRESS);
    if (host_waits || host_wifi_connected) PROBLEM("Networking: \"Disconnect from ...\" connects");
    run_ms(200); dismiss_toast();
    if (!row_reads(LINK_ROW, "Connect to HomeNetwork")) PROBLEM("Networking: the row still says \"Disconnect from ...\" once disconnected");
    reset_device(); apply_state("wifi_ssid=HomeNetwork");
    open_main_screen(); ui_open_menu(&NETWORKING_MENU, NULL); run_ms(100); cursor_to(WIFI_ROW);
    click(EOM_HAL_BUTTON_OK); turn(1); click(EOM_HAL_BUTTON_OK);
    if (!strstr(ui_toast_get_str(), "Saved!") || !strstr(ui_toast_get_str(), "Connecting...")) PROBLEM("Enable WiFi says \"%s\"", ui_toast_get_str());
    dismiss_toast();
    if (ui_menu_get_idx() != WIFI_ROW) PROBLEM("Enable WiFi: the cursor jumps to row %zu", ui_menu_get_idx() + 1);
    reset_device();
}
/* Language offers the files the fonts can show, and no other .json file stops it. */
static void check_languages(void) {
    static const struct { const char* name; const char* text; } odd[] = {
        { "a-number.json", "{\"language\": 5, \"keys\": {}}" }, { "b-broken.json", "{\"language\": \"Broken" },
        { "c-list.json", "[\"language\"]" }, { "d-plugin.json", "{\"name\": \"x\"}" },
        { "e-good.json", "{\"language\": \"Good\", \"keys\": {\"STOP\": \"HALT\", \"AUTO\": 5}}" },
        { "f-cyrillic.json", "{\"language\": \"Latin name\", \"keys\": {\"STOP\": \"\u0421\u0422\u041e\u041f\"}}" } };
    static const char* want[] = { "English", "Deutsch", "Espa\u00f1ol", "Fran\u00e7ais" };
    const ui_menu_item_t* it; const char* root = host_sd_root;
    reset_device(); open_main_screen();
    /* From inside the folder: the menu holds paths of CONFIG_PATH_MAX characters. */
    char cwd[1024];
    if (!getcwd(cwd, sizeof cwd) || chdir(UIRENDER_LANGUAGES)) { PROBLEM("no " UIRENDER_LANGUAGES); return; }
    host_sd_root = "."; ui_open_menu(&UI_LANGUAGE_MENU, NULL); run_ms(50);
    for (size_t w = 0; w < sizeof want / sizeof want[0]; w++) {
        bool found = false;
        for (int r = 0; (it = ui_menu_get_nth_item(&UI_LANGUAGE_MENU, r)); r++) found |= !strcmp(it->label, want[w]);
        if (!found) PROBLEM("Language: %s is not offered", want[w]);
    }
    int n = 0; while (ui_menu_get_nth_item(&UI_LANGUAGE_MENU, n)) n++;
    if (chdir(cwd)) PROBLEM("cannot go back to %s", cwd);
    if (n != 4) PROBLEM("Language offers %d languages, not 4 (one the fonts cannot show?)", n);
    ui_close_all();
    char dir[] = "/tmp/ui-render-sd-XXXXXX", path[100];
    if (!mkdtemp(dir)) { PROBLEM("cannot make a temporary folder"); return; }
    for (size_t i = 0; i < sizeof odd / sizeof odd[0]; i++) {
        snprintf(path, sizeof path, "%s/%s", dir, odd[i].name);
        FILE* f = fopen(path, "w"); if (f) { fputs(odd[i].text, f); fclose(f); }
    }
    host_sd_root = dir; ui_open_menu(&UI_LANGUAGE_MENU, NULL); run_ms(50);
    it = ui_menu_get_nth_item(&UI_LANGUAGE_MENU, 1);
    if (!it || strcmp(it->label, "Good") || ui_menu_get_nth_item(&UI_LANGUAGE_MENU, 2)) PROBLEM("Language: not only the usable file of the odd ones is offered");
    ui_close_all();
    for (size_t i = 0; i < sizeof odd / sizeof odd[0]; i++) { snprintf(path, sizeof path, "%s/%s", dir, odd[i].name); unlink(path); }
    rmdir(dir);
    host_sd_root = root;
    reset_device();
}
/* "Saved!" is taken back if the save fails; the knob's saves say so only once. */
static void end_save(int how) { host_save_ended = how; config_enqueue_save(-1); run_ms(30); }
static void check_save_message(void) {
    for (int failed = 0; failed < 2; failed++) {
        reset_device(); open_row("Cooldown Delay"); turn(1); click(EOM_HAL_BUTTON_OK);
        if (strcmp(ui_toast_get_str(), "Saved!")) PROBLEM("SAVE says \"%s\"", ui_toast_get_str());
        end_save(failed ? -1 : 1);
        if (strcmp(ui_toast_get_str(), failed ? "Not saved: check the SD card." : "Saved!")) PROBLEM("a save that %s leaves \"%s\"", failed ? "failed" : "worked", ui_toast_get_str());
        if (failed) shot("save-failed", "Save failed", "A setting could not be saved");
    }
    dismiss_toast(); end_save(-1);
    if (ui_toast_is_active()) PROBLEM("each failed save from the knob brings up a message");
    end_save(1); reset_device();
}
/* Texts that did not fit, or did not say what was so. */
static void check_texts(void) {
    /* A long title moves through its bar, whole letters only, and back to its start. */
    static int value = 1234567890;
    static ui_input_numeric_t in = IntegerInput("", &value, "", NULL);
    in.input.title = "Pattern \u00e9\u00e8 (1=Breathe 2=Tide 3=Pulse 4=Heart)"; in.input.flags.translate_title = 0;
    reset_device(); open_main_screen(); ui_open_input((ui_input_t*)&in, NULL);
    uint8_t first[128], *buf = u8g2_GetBufferPtr(&host_display); int changes = 0; bool back = false;
    run_ms(50); memcpy(first, buf + 128, 128);
    shot("texts", "Long texts", "An input with a long title and a 10-digit number");
    uint8_t last[128]; memcpy(last, first, 128);
    for (int i = 0; i < 1500; i++) { pass(); if (memcmp(last, buf + 128, 128)) { changes++; memcpy(last, buf + 128, 128); back |= !memcmp(first, last, 128); } if (i == 600) shot("texts", "Long texts", "The same, a while later"); }
    if (changes < 20 || !back) PROBLEM("a long input title does not move through its bar and back (%d steps)", changes);
    ui_close_all();
    /* All digits of a large number: another last digit looks different. */
    uint8_t a[1024];
    value = 86400000; ui_open_input((ui_input_t*)&in, NULL); run_ms(20); memcpy(a, buf, sizeof a); ui_close_input();
    value = 86400001; ui_open_input((ui_input_t*)&in, NULL); run_ms(20);
    if (!memcmp(a, buf, sizeof a)) PROBLEM("a number input cuts off the 8th digit");
    ui_close_all();
    reset_device(); Config.sensitivity_threshold = 12000; open_main_screen(); host_mode = 1; turn(1); memcpy(a, buf, sizeof a); turn(1); run_ms(20);
    if (!memcmp(a, buf, sizeof a)) PROBLEM("the main screen cuts off the limit's 5th digit");
    /* A label of the full length keeps its end mark. */
    char longest[UI_MENU_TITLE_MAX + 20]; memset(longest, 'x', sizeof longest); longest[sizeof longest - 1] = 0;
    reset_device(); ui_open_menu(&UPDATE_MENU, NULL);
    ui_menu_item_t* it = ui_menu_add_item(&UPDATE_MENU, longest, NULL, NULL);
    if (!it || memchr(it->label, 0, UI_MENU_TITLE_MAX) == NULL) PROBLEM("a long label is stored without its end");
    /* Why a row cannot be chosen; saving Denial Display; no accessories. */
    static const struct { const char* set; const char* row; const char* want; } rows[] = {
        { "force_bt_coex=0 wifi_on=1", "\x04 Enable Bluetooth", "Turn WiFi off first." }, { "force_bt_coex=0 bt_on=1", "\x04 Enable WiFi", "Turn Bluetooth off first." } };
    for (int i = 0; i < 2; i++) {
        reset_device(); apply_state(rows[i].set); open_main_screen(); ui_open_menu(&NETWORKING_MENU, NULL); run_ms(50);
        cursor_to(i); click(EOM_HAL_BUTTON_OK);
        if (strcmp(ui_toast_get_str(), rows[i].want)) PROBLEM("Networking row %d says \"%s\", not \"%s\"", i + 1, ui_toast_get_str(), rows[i].want);
        dismiss_toast();
    }
    /* Bluetooth With WiFi is on unless it was turned off: both rows can be chosen beside each other. */
    static const char* const beside[] = { "wifi_on=1", "bt_on=1" };
    for (int i = 0; i < 2; i++) {
        reset_device(); apply_state(beside[i]); open_main_screen(); ui_open_menu(&NETWORKING_MENU, NULL); run_ms(50);
        ui_menu_item_t* other = ui_menu_get_nth_item(&NETWORKING_MENU, i);
        if (!other || !other->on_select || other->why_disabled) PROBLEM("Networking row %d cannot be chosen with %s", i + 1, beside[i]);
    }
    reset_device(); open_row("Denial Display"); turn(1); click(EOM_HAL_BUTTON_OK);
    if (strcmp(ui_toast_get_str(), "Saved!")) PROBLEM("Denial Display saves without a word");
    reset_device(); ui_open_menu(&CONNECTED_ACCESSORIES_MENU, NULL); run_ms(50);
    if (strcmp(ui_toast_get_str(), "Nothing connected.")) PROBLEM("Accessories is empty without a word");
    /* A menu action that ends a session says so. */
    reset_device(); apply_state("wifi_on=1 wifi_ssid=HomeNetwork"); host_motor = 120;
    host_wait_text[0] = 0; press_row("Connect to HomeNetwork");
    if (!strstr(host_wait_text, "Motor stopped") || !strstr(host_wait_text, "Connecting to HomeNetwork")) PROBLEM("Connect during a session says \"%s\"", host_wait_text);
    reset_device(); apply_state("wifi_on=1 wifi_ssid=HomeNetwork"); press_row("Connect to HomeNetwork");
    if (strstr(host_wait_text, "Motor stopped")) PROBLEM("Connect without a session says \"%s\"", host_wait_text);
    /* The buttons read LOCKED while they are. */
    reset_device(); open_main_screen(); host_arousal_still = true; run_ms(15000); memcpy(a, buf, sizeof a);
    control_lock_engage("test"); check_drawn("the lock");
    if (!memcmp(a, buf, sizeof a)) PROBLEM("the main screen does not show that the controls are locked");
    shot("main-screen", "Main screen", "Main screen  controls locked");
    ui_toast("%s", "Message from a plugin"); run_ms(30); shot("main-screen", "Main screen", "A message  controls locked"); ui_toast_clear();
    control_lock_release(); check_drawn("the unlock");
    if (memcmp(a, buf, sizeof a)) PROBLEM("the main screen still shows the lock after the unlock");
    reset_device();
}
static void check_input_preview(const char* label, uint8_t* saved, int* applied) {
    static const char* ways[] = { "BACK", "holding BACK", "holding MID (HELP), then BACK", "a client closing the menus", "another input opening", "SAVE" };
    enum { BACK, HOLD_BACK, HOLD_MID, CLOSE_ALL, OTHER_INPUT, SAVE, WAYS };
    static int other_value; static ui_input_numeric_t other = IntegerInput("Other", &other_value, "", NULL);
    for (int others_write = 0; others_write < 2; others_write++) for (int w = 0; w < WAYS; w++) {
        reset_device();
        int before = *saved;
        if (!open_row(label)) { PROBLEM("%s: no such input", label); return; }
        turn(-9);
        int preview = *applied;
        if (preview == before || *saved != before) PROBLEM("%s: turning the knob applied %d (saved %d, before %d)", label, preview, *saved, before);
        if (others_write) *applied = before;
        switch (w) {
        case BACK: click(EOM_HAL_BUTTON_BACK); break;
        case HOLD_BACK: hold(EOM_HAL_BUTTON_BACK); break;
        case HOLD_MID: hold(EOM_HAL_BUTTON_MID); dismiss_toast(); click(EOM_HAL_BUTTON_BACK); break;
        case CLOSE_ALL: ui_close_all(); break;
        case OTHER_INPUT: ui_open_input((ui_input_t*)&other, NULL); break;
        default: click(EOM_HAL_BUTTON_OK); break;
        }
        int want = w == SAVE ? preview : before;
        if (*applied != want || *saved != want)
            PROBLEM("%s: after %s%s the device uses %d and %d is saved (expected %d)", label, others_write ? "a settings change meanwhile and " : "", ways[w], *applied, *saved, want);
    }
    reset_device();
}

/* Turn the knob of an input and save it. Returns the message shown. */
static const char* save_row(const char* label, int turns) {
    static char msg[200];
    if (!open_row(label)) { PROBLEM("%s: no such input", label); return ""; }
    turn(turns);
    click(EOM_HAL_BUTTON_OK);
    snprintf(msg, sizeof msg, "%s", ui_toast_is_active() ? ui_toast_get_str() : "");
    dismiss_toast();
    return msg;
}
/* A menu save goes past the range check of config_defs.c. The menus must not store what switches the
 * rhythm rule off, or makes one squeeze a series, nor a hold-off longer than the range check allows. */
static void check_menu_ranges(void) {
    static const struct { const char* label; int* value; int min, max; } rows[] = {
        { "Rhythmic Min Peaks", &Config.od_rhythmic_min_peaks, 2, 8 },
        { "Arousal Hold-Off", &Config.arousal_holdoff_ms, 0, 30000 },
    };
    for (size_t i = 0; i < sizeof rows / sizeof rows[0]; i++) {
        reset_device();
        save_row(rows[i].label, -400);
        if (*rows[i].value != rows[i].min) PROBLEM("%s: the menu goes down to %d, not %d", rows[i].label, *rows[i].value, rows[i].min);
        save_row(rows[i].label, 400);
        if (*rows[i].value != rows[i].max) PROBLEM("%s: the menu goes up to %d, not %d", rows[i].label, *rows[i].value, rows[i].max);
    }
    int *lo = &Config.od_rhythmic_interval_min_ms, *hi = &Config.od_rhythmic_interval_max_ms;
    reset_device();
    int max = *hi;
    const char* msg = save_row("Rhythm Interval Min", 30);
    if (*lo != max || *hi != max || !strstr(msg, "lowered")) PROBLEM("Rhythm Interval Min saved above Max: %d to %d, \"%s\"", *lo, *hi, msg);
    reset_device();
    msg = save_row("Rhythm Interval Max", -20);
    if (*lo != 200 || *hi != 200 || !strstr(msg, "lowered")) PROBLEM("Rhythm Interval Max saved below Min: %d to %d, \"%s\"", *lo, *hi, msg);
    reset_device();
    msg = save_row("Rhythm Interval Max", 2);
    if (*lo != 500 || *hi != max + 100 || strstr(msg, "lowered")) PROBLEM("Rhythm Interval Max raised: %d to %d, \"%s\"", *lo, *hi, msg);
    reset_device();
}

static void on_alarm(int s) { fprintf(stderr, "ui-render: timed out\n"); _exit(3); }

int main(int argc, char** argv) {
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--check")) check_only = true; else outdir = argv[i];
    }
    signal(SIGALRM, on_alarm); alarm(120);
    char p[1200];
    if (!check_only) {
        snprintf(p, sizeof p, "%s/shots/index.tsv", outdir); index_f = fopen(p, "w");
        snprintf(p, sizeof p, "%s/rows.tsv", outdir); rows_f = fopen(p, "w");
        snprintf(p, sizeof p, "%s/roots.tsv", outdir); roots_f = fopen(p, "w");
        if (!index_f || !rows_f || !roots_f) { fprintf(stderr, "ui-render: cannot write to %s/shots\n", outdir); return 2; }
        fprintf(rows_f, "state\tsheet\tmenu\trow\trows\tbox\tlabel\tkind\ttarget\tkey\tdead\tchars\twidth_px\tright_px\tselect\toption\tresult\n");
    }
    u8g2_Setup_ssd1306_i2c_128x64_noname_f(&host_display, U8G2_R0, u8x8_byte_empty, u8x8_dummy_cb);
    u8g2_InitDisplay(&host_display);
    cfg_defaults(&Config);
    if (version_init) version_init();
    ui_init();
    run_ms(100);

    if (!check_only) { /* the caption font, for sheet.py */
        u8g2_ClearBuffer(&host_display); u8g2_SetFont(&host_display, u8g2_font_5x7_tf); u8g2_SetFontPosTop(&host_display); u8g2_SetDrawColor(&host_display, 1);
        for (int c = 32; c < 127; c++) { char s[2] = { (char)c, 0 }; u8g2_DrawStr(&host_display, ((c - 32) % 16) * 8, ((c - 32) / 16) * 8, s); }
        snprintf(p, sizeof p, "%s/font.pbm", outdir); write_pbm(p);
    }

    /* the main screen, and what the knob and the buttons that stay on it do */
    if (&PAGE_EDGING_STATS) {
        reset_device(); open_main_screen(); run_ms(200);
        shot("main-screen", "Main screen", "Main screen");
        for (int i = 0; i < 40; i++) turn(1);
        host_pressure = 3100; host_arousal = 250; run_ms(600);
        shot("main-screen", "Main screen", "Main screen  after turning the knob up");
        click(EOM_HAL_BUTTON_OK); host_arousal = 380; run_ms(600);
        shot("main-screen", "Main screen", "Main screen  after OK");
        click(EOM_HAL_BUTTON_MID); run_ms(300);
        shot("main-screen", "Main screen", "Main screen  after MID");
        host_pressure = 2870;
        check_stop_button();
        check_press_screen();
        check_dark_grab();
        check_idle_screen();
        check_sensor_fault();
        check_right_label();
        check_bars();
        check_pause();
        check_hold();
        check_locked_message();
        check_input_preview("Sensor Sensitivity", &Config.sensor_sensitivity, &host_sensitivity);
        check_input_preview("LED Brightness", &Config.led_brightness, &host_led_brightness);
        check_menu_ranges();
        check_texts();
        check_languages();
        check_save_message();
        check_wifi_row();
        check_phone_question();
        check_port_scan();
        check_update_messages();
        check_beta_updates();
        check_chart_top();
        check_notice_ends();
        check_update_plugins();
        check_menu_wait("Check for Updates", "");
        check_menu_wait("Check for Updates", "bt_on=1 host:toy=1");
        check_menu_wait("Connect to HomeNetwork", "wifi_on=1 wifi_ssid=HomeNetwork");
        check_connect_message();
    } else PROBLEM("no PAGE_EDGING_STATS: main screen not drawn");

    printf("ui-render: default state\n");
    for (int i = 0; i < MAX_MENUS; i++) focus[i] = true;
    pass_all(SURVEY, NULL);
    static char base_sig[MAX_MENUS][4096];
    int base_n = known_n;
    for (int i = 0; i < known_n; i++) memcpy(base_sig[i], known[i].sig, sizeof base_sig[i]);
    pass_all(DRAW, NULL);

    for (size_t s = 0; s < sizeof states / sizeof states[0]; s++) {
        state_name = states[s].name;
        reset_device();
        if (!apply_state(states[s].set)) continue;
        for (int i = 0; i < known_n; i++) known[i].sig[0] = 0;
        pass_all(SURVEY, states[s].set);
        int differ = 0;
        for (int i = 0; i < MAX_MENUS; i++) {
            focus[i] = i < known_n && known[i].sig[0] && (i >= base_n || strcmp(known[i].sig, base_sig[i]));
            differ += focus[i];
        }
        if (differ) { printf("ui-render: state %s: %d menus differ\n", state_name, differ); pass_all(DRAW, states[s].set); }
    }
    if (!check_only) { fclose(index_f); fclose(rows_f); fclose(roots_f); }
    printf("ui-render: %d menus, %d screens, %d problems\n", known_n, shots_total, problems);
    return problems ? 1 : 0;
}
