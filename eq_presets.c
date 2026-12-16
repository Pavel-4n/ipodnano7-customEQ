#include "hb_sdk.h"
#include "hb_prefs.h"
#include "lvgl/lvgl.h"
#include <stdint.h>
#include <stdbool.h>

#define NUM_PRESETS 23
typedef struct { const char *name; int id; } preset_t;
static const preset_t s_presets[NUM_PRESETS] = {
    {"Off", 0},            {"Acoustic", 100},     {"Bass Booster", 101},
    {"Bass Reducer", 102}, {"Classical", 103},    {"Dance", 104},
    {"Deep", 105},         {"Electronic", 106},   {"Flat", 107},
    {"Hip Hop", 108},      {"Jazz", 109},         {"Latin", 110},
    {"Loudness", 111},     {"Lounge", 112},       {"Piano", 113},
    {"Pop", 114},          {"R&B", 115},          {"Rock", 116},
    {"Small Speakers", 117}, {"Spoken Word", 118}, {"Treble Booster", 119},
    {"Treble Reducer", 120}, {"Vocal Booster", 121}
};

static lv_obj_t *s_status;
static lv_obj_t *s_btn[NUM_PRESETS];

/* Re-read the OS setting and highlight the matching button */
static void refresh(void) {
    int cur = hb_settings_get_int("Playback.EQ", 0);
    const char *nm = "Unknown";
    for (int i = 0; i < NUM_PRESETS; i++) {
        bool on = (s_presets[i].id == cur);
        if (on) nm = s_presets[i].name;
        lv_obj_set_style_bg_color(s_btn[i],
            lv_color_hex(on ? 0x2a9d8f : 0x4a5060), 0);
    }
    lv_label_set_text_fmt(s_status, "EQ: %s (%d)", nm, cur);
}

static void on_pick(lv_event_t *e) {
    int idx = (int)(intptr_t)lv_event_get_user_data(e);
    hb_settings_set_int("Playback.EQ", s_presets[idx].id);
    refresh();
}

static void on_timer(lv_timer_t *t) {
    (void)t;
    refresh();   /* picks up changes made in the Settings app */
}

HB_APP_ENTRY(payload_entry) {
    lv_obj_t *scr = lv_screen_active();
    lv_obj_set_style_bg_color(scr, lv_color_hex(0x0a0a0f), 0);

    s_status = lv_label_create(scr);
    lv_obj_set_style_text_color(s_status, lv_color_hex(0xffffff), 0);
    lv_obj_align(s_status, LV_ALIGN_TOP_MID, 0, 8);
    lv_label_set_text(s_status, "EQ Presets");

    /* scrollable list area */
    lv_obj_t *box = lv_obj_create(scr);
    lv_obj_set_size(box, 232, 384);
    lv_obj_set_pos(box, 4, 34);
    lv_obj_set_style_bg_opa(box, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(box, 0, 0);
    lv_obj_set_style_pad_all(box, 0, 0);

    for (int i = 0; i < NUM_PRESETS; i++) {
        s_btn[i] = lv_button_create(box);
        lv_obj_set_size(s_btn[i], 212, 32);
        lv_obj_set_pos(s_btn[i], 4, i * 38);
        lv_obj_add_event_cb(s_btn[i], on_pick, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        lv_obj_t *l = lv_label_create(s_btn[i]);
        lv_label_set_text(l, s_presets[i].name);
        lv_obj_center(l);
    }

    refresh();
    lv_timer_create(on_timer, 500, NULL);
}
