/* SPDX-License-Identifier: GPL-3.0-only */
/* fm1: SEQ > VARY: SPICE, DICE, CHANCE, MUTATE, LOCK (seq.c vary_build, vary_dbuild, mutate_pass, vary_lock; fm1-lab
 * SPEC.md section 7, after the MiniFreak's Spice/Dice and Mutate and the BeatStep Pro's Probability).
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
    printf("vary: %-90s %s\n", what, ok ? "ok" : "FAIL");
    fails += !ok;
}

/* a 16-step pattern of single notes C4 D4 E4 ... on track 1, C major */
static void pattern(track_t *t)
{
    static const uint8_t N[16] = {60, 62, 64, 65, 67, 69, 71, 72, 60, 64, 67, 72, 62, 65, 69, 71};
    uint32_t i;
    t->p[P_SLEN] = 16;
    for (i = 0; i < 16u; i++) {
        memset(&t->step[i], 0, sizeof t->step[i]);
        t->step[i].time = ST_NOTE, t->step[i].n = 1, t->step[i].note[0] = N[i];
    }
    t->p[P_ROOT] = 0, t->p[P_SCALE] = 1;            /* (SCALE_MASK[1]: the major scale) */
}
static int in_c(uint32_t n) { return (SCALE_MASK[1] >> (n % 12u)) & 1u; }

static void t_spice(void)
{
    track_t *t = &trk[0];
    step_t v, a[16], b[16];
    uint32_t i, g, p, varied, skips, takes, ok;
    reset(); pattern(t);
    vary_seed[0] = 777u;
    t->p[P_SPICE] = 0, t->p[P_SMUT] = 0, t->p[P_SCHANCE] = 127;
    ok = 1;
    for (i = 0; i < 16u; i++)
        ok &= !vary_build(t, i, 0, &v, &g) && g == 128u;
    check(ok, "SPICE 0, MUTATE 0: every step plays as stored, gate as set");
    t->p[P_SPICE] = 127;
    varied = skips = 0;
    for (i = 0; i < 16u; i++) {
        if (!vary_build(t, i, 0, &a[i], &g))
            a[i] = t->step[i];
        varied += memcmp(&a[i], &t->step[i], sizeof a[i]) != 0 || g != 128u;
        skips += a[i].time == ST_REST;
    }
    printf("vary:   SPICE 100 %%: %u of 16 steps varied, %u skipped\n", varied, skips);
    check(varied >= 12u && skips >= 1u && skips <= 8u, "SPICE 100 %: most steps varied, some skipped (1 in 4 at most)");
    ok = 1;
    for (i = 0; i < 16u; i++)
        ok &= a[i].time != ST_NOTE || (a[i].note[0] == t->step[i].note[0] || a[i].note[0] == t->step[i].note[0] + 12u ||
                                       a[i].note[0] + 12u == t->step[i].note[0]);
    check(ok, "SPICE: a note moves only an octave up or down");
    for (p = 1, ok = 1; p < 5u; p++)
        for (i = 0; i < 16u; i++) {
            if (!vary_build(t, i, p, &b[i], &g))
                b[i] = t->step[i];
            ok &= !memcmp(&a[i], &b[i], sizeof a[i]);
        }
    check(ok, "the same roll plays the same every pass (CHANCE 100 %), until DICE");
    vary_dice(t);
    for (i = 0, ok = 0; i < 16u; i++) {
        if (!vary_build(t, i, 0, &b[i], &g))
            b[i] = t->step[i];
        ok |= memcmp(&a[i], &b[i], sizeof a[i]) != 0;
    }
    check(ok, "DICE: a new variation");
    t->p[P_SCHANCE] = 0;
    for (i = 0, ok = 1; i < 16u; i++)
        ok &= !vary_build(t, i, 3, &v, &g) || !memcmp(&v, &t->step[i], sizeof v);
    check(ok, "CHANCE 0: never varied");
    t->p[P_SCHANCE] = 32;
    for (p = 0, takes = 0; p < 50u; p++)
        for (i = 0; i < 16u; i++)
            takes += vary_build(t, i, p, &v, &g) && (memcmp(&v, &t->step[i], sizeof v) || g != 128u);
    printf("vary:   CHANCE 25 %%: %u of 800 steps varied\n", takes);
    check(takes > 80u && takes < 300u, "CHANCE 25 %: about a quarter of the steps take their variation, pass by pass");
    t->p[P_SCHANCE] = 127;
    song.rec = 1u;
    for (i = 0, ok = 1; i < 16u; i++)
        ok &= !vary_build(t, i, 0, &v, &g);
    check(ok, "REC armed: the steps play as stored");
    song.rec = 0;
    t->step[3].time = ST_REST, t->step[3].n = 0;
    check(!vary_build(t, 3, 0, &v, &g), "an empty step stays empty (SPICE never adds a note)");
}

static void t_drums(void)
{
    track_t *t = TDRUM;
    dstep_t v;
    uint32_t i, ok = 1, gone = 0, moved = 0;
    reset();
    t->p[P_SLEN] = 16;
    for (i = 0; i < 16u; i++) {
        memset(&t->dstep[i], 0, sizeof t->dstep[i]);
        t->dstep[i].on[0] = (uint8_t)(i % 4u == 0u ? 0x05u : 0x04u);   /* kick on the beat, a hat every step */
    }
    vary_seed[NTRK - 1] = 99u;
    t->p[P_SPICE] = 127, t->p[P_SCHANCE] = 127;
    for (i = 0; i < 16u; i++) {
        if (!vary_dbuild(t, i, 0, &v))
            v = t->dstep[i];
        ok &= (dstep_mask(&v) & ~dstep_mask(&t->dstep[i])) == 0u;
        gone += __builtin_popcount(dstep_mask(&t->dstep[i]) & ~dstep_mask(&v));
        moved += memcmp(v.lvl, t->dstep[i].lvl, 4) != 0;
    }
    printf("vary:   drums SPICE 100 %%: %u hits skipped, %u steps with levels moved\n", gone, moved);
    check(ok, "drums: SPICE never adds a hit");
    check(gone >= 1u && moved >= 3u, "drums: SPICE skips some hits and moves some levels");
}

static void t_mutate(void)
{
    track_t *t = &trk[0];
    step_t v;
    uint32_t i, p, g, ok = 1, diff[3] = {0}, k = 0;
    reset(); pattern(t);
    rng_state = 4242u;
    t->p[P_SPICE] = 0, t->p[P_SMUT] = 127;
    for (p = 0; p < 12u; p++) {
        uint32_t d = 0;
        mutate_pass(t, 16);
        for (i = 0; i < 16u; i++) {
            if (!vary_build(t, i, p, &v, &g))
                v = t->step[i];
            ok &= in_c(v.note[0]) && v.note[0] >= 12u && v.note[0] <= 120u;
            d += v.note[0] != t->step[i].note[0];
        }
        if (p == 0u || p == 5u || p == 11u)
            diff[k++] = d;
    }
    printf("vary:   MUTATE 100 %%: notes off the stored ones after pass 1, 6, 12: %u %u %u\n", diff[0], diff[1], diff[2]);
    check(ok, "MUTATE: every note stays in the key (C major) and in range");
    check(diff[0] >= 1u && diff[2] > diff[0], "MUTATE builds on itself: more notes changed after 12 passes than after 1");
    for (i = 0, ok = 1; i < 16u; i++)
        ok &= t->step[i].note[0] == (uint8_t[]){60, 62, 64, 65, 67, 69, 71, 72, 60, 64, 67, 72, 62, 65, 69, 71}[i];
    check(ok, "MUTATE: the stored pattern is untouched");
    t->p[P_SMUT] = 0;
    for (i = 0, ok = 1; i < 16u; i++)
        ok &= !vary_build(t, i, 0, &v, &g);
    check(ok, "MUTATE 0: straight back to the stored notes");
    mutate_pass(t, 16);
    check(!mut_live[0], "... and the mutation is let go at the next pass");
    t->p[P_SMUT] = 127;
    mutate_pass(t, 16);
    t->step[2].note[0] = 50;                          /* an edit */
    check(!vary_build(t, 2, 0, &v, &g) || v.note[0] == 50u, "a step edited since: plays the new note (not the mutation)");
    reset(); pattern(t);
    rng_state = 777u;
    vary_seed[0] = 31u;
    t->p[P_SMUT] = 127, t->p[P_SPICE] = 127, t->p[P_SCHANCE] = 127;
    {
        uint32_t far = 0, rats = 0, j;
        for (p = 0; p < 60u; p++) {
            mutate_pass(t, 16);
            for (i = 0; i < 16u; i++) {
                if (!vary_build(t, i, p, &v, &g) || v.time != ST_NOTE)
                    continue;
                for (j = 0; j < v.n; j++) {
                    int32_t d = (int32_t)v.note[j] - (int32_t)t->step[i].note[j];
                    far += d > 12 || d < -12;
                }
                rats += v.rat != t->step[i].rat;
            }
        }
        printf("vary:   MUTATE + SPICE 100 %% for 60 passes: %u notes past an octave, %u steps ratcheted\n", far, rats);
        check(!far, "MUTATE + SPICE: never more than an octave from the note written");
        check(rats >= 5u, "MUTATE: changes ratchets too");
    }
}

static void t_mutate_drums(void)
{
    track_t *t = TDRUM;
    dstep_t v;
    uint32_t i, p, ok = 1, added = 0, gone = 0, rats = 0, kick, kmin = 99, kmax = 0, back = 0, prev[16] = {0};
    reset();
    rng_state = 99u;
    t->p[P_SLEN] = 16;
    for (i = 0; i < 16u; i++) {
        memset(&t->dstep[i], 0, sizeof t->dstep[i]);
        t->dstep[i].on[0] = (uint8_t)(i % 4u == 0u ? 0x05u : 0x04u);   /* kick on the beat, a hat every step */
    }
    t->p[P_SPICE] = 0, t->p[P_SMUT] = 127;
    for (p = 0; p < 40u; p++) {
        mutate_pass(t, 16);
        for (i = 0, kick = 0; i < 16u; i++) {
            if (!vary_dbuild(t, i, p, &v))
                v = t->dstep[i];
            ok &= (dstep_mask(&v) & ~0x05u) == 0u;   /* only the lanes the pattern uses */
            added += __builtin_popcount(dstep_mask(&v) & ~dstep_mask(&t->dstep[i]));
            gone += __builtin_popcount(dstep_mask(&t->dstep[i]) & ~dstep_mask(&v));
            rats += memcmp(v.rat, t->dstep[i].rat, 4) != 0;
            back += __builtin_popcount(prev[i] & ~dstep_mask(&v));   /* an added hit gone again */
            prev[i] = dstep_mask(&v) & ~dstep_mask(&t->dstep[i]);
            kick += dstep_has(&v, 0);
        }
        kmin = kick < kmin ? kick : kmin, kmax = kick > kmax ? kick : kmax;
    }
    printf("vary:   drums MUTATE 100 %% for 40 passes: %u added, %u of them gone again, %u written gone, %u ratcheted, the kick "
           "%u..%u hits (written 4)\n", added, back, gone, rats, kmin, kmax);
    check(ok, "drums MUTATE: hits only on lanes that already have one");
    check(added >= 5u && back >= 3u && rats >= 5u, "drums MUTATE: adds hits, takes its own away again, ratchets");
    check(!gone, "drums MUTATE: never removes a written hit (SPICE does)");
    check(kmax <= 9u, "drums MUTATE: a lane keeps about the hits it was written with (no filling up)");
    for (i = 0; i < 16u; i++)
        ok &= t->dstep[i].on[0] == (uint8_t)(i % 4u == 0u ? 0x05u : 0x04u) && !t->dstep[i].on[1];
    check(ok, "drums MUTATE: the stored pattern is untouched");
    t->p[P_SMUT] = 0;
    for (i = 0, ok = 1; i < 16u; i++)
        ok &= !vary_dbuild(t, i, 0, &v);
    check(ok, "drums MUTATE 0: straight back to the stored beat");
}

static void t_lock(void)
{
    track_t *t = &trk[0];
    step_t before[16], heard[16], v;
    uint32_t i, g, ok = 1;
    reset(); pattern(t);
    rng_state = 99u;
    vary_seed[0] = 31337u;
    t->p[P_SPICE] = 100, t->p[P_SMUT] = 127, t->p[P_SCHANCE] = 127;
    mutate_pass(t, 16); mutate_pass(t, 16); mutate_pass(t, 16);
    memcpy(before, t->step, sizeof before);
    for (i = 0; i < 16u; i++)
        if (!vary_build(t, i, t->pass, &heard[i], &g))
            heard[i] = t->step[i];
    vary_lock(t);
    for (i = 0; i < 16u; i++)
        ok &= !memcmp(&t->step[i], &heard[i], sizeof heard[i]);
    check(ok, "LOCK: the pattern is now what played (notes, octaves, velocities, skips)");
    check(memcmp(before, t->step, sizeof before) != 0, "... which differs from the old pattern");
    check(undo.valid && undo.trk == 0u && !memcmp(undo.st, before, sizeof before), "LOCK: one undo holds the old pattern");
    check(!mut_live[0], "LOCK: MUTATE starts again from the locked notes");
    t->p[P_SPICE] = 0, t->p[P_SMUT] = 0;
    for (i = 0, ok = 1; i < 16u; i++)
        ok &= !vary_build(t, i, 0, &v, &g);
    check(ok, "SPICE and MUTATE back to 0: the locked pattern plays as stored");
}

static void t_render(void)
{
    track_t *t = &trk[0];
    uint32_t b;
    reset(); pattern(t);
    t->p[P_SPICE] = 127, t->p[P_SMUT] = 127;
    song.playing = 1;
    for (b = 0; b < 4000u; b++)
        run_block();
    song.playing = 0;
    check(1, "playing with SPICE and MUTATE at 100 % for 4000 blocks: no crash");
}

int main(void)
{
    t_spice();
    t_drums();
    t_mutate();
    t_mutate_drums();
    t_lock();
    t_render();
    printf("vary: %d failed\n", fails);
    return fails;
}
