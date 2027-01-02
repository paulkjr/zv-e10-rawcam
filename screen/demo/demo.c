/* The camera for the web page: the real plugin code (menu, wheel, keys, touch, drawing) with a pretend camera around it. The page calls the demo_* functions.
 * What the camera itself would do (clock, screen memory, microphone, its settings) is made up here */
#include "src/hal/hal_canvas.c"
#include "src/ui/zvp_ui_internal.h"
#include "src/ui/page_cam.h"
#include "src/ui/home_dial.h"
#include "include/zvp_exposure.h"
#include "include/zvp_link.h"
#include "include/zvp_settings.h"
#include "src/ui/level.h"
#include "src/zvp_exposure_sony.h"
#include "src/zvp_pc_remote.h"
#include "src/zvp_sony_layers.h"
#include "src/zvp_sony_set.h"
#include "src/ui/home_fn.h"
#include <stdarg.h>
#include <stdio.h>
#define OUT __attribute__((used, noinline))
static uint64_t vms = 100000; uint64_t zvp_monotonic_ms(void) { return vms; }
void js_log(const char *s, int n);
void zvp_logf(const char *f, ...) { char b[400]; va_list a; va_start(a, f); int n = vsnprintf(b, sizeof b, f, a); va_end(a); js_log(b, n < 0 ? 0 : n > 399 ? 399 : n); }
static uint16_t screen[640 * 480]; static uint8_t widget[0x2000]; static uint32_t commits;
static int f_lock(void *b, int p, void **o) { (void)b; (void)p; *o = screen; return 0; }
static int f_unlock(void *b) { (void)b; return 0; }
static int f_rowb(void *b, int16_t *o) { (void)b; *o = 1280; return 0; }
static int f_rowp(void *b, uint16_t *o) { (void)b; *o = 640; return 0; }
static void f_size(void *a, float w, float h) { (void)a; (void)w; (void)h; }
static void f_act(void *a, bool b) { (void)a; (void)b; }
static void f_inv(void *a) { (void)a; commits++; }
static uintptr_t vt[16]; static uintptr_t *bmp[4] = {vt};
static zvp_runtime_t *rt;
/* the microphone: a beat, 48000 stereo samples a second go round in a piece of memory, like in the camera */
#define MIC 0x2F001000u
#define MIC_N 65536u
static int mic_on = 1; static uint32_t mic_seed = 1;
static int loud(uint64_t ms, int c) { int beat = (int)(ms % 480), a = beat < 60 ? 24500 : 24500 - (beat - 60) * 52; if (ms % 3840 < 480 && beat < 200) a = a * 5 / 4; a = a * (c ? 92 + (int)(ms / 960 % 3) * 6 : 100) / 100; a = a * (ms % 7680 < 480 ? 98 : 40 + (int)(ms / 480 % 5) * 9) / 100; if (!mic_on) a /= 60; return a < 40 ? 40 : a; }
int host_phys_read(uint32_t pa, void *to, size_t n) {
    uint32_t at = MIC + (uint32_t)(vms * 192u % MIC_N);
    if (pa == 0x041FDD70u && n == 12) { uint32_t a[3] = {MIC, MIC_N, at}; memcpy(to, a, 12); return 0; }
    if (pa < MIC || pa + n > MIC + MIC_N || (pa & 3u) || (n & 3u)) return -1;
    int16_t *o = to; for (size_t i = 0; i < n / 4; i++) for (int c = 0; c < 2; c++) { mic_seed = mic_seed * 1664525u + 1013904223u; o[2 * i + (size_t)c] = (int16_t)((int)(mic_seed >> 16) % (loud(vms, c) + 1) * (i & 1 ? 1 : -1)); }
    return 0;
}
/* the camera's own settings */
static bool cam_ready; static zvp_shoot_state_t cam_now = {.valid = true, .movie_mode = true}; static int cam_exp = 4, cam_pp = 8, next_pp = -9, next_exp = -9; static uint64_t next_at; static zvp_wb_state_t cam_wb = {.valid = true, .mode = 12, .kelvin = 5200};
bool host_views_ready(void) { return cam_ready; }
void host_shoot_state(zvp_shoot_state_t *o) { *o = cam_now; }
static void cam_moves(void) { if (vms < next_at) return; if (next_pp > -9) cam_pp = next_pp; if (next_exp > -9) cam_exp = next_exp; next_pp = next_exp = -9; }
bool host_set_mode(int32_t v) { next_exp = v; next_at = vms + 500; return true; }
bool host_set_pp(int v) { next_pp = v; next_at = vms + 500; return true; }
int host_view(zvp_color_cal_ctx_t *c, uint8_t v, bool save, uint64_t now) { (void)save; (void)now; c->monitor_lut = v; return 0; }
int host_bright(zvp_color_cal_ctx_t *c, uint8_t v, bool hw, bool save, uint64_t now) { (void)hw; (void)save; (void)now; c->active_bright = v; return 0; }
void host_look(zvp_runtime_t *r, uint32_t v, bool t, const char *w) { (void)t; (void)w; r->lut.active_sel = v; }
int host_strength(zvp_lut_ctx_t *l, zvp_lut_param_t p, int v) { if (p != ZVP_LUT_PARAM_STRENGTH || !l->active_sel) return -1; l->adjust[l->active_sel].strength10 = (uint8_t)v; return 0; }
bool host_iauto(uint8_t c, bool *o) { (void)c; *o = cam_exp == 0; return true; }
bool host_exp_mode(int32_t *o) { *o = cam_exp; return cam_exp >= 0; }
bool host_pp(int *o) { *o = cam_pp; return cam_pp >= 0; }
bool host_wb(zvp_wb_state_t *o) { *o = cam_wb; return cam_wb.valid; }
/* ISO, shutter, f-stop, exposure: places in the lists of zvp_exposure.c. Handed out the way the camera does it: numbered questions and orders, see zvp_exposure_sony.h */
static int cam_ex[ZVP_EXP_COUNT] = {8, 15, 0, 6};
static int number(const char *t) { int v = 0, after = -1; if (t[0] == '1' && t[1] == '/') t += 2; for (; *t; t++) if (*t == '.') after = 0; else { v = v * 10 + *t - '0'; if (after >= 0) after++; } return after < 0 ? v * 10 : v; }      /* in tenths */
static int cam_ask(int q, size_t n, const unsigned long *k, int *v, bool *ok) {
    int hit = 0; for (size_t i = 0; i < n; i++) { bool g = true; int x = 0; switch (q * 1000 + (int)k[i]) {
        case 53440: x = 1; break; case 53441: x = number(zvp_exp_raw_text(ZVP_EXP_SHUTTER, cam_ex[ZVP_EXP_SHUTTER])) / 10; break; case 52437: x = number(zvp_exp_raw_text(ZVP_EXP_FSTOP, cam_ex[ZVP_EXP_FSTOP])) * 10; break;
        case 72500: x = cam_ex[ZVP_EXP_ISO] ? 10 + cam_ex[ZVP_EXP_ISO] : 58; break; case 72498: case 72501: x = 11; break; case 72502: x = 36; break;
        case 51430: x = cam_ex[ZVP_EXP_COMP] - 6; break; case 51433: x = 2; break; default: g = false; } v[i] = x; ok[i] = g; hit += g; } return hit; }
static int in(int v, int n) { return v < 0 ? 0 : v >= n ? n - 1 : v; }
static bool cam_order(unsigned long q, unsigned long k, int v) { if (q == 44 && k == 424) cam_ex[ZVP_EXP_SHUTTER] = in(cam_ex[ZVP_EXP_SHUTTER] + v, 31); else if (q == 45 && k == 423) cam_ex[ZVP_EXP_FSTOP] = in(cam_ex[ZVP_EXP_FSTOP] + v, 22); else if (q == 63 && k == 494) cam_ex[ZVP_EXP_ISO] = v == 58 ? 0 : in(v - 10, 27); else return false; return true; }
static void cam_tell(int item, int v) { (void)item; (void)v; }
static bool cam_ev(int thirds) { cam_ex[ZVP_EXP_COMP] = in(thirds + 6, 13); return true; }
static bool kel_can(void) { return true; }
static int kel_read(void) { return cam_wb.mode == 12 ? cam_wb.kelvin : 0; }
static bool kel_put(int k) { cam_wb.mode = 12; cam_wb.kelvin = k; return true; }
static bool cam_batt(int *p) { *p = 87; return true; }
static const zvp_sony_way_t NUMBERS = {cam_ask, cam_order, cam_tell, cam_ev, kel_can, kel_read, kel_put, cam_batt};
/* Sony's own signs lie on layers of their own, ours switches them off and on. The page for the USB cable tells that the Mac is there */
static int mac_in, pc_off; static bool lay_lit[3] = {true, true, true};
static int lay_count(void) { return 3; }
static const char *lay_name(int l) { return l == 0 ? "ViewDummyBlack" : l == 1 ? "ViewStlrec" : mac_in ? pc_off ? "ViewUsbMassStorage" : "ViewUsbRemotePc" : NULL; }
static bool lay_page(int l, uint32_t *what, const char **name) { *name = lay_name(l); *what = (uint32_t)(l + 1 + (l == 2 ? pc_off : 0)); return *name != NULL; }
static bool lay_is(int l) { return lay_lit[l]; }
static bool lay_light(int l, bool on) { lay_lit[l] = on; return true; }
static const zvp_layers_way_t LAYERS = {lay_count, lay_page, lay_is, lay_light};
/* PC Remote, Sony's own switch: 0 = on */
static int pc_read(int item) { return item == 206 ? pc_off : 0; }
static bool pc_grey(void) { return false; }
static bool pc_put(int v) { pc_off = v; return true; }
static const zvp_remote_way_t PC = {pc_read, pc_grey, pc_put, zvp_layers_cable};
/* all of Sony's settings. all_work = 0: like on the camera today, nobody knows where it keeps them */
static uint8_t cam_set[ZVP_S_COUNT]; static int all_work = 1, menu_presses;
bool host_focus_read(int32_t *o) { for (unsigned i = 0; i < 2u * ZVP_FOCUS_KINDS; i++) o[i] = ZVP_REMOTE_NOTHING; o[2 * ZVP_FOCUS_MODE] = cam_set[ZVP_S_FOCUS_AREA] == 1 ? 11 : cam_set[ZVP_S_FOCUS_AREA] == 5 ? 4 : 1; o[2 * ZVP_FOCUS_ZONE] = cam_set[ZVP_S_ZONE] + 1; return cam_ready; }
bool host_focus_set(uint32_t k, int v) { if (k != ZVP_FOCUS_ZONE || v < 1 || v > 9) return false; cam_set[ZVP_S_ZONE] = (uint8_t)(v - 1); return true; }
static int set_read(zvp_set_id_t id) { return !cam_ready ? -1 : id == ZVP_S_WB ? cam_wb.mode - 1 : cam_set[id]; }
static bool set_put(zvp_set_id_t id, int i) { if (id == ZVP_S_WB) cam_wb.mode = i + 1; else cam_set[id] = (uint8_t)i; return true; }
static bool menu_key(bool down) { menu_presses += down; return true; }          /* the page looks at this number and opens Sony's menu */
static int fn_presses; static bool fn_key(bool down) { fn_presses += down; return true; }          /* the same for Sony's own Fn page */
static const zvp_set_ops_t WORKS = {.read = set_read, .put = set_put, .menu_key = menu_key, .fn_key = fn_key};
int host_press(uint32_t k) { bool down = (k & 3u) == 2u; if ((k & ~3u) == ZVP_KEY_FN) (void)fn_key(down); else (void)menu_key(down); return 0; }          /* without "planned settings" the plugin's own code does all of it, like on the camera */
/* the same settings by the numbers of Sony's menu, for the Fn screen (zvp_sony_set.c) */
static const struct { short item, id; signed char v[16]; } LINE[] = {{40, ZVP_S_WB, {0, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 90, 91, 92, -1}}, {38, ZVP_S_METER, {2, 1, 6, 7, 8, 9, -1}}, {41, ZVP_S_DRO, {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, -1}},
    {18, ZVP_S_FOCUS_MODE, {0, 1, 2, 4, 6, -1}}, {289, ZVP_S_FOCUS_AREA, {0, 7, 1, 3, 4, 5, 6, -1}}, {571, ZVP_S_FACE, {1, 0, -1}}, {60, ZVP_S_STEADY_MOVIE, {2, 3, 4, -1}}, {42, ZVP_S_STYLE, {0, 1, -1}}};
/* inside the picture profiles: every one keeps its own values, here they start like in a new camera (roughly). First number = line 347 of Sony's menu */
static uint8_t deep[11][26]; static const uint8_t DEEP_MAX[26] = {15, 2, 14, 30, 1, 4, 2, 12, 10, 64, 14, 14, 1, 4, 4, 7, 7, 4, 12, 7, 14, 14, 14, 14, 14, 14};
static void deep_start(void) { static const uint8_t G[11] = {0, 0, 1, 8, 8, 2, 3, 10, 11, 11, 14}, C[11] = {1, 1, 2, 5, 6, 3, 3, 8, 10, 9, 11}; memset(deep, 0, sizeof deep); for (int p = 0; p < 11; p++) { uint8_t *d = deep[p]; d[0] = G[p]; d[18] = C[p]; d[1] = d[6] = 1; d[5] = 4; d[7] = 8; d[14] = 2; d[15] = 7; } }
static bool is_deep(int i) { return i >= 347 && i <= 372; }
static int line_read(int i) { if (is_deep(i)) return cam_pp > 0 ? deep[cam_pp][i - 347] : -1; if (i == 345) return cam_pp > 0 ? cam_pp - 1 : 10; for (unsigned k = 0; k < sizeof LINE / sizeof *LINE; k++) if (LINE[k].item == i) { int p = set_read(LINE[k].id); return i == 40 && p == 11 ? 61 : p < 0 ? -1 : LINE[k].v[p]; } return -1; }
static int line_no(int i, int v) { if (is_deep(i)) return cam_pp <= 0 || v > DEEP_MAX[i - 347]; bool with_pp = cam_pp > 0 && (i == 38 || i == 41 || i == 42); if (v < 0) return with_pp; if (i == 18 && cam_now.movie_mode) return v != 2 && v != 6; return with_pp && v != (i == 38 ? 2 : 0); }
static int line_put(int i, int v) { if (v < 0 || line_no(i, v)) return -1; if (is_deep(i)) { deep[cam_pp][i - 347] = (uint8_t)v; return 1; } if (i == 345) return host_set_pp(v == 10 ? 0 : v + 1);
    for (unsigned k = 0; k < sizeof LINE / sizeof *LINE; k++) if (LINE[k].item == i) for (int p = 0; LINE[k].v[p] >= 0; p++) if (LINE[k].v[p] == v) { (void)set_put(LINE[k].id, p); return 1; } return -1; }
static const zvp_lines_way_t LINES = {line_read, line_no, line_put};
/* somebody holds the camera: it is never quite still */
float sinf(float); static bool tilt(int *r, int *p) { *r = (int)(26 * sinf((float)(vms % 1000000u) / 2300)); *p = (int)(13 * sinf((float)(vms % 1000000u) / 3700)); return true; }
static void works(int yes) { all_work = yes; zvp_set_ops(yes ? &WORKS : NULL); zvp_level_set_source(yes ? tilt : NULL); }
/* the drawing clock: 30 a second, 60 only while the plugin asks for it */
static _Alignas(8) uint8_t sony_clock[0x500]; static uint64_t clock_us(void) { uint64_t v; memcpy(&v, sony_clock + 16, 8); return v; }
static double frac; void zvp_runtime_ui_frame_tick(void); void load_prefs_and_apply(void);
static uint32_t raw_part;
/* RawCam on the other end of the cable: tells its values piece by piece and follows the wheel, like the real one at 60 pictures per second */
static int mac_k = 5200, mac_turn; static uint32_t mac_seen[5], mac_want[5]; static uint64_t mac_next, mac_at[5]; static const char *const MAC_LOOK = "Stage Look";
static uint32_t mac_number(int k, int i) {
    if (k == ZVP_EXP_KELVIN) return (uint32_t)(2500 + 100 * i);
    const char *t = zvp_exp_text((zvp_exp_t)k, i); uint32_t v = 0; int after = -1; if (*t == 'A' || *t == 'B') return *t == 'A' ? ZVP_LINK_AUTO : 0; if (t[0] == '1' && t[1] == '/') t += 2; else if (k == ZVP_EXP_SHUTTER) return 0;
    for (; *t; t++) { if (*t == '.') after = 0; else if (*t >= '0' && *t <= '9') { v = v * 10 + (uint32_t)(*t - '0'); if (after >= 0) after++; } } if (k == ZVP_EXP_FSTOP) for (int n = after < 0 ? 0 : after; n < 2; n++) v *= 10; return v;
}
static void mac_moves(void) {
    if (!rt->craw.usb_stream_active || vms < mac_next) return; mac_next = vms + 60; static const zvp_exp_t E[5] = {0, ZVP_EXP_ISO, ZVP_EXP_SHUTTER, ZVP_EXP_FSTOP, ZVP_EXP_KELVIN};
    for (int i = 0; i < 8; i++) { uint32_t w = zvp_link_give(), k = w >> 26; if (!w || k > 4 || w == mac_seen[k]) continue; mac_seen[k] = w; mac_want[k] = w & 0xFFFFFu; mac_at[k] = vms + 250; mac_turn = (int)k - 1; }
    for (int k = 1; k < 5; k++) if (mac_want[k] && vms >= mac_at[k]) { if (k == 4) mac_k = (int)mac_want[k]; else for (int i = 0, n = zvp_exp_places(E[k]); i < n; i++) if (mac_number((int)E[k], i) == mac_want[k]) { cam_ex[E[k]] = i; break; } mac_want[k] = 0; }
    int n = (int)strlen(MAC_LOOK), t = mac_turn++ % 14; uint32_t p = 0;
    if (t < 4) zvp_link_take((uint32_t)(t + 1) << 26 | (mac_want[t + 1] ? mac_want[t + 1] : t == 3 ? (uint32_t)mac_k : mac_number((int)E[t + 1], cam_ex[E[t + 1]])));
    else if (t == 4) zvp_link_take(ZVP_LINK_LOST << 26); else if (t == 5) zvp_link_take(ZVP_LINK_NAME_SUM << 26 | (uint32_t)n << 16 | zvp_link_sum(MAC_LOOK, (uint32_t)n));
    else if ((t - 6) * 3 < n) { for (int i = 0; i < 3 && (t - 6) * 3 + i < n; i++) p |= (uint32_t)(uint8_t)MAC_LOOK[(t - 6) * 3 + i] << 8 * i; zvp_link_take((ZVP_LINK_NAME + (uint32_t)(t - 6)) << 26 | p); } else mac_turn = 0;
}
static void frame(void) { cam_moves(); mac_moves(); frac += clock_us() ? (double)clock_us() / 1000 : 1000. / 60; int d = (int)frac; frac -= d; vms += (uint64_t)d; if (rt->craw.usb_stream_active) { raw_part += (uint32_t)d * 60; rt->craw.shm_snap.write_seq += raw_part / 1000; raw_part %= 1000; } zvp_runtime_ui_frame_tick(); }
/* keys, dials, finger: they go in where the camera hands them in */
int _ZN12InputService26callback_convert_focus_magEiP16_InfraInputEvent(int, zvp_infra_input_event_t *);
int _ZN12InputService11callback_tpEiP16_InfraInputEvent(int, zvp_infra_input_event_t *);
int _ZN12InputService26callback_dial_signed_speedEiP16_InfraInputEvent(int, zvp_infra_input_event_t *);
void *_ZN12InputService11createEventEmh(void *, unsigned long, unsigned char);
static uint32_t to_cam; void host_key(uint32_t k, bool d, bool ours) { (void)k; (void)d; if (!ours) to_cam++; }
void host_event(uint32_t e) { (void)e; to_cam++; }

OUT void *demo_screen(void) { return screen; }
OUT uint32_t demo_commits(void) { return commits; }
OUT int demo_touch(int x, int y, int d) { zvp_infra_input_event_t e = {.w1 = ((uint32_t)(uint16_t)x << 16) | (uint16_t)y, .w2 = (uint32_t)d}; uint32_t t = rt->tp_tail; e.w0 = ZVP_EV_W0_TOUCH_MAGIC; _ZN12InputService11callback_tpEiP16_InfraInputEvent(0, &e); return rt->tp_tail != t; }
OUT int demo_key(uint32_t k, int d) { uint32_t c = to_cam; zvp_infra_input_event_t e = {.w0 = k, .w2 = (uint32_t)d}; _ZN12InputService26callback_convert_focus_magEiP16_InfraInputEvent(0, &e); return to_cam != c; }    /* 1 = the camera got it */
OUT int demo_ok(int d) { uint32_t c = to_cam; (void)_ZN12InputService11createEventEmh(NULL, d ? ZVP_EV_ENTER_PRESS : ZVP_EV_ENTER_RELEASE, 4); return to_cam != c; }
OUT int demo_dial(int top, int way) {
    uint32_t c = to_cam; zvp_infra_input_event_t e = {.w0 = top ? ZVP_KEY_DIAL_TOP : ZVP_KEY_DIAL_WHEEL, .w2 = (uint32_t)(way < 0 ? -22 : 22)}; _ZN12InputService26callback_dial_signed_speedEiP16_InfraInputEvent(0, &e); frame(); e.w2 = 0; _ZN12InputService26callback_dial_signed_speedEiP16_InfraInputEvent(0, &e); return to_cam != c;
}
static int owed; OUT void demo_step(int ms) { owed += ms < 0 ? 0 : ms > 200 ? 200 : ms; while (owed > 0) { uint64_t b = vms; frame(); owed -= (int)(vms - b); } }
OUT int demo_get(int w) {
    switch (w) {
    case 0: return rt->input.home_visible; case 1: return rt->input.menu_visible; case 2: return cam_exp; case 3: return cam_pp; case 4: return rt->craw.usb_stream_active ? mac_k : cam_wb.mode == 12 ? cam_wb.kelvin : 5200; case 5: return (int)rt->lut.active_sel;
    case 6: return rt->lut.active_sel ? rt->lut.adjust[rt->lut.active_sel].strength10 : 0; case 7: { uint32_t u = __atomic_load_n(&rt->input.home_away_until, __ATOMIC_ACQUIRE); return u != 0u && (int32_t)(u - (uint32_t)vms) > 0; }
    case 8: return zvp_home_dial_is_open(); case 9: return rt->input.lut_drawer_open; case 10: return cam_now.recording; case 11: return rt->craw.usb_stream_active; case 12: return cam_now.movie_mode; case 13: return zvp_ui_cam_is_open();
    case 14: return rt->color_cal.active_bright; case 15: return rt->color_cal.monitor_lut; case 16: return rt->info_hide; case 17: return (int)cam_wb.mode; case 18: return all_work; case 19: return menu_presses; case 24: return fn_presses; case 25: return zvp_home_fn_is_open(); case 21: return rt->info_see; case 22: return lay_lit[1]; case 23: return !pc_off;
    case 30: case 31: case 32: case 33: return cam_ex[w - 30]; }
    if (w >= 40 && w < 40 + ZVP_PP_N) return zvp_pp_read(w - 40);
    return -1;
}
OUT const char *demo_text(int k) { return k < 0 || k >= ZVP_EXP_KELVIN ? "" : zvp_exp_text((zvp_exp_t)k, cam_ex[k]); }
OUT void demo_set(int w, int v) {
    switch (w) {
    case 30: case 31: case 32: case 33: { int n = zvp_exp_places((zvp_exp_t)(w - 30)); cam_ex[w - 30] = v < 0 ? 0 : v >= n ? n - 1 : v; break; }
    case 40: works(v != 0); break; case 0: cam_ready = v; break; case 3: cam_pp = v; break; case 4: cam_wb.kelvin = v; break; case 7: __atomic_store_n(&rt->input.home_away_until, 0u, __ATOMIC_RELEASE); break; case 10: cam_now.recording = v; break; case 11: mac_in = v; rt->craw.usb_stream_active = v && !pc_off; if (!rt->craw.usb_stream_active) zvp_link_gone(); break;
    case 12: cam_now.movie_mode = v; break; case 20: mic_on = v; break; case 21: rt->temp_box_c10 = v; break; case 22: rt->temp_batt_c10 = v; break; case 23: cam_now.camera_menu = v; break; case 24: cam_now.playback = v; break; case 25: zvp_runtime_save_prefs(); break; }
}
OUT void demo_boot(void) {
    zvp_sony_set_way(&NUMBERS); zvp_layers_set_way(&LAYERS); zvp_remote_set_way(&PC); deep_start(); zvp_lines_set_way(&LINES);
    static const char *const N[] = {"Off", "Warm", "Cool", "Film", "Teal", "Fade", "Mono", "Night"};
    static const zvp_fbrk_platform_ops_t a; static const zvp_dexp_platform_ops_t b; static const zvp_pose_platform_ops_t c;
    rt = zvp_runtime_get(); vt[4] = (uintptr_t)f_rowb;
    s_obj.grm_lock_bits = f_lock; s_obj.grm_unlock_bits = f_unlock; s_obj.grm_row_pixels = f_rowp; s_obj.cacheimg_set_size = f_size; s_obj.layer_set_active = f_act; s_obj.sprite_invalidate = f_inv;
    rt->bridge.symbols_resolved = true; rt->bridge.canvas_ready = true; rt->bridge.canvas_widget = widget; rt->bridge.layer_obj = widget; rt->bridge.bmp_obj = bmp; rt->bridge.ticker_ready = true;
    zvp_input_init(&rt->input, 0x1234); rt->input.menu_visible = false; rt->guard_cleared = true; rt->boot_evaluated = true; zvp_lvgl_port_init(&rt->lvgl, &rt->bridge); zvp_bridge_clear_canvas(&rt->bridge); rt->plugin_active = true;
    { uint64_t v = 33333; uint32_t one = 1; memcpy(sony_clock + 16, &v, 8); memcpy(sony_clock + 0x480, &one, 4); rt->bridge.widget_system = sony_clock; }
    zvp_fbrk_init(&rt->fbrk, &a); zvp_dexp_init(&rt->dexp, &b); (void)zvp_pose_init(&rt->pose, &c);
    snprintf(rt->share.status_text, sizeof rt->share.status_text, "Ready to start"); snprintf(rt->share.ftp_status_text, sizeof rt->share.ftp_status_text, "FTP Standby");
    zvp_lut_ctx_t *l = &rt->lut; l->num_slots = 8; l->bundle_ready = l->hook_installed = true;
    for (int i = 0; i < 8; i++) { snprintf(l->look_ids[i], sizeof l->look_ids[i], "sony-%d", i); snprintf(l->look_names[i], sizeof l->look_names[i], "%s", N[i]); snprintf(l->look_short_names[i], sizeof l->look_short_names[i], "%s", N[i]); l->adjust[i].strength10 = 10; }
    l->favorite[3] = true; l->active_sel = 3; rt->color_cal.active_bright = 2;
    for (int i = 0; i < ZVP_S_COUNT; i++) cam_set[i] = zvp_set(i)->start; cam_set[ZVP_S_FOCUS_AREA] = 1; works(1); rt->home_enabled = true; load_prefs_and_apply();
    rt->input.c1_keycode = ZVP_KEY_C1_DEFAULT; rt->temp_valid = true; rt->temp_display_enabled = true; rt->temp_box_c10 = 364; rt->temp_batt_c10 = 312; rt->home_good = 3; rt->home_armed = false; if (rt->home_tripped) { rt->home_tripped = false; rt->home_enabled = true; }
}
