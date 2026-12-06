/* SPDX-License-Identifier: GPL-3.0-only */
/* fm1: SEQ > VARY > DIR, the play direction (seq.c seq_order; SPEC.md section 6).
 *   order    each mode's order over two passes of a 5-step track (FWD BWD PING PING+), SHUF each step once a
 *            pass and a new order the next, RND and WALK in range, WALK only ever moves -1 / 0 / +1
 *   playing  a 4-step track on BWD plays 3 2 1 0 3 2 ..., its pass counts once a loop, FWD is as before,
 *            REC armed plays forward (a recorded note lands where it is heard)
 * Exit status: the number of failed checks. */
#define FELUCCA_ARRANGER 1
#define main hostsim_main
#include "hostsim.c"
#undef main
#include <assert.h>
#define PROJ_HOST 1
static uint32_t trk_def_engine(uint32_t i) { return i < NPART ? i : 0; }
#include "../firmware/src/project.c"
static struct { uint8_t force; } ui;
static uint8_t sync_reload;
#include "../firmware/src/arranger_scene.c"

static void run_block(void)
{
    int32_t out[CTL * 2];
    mix_block(out, CTL);
}
static void reset(void)
{
    uint32_t i;
    host_tracks_init();
    for (i = 0; i < NTRK; i++)
        steps_clear(&trk[i]);
    memset(&drums, 0, sizeof drums);
    drums.set = -2;
    song.g[G_BPM] = 120;
    song.rec = 0;
    rec_wait = 0;
    fm1_in.notes = fm1_in.buttons = 0;
}
static int fails;
static void check(int ok, const char *what)
{
    printf("dir: %-90s %s\n", what, ok ? "ok" : "FAIL");
    fails += !ok;
}
/* the order seq_tick would play: n = 0 .. cnt-1 through seq_order, the walk's state kept as seq_tick keeps it */
static void order(track_t *t, uint32_t len, uint32_t cnt, uint32_t *out)
{
    uint32_t n;
    t->dir_seed = 12345u, t->dir_pp = 0, t->wk_n = SEQ_NONE, t->wk_i = 0;
    for (n = 0; n < cnt; n++) {
        out[n] = seq_order(t, n, len);
        t->wk_n = n, t->wk_i = (uint8_t)out[n];
    }
}
static const char *str(const uint32_t *a, uint32_t cnt)
{
    static char b[512];
    uint32_t i;
    b[0] = 0;
    for (i = 0; i < cnt; i++)
        snprintf(b + strlen(b), sizeof b - strlen(b), i ? " %u" : "%u", a[i]);
    return b;
}

static void t_order(void)
{
    track_t *t = &trk[0];
    uint32_t o[200], i, k, ok, seen;
    reset();
    t->p[P_SDIR] = 0; order(t, 5, 10, o);
    check(!strcmp(str(o, 10), "0 1 2 3 4 0 1 2 3 4"), "FWD: 0 1 2 3 4, as SLOOP plays");
    t->p[P_SDIR] = 1; order(t, 5, 10, o);
    check(!strcmp(str(o, 10), "4 3 2 1 0 4 3 2 1 0"), "BWD: 4 3 2 1 0");
    t->p[P_SDIR] = 2; order(t, 5, 16, o);
    check(!strcmp(str(o, 16), "0 1 2 3 4 3 2 1 0 1 2 3 4 3 2 1"), "PING: 0 1 2 3 4 3 2 1, the ends once");
    t->p[P_SDIR] = 3; order(t, 5, 20, o);
    check(!strcmp(str(o, 20), "0 1 2 3 4 4 3 2 1 0 0 1 2 3 4 4 3 2 1 0"), "PING+: 0 1 2 3 4 4 3 2 1 0, the ends twice");
    t->p[P_SDIR] = 2; order(t, 1, 4, o);
    check(!strcmp(str(o, 4), "0 0 0 0"), "LEN 1: step 0 in every mode (no division by zero in PING)");
    t->p[P_SDIR] = 5; order(t, 16, 160, o);
    ok = 1;
    for (k = 0; k < 10u; k++) {
        seen = 0;
        for (i = 0; i < 16u; i++)
            seen |= 1u << o[k * 16u + i];
        ok &= seen == 0xFFFFu;
    }
    check(ok, "SHUF: each of 16 steps once a pass, 10 passes");
    check(memcmp(o, o + 16, 16 * sizeof o[0]) && strcmp(str(o, 16), "0 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15"),
          "SHUF: a new order each pass, not FWD");
    {
        uint32_t a[16];
        memcpy(a, o, sizeof a);
        order(t, 16, 16, o);
        check(!memcmp(a, o, sizeof a), "SHUF: asked again for the same step, the same answer (nudge, look-ahead)");
    }
    t->p[P_SDIR] = 4; order(t, 7, 200, o);
    ok = 1, seen = 0;
    for (i = 0; i < 200u; i++)
        ok &= o[i] < 7u, seen |= 1u << o[i];
    check(ok && seen == 0x7Fu, "RND: in range, every step comes up in 200");
    t->p[P_SDIR] = 6; order(t, 8, 200, o);
    {
        uint32_t fwd = 0, stay = 0, back = 0;
        ok = o[0] == 0u;
        for (i = 1; i < 200u; i++) {
            uint32_t d = (o[i] + 8u - o[i - 1]) % 8u;
            ok &= o[i] < 8u && (d == 0u || d == 1u || d == 7u);
            fwd += d == 1u, stay += d == 0u, back += d == 7u;
        }
        printf("dir:   WALK over 199 moves: next %u, same %u, back %u\n", fwd, stay, back);
        check(ok && fwd > stay && fwd > back && stay > 20u && back > 20u,
              "WALK: starts on step 0, only -1 / 0 / +1 (wrapping), next about half the time");
    }
}

static void t_play(void)
{
    track_t *t = &trk[0];
    uint32_t got[16], n = 0, last = 0xFFFFu, pass0;
    reset();
    t->p[P_SLEN] = 4;
    t->p[P_SDIR] = 1;                                /* BWD */
    transport_req = 1;
    while (n < 12u) {
        run_block();
        if (song.playing && t->seq_abs != SEQ_NONE && t->seq_abs != last) {
            last = t->seq_abs;
            got[n++] = t->seq_idx;
        }
    }
    check(!strcmp(str(got, 12), "3 2 1 0 3 2 1 0 3 2 1 0"), "playing, BWD on a 4-step track: 3 2 1 0 3 2 1 0 ...");
    pass0 = t->pass;
    n = 0;
    while (n < 8u) {
        run_block();
        if (t->seq_abs != last)
            last = t->seq_abs, n++;
    }
    check(t->pass == pass0 + 2u, "BWD: the pass counts once a loop (two loops: +2)");
    transport_req = 2; run_block(); run_block();

    reset();
    t->p[P_SLEN] = 4;
    t->p[P_SDIR] = 0;
    transport_req = 1;
    n = 0, last = 0xFFFFu;
    while (n < 8u) {
        run_block();
        if (song.playing && t->seq_abs != SEQ_NONE && t->seq_abs != last)
            last = t->seq_abs, got[n++] = t->seq_idx;
    }
    check(!strcmp(str(got, 8), "0 1 2 3 0 1 2 3"), "playing, FWD: 0 1 2 3, as before");
    transport_req = 2; run_block(); run_block();

    reset();
    t->p[P_SLEN] = 4;
    t->p[P_SDIR] = 1;
    song.rec = 1u;                                   /* track 1 armed */
    transport_req = 1;
    n = 0, last = 0xFFFFu;
    while (n < 8u) {
        run_block();
        if (song.playing && t->seq_abs != SEQ_NONE && t->seq_abs != last)
            last = t->seq_abs, got[n++] = t->seq_idx;
    }
    check(!strcmp(str(got, 8), "0 1 2 3 0 1 2 3"), "REC armed on a BWD track: forward while it records");
    song.rec = 0;
    transport_req = 2; run_block(); run_block();
}

int main(void)
{
    t_order();
    t_play();
    printf("dir: %d failed\n", fails);
    return fails;
}
