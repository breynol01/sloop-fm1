/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments */
/* Felucca UI drawing: status bar (top), columns + gauges, graphs, focus readout,
 * footer (steps + engine / preset / page). */
static void draw_menu(void);
static uint32_t str_hash(uint32_t h, const char *s);

/* --------------------------------------------------------- drawing --- */
UI_SMALL static int is_eng_name(const char *s)                 /* one of the ENGINES[]->name strings */
{
    uint32_t e;
    for (e = 0; e < NENGINES; e++)
        if (s == ENGINES[e]->name)
            return 1;
    return 0;
}

/* at most 5 characters, and no wider than maxw */
UI_SMALL static void fit(char *d, const char *src, const felucca_font_t *f, int32_t maxw)
{
    str_cpy(d, src, is_eng_name(src) ? 8 : 6);           /* engine names are kept whole */
    while (d[0] && text_w(f, d) > maxw)
        d[str_len(d) - 1u] = 0;
}

UI_SMALL static int32_t batt_level(void)                         /* ADC ch3 thresholds */
{
    return song.batt_raw >= 591 ? 3 : song.batt_raw >= 561 ? 2 : song.batt_raw >= 531 ? 1 : 0;
}
/* charging (a USB host powers us; there is no charger status line): bars fill 1, 2, 3
 * every 0.6 s, so the header is redrawn twice a second at most; else the level */
UI_SMALL static int32_t batt_shown(void)
{
    if (usb.config && !usb.suspended)
        return 1 + (int32_t)((fm1_ms / 600u) % 3u);
    return batt_level();
}

/* top bar: transport, BPM, octave | USB, battery, CPU; messages replace it */
UI_SMALL static void draw_head(void)
{
    char b[16];
    uint32_t i;
    int32_t x;
    uint32_t rec = (song.rec >> song.sel) & 1u ? 2u : song.rec != 0u;   /* 2 the selected track armed, 1 another */
    uint32_t sig = (uint32_t)song.playing * 3u + rec * 5u + (uint32_t)(song.octave + 8) * 11u + song.sel * 13131u +
                   (ui.msg_t ? str_hash(7u, ui.msg) : 0u) + (uint32_t)song.g[G_BPM] * 101u + (ui.bpm_t != 0) * 31u +
                   (uint32_t)batt_shown() * 7777u + (usb.config && !usb.suspended) * 99991u + mlu.on * 7919u;
    if (!ui.force && sig == ui.head_sig)
        return;
    ui.head_sig = sig;
    cv_begin(240, H_HEAD, C_BLACK);
    if (ui.msg_t) {
        cv_text(4, 1, &FONT_S, ui.msg, C_HI);
        cv_blit(0, Y_HEAD);
        return;
    }
    if (song.playing) {                               /* > play, square stop */
        for (i = 0; i < 5u; i++)
            cv_rect(4 + (int32_t)i * 2, 4 + (int32_t)i, 2, 10 - 2 * (int32_t)i, C_WHITE);
    } else {
        cv_rect(4, 5, 8, 8, C_HI);
    }
    if (rec)                                          /* recording armed: white = this track, gray = another */
        te_disc(21, 9, 4, rec == 2u ? TE_RED : C_GRAY);
    fmt_int(b, song.g[G_BPM]);
    x = 32;
    if (FELUCCA_ICONS) {                              /* metronome, then the BPM */
        cv_icon(x, 2, ICON_TEMPO, C_GRAY);
        x += 14;
    }
    x = cv_text(x, 1, &FONT_S, b, ui.bpm_t ? C_WHITE : C_HI);   /* white while SELECT turns it */
    if (mlu.on) {                                     /* MIDI LEARN on (2.6, GLO + F#3): in the octave's place */
        cv_text(x + 12, 1, &FONT_S, "LEARN", C_AMB);
    } else if (song.octave) {
        str_cpy(b, song.octave > 0 ? "+" : "", 4);
        fmt_int(b + str_len(b), song.octave);
        cv_text(x + 12, 1, &FONT_S, "OCT", C_GRAY);
        cv_text(x + 40, 1, &FONT_S, b, C_HI);
    }
    if (FELUCCA_ICONS) {                              /* the selected track: tape + number */
        cv_icon(156, 2, ICON_TAPE, C_GRAY);
        b[0] = (char)('1' + song.sel);
        b[1] = 0;
        cv_rect(168, 2, 12, 16, TE_COL[song.sel & 3u]);
        cv_text(170, 1, &FONT_S, b, C_BLACK);
    } else {
        b[0] = 'T';
        b[1] = (char)('1' + song.sel);
        b[2] = 0;
        cv_text(158, 1, &FONT_S, b, C_HI);
    }
    {   /* battery, 3 bars; USB when a host is there */
        int32_t lvl = batt_shown(), k;
        int32_t bx = 236 - 19;                          /* right edge (the CPU figure is in the console) */
        cv_rect(bx, 4, 17, 1, C_GRAY);
        cv_rect(bx, 12, 17, 1, C_GRAY);
        cv_rect(bx, 4, 1, 9, C_GRAY);
        cv_rect(bx + 16, 4, 1, 9, C_GRAY);
        cv_rect(bx + 17, 6, 2, 5, C_GRAY);
        for (k = 0; k < lvl; k++)
            cv_rect(bx + 2 + k * 5, 6, 3, 5, lvl == 1 && batt_level() <= 1 ? C_WHITE : C_HI);
        if (usb.config && !usb.suspended)
            cv_text(bx - 28, 1, &FONT_S, "USB", C_DIM);
    }
    cv_blit(0, Y_HEAD);
}
/* full redraw: the strips (head, columns, graph, foot) cover the rest, so only
 * the space between them is cleared, then the rules are drawn */
UI_SMALL static void draw_frame(void)
{
    uint32_t i;
    lcd_fill(0, H_HEAD, 240, Y_LABEL - H_HEAD, C_BLACK);
    lcd_fill(0, Y_SEP_END, 240, Y_GRAPH - Y_SEP_END, C_BLACK);
    lcd_fill(0, Y_GRAPH + H_GRAPH, 240, Y_FOOT - Y_GRAPH - H_GRAPH, C_BLACK);
    for (i = 0; i < 4u; i++)                            /* left inset of each column */
        lcd_fill(i * 60u, Y_LABEL, 4, Y_SEP_END - Y_LABEL, C_BLACK);
    lcd_fill(0, H_HEAD, 240, 1, C_LINE);
    lcd_fill(0, Y_FOOT - 2, 240, 1, C_LINE);
    for (i = 1; i < 4u; i++)
        lcd_fill(i * 60u - 1u, H_HEAD + 4, 1, Y_SEP_END - H_HEAD - 4, C_LINE);
}

/* one column: [icon] LABEL / value unit / gauge, redrawn only when it changed.
 * ratio: 0..1000 for the gauge, -1 = no gauge. icon: ICON_* (icons.c), ICON_AUTO = by label */
#define LABEL_X (FELUCCA_ICONS ? ICON_CELL + ICON_GAP : 0)
UI_SMALL static void draw_column(uint32_t c, const char *label, const char *val, const char *unit, uint16_t vc,
                        int32_t ratio, uint32_t icon)
{
    char l[8], v[8], u[8], key[32];
    int32_t x, gw = 52, fx;
    if (icon == ICON_AUTO)
        icon = icon_for_label(label);
    fit(l, label, &FONT_S, 54 - LABEL_X);
    fit(v, val, &FONT_S, is_eng_name(val) ? 56 : 40);   /* engine names whole */
    fit(u, unit, &FONT_S, 54 - text_w(&FONT_S, v) - 3);
    str_cpy(key, l, 8);                                 /* cache key: texts + colour + gauge */
    str_cpy(key + str_len(key), "|", 2);
    str_cpy(key + str_len(key), v, 8);
    str_cpy(key + str_len(key), "|", 2);
    str_cpy(key + str_len(key), u, 8);
    {
        uint32_t n = str_len(key);
        key[n] = (char)('A' + (vc == C_WHITE) + (vc == C_DIM) * 2);
        key[n + 1] = (char)(' ' + (ratio < 0 ? 0 : 1 + ratio / 20));
        key[n + 2] = (char)(icon == ICON_NONE ? '~' : '!' + icon % 90u);   /* same label, other icon */
        key[n + 3] = 0;
    }
    if (c < 4u) {                                       /* (the big values: their own fit) */
        str_cpy(ui.big_l[c], l, 8);
        fit(ui.big_v[c], val, &FONT_L, 112 - (unit[0] ? 4 : 0));
        str_cpy(ui.big_u[c], unit, 8);
        ui.big_c[c] = vc;
    }
    if (c == ui.hot_col) {
        str_cpy(ui.focus_l, l, 8);
        str_cpy(ui.focus_v, v, 8);
        str_cpy(ui.focus_u, u, 8);
    }
    if (!ui.force && str_eq(key, ui.col[c]))
        return;
    str_cpy(ui.col[c], key, sizeof ui.col[c]);
    cv_begin(55, Y_SEP_END - Y_LABEL, C_BLACK);         /* x 4..58: the rule at 59 stays */
    if (FELUCCA_ICONS && icon != ICON_NONE && l[0])
        cv_icon(0, 1, icon, TE_COL[c & 3u]);            /* icon rows 1..10 = the label's cap height */
    cv_text(l[0] ? LABEL_X : 0, 0, &FONT_S, l, C_GRAY);
    x = cv_text(0, Y_VALUE - Y_LABEL, &FONT_S, v, vc);
    cv_text(x + 3, Y_VALUE - Y_LABEL, &FONT_S, u, C_DIM);
    if (ratio >= 0) {                                   /* gauge: track, fill, 1 px end line */
        int32_t gy = Y_GAUGE - Y_LABEL;
        fx = ratio * gw / 1000;
        cv_rect(0, gy + 1, gw, 1, C_LINE);
        cv_rect(0, gy, fx, 3, vc == C_DIM ? C_DIM : TE_DIM[c & 3u]);
        cv_rect(fx, gy - 1, 1, 5, vc == C_DIM ? C_HI : vc);
    }
    cv_blit(c * 60u + 4u, Y_LABEL);
}

/* Matches voice.c: attack is linear, decay and release are exponential
 * (env += (target - env) * k each tick, ~99 % after the set time). Time
 * axis is the parameter value (the times themselves are exponential). */
UI_SMALL static void graph_adsr(const track_t *t, uint16_t c)
{
    int32_t a = 4 + t->p[P_ATK] * 50 / 127, d = 6 + t->p[P_DEC] * 50 / 127, r = 6 + t->p[P_REL] * 60 / 127;
    int32_t top = 8, bot = 90, sus = t->p[P_SUS] * 1000 / 127;          /* 0..1000 */
    int32_t x0 = 6, x1 = x0 + a, x3 = 232 - r, i, px, py;
    int32_t e = 32768;                                                  /* exp(-4.6 u), Q15 */
#define EGY(lvl) (bot - (lvl) * (bot - top) / 1000)
    cv_line(x0, bot, x1, top, c);                                       /* attack: linear */
    px = x1;
    py = top;
    for (i = 1; i <= d; i++) {                                          /* decay: exponential to SUS */
        int32_t lvl;
        e = (e * (32768 - 150733 / d)) >> 15;           /* k^d = exp(-4.6) */
        lvl = sus + ((1000 - sus) * e >> 15);
        cv_line(px, py, x1 + i, EGY(lvl), c);
        px = x1 + i;
        py = EGY(lvl);
    }
    cv_line(px, py, x3, EGY(sus), c);                                    /* sustain */
    px = x3;
    py = EGY(sus);
    e = 32768;
    for (i = 1; i <= r; i++) {                                          /* release: exponential to 0 */
        e = (e * (32768 - 150733 / r)) >> 15;
        cv_line(px, py, x3 + i, EGY(sus * e >> 15), c);
        px = x3 + i;
        py = EGY(sus * e >> 15);
    }
    cv_line(0, bot + 1, 239, bot + 1, C_LINE);
#undef EGY
}

UI_SMALL static void graph_lfo(const track_t *t, uint16_t c)
{
    int32_t x, py = 50;
    uint32_t ph = (uint32_t)t->p[P_LPHASE] << 25;
    for (x = 0; x < 240; x++) {                      /* (lfo_wave only reads the track) */
        int32_t y = 50 - lfo_wave((track_t *)t, ph + (uint32_t)x * (0xFFFFFFFFu / 120u)) * 38 / 32768;
        if (t->p[P_LWAVE] == 4)
            y = 50 - ((int32_t)((x / 20 * 2654435761u) >> 16) - 32768) * 38 / 32768;
        if (x)
            cv_line(x - 1, py, x, y, c);
        py = y;
    }
    cv_line(0, 50, 239, 50, C_LINE);
}

UI_SMALL static void graph_steps(const track_t *t, uint16_t c)
{
    uint32_t i, len = (uint32_t)t->p[P_SLEN];
    for (i = 0; i < NSTEP; i++) {                    /* 4 rows of 16 thin bars */
        int32_t x = 6 + (int32_t)(i % 16u) * 14 + (int32_t)(i % 16u) / 4 * 4, y = 6 + (int32_t)(i / 16u) * 24;
        const step_t *st = &t->step[i];
        if (i >= len)
            continue;
        if (step_on(st))
            cv_rect(x, y, 1, 14, c);
        else if (st->time == ST_TIE)
            cv_rect(x, y + 6, 1, 8, C_DIM);
        else
            cv_rect(x, y + 13, 1, 1, C_DIM);
        if (st->flags & SF_ACCENT)
            cv_rect(x - 1, y - 2, 3, 1, c);
        if ((song.playing && i == t->seq_idx) || i == ui.cursor)
            cv_rect(x - 1, y + 16, 3, 3, C_WHITE);
    }
}
/* STEP page: the cursor's 16-step bank as a little piano roll */
/* (2.7.2) SEQ > NOTES: the pattern as a piano roll (cv_oy 0, the whole strip). Each note a bar as long as its
 * step and TIEs, its FORCE as its fill (GHOST dark, SOFT hollow, NORM / HARD full, ACC a white cap), a SLIDE's line to
 * the next; the note under edit outlined in white, its name over it; the C rows named on the left, the beats ruled;
 * the playhead a line. The rows follow the note under edit when the pattern spans more than 18 semitones */
UI_SMALL static void graph_roll(const track_t *t, uint16_t c)
{
    uint32_t len = trk_len(t), nv = NV_ZOOM[clamp(1 + (int8_t)ui.zoom, 0, 3)], v0, i, j;
    int32_t lo = 127, hi = 0, x0 = 22, w = 240 - 22 - 2, top = 14, bot = H_GRAPH - 4 - (ui.sheet ? 18 : 0), rh, sel_note = last_note, cx;
    const step_t *cs = &t->step[ui.cursor];
    char b[12];
    if (nv > len)
        nv = len;
    v0 = ui.cursor / nv * nv;
    for (i = 0; i < len; i++)
        for (j = 0; j < t->step[i].n; j++) {
            if (t->step[i].note[j] < lo) lo = t->step[i].note[j];
            if (t->step[i].note[j] > hi) hi = t->step[i].note[j];
        }
    if (step_on(cs))
        sel_note = cs->note[ui.note_k % cs->n];
    if (lo > hi)
        lo = hi = sel_note;
    if (hi - lo < 11) {                                 /* (an octave at least: rows of a sane height) */
        lo = clamp((lo + hi) / 2 - 6, 0, 115);
        hi = lo + 11;
    }
    if (hi - lo > 17) {                                 /* (a wide pattern: 18 rows around the note under edit) */
        lo = clamp(sel_note - 8, lo, hi - 17);
        hi = lo + 17;
    }
    lo = clamp(lo - 1, 0, 127), hi = clamp(hi + 1, 0, 127);
    rh = (bot - top) / (hi - lo + 1);
    fmt_int(b, (int32_t)v0 + 1);
    str_cpy(b + str_len(b), "-", 2);
    fmt_int(b + str_len(b), (int32_t)(v0 + nv > len ? len : v0 + nv));
    cv_text(2, 0, &FONT_S, b, C_GRAY);
    str_cpy(b, "ZOOM ", 12);
    fmt_int(b + 5, (int32_t)nv);
    cv_text(238 - text_w(&FONT_S, b), 0, &FONT_S, b, C_DIM);
    for (i = (uint32_t)lo; i <= (uint32_t)hi; i++) {    /* rows: the black keys' bands, the C's ruled and named */
        int32_t y = bot - ((int32_t)i - lo + 1) * rh;
        uint32_t pc = i % 12u;
        if ((0x54Au >> pc) & 1u)
            cv_rect(x0, y, w, rh, TE_G1);
        if (!pc) {
            note_name(b, i);
            cv_text(0, y + rh / 2 - 6, &FONT_S, b, C_DIM);
            cv_rect(x0, y + rh - 1, w, 1, C_GRAY);
        }
    }
    for (i = 0; i <= nv; i++)                           /* the beats (4 steps), a tick on each step */
        if (i % 4u == 0u)
            cv_rect(x0 + (int32_t)i * w / (int32_t)nv, top, 1, bot - top, i % 16u ? C_DIM : C_GRAY);
        else if (nv <= 32u)
            cv_rect(x0 + (int32_t)i * w / (int32_t)nv, bot + 1, 1, 2, C_DIM);
    for (i = 0; i < len; i++) {                         /* the notes (one starting before the view: its part in it) */
        const step_t *st = &t->step[i];
        uint32_t n = note_len(t, i), f;
        int32_t xa, xb, y;
        if (!step_on(st) || i + n <= v0 || i >= v0 + nv)
            continue;
        xa = x0 + ((int32_t)i - (int32_t)v0) * w / (int32_t)nv + 1;
        xb = x0 + ((int32_t)(i + n) - (int32_t)v0) * w / (int32_t)nv - 1;
        xa = xa < x0 ? x0 : xa;
        xb = xb > x0 + w ? x0 + w : xb;
        for (j = 0; j < st->n; j++) {
            if (st->note[j] < lo || st->note[j] > hi)
                continue;
            y = bot - ((int32_t)st->note[j] - lo + 1) * rh + 1;
            f = note_force(st, j);
            cv_rect(xa, y, xb - xa, rh - 1, f ? c : TE_DIM[song.sel & 3u]);
            if (f == 1u && rh > 4)                      /* SOFT: hollow */
                cv_rect(xa + 1, y + 1, xb - xa - 2, rh - 3, C_BLACK);
            if (f == 4u)                                /* ACC: a white cap */
                cv_rect(xa, y, xb - xa, 2, C_WHITE);
            if ((st->flags & SF_SLIDE) && j == 0u)
                cv_rect(xb, y + rh / 2 - 1, 4, 2, c);
            if (i == ui.cursor && j == ui.note_k % st->n) {   /* the note under edit */
                cv_rect(xa - 2, y - 2, xb - xa + 4, 1, C_WHITE), cv_rect(xa - 2, y + rh - 1, xb - xa + 4, 1, C_WHITE);
                cv_rect(xa - 2, y - 2, 1, rh + 2, C_WHITE), cv_rect(xb + 1, y - 2, 1, rh + 2, C_WHITE);
                note_name(b, st->note[j]);
                cv_text(xa, y - 15 < top ? y + rh + 1 : y - 15, &FONT_S, b, C_WHITE);
            }
        }
    }
    cx = x0 + ((int32_t)ui.cursor - (int32_t)v0) * w / (int32_t)nv;
    if (!step_on(cs) && sel_note >= lo && sel_note <= hi) {   /* an empty step: a frame where a note would go */
        int32_t y = bot - (sel_note - lo + 1) * rh + 1, xw = w / (int32_t)nv - 2;
        cv_rect(cx + 1, y - 1, xw, 1, C_WHITE), cv_rect(cx + 1, y + rh - 1, xw, 1, C_WHITE);
        cv_rect(cx + 1, y - 1, 1, rh, C_WHITE), cv_rect(cx + xw, y - 1, 1, rh, C_WHITE);
    }
    if (song.playing && t->seq_idx >= v0 && t->seq_idx < v0 + nv) {   /* the playhead */
        int32_t x = x0 + ((int32_t)t->seq_idx - (int32_t)v0) * w / (int32_t)nv;
        cv_rect(x, top, 1, bot - top, C_HI);
        cv_rect(x - 2, top, 5, 2, C_HI);
    }
    if (ui.sheet) {                                     /* OCT+ held: the note's sheet */
        char nu[8];
        const char *val[6] = {cs->flags & SF_SLIDE ? "ON" : "OFF", nu, FILL_N[step_fill(t, ui.cursor) % 3u], "", "", ""};
        fmt_int(nu, t->micro[ui.cursor]);
        if (t->micro[ui.cursor] > 0) { nu[0] = '+'; fmt_int(nu + 1, t->micro[ui.cursor]); }
        sheet_bar(H_GRAPH - 16, SHEET_N, val, ui.sheet - 1u, TE_DIM[song.sel & 3u]);
    }
}
UI_SMALL static void graph_scale(const track_t *t, uint16_t c)
{
    static const uint8_t BLACK[12] = {0, 1, 0, 1, 0, 0, 1, 0, 1, 0, 1, 0};
    uint32_t i, mask = scale_mask(t);
    for (i = 0; i < 12u; i++) {
        uint32_t deg = (i + 12u - (uint32_t)t->p[P_ROOT]) % 12u;
        int32_t x = 6 + (int32_t)i * 19;
        uint16_t col = (mask >> deg) & 1u ? (deg == 0u ? C_WHITE : c) : C_DIM;
        cv_rect(x, BLACK[i] ? 10 : 40, 16, 1, col);
        cv_rect(x + 7, BLACK[i] ? 10 : 40, 1, 40, col);
    }
}

UI_SMALL static void graph_fx(const track_t *t, uint16_t c)
{
    uint32_t i;
    for (i = 0; i < 4u; i++) {
        int32_t h = t->p[P_DIST + i] * 80 / 127, x = (int32_t)i * 60 + 28;
        cv_rect(x, 10, 1, 80, C_LINE);
        cv_rect(x, 90 - h, 1, h, c);
        cv_rect(x - 3, 90 - h, 7, 1, c);
    }
}
/* SLICER page: the pattern's 16 steps, a 'x' step a full bar; a '.' step: GATE a bar as high as
 * it stays open (DEPTH), STUT hatched (it repeats the last 'x'); the step playing underlined.
 * Grey when the SLICER is OFF. */
UI_SMALL static void graph_slicer(const track_t *t, uint16_t c)
{
    uint32_t i, pat = sl_pattern(t), mode = (uint32_t)t->p[P_SLCR], cur = sl[t - trk].idx;
    int32_t open = 70 - t->p[P_SLDEPTH] * 70 / 127;      /* px a closed GATE step keeps */
    uint16_t col = mode == SL_OFF ? C_DIM : c;
    for (i = 0; i < 16u; i++) {
        int32_t x = 4 + (int32_t)i * 14 + (int32_t)(i / 4u) * 2, y;
        if ((pat >> i) & 1u) {
            cv_rect(x, 10, 11, 70, col);
        } else if (mode == SL_STUT) {
            for (y = 10; y < 80; y += 4)
                cv_rect(x, y, 11, 1, col);
        } else {
            cv_rect(x, 79, 11, 1, C_LINE);
            if (open)
                cv_rect(x, 80 - open, 11, open, C_DIM);
        }
        if (mode != SL_OFF && i == cur)
            cv_rect(x, 85, 11, 3, C_WHITE);
    }
}
UI_SMALL static uint32_t steps_hash(const track_t *t)
{
    uint32_t h = 2166136261u, i;
    for (i = 0; i < NSTEP; i++) {
        const step_t *st = &t->step[i];
        h = (h ^ (st->note[0] + st->n * 128u + st->time * 1024u + st->flags * 4096u + st->note[1] * 65536u)) *
            16777619u;
    }
    return h;
}

UI_SMALL static uint32_t str_hash(uint32_t h, const char *s)
{
    while (*s)
        h = (h ^ (uint8_t)*s++) * 16777619u;
    return h;
}

/* a page drawn with its values large (graph_big) */
UI_SMALL static int big_page(const page_t *pg)            /* (2.6: the INSERT pages too: their middle stayed empty) */
{
    return (pg->graph == GR_NONE || pg->graph == GR_INS) && pg->scope != SC_SONG && pg->scope != SC_DRUM;
}
static uint8_t vary_dice_t, vary_dice_face;          /* fm1: the DICE tumble (graph_vary) */
UI_SMALL static uint32_t graph_signature(void)
{
    const page_t *pg = cur_page();
    const track_t *t = TSEL;
    uint32_t h = 2166136261u, i;
    if (ui.hot_t && settings.zoom)
        h = str_hash(str_hash(str_hash(h ^ 0x5555u, ui.focus_v), ui.focus_l), ui.focus_u);
    if (!ui.home && big_page(pg))                    /* the big values: as the columns show them */
        for (i = 0; i < 4u; i++)
            h = str_hash(str_hash(str_hash(h ^ ui.big_c[i] * 31u, ui.big_v[i]), ui.big_l[i]), ui.big_u[i]);
    if (ui.home)
        return h ^ (ui.frame / 2u);                  /* scope: redraw every other frame */
    h ^= (uint32_t)pg->graph * 131u + TSEL->eng_req + song.sel * 7777u;
    for (i = 0; i < P_COUNT; i++)
        h = (h ^ (uint32_t)t->p[i]) * 16777619u;
    h ^= (uint32_t)TSEL->preset * 7u + (uint32_t)song.g[G_SLOT] * 13u + TSEL->user * 257u + up_gen * 7919u + ui.uslot * 104729u;
    {   /* (2.7) the favourites: the PRESETS list and its FAV column */
        uint32_t q;
        for (q = 0; q < FAV_N; q++) h = h * 31u + fav[q];
    }
    if (pg->graph == GR_SLCR && t->p[P_SLCR])        /* the SLICER's step playing */
        h ^= (sl[song.sel].idx + 1u) * 2654435761u;
    if (pg->graph == GR_SLOTS)                       /* (a checksum over each slot) */
        for (i = 0; i < 4u; i++)
            h ^= (uint32_t)project_used(i) << (20u + i);
    if (pg->graph == GR_VARY) {                       /* fm1: animated while SPICE or MUTATE is up; the pattern, the pass */
        uint32_t anim = t->p[P_SPICE] || t->p[P_SMUT] || song.playing || vary_dice_t;   /* (scroll, dice) */
        h ^= (anim ? ui.frame / 2u + 1u : 0u) * 2654435761u + steps_hash(t) + t->pass * 7919u + vary_seed[song.sel % NTRK] * 31u +
             (song.playing ? t->seq_idx + 1u : 0u) * 104729u;
    }
    if (pg->graph == GR_STEPS || pg->graph == GR_ROLL) {
        uint32_t ph = song.playing ? t->seq_idx : 0xFFFFu;
        if (pg->graph == GR_ROLL)                    /* (2.7.2 NOTES: the note under edit, the zoom, the sheet) */
            h ^= ui.note_k * 104729u + ui.zoom * 7u + ui.sheet * 977u + (uint32_t)t->micro[ui.cursor] * 31337u +
                 step_fill(t, ui.cursor) * 3u + last_note * 65537u;
        h ^= steps_hash(t) + ph * 31u + ui.cursor * 7919u;
    }
    return h;
}
/* preset browser: the list by kind (ui.c BANK), the current one in white */
UI_SMALL static void graph_browse(void)
{
    uint32_t total, cur = preset_pos(&total), e, k;
    int32_t row;
    if (!total)
        return;
    for (row = -3; row <= 3; row++) {
        int32_t y = 4 + (row + 3) * 17;
        char tag[5], nm[13];
        int sel = row == 0;
        uint32_t n = (cur + total * 4u + (uint32_t)row) % total;
        e = preset_at(n, &k);
        if (e == NENGINES) {                             /* user preset: "U07" and its name */
            up_slot_label(tag, k);
            up_name(k, nm);
        } else {                                         /* its kind: BASS, KEYS, PAD... */
            str_cpy(tag, preset_kind(n), sizeof tag);
            str_cpy(nm, ENGINES[e]->presets[k].name, sizeof nm);
        }
        if (sel)
            cv_rect(4, y + 6, 3, 3, C_WHITE);
        cv_text(14, y, &FONT_S, tag, sel ? C_GRAY : C_DIM);
        cv_text(54, y, &FONT_S, nm, sel ? C_WHITE : C_GRAY);
    }
}

/* user preset slots around the selected one: "U07  NAME" / EMPTY, the selected one in white */
UI_SMALL static void graph_user(void)
{
    int32_t row, first = clamp((int32_t)ui.uslot - 3, 0, UP_SLOTS - 7);
    for (row = 0; row < 7; row++) {
        uint32_t k = (uint32_t)(first + row);
        int32_t y = 4 + row * 17;
        char tag[4], nm[13];
        int sel = k == ui.uslot, used = up_used(k);
        up_slot_label(tag, k);
        if (used)
            up_name(k, nm);
        else
            str_cpy(nm, "EMPTY", sizeof nm);
        if (sel)
            cv_rect(4, y + 6, 3, 3, C_WHITE);
        cv_text(14, y, &FONT_S, tag, sel ? C_WHITE : C_GRAY);
        cv_text(54, y, &FONT_S, nm, used ? (sel ? C_WHITE : C_HI) : C_DIM);
    }
}

/* the sections A..D (the four slots): used / empty, the selected one in white */
UI_SMALL static void graph_slots(void)
{
    uint32_t i;
    for (i = 0; i < 4u; i++) {
        int32_t y = 8 + (int32_t)i * 26;
        char b[4];
        int sel = (int32_t)i + 1 == song.g[G_SLOT];
        b[0] = (char)('A' + i);
        b[1] = 0;
        if (sel)
            cv_rect(4, y + 6, 3, 3, C_WHITE);
        cv_text(14, y, &FONT_S, b, sel ? C_WHITE : C_GRAY);
        cv_text(40, y, &FONT_S, project_used(i) ? "USED" : "EMPTY", project_used(i) ? (sel ? C_WHITE : C_HI) : C_DIM);
    }
}

/* TRACKS page: four channel strips (mixer style), one under each column: number +
 * REC / ARM / MUTE, the sound's short name, then a level fader with the output meter
 * (note activity), the pattern over its LEN (time running down; bar width = notes in
 * the step) and the play head. The selected track is drawn bright. Every part is
 * its own small canvas with its own signature: while the transport runs only the
 * head markers and the meters move. (No ZOOM focus here.) */
#define TS_HEAD_Y (Y_GRAPH + 2)
#define TS_NAME_Y (Y_GRAPH + 20)
#define TS_Y (Y_GRAPH + 38)
#define TS_H 84                                      /* body: rows Y_GRAPH + 38 .. + 121 */
static struct {
    uint32_t head[NTRK], name[NTRK], fader[NTRK], ov[NTRK], mark[NTRK];
    uint8_t meter[NTRK];
} ts;

UI_SMALL static int32_t meter_px(int32_t a)                   /* |sample| (Q15) -> px: 6 dB = TS_H / 10 */
{
    int32_t lg = 0, v;
    if (a < 64)
        return 0;
    while ((a >> lg) > 1)
        lg++;
    v = lg * 8 + (((a << 3) >> lg) & 7);             /* 8 log2(a): 48 (-54 dB) .. 128 (+6 dB) */
    return clamp((v - 48) * (TS_H - 2) / 80, 0, TS_H - 2);
}

UI_SMALL static uint32_t trk_level(uint32_t c)                /* LEVEL 0..127 (the drum track: GLO > DRUMS LEVEL) */
{
    return (uint32_t)(c == TRK_DRUM ? song.g[G_DRLVL] : trk[c].p[P_LEVEL]) & 127u;
}

UI_SMALL static void trk_short_name(uint32_t c, char *b)      /* the track's sound, b holds 13 */
{
    const track_t *t = &trk[c];
    const engine_t *e = ENGINES[t->eng_req % NENGINES];
    if (c == TRK_DRUM)
        str_cpy(b, "DRUM", 13);
    else if (user_of(t) < UP_SLOTS)
        up_name(user_of(t), b);
    else if (e->npresets)
        str_cpy(b, e->presets[t->preset % e->npresets].name, 13);
    else
        str_cpy(b, e->name, 13);
}

UI_SMALL static void draw_tracks(void)
{
    uint32_t c;
    if (ui.force) {
        lcd_fill(0, Y_GRAPH, 240, H_GRAPH, C_BLACK);
        for (c = 0; c < NTRK; c++)
            ts.meter[c] = 0;
    }
    for (c = 0; c < NTRK; c++) {
        track_t *t = &trk[c];
        uint32_t x0 = c * 60u + 4u, sel = c == song.sel, lvl = trk_level(c), mute = !lvl || t->p[P_MUTE];
        uint32_t arm = (song.rec >> c) & 1u, st = arm ? (song.playing ? 1u : 2u) : mute ? 3u : 0u, sig;
        uint32_t len = t->p[P_SLEN] > 0 ? (uint32_t)t->p[P_SLEN] : 1u, row = 0xFFFFu;
        int32_t pk, m;
        char b[16];
        if (c == TRK_DRUM) {
            pk = drums.peak;
            drums.peak = 0;
        } else {
            pk = t->peak;
            t->peak = 0;
        }
        /* head: number (white = selected), REC / ARM / MUTE */
        sig = 1u + sel + st * 2u;
        if (ui.force || sig != ts.head[c]) {
            ts.head[c] = sig;
            b[0] = (char)('1' + c);
            b[1] = 0;
            cv_begin(54, 16, C_BLACK);
            cv_text(0, 0, &FONT_S, b, sel ? C_WHITE : C_GRAY);
            if (sel)
                cv_rect(0, 15, 8, 1, C_WHITE);
            if (st == 1u || st == 2u) {
                cv_rect(14, 5, 6, 6, st == 1u ? C_WHITE : C_AMB);
                cv_text(24, 0, &FONT_S, st == 1u ? "REC" : "ARM", st == 1u ? C_WHITE : C_AMB);
            } else if (st) {
                cv_text(14, 0, &FONT_S, "MUTE", C_DIM);
            }
            cv_blit(x0, TS_HEAD_Y);
        }
        /* the sound: preset name (user preset, DRUM), cut to the column */
        trk_short_name(c, b);
        while (b[0] && text_w(&FONT_S, b) > 54)
            b[str_len(b) - 1u] = 0;
        sig = str_hash(2u + sel, b);
        if (ui.force || sig != ts.name[c]) {
            ts.name[c] = sig;
            cv_begin(54, 16, C_BLACK);
            cv_text(0, 0, &FONT_S, b, sel ? C_HI : C_DIM);
            cv_blit(x0, TS_NAME_Y);
        }
        /* fader (LEVEL) + meter of the output */
        m = mute ? 0 : meter_px(pk);
        if (m < ts.meter[c] - 3)
            m = ts.meter[c] - 3;                     /* falls ~20 dB/s */
        ts.meter[c] = (uint8_t)(m < 0 ? 0 : m);
        sig = 1u + lvl + ts.meter[c] * 128u + sel * 65536u + (sel && ui.hot_t && ui.hot_col == 1u) * 131072u +
              (t->p[P_MUTE] != 0) * 262144u;
        if (ui.force || sig != ts.fader[c]) {
            int32_t fy = (int32_t)(TS_H - 2u) - (int32_t)lvl * (TS_H - 4) / 127;
            ts.fader[c] = sig;
            cv_begin(12, TS_H, C_BLACK);
            cv_rect(3, 0, 1, TS_H, C_LINE);
            if (lvl) {
                cv_rect(2, fy, 3, TS_H - fy, C_DIM);
                cv_rect(0, fy - 1, 7, 2, (sig & 131072u) ? C_WHITE : sel ? C_HI : C_GRAY);
            } else {
                cv_rect(0, TS_H - 2, 7, 2, C_DIM);
            }
            if (ts.meter[c])
                cv_rect(9, TS_H - ts.meter[c], 3, ts.meter[c], C_AMB);
            cv_blit(x0, TS_Y);
        }
        /* the pattern: one band per step over LEN, a note step as wide as its notes */
        sig = steps_hash(t) * 31u + len * 7u + sel;
        if (ui.force || sig != ts.ov[c]) {
            uint32_t i;
            ts.ov[c] = sig;
            cv_begin(34, TS_H, C_BLACK);
            cv_rect(17, 0, 1, TS_H, C_LINE);
            for (i = 0; i < len; i++) {
                const step_t *s = &t->step[i];
                int32_t r0 = (int32_t)(i * TS_H / len), r1 = (int32_t)((i + 1u) * TS_H / len), h = r1 - r0;
                if (h > 2)
                    h--;                             /* a gap between steps when there is room */
                if (h < 1)
                    h = 1;
                if (step_on(s)) {
                    int32_t w = 2 + 6 * (int32_t)s->n;
                    cv_rect(17 - w / 2, r0, w, h, (s->flags & SF_ACCENT) && sel ? C_WHITE : sel ? C_HI : C_GRAY);
                } else if (s->time == ST_TIE) {
                    cv_rect(16, r0, 3, r1 - r0, C_DIM);
                }
            }
            cv_blit(x0 + 14u, TS_Y);
        }
        /* play head: a small arrow right of the pattern (white while recording) */
        if (song.playing)
            row = ((t->seq_idx % len) * 2u + 1u) * TS_H / (2u * len);
        sig = 1u + row + (st == 1u) * 65536u;
        if (ui.force || sig != ts.mark[c]) {
            int32_t i;
            ts.mark[c] = sig;
            cv_begin(5, TS_H, C_BLACK);
            if (row != 0xFFFFu)
                for (i = -2; i <= 2; i++) {
                    int32_t w = 5 - 2 * (i < 0 ? -i : i);
                    cv_rect(5 - w, (int32_t)row + i, w, 1, st == 1u ? C_WHITE : C_AMB);
                }
            cv_blit(x0 + 49u, TS_Y);
        }
    }
}

/* oscilloscope of the output, triggered on a rising zero crossing */
#include "scratch.h"                                /* sloop-lab: the snapshot in the main loop's shared scratch */
_Static_assert(sizeof main_scratch.snap == SCOPE_N * sizeof(int16_t), "the scratch holds the snapshot");
UI_SMALL static void graph_scope(uint16_t c)
{
    int16_t *snap = main_scratch.snap;
    uint32_t w = scope_w, i, trig = 0;
    int32_t py = 50, x, peak = 1500;
    for (i = 0; i < SCOPE_N; i++) {
        snap[i] = scope_buf[(w + i) & (SCOPE_N - 1u)];
        if (snap[i] > peak)
            peak = snap[i];
        else if (-snap[i] > peak)
            peak = -snap[i];
    }
    for (i = 1; i < SCOPE_N - 240u; i++)
        if (snap[i - 1] < 0 && snap[i] >= 0) {
            trig = i;
            break;
        }
    cv_line(0, 50, 239, 50, C_LINE);
    for (x = 0; x < 240; x++) {
        int32_t y = 50 - snap[trig + (uint32_t)x] * 44 / peak;   /* auto-scaled */
        if (x)
            cv_line(x - 1, py, x, y, c);
        py = y;
    }
}

/* SLOOP 2.4: a page without a graph (EDIT, VOICE, the DEST pages, GLOBAL, MASTER, SYSTEM...): its values
 * large in the empty space, 2 x 2 as the knobs (KNOB 1 2 / KNOB 3 4), the one turned in white; one value
 * alone (FILTER) across the width. The columns (draw_columns, drawn first) fill ui.big_* */
UI_SMALL static void graph_big(void)
{
    uint32_t c, n = 0;
    for (c = 0; c < 4u; c++)
        n += ui.big_l[c][0] != 0;
    if (n > 1u) {
        cv_rect(119, 6, 1, 112, C_LINE);
        cv_rect(6, 62, 228, 1, C_LINE);
    }
    for (c = 0; c < 4u; c++) {
        int32_t x0 = c & 1u ? 126 : 6, y0 = c & 2u ? 64 : 2, x;
        if (!ui.big_l[c][0])
            continue;
        if (n == 1u) {                                  /* one value: in the middle */
            x0 = (240 - text_w(&FONT_L, ui.big_v[c]) - (ui.big_u[c][0] ? text_w(&FONT_S, ui.big_u[c]) + 4 : 0)) / 2;
            y0 = 30;
        }
        cv_text(x0, y0 + 2, &FONT_S, ui.big_l[c], TE_COL[c & 3u]);
        x = cv_text(x0, y0 + 20, &FONT_L, ui.big_v[c], ui.big_c[c] == C_DIM ? C_DIM : ui.big_c[c] == C_WHITE ? C_WHITE : C_HI);
        if (ui.big_u[c][0])
            cv_text(x + 4, y0 + 34, &FONT_S, ui.big_u[c], C_GRAY);
    }
}


/* ------------------------------------------------- fm1: SEQ > VARY --- */
/* The page's picture, drawn from the top of the graph strip (240 x 124) and on into the footer's first row:
 *   top left    SPICE as five chilis: lit half by half with the amount, wiggling, flames over them when it is hot
 *   top right   MUTATE as a double helix: it twists faster with the amount, more of its rungs turn violet; a flash each
 *               pass it mutates
 *   below       the pattern as it will play (seq.c vary_build), a scrolling NOTES roll: the black keys' bands, the C's
 *               ruled and named, a line each beat, a brighter one each bar, the loop's start; notes as bars in the track's
 *               colour with NOTES' marks (GHOST dim, SOFT hollow, ACC a white cap). What VARY changed: a note SPICE moved
 *               (an octave) red, one MUTATE moved violet, an outline where it was and a line to it; a skipped step a red
 *               x over its outline; the bar's length the gate. Steps past the loop's end are the next pass.
 *   footer      (row 1, the step bars there are this roll's) the velocity lane: each step's bar as it plays, a tick at
 *               its stored velocity, red between the two; an ACC's white cap
 *   DICE        two dice tumble across the roll */
static const int8_t VSIN[64] = {0, 6, 12, 19, 24, 30, 36, 41, 45, 49, 53, 56, 59, 61, 63, 64, 64, 64, 63, 61, 59, 56, 53, 49, 45, 41, 36, 30, 24, 19, 12, 6, 0, -6, -12, -19, -24, -30, -36, -41, -45, -49, -53, -56, -59, -61, -63, -64, -64, -64, -63, -61, -59, -56, -53, -49, -45, -41, -36, -30, -24, -19, -12, -6};
#define VC_SPICE RGB(255, 52, 44)                 /* chili red: what SPICE changed */
#define VC_MUT RGB(196, 92, 255)                   /* violet: what MUTATE changed (no track has it) */
static const char *const CHILI[20] = {
    "......GG....", ".....GG.....", "....GG......", "...GGGGG....", "..GGGGGGG...", ".RRRRRRRR...", ".RHHRRRRRR..",
    ".RHRRRRRRR..", "..HRRRRRRR..", "..RRRRRRRRR.", "...RRRRRRRR.", "...RRRRRRRR.", "....RRRRRRR.", "....RRRRRRR.",
    ".....RRRRRR.", "......RRRRR.", ".......RRRR.", "........RRR.", ".........RR.", "..........R."};
UI_SMALL static void vary_chili(int32_t x, int32_t y, uint32_t lit, uint32_t hot)   /* lit: 0 off, 1 half, 2 on */
{
    uint32_t r, c;
    uint16_t red = lit == 2u ? (hot ? RGB(255, 40, 30) : RGB(220, 36, 28)) : lit ? RGB(120, 24, 20) : C_LINE;
    uint16_t shine = lit == 2u ? RGB(255, 150, 130) : lit ? RGB(160, 60, 50) : C_LINE;
    uint16_t grn = lit ? RGB(40, 170, 60) : C_LINE;
    for (r = 0; r < 20u; r++)
        for (c = 0; c < 12u; c++)
            if (CHILI[r][c] != '.')
                cv_pset(x + (int32_t)c, y + (int32_t)r, CHILI[r][c] == 'G' ? grn : CHILI[r][c] == 'H' ? shine : red);
}
UI_SMALL static void vary_spice_meter(const track_t *t)
{
    uint32_t sp = (uint32_t)t->p[P_SPICE], lit5 = sp * 10u / 127u, k;   /* in half chilis */
    for (k = 0; k < 5u; k++) {
        uint32_t lit = lit5 >= 2u * k + 2u ? 2u : lit5 == 2u * k + 1u ? 1u : 0u;
        int32_t x = 2 + (int32_t)k * 15, y = 4;
        if (lit && sp)                                /* the wiggle: faster and wider with the amount */
            y += VSIN[(ui.frame * (2u + sp / 24u) + k * 13u) & 63u] * (int32_t)(1u + sp / 50u) / 64;
        vary_chili(x, y, lit, sp > 100u);
        if (lit == 2u && sp > 48u) {                  /* flames */
            uint32_t f, nf = 2u + (sp - 48u) / 20u;
            for (f = 0; f < nf; f++) {
                uint32_t h = dir_hash(ui.frame / 2u * 7u + k, f);
                int32_t fx = x + 3 + (int32_t)(h % 7u), fy = y - 1 - (int32_t)((h >> 8) % 5u);
                cv_pset(fx, fy, (h >> 16) & 1u ? RGB(255, 210, 40) : RGB(255, 120, 30));
                cv_pset(fx, fy - 1, RGB(255, 160, 30));
            }
        }
    }
}
static uint32_t vary_pass_seen, vary_flash, vary_scroll;
UI_SMALL static void vary_helix(const track_t *t)
{
    uint32_t mu = (uint32_t)t->p[P_SMUT], x;
    const int32_t x0 = 84, w = 154, cy = 13, amp = 11;
    if (t->pass != vary_pass_seen) {                  /* a pass went by: it mutated */
        vary_pass_seen = t->pass;
        if (mu && song.playing)
            vary_flash = 6u;
    }
    if (vary_flash)
        vary_flash--;
    vary_scroll += mu ? 1u + mu / 20u : 0u;
    for (x = 0; x < (uint32_t)w; x++) {               /* the rungs first, the strands over them */
        uint32_t s = x + vary_scroll / 2u, a = (s * 3u) & 63u;
        int32_t y1 = cy + VSIN[a] * amp / 64, y2 = cy - VSIN[a] * amp / 64;
        if (s % 7u < 2u) {                            /* a rung, 2 px: turned (mutated) with the odds MUTATE sets */
            int turned = mu && (dir_hash(s / 7u, 0x6D75u) & 127u) < mu;
            uint16_t rc = !mu ? C_LINE : vary_flash && turned ? C_WHITE : turned ? VC_MUT : C_DIM;
            cv_line(x0 + (int32_t)x, y1, x0 + (int32_t)x, y2, rc);
        }
    }
    for (x = 0; x < (uint32_t)w; x++) {
        uint32_t s = x + vary_scroll / 2u, a = (s * 3u) & 63u;
        int32_t y1 = cy + VSIN[a] * amp / 64, y2 = cy - VSIN[a] * amp / 64, yf = VSIN[a] >= 0 ? y1 : y2, yb = VSIN[a] >= 0 ? y2 : y1;
        uint16_t cf = mu ? C_HI : C_DIM, cb = mu ? C_GRAY : C_LINE;
        cv_rect(x0 + (int32_t)x, yb, 1, 2, cb);       /* the strand behind, then the one in front (2 px) */
        cv_rect(x0 + (int32_t)x, yf, 1, 2, cf);
    }
}
/* DICE: two dice tumble across the pattern (vary_dice_t frames, set by the key) */
#define VARY_DICE_T 26u
UI_SMALL static void vary_die(int32_t cx, int32_t cy, uint32_t face, uint32_t diamond)
{
    static const uint16_t PIPS[6] = {0x010, 0x101, 0x111, 0x145, 0x155, 0x16D};   /* 3 x 3 grid, bit 0 = top left */
    int32_t r = 8, i, j, k;
    if (diamond) {                                    /* mid-tumble: on its edge */
        for (i = -r - 2; i <= r + 2; i++) {
            int32_t hw = r + 2 - (i < 0 ? -i : i);
            cv_rect(cx - hw, cy + i, 2 * hw + 1, 1, C_WHITE);
        }
        cv_pset(cx, cy, RGB(200, 30, 30));
        return;
    }
    cv_rect(cx - r, cy - r, 2 * r + 1, 2 * r + 1, C_WHITE);
    cv_rect(cx - r, cy - r, 1, 1, C_BLACK), cv_rect(cx + r, cy - r, 1, 1, C_BLACK);   /* (rounded corners) */
    cv_rect(cx - r, cy + r, 1, 1, C_BLACK), cv_rect(cx + r, cy + r, 1, 1, C_BLACK);
    for (k = 0; k < 9; k++)
        if ((PIPS[face % 6u] >> k) & 1u) {
            i = k % 3 - 1, j = k / 3 - 1;
            cv_rect(cx + i * 5 - 1, cy + j * 5 - 1, 3, 3, face % 6u == 0u ? RGB(200, 30, 30) : C_BLACK);
        }
}
UI_SMALL static void vary_dice_anim(void)
{
    uint32_t k, e = VARY_DICE_T - vary_dice_t;        /* frames since the roll */
    for (k = 0; k < 2u; k++) {
        int32_t x = 30 + (int32_t)(e * 7u) + (int32_t)k * 34, b = (int32_t)vary_dice_t * 2;
        int32_t y = 100 - (VSIN[(e * 5u + k * 9u) & 31u] < 0 ? -VSIN[(e * 5u + k * 9u) & 31u] : VSIN[(e * 5u + k * 9u) & 31u]) * b / 64 / 1;
        uint32_t settle = vary_dice_t < 6u, face = settle ? vary_dice_face + k * 3u : dir_hash(e / 2u, k) % 6u;
        vary_die(x, y > 100 ? 100 : y, face, !settle && ((e / 2u + k) & 1u));
    }
}
static uint32_t vr_idx = 0xFFFFu, vr_t0, vr_dt = 8u;   /* the scroll: the step on, the frame it came, frames a step */
static uint32_t vr_cur, vr_fr;                      /* this frame's step at the playhead and pixels past it (the footer too) */
#define VR_X0 22                                    /* the roll: left of it the C's names */
#define VR_CW 12                                    /* a step */
#define VR_PX (VR_X0 + 3 * VR_CW)                   /* the playhead, three steps in */
UI_SMALL static void vary_scroll_pos(const track_t *t)
{
    uint32_t len = trk_len(t);
    vr_cur = song.playing ? t->seq_idx % len : 0u;
    vr_fr = 0;
    if (!song.playing) {
        vr_idx = 0xFFFFu;
        return;
    }
    if (vr_cur != vr_idx) {                         /* smooth: how far into the step, from how long the last one took */
        uint32_t d = ui.frame - vr_t0;
        if (vr_idx != 0xFFFFu && d && d < 120u && vr_cur == (vr_idx + 1u) % len)
            vr_dt = d;
        vr_idx = vr_cur;
        vr_t0 = ui.frame;
    }
    vr_fr = (ui.frame - vr_t0) * VR_CW / (vr_dt ? vr_dt : 1u);
    if (vr_fr > VR_CW - 1u)
        vr_fr = VR_CW - 1u;
}
/* step r from the playhead: its index, the pass it plays in, its x; 0 if off the roll */
UI_SMALL static int vary_cell(const track_t *t, int32_t r, uint32_t *idx, uint32_t *pass, int32_t *x)
{
    int32_t len = (int32_t)trk_len(t), a = (int32_t)vr_cur + r;
    *x = VR_PX + r * VR_CW - (int32_t)vr_fr;
    *idx = (uint32_t)((a % len + len) % len);
    *pass = t->pass + (a >= len ? (uint32_t)(a / len) : 0u) - (a < 0 ? 1u : 0u);
    return *x + VR_CW > VR_X0 && *x < 240;
}
/* the colour of note j of step idx as it plays (v): red if SPICE moved it, violet if MUTATE did, else the track's colour
 * (GHOST dim) as NOTES draws it; the roll and the velocity lane under it both use it, so a note reads the same in both */
UI_SMALL static uint16_t vary_note_col(const track_t *t, uint32_t idx, const step_t *v, uint32_t j)
{
    const step_t *s = &t->step[idx % NSTEP];
    uint32_t tr = trk_index(t), m = s->note[j];
    if (tr < NPART && mut_live[tr] && t->p[P_SMUT] && mut_base[tr][idx % NSTEP][j] == s->note[j])
        m = mut_note[tr][idx % NSTEP][j];
    return v->note[j] != m ? VC_SPICE : m != s->note[j] || ((v->rat ^ s->rat) >> (2u * j) & 3u) ? VC_MUT
           : note_force(v, j) ? TE_COL[song.sel & 3u] : TE_DIM[song.sel & 3u];
}
UI_SMALL static void vary_roll(track_t *t)
{
    const int32_t Y0 = 30, YB = 121;                /* the roll's rows */
    uint32_t len = trk_len(t), i, j, idx, pass, l;
    uint16_t c = TE_COL[song.sel & 3u], cd = TE_DIM[song.sel & 3u];
    int32_t lo = 127, hi = 0, rh, r, x;
    char b[8];
    if (!is_drum(t)) {                              /* the pitch range over the whole pattern, stored and as played */
        for (i = 0; i < len; i++) {
            const step_t *s = &t->step[i];
            step_t v;
            uint32_t g;
            if (s->time != ST_NOTE)
                continue;
            if (!vary_build(t, i, t->pass, &v, &g))
                v = *s;
            for (j = 0; j < s->n; j++) {
                lo = s->note[j] < lo ? s->note[j] : lo, hi = s->note[j] > hi ? s->note[j] : hi;
                if (v.time == ST_NOTE)
                    lo = v.note[j] < lo ? v.note[j] : lo, hi = v.note[j] > hi ? v.note[j] : hi;
            }
        }
        if (hi < lo)
            lo = 60, hi = 60;
        if (hi - lo < 11) {
            lo = clamp((lo + hi) / 2 - 6, 0, 115);
            hi = lo + 11;
        }
        lo = clamp(lo - 1, 0, 127), hi = clamp(hi + 1, 0, 127);
        rh = (YB - Y0) / (hi - lo + 1);
        if (rh < 2)
            rh = 2;
        for (i = (uint32_t)lo; i <= (uint32_t)hi; i++) {   /* rows: the black keys' bands, the C's ruled and named */
            int32_t y = YB - ((int32_t)i - lo + 1) * rh;
            uint32_t pc = i % 12u;
            if (y < Y0)
                continue;
            if ((0x54Au >> pc) & 1u)
                cv_rect(VR_X0, y, 240 - VR_X0, rh, TE_G1);
            if (!pc) {
                note_name(b, i);
                cv_text(0, y + rh / 2 - 6, &FONT_S, b, C_DIM);
                cv_rect(VR_X0, y + rh - 1, 240 - VR_X0, 1, C_GRAY);
            }
        }
    } else {
        rh = 0;
    }
    for (r = -4; r <= 18; r++)                       /* a line each beat, brighter each bar, the loop's start brightest */
        if (vary_cell(t, r, &idx, &pass, &x) && x >= VR_X0 && idx % 4u == 0u)
            cv_rect(x, Y0, 1, YB - Y0, idx == 0u ? C_AMB : idx % 16u ? C_DIM : C_GRAY);
    if (is_drum(t)) {                               /* a row per sound in the pattern, a hit's size its level */
        uint32_t used = 0, rows = 0, row[DRUM_LANES];
        int32_t dh;
        for (i = 0; i < len; i++)
            used |= dstep_mask(&t->dstep[i]);
        for (l = 0; l < DRUM_LANES; l++)
            if ((used >> l) & 1u)
                row[l] = rows++;
        if (rows) {
            dh = (YB - Y0) / (int32_t)rows > 16 ? 16 : (YB - Y0) / (int32_t)rows;
            for (r = -4; r <= 18; r++) {
                const dstep_t *s;
                dstep_t v, mm;
                int32_t cx;
                if (!vary_cell(t, r, &idx, &pass, &x))
                    continue;
                s = &t->dstep[idx];
                vary_dmut(t, idx, &mm);
                if (!vary_dbuild(t, idx, pass, &v))
                    v = mm;
                cx = x + VR_CW / 2;
                for (l = 0; l < DRUM_LANES; l++) {
                    int32_t cy = Y0 + (int32_t)row[l] * dh + dh / 2, sz, k;
                    uint32_t lv, lvm, ins = (uint32_t)dstep_has(s, l), inm = (uint32_t)dstep_has(&mm, l), rt, rt0;
                    uint16_t col, xc;
                    if ((!ins && !inm) || cx < VR_X0 || !((used >> l) & 1u))
                        continue;
                    if (!inm || !dstep_has(&v, l)) {  /* gone: its outline, an x (violet: MUTATE took it, red: SPICE) */
                        xc = !inm ? VC_MUT : VC_SPICE;
                        cv_rect(cx - 3, cy - 3, 7, 1, C_GRAY), cv_rect(cx - 3, cy + 3, 7, 1, C_GRAY);
                        cv_rect(cx - 3, cy - 3, 1, 7, C_GRAY), cv_rect(cx + 3, cy - 3, 1, 7, C_GRAY);
                        cv_line(cx - 3, cy - 3, cx + 3, cy + 3, xc), cv_line(cx - 3, cy + 3, cx + 3, cy - 3, xc);
                        continue;
                    }
                    lv = dstep_lvl(&v, l);
                    lvm = dstep_lvl(&mm, l);
                    sz = lv == LV_GHOST ? 3 : lv == LV_SOFT ? 5 : lv == LV_HARD ? 9 : 7;
                    if (sz > dh - 2)
                        sz = dh - 2 < 2 ? 2 : dh - 2;
                    col = !ins ? VC_MUT                                   /* MUTATE added it */
                        : lv != lvm ? VC_SPICE                            /* SPICE moved its level */
                        : lvm != dstep_lvl(s, l) ? VC_MUT                 /* MUTATE did */
                        : lv == LV_GHOST ? cd : c;
                    if (col == VC_SPICE || col == VC_MUT)               /* changed: in a white frame (the track is orange) */
                        cv_rect(cx - sz / 2 - 1, cy - sz / 2 - 1, sz + 2, sz + 2, C_WHITE);
                    cv_rect(cx - sz / 2, cy - sz / 2, sz, sz, col);
                    if (lv == LV_SOFT && col == c && sz > 3)
                        cv_rect(cx - sz / 2 + 1, cy - sz / 2 + 1, sz - 2, sz - 2, C_BLACK);
                    rt = dstep_rat(&v, l);                              /* a ratchet: a dot a hit, over it */
                    rt0 = ins ? dstep_rat(s, l) : 0u;
                    for (k = 0; k <= (int32_t)rt && rt; k++)
                        cv_rect(cx - 3 * (int32_t)rt / 2 + 3 * k - 1, cy - sz / 2 - 4, 2, 2, rt != rt0 ? VC_MUT : C_WHITE);
                }
            }
        }
    } else {
        for (r = -6; r <= 18; r++) {                 /* the notes: from further left, a long one reaches in */
            const step_t *s;
            step_t v;
            uint32_t g, n;
            int32_t xa, xb, xe;
            if (!vary_cell(t, r, &idx, &pass, &x))
                if (x >= 240)
                    continue;
            s = &t->step[idx];
            if (s->time != ST_NOTE || !s->n)
                continue;
            if (!vary_build(t, idx, pass, &v, &g))
                v = *s, g = 128u;
            n = note_len(t, idx);
            xa = x + 1;
            xb = x + (int32_t)n * VR_CW - 1;               /* stored length */
            xe = xa + (xb - xa) * (int32_t)g / 128;        /* as played (SPICE's gate) */
            if (xe < xa + 2)
                xe = xa + 2;
            if (xb <= VR_X0)
                continue;
            for (j = 0; j < s->n; j++) {
                int32_t y0 = YB - ((int32_t)s->note[j] - lo + 1) * rh + 1, y1, xl = xa < VR_X0 ? VR_X0 : xa;
                uint32_t f;
                uint16_t col;
                if (v.time != ST_NOTE) {              /* skipped: its outline, a red x */
                    cv_rect(xl, y0, xb - xl, 1, C_GRAY), cv_rect(xl, y0 + rh - 2, xb - xl, 1, C_GRAY);
                    if (xa >= VR_X0)
                        cv_rect(xa, y0, 1, rh - 1, C_GRAY);
                    cv_rect(xb - 1, y0, 1, rh - 1, C_GRAY);
                    if (j == 0u && xa >= VR_X0) {
                        int32_t cx = xa + 5, cy = y0 + rh / 2;
                        cv_line(cx - 3, cy - 3, cx + 3, cy + 3, VC_SPICE), cv_line(cx - 2, cy - 3, cx + 4, cy + 3, VC_SPICE);
                        cv_line(cx - 3, cy + 3, cx + 3, cy - 3, VC_SPICE), cv_line(cx - 2, cy + 3, cx + 4, cy - 3, VC_SPICE);
                    }
                    continue;
                }
                y1 = YB - ((int32_t)v.note[j] - lo + 1) * rh + 1;
                f = note_force(&v, j);
                col = vary_note_col(t, idx, &v, j);
                if (y1 != y0) {                       /* moved: an outline where it was, a line to where it is */
                    cv_rect(xl, y0, xb - xl, 1, C_GRAY), cv_rect(xl, y0 + rh - 2, xb - xl, 1, C_GRAY);
                    if (xa >= VR_X0)
                        cv_rect(xa, y0, 1, rh - 1, C_GRAY);
                    cv_rect(xb - 1, y0, 1, rh - 1, C_GRAY);
                    if (xa + 3 >= VR_X0)
                        cv_line(xa + 3, y0 + rh / 2, xa + 3, y1 + rh / 2, col);
                }
                cv_rect(xl, y1, xe - xl, rh - 1, col);
                {                                     /* a ratchet: the bar cut into its hits */
                    int32_t rt = (int32_t)((v.rat >> (2u * j)) & 3u), h, gx;
                    for (h = 1; h <= rt; h++) {
                        gx = xa + (xe - xa) * h / (rt + 1);
                        if (gx > xl && gx < xe - 1)
                            cv_rect(gx, y1, 1, rh - 1, C_BLACK);
                    }
                }
                if (f == 1u && rh > 4 && xe - xl > 2)  /* SOFT: hollow (NOTES) */
                    cv_rect(xl + 1, y1 + 1, xe - xl - 2, rh - 3, C_BLACK);
                if (f == 4u)                          /* ACC: a white cap */
                    cv_rect(xl, y1, xe - xl, 2, C_WHITE);
            }
        }
    }
    cv_rect(VR_PX + VR_CW / 2, Y0, 1, YB - Y0, C_HI);   /* the playhead */
    cv_rect(VR_PX + VR_CW / 2 - 2, Y0, 5, 2, C_HI);
}
/* the velocity lane, in the footer's first row (drawn there with cv_oy pulling the graph's rows up). Each note bar is
 * drawn as the roll draws it (the same start, length, colour, GHOST dim, SOFT hollow, ACC white cap): only its height,
 * the velocity it plays at, differs. A velocity SPICE changed: a grey outline at the stored height (the roll's "where it
 * was"); a skipped step: that outline and a red x. Drum track: each step's loudest hit, its level as a NOTES force. */
UI_SMALL static void vary_vel_lane(track_t *t, int32_t yb, int32_t h)
{
    int32_t r, x;
    uint32_t idx, pass, j, l;
    uint16_t c = TE_COL[song.sel & 3u], cd = TE_DIM[song.sel & 3u];
    cv_text(0, yb - 13, &FONT_S, "VEL", C_DIM);
    cv_rect(VR_X0, yb, 240 - VR_X0, 1, C_LINE);
    for (r = -6; r <= 18; r++) {
        uint32_t v0 = 0, v1 = 0, f = 2u, skip = 0, n = 1, g = 128u;
        int32_t h0, h1, xa, xb, xe, xl;
        uint16_t col = c, frame = 0;
        vary_cell(t, r, &idx, &pass, &x);
        if (x >= 240)
            continue;
        if (is_drum(t)) {
            const dstep_t *s = &t->dstep[idx];
            dstep_t v;
            uint32_t l0 = 0, l1 = 0;
            dstep_t mm;
            vary_dmut(t, idx, &mm);
            if (!dstep_mask(s) && !dstep_mask(&mm))
                continue;
            if (!vary_dbuild(t, idx, pass, &v))
                v = mm;
            for (l = 0; l < DRUM_LANES; l++) {
                if ((dstep_mask(s) >> l) & 1u) {
                    uint32_t a = lvl_vel(dstep_lvl(s, l), 100);
                    if (a > v0) v0 = a, l0 = l;
                }
                if ((dstep_mask(&v) >> l) & 1u) {
                    uint32_t a = lvl_vel(dstep_lvl(&v, l), 100);
                    if (a > v1) v1 = a, l1 = l;
                }
            }
            skip = !v1;
            if (!skip) {
                uint32_t lv = dstep_lvl(&v, l1);
                f = lv == LV_GHOST ? 0u : lv == LV_SOFT ? 1u : lv == LV_HARD ? 3u : 2u;
                col = !dstep_has(s, l1) ? VC_MUT                 /* (the drum roll's colours, in a white frame) */
                    : lv != dstep_lvl(&mm, l1) ? VC_SPICE
                    : dstep_lvl(&mm, l1) != dstep_lvl(s, l1) ? VC_MUT
                    : f ? c : cd;
                frame = col == VC_SPICE || col == VC_MUT || v1 != v0;
                if (frame && col != VC_MUT && col != VC_SPICE)
                    col = VC_SPICE;
            }
        } else {
            const step_t *s = &t->step[idx];
            step_t v;
            uint32_t jl = 0;
            if (s->time != ST_NOTE || !s->n)
                continue;
            if (!vary_build(t, idx, pass, &v, &g))
                v = *s, g = 128u;
            for (j = 0; j < s->n; j++)
                v0 = step_vel(s, j) > v0 ? step_vel(s, j) : v0;
            skip = v.time != ST_NOTE;
            if (!skip) {
                for (j = 0; j < v.n; j++)
                    if (step_vel(&v, j) > v1)
                        v1 = step_vel(&v, j), jl = j;
                f = note_force(&v, jl);
                col = vary_note_col(t, idx, &v, jl);
            }
            n = note_len(t, idx);
        }
        xa = x + 1;
        xb = x + (int32_t)n * VR_CW - 1;
        xe = xa + (xb - xa) * (int32_t)g / 128;
        xe = xe < xa + 2 ? xa + 2 : xe;
        if (xb <= VR_X0)
            continue;
        xl = xa < VR_X0 ? VR_X0 : xa;
        h0 = (int32_t)v0 * h / 127, h1 = (int32_t)v1 * h / 127;
        h0 = h0 < 2 ? 2 : h0, h1 = h1 < 2 ? 2 : h1;
        if (skip || v1 != v0) {                       /* where it was: a grey outline at the stored velocity */
            cv_rect(xl, yb - h0, xb - xl, 1, C_GRAY);
            if (xa >= VR_X0)
                cv_rect(xa, yb - h0, 1, h0, C_GRAY);
            cv_rect(xb - 1, yb - h0, 1, h0, C_GRAY);
        }
        if (skip) {
            if (xa >= VR_X0) {
                int32_t cx = xa + 5, cy = yb - h0 / 2;
                cv_line(cx - 3, cy - 3, cx + 3, cy + 3, VC_SPICE), cv_line(cx - 2, cy - 3, cx + 4, cy + 3, VC_SPICE);
                cv_line(cx - 3, cy + 3, cx + 3, cy - 3, VC_SPICE), cv_line(cx - 2, cy + 3, cx + 4, cy - 3, VC_SPICE);
            }
            continue;
        }
        if (frame)
            cv_rect(xl - 1, yb - h1 - 1, xe - xl + 2, h1 + 1, C_WHITE);
        cv_rect(xl, yb - h1, xe - xl, h1, col);
        if (f == 1u && h1 > 3 && xe - xl > 2)         /* SOFT: hollow */
            cv_rect(xl + 1, yb - h1 + 1, xe - xl - 2, h1 - 2, C_BLACK);
        if (f == 4u)                                  /* ACC: a white cap */
            cv_rect(xl, yb - h1, xe - xl, 2, C_WHITE);
    }
    cv_rect(VR_PX + VR_CW / 2, yb - h, 1, h, C_HI);
}
UI_SMALL static void graph_vary(track_t *t)
{
    vary_scroll_pos(t);
    vary_spice_meter(t);
    vary_helix(t);
    vary_roll(t);
    if (vary_dice_t) {
        vary_dice_anim();
        vary_dice_t--;
    }
}

UI_SMALL static void draw_graph(void)
{
    const page_t *pg = cur_page();
    const track_t *t = TSEL;
    uint16_t c = TE_COL[song.sel & 3u];               /* LIVE: the curves in the track's colour */
    uint32_t sig, top, drum_note = !ui.home && is_drum(t) && !page_for_drum(pg);
    if (!ui.home && pg->graph == GR_TRK) {
        draw_tracks();
        ui.graph_top = 1;                            /* the next graph draws its top rows again */
        return;
    }
    sig = graph_signature();
    if (!ui.force && sig == ui.graph_sig)
        return;
    ui.graph_sig = sig;
    cv_begin(240, H_GRAPH, C_BLACK);
    cv_oy = G_OY;
    if (ui.home) {
        graph_scope(c);
    } else if (drum_note) {                          /* a page the drum track has no use for */
        static const char *const L[2] = {"DRUM TRACK", "SEQ  TRACKS  GLO DRUMS"};
        cv_text((240 - text_w(&FONT_S, L[0])) / 2, 26, &FONT_S, L[0], C_HI);
        cv_text((240 - text_w(&FONT_S, L[1])) / 2, 52, &FONT_S, L[1], C_DIM);
    } else {
        switch (pg->graph) {
        case GR_ADSR:
            graph_adsr(t, c);
            break;
        case GR_LFO:
            graph_lfo(t, c);
            break;
        case GR_STEPS:
            graph_steps(t, c);
            break;
        case GR_ROLL:
            cv_oy = 0;
            graph_roll(t, c);
            break;
        case GR_SCALE:
            graph_scale(t, c);
            break;
        case GR_FX:
            graph_fx(t, c);
            break;
        case GR_SLCR:
            graph_slicer(t, c);
            break;
        case GR_VARY:                                /* fm1: chilis, helix, the pattern as it plays (from the top) */
            cv_oy = 0;
            graph_vary(TSEL);
            break;
        case GR_BROWSE:
            cv_oy = 0;
            graph_browse();
            break;
        case GR_SLOTS:
            cv_oy = 0;
            graph_slots();
            break;
        case GR_USER:
            cv_oy = 0;
            graph_user();
            break;
        default:
            if (big_page(pg)) {
                cv_oy = 0;
                graph_big();
            }
            break;
        }
    }
    top = !ui.home && !drum_note && (pg->graph == GR_BROWSE || pg->graph == GR_SLOTS || pg->graph == GR_USER ||
                                     pg->graph == GR_ROLL || pg->graph == GR_VARY || big_page(pg));   /* these draw from the top */
    cv_oy = 0;
    if (ui.hot_t && settings.zoom && !(top && (big_page(pg) || pg->graph == GR_ROLL || pg->graph == GR_VARY) && !drum_note)) {   /* (the big values show it already) */                 /* focus (menu ZOOM): the touched value, large and white */
        int32_t x;
        top = 1;
        cv_rect(0, 0, 150, 50, C_BLACK);
        cv_text(4, 0, &FONT_S, ui.focus_l, C_GRAY);
        x = cv_text(4, 16, &FONT_L, ui.focus_v, C_WHITE);
        cv_text(x + 4, 30, &FONT_S, ui.focus_u, C_DIM);
    }
    /* graphs keep out of the top G_OY rows: skip them unless something is (or was) there */
    cv_blit_from(0, Y_GRAPH, top || ui.graph_top || ui.force ? 0u : G_OY);
    ui.graph_top = (uint8_t)top;
}

/* the page shown: its place in its family and how many (*n), as SELECT walks them (2.7: the screens of their own, SONG
 * and DRUMS, are not counted: SEQ is STEP 1/2, PATTERN 2/2; the page shown always counts) */
UI_SMALL static uint32_t page_pos(uint32_t *n)
{
    const page_t *pg = cur_page();
    uint32_t i, k = 0;
    *n = 0;
    for (i = 0; i < NPAGES; i++)
        if (PAGES[i].fam == pg->fam && (i == ui.page || (page_shown(&PAGES[i]) && PAGES[i].scope != SC_SONG &&
                                                         PAGES[i].scope != SC_DRUM))) {
            (*n)++;
            if (i == ui.page)
                k = *n;
        }
    return k;
}

/* the footer's row 2: engine icon + name, preset, page (fm1: its own, the VARY footer draws it too) */
UI_SMALL static void foot_names(const track_t *t, const char *ename, const char *pn, const char *ti)
{
    char en[10];
    int32_t x;
    (void)t;
    x = 4;
    if (FELUCCA_ICONS) {
        cv_icon(x, 21, engine_icon(ename), C_GRAY);
        x += 14;
    }
    fit(en, ename, &FONT_S, 90 - (x - 4));
    x = cv_text(x, 20, &FONT_S, en, C_HI);
    {
        char pf[16];
        int32_t room = 236 - text_w(&FONT_S, ti) - 10 - (x + 10);
        str_cpy(pf, pn, sizeof pf);
        while (pf[0] && text_w(&FONT_S, pf) > room)
            pf[str_len(pf) - 1u] = 0;
        cv_text(x + 10, 20, &FONT_S, pf, C_AMB);
    }
    cv_text(236 - text_w(&FONT_S, ti), 20, &FONT_S, ti, C_GRAY);
}
UI_SMALL static void draw_foot(void)
{
    char s[48], pn[16], ti[20];
    const track_t *t = TSEL;
    uint32_t sig;
    const page_t *pg = cur_page();
    const engine_t *e = ENGINES[TSEL->eng_req % NENGINES];
    const char *ename = is_drum(t) ? "DRUM" : e->name;
    pn[0] = 0;
    if (is_drum(t))
        str_cpy(pn, DRUM_KIT_NAMES[drum_kit()], sizeof pn);
    else if (user_of(t) < UP_SLOTS)
        up_name(user_of(t), pn);                       /* a user preset */
    else if (e->npresets)
        str_cpy(pn, e->presets[TSEL->preset % e->npresets].name, sizeof pn);
    if (ui.home) {
        str_cpy(ti, "HOME", sizeof ti);
    } else {                                           /* page title + number in its family: "ENV DEST 2/2" */
        uint32_t n, k = page_pos(&n);
        const char *pt = pg->scope == SC_ENGINE ? e->page_title[pg->id[0] != P_E0] : 0;   /* EDIT: the engine's */
        str_cpy(ti, pt ? pt : pg->title, 10);
        if (n > 1) {
            str_cpy(ti + str_len(ti), " ", 4);
            fmt_int(ti + str_len(ti), (int32_t)k);
            str_cpy(ti + str_len(ti), "/", 4);
            fmt_int(ti + str_len(ti), (int32_t)n);
        }
    }
    str_cpy(s, ename, sizeof s);
    s[str_len(s) + 1u] = 0;
    s[str_len(s)] = (char)('1' + song.sel);
    str_cpy(s + str_len(s), pn, 16);
    str_cpy(s + str_len(s), ti, sizeof ti);
    {   /* step markers: the playhead only when it is in the shown bank, the cursor only in SEQ */
        uint32_t ph = song.playing && t->seq_idx / 16u == ui.bank ? t->seq_idx : 0xFFu;
        sig = str_hash(0x9E3779B9u, s) + ph * 97u + (song.seq_mode ? ui.cursor : 0xFFu) * 3001u + steps_hash(t) +
              ui.bank * 7u + (uint32_t)t->p[P_SLEN] * 13u;
    }
    {   /* fm1: SEQ > VARY: row 1 is the roll's velocity lane, moving with it */
        uint32_t vary = !ui.home && cur_page()->graph == GR_VARY && !(is_drum(t) && !page_for_drum(cur_page()));
        if (vary)
            sig ^= (ui.frame / 2u + 1u) * 2654435761u + vary_seed[song.sel % NTRK] + t->pass * 31u;
        if (!ui.force && sig == ui.foot_sig)
            return;
        ui.foot_sig = sig;
        if (vary) {
            cv_begin(240, H_FOOT + 4u, C_BLACK);      /* from the graph's last row on (no gap between them) */
            cv_oy = -(int32_t)H_GRAPH;
            vary_vel_lane((track_t *)t, H_GRAPH + 17, 15);
            cv_oy = 4;
            foot_names(t, ename, pn, ti);
            cv_oy = 0;
            cv_blit(0, Y_FOOT - 4u);
            return;
        }
    }
    cv_begin(240, H_FOOT, C_BLACK);
    {
        uint32_t i;
        for (i = 0; i < 16u; i++) {                   /* row 1: the cursor's bank as 16 thin bars */
            uint32_t si = ui.bank * 16u + i;
            int32_t sx = 6 + (int32_t)i * 14 + (int32_t)(i / 4u) * 4;
            const step_t *st = &t->step[si];
            if (si >= (uint32_t)t->p[P_SLEN])
                continue;
            if (step_on(st))
                cv_rect(sx, 2, 2, 9, TE_COL[song.sel & 3u]);
            else
                cv_rect(sx, 10, 1, 1, C_DIM);
            if ((song.playing && si == t->seq_idx) || (song.seq_mode && si == ui.cursor))
                cv_rect(sx - 1, 13, 3, 3, C_WHITE);
        }
    }
    foot_names(t, ename, pn, ti);
    cv_blit(0, Y_FOOT);
}
UI_SMALL static void draw_columns(void)
{
    uint32_t c;
    char val[12];
    const char *unit;
    if (ui.home) {
        for (c = 0; c < 4u; c++) {
            int16_t *vp;
            const param_desc_t *d = home_param(c, &vp);
            param_format(d, *vp, val, &unit);
            draw_column(c, d->label, val, unit, VAL(c), RATIO(d, *vp), param_icon(d, *vp));
        }
        return;
    }
    if (is_drum(TSEL) && !page_for_drum(cur_page())) {   /* "DRUM TRACK" (the graph says so) */
        for (c = 0; c < 4u; c++)
            draw_column(c, "", "", "", C_HI, -1, ICON_AUTO);
        return;
    }
    if (cur_page()->scope == SC_TRK) {                 /* TRACK LEVEL LEN PAN of the selected track */
        const track_t *t = TSEL;
        uint32_t lvl = trk_level(song.sel);
        fmt_int(val, (int32_t)song.sel + 1);
        draw_column(0, "TRACK", val, "/4", VAL(0u), (int32_t)song.sel * 1000 / (NTRK - 1), ICON_AUTO);
        if (!lvl || t->p[P_MUTE]) {                    /* (MUTE: a turn of KNOB 2 unmutes, tracks_edit) */
            str_cpy(val, "MUTE", 12);
            unit = "";
        } else if (is_drum(t)) {
            fmt_int(val, (int32_t)lvl);
            unit = "";
        } else {
            param_format(&TP[P_LEVEL], (int32_t)lvl, val, &unit);
        }
        draw_column(1, "LEVEL", val, unit, lvl && !t->p[P_MUTE] ? VAL(1u) : C_DIM, (int32_t)lvl * 1000 / 127, ICON_AUTO);
        param_format(&TP[P_SLEN], t->p[P_SLEN], val, &unit);
        draw_column(2, "LEN", val, unit, VAL(2u), RATIO(&TP[P_SLEN], t->p[P_SLEN]), ICON_AUTO);
        param_format(&TP[P_PAN], t->p[P_PAN], val, &unit);
        draw_column(3, "PAN", val, unit, VAL(3u), RATIO(&TP[P_PAN], t->p[P_PAN]), param_icon(&TP[P_PAN], t->p[P_PAN]));
        return;
    }
    if (cur_page()->graph == GR_BROWSE) {
        uint32_t total, cur = preset_pos(&total);
        char u[8];
        fmt_int(val, (int32_t)cur + 1);
        str_cpy(u, "/", 8);
        fmt_int(u + 1, (int32_t)total);
        draw_column(0, "No.", val, u, VAL(0u), -1, ICON_NONE);
        draw_column(1, "ENG", ENGINES[TSEL->eng_req]->name, "", VAL(1u), -1, engine_icon(ENGINES[TSEL->eng_req]->name));
        draw_column(2, "", "", "", C_HI, -1, ICON_AUTO);
        draw_column(3, "FAV", fav_has(fav_key()) ? "ON" : "--", "", VAL(3u), -1, ICON_NONE);   /* (2.7) KNOB 4 */
        return;
    }
    if (cur_page()->graph == GR_USER) {                  /* SLOT, then three GO buttons */
        int used = up_used(ui.uslot);
        up_slot_label(val, ui.uslot);
        draw_column(0, "SLOT", val, "", VAL(0u), (int32_t)ui.uslot * 1000 / (int32_t)(UP_SLOTS - 1u), ICON_AUTO);
        draw_column(1, "LOAD", "--", "", used ? C_HI : C_DIM, -1, ICON_AUTO);
        draw_column(2, "ERASE", "--", "", used ? C_HI : C_DIM, -1, ICON_AUTO);
        draw_column(3, "SAVE", "--", "", C_HI, -1, ICON_AUTO);
        return;
    }
    if (cur_page()->scope == SC_STEP) {                 /* (2.7.2) NOTES: NOTE PITCH LEN FORCE of the note under edit */
        const step_t *st = &TSEL->step[ui.cursor];
        char sn[8], sl[8], u[8], ln[8];
        int on = step_on(st);
        uint32_t k = on ? ui.note_k % st->n : 0u;
        fmt_int(sn, (int32_t)ui.cursor + 1);
        str_cpy(sl, "/", 8);
        fmt_int(sl + 1, TSEL->p[P_SLEN]);
        draw_column(0, "NOTE", sn, sl, VAL(0u), -1, ICON_AUTO);
        u[0] = 0;
        if (on) {
            note_name(val, st->note[k]);
            if (st->n > 1u) {                             /* a chord: which of its notes */
                fmt_int(u, (int32_t)k + 1);
                str_cpy(u + str_len(u), "/", 2);
                fmt_int(u + str_len(u), st->n);
            }
        } else {
            str_cpy(val, "--", 12);
        }
        draw_column(1, "PITCH", val, u, on ? VAL(1u) : C_DIM, -1, ICON_AUTO);
        if (on)
            fmt_int(ln, (int32_t)note_span(TSEL, ui.cursor));
        else
            str_cpy(ln, "--", 8);
        draw_column(2, "LEN", ln, on ? "STEP" : "", on ? VAL(2u) : C_DIM, -1, ICON_AUTO);
        on = on && lvl_heard(TSEL);                      /* (fm1: greyed out where the sound ignores it) */
        draw_column(3, "FORCE", on ? FORCE_N[note_force(st, k)] : "--", "", on ? VAL(3u) : C_DIM, -1, ICON_AUTO);
        return;
    }
    for (c = 0; c < 4u; c++) {
        int16_t *vp;
        const param_desc_t *d = page_desc(cur_page(), c, &vp);
        if (cur_page()->graph == GR_SLOTS && c == 1u) {   /* 2.6: ERASE, lit while the slot holds a project */
            draw_column(1, "ERASE", "--", "", project_used((uint32_t)song.g[G_SLOT] - 1u) ? C_HI : C_DIM, -1, ICON_AUTO);
            continue;
        }
        if (!d || !d->label || d->label[0] == '-') {
            draw_column(c, "", "", "", C_HI, -1, ICON_AUTO);
            continue;
        }
        if (cur_page()->id[c] == G_INFO && cur_page()->scope == SC_GLOBAL && !usb.config) {   /* not connected: the
                                                       * USB status instead of the CPU (2.4: MIDI is MIDI OUT, ROUT is IN) */
            str_cpy(val, !usb.up ? "OFF" : usb.config ? "MIDI" : usb.setups ? "ENUM" : usb.sof_seen ? "BUS" : "WAIT", 12);
            unit = "USB";
            draw_column(c, "USB", val, unit, C_HI, -1, ICON_AUTO);
            continue;
        }
        if (cur_page()->id[c] == G_INFO && cur_page()->scope == SC_GLOBAL) {
            fmt_int(val, (int32_t)(song.cpu_q8 * 100u / 256u));
            unit = "%";
        } else {
            param_format(d, *vp, val, &unit);
        }
        draw_column(c, d->label, val, unit, VAL(c), d->fmt == F_ENUM && d->max < 2 ? -1 : RATIO(d, *vp),
                    param_icon(d, *vp));
    }
}


/* the UI's timers, once a frame whatever the screen (a message, the BPM highlight, an armed GO, the
 * white value of the knob just turned) */
UI_SMALL static void ui_timers(void)
{
    if (ui.msg_t)
        ui.msg_t--;
    if (ui.bpm_t)
        ui.bpm_t--;
    if (ui.arm_t && !--ui.arm_t)
        ui.arm = 0;
    if (ui.hot_t)
        ui.hot_t--;
}

static void vis_draw(void);                     /* ui_vis.c */
static int vis_shown(void);
static uint8_t vis_on, vis_shown_last, vis_name_t;   /* the visualiser (ui_vis.c): on, drawn last frame, its name's time */
UI_SMALL static void ui_draw(void)
{
    ui.frame++;
    pads_tick();
    if (rec_go) {                                       /* the take started: say so */
        rec_go = 0;
        ui_message("RECORDING");
    }
    if (ft_bars) {                                      /* a free take closed: the loop it made */
        char m[24];
        uint32_t n = ft_bars;
        ft_bars = 0;
        if (n == 0xFFu) {
            ui_message("TAKE DROPPED");
        } else {
            str_cpy(m, n == 1u ? "LOOP 1 BAR " : n == 2u ? "LOOP 2 BARS " : "LOOP 4 BARS ", sizeof m);
            fmt_int(m + str_len(m), song.g[G_BPM]);
            str_cpy(m + str_len(m), " BPM", sizeof m - str_len(m));
            ui_message(m);
        }
    }
    if (er_flash) {                                     /* EDIT + key took something out */
        er_flash = 0;
        if (!ui.msg_t)
            ui_message("ERASED");
    }
    if (!ui.menu && (ui.layer != LY_PLAY || ui.hold_kind)) {   /* a layer held / a hold to confirm */
        if (ui.hold_kind)
            hold_screen_draw();
        else
            layer_screen_draw();
        ui_timers();
        ui.force = 0;
        return;
    }
    if (layer_shown) {                                  /* back to the page */
        layer_shown = 0;
        lcd_fill(0, 0, 240, 240, C_BLACK);
        ui.force = 1;
    }
    if ((rec_wait || ft_on) && !ui.menu && !on_song_page()) {   /* armed / free take */
        rec_screen_draw();
        ui_timers();
        ui.force = 0;
        return;
    }
    if (rec_shown) {                                    /* back to the page */
        rec_shown = 0;
        lcd_fill(0, 0, 240, 240, C_BLACK);
        ui.force = 1;
    }
#if FELUCCA_ARRANGER
    if (!ui.menu && on_song_page()) {
        song_screen_draw();
        ui_timers();
        ui.force = 0;
        return;
    }
#endif
    if (ui.menu) {
        draw_menu();
        ui_timers();
        ui.force = 0;
        return;
    }
    if (vis_shown()) {                                  /* the visualiser over the TRACKS screen */
        vis_draw();
        ui_timers();
        ui.force = 0;
        return;
    }
    if (vis_shown_last) {                               /* back from it */
        vis_shown_last = 0;
        vis_on = 0;
        lcd_fill(0, 0, 240, 240, C_BLACK);
        ui.force = 1;
    }
    if (!ui.home && cur_page()->scope == SC_TRK) {
        studio_tracks_draw();
        ui_timers();
        ui.force = 0;
        return;
    }
    if (on_drum_page()) {
        drum_screen_draw();
        ui_timers();
        ui.force = 0;
        return;
    }
    cursor_fix();
    if (ui.force)
        draw_frame();
    felucca_dbg.stage = 3;
    draw_head();
    felucca_dbg.stage = 4;
    draw_columns();
    felucca_dbg.stage = 5;
    draw_graph();
    ui_timers();
    felucca_dbg.stage = 6;
    draw_foot();
    ui.force = 0;
}
