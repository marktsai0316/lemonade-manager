#include "ui.h"

#include "info.h"
#include "keystore.h"
#include "platform.h"

#include "lvgl/lvgl.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#define POLL_MS 100
#define REFRESH_MS 1000 /* keeps the "last seen" times up to date */
#define NARROW_WIDTH 1000 /* below this the dashboard replaces the server list */
#define SIDEBAR_WIDTH 300
#define GAP 16
#define CHART_POINTS 60 /* one every 2 s */
#define HIGH_PERCENT 90

/* ---------- theme ---------- */

typedef struct {
    uint32_t background, surface, border, hover, selected, text, muted, accent, on_accent, second;
    uint32_t good, good_bg, warning, warning_bg, neutral_bg;
} palette_t;

static const palette_t light = {
    0xF4F6F9, 0xFFFFFF, 0xDDE2EA, 0xF4F6F9, 0xE8F0FE, 0x172033, 0x5A667A, 0x1D5BD6, 0xFFFFFF, 0xC2570C,
    0x11703A, 0xE2F5E9, 0x93500A, 0xFDF0DC, 0xEBEEF3};
static const palette_t dark = {
    0x0F141C, 0x18202B, 0x2C3645, 0x202A38, 0x1C3156, 0xE8ECF2, 0x9DA9BA, 0x2F6BDD, 0xFFFFFF, 0xF0A04B,
    0x6FD698, 0x16362A, 0xF2B765, 0x3D2D17, 0x293342};

static struct {
    lv_style_t screen, bar, card, muted, small, heading, number;
    lv_style_t button, button_hover, button_checked, primary, primary_hover, focus, primary_focus;
    lv_style_t input, cursor, placeholder, row, row_hover, row_selected, divider;
    lv_style_t compact, gauge, arc_track, arc_fill, arc_high, chart, chart_line, legend_cpu, legend_gpu;
    lv_style_t check, check_on, pill, good, warning, neutral, logo, scrollbar;
} styles;
static bool dark_mode = true;

static void set_colors(const palette_t *p)
{
#define BG(style, color) \
    lv_style_set_bg_color(&styles.style, lv_color_hex(p->color)); \
    lv_style_set_bg_opa(&styles.style, LV_OPA_COVER)
#define TEXT(style, color) lv_style_set_text_color(&styles.style, lv_color_hex(p->color))
#define BORDER(style, color) lv_style_set_border_color(&styles.style, lv_color_hex(p->color))
    BG(screen, background);
    TEXT(screen, text);
    BG(bar, surface);
    BORDER(bar, border);
    BG(card, surface);
    BORDER(card, border);
    TEXT(muted, muted);
    BG(button, surface);
    BORDER(button, border);
    TEXT(button, text);
    BG(button_hover, hover);
    BG(button_checked, selected);
    BORDER(button_checked, accent);
    BG(primary, accent);
    BORDER(primary, accent);
    TEXT(primary, on_accent);
    lv_style_set_bg_opa(&styles.primary_hover, LV_OPA_80);
    lv_style_set_outline_color(&styles.focus, lv_color_hex(p->accent));
    lv_style_set_outline_color(&styles.primary_focus, lv_color_hex(p->on_accent));
    BG(input, surface);
    BORDER(input, border);
    TEXT(input, text);
    BORDER(cursor, text);
    TEXT(placeholder, muted);
    BORDER(row, border);
    BG(row_hover, hover);
    BG(row_selected, selected);
    BORDER(divider, border);
    lv_style_set_arc_color(&styles.arc_track, lv_color_hex(p->border));
    lv_style_set_arc_color(&styles.arc_fill, lv_color_hex(p->accent));
    lv_style_set_arc_color(&styles.arc_high, lv_color_hex(p->second));
    lv_style_set_line_color(&styles.chart, lv_color_hex(p->border));
    BG(legend_cpu, accent);
    BG(legend_gpu, second);
    BORDER(check, muted);
    BORDER(check_on, accent);
    BG(check_on, accent);
    TEXT(check_on, on_accent);
    BG(good, good_bg);
    TEXT(good, good);
    BG(warning, warning_bg);
    TEXT(warning, warning);
    BG(neutral, neutral_bg);
    TEXT(neutral, muted);
    BG(scrollbar, muted);
    lv_style_set_bg_opa(&styles.scrollbar, LV_OPA_40);
#undef BG
#undef TEXT
#undef BORDER
}

static void set_border(lv_style_t *style, lv_border_side_t side)
{
    lv_style_set_border_width(style, 1);
    lv_style_set_border_side(style, side);
}

/* The interface is in Chinese if the system has a Chinese font, otherwise in English. */
static bool chinese;
#define T(english, translation) (chinese ? translation : english)

static lv_font_t font_small, font_normal, font_heading;

/* Chinese characters look too high next to Montserrat. */
static bool (*get_chinese_glyph)(const lv_font_t *, lv_font_glyph_dsc_t *, uint32_t, uint32_t);

static bool get_lowered_glyph(const lv_font_t *font, lv_font_glyph_dsc_t *glyph, uint32_t letter, uint32_t next)
{
    bool found = get_chinese_glyph(font, glyph, letter, next);
    glyph->ofs_y -= 1;
    return found;
}

static void create_font(lv_font_t *font, const lv_font_t *latin, int32_t size, const void *data, size_t length)
{
    *font = *latin;
    if (data == NULL) return;
    lv_font_t *font_chinese = lv_tiny_ttf_create_data_ex(data, length, size, LV_FONT_KERNING_NONE, 512);
    if (font_chinese == NULL) {
        chinese = false;
        return;
    }
    get_chinese_glyph = font_chinese->get_glyph_dsc;
    font_chinese->get_glyph_dsc = get_lowered_glyph;
    font->fallback = font_chinese;
}

static void create_fonts(void)
{
    size_t length = 0;
    void *data = platform_load_chinese_font(&length);
    chinese = data != NULL;
    create_font(&font_small, &lv_font_montserrat_12, 13, data, length);
    create_font(&font_normal, &lv_font_montserrat_14, 15, data, length);
    create_font(&font_heading, &lv_font_montserrat_16, 17, data, length);
}

static void create_styles(void)
{
    lv_style_t *all = (lv_style_t *)&styles;
    for (size_t i = 0; i < sizeof(styles) / sizeof(lv_style_t); i++) lv_style_init(&all[i]);

    lv_style_set_text_font(&styles.screen, &font_normal);
    set_border(&styles.bar, LV_BORDER_SIDE_BOTTOM);
    lv_style_set_pad_hor(&styles.bar, 24);
    set_border(&styles.card, LV_BORDER_SIDE_FULL);
    lv_style_set_radius(&styles.card, 8);
    lv_style_set_text_font(&styles.small, &font_small);
    lv_style_set_text_font(&styles.heading, &font_heading);
    lv_style_set_text_font(&styles.number, &lv_font_montserrat_28);

    set_border(&styles.button, LV_BORDER_SIDE_FULL);
    lv_style_set_radius(&styles.button, 6);
    lv_style_set_pad_hor(&styles.button, 14);
    lv_style_set_height(&styles.button, 36);
    lv_style_set_outline_width(&styles.focus, 2);
    lv_style_set_outline_pad(&styles.focus, -2); /* inside, so parents do not clip it */
    lv_style_set_outline_width(&styles.primary_focus, 2);
    lv_style_set_outline_pad(&styles.primary_focus, -4);

    set_border(&styles.input, LV_BORDER_SIDE_FULL);
    lv_style_set_radius(&styles.input, 6);
    lv_style_set_pad_hor(&styles.input, 12);
    lv_style_set_pad_ver(&styles.input, 9);
    set_border(&styles.cursor, LV_BORDER_SIDE_LEFT);
    lv_style_set_anim_duration(&styles.cursor, 400);

    set_border(&styles.row, LV_BORDER_SIDE_BOTTOM);
    lv_style_set_pad_hor(&styles.row, 14);
    lv_style_set_pad_column(&styles.row, 8);
    set_border(&styles.divider, LV_BORDER_SIDE_BOTTOM);
    lv_style_set_pad_hor(&styles.compact, 10);
    lv_style_set_height(&styles.compact, 30);
    lv_style_set_text_font(&styles.compact, &font_small);

    lv_style_set_text_font(&styles.gauge, &lv_font_montserrat_20);
    lv_style_set_arc_width(&styles.arc_track, 9);
    lv_style_set_arc_rounded(&styles.arc_track, true);
    lv_style_set_arc_width(&styles.arc_fill, 9);
    lv_style_set_arc_rounded(&styles.arc_fill, true);
    lv_style_set_line_width(&styles.chart, 1);
    lv_style_set_line_width(&styles.chart_line, 2);
    set_border(&styles.check, LV_BORDER_SIDE_FULL);
    lv_style_set_radius(&styles.check, 4);
    lv_style_set_pad_all(&styles.check, 2);
    lv_style_set_text_font(&styles.check, &font_small);
    lv_style_set_bg_image_src(&styles.check_on, LV_SYMBOL_OK);

    lv_style_set_radius(&styles.pill, LV_RADIUS_CIRCLE);
    lv_style_set_pad_hor(&styles.pill, 10);
    lv_style_set_pad_ver(&styles.pill, 4);
    lv_style_set_text_font(&styles.pill, &font_small);

    lv_style_set_bg_color(&styles.logo, lv_color_hex(0xF5C518));
    lv_style_set_bg_opa(&styles.logo, LV_OPA_COVER);
    lv_style_set_text_color(&styles.logo, lv_color_hex(0x3A2E00));
    lv_style_set_radius(&styles.logo, 8);
    lv_style_set_width(&styles.scrollbar, 6);
    lv_style_set_radius(&styles.scrollbar, 3);
    lv_style_set_pad_right(&styles.scrollbar, 4);

    set_colors(dark_mode ? &dark : &light);
}

/* ---------- small building blocks ---------- */

static lv_obj_t *box(lv_obj_t *parent, lv_flex_flow_t flow)
{
    lv_obj_t *obj = lv_obj_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_set_size(obj, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(obj, flow);
    if (flow == LV_FLEX_FLOW_ROW)
        lv_obj_set_flex_align(obj, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(obj, false);
    lv_obj_set_clickable(obj, false);
    return obj;
}

static lv_obj_t *text(lv_obj_t *parent, const char *value, lv_style_t *a, lv_style_t *b)
{
    lv_obj_t *label = lv_label_create(parent);
    lv_label_set_text(label, value);
    if (a) lv_obj_add_style(label, a, 0);
    if (b) lv_obj_add_style(label, b, 0);
    return label;
}

/* A label that ends in "..." when it does not fit. */
static lv_obj_t *one_line(lv_obj_t *parent, const lv_font_t *font, lv_style_t *style)
{
    lv_obj_t *label = text(parent, "", style, NULL);
    lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_height(label, lv_font_get_line_height(font));
    return label;
}

/* Redraws only when the text is different. */
static void set_text(lv_obj_t *label, const char *value)
{
    if (strcmp(lv_label_get_text(label), value) != 0) lv_label_set_text(label, value);
}

static void set_hidden(lv_obj_t *obj, bool hidden)
{
    if (lv_obj_is_hidden(obj) != hidden) lv_obj_set_hidden(obj, hidden);
}

static lv_obj_t *button(lv_obj_t *parent, const char *label, lv_event_cb_t on_click, void *data)
{
    lv_obj_t *obj = lv_button_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_set_width(obj, LV_SIZE_CONTENT);
    lv_obj_add_style(obj, &styles.button, 0);
    lv_obj_add_style(obj, &styles.button_hover, LV_STATE_HOVERED);
    lv_obj_add_style(obj, &styles.button_checked, LV_STATE_CHECKED);
    lv_obj_add_style(obj, &styles.button_checked, LV_STATE_CHECKED | LV_STATE_HOVERED);
    lv_obj_add_style(obj, &styles.focus, LV_STATE_FOCUS_KEY);
    lv_obj_add_event_cb(obj, on_click, LV_EVENT_CLICKED, data);
    lv_obj_center(text(obj, label, NULL, NULL));
    return obj;
}

static void make_primary(lv_obj_t *obj)
{
    lv_obj_add_style(obj, &styles.primary, 0);
    lv_obj_add_style(obj, &styles.primary, LV_STATE_HOVERED);
    lv_obj_add_style(obj, &styles.primary_hover, LV_STATE_HOVERED);
    lv_obj_add_style(obj, &styles.primary_focus, LV_STATE_FOCUS_KEY);
}

static lv_obj_t *input(lv_obj_t *parent, const char *placeholder, uint32_t max_length)
{
    lv_obj_t *obj = lv_textarea_create(parent);
    lv_obj_remove_style_all(obj);
    lv_textarea_set_one_line(obj, true);
    lv_textarea_set_max_length(obj, max_length);
    lv_textarea_set_placeholder_text(obj, placeholder);
    lv_obj_set_height(obj, 36);
    lv_obj_add_style(obj, &styles.input, 0);
    lv_obj_add_style(obj, &styles.focus, LV_STATE_FOCUSED);
    lv_obj_add_style(obj, &styles.cursor, LV_PART_CURSOR | LV_STATE_FOCUSED);
    lv_obj_add_style(obj, &styles.placeholder, LV_PART_TEXTAREA_PLACEHOLDER);
    return obj;
}

static lv_obj_t *spacer(lv_obj_t *parent)
{
    lv_obj_t *obj = box(parent, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_grow(obj, 1);
    return obj;
}

typedef struct {
    lv_obj_t *root, *label;
    int state;
} pill_t;

static pill_t pill_create(lv_obj_t *parent)
{
    pill_t pill = {box(parent, LV_FLEX_FLOW_ROW), NULL, -1};
    lv_obj_add_style(pill.root, &styles.pill, 0);
    pill.label = text(pill.root, "", NULL, NULL);
    return pill;
}

static void pill_set(pill_t *pill, server_state_t state)
{
    const char *const names[] = {T(LV_SYMBOL_REFRESH "  Checking", LV_SYMBOL_REFRESH "  檢查中"),
                                 T(LV_SYMBOL_OK "  Online", LV_SYMBOL_OK "  可連線"),
                                 T(LV_SYMBOL_WARNING "  Offline", LV_SYMBOL_WARNING "  無法連線")};
    lv_style_t *const looks[] = {&styles.neutral, &styles.good, &styles.warning};
    if (pill->state == (int)state) return;
    if (pill->state >= 0) lv_obj_remove_style(pill->root, looks[pill->state], 0);
    lv_obj_add_style(pill->root, looks[state], 0);
    lv_label_set_text(pill->label, names[state]);
    pill->state = (int)state;
}

/* ---------- state ---------- */

typedef enum { FILTER_ALL, FILTER_REACHABLE, FILTER_UNREACHABLE, FILTER_COUNT } filter_t;

typedef struct {
    char ip[16];
    uint16_t port; /* 0 = none */
} server_key_t;

typedef struct {
    lv_obj_t *root, *name, *local, *address;
    pill_t pill;
    server_key_t key;
} row_t;

typedef struct {
    lv_obj_t *arc, *value, *caption;
} gauge_t;

typedef struct {
    lv_obj_t *value, *caption;
} number_t;

static scanner_t *scanner;
static info_client_t info;
static info_state_t shown_info;
static uint32_t shown_revision, charted_updates;
static uint64_t shown_at_ms;
static filter_t filter;
static server_key_t selected;
static bool narrow;
static bool auto_select = true; /* until the first selection */

static lv_obj_t *theme_label;

static struct {
    lv_obj_t *root, *search, *filters[FILTER_COUNT], *list, *empty, *empty_title, *empty_hint;
} sidebar;
static row_t rows[SCANNER_MAX_SERVERS];
static size_t row_count;

static struct {
    lv_obj_t *root, *body, *nothing, *back, *name, *subtitle, *copy_label;
    pill_t pill;
    uint64_t copied_at_ms;
    lv_obj_t *notice, *notice_text;
    lv_obj_t *metrics; /* everything that needs data from the server */
    gauge_t cpu, memory, gpu, npu;
    number_t speed, first_token, requests, disk;
    lv_obj_t *chart, *gpu_legend, *no_models, *more_models;
    lv_chart_series_t *cpu_series, *gpu_series;
    struct {
        lv_obj_t *root, *name, *about;
    } models[INFO_MAX_MODELS];
    lv_obj_t *processor, *os, *url, *found, *seen;
} board;

/* API key */
#ifdef _WIN32
#define KEY_REMEMBER T("Remember in Windows Credential Manager", "記住金鑰（存在 Windows 認證管理員）")
#define KEY_SAVED T("Saved in Windows Credential Manager", "已儲存在 Windows 認證管理員")
#else
#define KEY_REMEMBER T("Remember in the system keyring", "記住金鑰（存在系統金鑰圈）")
#define KEY_SAVED T("Saved in the system keyring", "已儲存在系統金鑰圈")
#endif
static struct {
    lv_obj_t *form, *message, *input, *remember, *status, *clear;
    bool save_when_accepted, saved, save_failed;
} key;

static void refresh(uint64_t now);

static bool key_matches(const server_key_t *a, const server_t *server)
{
    return a->port == server->port && strcmp(a->ip, server->ip) == 0;
}

static bool contains(const char *haystack, const char *needle)
{
    for (; ; haystack++) {
        size_t i = 0;
        while (needle[i] && tolower((unsigned char)haystack[i]) == tolower((unsigned char)needle[i])) i++;
        if (!needle[i]) return true;
        if (!*haystack) return false;
    }
}

static void format_age(char *out, size_t size, uint64_t ms)
{
    unsigned seconds = (unsigned)(ms / 1000);
    if (seconds < 4) snprintf(out, size, T("Just now", "剛剛")); /* beacons arrive every 2 s */
    else if (seconds < 60) snprintf(out, size, T("%u s ago", "%u 秒前"), seconds);
    else if (seconds < 3600) snprintf(out, size, T("%u min ago", "%u 分鐘前"), seconds / 60);
    else snprintf(out, size, T("%u h %u min ago", "%u 小時 %u 分鐘前"), seconds / 3600, seconds / 60 % 60);
}

/* ---------- API key ---------- */

static void key_address(char out[24])
{
    snprintf(out, 24, "%s:%u", info.ip, (unsigned)info.port);
}

/* Also overwrites the copy inside the text box. */
static void clear_key_input(void)
{
    char *typed = (char *)lv_textarea_get_text(key.input);
    keystore_wipe(typed, strlen(typed));
    lv_textarea_set_text(key.input, "");
}

static void reset_key_form(void)
{
    clear_key_input();
    lv_obj_set_state(key.remember, LV_STATE_CHECKED, false);
    key.save_when_accepted = key.saved = key.save_failed = false;
}

/* Called when the server asks for a key. A saved key is only sent to the address and the
 * server name it was saved for. */
static void try_saved_key(void)
{
    char address[24], name[SCANNER_HOSTNAME_SIZE], saved[INFO_KEY_SIZE];
    key_address(address);
    set_text(key.message, T("This server requires an API key.", "這台伺服器需要 API 金鑰。"));
    if (!keystore_load(address, name, sizeof(name), saved, sizeof(saved))) return;
    key.saved = true;
    if (strcmp(name, info.name) == 0) {
        info_set_key(&info, saved);
    } else {
        char message[256];
        snprintf(message, sizeof(message),
                 T("The saved key was not sent: it belongs to a server named \"%s\".",
                   "已儲存的金鑰屬於名稱為「%s」的伺服器，因此沒有送出。"), name);
        set_text(key.message, message);
    }
    keystore_wipe(saved, sizeof(saved));
}

static void save_accepted_key(void)
{
    char address[24];
    key.save_when_accepted = false;
    key_address(address);
    key.saved = keystore_save(address, info.name, info.key);
    key.save_failed = !key.saved;
}

static void on_connect(lv_event_t *event)
{
    LV_UNUSED(event);
    bool ok = info_set_key(&info, lv_textarea_get_text(key.input));
    clear_key_input();
    key.save_when_accepted = ok && lv_obj_has_state(key.remember, LV_STATE_CHECKED);
    key.saved = key.save_failed = false;
    refresh(scanner_now_ms());
    if (!ok) set_text(key.message, T("Enter a valid API key.", "請輸入有效的 API 金鑰。"));
}

static void on_paste(lv_event_t *event)
{
    char pasted[INFO_KEY_SIZE];
    LV_UNUSED(event);
    if (platform_paste_text(pasted, sizeof(pasted))) {
        clear_key_input();
        lv_textarea_set_text(key.input, pasted);
    } else {
        set_text(key.message, T("The clipboard has no text that fits.", "剪貼簿沒有可用的文字。"));
    }
    keystore_wipe(pasted, sizeof(pasted));
}

static void on_clear_key(lv_event_t *event)
{
    char address[24];
    LV_UNUSED(event);
    key_address(address);
    bool deleted = keystore_delete(address);
    reset_key_form();
    info_clear_key(&info);
    refresh(scanner_now_ms());
    if (!deleted) set_text(key.status, T("Could not delete the saved key", "無法刪除已儲存的金鑰"));
}

static void show_key_status(void)
{
    const char *status = "-";
    if (key.saved) status = KEY_SAVED;
    else if (key.save_failed) status = T("In use, but could not be saved", "使用中，但無法儲存");
    else if (info.key[0]) status = T("In use, not saved", "使用中，未儲存");
    else if (info.state == INFO_READY) status = T("Not required", "不需要");
    set_text(key.status, status);
    set_hidden(key.clear, !key.saved && !info.key[0]);
}

/* ---------- events ---------- */

static void select_server(const server_key_t *server)
{
    selected = *server;
    auto_select = false;
    board.copied_at_ms = 0;
    lv_obj_scroll_to_y(board.body, 0, LV_ANIM_OFF);
}

static void on_row_click(lv_event_t *event)
{
    const row_t *row = lv_event_get_user_data(event);
    select_server(&row->key);
    refresh(scanner_now_ms());
}

static void on_back(lv_event_t *event)
{
    LV_UNUSED(event);
    selected.port = 0;
    refresh(scanner_now_ms());
}

static void on_filter(lv_event_t *event)
{
    filter = (filter_t)(intptr_t)lv_event_get_user_data(event);
    refresh(scanner_now_ms());
}

static void on_search(lv_event_t *event)
{
    LV_UNUSED(event);
    refresh(scanner_now_ms());
}

static void show_theme(void)
{
    const palette_t *p = dark_mode ? &dark : &light;
    set_colors(p);
    lv_label_set_text(theme_label, dark_mode ? T("Light mode", "淺色模式") : T("Dark mode", "深色模式")); /* what a click does */
    lv_chart_set_series_color(board.chart, board.cpu_series, lv_color_hex(p->accent));
    lv_chart_set_series_color(board.chart, board.gpu_series, lv_color_hex(p->second));
    lv_obj_report_style_change(NULL);
}

static void on_theme(lv_event_t *event)
{
    LV_UNUSED(event);
    dark_mode = !dark_mode;
    show_theme();
}

static void on_open(lv_event_t *event)
{
    char url[48];
    LV_UNUSED(event);
    snprintf(url, sizeof(url), "http://%s:%u/", selected.ip, (unsigned)selected.port);
    platform_open_url(url);
}

static void on_copy(lv_event_t *event)
{
    LV_UNUSED(event);
    bool ok = platform_copy_text(lv_label_get_text(board.url));
    set_text(board.copy_label, ok ? T(LV_SYMBOL_OK "  Copied", LV_SYMBOL_OK "  已複製") : T("Could not copy", "無法複製"));
    board.copied_at_ms = scanner_now_ms();
}

static void on_resize(lv_event_t *event)
{
    narrow = lv_obj_get_width(lv_event_get_target_obj(event)) < NARROW_WIDTH;
    lv_obj_set_width(sidebar.root, narrow ? LV_PCT(100) : SIDEBAR_WIDTH);
    set_hidden(board.back, !narrow);
    refresh(scanner_now_ms());
}

/* ---------- sidebar ---------- */

static void add_row(void)
{
    row_t *row = &rows[row_count++];
    row->root = box(sidebar.list, LV_FLEX_FLOW_ROW);
    lv_obj_set_size(row->root, LV_PCT(100), 60);
    lv_obj_set_clickable(row->root, true);
    lv_obj_add_style(row->root, &styles.row, 0);
    lv_obj_add_style(row->root, &styles.row_hover, LV_STATE_HOVERED);
    lv_obj_add_style(row->root, &styles.row_selected, LV_STATE_CHECKED);
    lv_obj_add_style(row->root, &styles.row_selected, LV_STATE_CHECKED | LV_STATE_HOVERED);
    lv_obj_add_event_cb(row->root, on_row_click, LV_EVENT_CLICKED, row);

    lv_obj_t *column = box(row->root, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_grow(column, 1);
    lv_obj_set_style_pad_row(column, 4, 0);
    row->name = one_line(column, &font_normal, NULL);
    lv_obj_set_width(row->name, LV_PCT(100));
    lv_obj_t *line = box(column, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(line, 6, 0);
    row->address = text(line, "", &styles.small, &styles.muted);
    row->local = text(line, T(LV_SYMBOL_BULLET " This PC", LV_SYMBOL_BULLET " 本機"), &styles.small, &styles.muted);
    row->pill = pill_create(row->root);
}

static void show_server(row_t *row, const server_t *server)
{
    char value[48];
    memcpy(row->key.ip, server->ip, sizeof(row->key.ip));
    row->key.port = server->port;
    set_text(row->name, server->hostname[0] ? server->hostname : T("(no name)", "（未命名）"));
    set_hidden(row->local, !server->is_local);
    snprintf(value, sizeof(value), "%s:%u", server->ip, (unsigned)server->port);
    set_text(row->address, value);
    pill_set(&row->pill, server->state);
    lv_obj_set_state(row->root, LV_STATE_CHECKED, key_matches(&selected, server));
    set_hidden(row->root, false);
}

static void show_empty(size_t shown)
{
    set_hidden(sidebar.empty, shown > 0);
    if (scanner->error[0]) {
        set_text(sidebar.empty_title, T("Discovery is not running", "無法搜尋伺服器"));
        set_text(sidebar.empty_hint, scanner->error);
    } else if (scanner->count == 0) {
        set_text(sidebar.empty_title, T("Looking for servers", "正在尋找伺服器"));
        set_text(sidebar.empty_hint, T("Servers on this network appear here automatically. "
                                       "If one is missing, allow incoming UDP 13305 in this PC's firewall.",
                                       "同網路的伺服器會自動顯示在這裡。如果找不到，請在這台電腦的防火牆允許 UDP 13305 傳入。"));
    } else {
        set_text(sidebar.empty_title, T("No matching servers", "沒有符合的伺服器"));
        set_text(sidebar.empty_hint, T("Change the search text or the status filter.", "請修改搜尋文字或狀態篩選。"));
    }
}

/* ---------- dashboard ---------- */

static void show_gauge(const gauge_t *gauge, double percent, const char *caption)
{
    char value[16] = "-";
    int32_t shown = percent < 0 ? 0 : percent > 100 ? 100 : (int32_t)(percent + 0.5);
    if (percent >= 0) snprintf(value, sizeof(value), "%d%%", (int)shown);
    if (lv_arc_get_value(gauge->arc) != shown) lv_arc_set_value(gauge->arc, shown);
    lv_obj_set_state(gauge->arc, LV_STATE_USER_1, shown >= HIGH_PERCENT);
    set_text(gauge->value, value);
    set_text(gauge->caption, caption);
}

static void show_number(const number_t *number, double value, int decimals, const char *caption)
{
    char shown[32] = "-";
    if (value >= 0) snprintf(shown, sizeof(shown), "%.*f", decimals, value);
    set_text(number->value, shown);
    set_text(number->caption, caption);
}

static void show_metrics(void)
{
    const performance_t *p = &info.info.performance;
    const hardware_t *h = &info.hardware;
    const char *missing = T("Not reported", "伺服器未回報");
    char caption[64];

    show_gauge(&board.cpu, p->cpu_percent, p->cpu_percent < 0 ? missing : T("Whole computer", "整台電腦"));

    double used = p->memory_gb >= 0 && h->memory_total_gb > 0 ? p->memory_gb / h->memory_total_gb * 100 : -1;
    if (used >= 0) snprintf(caption, sizeof(caption), "%.1f / %.0f GB", p->memory_gb, h->memory_total_gb);
    else if (p->memory_gb >= 0) snprintf(caption, sizeof(caption), T("%.1f GB in use", "已用 %.1f GB"), p->memory_gb);
    else snprintf(caption, sizeof(caption), "%s", missing);
    show_gauge(&board.memory, used, caption);

    if (p->vram_gb >= 0) snprintf(caption, sizeof(caption), T("%.1f GB memory in use", "記憶體已用 %.1f GB"), p->vram_gb);
    else snprintf(caption, sizeof(caption), "%s", p->gpu_percent < 0 ? missing : T("Memory not reported", "未回報記憶體"));
    show_gauge(&board.gpu, p->gpu_percent, caption);
    show_gauge(&board.npu, p->npu_percent, p->npu_percent < 0 ? missing : T("AI accelerator", "AI 加速器"));

    bool any_requests = p->requests != 0; /* both are 0 before the first request */
    double speed = any_requests && p->tokens_per_second > 0 ? p->tokens_per_second : -1;
    double first = any_requests && p->first_token_s > 0 ? p->first_token_s : -1;
    show_number(&board.speed, speed, 1, T("tokens/s, last request", "token/秒，最近一次"));
    show_number(&board.first_token, first, first < 10 ? 2 : 0, T("seconds, last request", "秒，最近一次"));
    if (p->active_requests > 0)
        snprintf(caption, sizeof(caption), T("since start, %.0f active", "啟動後累計，%.0f 個進行中"), p->active_requests);
    else snprintf(caption, sizeof(caption), "%s", T("since start", "啟動後累計"));
    show_number(&board.requests, p->requests, 0, caption);
    if (h->disk_total_gb > 0) snprintf(caption, sizeof(caption), T("GB free of %.0f GB", "GB 可用，共 %.0f GB"), h->disk_total_gb);
    else snprintf(caption, sizeof(caption), "%s", missing);
    show_number(&board.disk, h->disk_free_gb, 0, caption);

    if (charted_updates != info.updates) {
        charted_updates = info.updates;
        lv_chart_set_next_value(board.chart, board.cpu_series,
                                p->cpu_percent < 0 ? LV_CHART_POINT_NONE : (int32_t)(p->cpu_percent + 0.5));
        lv_chart_set_next_value(board.chart, board.gpu_series,
                                p->gpu_percent < 0 ? LV_CHART_POINT_NONE : (int32_t)(p->gpu_percent + 0.5));
    }
    set_hidden(board.gpu_legend, p->gpu_percent < 0);
}

/* "llm" -> "LLM", "transcription" -> "Transcription" */
static void format_term(char *out, size_t size, const char *term)
{
    static const char *const translations[][2] = {
        {"image", "圖片"},          {"transcription", "語音轉文字"}, {"tts", "語音合成"},
        {"embedding", "文字向量"},  {"reranking", "重新排序"},       {"classification", "分類"},
    };
    size_t length = strlen(term);
    for (size_t i = 0; chinese && i < sizeof(translations) / sizeof(translations[0]); i++) {
        if (strcmp(term, translations[i][0]) != 0) continue;
        snprintf(out, size, "%s", translations[i][1]);
        return;
    }
    snprintf(out, size, "%s", term);
    for (size_t i = 0; out[i] && (i == 0 || length <= 3); i++) out[i] = (char)toupper((unsigned char)out[i]);
}

static void show_models(void)
{
    size_t count = info.info.model_count;
    set_hidden(board.no_models, count > 0);
    for (size_t i = 0; i < INFO_MAX_MODELS; i++) {
        set_hidden(board.models[i].root, i >= count);
        if (i >= count) continue;
        const model_t *model = &info.info.models[i];
        char type[24], device[16], about[64];
        format_term(type, sizeof(type), model->type);
        format_term(device, sizeof(device), model->device);
        snprintf(about, sizeof(about), "%s%s%s%s", type, type[0] && device[0] ? " " LV_SYMBOL_BULLET " " : "",
                 device, model->busy ? T(" " LV_SYMBOL_BULLET " Busy", " " LV_SYMBOL_BULLET " 忙碌") : "");
        set_text(board.models[i].name, model->name[0] ? model->name : T("(no name)", "（未命名）"));
        set_text(board.models[i].about, about);
    }
    set_hidden(board.more_models, count <= INFO_MAX_MODELS);
    if (count > INFO_MAX_MODELS)
        lv_label_set_text_fmt(board.more_models, T("and %u more", "還有 %u 個"), (unsigned)(count - INFO_MAX_MODELS));
}

static void show_info(const server_t *server)
{
    if (info.state != shown_info) {
        if (info.state == INFO_NEEDS_KEY) try_saved_key();
        if (info.state == INFO_WRONG_KEY) {
            key.save_when_accepted = false;
            set_text(key.message, key.saved ? T("The server no longer accepts the saved key.", "伺服器不再接受已儲存的金鑰。")
                                            : T("The server did not accept that key.", "伺服器不接受這組金鑰。"));
        }
        if (info.state == INFO_READY && key.save_when_accepted) save_accepted_key();
    }
    bool asks_key = info.state == INFO_NEEDS_KEY || info.state == INFO_WRONG_KEY;
    bool has_data = info.updates > 0 && !asks_key;

    const char *notice = NULL;
    if (server->state == SERVER_UNREACHABLE)
        notice = T("The server is announcing itself but does not accept connections. "
                   "It may only allow local access, or a firewall may be blocking it.",
                   "收到這台伺服器的廣播，但無法連線。它可能只允許本機連線，或被防火牆擋住。");
    else if (info.state == INFO_FAILED)
        notice = T("Could not read server information. Trying again.", "無法讀取伺服器資訊，正在重試。");
    else if (!has_data && !asks_key)
        notice = T("Reading server information...", "正在讀取伺服器資訊…");
    set_hidden(board.notice, notice == NULL);
    if (notice) set_text(board.notice_text, notice);

    set_hidden(key.form, !asks_key);
    set_hidden(board.metrics, !has_data);
    if (has_data) {
        show_metrics();
        show_models();
    }
    show_key_status();
    set_text(board.processor, has_data && info.hardware.processor[0] ? info.hardware.processor : "-");
    set_text(board.os, has_data && info.hardware.os[0] ? info.hardware.os : "-");
}

static void show_board(const server_t *server, uint64_t now)
{
    char value[128];
    set_hidden(sidebar.root, narrow && server != NULL);
    set_hidden(board.root, narrow && server == NULL);
    /* the dashboard has its own space for the scrollbar */
    lv_obj_set_style_pad_right(lv_obj_get_parent(sidebar.root), narrow && server == NULL ? GAP : 0, 0);
    set_hidden(board.body, server == NULL);
    set_hidden(board.nothing, server != NULL);

    /* also forgets the API key when the server is deselected, unreachable or gone */
    bool ask = server != NULL && server->state == SERVER_REACHABLE;
    if (info_select(&info, ask ? server->ip : "", ask ? server->port : 0, ask ? server->hostname : "")) {
        reset_key_form();
        shown_info = INFO_LOADING;
        charted_updates = 0;
        lv_chart_set_all_values(board.chart, board.cpu_series, LV_CHART_POINT_NONE);
        lv_chart_set_all_values(board.chart, board.gpu_series, LV_CHART_POINT_NONE);
    }
    if (server == NULL) return;

    show_info(server);
    set_text(board.name, server->hostname[0] ? server->hostname : T("(no name)", "（未命名）"));
    pill_set(&board.pill, server->state);
    snprintf(value, sizeof(value), "%s:%u%s%s%s", server->ip, (unsigned)server->port,
             server->is_local ? T(" (this PC)", "（本機）") : "",
             info.updates > 0 ? "  " LV_SYMBOL_BULLET "  Lemonade " : "", info.updates > 0 ? info.info.version : "");
    set_text(board.subtitle, value);
    snprintf(value, sizeof(value), "http://%s:%u/v1", server->ip, (unsigned)server->port);
    set_text(board.url, value);
    format_age(value, sizeof(value), now - server->first_seen_ms);
    set_text(board.found, value);
    format_age(value, sizeof(value), now - server->last_seen_ms);
    set_text(board.seen, value);
    if (board.copied_at_ms == 0 || now - board.copied_at_ms > 2000)
        set_text(board.copy_label, T(LV_SYMBOL_COPY "  Copy API URL", LV_SYMBOL_COPY "  複製 API 網址"));
}

/* ---------- refresh ---------- */

/* Shows a server right after the start: this PC's if there is one. */
static void select_first_server(void)
{
    const server_t *first = NULL;
    for (size_t i = 0; i < scanner->count; i++) {
        const server_t *server = &scanner->servers[i];
        if (server->state != SERVER_REACHABLE) continue;
        if (first == NULL || (server->is_local && !first->is_local)) first = server;
    }
    if (first == NULL) return;
    server_key_t server;
    memcpy(server.ip, first->ip, sizeof(server.ip));
    server.port = first->port;
    select_server(&server);
}

static void refresh(uint64_t now)
{
    const char *const filter_names[] = {T("All", "全部"), T("Online", "可連線"), T("Offline", "無法連線")};
    const char *query = lv_textarea_get_text(sidebar.search);
    const server_t *selected_server = NULL;
    size_t shown = 0;
    unsigned counts[FILTER_COUNT] = {(unsigned)scanner->count, 0, 0};
    char value[48];

    if (auto_select && !narrow) select_first_server();
    for (size_t i = 0; i < scanner->count; i++) {
        const server_t *server = &scanner->servers[i];
        char address[24];
        if (server->state == SERVER_REACHABLE) counts[FILTER_REACHABLE]++;
        if (server->state == SERVER_UNREACHABLE) counts[FILTER_UNREACHABLE]++;
        if (key_matches(&selected, server)) selected_server = server;

        snprintf(address, sizeof(address), "%s:%u", server->ip, (unsigned)server->port);
        if (filter == FILTER_REACHABLE && server->state != SERVER_REACHABLE) continue;
        if (filter == FILTER_UNREACHABLE && server->state != SERVER_UNREACHABLE) continue;
        if (!contains(server->hostname, query) && !contains(address, query)) continue;
        if (shown == row_count) add_row();
        show_server(&rows[shown++], server);
    }
    for (size_t i = shown; i < row_count; i++) set_hidden(rows[i].root, true);
    show_empty(shown);
    for (int i = 0; i < FILTER_COUNT; i++) {
        snprintf(value, sizeof(value), "%s %u", filter_names[i], counts[i]);
        set_text(lv_obj_get_child(sidebar.filters[i], 0), value);
        lv_obj_set_state(sidebar.filters[i], LV_STATE_CHECKED, i == (int)filter);
    }

    if (selected_server == NULL) selected.port = 0;
    show_board(selected_server, now);
    shown_info = info.state;
    shown_revision = scanner->revision;
    shown_at_ms = now;
}

static void paste_into_focused(void)
{
    char pasted[INFO_KEY_SIZE];
    lv_obj_t *obj = lv_group_get_focused(lv_group_get_default());
    if (obj != sidebar.search && obj != key.input) return;
    if (platform_paste_text(pasted, sizeof(pasted))) lv_textarea_add_text(obj, pasted);
    keystore_wipe(pasted, sizeof(pasted));
}

static void on_timer(lv_timer_t *timer)
{
    uint64_t now = scanner_now_ms();
    LV_UNUSED(timer);
    scanner_poll(scanner, now);
    info_poll(&info, now);
    if (platform_paste_pressed()) paste_into_focused();
    if (scanner->revision != shown_revision || info.state != shown_info || now - shown_at_ms >= REFRESH_MS) refresh(now);
}

/* ---------- layout ---------- */

static void create_header(lv_obj_t *screen)
{
    lv_obj_t *bar = box(screen, LV_FLEX_FLOW_ROW);
    lv_obj_set_size(bar, LV_PCT(100), 64);
    lv_obj_add_style(bar, &styles.bar, 0);
    lv_obj_set_style_pad_column(bar, 12, 0);

    lv_obj_t *logo = lv_obj_create(bar);
    lv_obj_remove_style_all(logo);
    lv_obj_set_size(logo, 36, 36);
    lv_obj_add_style(logo, &styles.logo, 0);
    lv_obj_center(text(logo, LV_SYMBOL_WIFI, &styles.heading, NULL));

    lv_obj_t *names = box(bar, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(names, 2, 0);
    text(names, "Lemonade Manager", &styles.heading, NULL);
    lv_obj_t *status = text(names, "", &styles.small, &styles.muted);
    if (scanner->error[0]) lv_label_set_text(status, T("Not listening", "未接收廣播"));
    else lv_label_set_text_fmt(status, T("Listening on UDP %d", "正在接收 UDP %d 廣播"), SCANNER_BEACON_PORT);

    spacer(bar);
    theme_label = lv_obj_get_child(button(bar, "", on_theme, NULL), 0);
}

static void make_scrollable(lv_obj_t *obj)
{
    lv_obj_set_scrollable(obj, true);
    lv_obj_set_clickable(obj, true);
    lv_obj_set_scroll_dir(obj, LV_DIR_VER);
    lv_obj_add_style(obj, &styles.scrollbar, LV_PART_SCROLLBAR);
}

static void create_sidebar(lv_obj_t *parent)
{
    lv_obj_t *root = box(parent, LV_FLEX_FLOW_COLUMN);
    sidebar.root = root;
    lv_obj_add_style(root, &styles.card, 0);
    lv_obj_set_size(root, SIDEBAR_WIDTH, LV_PCT(100));
    lv_obj_set_style_clip_corner(root, true, 0);

    lv_obj_t *tools = box(root, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_width(tools, LV_PCT(100));
    lv_obj_add_style(tools, &styles.divider, 0);
    lv_obj_set_style_pad_all(tools, 12, 0);
    lv_obj_set_style_pad_row(tools, 10, 0);
    sidebar.search = input(tools, T("Search name or address", "搜尋名稱或位址"), 40);
    lv_obj_set_width(sidebar.search, LV_PCT(100));
    lv_obj_add_event_cb(sidebar.search, on_search, LV_EVENT_VALUE_CHANGED, NULL);
    lv_obj_t *filters = box(tools, LV_FLEX_FLOW_ROW);
    lv_obj_set_width(filters, LV_PCT(100));
    lv_obj_set_style_pad_column(filters, 6, 0);
    for (int i = 0; i < FILTER_COUNT; i++) {
        sidebar.filters[i] = button(filters, "", on_filter, (void *)(intptr_t)i);
        lv_obj_add_style(sidebar.filters[i], &styles.compact, 0);
    }

    sidebar.list = box(root, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_width(sidebar.list, LV_PCT(100));
    lv_obj_set_flex_grow(sidebar.list, 1);
    make_scrollable(sidebar.list);

    sidebar.empty = box(sidebar.list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_width(sidebar.empty, LV_PCT(100));
    lv_obj_set_style_pad_all(sidebar.empty, 20, 0);
    lv_obj_set_style_pad_row(sidebar.empty, 8, 0);
    sidebar.empty_title = text(sidebar.empty, "", &styles.heading, NULL);
    sidebar.empty_hint = text(sidebar.empty, "", &styles.muted, NULL);
    lv_obj_set_width(sidebar.empty_hint, LV_PCT(100));
}

static lv_obj_t *card(lv_obj_t *parent, const char *title)
{
    lv_obj_t *obj = box(parent, LV_FLEX_FLOW_COLUMN);
    lv_obj_add_style(obj, &styles.card, 0);
    lv_obj_set_style_pad_all(obj, 16, 0);
    lv_obj_set_style_pad_row(obj, 8, 0);
    if (title) text(obj, title, &styles.muted, NULL);
    return obj;
}

static lv_obj_t *card_row(lv_obj_t *parent)
{
    lv_obj_t *line = box(parent, LV_FLEX_FLOW_ROW);
    lv_obj_set_width(line, LV_PCT(100));
    lv_obj_set_style_pad_column(line, GAP, 0);
    return line;
}

static gauge_t create_gauge(lv_obj_t *parent, const char *title)
{
    gauge_t gauge;
    lv_obj_t *root = card(parent, title);
    lv_obj_set_flex_grow(root, 1);
    lv_obj_t *middle = box(root, LV_FLEX_FLOW_ROW);
    lv_obj_set_width(middle, LV_PCT(100));
    lv_obj_set_flex_align(middle, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_t *arc = lv_arc_create(middle);
    gauge.arc = arc;
    lv_obj_remove_style_all(arc);
    lv_obj_set_clickable(arc, false);
    lv_group_remove_obj(arc);
    lv_obj_set_size(arc, 100, 100);
    lv_arc_set_bg_angles(arc, 135, 45);
    lv_arc_set_range(arc, 0, 100);
    lv_arc_set_value(arc, 0);
    lv_obj_add_style(arc, &styles.arc_track, LV_PART_MAIN);
    lv_obj_add_style(arc, &styles.arc_fill, LV_PART_INDICATOR);
    lv_obj_add_style(arc, &styles.arc_high, LV_PART_INDICATOR | LV_STATE_USER_1);
    gauge.value = text(arc, "", &styles.gauge, NULL);
    lv_obj_center(gauge.value);
    gauge.caption = text(root, "", &styles.small, &styles.muted);
    lv_obj_set_width(gauge.caption, LV_PCT(100));
    lv_obj_set_style_text_align(gauge.caption, LV_TEXT_ALIGN_CENTER, 0);
    return gauge;
}

static number_t create_number(lv_obj_t *parent, const char *title)
{
    number_t number;
    lv_obj_t *root = card(parent, title);
    lv_obj_set_flex_grow(root, 1);
    lv_obj_set_style_pad_row(root, 4, 0);
    number.value = text(root, "", &styles.number, NULL);
    number.caption = one_line(root, &font_small, &styles.muted);
    lv_obj_add_style(number.caption, &styles.small, 0);
    lv_obj_set_width(number.caption, LV_PCT(100));
    return number;
}

static lv_obj_t *legend(lv_obj_t *parent, const char *name, lv_style_t *color)
{
    lv_obj_t *item = box(parent, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(item, 6, 0);
    lv_obj_t *mark = box(item, LV_FLEX_FLOW_ROW);
    lv_obj_set_size(mark, 12, 3);
    lv_obj_add_style(mark, color, 0);
    text(item, name, &styles.small, &styles.muted);
    return item;
}

static void create_chart(lv_obj_t *parent)
{
    lv_obj_t *root = card(parent, NULL);
    lv_obj_set_flex_grow(root, 3);
    lv_obj_set_height(root, LV_PCT(100));
    lv_obj_t *top = box(root, LV_FLEX_FLOW_ROW);
    lv_obj_set_width(top, LV_PCT(100));
    lv_obj_set_style_pad_column(top, 14, 0);
    text(top, T("Usage, last 2 minutes", "使用率（最近 2 分鐘）"), &styles.muted, NULL);
    spacer(top);
    legend(top, "CPU", &styles.legend_cpu);
    board.gpu_legend = legend(top, "GPU", &styles.legend_gpu);

    lv_obj_t *line = box(root, LV_FLEX_FLOW_ROW);
    lv_obj_set_width(line, LV_PCT(100));
    lv_obj_set_flex_grow(line, 1);
    lv_obj_set_style_pad_column(line, 8, 0);
    lv_obj_t *axis = box(line, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_height(axis, LV_PCT(100));
    lv_obj_set_flex_align(axis, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
    text(axis, "100%", &styles.small, &styles.muted);
    text(axis, "50%", &styles.small, &styles.muted);
    text(axis, "0%", &styles.small, &styles.muted);

    lv_obj_t *chart = lv_chart_create(line);
    board.chart = chart;
    lv_obj_remove_style_all(chart);
    lv_obj_set_clickable(chart, false);
    lv_obj_set_height(chart, LV_PCT(100));
    lv_obj_set_flex_grow(chart, 1);
    lv_obj_add_style(chart, &styles.chart, LV_PART_MAIN);
    lv_obj_add_style(chart, &styles.chart_line, LV_PART_ITEMS);
    lv_chart_set_type(chart, LV_CHART_TYPE_LINE);
    lv_chart_set_update_mode(chart, LV_CHART_UPDATE_MODE_SHIFT);
    lv_chart_set_point_count(chart, CHART_POINTS);
    lv_chart_set_axis_range(chart, LV_CHART_AXIS_PRIMARY_Y, 0, 100);
    lv_chart_set_div_line_count(chart, 3, 0);
    board.gpu_series = lv_chart_add_series(chart, lv_color_black(), LV_CHART_AXIS_PRIMARY_Y);
    board.cpu_series = lv_chart_add_series(chart, lv_color_black(), LV_CHART_AXIS_PRIMARY_Y);
}

static void create_models(lv_obj_t *parent)
{
    lv_obj_t *root = card(parent, T("Loaded models", "已載入的模型"));
    lv_obj_set_flex_grow(root, 2);
    lv_obj_set_height(root, LV_PCT(100));
    lv_obj_set_style_pad_right(root, 6, 0);
    lv_obj_t *list = box(root, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_width(list, LV_PCT(100));
    lv_obj_set_flex_grow(list, 1);
    lv_obj_set_style_pad_row(list, 10, 0);
    lv_obj_set_style_pad_right(list, 12, 0);
    make_scrollable(list);
    board.no_models = text(list, T("No models loaded", "沒有載入模型"), NULL, NULL);
    for (size_t i = 0; i < INFO_MAX_MODELS; i++) {
        lv_obj_t *item = box(list, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_width(item, LV_PCT(100));
        lv_obj_set_style_pad_row(item, 2, 0);
        board.models[i].root = item;
        board.models[i].name = text(item, "", NULL, NULL);
        lv_obj_set_width(board.models[i].name, LV_PCT(100));
        board.models[i].about = text(item, "", &styles.small, &styles.muted);
    }
    board.more_models = text(list, "", &styles.small, &styles.muted);
}

static void create_metrics(lv_obj_t *parent)
{
    lv_obj_t *root = box(parent, LV_FLEX_FLOW_COLUMN);
    board.metrics = root;
    lv_obj_set_width(root, LV_PCT(100));
    lv_obj_set_style_pad_row(root, GAP, 0);

    lv_obj_t *line = card_row(root);
    board.cpu = create_gauge(line, "CPU");
    board.memory = create_gauge(line, T("Memory", "記憶體"));
    board.gpu = create_gauge(line, "GPU");
    board.npu = create_gauge(line, "NPU");

    line = card_row(root);
    board.speed = create_number(line, T("Speed", "生成速度"));
    board.first_token = create_number(line, T("First token", "首字延遲"));
    board.requests = create_number(line, T("Requests", "請求數"));
    board.disk = create_number(line, T("Model disk", "模型硬碟"));

    line = card_row(root);
    lv_obj_set_height(line, 190);
    create_chart(line);
    create_models(line);
}

static void create_key_form(lv_obj_t *parent)
{
    lv_obj_t *form = card(parent, NULL);
    key.form = form;
    lv_obj_set_width(form, LV_PCT(100));
    lv_obj_set_style_pad_row(form, 12, 0);
    key.message = text(form, "", &styles.heading, NULL);
    lv_obj_set_width(key.message, LV_PCT(100));

    lv_obj_t *line = box(form, LV_FLEX_FLOW_ROW);
    lv_obj_set_width(line, LV_PCT(100));
    lv_obj_set_style_pad_column(line, 8, 0);
    key.input = input(line, T("API key", "API 金鑰"), INFO_KEY_SIZE - 1);
    lv_obj_set_flex_grow(key.input, 1);
    lv_textarea_set_password_mode(key.input, true);
    lv_textarea_set_password_show_time(key.input, 0);
    lv_obj_add_event_cb(key.input, on_connect, LV_EVENT_READY, NULL); /* Enter */
    button(line, T(LV_SYMBOL_PASTE "  Paste", LV_SYMBOL_PASTE "  貼上"), on_paste, NULL);
    make_primary(button(line, T("Connect", "連線"), on_connect, NULL));

    key.remember = lv_checkbox_create(form);
    lv_obj_remove_style_all(key.remember);
    lv_checkbox_set_text(key.remember, KEY_REMEMBER);
    lv_obj_set_style_pad_column(key.remember, 8, 0);
    lv_obj_add_style(key.remember, &styles.check, LV_PART_INDICATOR);
    lv_obj_add_style(key.remember, &styles.check_on, LV_PART_INDICATOR | LV_STATE_CHECKED);
    lv_obj_add_style(key.remember, &styles.focus, LV_STATE_FOCUS_KEY);
    lv_obj_set_hidden(key.remember, !keystore_available());

    lv_obj_t *note = text(form, T("Check the address first: other devices can copy a server's name. The key is sent unencrypted.",
                                  "請先確認位址，因為其他裝置可以冒用伺服器名稱。金鑰會以未加密方式傳送。"),
                          &styles.small, &styles.muted);
    lv_obj_set_width(note, LV_PCT(100));
}

static lv_obj_t *detail(lv_obj_t *parent, const char *name)
{
    lv_obj_t *group = box(parent, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_grow(group, 1);
    lv_obj_set_style_pad_row(group, 4, 0);
    text(group, name, &styles.small, &styles.muted);
    lv_obj_t *value = text(group, "", NULL, NULL);
    lv_obj_set_width(value, LV_PCT(100));
    return value;
}

static lv_obj_t *detail_row(lv_obj_t *parent)
{
    lv_obj_t *line = card_row(parent);
    lv_obj_set_flex_align(line, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    return line;
}

static void create_server_card(lv_obj_t *parent)
{
    lv_obj_t *root = card(parent, T("Server", "伺服器資訊"));
    lv_obj_set_width(root, LV_PCT(100));
    lv_obj_set_style_pad_row(root, 14, 0);
    lv_obj_t *line = detail_row(root);
    board.processor = detail(line, T("Processor", "處理器"));
    board.os = detail(line, T("Operating system", "作業系統"));
    board.url = detail(line, T("API base URL", "API 網址"));

    line = detail_row(root);
    lv_obj_t *key_cell = box(line, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_grow(key_cell, 1);
    lv_obj_set_style_pad_column(key_cell, 8, 0);
    key.status = detail(key_cell, T("API key", "API 金鑰"));
    key.clear = button(key_cell, T("Clear", "清除"), on_clear_key, NULL);
    lv_obj_add_style(key.clear, &styles.compact, 0);
    board.found = detail(line, T("First seen", "首次發現"));
    board.seen = detail(line, T("Last seen", "最後出現"));
}

static void create_board(lv_obj_t *parent)
{
    lv_obj_t *root = box(parent, LV_FLEX_FLOW_COLUMN);
    board.root = root;
    lv_obj_set_height(root, LV_PCT(100));
    lv_obj_set_flex_grow(root, 1);

    board.nothing = text(root, T("Select a server to see its dashboard", "選擇一台伺服器來查看儀表板"), &styles.muted, NULL);
    lv_obj_set_ignore_layout(board.nothing, true);
    lv_obj_center(board.nothing);

    lv_obj_t *body = box(root, LV_FLEX_FLOW_COLUMN);
    board.body = body;
    lv_obj_set_size(body, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_pad_row(body, GAP, 0);
    lv_obj_set_style_pad_right(body, GAP, 0); /* room for the scrollbar */
    make_scrollable(body);

    lv_obj_t *top = box(body, LV_FLEX_FLOW_ROW);
    lv_obj_set_width(top, LV_PCT(100));
    lv_obj_set_style_pad_column(top, 8, 0);
    board.back = button(top, LV_SYMBOL_LEFT, on_back, NULL);
    lv_obj_t *names = box(top, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_grow(names, 1);
    lv_obj_set_style_pad_row(names, 4, 0);
    lv_obj_t *line = box(names, LV_FLEX_FLOW_ROW);
    lv_obj_set_width(line, LV_PCT(100));
    lv_obj_set_style_pad_column(line, 10, 0);
    board.name = one_line(line, &font_heading, NULL);
    lv_obj_add_style(board.name, &styles.heading, 0);
    lv_obj_set_style_max_width(board.name, LV_PCT(70), 0);
    board.pill = pill_create(line);
    board.subtitle = text(names, "", &styles.small, &styles.muted);
    board.copy_label = lv_obj_get_child(button(top, "", on_copy, NULL), 0);
    make_primary(button(top, T("Open web app", "開啟網頁介面"), on_open, NULL));

    board.notice = card(body, NULL);
    lv_obj_set_width(board.notice, LV_PCT(100));
    board.notice_text = text(board.notice, "", NULL, NULL);
    lv_obj_set_width(board.notice_text, LV_PCT(100));
    create_key_form(body);
    create_metrics(body);
    create_server_card(body);
}

void ui_create(scanner_t *source)
{
    lv_obj_t *screen = lv_screen_active();
    scanner = source;
    info_init(&info);
    create_fonts();
    create_styles();

    lv_obj_remove_style_all(screen);
    lv_obj_add_style(screen, &styles.screen, 0);
    lv_obj_set_flex_flow(screen, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scrollable(screen, false);
    create_header(screen);

    lv_obj_t *content = box(screen, LV_FLEX_FLOW_ROW);
    lv_obj_set_width(content, LV_PCT(100));
    lv_obj_set_flex_grow(content, 1);
    lv_obj_set_style_pad_all(content, GAP, 0);
    lv_obj_set_style_pad_right(content, 0, 0);
    lv_obj_set_style_pad_column(content, GAP, 0);
    create_sidebar(content);
    create_board(content);
    show_theme();

    lv_obj_add_event_cb(content, on_resize, LV_EVENT_SIZE_CHANGED, NULL);
    lv_obj_set_hidden(board.back, true);
    refresh(scanner_now_ms());
    lv_timer_create(on_timer, POLL_MS, NULL);
}
