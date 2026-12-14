/* Ecualizador de 5 bandas (biquads RBJ en coma flotante) y medida del vumetro.
 * Coste medido a mano: ~5 multiplicaciones y 4 sumas por muestra y banda activa;
 * 5 bandas x 2 canales x 1024 cuadros ~ 1,2 ms a 222 MHz (el bloque dura ~23 ms).
 * Las bandas a 0 dB no se calculan, y con todo a 0 el ecualizador no gasta nada. */
#include <math.h>
#include <string.h>
#include "dsp.h"

const int eq_freq[EQ_BANDS] = { 60, 250, 1000, 4000, 12000 };

const EqPreset eq_presets[] = {
    { "Plano",     {  0,  0,  0,  0,  0 } },
    { "Graves",    {  6,  3,  0,  0,  0 } },
    { "Voz",       { -2, -1,  3,  3,  0 } },
    { "Brillante", {  0,  0,  0,  3,  6 } },
    { "Sonoridad", {  5,  2,  0,  1,  4 } },
    { "Clásica",   {  3,  1, -1,  1,  3 } },
    { "Personal",  {  0,  0,  0,  0,  0 } },
};
const int eq_npresets = sizeof eq_presets / sizeof eq_presets[0];

volatile int dsp_rms[2], dsp_peak[2];

static volatile int g_db[EQ_BANDS];
static volatile unsigned g_ver = 1;          /* sube cada vez que cambian las ganancias */

typedef struct { float b0, b1, b2, a1, a2; } Coef;
typedef struct { float x1, x2, y1, y2; } State;
static Coef coef[EQ_BANDS];
static State st[EQ_BANDS][2];
static int active[EQ_BANDS], nactive;
static float pre = 1.0f;                     /* atenuacion previa para no saturar */
static unsigned used_ver = 0;
static int used_rate = 0;

void dsp_set_eq(const int *db) {
    for (int b = 0; b < EQ_BANDS; b++) {
        int v = db[b];
        if (v > EQ_MAX_DB) v = EQ_MAX_DB;
        if (v < -EQ_MAX_DB) v = -EQ_MAX_DB;
        g_db[b] = v;
    }
    g_ver++;
}
void dsp_reset(void) { memset(st, 0, sizeof st); }

/* formulas de Robert Bristow-Johnson ("Audio EQ Cookbook") */
static void design(int b, int rate) {
    float f = eq_freq[b];
    if (f > 0.45f * rate) f = 0.45f * rate;            /* por debajo de Nyquist */
    float A = powf(10.0f, g_db[b] / 40.0f);
    float w = 2.0f * (float)M_PI * f / rate, cw = cosf(w), sw = sinf(w);
    float b0, b1, b2, a0, a1, a2;
    if (b == 0 || b == EQ_BANDS - 1) {                  /* estanterias (S = 1) */
        float al = sw / 2.0f * sqrtf(2.0f), sa = 2.0f * sqrtf(A) * al;
        if (b == 0) {
            b0 = A * ((A + 1) - (A - 1) * cw + sa); b1 = 2 * A * ((A - 1) - (A + 1) * cw);
            b2 = A * ((A + 1) - (A - 1) * cw - sa); a0 = (A + 1) + (A - 1) * cw + sa;
            a1 = -2 * ((A - 1) + (A + 1) * cw);     a2 = (A + 1) + (A - 1) * cw - sa;
        } else {
            b0 = A * ((A + 1) + (A - 1) * cw + sa); b1 = -2 * A * ((A - 1) + (A + 1) * cw);
            b2 = A * ((A + 1) + (A - 1) * cw - sa); a0 = (A + 1) - (A - 1) * cw + sa;
            a1 = 2 * ((A - 1) - (A + 1) * cw);      a2 = (A + 1) - (A - 1) * cw - sa;
        }
    } else {                                            /* campana, Q = 1 */
        float al = sw / 2.0f;
        b0 = 1 + al * A; b1 = -2 * cw; b2 = 1 - al * A;
        a0 = 1 + al / A; a1 = -2 * cw; a2 = 1 - al / A;
    }
    coef[b].b0 = b0 / a0; coef[b].b1 = b1 / a0; coef[b].b2 = b2 / a0;
    coef[b].a1 = a1 / a0; coef[b].a2 = a2 / a0;
}
static void update(int rate) {
    int maxdb = 0;
    nactive = 0;
    for (int b = 0; b < EQ_BANDS; b++) {
        if (g_db[b] > maxdb) maxdb = g_db[b];
        if (g_db[b] != 0) { design(b, rate); active[nactive++] = b; }
    }
    /* bajar antes lo que mas se sube, para no recortar los picos */
    pre = powf(10.0f, -maxdb / 20.0f);
    used_rate = rate;
}

void dsp_process(short *buf, int frames, int rate) {
    unsigned v = g_ver;
    if (v != used_ver || rate != used_rate) { used_ver = v; update(rate); }
    if (nactive > 0) {
        for (int c = 0; c < 2; c++) {
            for (int i = 0; i < frames; i++) {
                float x = buf[2 * i + c] * pre;
                for (int k = 0; k < nactive; k++) {
                    int b = active[k];
                    const Coef *q = &coef[b];
                    State *s = &st[b][c];
                    float y = q->b0 * x + q->b1 * s->x1 + q->b2 * s->x2 - q->a1 * s->y1 - q->a2 * s->y2;
                    s->x2 = s->x1; s->x1 = x;
                    s->y2 = s->y1; s->y1 = y + 1e-20f;    /* evita numeros subnormales (lentos) */
                    x = y;
                }
                int o = (int)x;
                if (o > 32767) o = 32767; else if (o < -32768) o = -32768;
                buf[2 * i + c] = (short)o;
            }
        }
    }
    /* vumetro */
    int pk[2] = { 0, 0 };
    float sum[2] = { 0, 0 };
    for (int i = 0; i < frames; i++)
        for (int c = 0; c < 2; c++) {
            int s = buf[2 * i + c];
            if (s < 0) s = -s;
            if (s > pk[c]) pk[c] = s;
            sum[c] += (float)s * s;
        }
    for (int c = 0; c < 2; c++) {
        dsp_peak[c] = pk[c] > 32767 ? 32767 : pk[c];
        dsp_rms[c] = frames > 0 ? (int)sqrtf(sum[c] / frames) : 0;
    }
}
