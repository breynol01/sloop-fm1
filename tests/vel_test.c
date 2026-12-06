/* SPDX-License-Identifier: GPL-3.0-only */
/* fm1: the step levels are heard (drums.c lvl_vel, seq.c step_vel; ui.c lvl_heard). Every engine preset and every drum
 * kit (kick, snare, hat): one note at each level's velocity, the first 300 ms rendered, RMS in dB against NORMAL (96 on
 * a synth step, the drum lanes play 100 as NORMAL too, close enough). Checked at track LEVEL 50, under the master
 * limiter (at full level a hot preset drives it and it takes part of the difference: LVL=104 to see that).
 *   - every sound but FM6: GHOST at least 9 dB under NORMAL, SOFT between the two, at least 1 dB under
 *   - FM6: velocity reaches it only through its operators' sensitivity (on the modulators: the tone, not the level);
 *     a patch with none is greyed out in the UI (fm6_vel_heard) and nothing else is: DRAWBARS is, the rest are not
 * Prints one line per preset / kit. Exit status: the number of failed checks. */
#define FELUCCA_ARRANGER 1
#define main hostsim_main
#include "hostsim.c"
#undef main
#include <math.h>
#define PROJ_HOST 1
static uint32_t trk_def_engine(uint32_t i) { return i < NPART ? i : 0; }
#include "../firmware/src/project.c"
static struct { uint8_t force; } ui;
static uint8_t sync_reload;
#include "../firmware/src/arranger_scene.c"

static double render_rms(uint32_t ms)
{
    int32_t out[CTL * 2];
    double acc = 0;
    uint32_t k, i, nb = ms * (FS / 1000u) / CTL, n = 0;
    for (k = 0; k < nb; k++) {
        mix_block(out, CTL);
        for (i = 0; i < CTL * 2u; i++, n++)
            acc += (double)out[i] * out[i];
    }
    return sqrt(acc / (n ? n : 1));
}
static void quiet(void)
{
    int32_t out[CTL * 2];
    uint32_t k;
    for (k = 0; k < FS / CTL; k++)        /* 1 s of silence: every voice done */
        mix_block(out, CTL);
}
static uint32_t VEL[4] = {42, 72, 96, 127};

#include <sys/wait.h>
#include <unistd.h>
static double db(double a, double b) { return 20 * log10((a + 1e-9) / (b + 1e-9)); }
static int report(const char *eng, uint32_t pi, const char *name, const double *r, int fm6)
{
    double g = db(r[0], r[2]), s = db(r[1], r[2]), h = db(r[3], r[2]);
    int bad = r[2] >= 1.0 && !fm6 && !(g <= -9.0 && s < -1.0 && s > g);
    printf("vel: %-8s %2u %-12s ghost %6.1f  soft %6.1f  hard %+5.1f dB %s\n", eng, pi, name, g, s, h,
           r[2] < 1.0 ? "(silent)" : bad ? "FAIL" : "ok");
    return bad;
}
static int exit_code;
static void synth_one(uint32_t e, uint32_t pi)
{
    double r[4];
    uint32_t l;
    for (l = 0; l < 4u; l++) {
        host_tracks_init();
        host_preset(&trk[0], e, pi);
        trk[0].p[P_AMODE] = 0;
        trk[0].p[P_VOICE] = V_POLY;
        trk[0].p[P_LEVEL] = (int16_t)(getenv("LVL") ? atoi(getenv("LVL")) : 50);
        quiet();
        trk_note_on(&trk[0], 60, VEL[l]);
        r[l] = render_rms(300);
        trk_note_off(&trk[0], 60);
    }
    int bad = report(ENGINES[e]->name, pi, ENGINES[e]->presets[pi].name, r, ENGINES[e] == &ENG_FM6);
    if (ENGINES[e] == &ENG_FM6 && getenv("KVS")) {
        uint32_t k, alg = fm6_patch[0][FP_ALG] & 31u, car = fm6_carriers(alg);
        printf("         alg %u, KVS by patch operator (c = carrier):", alg + 1u);
        for (k = 0; k < 6u; k++)
            printf(" %u%s", fm6_patch[0][k * FP_OP + FP_KVS] & 7u, (car >> k) & 1u ? "c" : "");
        printf("  VMOD %d\n", trk[0].p[P_E0 + 5]);
    }
    if (ENGINES[e] == &ENG_FM6) {
        int grey = !fm6_vel_heard(&trk[0]), want = !strcmp(ENGINES[e]->presets[pi].name, "DRAWBARS");
        printf("vel:          FM6 level %s %s\n", grey ? "greyed out (no velocity sensitivity)" : "on", grey == want ? "ok" : "FAIL");
        bad |= grey != want;
    }
    exit_code = bad;
}
static void drum_one(uint32_t kit, uint32_t note)
{
    double r[4];
    uint32_t l;
    char nm[16];
    for (l = 0; l < 4u; l++) {
        host_tracks_init();
        TDRUM->p[P_E0] = (int16_t)kit;
        TDRUM->p[P_LEVEL] = (int16_t)(getenv("LVL") ? atoi(getenv("LVL")) : 50);
        quiet();
        trk_note_on(TDRUM, note, VEL[l]);
        r[l] = render_rms(300);
    }
    snprintf(nm, sizeof nm, "note %u", note);
    exit_code = report("DRUMS", kit, nm, r, 0);
}
static int fails;
static void in_child(void (*f)(uint32_t, uint32_t), uint32_t a, uint32_t b)
{
    int st;
    pid_t p;
    fflush(stdout);
    p = fork();
    if (!p) {
        uint32_t i;
        for (i = 0; i < G_COUNT; i++) song.g[i] = GP[i].def;
        f(a, b);
        fflush(stdout);
        _exit(exit_code);
    }
    waitpid(p, &st, 0);
    if (!WIFEXITED(st))
        printf("vel: (%u, %u) crashed FAIL\n", a, b);
    fails += !WIFEXITED(st) || WEXITSTATUS(st);
}
int main(void)
{
    static const uint8_t DN[3] = {36, 38, 42};
    uint32_t e, pi, k, n;
    VEL[0] = lvl_vel(LV_GHOST, 96), VEL[1] = lvl_vel(LV_SOFT, 96), VEL[3] = lvl_vel(LV_HARD, 96);   /* the firmware's */
    for (e = 0; e < NENGINES; e++)
        for (pi = 0; pi < ENGINES[e]->npresets; pi++)
            in_child(synth_one, e, pi);
    for (k = 0; k < DRUM_SAMPLED + DS_NKITS; k++)
        for (n = 0; n < 3u; n++)
            in_child(drum_one, k, DN[n]);
    printf("vel: %d failed\n", fails);
    return fails;
}
