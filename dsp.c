/* Ecualizador de 5 bandas (biquads RBJ en coma flotante) y medida del vumetro.
 * Coste medido a mano: ~5 multiplicaciones y 4 sumas por muestra y banda activa;
 * 5 bandas x 2 canales x 1024 cuadros ~ 1,2 ms a 222 MHz (el bloque dura ~23 ms).
 * Las bandas a 0 dB no se calculan, y con todo a 0 el ecualizador no gasta nada.
 * Para no perder volumen se atenua solo la mitad de la mayor subida (y el refuerzo de
 * volumen la sube); un limitador por bloque baja la ganancia cuando el bloque se pasaria
 * de -2,5 dBFS y la recupera despacio, y una curva suave recoge lo que quede. */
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
short dsp_scope[DSP_SCOPE * 2];
volatile unsigned dsp_scope_seq;

static volatile int g_db[EQ_BANDS];
static volatile unsigned g_ver = 1;          /* sube cada vez que cambian las ganancias */
static volatile int g_boost = 0;             /* refuerzo de volumen (dB) */

typedef struct { float b0, b1, b2, a1, a2; } Coef;
typedef struct { float x1, x2, y1, y2; } State;
static Coef coef[EQ_BANDS];
static State st[EQ_BANDS][2];
static int active[EQ_BANDS], nactive, was_active[EQ_BANDS], fresh[EQ_BANDS], fading[EQ_BANDS];
static float last_in[2][2];   /* dos ultimas muestras de entrada por canal (x1, x2) */
static float pre = 1.0f, pre_old = 1.0f;     /* atenuacion previa (se cambia poco a poco) */
static float lim = 1.0f;                     /* ganancia del limitador (por bloque) */
static unsigned used_ver = 0;
static int used_rate = 0;
static float wb[2][2048];                    /* bloque en coma flotante, por canal */

void dsp_set_eq(const int *db) {
    for (int b = 0; b < EQ_BANDS; b++) {
        int v = db[b];
        if (v > EQ_MAX_DB) v = EQ_MAX_DB;
        if (v < -EQ_MAX_DB) v = -EQ_MAX_DB;
        g_db[b] = v;
    }
    g_ver++;
}
void dsp_set_boost(int db) {
    if (db < 0) db = 0;
    if (db > BOOST_MAX_DB) db = BOOST_MAX_DB;
    g_boost = db;
    g_ver++;
}
int dsp_busy(void) { return nactive > 0 || g_boost > 0; }
void dsp_reset(void) { memset(st, 0, sizeof st); memset(last_in, 0, sizeof last_in); memset(dsp_scope, 0, sizeof dsp_scope); }

/* formulas de Robert Bristow-Johnson ("Audio EQ Cookbook") */
static void design(int b, int gain, int rate) {
    float f = eq_freq[b];
    if (f > 0.45f * rate) f = 0.45f * rate;            /* por debajo de Nyquist */
    float A = powf(10.0f, gain / 40.0f);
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
    int db[EQ_BANDS], maxdb = 0;
    for (int b = 0; b < EQ_BANDS; b++) db[b] = g_db[b];   /* copia: valores coherentes */
    nactive = 0;
    for (int b = 0; b < EQ_BANDS; b++) {
        if (db[b] > maxdb) maxdb = db[b];
        fading[b] = 0;
        if (db[b] == 0 && was_active[b]) {
            /* banda que se apaga: un bloque mas con su filtro viejo, fundiendo hacia la senal sin filtrar */
            fading[b] = 1;
            active[nactive++] = b;
        } else if (db[b] != 0) {
            design(b, db[b], rate);
            if (!was_active[b]) fresh[b] = 1;   /* banda nueva: se inicia como si ya estuviera sonando */
            active[nactive++] = b;
        }
        was_active[b] = db[b] != 0;
    }
    /* se baja la mitad de la mayor subida; el limitador suave se encarga del resto */
    /* el refuerzo de volumen se suma aqui: sube la senal antes del limitador */
    pre = powf(10.0f, (2 * g_boost - maxdb) / 40.0f);
    used_rate = rate;
}
/* limitador suave: lineal hasta -2,5 dBFS y luego se curva hacia 32767 sin recortar */
static inline int soft(float x) {
    const float T = 24576.0f, L = 32767.0f - 24576.0f;
    float a = x < 0 ? -x : x;
    if (a > T) { a = T + L * tanhf((a - T) / L); x = x < 0 ? -a : a; }
    return (int)x;
}

void dsp_process(short *buf, int frames, int rate, int meter) {
    unsigned v = g_ver;
    if (v != used_ver || rate != used_rate) { used_ver = v; update(rate); }
    if (frames > 2048) frames = 2048;
    if (nactive > 0 || pre != 1.0f || pre_old != 1.0f || lim != 1.0f) {
        /* la atenuacion previa pasa de la vieja a la nueva a lo largo del bloque */
        float g = pre_old, dg = (pre - pre_old) / frames;
        for (int i = 0; i < frames; i++, g += dg) { wb[0][i] = buf[2 * i] * g; wb[1][i] = buf[2 * i + 1] * g; }
        pre_old = pre;
        /* una banda recien activada era transparente: su memoria es la senal que
           le llegaba (la de la banda anterior o la entrada), asi no hay chasquido */
        for (int c = 0; c < 2; c++) {
            float p1 = last_in[c][0], p2 = last_in[c][1];
            for (int k = 0; k < nactive; k++) {
                State *s = &st[active[k]][c];
                if (fresh[active[k]]) { s->x1 = s->y1 = p1; s->x2 = s->y2 = p2; }
                p1 = s->y1; p2 = s->y2;
            }
        }
        for (int k = 0; k < nactive; k++) fresh[active[k]] = 0;
        if (frames >= 2)
            for (int c = 0; c < 2; c++) { last_in[c][0] = wb[c][frames - 1]; last_in[c][1] = wb[c][frames - 2]; }
        /* banda a banda, con coeficientes y estado en registros */
        for (int k = 0; k < nactive; k++) {
            const Coef q = coef[active[k]];
            const int fade = fading[active[k]];
            const float dt = 1.0f / frames;
            for (int c = 0; c < 2; c++) {
                State s = st[active[k]][c];
                float *w = wb[c];
                if (!fade) {
                    for (int i = 0; i < frames; i++) {
                        float x = w[i];
                        float y = q.b0 * x + q.b1 * s.x1 + q.b2 * s.x2 - q.a1 * s.y1 - q.a2 * s.y2;
                        s.x2 = s.x1; s.x1 = x; s.y2 = s.y1; s.y1 = y + 1e-20f;   /* sin subnormales */
                        w[i] = y;
                    }
                } else {                        /* banda que se apaga: de filtrada a sin filtrar */
                    float t = dt;
                    for (int i = 0; i < frames; i++, t += dt) {
                        float x = w[i];
                        float y = q.b0 * x + q.b1 * s.x1 + q.b2 * s.x2 - q.a1 * s.y1 - q.a2 * s.y2;
                        s.x2 = s.x1; s.x1 = x; s.y2 = s.y1; s.y1 = y + 1e-20f;
                        w[i] = y + (x - y) * t;
                    }
                }
                st[active[k]][c] = s;
            }
        }
        /* limitador: el bloque entero esta en memoria, asi que su pico se conoce antes de
           sonar. Si se pasaria del umbral, la ganancia baja ya (fundida en las primeras
           64 muestras, la curva suave recoge ese tramo); si sobra margen, sube ~0,25 dB
           por bloque (unos 11 dB/s). */
        float pk = 0;
        for (int i = 0; i < frames; i++) {
            float a = wb[0][i] < 0 ? -wb[0][i] : wb[0][i], b = wb[1][i] < 0 ? -wb[1][i] : wb[1][i];
            if (a > pk) pk = a;
            if (b > pk) pk = b;
        }
        const float T = 24576.0f;
        float want = lim * 1.029f;                       /* recuperar poco a poco... */
        if (pk * want > T) want = T / pk;                /* ...sin pasarse del umbral en este bloque */
        if (want > 1.0f) want = 1.0f;
        float g0 = lim, g1 = want;
        lim = want;
        if (g0 != 1.0f || g1 != 1.0f) {
            int nf = g1 < g0 ? (frames < 64 ? frames : 64) : frames;   /* bajar rapido, subir despacio */
            float g = g0, dg = (g1 - g0) / nf;
            for (int i = 0; i < frames; i++) {
                if (i < nf) g += dg; else g = g1;
                wb[0][i] *= g; wb[1][i] *= g;
            }
        }
        for (int i = 0; i < frames; i++) { buf[2 * i] = (short)soft(wb[0][i]); buf[2 * i + 1] = (short)soft(wb[1][i]); }
        int n = 0;                              /* las bandas ya fundidas salen de la lista */
        for (int k = 0; k < nactive; k++)
            if (fading[active[k]]) fading[active[k]] = 0; else active[n++] = active[k];
        nactive = n;
    } else if (frames >= 2) {
        for (int c = 0; c < 2; c++) { last_in[c][0] = buf[2 * (frames - 1) + c]; last_in[c][1] = buf[2 * (frames - 2) + c]; }
    }
    if (!meter) { dsp_rms[0] = dsp_rms[1] = dsp_peak[0] = dsp_peak[1] = 0; return; }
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
    /* copia para el espectro: ~4 KB por bloque, nada al lado del ecualizador */
    if (frames >= DSP_SCOPE) memcpy(dsp_scope, buf + 2 * (frames - DSP_SCOPE), sizeof dsp_scope);
    else if (frames > 0) {
        memmove(dsp_scope, dsp_scope + 2 * frames, (DSP_SCOPE - frames) * 2 * sizeof(short));
        memcpy(dsp_scope + 2 * (DSP_SCOPE - frames), buf, frames * 2 * sizeof(short));
    }
    dsp_scope_seq++;
}
