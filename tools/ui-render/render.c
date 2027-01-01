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
#include "assets.h"
#include "bluetooth_manager.h"
#include "config.h"
#include "eom-hal.h"
#include "ui/control_lock.h"
#include "ui/input.h"
#include "ui/menu.h"
#include "ui/page.h"
#include "ui/toast.h"
#include "util/wifi_join.h"
#include "ui/ui.h"
#include "calibration.h"
#include "orgasm_control.h"
#include "menus/common.h"
#include "config_defs.h"
#include "system/plugin_update.h"
#include "update_manager.h"
#include "esp_err.h"
#include "host.h"
#include <errno.h>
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
void edging_stats_page_reset_denial_count(void);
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
extern void wifi_setup_main_tick(void) __attribute__((weak)); /* a tree without WiFi Setup has none */
static void pass(void) { host_clock_us += 10000; ui_inputs_polled(); if (wifi_setup_main_tick) wifi_setup_main_tick(); ui_tick(); } /* as the main loop */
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
            box == MENU_ICON_CHECKBOX_ON ? "[x]" : box == MENU_ICON_CHECKBOX_OFF ? "[ ]" : "", l, kind, target ? target : "", key ? key : "",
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
    host_stop_reset(); host_mode = 0; host_motor = 0; host_arousal = 0; host_recording = host_auto_recording = false; host_wifi_connected = false; host_bt_linked = false; host_plugins = 0; host_arousal_still = false; host_sensor_fault = false; host_pause_ms = -1; host_pulse_bpm = 0;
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
 * with a message on screen, and once stopped it stays so through the rest of the push. The motor is
 * off before any plugin hears of it (orgasm_control_stop_for; not a change of mode first, which they
 * all hear of before it returns). */
static void check_stop_button(void) {
    static const int rest[] = { -1, EOM_HAL_BUTTON_PRESS, EOM_HAL_BUTTON_HOLD };
    static const char* rest_name[] = { "a very short tap", "a press", "a hold" };
    for (int toast = 0; toast < 3; toast++) {
        for (int i = 0; i < 3; i++) {
            reset_device(); open_main_screen();
            if (toast == 1) ui_toast("%s", "Message");
            if (toast == 2) ui_toast_blocking("%s", "Busy");
            run_ms(50);
            host_mode = 1; host_motor = 200; host_mode_motor = -1;
            host_button_cb(EOM_HAL_BUTTON_MID, EOM_HAL_BUTTON_DOWN);
            if (host_mode_motor > 0) PROBLEM("STOP: the motor is at %d when the mode changes", host_mode_motor);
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
/* STOP holds the motor off, as a client's "stop" does: plugins are refused until the user presses another
 * button or turns the knob, which does its job at the first go. Only STOP does this. */
static void push_stop(eom_hal_button_event_t end) {
    host_button_cb(EOM_HAL_BUTTON_MID, EOM_HAL_BUTTON_DOWN); host_buttons = EOM_HAL_BUTTON_MID;
    if (host_plugin_takes()) PROBLEM("STOP: a plugin gets the motor as the button goes down");
    run_ms(80);
    host_button_cb(EOM_HAL_BUTTON_MID, end); host_buttons = 0;
    pass();
    if (host_plugin_takes()) PROBLEM("STOP: a plugin gets the motor when the button is let go");
}
static void check_stop_holds(void) {
    static const eom_hal_button_t bs[] = { EOM_HAL_BUTTON_OK, EOM_HAL_BUTTON_BACK, EOM_HAL_BUTTON_MENU, 0 };
    static const char* does[] = { "AUTO", "BACK", "MENU", "the knob" };
    ui_take_stop_button();
    for (int i = 0; i < 4; i++) for (int runs = 0; runs < 2; runs++) for (int how = 0; how < 4; how++) {
        static const char* hows[] = { "", " (screen dark)", " (a message up)", " (held)" };
        reset_device(); open_main_screen();
        if (how == 1) go_dark();
        if (how == 2) ui_toast("%s", "Message"); /* the release of STOP closes it */
        host_mode = runs; host_motor = runs ? 200 : 0;
        push_stop(how == 3 ? EOM_HAL_BUTTON_HOLD : EOM_HAL_BUTTON_PRESS);
        if (host_stop_cause != OC_STOP_BUTTON) PROBLEM("STOP%s: the stop's cause is %d", hows[how], host_stop_cause);
        if (ui_take_stop_button() != runs) PROBLEM("STOP%s with %s: %sreported", hows[how], runs ? "a session" : "nothing running", runs ? "not " : "");
        if (ui_take_stop_button()) PROBLEM("STOP%s: reported twice", hows[how]);
        if (runs && how == 0) { run_ms(60000); if (host_plugin_takes()) PROBLEM("STOP: a plugin gets the motor a minute later"); }
        /* at once: the next pass */
        if (bs[i]) click(bs[i]); else turn(3);
        bool done = i == 0 ? host_mode == 1 : i == 3 ? host_motor > 0 && host_mode == 0 : uitest_current_menu() != NULL;
        if (!done) PROBLEM("after STOP%s %s does nothing the first time", hows[how], does[i]);
        if (host_stop_holds() || !host_plugin_takes()) PROBLEM("after STOP%s and %s plugins are still refused", hows[how], does[i]);
    }

    /* what is pressed or turned with STOP, or before it, does not end the hold */
    reset_device(); open_main_screen(); host_mode = 1; host_motor = 200;
    host_button_cb(EOM_HAL_BUTTON_OK, EOM_HAL_BUTTON_DOWN); host_buttons = EOM_HAL_BUTTON_OK; run_ms(50);
    host_button_cb(EOM_HAL_BUTTON_MID, EOM_HAL_BUTTON_DOWN); host_buttons |= EOM_HAL_BUTTON_MID;
    host_encoder_cb(5); /* read in the same pass */
    if (host_motor || !host_stop_holds()) PROBLEM("a turn read together with STOP counts");
    run_ms(80);
    host_button_cb(EOM_HAL_BUTTON_BACK, EOM_HAL_BUTTON_DOWN); host_buttons |= EOM_HAL_BUTTON_BACK; run_ms(50);
    host_button_cb(EOM_HAL_BUTTON_MID, EOM_HAL_BUTTON_PRESS); host_buttons &= ~EOM_HAL_BUTTON_MID; run_ms(50);
    host_button_cb(EOM_HAL_BUTTON_OK, EOM_HAL_BUTTON_PRESS); host_button_cb(EOM_HAL_BUTTON_BACK, EOM_HAL_BUTTON_PRESS); host_buttons = 0; run_ms(50);
    if (host_plugin_takes() || host_motor || host_mode) PROBLEM("a button or a turn together with STOP ends its hold");
    /* STOP again, and STOP while a client's stop holds: the hold stays */
    push_stop(EOM_HAL_BUTTON_PRESS); push_stop(EOM_HAL_BUTTON_HOLD);
    orgasm_control_user_input(STOP_INPUT_SET_MODE, 1); ui_take_stop_button();
    orgasm_control_stop_for(OC_STOP_USER); run_ms(50);
    push_stop(EOM_HAL_BUTTON_PRESS);
    if (ui_take_stop_button()) PROBLEM("STOP while a client's stop holds is reported");

    /* a press that only wakes the screen does not end it */
    go_dark(); click(EOM_HAL_BUTTON_OK);
    if (host_plugin_takes()) PROBLEM("a press that only wakes the screen ends the hold of STOP");

    /* locked: STOP does nothing, as ever, and holds nothing */
    reset_device(); open_main_screen(); host_mode = 1; host_motor = 200; control_lock_engage("test");
    host_button_cb(EOM_HAL_BUTTON_MID, EOM_HAL_BUTTON_DOWN); run_ms(80); host_button_cb(EOM_HAL_BUTTON_MID, EOM_HAL_BUTTON_PRESS); run_ms(50);
    if (host_mode != 1 || host_motor != 200 || host_stop_holds()) PROBLEM("locked: STOP does something");
    control_lock_release();

    /* MANUAL and the knob down to 0 hold nothing */
    reset_device(); open_main_screen(); host_mode = 1; host_motor = 200;
    click(EOM_HAL_BUTTON_OK);
    if (host_mode != 0 || !host_plugin_takes()) PROBLEM("MANUAL keeps plugins from the motor");
    reset_device(); open_main_screen(); host_motor = 10;
    for (int i = 0; i < 20; i++) turn(-1);
    if (host_motor != 0 || !host_plugin_takes()) PROBLEM("the knob at 0 keeps plugins from the motor");
    reset_device();
}

/* STOP twice, quickly, ends an automatic recording and no other; each press stops the motor at once, and
 * the second does nothing else. The text about it takes no press and goes by itself. */
static void stop_down_up(unsigned long held, unsigned long up) {
    host_mode = 1; host_motor = 200; /* running, also at the second press */
    host_button_cb(EOM_HAL_BUTTON_MID, EOM_HAL_BUTTON_DOWN); host_buttons = EOM_HAL_BUTTON_MID;
    if (!control_lock_is_locked() && (host_mode || host_motor)) PROBLEM("STOP twice: a press does not stop the motor at once");
    run_ms(held);
    host_buttons = 0; host_button_cb(EOM_HAL_BUTTON_MID, held > 500 ? EOM_HAL_BUTTON_HOLD : EOM_HAL_BUTTON_PRESS);
    run_ms(up);
}
static void check_double_stop(void) {
    static const struct { const char* what; bool automatic, dark, message, locked; unsigned long held, up; bool ends; } c[] = {
        { "an automatic recording", true, false, false, false, 80, 200, true },
        { "the screen dark", true, true, false, false, 80, 200, true },
        { "a message up", true, false, true, false, 80, 200, true },
        { "the first one held", true, false, false, false, 600, 200, true },
        { "a recording started by hand", false, false, false, false, 80, 200, false },
        { "the controls locked", true, false, false, true, 80, 200, false },
        { "a bouncing button", true, false, false, false, 80, 20, false },
        { "a second and more between", true, false, false, false, 80, 1000, false },
    };
    for (size_t i = 0; i < sizeof c / sizeof c[0]; i++) {
        reset_device(); open_main_screen(); run_ms(2000);
        if (c[i].dark) go_dark();
        if (c[i].message) ui_toast("%s", "Message");
        if (c[i].locked) control_lock_engage("test");
        host_recording = true; host_auto_recording = c[i].automatic;
        stop_down_up(c[i].held, c[i].up);
        if (!host_recording) PROBLEM("STOP once ends the recording (%s)", c[i].what);
        stop_down_up(80, 60);
        if (host_recording == c[i].ends) PROBLEM("STOP twice, %s: the recording %s", c[i].what, c[i].ends ? "goes on" : "ends");
        if (uitest_current_menu() || uitest_current_page() != &PAGE_EDGING_STATS) PROBLEM("STOP twice, %s: leaves the main screen", c[i].what);
        if (!c[i].message && ui_toast_is_active()) PROBLEM("STOP twice, %s: a message must be closed", c[i].what);
        if (c[i].locked) control_lock_release();
    }
    uint8_t notice[1024], *buf = u8g2_GetBufferPtr(&host_display);
    reset_device(); open_main_screen(); run_ms(2000);
    host_recording = host_auto_recording = true;
    stop_down_up(80, 200); stop_down_up(80, 60);
    host_arousal_still = true;
    shot("main-screen", "Main screen", "Main screen  STOP pressed twice, automatic recording");
    memcpy(notice, buf, sizeof notice);
    click(EOM_HAL_BUTTON_OK);
    if (host_mode != 1) PROBLEM("STOP twice: AUTO does nothing at the first press after it");
    host_mode = 0; run_ms(2500); ui_redraw_all(); run_ms(30);
    if (!memcmp(notice, buf, sizeof notice)) PROBLEM("STOP twice: the text about the recording stays");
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

/* The plug symbol counts from the resting pressure: an inflated plug is calm, a squeeze of a few percent swells it, and
 * a hard one bursts it. Without a reading it is the calm one. */
static int plug_picture(void) {
    for (int k = 0; k < 5; k++) {
        bool same = true;
        for (int y = 0; y < 24 && same; y++) for (int x = 0; x < 24 && same; x++) {
            if (pixel(x, 20 + y) != (bool)(PLUG_ICON[k][y * 3 + x / 8] >> (7 - x % 8) & 1)) same = false;
        }
        if (same) return k;
    }
    return -1;
}
static void check_plug(void) {
    static const struct { int pressure, picture; } at[] = { { 3200, 0 }, { 3290, 0 }, { 3340, 1 }, { 3410, 2 }, { 3480, 3 }, { 3560, 4 }, { 3200, 0 }, { 4095, 4 }, { 3200, 0 } };
    uint16_t pressure = host_pressure;
    reset_device(); host_pressure = 3200; open_main_screen(); run_ms(12000);
    for (size_t i = 0; i < sizeof at / sizeof at[0]; i++) {
        if (i == 7) run_ms(15000);
        host_pressure = (uint16_t)at[i].pressure; run_ms(100);
        if (plug_picture() != at[i].picture) PROBLEM("plug symbol: picture %d at a pressure of %d, not %d", plug_picture(), at[i].pressure, at[i].picture);
    }
    host_pressure = pressure; reset_device();
}

/* The screen has timed out: every kind of message, on every kind of screen, before and after it went dark, with and
 * without the screensaver, a recording and the lock. Only the screensaver and the record symbol may be lit, or the
 * message of an operation going on, and no longer than that lasts. Woken up, the message is there. */
static bool open_row(const char* label);
static bool box_is_there(void) { return pixel(8, 32) && pixel(119, 32); }
static void check_dark_messages(void) {
    enum { NONE, SHORT, LONG, LATER, LATER_LONG, WORKING, WORKING_LATER, KINDS };
    static const char* const kind_name[] = { "no message", "a message", "a long message", "a message that comes later", "a long message that comes later", "an operation", "an operation that comes later" };
    static const char* const screen_name[] = { "main screen", "menu", "input", "chart page" };
    for (int c = 0; c < 8; c++) for (int s = 0; s < 4; s++) for (int k = 0; k < KINDS; k++) {
        bool saver = c & 1, recording = c & 2, locked = c & 4;
        reset_device(); open_main_screen();
        if (s == 1) click(EOM_HAL_BUTTON_MENU);
        if (s == 2 && !open_row("Cooldown Delay")) return;
        if (s == 3) ui_open_page(&EDGING_CHART_PAGE, NULL);
        if (recording) ui_set_icon(UI_ICON_RECORD, 1);
        if (locked) control_lock_engage("test");
        Config.enable_screensaver = saver;
        run_ms(50);
#define MESSAGE(kind) do { if ((kind) == SHORT) ui_toast("%s", "Message"); if ((kind) == LONG) ui_toast_multiline("One\ntwo\nthree\nfour\nfive"); if ((kind) == WORKING) ui_toast_blocking("%s", "Busy"); } while (0)
        MESSAGE(k);
        Config.screen_timeout_seconds = 1; run_ms(1700);
        MESSAGE(k == LATER ? SHORT : k == LATER_LONG ? LONG : k == WORKING_LATER ? WORKING : NONE);
        run_ms(1200);
        const int most = (saver ? 24 * 24 : 0) + (recording ? 200 : 0);
        const bool working = k == WORKING || k == WORKING_LATER;
        char where[200];
        snprintf(where, sizeof where, "%s on the %s%s%s%s", kind_name[k], screen_name[s], saver ? ", screensaver" : "", recording ? ", recording" : "", locked ? ", locked" : "");
#define DARK_PROBLEM(what) PROBLEM("timed out screen, %s: %s (%d pixels)", where, what, lit())
        if (!working && lit() > most) DARK_PROBLEM("something else is lit");
        if (recording && lit() == 0) DARK_PROBLEM("the record symbol is missing");
        if (working) {
            if (!box_is_there()) DARK_PROBLEM("the operation is not said");
            ui_toast_set_progress(1, 2); run_ms(300);
            if (!box_is_there()) DARK_PROBLEM("its progress is not shown");
            ui_toast_clear(); run_ms(700);
            if (lit() > most) DARK_PROBLEM("its message stays when it is over");
        }
        Config.screen_timeout_seconds = 0;
        ui_reset_idle_timer(); run_ms(100);
        if (lit() < 20) DARK_PROBLEM("woken up it is blank");
        if (!working && k != NONE && !ui_toast_is_active()) DARK_PROBLEM("woken up the message is gone");
        if (recording) ui_set_icon(UI_ICON_RECORD, -1);
        if (locked) control_lock_release();
        Config.enable_screensaver = false;
        ui_toast_clear(); dismiss_toast();
    }
    reset_device();
}

/* Every button and the knob wake the screen, also while the controls are locked, dimmed or timed out, with a message or
 * without. A button does nothing else then; the locked device stays locked, and its motor goes on as it was. */
static void check_wake(void) {
    static const eom_hal_button_t b[] = { EOM_HAL_BUTTON_BACK, EOM_HAL_BUTTON_MID, EOM_HAL_BUTTON_OK, EOM_HAL_BUTTON_MENU };
    for (int locked = 0; locked < 2; locked++) for (int message = 0; message < 2; message++) for (int dim = 0; dim < 2; dim++) for (int way = 0; way < 6; way++) {
        reset_device(); open_main_screen(); host_mode = 1; host_motor = 120;
        if (locked) control_lock_engage("test");
        if (message) ui_toast("%s", "Message");
        if (dim) Config.screen_dim_seconds = 1; else Config.screen_timeout_seconds = 1;
        run_ms(2000);
        if (!dim && !ui_has_timed_out()) PROBLEM("the screen does not time out");
        if (!dim && lit() > 0) PROBLEM("the timed out screen is not black");
        if (way < 4) click(b[way]); else turn(way == 4 ? 1 : -1);
        char what[80]; snprintf(what, sizeof what, "%s%s, %s", locked ? "locked" : "unlocked", message ? ", a message" : "", ((const char*[]){ "MENU", "STOP", "AUTO", "a click of the knob", "a turn", "a turn back" })[way]);
        if (ui_has_timed_out() || lit() < 100) PROBLEM("the screen does not wake: %s", what);
        if (uitest_current_menu()) PROBLEM("waking the screen opens a menu: %s", what);
        if (locked && (!control_lock_is_locked() || host_mode != 1 || host_motor != 120)) PROBLEM("waking the locked device: mode %d, motor %d: %s", host_mode, host_motor, what);
        if (!locked && b[way & 3] != EOM_HAL_BUTTON_MID && way < 4 && host_mode != 1) PROBLEM("waking changes the mode: %s", what);
        run_ms(2000); /* nobody there: dark again */
        if (!dim && !ui_has_timed_out()) PROBLEM("the woken screen stays on: %s", what);
        Config.screen_timeout_seconds = Config.screen_dim_seconds = 0; ui_reset_idle_timer();
        if (locked) control_lock_release();
    }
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

/* Plugin control: the knob goes to the plugins and changes nothing by itself; the title is the rhythm of the
 * plugin's pulses. In the other modes, in a menu and while locked the plugins do not hear of it. */
static void check_plugin_knob(void) {
    uint8_t plain[1024], rhythm[1024], *buf = u8g2_GetBufferPtr(&host_display);
    for (int m = 0; m <= 2; m++) {
        reset_device(); open_main_screen(); host_mode = m; host_motor = 100; int limit = Config.sensitivity_threshold; host_knob_events = host_knob_steps = 0;
        turn(3); turn(-1);
        if (m < 2 && host_knob_events) PROBLEM("mode %d: a turn of the knob is sent to the plugins", m);
        if (m == 2 && (host_knob_events != 2 || host_knob_steps != 2)) PROBLEM("plugin control: 2 turns of the knob came as %d events, %d steps", host_knob_events, host_knob_steps);
        if (m == 2 && (host_motor != 100 || Config.sensitivity_threshold != limit || host_mode != 2)) PROBLEM("plugin control: the knob changes the motor, the limit or the mode by itself");
    }
    host_knob_events = 0; control_lock_engage("test"); turn(2); control_lock_release(); if (host_knob_events) PROBLEM("locked: a turn of the knob is sent to the plugins");
    ui_toast("%s", "Message"); turn(2); if (host_knob_events) PROBLEM("a message is open: a turn of the knob is sent to the plugins"); dismiss_toast();
    click(EOM_HAL_BUTTON_BACK); turn(2); if (host_knob_events) PROBLEM("a menu is open: a turn of the knob is sent to the plugins");
    reset_device(); open_main_screen(); host_mode = 2; host_motor = 255; host_arousal_still = true; run_ms(15000); ui_redraw_all(); run_ms(100); memcpy(plain, buf, sizeof plain);
    host_pulse_bpm = 120; run_ms(100); memcpy(rhythm, buf, sizeof rhythm); shot("main-screen", "Main screen", "Main screen  a plugin pulses the motor");
    if (!memcmp(plain, rhythm, sizeof plain)) PROBLEM("plugin control: the rhythm is not shown");
    host_pulse_bpm = 121; run_ms(100); if (!memcmp(rhythm, buf, sizeof rhythm)) PROBLEM("plugin control: another rhythm is not shown");
    host_pulse_bpm = 1000; check_drawn("the fastest rhythm");
    host_pulse_bpm = 0; run_ms(100); if (memcmp(plain, buf, sizeof plain)) PROBLEM("plugin control: the rhythm stays after the pulses");
    reset_device();
}

/* The denial count reset from the web page or an app: the main screen shows it, also when nothing else on it
 * moves. (Reset Denial Count in the Edging Menu calls the same function.) */
static void check_denial_reset(void) {
    uint8_t none[1024], *buf = u8g2_GetBufferPtr(&host_display);
    edging_stats_page_reset_denial_count();
    reset_device(); open_main_screen(); host_arousal_still = true; run_ms(15000); /* the arousal's peak mark is back at 0 */ memcpy(none, buf, sizeof none);
    for (int i = 0; i < 7; i++) host_deny();
    ui_redraw_all(); run_ms(100);
    if (!memcmp(none, buf, sizeof none)) PROBLEM("the main screen does not show 7 denials");
    edging_stats_page_reset_denial_count(); run_ms(100);
    if (memcmp(none, buf, sizeof none)) PROBLEM("the main screen still shows the denials after a client has reset the count");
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
/* What is turned or pressed while the main task waits is read after the wait, all at once: it does nothing.
 * The first press or turn after it does. The HAL reads the buttons, then the knob. */
static void check_inputs_of_a_wait(void) {
    /* A client's search or connection: the main screen, between two readings. */
    reset_device(); open_main_screen(); run_ms(50);
    menu_stop_before_wait(); host_encoder_cb(40); pass();
    if (host_motor) PROBLEM("turns made during a client's wait start the motor at %d", host_motor);
    turn(3);
    if (!host_motor) PROBLEM("a turn after a client's wait does nothing");
    for (int before = 0; before < 2; before++) {
        reset_device(); open_main_screen(); run_ms(50);
        if (before) { host_button_cb(EOM_HAL_BUTTON_OK, EOM_HAL_BUTTON_DOWN); host_buttons = EOM_HAL_BUTTON_OK; run_ms(50); }
        menu_stop_before_wait();
        if (!before) { host_button_cb(EOM_HAL_BUTTON_OK, EOM_HAL_BUTTON_DOWN); host_buttons = EOM_HAL_BUTTON_OK; }
        run_ms(100);
        host_button_cb(EOM_HAL_BUTTON_OK, EOM_HAL_BUTTON_PRESS); host_buttons = 0; run_ms(50);
        if (host_mode) PROBLEM("AUTO pressed %s a client's wait starts automatic mode after it", before ? "before" : "during");
        click(EOM_HAL_BUTTON_OK);
        if (host_mode != 1) PROBLEM("AUTO after a client's wait does nothing");
    }
    /* STOP is never old. */
    reset_device(); open_main_screen(); run_ms(50);
    menu_stop_before_wait(); host_mode = 1; host_motor = 100;
    host_button_cb(EOM_HAL_BUTTON_MID, EOM_HAL_BUTTON_DOWN);
    if (host_mode || host_motor) PROBLEM("STOP right after a wait does not stop");
    host_buttons = 0; run_ms(50);

    /* A menu's: the wait is in the handler of its button, the turns come in the same reading. */
    reset_device(); Config.wifi_on = true; strlcpy(Config.wifi_ssid, "HomeNetwork", sizeof Config.wifi_ssid);
    open_main_screen(); ui_open_menu(&NETWORKING_MENU, NULL); run_ms(50);
    int row = -1;
    const ui_menu_item_t* it;
    for (int r = 0; row < 0 && (it = ui_menu_get_nth_item(&NETWORKING_MENU, r)); r++) if (!strncmp(it->label, "Connect to", 10)) row = r;
    if (row < 0) { PROBLEM("no row \"Connect to\""); return; }
    cursor_to(row);
    host_waits = 0;
    host_button_cb(EOM_HAL_BUTTON_OK, EOM_HAL_BUTTON_DOWN); run_ms(80);
    host_button_cb(EOM_HAL_BUTTON_OK, EOM_HAL_BUTTON_PRESS);
    if (!host_waits) PROBLEM("Connect to: no wait");
    ui_toast_clear();
    host_encoder_cb(-row); pass();
    if ((int)ui_menu_get_idx() != row) PROBLEM("turns made during a menu's wait move the cursor");
    host_button_cb(EOM_HAL_BUTTON_BACK, EOM_HAL_BUTTON_DOWN); pass(); /* down since the wait */
    host_button_cb(EOM_HAL_BUTTON_BACK, EOM_HAL_BUTTON_PRESS); run_ms(50);
    if (uitest_current_menu() != &NETWORKING_MENU) PROBLEM("BACK pressed during a menu's wait counts after it");
    ui_toast_clear(); turn(-1);
    if ((int)ui_menu_get_idx() != row - 1) PROBLEM("a turn after a menu's wait does nothing");
    click(EOM_HAL_BUTTON_BACK);
    if (uitest_current_menu() == &NETWORKING_MENU) PROBLEM("BACK after a menu's wait does nothing");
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
    static const struct { const char* suffix; bool on; } two[] = { { "", false }, { "/beta", true }, { "/", false }, { "/beta/", true } };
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
        if (!full) snprintf(url, sizeof url, "%s%s", REMOTE_UPDATE_URL, two[i].on ? "" : "/beta");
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
        /* not found: most likely the device is somewhere else than its network, and the way to another one is said */
        char want[120]; snprintf(want, sizeof want, "Failed to connect:\n%s%s", cases[i].text, cases[i].failure == WIFI_JOIN_NOT_FOUND ? "\nAway? Use WiFi Setup" : "");
        const char* got = ui_toast_is_active() ? ui_toast_get_str() : "";
        if (strcmp(got, want)) PROBLEM("Connect failing with %d, %d says \"%s\"", cases[i].error, cases[i].failure, got);
        run_ms(100);
        shot("connect-message", "Networking", "Connect failed: %s", cases[i].text);
        dismiss_toast();
    }
    host_wifi_error = host_wifi_failure = 0;
    reset_device();
}
/* What Networking > Connection Status says: with a network saved and no link, where to go for another network. */
static void check_connection_status(void) {
    static const struct { const char* state; const char* text; const char* caption; } cases[] = {
        { "wifi_on=0 wifi_ssid=HomeNetwork", "WiFi Not Enabled", NULL },
        { "wifi_on=1 wifi_ssid=HomeNetwork host:wifi=1", "WiFi Connected\nIP: 192.168.1.50", NULL },
        { "wifi_on=1 wifi_ssid=HomeNetwork", "WiFi Not Connected\nAway? Use WiFi Setup", "the saved network is not there" },
        { "wifi_on=1 wifi_ssid=HomeNetwork bt_on=1", "WiFi Not Connected\nAway? Use WiFi Setup\nBluetooth On", "the saved network is not there, Bluetooth on" },
        { "wifi_on=1", "WiFi Not Connected\nUse WiFi Setup.", "no network set" },
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        reset_device(); apply_state(cases[i].state);
        keep_message = true;
        if (!press_row("Connection Status")) PROBLEM("Connection Status: no such row");
        keep_message = false;
        const char* got = ui_toast_is_active() ? ui_toast_get_str() : "";
        if (strcmp(got, cases[i].text)) PROBLEM("Connection Status with %s says \"%s\"", cases[i].state, got);
        run_ms(100);
        if (cases[i].caption) shot("connection-status", "Networking", "Connection Status: %s", cases[i].caption);
        dismiss_toast();
    }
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
    /* MENU: a click opens the Edging Menu, a hold the Main Menu, in every mode, and the motor goes on. */
    for (int m = 0; m < 2; m++) {
        reset_device(); open_main_screen(); host_mode = m; host_motor = 120;
        hold(EOM_HAL_BUTTON_BACK);
        if (uitest_current_menu() != &MAIN_MENU) PROBLEM("holding MENU does not open the Main Menu");
        if (host_mode != m || host_motor != 120) PROBLEM("holding MENU: mode %d, motor %d", host_mode, host_motor);
        click(EOM_HAL_BUTTON_BACK);
        if (uitest_current_menu()) PROBLEM("BACK does not leave the Main Menu that holding MENU opened");
        click(EOM_HAL_BUTTON_BACK);
        if (uitest_current_menu() != &EDGING_MODE_MENU) PROBLEM("a click of MENU does not open the Edging Menu");
    }
    /* Not over a message, not with a second button, not on a dark screen or with the controls locked. */
    reset_device(); open_main_screen(); ui_toast("%s", "Message"); run_ms(50); hold(EOM_HAL_BUTTON_BACK);
    if (ui_toast_is_active() || uitest_current_menu()) PROBLEM("holding MENU over a message does more than close it");
    static const eom_hal_button_t with[] = { EOM_HAL_BUTTON_OK, EOM_HAL_BUTTON_MID };
    for (int i = 0; i < 2; i++) {
        reset_device(); open_main_screen(); both(EOM_HAL_BUTTON_BACK, with[i], EOM_HAL_BUTTON_HOLD);
        if (uitest_current_menu() || host_mode != 0) PROBLEM("holding MENU with button %d: a menu, or mode %d", with[i], host_mode);
    }
    reset_device(); open_main_screen(); control_lock_engage("test"); run_ms(50); hold(EOM_HAL_BUTTON_BACK);
    if (uitest_current_menu()) PROBLEM("holding MENU opens a menu while the controls are locked");
    control_lock_release();
    reset_device(); open_main_screen(); go_dark(); hold(EOM_HAL_BUTTON_BACK);
    if (uitest_current_menu()) PROBLEM("holding MENU on a dark screen does more than wake it");
    reset_device(); open_main_screen();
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
/* Scan for Devices: a toy is heard twice, in its advertisement and its scan response, and has one row with its whole name. */
static void toy_heard(const char* name, bool shortened, uint8_t address) {
    peer_t peer = { .addr = { .val = { address } }, .name_shortened = shortened };
    strlcpy(peer.name, name, sizeof peer.name);
    host_toy_found(&peer, host_toy_found_arg);
    run_ms(150);
}
static void toy_rows(const char* first, const char* second) {
    const char* want[] = { "Scanning for Devices...", first, second, NULL };
    for (size_t i = 0; i < 4; i++) {
        const ui_menu_item_t* row = ui_menu_get_nth_item(&BLUETOOTH_SCAN_MENU, i);
        const char* label = row ? row->label : NULL;
        if (!label != !want[i] || (label && strcmp(label, want[i]))) PROBLEM("Scan for Devices: row %zu is \"%s\", not \"%s\"", i, label ? label : "-", want[i] ? want[i] : "-");
        if (!want[i]) return;
    }
}
static void check_toy_names(void) {
    reset_device(); ui_open_menu(&BLUETOOTH_SCAN_MENU, NULL); run_ms(50); click(EOM_HAL_BUTTON_OK);
    toy_heard("Lamp", false, 1); toy_heard("La", true, 2); toy_rows(NULL, NULL);
    toy_heard("Nov", true, 3); toy_rows(NULL, NULL);
    toy_heard("Nova 2", false, 3); toy_rows("Nova 2", NULL);
    toy_heard("Nova", true, 3); toy_heard("Nova 3", false, 3); toy_rows("Nova 2", NULL);
    toy_heard("Nova", true, 4); toy_rows("Nova 2", "Nova");
    toy_heard("Nova Wand", false, 4); toy_rows("Nova 2", "Nova Wand");
    /* The whole name is for no plugin: choosing the row says so, and nothing is connected. */
    toy_heard("Nova", true, 5); toy_heard("Lamp", false, 5);
    int waits = host_waits; turn(3); click(EOM_HAL_BUTTON_OK);
    if (!ui_toast_is_active() || strcmp(ui_toast_get_str(), "Unable to find suitable driver.") || host_waits != waits) PROBLEM("Scan for Devices: a row without a driver says \"%s\"", ui_toast_get_str());
    reset_device();
}
/* "Allow this device?" lets a phone control the motor: only a click that began on the question allows it,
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
        if (host_phone_answer != -1) PROBLEM("Allow this device?: %s, pushed on the main screen, answers it", b);
        phone_asks(0); down(allow[i]); phone_asks(2); run_ms(600); up(allow[i]);
        if (host_phone_answer != -1) PROBLEM("Allow this device?: %s, pushed before the question, answers it", b);
        phone_asks(0); phone_asks(3); click(allow[i]);
        if (host_phone_answer != -1) PROBLEM("Allow this device?: %s answers it before it could be read", b);
        run_ms(600); hold(allow[i]);
        if (host_phone_answer != -1) PROBLEM("Allow this device?: holding %s answers it", b);
        up(allow[i]);
        if (host_phone_answer != -1) PROBLEM("Allow this device?: the release after holding %s answers it", b);
        down(allow[i]); phone_asks(4); up(allow[i]);
        if (host_phone_answer != -1) PROBLEM("Allow this device?: a push of %s on one phone's question answers another's", b);
        run_ms(600); down(allow[i]); ui_toast("%s", "Message"); run_ms(50); up(allow[i]);
        if (host_phone_answer != -1) PROBLEM("Allow this device?: %s, let go under a message, answers it", b);
        click(allow[i]);
        if (host_phone_answer != -1 || ui_toast_is_active()) PROBLEM("Allow this device?: %s on a message: answer %d", b, host_phone_answer);
        down(allow[1 - i]); up(allow[i]);
        if (host_phone_answer != -1) PROBLEM("Allow this device?: another button's push with %s's release answers it", b);
        run_ms(30000);
        if (host_phone_answer != -1) PROBLEM("Allow this device?: answers itself");
        if (!i) shot("phone-link", "Bluetooth Remote", "Pair a Device  a phone asks");
        click(allow[i]);
        if (host_phone_answer != 1) PROBLEM("Allow this device?: a click of %s does not allow it", b);
    }
    for (int i = 0; i < 2; i++) {
        reset_device(); phone_asks(5); ui_open_page(&PAGE_PAIR_PHONE, NULL); run_ms(50);
        if (i) hold(EOM_HAL_BUTTON_BACK); else click(EOM_HAL_BUTTON_BACK);
        if (host_phone_answer != 0 || uitest_current_page() == &PAGE_PAIR_PHONE) PROBLEM("Allow this device?: %s BACK does not refuse", i ? "holding" : "pressing");
        dismiss_toast();
    }
    reset_device(); phone_asks(6); ui_open_page(&PAGE_PAIR_PHONE, NULL); run_ms(600);
    control_lock_engage("Test"); run_ms(600);
    click(EOM_HAL_BUTTON_OK); click(EOM_HAL_BUTTON_MENU);
    if (host_phone_answer != -1) PROBLEM("Allow this device?: answered while the controls are locked");
    dismiss_toast(); shot("phone-link", "Bluetooth Remote", "Pair a Device  a phone asks, controls locked");
    control_lock_release(); phone_asks(0);
    reset_device();
}
/* Paired Devices: a phone's name, "Device 1" without one, the Bluetooth sign in front of the connected one, a number behind two equal names; the
 * row that forgets one says which. */
static void check_paired_phones(void) {
    static const struct { const char* names[2]; int connected; const char *rows[2], *forget; } t[] = {
        { { "Mac", "Pixel 8" }, 0, { "\x08" "Mac", "Pixel 8" }, "Forget Mac" },
        { { "Kitchen MacBook Pro 16 inch 2024", "Zo\xc3\xab's Pixel" }, 0, { "\x08" "Kitchen MacBook Pro 16 inch 2024", "Zo\xc3\xab's Pixel" }, "Forget Kitchen MacBook Pro 16 inch 2024" },
        { { "Mac", "Mac" }, 1, { "Mac 1", "\x08" "Mac 2" }, "Forget Mac 1" },
        { { "", "Mac" }, 0, { "\x08" "Device 1", "Mac" }, "Forget Device 1" },
        { { "", "" }, 1, { "Device 1", "\x08" "Device 2" }, "Forget Device 1" },
    };
    for (size_t i = 0; i < sizeof t / sizeof t[0]; i++) {
        reset_device();
        memcpy(host_phone_names, t[i].names, sizeof t[i].names); host_phone_connected = t[i].connected;
        open_main_screen(); ui_open_menu(&PHONE_LINK_PAIRED_MENU, NULL); run_ms(50);
        for (int r = 0; r < 2; r++) {
            const ui_menu_item_t* it = ui_menu_get_nth_item(&PHONE_LINK_PAIRED_MENU, r);
            if (!it || strcmp(it->label, t[i].rows[r])) PROBLEM("Paired Devices: row %d is \"%s\", not \"%s\"", r + 1, it ? it->label : "missing", t[i].rows[r]);
        }
        shot("paired-phones", "Paired Devices", "connected: %d", t[i].connected + 1);
        cursor_to(1); shot("paired-phones", "Paired Devices", "the same, on the second");
        cursor_to(0); click(EOM_HAL_BUTTON_OK);
        const ui_menu_t* m = uitest_current_menu();
        const ui_menu_item_t* it = m ? ui_menu_get_nth_item(m, 0) : NULL;
        if (!it || strcmp(it->label, t[i].forget)) PROBLEM("Paired Devices: the row that forgets is \"%s\", not \"%s\"", it ? it->label : "missing", t[i].forget);
        shot("paired-phones", "Paired Devices", "%s", t[i].forget);
    }
    host_phone_names[0] = ""; host_phone_names[1] = NULL; host_phone_connected = -1;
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

/* Calibrate Limit to its result, as the main loop runs it: at rest, three squeezes, no motor check. */
static bool calibrate_to_result(void) {
    reset_device(); open_main_screen(); ui_open_page(&PAGE_CALIBRATE, NULL); host_pressure = 1000; run_ms(50);
    click(EOM_HAL_BUTTON_OK); /* START */
    for (int ms = 0; ms < 60000; ms += 10) {
        pass(); calibration_tick();
        switch (calibration_state()->phase) {
        case CALIBRATE_SQUEEZE: host_pressure = ms / 1000 % 3 == 0 ? 1200 : 1000; break;
        case CALIBRATE_MOTOR_ASK: calibration_answer_motor(false); break;
        case CALIBRATE_RESULT: run_ms(1000); return true;
        case CALIBRATE_FAILED: return false;
        default: break;
        }
    }
    return false;
}
/* APPLY on the device and "calibrate" "apply" from a client: the suggestion becomes the limit, unless
 * Limit Scaling was turned on since it was measured. */
static void check_calibrate_apply(void) {
    for (int client = 0; client < 2; client++) for (int scaling = 0; scaling < 2; scaling++) {
        const char* who = client ? "a client's apply" : "APPLY";
        if (!calibrate_to_result()) { PROBLEM("Calibrate Limit does not get to its result"); break; }
        int before = Config.sensitivity_threshold, suggested = calibration_state()->result.suggested;
        Config.cal_enabled = scaling;
        if (client) { calibration_request_limit(suggested); calibration_tick(); }
        else { host_button_cb(EOM_HAL_BUTTON_OK, EOM_HAL_BUTTON_DOWN); run_ms(80); host_button_cb(EOM_HAL_BUTTON_OK, EOM_HAL_BUTTON_PRESS); }
        const char* says = ui_toast_is_active() ? ui_toast_get_str() : "";
        int want = scaling ? before : suggested;
        if (suggested == before || Config.sensitivity_threshold != want)
            PROBLEM("Calibrate Limit, %s%s: the limit is %d, not %d", who, scaling ? " with Limit Scaling on since" : "", Config.sensitivity_threshold, want);
        if (!scaling && !strstr(says, "Arousal Limit set to")) PROBLEM("Calibrate Limit, %s says \"%s\"", who, says);
        if (scaling && !client && !strstr(says, "Limit Scaling is on")) PROBLEM("Calibrate Limit, APPLY refused says \"%s\"", says);
        if (scaling && !client) { ui_redraw_all(); run_ms(20); shot("main-screen", "Main screen", "Calibrate Limit  APPLY with Limit Scaling on since"); }
    }
    host_pressure = 2870; reset_device();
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


/* WiFi Setup. The screens are the firmware's (src/menus/wifi_setup_menu.c), and so are the
 * rules behind them (src/util/wifi_setup_core.c through src/system/wifi_setup.c): only the device they
 * ask is pretended (stubs/radio.c, host_ws). Each thing the screen shows on the way, every ending and
 * what it says, BACK from every state, and that the knob sets no motor speed anywhere in it. */
#if __has_include("system/wifi_setup.h")
#include "system/wifi_setup.h"
extern const ui_page_t PAGE_WIFI_SETUP, PAGE_WIFI_SETUP_OFFER;
static const char* const WS_S = "wifi-setup"; static const char* const WS_T = "WiFi Setup";
static int ws_state(void) { ws_view_t v; wifi_setup_view(&v); return (int)v.state; }
static bool ws_page_open(void) { return uitest_current_page() == &PAGE_WIFI_SETUP; }
static void ws_ask(ws_req_t r, const char* ssid, const char* key) { /* what the phone's page asks for */
    ws_ask_t a; memset(&a, 0, sizeof a); a.request = r;
    if (ssid) strlcpy(a.ssid, ssid, sizeof a.ssid);
    if (key) strlcpy(a.key, key, sizeof a.key);
    wifi_setup_post(&a); run_ms(30);
}
static const char* ws_toast(void) { return ui_toast_is_active() ? ui_toast_get_str() : ""; }
static void ws_reset(void) { reset_device(); memset(&host_ws, 0, sizeof host_ws); host_free_heap = 1 << 20; }
/* From the Networking menu. bt: Bluetooth is on; hold: the first look for networks does not report yet. */
static void ws_open(bool bt, bool hold) {
    ws_reset(); Config.bt_on = bt; host_ws.bt_running = bt; host_ws.scan_holds = hold;
    Config.force_bt_coex = false; /* whatever the default: a scene says when Bluetooth With WiFi is on */
    open_main_screen(); ui_open_menu(&NETWORKING_MENU, NULL); run_ms(100);
    if (!press_row("WiFi Setup")) PROBLEM("WiFi Setup: no such row in Networking");
    run_ms(100);
}
/* On to a state, by what a phone would do. */
static void ws_reach(int state, const char* ssid, int failure) {
    ws_open(false, state == WS_STARTING);
    if (state == WS_STARTING || state == WS_WAIT_PHONE) return;
    host_ws.phones = 1; run_ms(50);
    if (state == WS_WAIT_PAGE) return;
    ws_ask(WS_REQ_PAGE, NULL, NULL);
    if (state == WS_CHOOSE) return;
    ws_ask(WS_REQ_JOIN, ssid, "walnut-tree-42");
    if (state == WS_JOINING) return;
    if (state == WS_FAILED) { host_ws.sta_failure = failure; run_ms(WS_FAILURE_SLOW_MS + 100); return; }
    host_ws.sta_up = true; run_ms(50);
    if (state == WS_JOINED) return;
    ws_ask(WS_REQ_READ, NULL, NULL); run_ms(WS_RESULT_READ_MS + 100);
}
static void ws_ended(const char* how, const char* says, int closes) {
    run_ms(100);
    if (ws_page_open() || ws_state() != WS_OFF || strcmp(ws_toast(), says) || host_ws.ap_closes != closes || host_ws.ap_up)
        PROBLEM("WiFi Setup, %s: page %s, state %d, network closed %d times, it says \"%s\"", how, ws_page_open() ? "open" : "closed", ws_state(), host_ws.ap_closes, ws_toast());
    if (host_motor && strcmp(how, "the motor starts")) PROBLEM("WiFi Setup, %s: the motor runs", how);
}
static const int ws_failures[] = { WS_FAIL_WRONG_PASSWORD, WS_FAIL_NOT_FOUND, WS_FAIL_NEEDS_PASSWORD, WS_FAIL_SECURITY, WS_FAIL_OTHER };
static const char* const ws_failure_names[] = { "wrong_password", "not_found", "needs_password", "security", "failed" };
static void check_wifi_setup(void) {
    /* when the offer is due: a device that never had a network, its settings read from the card (main.c asks once at a start) */
    ws_reset(); open_main_screen();
    if (!wifi_setup_offer_due(true, true) || host_ws.offer_spent) PROBLEM("WiFi Setup offer: not due on a new device");
    apply_state("wifi_on=0 wifi_ssid=HomeNetwork");
    if (wifi_setup_offer_due(true, true) || !host_ws.offer_spent) PROBLEM("WiFi Setup offer: due although the settings name a network (WiFi off)");
    Config.wifi_ssid[0] = '\0';
    if (wifi_setup_offer_due(true, true)) PROBLEM("WiFi Setup offer: back once the network is taken out of the settings");
    ws_reset();
    if (wifi_setup_offer_due(false, false) || wifi_setup_offer_due(true, false) || host_ws.offer_spent) PROBLEM("WiFi Setup offer: due, or spent, without a card or with settings that could not be read");
    /* the offer */
    ws_reset(); open_main_screen(); ui_open_page(&PAGE_WIFI_SETUP_OFFER, NULL); run_ms(100);
    shot(WS_S, WS_T, "The offer at the first start");
    for (int i = 0; i < 40; i++) turn(1);
    if (host_motor) PROBLEM("WiFi Setup offer: the knob sets the motor");
    click(EOM_HAL_BUTTON_BACK);
    if (!host_ws.offer_spent || uitest_current_page() != &PAGE_EDGING_STATS || ws_state() != WS_OFF) PROBLEM("WiFi Setup offer: LATER does not just close it, for good");
    host_ws.offer_spent = false; ui_open_page(&PAGE_WIFI_SETUP_OFFER, NULL); run_ms(100); click(EOM_HAL_BUTTON_OK); run_ms(100);
    if (!host_ws.offer_spent || !ws_page_open() || ws_state() != WS_WAIT_PHONE) PROBLEM("WiFi Setup offer: SETUP does not start the setup");

    /* the row begins it whatever the radios do: WiFi on or off, a network saved (and out of reach) or none, Bluetooth on
     * or off. Until another network has joined, the saved one is the device's: a failed attempt and BACK change nothing,
     * and the station is given back once, to go on with it. */
    for (int k = 0; k < 8; k++) {
        bool wifi = k & 1, bt = k & 2, saved = k & 4;
        open_main_screen(); /* a setup that still runs ends here, before the counts start */
        ws_reset(); Config.force_bt_coex = true; Config.wifi_on = wifi; Config.bt_on = bt; host_ws.bt_running = bt;
        if (saved) { strlcpy(Config.wifi_ssid, "Chestnut", sizeof Config.wifi_ssid); strlcpy(Config.wifi_key, "conker-season-19", sizeof Config.wifi_key); }
        open_main_screen(); ui_open_menu(&NETWORKING_MENU, NULL); run_ms(100);
        if (!press_row("WiFi Setup")) PROBLEM("WiFi Setup: no such row in Networking (case %d)", k);
        run_ms(100);
        if (!ws_page_open() || ws_state() != WS_WAIT_PHONE || host_ws.bt_running || host_wifi_connected) { PROBLEM("WiFi Setup does not begin with WiFi %s, Bluetooth %s, %s (state %d)", wifi ? "on" : "off", bt ? "on" : "off", saved ? "a network saved" : "no network", ws_state()); continue; }
        host_ws.phones = 1; run_ms(50); ws_ask(WS_REQ_PAGE, NULL, NULL);
        if (k == 7) shot(WS_S, WS_T, "The page is open; a network is saved, and the screen says what a join will replace");
        ws_ask(WS_REQ_JOIN, "Hazelnut", "walnut-tree-24"); host_ws.sta_failure = WS_FAIL_WRONG_PASSWORD; run_ms(WS_FAILURE_SETTLE_MS + 100);
        if (ws_state() != WS_FAILED) PROBLEM("WiFi Setup (case %d): the failed attempt is not shown", k);
        click(EOM_HAL_BUTTON_BACK);
        ws_ended("BACK after a failed attempt", "WiFi Setup ended.", 1);
        if (host_ws.saves || host_ws.restores != 1 || strcmp(Config.wifi_ssid, saved ? "Chestnut" : "") || strcmp(Config.wifi_key, saved ? "conker-season-19" : "") || Config.wifi_on != wifi)
            PROBLEM("WiFi Setup (case %d), not joined: the network is \"%s\", WiFi %d, saved %d times, station given back %d times", k, Config.wifi_ssid, Config.wifi_on, host_ws.saves, host_ws.restores);
        if (Config.bt_on != bt || host_ws.bt_running != bt || host_ws.bt_restores != (bt ? 1 : 0)) PROBLEM("WiFi Setup (case %d), not joined: Bluetooth is not as it was before", k);
        dismiss_toast();
    }
    /* the longest saved name */
    ws_reset(); strlcpy(Config.wifi_ssid, "A network name of 32 bytes, long", sizeof Config.wifi_ssid);
    open_main_screen(); ui_open_menu(&NETWORKING_MENU, NULL); run_ms(100); press_row("WiFi Setup"); run_ms(100);
    host_ws.phones = 1; run_ms(50); ws_ask(WS_REQ_PAGE, NULL, NULL);
    shot(WS_S, WS_T, "The page is open; the saved network has the longest name");

    /* a start that is refused says why, opens nothing and changes nothing */
    static const struct { int what; const char* text; const char* caption; } refusals[] = {
        { 0, "Stop the motor or\nsession first.", "the motor runs" },
        { 1, "WiFi Setup needs the\nSD card: the network\nis saved on it.", "no SD card" },
        { 2, "WiFi Setup:\nlow memory.\nRemove a plugin.", "low memory" },
        { 3, "Couldn't turn Bluetooth off. Try again.", NULL },
    };
    for (size_t i = 0; i < sizeof refusals / sizeof refusals[0]; i++) {
        ws_reset();
        if (refusals[i].what == 0) host_motor = 40;
        if (refusals[i].what == 1) host_ws.no_card = true;
        if (refusals[i].what == 2) host_free_heap = 20 * 1024;
        if (refusals[i].what == 3) { Config.bt_on = true; host_ws.bt_running = host_ws.bt_stays = true; }
        open_main_screen(); ui_open_menu(&NETWORKING_MENU, NULL); run_ms(100);
        keep_message = true; press_row("WiFi Setup"); keep_message = false;
        if (strcmp(ws_toast(), refusals[i].text) || ws_page_open() || ws_state() != WS_OFF || host_ws.scans || host_ws.ap_up)
            PROBLEM("WiFi Setup refused (%d): state %d, it says \"%s\"", refusals[i].what, ws_state(), ws_toast());
        if (refusals[i].what == 3 && !host_ws.bt_running) PROBLEM("WiFi Setup refused: Bluetooth is off all the same");
        if (refusals[i].caption) shot(WS_S, WS_T, "Not started: %s", refusals[i].caption);
        dismiss_toast(); host_motor = 0;
    }

    /* the page, state by state */
    ws_open(true, true);
    if (!ws_page_open() || ws_state() != WS_STARTING || host_ws.bt_running) PROBLEM("WiFi Setup: the row does not begin it, with Bluetooth off for it (state %d)", ws_state());
    shot(WS_S, WS_T, "Begun, Bluetooth was on: looking for networks");
    host_ws.scan_holds = false; run_ms(50);
    if (ws_state() != WS_WAIT_PHONE || !host_ws.ap_up) PROBLEM("WiFi Setup: the setup network does not open after the look for networks");
    shot(WS_S, WS_T, "Waiting for a phone: the code that joins the setup network");
    for (int i = 0; i < 40; i++) turn(1);
    if (host_motor) PROBLEM("WiFi Setup: the knob sets the motor");
    turn(1);
    shot(WS_S, WS_T, "Waiting, after a turn of the knob: name and password to type");
    turn(-1);
    /* nobody presses anything for a long time: the code must stay on the screen */
    Config.screen_dim_seconds = 2; Config.screen_timeout_seconds = 4; run_ms(9000);
    ui_redraw_all(); run_ms(20);
    if (lit() < 1500) PROBLEM("WiFi Setup: the screen goes dark while it waits for a phone");
    Config.screen_dim_seconds = 0; Config.screen_timeout_seconds = 0;
    host_ws.phones = 1; run_ms(50);
    if (ws_state() != WS_WAIT_PAGE) PROBLEM("WiFi Setup: a phone on the setup network is not seen");
    shot(WS_S, WS_T, "A phone has joined, no page yet: the code that opens the page");
    turn(1);
    shot(WS_S, WS_T, "The same after a turn of the knob: the address to type");
    turn(-1);
    ws_ask(WS_REQ_PAGE, NULL, NULL);
    shot(WS_S, WS_T, "The page is open on the phone");
    ws_ask(WS_REQ_JOIN, "Hazelnut", "walnut-tree-42");
    if (ws_state() != WS_JOINING || host_ws.tries != 1) PROBLEM("WiFi Setup: the page's network is not tried");
    shot(WS_S, WS_T, "Trying the network");
    for (size_t i = 0; i < sizeof ws_failures / sizeof ws_failures[0]; i++) {
        if (i) ws_ask(WS_REQ_JOIN, "Hazelnut", "walnut-tree-42");
        host_ws.sta_failure = ws_failures[i]; run_ms(WS_FAILURE_SLOW_MS + 100);
        if (ws_state() != WS_FAILED || host_ws.saves) PROBLEM("WiFi Setup: a failed attempt (%s) is not shown as one", ws_failure_names[i]);
        shot(WS_S, WS_T, "It could not join (%s), the phone is still there", ws_failure_names[i]);
        host_ws.sta_failure = 0;
    }
    host_ws.phones = 0; run_ms(WS_PAGE_ALIVE_MS + 100);
    shot(WS_S, WS_T, "It could not join, and the phone has left: the way back in");
    turn(1);
    shot(WS_S, WS_T, "The same after a turn of the knob");
    turn(-1);
    host_ws.phones = 1; ws_ask(WS_REQ_PAGE, NULL, NULL);
    ws_ask(WS_REQ_JOIN, "Hazelnut", "walnut-tree-42"); host_ws.sta_up = true; run_ms(50);
    if (ws_state() != WS_JOINED || host_ws.saves != 1 || strcmp(Config.wifi_ssid, "Hazelnut") || !Config.wifi_on || Config.bt_on) PROBLEM("WiFi Setup: joined, but not saved as it should be");
    shot(WS_S, WS_T, "Joined and saved; the setup network is still open for the phone to read it");
    ws_ask(WS_REQ_READ, NULL, NULL); run_ms(WS_RESULT_READ_MS + 100);
    if (ws_state() != WS_DONE || host_ws.ap_up || host_ws.ap_closes != 1 || !host_wifi_connected) PROBLEM("WiFi Setup: the setup network does not close once the phone has read the result");
    shot(WS_S, WS_T, "Done: the code that opens the control page, and its address");
    turn(1);
    shot(WS_S, WS_T, "Done, after a turn of the knob");
    wifi_setup_page_opened();
    ws_ended("the control page is opened", "WiFi is set up.\n192.168.1.20\nBluetooth is off now.", 1);
    shot(WS_S, WS_T, "The control page was opened over WiFi (Bluetooth had been on, Bluetooth With WiFi is off)");
    if (host_ws.bt_running || host_ws.bt_restores != 1) PROBLEM("WiFi Setup: Bluetooth With WiFi is off, and Bluetooth is not left off after a join");
    dismiss_toast();
    /* Bluetooth With WiFi on: Bluetooth comes back by itself, a moment after the setup network has closed (the web
     * server starts first), and nothing needs saying */
    for (int room = 1; room >= 0; room--) {
        ws_open(true, false); Config.force_bt_coex = true; host_ws.bt_no_room = !room;
        host_ws.phones = 1; run_ms(50); ws_ask(WS_REQ_PAGE, NULL, NULL);
        ws_ask(WS_REQ_JOIN, "Hazelnut", "walnut-tree-42"); host_ws.sta_up = true; run_ms(50);
        ws_ask(WS_REQ_READ, NULL, NULL); run_ms(WS_RESULT_READ_MS + 100);
        if (ws_state() != WS_DONE || host_ws.bt_running || host_ws.bt_restores) PROBLEM("WiFi Setup: Bluetooth is asked back before the setup network has closed and the web server had its turn");
        run_ms(WS_BT_BACK_MS + 100);
        if (host_ws.bt_restores != 1 || host_ws.bt_running != (bool)room || !Config.bt_on) PROBLEM("WiFi Setup, joined with Bluetooth With WiFi on: Bluetooth %s, asked back %d times", host_ws.bt_running ? "runs" : "is off", host_ws.bt_restores);
        click(EOM_HAL_BUTTON_OK);
        ws_ended("DONE", room ? "WiFi is set up.\n192.168.1.20" : "WiFi is set up.\n192.168.1.20\nBluetooth off:\nlow memory.", 1);
        if (host_ws.bt_restores != 1) PROBLEM("WiFi Setup: Bluetooth is asked back twice");
        if (!room) shot(WS_S, WS_T, "Joined, and Bluetooth no longer fits beside WiFi");
        dismiss_toast();
    }
    /* left before that moment: asked back at once, so that leaving can say what became of it */
    ws_open(true, false); Config.force_bt_coex = true; host_ws.bt_no_room = true;
    host_ws.phones = 1; run_ms(50); ws_ask(WS_REQ_PAGE, NULL, NULL);
    ws_ask(WS_REQ_JOIN, "Hazelnut", "walnut-tree-42"); host_ws.sta_up = true; run_ms(50);
    click(EOM_HAL_BUTTON_BACK);
    ws_ended("BACK when joined", "WiFi is set up.\n192.168.1.20\nBluetooth off:\nlow memory.", 1);
    dismiss_toast();
    /* not joined, and Bluetooth does not start again */
    ws_open(true, false); host_ws.bt_no_room = true; click(EOM_HAL_BUTTON_BACK);
    ws_ended("BACK, Bluetooth does not fit", "WiFi Setup ended.\nBluetooth off:\nlow memory.", 1);
    shot(WS_S, WS_T, "Ended without a join, and Bluetooth does not start again");
    dismiss_toast();
    /* the longest name and address */
    ws_reach(WS_JOINING, "A network name of 32 bytes, long", 0);
    shot(WS_S, WS_T, "Trying a network with the longest name");
    host_ws.sta_failure = WS_FAIL_SECURITY; run_ms(WS_FAILURE_SETTLE_MS + 100);
    shot(WS_S, WS_T, "It could not join, the longest name");
    host_ws.sta_failure = 0; strlcpy(host_ws.ip, "192.168.100.200", sizeof host_ws.ip);
    ws_ask(WS_REQ_JOIN, "A network name of 32 bytes, long", "walnut-tree-42"); host_ws.sta_up = true; run_ms(50);
    ws_ask(WS_REQ_READ, NULL, NULL); run_ms(WS_RESULT_READ_MS + 100);
    shot(WS_S, WS_T, "Done, the longest address");
    turn(1);
    shot(WS_S, WS_T, "Done, the longest name and address as text");
    click(EOM_HAL_BUTTON_OK);
    ws_ended("DONE", "WiFi is set up.\n192.168.100.200", 1);
    dismiss_toast();
    /* another port, and Use SSL */
    static const char* const at[] = { "192.168.100.200:8080", "https://192.168.100.200:8443" };
    for (int i = 0; i < 2; i++) {
        ws_open(false, false); strlcpy(host_ws.ip, at[i], sizeof host_ws.ip);
        host_ws.phones = 1; run_ms(50); ws_ask(WS_REQ_PAGE, NULL, NULL);
        ws_ask(WS_REQ_JOIN, "Hazelnut", "walnut-tree-42"); host_ws.sta_up = true; run_ms(50);
        ws_ask(WS_REQ_READ, NULL, NULL); run_ms(WS_RESULT_READ_MS + 100);
        shot(WS_S, WS_T, i ? "Done, with Use SSL and a port" : "Done, with another port");
        turn(1);
        shot(WS_S, WS_T, i ? "Done, with Use SSL and a port, as text" : "Done, with another port, as text");
        click(EOM_HAL_BUTTON_OK); run_ms(100);
        dismiss_toast();
    }
    ws_reach(WS_DONE, "Hazelnut", 0); click(EOM_HAL_BUTTON_MENU);
    ws_ended("the knob's click when done", "WiFi is set up.\n192.168.1.20", 1);
    dismiss_toast();

    /* the endings that come by themselves */
    ws_reach(WS_WAIT_PHONE, NULL, 0); host_clock_us += (int64_t)WS_IDLE_MS * 1000;
    ws_ended("nobody comes", "WiFi Setup ended:\nnobody came.", 1);
    shot(WS_S, WS_T, "Ended: nobody came for five minutes");
    dismiss_toast();
    ws_reach(WS_CHOOSE, NULL, 0); host_motor = 40;
    ws_ended("the motor starts", "WiFi Setup ended:\nthe motor started.", 1);
    host_motor = 0; dismiss_toast();
    ws_reach(WS_CHOOSE, NULL, 0); host_ws.ap_up = false;
    ws_ended("its network goes away", "WiFi Setup ended:\nits network failed.", 0);
    dismiss_toast();
    ws_reset(); host_ws.ap_fails = true; open_main_screen(); ui_open_menu(&NETWORKING_MENU, NULL); run_ms(100); keep_message = true; press_row("WiFi Setup"); keep_message = false;
    ws_ended("its network does not open", "WiFi Setup ended:\nits network failed.", 0);
    dismiss_toast();
    ws_reach(WS_CHOOSE, NULL, 0); ws_ask(WS_REQ_END, NULL, NULL);
    ws_ended("Cancel on the phone", "WiFi Setup ended.", 1);
    dismiss_toast();
    /* joined, and the phone never reads it: the setup network closes all the same */
    ws_reach(WS_JOINED, "Hazelnut", 0); host_ws.phones = 0; run_ms(WS_PAGE_ALIVE_MS + WS_NOBODY_MS + 200);
    if (ws_state() != WS_DONE || host_ws.ap_up) PROBLEM("WiFi Setup: joined with no phone left, the setup network stays open (state %d)", ws_state());

    /* BACK ends it from every state, and the setup network closes with it; the other buttons do nothing before the end */
    static const int from[] = { WS_STARTING, WS_WAIT_PHONE, WS_WAIT_PAGE, WS_CHOOSE, WS_JOINING, WS_FAILED, WS_JOINED, WS_DONE };
    for (size_t i = 0; i < sizeof from / sizeof from[0]; i++) {
        bool joined = from[i] == WS_JOINED || from[i] == WS_DONE;
        ws_reach(from[i], "Hazelnut", WS_FAIL_WRONG_PASSWORD);
        if (ws_state() != from[i]) { PROBLEM("WiFi Setup: state %d not reached (%d)", from[i], ws_state()); continue; }
        if (from[i] != WS_DONE) { click(EOM_HAL_BUTTON_OK); click(EOM_HAL_BUTTON_MENU); } /* there, both are DONE */
        for (int t = 0; t < 6; t++) turn(1);
        if (!ws_page_open() || ws_state() != from[i]) PROBLEM("WiFi Setup, state %d: OK, the knob's click or a turn changes it", from[i]);
        if (host_motor) PROBLEM("WiFi Setup, state %d: the knob or a button sets the motor", from[i]);
        click(EOM_HAL_BUTTON_BACK);
        ws_ended("BACK", joined ? "WiFi is set up.\n192.168.1.20" : "WiFi Setup ended.", from[i] == WS_STARTING ? 0 : 1);
        if (joined != host_wifi_connected) PROBLEM("WiFi Setup, BACK in state %d: the home network is %s", from[i], host_wifi_connected ? "kept" : "not kept");
        dismiss_toast();
    }
    ws_reset();
}
/* The frames the clickable preview shows on the device's screen (tools/wifi-setup/preview.py): with
 * UIRENDER_WIFI_FRAMES=<folder>, one .pbm for each thing the device shows on the way. */
static void frame(const char* dir, const char* fmt, ...) {
    char name[120], path[1400];
    va_list a; va_start(a, fmt); vsnprintf(name, sizeof name, fmt, a); va_end(a);
    ui_redraw_all(); run_ms(20);
    snprintf(path, sizeof path, "%s/%s.pbm", dir, name);
    write_pbm(path);
}
static void dump_wifi_frames(const char* dir) {
    static const char* const names[] = { "Hazelnut", "Hazelnut-Guest", "FRITZ!Box 7530 QT", "Caf\xc3\xa9 Zo\xc3\xab", "Basement", "" };
    /* the glyphs of the small font, 32 to 255, for a name typed in the preview */
    u8g2_ClearBuffer(&host_display); u8g2_SetFont(&host_display, u8g2_font_5x7_tf); u8g2_SetFontPosTop(&host_display); u8g2_SetDrawColor(&host_display, 1);
    for (int c = 32; c < 256; c++) { if (c >= 127 && c < 160) continue; u8g2_DrawGlyph(&host_display, ((c - 32) % 25) * 5, ((c - 32) / 25) * 7, c); }
    char path[1400]; snprintf(path, sizeof path, "%s/font.pbm", dir); write_pbm(path);

    ws_reset(); ui_set_icon(UI_ICON_SD, SD_ICON_PRESENT); ui_set_icon(UI_ICON_WIFI, WIFI_ICON_DISCONNECTED); ui_set_icon(UI_ICON_BT, -1);
    open_main_screen(); run_ms(200); frame(dir, "main");
    ui_set_icon(UI_ICON_BT, BT_ICON_ACTIVE); frame(dir, "main-bt"); ui_set_icon(UI_ICON_BT, -1);
    ui_open_page(&PAGE_WIFI_SETUP_OFFER, NULL); run_ms(100); frame(dir, "offer");
    click(EOM_HAL_BUTTON_BACK);
    open_main_screen(); ui_open_menu(&MAIN_MENU, NULL); run_ms(100); frame(dir, "menu-main");
    open_main_screen(); ui_open_menu(&NETWORKING_MENU, NULL); run_ms(100);
    for (int r = 0; r < 12; r++) { if (row_reads(r, "WiFi Setup")) { cursor_to(r); break; } }
    run_ms(100); frame(dir, "menu-networking");
    static const char* const refused[] = { "no-session", "no-card", "no-memory" };
    for (int i = 0; i < 3; i++) {
        ws_reset(); ui_set_icon(UI_ICON_SD, i == 1 ? -1 : SD_ICON_PRESENT);
        if (i == 0) host_motor = 40;
        if (i == 1) host_ws.no_card = true;
        if (i == 2) host_free_heap = 20 * 1024;
        open_main_screen(); ui_open_menu(&NETWORKING_MENU, NULL); run_ms(100);
        keep_message = true; press_row("WiFi Setup"); keep_message = false; frame(dir, refused[i]); dismiss_toast(); host_motor = 0;
    }
    ui_set_icon(UI_ICON_SD, SD_ICON_PRESENT);
    ws_open(true, true); frame(dir, "starting-bt");
    ws_open(false, true); frame(dir, "starting");
    host_ws.scan_holds = false; run_ms(50); frame(dir, "join-qr"); turn(1); frame(dir, "join-text"); turn(-1);
    host_ws.phones = 1; run_ms(50); frame(dir, "page-qr"); turn(1); frame(dir, "page-text"); turn(-1);
    ws_ask(WS_REQ_PAGE, NULL, NULL); frame(dir, "choose");
    /* away from the saved network: what Connection Status says, and the screen that names what a join will replace */
    ws_reset(); apply_state("wifi_on=1 wifi_ssid=Chestnut"); ui_set_icon(UI_ICON_SD, SD_ICON_PRESENT); ui_set_icon(UI_ICON_WIFI, WIFI_ICON_DISCONNECTED);
    keep_message = true; press_row("Connection Status"); keep_message = false; run_ms(100); frame(dir, "status-away"); dismiss_toast();
    open_main_screen(); ui_open_menu(&NETWORKING_MENU, NULL); run_ms(100);
    for (int r = 0; r < 12; r++) { if (row_reads(r, "WiFi Setup")) { cursor_to(r); break; } }
    run_ms(100); frame(dir, "menu-networking-saved");
    press_row("WiFi Setup"); run_ms(100); host_ws.phones = 1; run_ms(50); ws_ask(WS_REQ_PAGE, NULL, NULL); frame(dir, "choose-saved");
    for (size_t n = 0; n < sizeof names / sizeof names[0]; n++) {
        /* an empty name is not one the rules take: the frame a typed name is put on is drawn with one space */
        const char* name = names[n][0] ? names[n] : " ";
        ui_set_icon(UI_ICON_WIFI, WIFI_ICON_DISCONNECTED);
        ws_reach(WS_JOINING, name, 0); frame(dir, "joining-%d", (int)n);
        for (size_t f = 0; f < sizeof ws_failures / sizeof ws_failures[0]; f++) {
            if (f) ws_ask(WS_REQ_JOIN, name, "walnut-tree-42");
            host_ws.sta_failure = ws_failures[f]; run_ms(WS_FAILURE_SLOW_MS + 100); frame(dir, "failed-%d-%s", (int)n, ws_failure_names[f]);
            host_ws.sta_failure = 0;
            if (n == 0) { /* the phone has left: the same for every name */
                host_ws.phones = 0; run_ms(WS_PAGE_ALIVE_MS + 100); frame(dir, "gone-qr-%s", ws_failure_names[f]);
                turn(1); frame(dir, "gone-text-%s", ws_failure_names[f]); turn(-1);
                host_ws.phones = 1; ws_ask(WS_REQ_PAGE, NULL, NULL);
            }
        }
        ws_ask(WS_REQ_JOIN, name, "walnut-tree-42"); host_ws.sta_up = true; run_ms(50);
        ui_set_icon(UI_ICON_WIFI, WIFI_ICON_STRONG_SIGNAL);
        frame(dir, "joined-%d", (int)n);
        ws_ask(WS_REQ_READ, NULL, NULL); run_ms(WS_RESULT_READ_MS + 100);
        if (n == 0) frame(dir, "done-qr");
        turn(1); frame(dir, "done-text-%d", (int)n);
    }
    /* how it ends, as the main screen's message */
    wifi_setup_page_opened(); run_ms(100); frame(dir, "end-done"); dismiss_toast();
    open_main_screen(); run_ms(200); frame(dir, "main-wifi");
    ui_set_icon(UI_ICON_BT, BT_ICON_ACTIVE); frame(dir, "main-wifi-bt"); ui_set_icon(UI_ICON_BT, -1);
    /* Bluetooth had been on. Bluetooth With WiFi off: it stays off; on, and no room for it: it says so */
    for (int coex = 0; coex < 2; coex++) {
        ws_open(true, false); Config.force_bt_coex = coex; host_ws.bt_no_room = true;
        ui_set_icon(UI_ICON_SD, SD_ICON_PRESENT); ui_set_icon(UI_ICON_WIFI, WIFI_ICON_STRONG_SIGNAL);
        host_ws.phones = 1; run_ms(50); ws_ask(WS_REQ_PAGE, NULL, NULL); ws_ask(WS_REQ_JOIN, "Hazelnut", "walnut-tree-42"); host_ws.sta_up = true; run_ms(50);
        click(EOM_HAL_BUTTON_BACK); run_ms(100); frame(dir, coex ? "end-done-btmem" : "end-done-bt"); dismiss_toast();
    }
    ui_set_icon(UI_ICON_WIFI, WIFI_ICON_DISCONNECTED);
    ws_reach(WS_WAIT_PHONE, NULL, 0); click(EOM_HAL_BUTTON_BACK); run_ms(100); frame(dir, "end-ended"); dismiss_toast();
    ws_reach(WS_WAIT_PHONE, NULL, 0); host_clock_us += (int64_t)WS_IDLE_MS * 1000; run_ms(100); frame(dir, "end-nobody"); dismiss_toast();
    ws_reach(WS_CHOOSE, NULL, 0); host_motor = 40; run_ms(100); frame(dir, "end-motor"); host_motor = 0; dismiss_toast();
    ws_reach(WS_CHOOSE, NULL, 0); host_ws.ap_up = false; run_ms(100); frame(dir, "end-error"); dismiss_toast();
    for (int i = 0; i < _UI_ICON_MAX; i++) ui_set_icon(i, -1);
    ws_reset();
}
#else
static void check_wifi_setup(void) {}
static void dump_wifi_frames(const char* dir) {}
#endif
/* Main Menu > Format SD Card: when it is refused, that no double click and no waiting erases, and its pages. */
#include "system/sd_format.h"
extern sd_format_view_t host_card, host_format;
extern int host_format_starts, host_restarts;
#define SDF "format-sd-card", "Format SD Card"
static bool format_page_open(void) { return uitest_current_page() == &PAGE_SD_FORMAT; }
static void format_reset(void) { reset_device(); open_main_screen(); host_format_starts = host_restarts = 0; memset(&host_format, 0, sizeof host_format); }
static void format_ask(void) { /* up to the question */
    format_reset(); press_row("Format SD Card"); host_format = host_card; run_ms(100);
    if (!format_page_open()) PROBLEM("Format SD Card: no page");
}
/* The settings come from the card, or are saved to it: with the firmware's own code (config_defs.c), on a folder. */
static char sdf_dir[256];
static const char* sdf_file(void) { static char path[300]; snprintf(path, sizeof path, "%s/config.json", sdf_dir); return path; }
/* Two tasks about to restart (a client's `restart`, and Format SD Card): each gives only the lock it holds. */
extern int host_task, host_wrong_gives;
extern esp_err_t config_init(void);
static void check_restart_lock(void) {
    config_init(); dismiss_toast();
    host_task = 2; config_flush_for_restart(0); /* SDFORMAT */
    host_task = 3; config_restart_dropped(); /* ws_restart, which held nothing */
    if (host_wrong_gives) PROBLEM("a dropped restart gives the lock of the task that formats");
    if (config_flush_for_restart(0)) PROBLEM("two tasks hold the settings file");
    host_task = 2; config_restart_dropped();
    host_task = 3; if (!config_flush_for_restart(0) || !config_flush_for_restart(0)) PROBLEM("the settings file is not free after a dropped restart, or not held twice by one task");
    host_task = 2; config_restart_dropped(); /* the other order */
    host_task = 3; config_restart_dropped();
    host_task = 1; if (host_wrong_gives || !config_flush_for_restart(0)) PROBLEM("the settings file's lock went wrong in the other order");
    config_restart_dropped();
}
extern bool host_updating;
static void check_sd_format(void) {
    const char* root = host_sd_root;
    config_t was = Config;
    const char* tmp = getenv("TMPDIR");
    snprintf(sdf_dir, sizeof sdf_dir, "%s/ui-render-sd", tmp && strlen(tmp) < 200 ? tmp : "/tmp"); /* one folder, used again */
    if (mkdir(sdf_dir, 0755) != 0 && errno != EEXIST) { PROBLEM("no folder for Format SD Card's settings"); return; }
    host_sd_root = sdf_dir;
    check_restart_lock();
    /* a start without the card's settings: it says that they are lost */
    config_load_default(&Config); dismiss_toast();
    if (config_is_on_card()) PROBLEM("the default settings count as the card's");
    format_ask(); shot(SDF, "The question after a start that could not read the settings");
    if (config_load_from_sd("/nonexistent-sd/config.json", &Config) == ESP_OK || config_is_on_card()) PROBLEM("settings that could not be read count as the card's");
    if (config_save_to_sd(sdf_file(), &Config) != ESP_OK || !config_is_on_card()) PROBLEM("saved settings do not count as the card's");
    config_load_default(&Config); dismiss_toast();
    if (config_is_on_card() || config_load_from_sd(sdf_file(), &Config) != ESP_OK || !config_is_on_card()) PROBLEM("loaded settings do not count as the card's");
    dismiss_toast(); Config = was;
    /* a client's calibration, accepted before update mode came on */
    format_ask(); host_updating = true; calibration_request(CALIBRATION_REQUEST_START_LIMIT); calibration_tick();
    if (!format_page_open()) PROBLEM("a client's calibration opens its page during an update");
    host_updating = false;
    static const struct { const char* what; int mode, motor; bool recording; const char* says; } no[] = {
        { "in automatic mode", 1, 0, false, "Stop the motor" }, { "with the motor on", 0, 90, false, "Stop the motor" },
        { "during a recording", 0, 0, true, "Stop the recording" },
    };
    for (size_t i = 0; i < sizeof no / sizeof no[0]; i++) {
        format_reset(); host_mode = no[i].mode; host_motor = no[i].motor; host_recording = no[i].recording;
        keep_message = true; press_row("Format SD Card"); keep_message = false;
        const char* says = ui_toast_is_active() ? ui_toast_get_str() : "";
        if (format_page_open() || !strstr(says, no[i].says)) PROBLEM("Format SD Card %s: says \"%s\"", no[i].what, says);
        shot(SDF, "Refused %s", no[i].what);
    }
    /* the double click: OK on the row, OK again on the page */
    format_ask(); shot(SDF, "The question: CANCEL is chosen");
    click(EOM_HAL_BUTTON_OK);
    if (host_format_starts || format_page_open()) PROBLEM("Format SD Card: a double click does not cancel");
    /* a push that began before the question stood */
    format_reset(); press_row("Format SD Card"); shot(SDF, "Looking for the card");
    host_button_cb(EOM_HAL_BUTTON_OK, EOM_HAL_BUTTON_DOWN); run_ms(50); host_format = host_card; run_ms(50); turn(1);
    host_button_cb(EOM_HAL_BUTTON_OK, EOM_HAL_BUTTON_PRESS); run_ms(50);
    if (host_format_starts || !format_page_open()) PROBLEM("Format SD Card: a push from before the question counts");
    /* waiting, the other buttons and holding OK erase nothing */
    run_ms(600000); hold(EOM_HAL_BUTTON_OK); click(EOM_HAL_BUTTON_MID); click(EOM_HAL_BUTTON_MENU);
    if (host_format_starts || host_motor) PROBLEM("Format SD Card: waiting or another button erases, or the knob sets the motor");
    turn(-1); click(EOM_HAL_BUTTON_OK);
    if (host_format_starts || format_page_open()) PROBLEM("Format SD Card: back to CANCEL does not cancel");
    format_ask(); turn(1); click(EOM_HAL_BUTTON_BACK);
    if (host_format_starts || format_page_open()) PROBLEM("Format SD Card: BACK does not cancel");
    /* a client starts a session while the question stands */
    format_ask(); turn(1); host_mode = 1; run_ms(50);
    if (format_page_open() || host_format_starts) PROBLEM("Format SD Card: the question stays during a session");
    /* no card */
    static const sd_format_why_t whys[] = { SD_FORMAT_NO_CARD, SD_FORMAT_CARD_GONE, SD_FORMAT_BAD_SIZE, SD_FORMAT_BAD_CARD, SD_FORMAT_NO_MEMORY };
    for (size_t i = 0; i < sizeof whys / sizeof whys[0]; i++) {
        format_reset(); press_row("Format SD Card"); host_format = (sd_format_view_t){ .state = SD_FORMAT_REFUSED, .why = whys[i] }; run_ms(50);
        if (format_page_open() || !ui_toast_is_active()) PROBLEM("Format SD Card: no word on why not (%d)", whys[i]);
        shot(SDF, "Not possible (%d)", (int)whys[i]);
    }
    /* and the whole way, with a toy connected */
    format_ask(); host_bt_linked = true; turn(1); shot(SDF, "The question: ERASE is chosen"); click(EOM_HAL_BUTTON_OK);
    if (host_format_starts != 1 || !format_page_open() || host_bt_linked) PROBLEM("Format SD Card: ERASE does not begin, or the toy is still connected");
    host_format.percent = 37; run_ms(50); shot(SDF, "Formatting");
    static const eom_hal_button_t all[] = { EOM_HAL_BUTTON_BACK, EOM_HAL_BUTTON_MID, EOM_HAL_BUTTON_OK, EOM_HAL_BUTTON_MENU };
    for (size_t i = 0; i < sizeof all / sizeof all[0]; i++) click(all[i]);
    if (host_format_starts != 1 || !format_page_open() || host_restarts) PROBLEM("Format SD Card: a button does something while it formats");
    host_format = (sd_format_view_t){ .state = SD_FORMAT_FAILED }; run_ms(50); shot(SDF, "Failed");
    click(EOM_HAL_BUTTON_OK);
    if (host_format_starts != 2 || !format_page_open()) PROBLEM("Format SD Card: RETRY does not try again");
    host_format = (sd_format_view_t){ .state = SD_FORMAT_FAILED }; run_ms(50); click(EOM_HAL_BUTTON_BACK);
    if (!host_restarts) PROBLEM("Format SD Card: RESTART does not restart");
    host_restarts = 0; ui_toast_clear(); host_format = (sd_format_view_t){ .state = SD_FORMAT_DONE }; pass();
    if (!host_restarts) PROBLEM("Format SD Card: no restart at the end");
    shot(SDF, "Done");
    ui_toast_clear(); format_reset(); update_session_end(UPDATE_BY_FORMAT);
    host_sd_root = root;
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
        check_stop_holds();
        check_double_stop();
        check_idle_screen();
    check_plug();
        check_dark_messages();
        check_wake();
        check_sensor_fault();
        check_right_label();
        check_plugin_knob();
        check_bars();
        check_denial_reset();
        check_pause();
        check_hold();
        check_locked_message();
        check_input_preview("Sensor Sensitivity", &Config.sensor_sensitivity, &host_sensitivity);
        check_input_preview("LED Brightness", &Config.led_brightness, &host_led_brightness);
        check_menu_ranges();
        check_calibrate_apply();
        check_texts();
        check_languages();
        check_save_message();
        check_wifi_row();
        check_toy_names();
        check_phone_question();
        check_paired_phones();
        check_wifi_setup();
        if (getenv("UIRENDER_WIFI_FRAMES")) dump_wifi_frames(getenv("UIRENDER_WIFI_FRAMES"));
        check_sd_format();
        check_port_scan();
        check_update_messages();
        check_beta_updates();
        check_chart_top();
        check_notice_ends();
        check_update_plugins();
        check_menu_wait("Check for Updates", "");
        check_menu_wait("Check for Updates", "bt_on=1 host:toy=1");
        check_menu_wait("Connect to HomeNetwork", "wifi_on=1 wifi_ssid=HomeNetwork");
        check_inputs_of_a_wait();
        check_connect_message();
        check_connection_status();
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
