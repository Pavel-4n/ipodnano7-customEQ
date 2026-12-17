#include "hb_sdk.h"
#include "hb_prefs.h"
#include "lvgl/lvgl.h"
#include <stdint.h>
#include <stdbool.h>
#include <string.h>

/* EQModule2 layout (decoded from live dumps):
   eq+0x00/+0x08 vtable 0x087e8d28, eq+0x4c sample rate (float),
   eq+0x20 / +0x24 = Left / Right arrays of 204-byte filter nodes.
   node: +0x1c sr(float) +0x22 u16 type (7 = peaking) +0x24 freq +0x28 Q
         +0x2c gain dB (float) +0x60 b0 b1 b2 a1 a2 (all stored /2) */
#define EQMOD_VTBL  0x087e8d28u
#define HEAP_LO     0x08800000u
#define HEAP_HI     0x0bf00000u
#define NODE_SZ     204u
#define N_NODES     10
#define FIRST_BAND  0
#define N_PRESETS   23
#define N_BANDS     5
#define BAND_Q      0.9f
#define CFG_DIR     "/Data/EQPresets"
#define CFG_PATH    "/Data/EQPresets/custom.bin"
#define CFG_MAGIC   0x45513542u

typedef struct { const char *name; int id; } preset_t;
static const preset_t s_pre[N_PRESETS] = {
    {"Off",0},{"Acoustic",100},{"Bass Booster",101},{"Bass Reducer",102},
    {"Classical",103},{"Dance",104},{"Deep",105},{"Electronic",106},
    {"Flat",107},{"Hip Hop",108},{"Jazz",109},{"Latin",110},
    {"Loudness",111},{"Lounge",112},{"Piano",113},{"Pop",114},
    {"R&B",115},{"Rock",116},{"Small Speakers",117},{"Spoken Word",118},
    {"Treble Booster",119},{"Treble Reducer",120},{"Vocal Booster",121}
};
static const char *s_bname[N_BANDS] = {"60Hz","230Hz","910Hz","3.6k","14k"};
static const float s_fc[N_BANDS] = {60.0f, 230.0f, 910.0f, 3600.0f, 14000.0f};

static int8_t s_db[N_BANDS];
static bool s_custom, s_applied, s_scan_failed, s_wait_shown;
static int s_exp_eq = -1;
static int s_last_band = 0;
#define MAX_EQ 4
static uint8_t *s_eqs[MAX_EQ];
static int s_neq, s_live;
static bool s_force_scan;
static int s_raw;
static uint32_t s_rawaddr[12];
static lv_obj_t *s_stat, *s_vpre, *s_vcust, *s_bcust;
static lv_obj_t *s_btn[N_PRESETS], *s_vlbl[N_BANDS], *s_sld[N_BANDS];

static uint32_t rd32(const void *p) { return *(volatile const uint32_t *)p; }
static void wr32(void *p, uint32_t v) { *(volatile uint32_t *)p = v; }
static float rdf(const void *p) { union { uint32_t u; float f; } x; x.u = rd32(p); return x.f; }
static void wrf(void *p, float f) { union { uint32_t u; float f; } x; x.f = f; wr32(p, x.u); }
static uint32_t f2bits(float f) { union { uint32_t u; float f; } x; x.f = f; return x.u; }
static bool sr_ok(float sr) { return sr > 7999.0f && sr < 96001.0f; }

static void save_cfg(void) {
    uint8_t buf[10];
    uint32_t m = CFG_MAGIC;
    memcpy(buf, &m, 4);
    memcpy(buf + 4, s_db, N_BANDS);
    buf[9] = 0;
    hb_fs_mkdir("/Data");
    hb_fs_mkdir(CFG_DIR);
    hb_fs_write(CFG_PATH, buf, sizeof(buf));
}

static void load_cfg(void) {
    uint8_t buf[10];
    uint32_t m = 0;
    if (hb_fs_read(CFG_PATH, buf, sizeof(buf)) == sizeof(buf)) {
        memcpy(&m, buf, 4);
        if (m == CFG_MAGIC) {
            memcpy(s_db, buf + 4, N_BANDS);
for (int i = 0; i < N_BANDS; i++) {
                if (s_db[i] < -12) s_db[i] = -12;
                if (s_db[i] > 12) s_db[i] = 12;
            }
        }
    }
}

/* ---------- float math (soft-float safe, no libm) ---------- */
static float f_sin(float x) {            /* valid for |x| <= pi/2 */
    float x2 = x * x;
    return x * (1.0f + x2 * (-0.16666667f + x2 * (0.0083333333f + x2 * (-0.00019841270f
           + x2 * (2.7557319e-6f + x2 * (-2.5052108e-8f))))));
}

static float f_exp2(float z) {           /* valid for small |z| */
    int k = (int)(z + (z >= 0.0f ? 0.5f : -0.5f));
    float u = (z - (float)k) * 0.69314718f;
    float e = 1.0f + u * (1.0f + u * (0.5f + u * (0.16666667f + u * (0.041666668f
              + u * (0.0083333333f + u * 0.0013888889f)))));
    union { uint32_t u; float f; } p2;
    p2.u = (uint32_t)(k + 127) << 23;
    return p2.f * e;
}

/* RBJ peaking biquad; the OS stores every coefficient divided by 2 */
static void biquad_peak(float *o, float sr, float f0, float q, float db) {
    float z = db * 0.08304820f;          /* log2(10)/40 */
    float A = f_exp2(z), Ai = f_exp2(-z);
    float w = 6.28318531f * f0 / sr;
    float s = (w > 1.57079633f) ? f_sin(3.14159265f - w) : f_sin(w);
    float c = f_sin(1.57079633f - w);
    float al = s / (2.0f * q);
    float ai0 = 1.0f / (1.0f + al * Ai);
    float b1 = -2.0f * c * ai0;
    o[0] = 0.5f * (1.0f + al * A) * ai0;
    o[1] = 0.5f * b1;
    o[2] = 0.5f * (1.0f - al * A) * ai0;
    o[3] = 0.5f * b1;
    o[4] = 0.5f * (1.0f - al * Ai) * ai0;
}

/* ---------- locating and validating the live EQ object ---------- */
static bool node_ok(const uint8_t *n);

/* The preset EQ is the module named "EQ Playback" (name string at +0x3c).
   +0x04 = integer sample rate, +0x20/+0x24 = Left/Right arrays of 204-byte filter nodes. */
static bool eq_valid(uint8_t *eq) {
    if (rd32(eq) != EQMOD_VTBL) return false;
    uint32_t sr = rd32(eq + 4);
    if (sr < 8000u || sr > 96000u) return false;
    if (rd32(eq + 0x3c) != 0x50205145u || rd32(eq + 0x40) != 0x6279616cu ||
        rd32(eq + 0x44) != 0x006b6361u) return false;
    uint32_t l = rd32(eq + 0x20), r = rd32(eq + 0x24);
    if ((l & 3u) || (r & 3u)) return false;
    if (l < HEAP_LO || l > HEAP_HI - 0x1000u) return false;
    if (r < HEAP_LO || r > HEAP_HI - 0x1000u) return false;
    return node_ok((const uint8_t *)(uintptr_t)l) && node_ok((const uint8_t *)(uintptr_t)r);
}

static int find_eqs(int mode) {
    int n = 0;
    for (int i = 0; i < s_neq; i++)
        if (eq_valid(s_eqs[i])) s_eqs[n++] = s_eqs[i];
    s_neq = n;
    if (mode == 0 || (mode == 1 && n > 0)) return n;
    s_neq = 0;
    s_raw = 0; s_rawaddr[0] = 0; s_rawaddr[1] = 0;
    for (uintptr_t a = HEAP_LO; a < HEAP_HI; a += 4) {
        if (*(volatile uint32_t *)a == EQMOD_VTBL) {
            if (s_raw < 12) s_rawaddr[s_raw] = (uint32_t)a;
            s_raw++;
            if (s_neq < MAX_EQ && eq_valid((uint8_t *)a)) s_eqs[s_neq++] = (uint8_t *)a;
        }
    }
    return s_neq;
}

static bool node_ok(const uint8_t *n) {
    if (!sr_ok(rdf(n + 0x1c))) return false;
    return *(volatile const uint8_t *)(n + 0x22) <= 12;
}

/* The OS keeps a float copy of the coefficients (+0x60) and an integer Q25 copy
   (+0x98..+0xa8) plus -a1,-a2,b1 at +0xc0..+0xc8 that the audio code uses. */
static int32_t to_q25(float c) {
    int32_t q = (int32_t)(c * 33554432.0f);
    if (q > 0) q -= 1; else if (q < 0) q += 1;
    return q;
}

static void put_node(uint8_t *n, uint16_t type, float f, float q, float g, const float *co) {
    int32_t qi[5];
    for (int i = 0; i < 5; i++) qi[i] = to_q25(co[i]);
    *(volatile uint8_t *)(n + 0x20) = (type != 0) ? 1 : 0;
    *(volatile uint8_t *)(n + 0x21) = (type != 0) ? 1 : 0;
    *(volatile uint8_t *)(n + 0x3c) = (type != 0) ? 1 : 0;
    *(volatile uint8_t *)(n + 0x22) = (uint8_t)type;
    wrf(n + 0x24, f);
    wrf(n + 0x28, q);
    wrf(n + 0x2c, g);
    for (int i = 0; i < 5; i++) wrf(n + 0x60 + 4 * i, co[i]);
    for (int i = 0; i < 5; i++) wr32(n + 0x98 + 4 * i, (uint32_t)qi[i]);
    wr32(n + 0xc0, (uint32_t)(-qi[3]));
    wr32(n + 0xc4, (uint32_t)(-qi[4]));
    wr32(n + 0xc8, (uint32_t)qi[1]);
}

static bool eq_live(uint8_t *eq) {      /* filter state non-zero => audio is flowing through it */
    uint8_t *l = (uint8_t *)(uintptr_t)rd32(eq + 0x20);
    uint32_t acc = 0;
    for (int i = 0; i < 7; i++) acc |= rd32(l + 0x74 + 4 * i);
    return acc != 0;
}

/* 0 = ok, 1 = no EQ object, 2 = unexpected layout (nothing written) */
static int apply_custom(bool allow_scan) {
    int mode = s_force_scan ? 2 : (allow_scan ? 1 : 0);
    s_force_scan = false;
    int n = find_eqs(mode);
    if (n == 0) return 1;
    for (int e = 0; e < n; e++) {
        for (int c = 0; c < 2; c++) {
            uint8_t *ch = (uint8_t *)(uintptr_t)rd32(s_eqs[e] + 0x20 + 4 * c);
            for (int k = 0; k < N_NODES; k++)
                if (!node_ok(ch + k * NODE_SZ)) return 2;
        }
    }
    const float pass[5] = { 0.5f, 0.0f, 0.0f, 0.0f, 0.0f };
    s_live = 0;
    for (int e = 0; e < n; e++) {
        if (eq_live(s_eqs[e])) s_live++;
        for (int c = 0; c < 2; c++) {
            uint8_t *ch = (uint8_t *)(uintptr_t)rd32(s_eqs[e] + 0x20 + 4 * c);
            float sr = rdf(ch + 0x1c);
            int use_idx = (s_last_band >= 0 && s_last_band < N_BANDS) ? s_last_band : 0;
            {
                float co[5];
                biquad_peak(co, sr, s_fc[use_idx], BAND_Q, (float)s_db[use_idx]);
                put_node(ch + FIRST_BAND * NODE_SZ, 7, s_fc[use_idx], BAND_Q, (float)s_db[use_idx], co);
            }
            for (int k = FIRST_BAND + N_BANDS; k < N_NODES; k++)
                put_node(ch + k * NODE_SZ, 0, 0.0f, 0.0f, 0.0f, pass);
        }
    }
    s_applied = true;
    return 0;
}

/* ---------- UI ---------- */
static void report(int r) {
    if (r == 0) {
        s_wait_shown = false;
        lv_label_set_text_fmt(s_stat, "OK n=%d live=%d", s_neq, s_live);
    } else if (r == 1) {
        s_scan_failed = true;
        lv_label_set_text_fmt(s_stat, "raw=%d %x %x", s_raw, (unsigned)s_rawaddr[0], (unsigned)s_rawaddr[1]);
    } else {
        lv_label_set_text(s_stat, "Layout unexpected: not applied");
    }
}

static void set_view(bool cust) {
    if (cust) { lv_obj_add_flag(s_vpre, LV_OBJ_FLAG_HIDDEN); lv_obj_clear_flag(s_vcust, LV_OBJ_FLAG_HIDDEN); }
    else { lv_obj_add_flag(s_vcust, LV_OBJ_FLAG_HIDDEN); lv_obj_clear_flag(s_vpre, LV_OBJ_FLAG_HIDDEN); }
}

static void refresh_presets(void) {
    int cur = hb_settings_get_int("Playback.EQ", 0);
    if (s_applied && s_exp_eq >= 0 && cur != s_exp_eq) s_applied = false;
    const char *nm = "Unknown";
    for (int i = 0; i < N_PRESETS; i++) {
        bool m = (s_pre[i].id == cur);
        if (m) nm = s_pre[i].name;
        lv_obj_set_style_bg_color(s_btn[i], lv_color_hex((!s_applied && m) ? 0x2a9d8f : 0x4a5060), 0);
    }
    lv_obj_set_style_bg_color(s_bcust, lv_color_hex(s_applied ? 0x2a9d8f : 0x3b4252), 0);
    if (s_applied) lv_label_set_text(s_stat, "Custom EQ active");
    else lv_label_set_text_fmt(s_stat, "EQ: %s (%d)", nm, cur);
}

static void ensure_dsp(void) {
    int cur = hb_settings_get_int("Playback.EQ", 0);
    if (cur == 0) { cur = 107; hb_settings_set_int("Playback.EQ", cur); }
    s_exp_eq = cur;
}

static void on_cust(lv_event_t *e) {
    (void)e;
    ensure_dsp();
    s_custom = true;
    s_scan_failed = false;
    set_view(true);
    report(apply_custom(true));
}

static void on_back(lv_event_t *e) {
    (void)e;
    save_cfg();
    s_custom = false;
    set_view(false);
    refresh_presets();
}

static void on_pick(lv_event_t *e) {
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    if (s_applied) { hb_settings_set_int("Playback.EQ", 0); s_applied = false; }
    s_custom = false;
    s_exp_eq = -1;
    hb_settings_set_int("Playback.EQ", s_pre[i].id);
    refresh_presets();
}

static void on_sld(lv_event_t *e) {
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    s_last_band = i;
    s_db[i] = (int8_t)lv_slider_get_value(lv_event_get_target(e));
    lv_label_set_text_fmt(s_vlbl[i], "%+d", (int)s_db[i]);
    report(apply_custom(!s_scan_failed));
    save_cfg();
}

static void on_sld_release(lv_event_t *e) { (void)e; save_cfg(); }

static void update_vlbl(int i) {
    int v = s_db[i];
    if (v > 0) {
        update_vlbl(i);
        lv_obj_set_style_text_color(s_vlbl[i], lv_color_hex(0x2a9d8f), 0);
    } else if (v < 0) {
        update_vlbl(i);
        lv_obj_set_style_text_color(s_vlbl[i], lv_color_hex(0xe76f51), 0);
    } else {
        lv_label_set_text(s_vlbl[i], "0");
        lv_obj_set_style_text_color(s_vlbl[i], lv_color_hex(0x9aa5b1), 0);
    }
}

static void on_flat(lv_event_t *e) {
    (void)e;
    for (int i = 0; i < N_BANDS; i++) {
        s_db[i] = 0;
        lv_slider_set_value(s_sld[i], 0, LV_ANIM_OFF);
        update_vlbl(i);
    }
    save_cfg();
    report(apply_custom(!s_scan_failed));
}

static void on_rescan(lv_event_t *e) {
    (void)e;
    s_scan_failed = false;
    s_force_scan = true;
    report(apply_custom(true));
}

/* read-only: save up to two EQModule2 objects + their Left node arrays */
static void on_dump(lv_event_t *e) {
    (void)e;
    int n = find_eqs(2);
    if (n == 0) {
        if (s_raw > 0) {
            uint32_t hdr[2], adr[12], rl[25];
            void *rp[25];
            int m = 0;
            int cnt = s_raw < 12 ? s_raw : 12;
            hdr[0] = 0x31574152u; hdr[1] = (uint32_t)cnt;
            rp[m] = hdr; rl[m++] = 8;
            for (int i = 0; i < cnt; i++) {
                adr[i] = s_rawaddr[i];
                rp[m] = &adr[i]; rl[m++] = 4;
                rp[m] = (void *)(uintptr_t)s_rawaddr[i]; rl[m++] = 0x100;
            }
            hb_fs_mkdir("/Data");
            hb_fs_mkdir(CFG_DIR);
            bool ok2 = hb_fs_write_parts("/Data/EQPresets/raw.bin", rp, rl, m);
            lv_label_set_text_fmt(s_stat, "Raw %s n=%d", ok2 ? "OK" : "FAIL", cnt);
        } else {
            lv_label_set_text(s_stat, "Dump: no EQModule2");
        }
        return;
    }
    int id = hb_settings_get_int("Playback.EQ", 0);
    char path[48] = "/Data/EQPresets/dump_000.bin";
    path[21] = '0' + (id / 100) % 10;
    path[22] = '0' + (id / 10) % 10;
    path[23] = '0' + id % 10;
    void *ptrs[4];
    uint32_t lens[4];
    int np = 0;
    for (int i = 0; i < n && i < 2; i++) {
        ptrs[np] = s_eqs[i]; lens[np++] = 0x100;
        ptrs[np] = (void *)(uintptr_t)rd32(s_eqs[i] + 0x20); lens[np++] = 0x1000;
    }
    hb_fs_mkdir("/Data");
    hb_fs_mkdir(CFG_DIR);
    bool ok = hb_fs_write_parts(path, ptrs, lens, np);
    lv_label_set_text_fmt(s_stat, "Dump %s id %d n=%d", ok ? "OK" : "FAIL", id, n);
}

/* while Custom is open: re-apply if the OS rebuilt the filters (new track, etc.) */
static void custom_tick(void) {
    int n = find_eqs(0);
    if (n == 0) {
        if (!s_wait_shown) { lv_label_set_text(s_stat, "Waiting for EQ (play a song)"); s_wait_shown = true; }
        return;
    }
    s_wait_shown = false;
    for (int i = 0; i < n; i++) {
        uint8_t *n1 = (uint8_t *)(uintptr_t)rd32(s_eqs[i] + 0x20) + FIRST_BAND * NODE_SZ;
        if (!node_ok(n1)) continue;
        if (rd32(n1 + 0x24) != f2bits(s_fc[0])) { report(apply_custom(false)); return; }
    }
}

static void on_tmr(lv_timer_t *t) {
    (void)t;
    int cur = hb_settings_get_int("Playback.EQ", 0);
    if (s_custom) {
        if (s_exp_eq >= 0 && cur != s_exp_eq) {
            s_custom = false; s_applied = false;
            set_view(false); refresh_presets();
            return;
        }
        custom_tick();
    } else {
        refresh_presets();
    }
}

static lv_obj_t *mk_box(lv_obj_t *p, int w, int h, int x, int y) {
    lv_obj_t *o = lv_obj_create(p);
    lv_obj_set_size(o, w, h); lv_obj_set_pos(o, x, y);
    lv_obj_set_style_bg_opa(o, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(o, 0, 0); lv_obj_set_style_pad_all(o, 0, 0);
    return o;
}

static lv_obj_t *mk_btn(lv_obj_t *p, int w, int h, int x, int y, const char *txt, lv_event_cb_t cb, void *ud) {
    lv_obj_t *b = lv_button_create(p);
    lv_obj_set_size(b, w, h); lv_obj_set_pos(b, x, y);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, ud);
    lv_obj_t *l = lv_label_create(b); lv_label_set_text(l, txt); lv_obj_center(l);
    return b;
}

HB_APP_ENTRY(payload_entry) {
    load_cfg();
    lv_obj_t *scr = lv_screen_active();
    lv_obj_set_style_bg_color(scr, lv_color_hex(0x0a0a0f), 0);

    s_stat = lv_label_create(scr); lv_obj_add_flag(s_stat, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_style_text_color(s_stat, lv_color_hex(0xffffff), 0);
    lv_obj_align(s_stat, LV_ALIGN_TOP_MID, 0, 8);

    s_vpre = mk_box(scr, 232, 384, 4, 34);
    s_bcust = mk_btn(s_vpre, 212, 34, 4, 0, "Custom (5-Band)", on_cust, NULL);
    for (int i = 0; i < N_PRESETS; i++)
        s_btn[i] = mk_btn(s_vpre, 212, 32, 4, (i + 1) * 38, s_pre[i].name, on_pick, (void *)(intptr_t)i);

    s_vcust = mk_box(scr, 240, 390, 0, 34);
lv_obj_clear_flag(s_vcust, LV_OBJ_FLAG_SCROLLABLE);
    for (int i = 0; i < N_BANDS; i++) {
        int x = 14 + i * 44;
        s_vlbl[i] = lv_label_create(s_vcust);
        lv_obj_set_style_text_color(s_vlbl[i], lv_color_hex(0x2a9d8f), 0);
        lv_obj_set_pos(s_vlbl[i], x, 2);
        lv_label_set_text_fmt(s_vlbl[i], "%+d", (int)s_db[i]);

        s_sld[i] = lv_slider_create(s_vcust);
        lv_obj_set_size(s_sld[i], 18, 240); lv_obj_set_pos(s_sld[i], x + 6, 24);
        lv_slider_set_range(s_sld[i], -12, 12);
        lv_slider_set_value(s_sld[i], s_db[i], LV_ANIM_OFF);
        lv_obj_set_style_bg_color(s_sld[i], lv_color_hex(0x2a9d8f), LV_PART_INDICATOR);
        lv_obj_set_style_bg_color(s_sld[i], lv_color_hex(0xffffff), LV_PART_KNOB);
        lv_obj_add_event_cb(s_sld[i], on_sld, LV_EVENT_VALUE_CHANGED, (void *)(intptr_t)i);
        lv_obj_add_event_cb(s_sld[i], on_sld_release, LV_EVENT_RELEASED, NULL);

        lv_obj_t *fq = lv_label_create(s_vcust);
        lv_obj_set_width(fq, 44);
        lv_label_set_long_mode(fq, LV_LABEL_LONG_CLIP);
        lv_obj_set_style_text_align(fq, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_text_font(fq, &lv_font_montserrat_14, 0);
        lv_obj_set_style_text_color(fq, lv_color_hex(0x9aa5b1), 0);
        lv_obj_set_pos(fq, x, 274); lv_label_set_text(fq, s_bname[i]);
    }
    lv_obj_t *bf = mk_btn(s_vcust, 216, 36, 12, 306, "Flat (0dB)", on_flat, NULL);
    lv_obj_set_style_bg_color(bf, lv_color_hex(0x2a9d8f), 0);
    lv_obj_t *bback = mk_btn(s_vcust, 216, 36, 12, 350, "Back", on_back, NULL);
    lv_obj_set_style_bg_color(bback, lv_color_hex(0x343a46), 0);
    lv_obj_set_style_border_width(bback, 1, 0);
    lv_obj_set_style_border_color(bback, lv_color_hex(0x525b6c), 0);
    lv_obj_t *bd = mk_btn(s_vcust, 104, 36, 12, 350, "Dump", on_dump, NULL);
    lv_obj_set_style_bg_color(bd, lv_color_hex(0x4a5060), 0); lv_obj_add_flag(bd, LV_OBJ_FLAG_HIDDEN);
    lv_obj_t *br = mk_btn(s_vcust, 104, 36, 124, 350, "Rescan", on_rescan, NULL);
    lv_obj_set_style_bg_color(br, lv_color_hex(0x4a5060), 0); lv_obj_add_flag(br, LV_OBJ_FLAG_HIDDEN);

    set_view(false);
    refresh_presets();
    lv_timer_create(on_tmr, 500, NULL);
}
