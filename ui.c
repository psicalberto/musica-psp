/* Interfaz grafica de Musica PSP (480x272) con SDL2 + SDL2_ttf + SDL2_gfx */
#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>
#include "geo.h"
#include <math.h>
#include <string.h>
#include <stdio.h>
#include "ui.h"
#include "library.h"
#include "dsp.h"

#define W 480
#define H 272
#define RGB(c) (Uint8)((c) >> 16), (Uint8)((c) >> 8), (Uint8)(c), 255

/* paleta */
#define BG      0x0b0b0c
#define LINE    0x1f1f22
#define TEXT    0xf2f2f2
#define GREY    0xa6a6ad
#define LIGHT   0xd0d0d6
#define DIM     0x8e8e96
#define ACCENT  0xff8a3d
#define CARD    0x17171a
#define CARDB   0x26262b
#define SELBG   0x1d1d21
#define GREEN   0x7fd18b
/* casete */
#define C_BG    0x121110
#define C_BODY  0x2b2724
#define C_EDGE  0x3d3631
#define C_LABEL 0xefe6d2
#define C_INK   0x2b2724
#define C_INK2  0x5a5048
#define C_DARK  0x171411
#define C_TAPE  0x4a2e1c
#define C_BLUE  0x2f6f8f
#define C_GREY  0xa89f92
/* tocadiscos: fondo gris para que el disco negro destaque en la pantalla de la PSP */
#define V_BG    0x3a3a40
#define V_LINE  0x4a4a51

static SDL_Renderer *R;
static TTF_Font *f8, *f9, *f10, *f12, *b8, *b9, *b10, *b20, *hw13, *hw19;
static unsigned g_frame;

/* ---------- texto con cache ---------- */
typedef struct { TTF_Font *f; char s[96]; Uint32 col; SDL_Texture *t; int w, h; unsigned used; } TC;
static TC cache[96];

static SDL_Texture *text_tex(TTF_Font *f, const char *s, Uint32 col, int *w, int *h) {
    char buf[96];
    snprintf(buf, sizeof buf, "%s", s);
    if (strlen(s) >= sizeof buf) {   /* recortado: no dejar una letra UTF-8 a medias */
        size_t n = strlen(buf), i = n - 1;
        while (i > 0 && (buf[i] & 0xC0) == 0x80) i--;
        unsigned char c = (unsigned char)buf[i];
        size_t need = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
        if (n - i < need) buf[i] = 0;
    }
    TC *victim = &cache[0];
    for (int i = 0; i < 96; i++) {
        TC *c = &cache[i];
        if (c->t && c->f == f && c->col == col && !strcmp(c->s, buf)) {
            c->used = g_frame; *w = c->w; *h = c->h; return c->t;
        }
        if (!c->t || c->used < victim->used) victim = c;
    }
    if (victim->t) SDL_DestroyTexture(victim->t);
    victim->t = NULL;
    SDL_Color sc = { (Uint8)(col >> 16), (Uint8)(col >> 8), (Uint8)col, 255 };
    /* la PSP no admite texturas de mas de 512 px: recortar por letras enteras y poner "…" */
    int tw, th;
    if (buf[0] && TTF_SizeUTF8(f, buf, &tw, &th) == 0 && tw > 500) {
        size_t n = strlen(buf);
        while (n > 0) {
            do n--; while (n > 0 && (buf[n] & 0xC0) == 0x80);   /* quitar una letra UTF-8 entera */
            if (n > sizeof buf - 4) continue;
            memcpy(buf + n, "…", 4);
            if (TTF_SizeUTF8(f, buf, &tw, &th) == 0 && tw <= 500) break;
        }
    }
    SDL_Surface *sf = TTF_RenderUTF8_Blended(f, buf[0] ? buf : " ", sc);
    if (!sf) return NULL;
    /* ancho multiplo de 16: las texturas estrechas o de ancho raro salian corruptas en la PSP */
    int pw = (sf->w + 15) & ~15;
    SDL_Surface *ps = SDL_CreateRGBSurfaceWithFormat(0, pw, sf->h, 32, SDL_PIXELFORMAT_ARGB8888);
    if (ps) {
        SDL_FillRect(ps, NULL, 0);
        SDL_SetSurfaceBlendMode(sf, SDL_BLENDMODE_NONE);
        SDL_BlitSurface(sf, NULL, ps, NULL);
        victim->t = SDL_CreateTextureFromSurface(R, ps);
        SDL_FreeSurface(ps);
    } else victim->t = SDL_CreateTextureFromSurface(R, sf);
    victim->w = sf->w; victim->h = sf->h;
    SDL_FreeSurface(sf);
    if (!victim->t) return NULL;
    victim->f = f; victim->col = col; victim->used = g_frame;
    snprintf(victim->s, sizeof victim->s, "%s", s);
    *w = victim->w; *h = victim->h;
    return victim->t;
}
/* align: 0 izquierda, 1 derecha, 2 centro. Si no cabe en maxw, se desplaza (marquesina). Devuelve ancho. */
static int txt(TTF_Font *f, const char *s, int x, int y, Uint32 col, int maxw, int align) {
    int w, h;
    SDL_Texture *t = text_tex(f, s, col, &w, &h);
    if (!t) return 0;
    if (maxw <= 0 || w <= maxw) {
        int dx = align == 1 ? x - w : align == 2 ? x - w / 2 : x;
        SDL_Rect src = { 0, 0, w, h }, d = { dx, y, w, h };
        SDL_RenderCopy(R, t, &src, &d);
        return w;
    }
    int extra = w - maxw, cyc = extra + 150, p = (g_frame / 2) % cyc;
    int off = p < 60 ? 0 : (p < 60 + extra ? p - 60 : extra);
    SDL_Rect src = { off, 0, maxw, h }, d = { x, y, maxw, h };
    SDL_RenderCopy(R, t, &src, &d);
    return maxw;
}
static int txtw(TTF_Font *f, const char *s) { int w, h; return text_tex(f, s, 0xffffff, &w, &h) ? w : 0; }

/* ---------- formas ---------- */
static void rect(int x, int y, int w, int h, Uint32 c) { boxRGBA(R, x, y, x + w - 1, y + h - 1, RGB(c)); }
static void rrect(int x, int y, int w, int h, int r, Uint32 c) { roundedBoxRGBA(R, x, y, x + w - 1, y + h - 1, r, RGB(c)); }
static void rrect_o(int x, int y, int w, int h, int r, Uint32 c) { roundedRectangleRGBA(R, x, y, x + w - 1, y + h - 1, r, RGB(c)); }
static void disc(int x, int y, int r, Uint32 c) { filledCircleRGBA(R, x, y, r, RGB(c)); }
static void ring(int x, int y, int r, Uint32 c) { aacircleRGBA(R, x, y, r, RGB(c)); }
static void clear(Uint32 c) { SDL_SetRenderDrawColor(R, RGB(c)); SDL_RenderClear(R); }

/* ---------- iconos ---------- */
static void ic_play(int cx, int cy, int s, Uint32 c) { filledTrigonRGBA(R, cx - s / 2 + 1, cy - s / 2, cx - s / 2 + 1, cy + s / 2, cx + s / 2 + 1, cy, RGB(c)); }
static void ic_pause(int cx, int cy, int s, Uint32 c) { rect(cx - s / 2, cy - s / 2, s / 3, s, c); rect(cx + s / 2 - s / 3, cy - s / 2, s / 3, s, c); }
static void ic_next(int cx, int cy, int s, Uint32 c, int dir) {
    int h = s / 2;
    if (dir > 0) { filledTrigonRGBA(R, cx - h, cy - h, cx - h, cy + h, cx + h - 3, cy, RGB(c)); rect(cx + h - 2, cy - h, 2, s, c); }
    else { filledTrigonRGBA(R, cx + h, cy - h, cx + h, cy + h, cx - h + 3, cy, RGB(c)); rect(cx - h, cy - h, 2, s, c); }
}
static void ic_shuffle(int cx, int cy, Uint32 c) {
    thickLineRGBA(R, cx - 7, cy + 5, cx + 5, cy - 5, 2, RGB(c));
    thickLineRGBA(R, cx - 7, cy - 5, cx + 5, cy + 5, 2, RGB(c));
    filledTrigonRGBA(R, cx + 4, cy - 8, cx + 8, cy - 5, cx + 4, cy - 2, RGB(c));
    filledTrigonRGBA(R, cx + 4, cy + 2, cx + 8, cy + 5, cx + 4, cy + 8, RGB(c));
}
static void ic_battery(int x, int y, int pct, Uint32 c) {
    rrect_o(x, y, 15, 8, 1, c);
    rect(x + 15, y + 2, 2, 4, c);
    int w = pct < 0 ? 0 : 11 * pct / 100;
    rect(x + 2, y + 2, w, 4, pct < 20 ? 0xff5a4f : GREEN);
}
/* boton de la PSP + etiqueta; devuelve x siguiente */
enum { B_CIRCLE, B_CROSS, B_TRI, B_SQUARE, B_TEXT, B_UPDOWN, B_LEFTRIGHT };
static int glyph(int x, int y, int b, const char *key, Uint32 c) {
    int cy = y + 6;
    switch (b) {
    case B_CIRCLE: ring(x + 4, cy, 4, c); x += 11; break;
    case B_CROSS: aalineRGBA(R, x, cy - 4, x + 8, cy + 4, RGB(c)); aalineRGBA(R, x, cy + 4, x + 8, cy - 4, RGB(c)); x += 11; break;
    case B_TRI: aatrigonRGBA(R, x + 4, cy - 4, x, cy + 4, x + 8, cy + 4, RGB(c)); x += 11; break;
    case B_SQUARE: rectangleRGBA(R, x, cy - 4, x + 8, cy + 4, RGB(c)); x += 11; break;
    case B_UPDOWN: filledTrigonRGBA(R, x, cy - 1, x + 8, cy - 1, x + 4, cy - 6, RGB(c)); filledTrigonRGBA(R, x, cy + 1, x + 8, cy + 1, x + 4, cy + 6, RGB(c)); x += 12; break;
    case B_LEFTRIGHT: filledTrigonRGBA(R, x + 5, cy - 4, x + 5, cy + 4, x, cy, RGB(c)); filledTrigonRGBA(R, x + 8, cy - 4, x + 8, cy + 4, x + 13, cy, RGB(c)); x += 17; break;
    default: x += txt(b8, key, x, y, c, 0, 0) + 4; break;
    }
    return x;
}
static int hint(int x, int y, int b, const char *key, const char *label, Uint32 c) {
    x = glyph(x, y, b, key, c);
    return x + txt(f8, label, x, y, c, 0, 0) + 10;
}

/* ---------- utilidades de pista ---------- */
static void tinfo(int i, char *title, int tn, char *artist, int an, char *album, int bn) {
    snprintf(title, tn, "%s", lib_title(i));
    snprintf(artist, an, "%s", lib_artist(i));
    snprintf(album, bn, "%s", lib_album(i));
}
static void fmt_time(char *b, int n, int s) { if (s < 0) s = 0; snprintf(b, n, "%d:%02d", s / 60, s % 60); }
static void fmt_khz(char *b, int n, int rate) {
    if (rate % 1000 == 0) snprintf(b, n, "%d kHz", rate / 1000);
    else snprintf(b, n, "%.1f kHz", rate / 1000.0);
}
static Uint32 fmt_color(const char *path) {
    const char *e = strrchr(path, '.');
    if (e && !strcasecmp(e, ".flac")) return ACCENT;
    if (e && (!strcasecmp(e, ".ogg") || !strcasecmp(e, ".oga"))) return C_BLUE;
    return 0x7a7a84;
}
static const char *ext_name(const char *path) {
    const char *e = strrchr(path, '.');
    if (e && !strcasecmp(e, ".flac")) return "FLAC";
    if (e && (!strcasecmp(e, ".ogg") || !strcasecmp(e, ".oga"))) return "OGG";
    return "MP3";
}

/* barra superior comun */
static void topbar(const UiState *s, const char *left, Uint32 bg, Uint32 fg, Uint32 strong, Uint32 line) {
    rect(0, 0, W, 22, bg);
    if (line) rect(0, 22, W, 1, line);
    char b[64];
    int x = 14 + txt(b10, left, 14, 4, strong, 300, 0);
    if (s->cur >= 0 && s->screen == SCREEN_PLAYING && s->qlen > 0) { snprintf(b, sizeof b, "  ·  %d / %d", s->qpos + 1, s->qlen); txt(f10, b, x, 4, fg, 0, 0); }
    snprintf(b, sizeof b, "%d%%", s->battery < 0 ? 100 : s->battery);
    int rx = W - 14 - txtw(f10, b);
    txt(f10, b, rx, 4, fg, 0, 0);
    ic_battery(rx - 22, 7, s->battery, fg);
    int ex = rx - 30;
    if (s->shuffle) { ic_shuffle(rx - 40, 11, ACCENT); ex = rx - 56; }
    int eq = 0; for (int i = 0; i < EQ_BANDS; i++) eq |= s->eq_db[i];
    if (s->boost > 0) {   /* volumen reforzado: "+6" a la izquierda de EQ */
        char v[8]; snprintf(v, sizeof v, "+%d", s->boost);
        if (eq) { txt(b9, "EQ", ex, 5, ACCENT, 0, 1); ex -= txtw(b9, "EQ") + 6; }
        txt(b9, v, ex, 5, ACCENT, 0, 1);
    } else if (eq) txt(b9, "EQ", ex, 5, ACCENT, 0, 1);
}
static void nothing_playing(const UiState *s, Uint32 fg) {
    txt(b10, "Nada sonando", W / 2, 110, fg, 0, 2);
    txt(f9, s->qlen > 0 ? "X: reproducir la lista  ·  START: biblioteca" : "Pulsa START para ir a la biblioteca", W / 2, 128, fg, 0, 2);
}

/* ---------- vumetro ---------- */
static float vu_lv[2], vu_pk[2];
static int vu_hold[2];
static float vu_norm(int v) {          /* -48 dB .. 0 dB -> 0..1 */
    if (v < 2) return 0;
    float n = (20.0f * log10f(v / 32767.0f) + 48.0f) / 48.0f;
    return n < 0 ? 0 : n > 1 ? 1 : n;
}
static void vu_update(const UiState *s) {
    int live = s->cur >= 0 && !s->paused;
    for (int c = 0; c < 2; c++) {
        float r = live ? vu_norm(s->vu_rms[c]) : 0, p = live ? vu_norm(s->vu_peak[c]) : 0;
        vu_lv[c] = r > vu_lv[c] ? vu_lv[c] + (r - vu_lv[c]) * 0.6f : vu_lv[c] - 0.02f;   /* sube rapido, baja suave */
        if (vu_lv[c] < 0) vu_lv[c] = 0;
        if (p >= vu_pk[c]) { vu_pk[c] = p; vu_hold[c] = 30; }        /* marca de pico: 0,5 s quieta */
        else if (vu_hold[c] > 0) vu_hold[c]--;
        else if ((vu_pk[c] -= 0.012f) < 0) vu_pk[c] = 0;
    }
}
static Uint32 vu_col(float f, int vintage) {
    if (f > 0.88f) return 0xff5a4f;
    if (f > 0.70f) return vintage ? 0xff8a3d : 0xffc857;
    return vintage ? 0xe5c07b : GREEN;
}
/* barra de segmentos; vertical: crece hacia arriba desde y+h */
static void vu_bar(int x, int y, int w, int h, int nseg, int c, int vertical, int vintage, Uint32 off) {
    int len = vertical ? h : w, gap = 2, sl = (len - (nseg - 1) * gap) / nseg;
    int pki = vu_pk[c] > 0.02f ? (int)(vu_pk[c] * nseg) : -1;
    if (pki >= nseg) pki = nseg - 1;
    for (int i = 0; i < nseg; i++) {
        float f = (i + 0.5f) / nseg;
        Uint32 col = (f <= vu_lv[c] || i == pki) ? vu_col(f, vintage) : off;
        if (vertical) rect(x, y + h - (i + 1) * sl - i * gap, w, sl, col);
        else rect(x + i * (sl + gap), y, sl, h, col);
    }
}

/* ---------- estilo Hi-Fi ---------- */
static void cover_art(int x, int y, int sz, const char *seed) {
    rrect(x, y, sz, sz, 7, CARD);
    rrect_o(x, y, sz, sz, 7, CARDB);
    int cx = x + sz / 2, cy = y + sz / 2, r = sz * 59 / 165;
    unsigned hsh = 5381; for (const char *p = seed; *p; p++) hsh = hsh * 33 + (unsigned char)*p;
    static const Uint32 pal[] = { ACCENT, C_BLUE, GREEN, 0xc9a4ff, 0xe5c07b };
    disc(cx, cy, r, 0x111113);
    ring(cx, cy, r * 96 / 118, CARDB);
    ring(cx, cy, r * 74 / 118, CARDB);
    disc(cx, cy, r * 52 / 118, pal[hsh % 5]);
    disc(cx, cy, 4, BG);
}
static void meta_badges(const UiState *s, int x, int y) {
    char b[48];
    int w = txtw(b9, s->fmt) + 12;
    rrect(x, y, w, 15, 3, ACCENT);
    txt(b9, s->fmt, x + 6, y + 1, 0x140a02, 0, 0);
    x += w + 5;
    char k[16]; fmt_khz(k, sizeof k, s->src_rate ? s->src_rate : s->rate);
    if (s->bits) snprintf(b, sizeof b, "%d bit · %s", s->bits, k); else snprintf(b, sizeof b, "%s · %s", k, s->chans == 2 ? "estéreo" : "mono");
    w = txtw(f9, b) + 12;
    rrect_o(x, y, w, 15, 3, 0x3a3a40);
    txt(f9, b, x + 6, y + 1, LIGHT, 0, 0);
    x += w + 5;
    if (s->kbps > 0) {
        snprintf(b, sizeof b, "%d kbps", s->kbps);
        w = txtw(f9, b) + 12;
        rrect_o(x, y, w, 15, 3, 0x3a3a40);
        txt(f9, b, x + 6, y + 1, LIGHT, 0, 0);
    }
}
static void progress(const UiState *s, int x, int y, int w, Uint32 track, Uint32 fill, Uint32 knob, Uint32 tc) {
    float p = s->len > 0 ? (float)s->pos / s->len : 0; if (p > 1) p = 1;
    rrect(x, y, w, 3, 1, track);
    if (p > 0) rrect(x, y, (int)(w * p) < 2 ? 2 : (int)(w * p), 3, 1, fill);
    if (knob) disc(x + (int)(w * p), y + 1, 4, knob);
    char a[16], b[16];
    fmt_time(a, sizeof a, s->pos); fmt_time(b, sizeof b, s->len);
    txt(f9, a, x, y + 8, tc, 0, 0);
    txt(f9, s->len > 0 ? b : "--:--", x + w, y + 8, tc, 0, 1);
}
static void transport(const UiState *s, int x, int cy, Uint32 fg, Uint32 dim, Uint32 btn, Uint32 btnfg) {
    ic_shuffle(x + 12, cy, s->shuffle ? ACCENT : dim == LIGHT ? 0x9a9aa2 : dim);   /* apagado: que no parezca activo */
    ic_next(x + 48, cy, 13, fg, -1);
    disc(x + 88, cy, 18, btn);
    if (s->paused) ic_play(x + 88, cy, 13, btnfg); else ic_pause(x + 88, cy, 13, btnfg);
    ic_next(x + 128, cy, 13, fg, 1);
    /* boton de la PSP que controla cada uno */
    int gy = cy + 21;
    glyph(x + 8, gy, B_TRI, NULL, dim);
    glyph(x + 48 - txtw(b8, "L") / 2, gy, B_TEXT, "L", dim);
    glyph(x + 84, gy, B_CIRCLE, NULL, dim);
    glyph(x + 128 - txtw(b8, "R") / 2, gy, B_TEXT, "R", dim);
}
static int g_eq_shown;   /* panel del ecualizador abierto: las ayudas son las suyas */
static void bottom_hints(int y, Uint32 bg, Uint32 line, Uint32 c) {
    rect(0, y, W, H - y, bg);
    if (line) rect(0, y, W, 1, line);
    int x = 10; y += 4;
    if (g_eq_shown) {
        x = hint(x, y, B_LEFTRIGHT, NULL, "Banda", c);
        x = hint(x, y, B_UPDOWN, NULL, "Nivel", c);
        x = hint(x, y, B_TEXT, "L/R", "Preajuste", c);
        x = hint(x, y, B_CIRCLE, NULL, "Cerrar", c);
        hint(x, y, B_SQUARE, NULL, "Parar", c);
        return;
    }
    x = hint(x, y, B_CIRCLE, NULL, "Pausa", c);
    x = hint(x, y, B_TEXT, "L/R", "Pista", c);
    x = hint(x, y, B_TRI, NULL, "Aleatorio", c);
    x = hint(x, y, B_UPDOWN, NULL, "Estilo", c);
    x = hint(x, y, B_TEXT, "SELECT", "EQ", c);
    hint(x, y, B_TEXT, "START", "Biblioteca", c);
}
static void draw_hifi(const UiState *s) {
    clear(BG);
    topbar(s, "Ahora suena", BG, GREY, TEXT, LINE);
    if (s->cur < 0) { nothing_playing(s, GREY); bottom_hints(252, BG, LINE, DIM); return; }
    char t[128], ar[96], al[96];
    tinfo(s->cur, t, sizeof t, ar, sizeof ar, al, sizeof al);
    cover_art(18, 36, 165, al[0] ? al : t);
    int x = 203, w = W - x - 18;
    meta_badges(s, x, 36);
    txt(b20, t, x, 56, 0xffffff, w, 0);
    txt(f12, ar, x, 86, LIGHT, w, 0);
    txt(f10, al, x, 104, GREY, w, 0);
    progress(s, x, 130, w, CARDB, ACCENT, 0xffffff, GREY);
    transport(s, x + (w - 140) / 2, 175, TEXT, GREY, TEXT, BG);
    /* vumetro estereo con escala en dB */
    int vx = 34, vw = W - vx - 36;
    txt(f9, "L", 19, 205, GREY, 0, 0);
    txt(f9, "R", 19, 218, GREY, 0, 0);
    vu_bar(vx, 210, vw, 7, 48, 0, 0, 0, 0x1f1f22);
    vu_bar(vx, 223, vw, 7, 48, 1, 0, 0, 0x1f1f22);
    static const int marks[] = { -40, -30, -20, -12, -6, -3, 0 };
    for (int i = 0; i < 7; i++) {
        char m[8]; snprintf(m, sizeof m, "%d", marks[i]);
        int mx = vx + (int)(vw * (marks[i] + 48) / 48.0f);
        txt(f9, m, mx, 233, DIM, 0, 2);
    }
    txt(f9, "dB", W - 16, 233, DIM, 0, 1);
    bottom_hints(252, BG, LINE, DIM);
}

/* ---------- estilo casete ---------- */
static void hub(int cx, int cy, float ang) {
    disc(cx, cy, 12, C_LABEL);
    disc(cx, cy, 4, C_DARK);
    for (int k = 0; k < 6; k++) {
        float a = ang + k * (float)M_PI / 3;
        int x1 = cx + (int)lroundf(cosf(a) * 6), y1 = cy + (int)lroundf(sinf(a) * 6);
        int x2 = cx + (int)lroundf(cosf(a) * 11), y2 = cy + (int)lroundf(sinf(a) * 11);
        thickLineRGBA(R, x1, y1, x2, y2, 2, RGB(C_DARK));
    }
}
#define RGBA(c, al) (Uint8)((c) >> 16), (Uint8)((c) >> 8), (Uint8)(c), (Uint8)(al)
static void draw_casete(const UiState *s) {
    clear(C_BG);
    topbar(s, "Cinta", C_BG, C_GREY, C_LABEL, 0);
    char t[128], ar[96], al[96];
    int playing = s->cur >= 0;
    if (playing) tinfo(s->cur, t, sizeof t, ar, sizeof ar, al, sizeof al);
    else { snprintf(t, sizeof t, "Cinta vacía"); ar[0] = al[0] = 0; }

    int X = 70, Y = 28;
    float p = s->len > 0 ? (float)s->pos / s->len : 0; if (p > 1) p = 1;
    float rmin = 15, rmax = 44;
    int rl = (int)sqrtf(rmin * rmin + (rmax * rmax - rmin * rmin) * (1 - p));
    int rr = (int)sqrtf(rmin * rmin + (rmax * rmax - rmin * rmin) * p);
    int c1x = X + 105, c2x = X + 235, ccy = Y + 114;
    int g1x = X + 46, g2x = X + 294, gy = Y + 174;   /* rodillos guia */

    /* --- por dentro (se ve a traves del plastico) --- */
    /* recorrido de la cinta: rollo izq -> rodillo -> cabezal -> rodillo -> rollo der */
    thickLineRGBA(R, c1x - rl, ccy, g1x - 5, gy, 2, RGB(0x3a2416));
    thickLineRGBA(R, g1x, gy + 5, g2x, gy + 5, 2, RGB(0x3a2416));
    thickLineRGBA(R, c2x + rr, ccy, g2x + 5, gy, 2, RGB(0x3a2416));
    disc(g1x, gy, 6, 0xd0d0d6); disc(g1x, gy, 2, C_DARK);
    disc(g2x, gy, 6, 0xd0d0d6); disc(g2x, gy, 2, C_DARK);
    disc(c1x, ccy, rl, C_TAPE); ring(c1x, ccy, rl, 0x6a4128);
    disc(c2x, ccy, rr, C_TAPE); ring(c2x, ccy, rr, 0x6a4128);
    for (int k = rl - 6; k > 16; k -= 7) ring(c1x, ccy, k, 0x553522);
    for (int k = rr - 6; k > 16; k -= 7) ring(c2x, ccy, k, 0x553522);
    static float ang = 0;
    if (playing && !s->paused) ang += 0.05f;
    hub(c1x, ccy, ang);
    hub(c2x, ccy, ang);
    /* piezas internas: almohadilla del cabezal y guias */
    rrect(X + 160, Y + 170, 20, 8, 2, 0x8e8e96);
    rect(X + 150, Y + 182, 40, 3, 0x6a6a72);

    /* --- carcasa transparente ahumada --- */
    roundedBoxRGBA(R, X, Y, X + 339, Y + 189, 11, RGBA(0xb8c4d0, 34));
    roundedRectangleRGBA(R, X, Y, X + 339, Y + 189, 11, RGBA(0xd8e0e8, 150));
    roundedRectangleRGBA(R, X + 1, Y + 1, X + 338, Y + 188, 10, RGBA(0xd8e0e8, 70));
    /* ventana central (marco mas marcado) */
    roundedRectangleRGBA(R, X + 52, Y + 78, X + 288, Y + 150, 34, RGBA(0xd8e0e8, 110));
    /* parte inferior trapezoidal */
    Sint16 vx[4] = { X + 90, X + 250, X + 265, X + 75 }, vy[4] = { Y + 158, Y + 158, Y + 189, Y + 189 };
    filledPolygonRGBA(R, vx, vy, 4, RGBA(0xb8c4d0, 26));
    aapolygonRGBA(R, vx, vy, 4, RGBA(0xd8e0e8, 120));
    /* tornillos */
    int sx[5] = { X + 9, X + 330, X + 9, X + 330, X + 170 }, sy[5] = { Y + 9, Y + 9, Y + 180, Y + 180, Y + 150 };
    for (int i = 0; i < 5; i++) {
        disc(sx[i], sy[i], 4, 0x9a9aa2);
        aalineRGBA(R, sx[i] - 2, sy[i], sx[i] + 2, sy[i], RGBA(C_DARK, 255));
        aalineRGBA(R, sx[i], sy[i] - 2, sx[i], sy[i] + 2, RGBA(C_DARK, 255));
    }
    /* reflejo del plastico */
    thickLineRGBA(R, X + 300, Y + 14, X + 255, Y + 176, 6, RGBA(0xffffff, 14));
    thickLineRGBA(R, X + 316, Y + 14, X + 274, Y + 176, 2, RGBA(0xffffff, 18));

    /* --- etiqueta (tira superior) --- */
    int LX = X + 18, LY = Y + 12, LW = 304, LH = 58;
    rrect(LX, LY, LW, LH, 4, C_LABEL);
    rect(LX + 2, LY, LW - 4, 5, ACCENT);
    rect(LX, LY + 7, LW, 2, C_BLUE);
    txt(hw19, t, LX + 10, LY + 10, C_INK, 236, 0);
    txt(b9, "LADO A", LX + LW - 10, LY + 15, C_INK, 0, 1);
    char sub[200];
    snprintf(sub, sizeof sub, "%s%s%s", ar, (ar[0] && al[0]) ? " · " : "", al);
    txt(hw13, sub, LX + 10, LY + 36, C_INK2, 236, 0);
    txt(b8, "C90", LX + LW - 10, LY + 40, C_INK2, 0, 1);

    /* --- tiempo y formato debajo --- */
    char a[16], b[16], f[96];
    fmt_time(a, sizeof a, s->pos); fmt_time(b, sizeof b, s->len);
    if (playing) {
        char k[16]; fmt_khz(k, sizeof k, s->src_rate ? s->src_rate : s->rate);
        if (s->bits) snprintf(f, sizeof f, "%s / %s   ·   %s · %d/%s", a, s->len > 0 ? b : "--:--", s->fmt, s->bits, k);
        else snprintf(f, sizeof f, "%s / %s   ·   %s · %s", a, s->len > 0 ? b : "--:--", s->fmt, k);
        txt(f9, f, W / 2, 226, C_GREY, 0, 2);
    } else if (s->qlen > 0) txt(f9, "X: reproducir la lista  ·  START: biblioteca", W / 2, 226, C_GREY, 0, 2);
    /* vumetros de LEDs a los lados de la cinta */
    vu_bar(28, 40, 16, 168, 16, 0, 1, 1, 0x2a2522);
    vu_bar(436, 40, 16, 168, 16, 1, 1, 1, 0x2a2522);
    txt(f10, "L", 36, 211, C_GREY, 0, 2);
    txt(f10, "R", 444, 211, C_GREY, 0, 2);
    bottom_hints(252, C_BG, 0, C_GREY);
}

/* ---------- estilo vinilo ---------- */
static void draw_vinilo(const UiState *s) {
    clear(V_BG);
    topbar(s, "Tocadiscos", V_BG, LIGHT, TEXT, V_LINE);
    int playing = s->cur >= 0;
    char t[128], ar[96], al[96];
    if (playing) tinfo(s->cur, t, sizeof t, ar, sizeof ar, al, sizeof al);
    int cx = 128, cy = 138, R0 = 104;
    /* plato */
    disc(cx, cy, R0 + 8, 0x26262a);   /* borde del plato */
    disc(cx, cy, R0 + 6, 0x1a1a1d);
    disc(cx, cy, R0, 0x0e0e10);
    for (int r = R0 - 6; r > 42; r -= 5) ring(cx, cy, r, (r / 5) % 2 ? 0x1b1b1f : 0x141417);
    static float ang = 0;
    if (playing && !s->paused) ang += 0.035f; /* ~33 rpm a 60 fps */
    /* brillos que giran */
    for (int k = 0; k < 2; k++) {
        float a = ang + k * (float)M_PI;
        for (int d = -2; d <= 2; d++) {
            float aa = a + d * 0.025f;
            aalineRGBA(R, cx + (int)(cosf(aa) * 46), cy + (int)(sinf(aa) * 46),
                       cx + (int)(cosf(aa) * (R0 - 8)), cy + (int)(sinf(aa) * (R0 - 8)), 0x3a, 0x3a, 0x40, 255);
        }
    }
    unsigned hsh = 5381; const char *seed = playing ? (al[0] ? al : t) : "x";
    for (const char *p = seed; *p; p++) hsh = hsh * 33 + (unsigned char)*p;
    static const Uint32 pal[] = { ACCENT, C_BLUE, GREEN, 0xc9a4ff, 0xe5c07b };
    disc(cx, cy, 38, pal[hsh % 5]);
    ring(cx, cy, 30, 0x00000000 | (pal[hsh % 5] & 0xfefefe) >> 1);
    /* marca en la etiqueta para ver el giro */
    disc(cx + (int)(cosf(ang) * 24), cy + (int)(sinf(ang) * 24), 3, 0x111113);
    disc(cx, cy, 4, 0xd0d0d6);
    /* brazo: se mueve hacia el centro con el progreso */
    float p = s->len > 0 ? (float)s->pos / s->len : 0; if (p > 1) p = 1;
    int px = 238, py = 44;
    float a0 = playing ? 1.70f + 0.45f * p : 1.45f;   /* angulo del brazo */
    int ex = px + (int)(cosf(a0) * 118), ey = py + (int)(sinf(a0) * 118);
    disc(px, py, 10, 0x3a3a40); disc(px, py, 5, 0x8e8e96);
    thickLineRGBA(R, px, py, ex, ey, 3, RGB(0xc8c8ce));
    float pa = a0 + 0.5f;
    thickLineRGBA(R, ex, ey, ex + (int)(cosf(pa) * 12), ey + (int)(sinf(pa) * 12), 7, RGB(0x8e8e96));
    /* datos */
    int x = 262, w = W - x - 16;
    if (!playing) { txt(b10, "Nada sonando", x, 100, LIGHT, w, 0); txt(f9, s->qlen > 0 ? "X: reproducir" : "START: biblioteca", x, 118, LIGHT, w, 0); if (s->qlen > 0) txt(f9, "START: biblioteca", x, 134, LIGHT, w, 0); }
    else {
        txt(b20, t, x, 58, 0xffffff, w, 0);
        txt(f12, ar, x, 88, LIGHT, w, 0);
        txt(f10, al, x, 106, LIGHT, w, 0);
        char k[16], f[64]; fmt_khz(k, sizeof k, s->src_rate ? s->src_rate : s->rate);
        if (s->bits) snprintf(f, sizeof f, "%s · %d bit · %s", s->fmt, s->bits, k);
        else snprintf(f, sizeof f, "%s · %d kbps · %s", s->fmt, s->kbps, k);
        txt(f9, f, x, 126, ACCENT, w, 0);
        /* arriba izquierdo, abajo derecho */
        vu_bar(x, 34, w, 4, 32, 0, 0, 0, 0x2a2a2f);
        vu_bar(x, 42, w, 4, 32, 1, 0, 0, 0x2a2a2f);
        progress(s, x, 154, w, 0x232327, ACCENT, 0xffffff, LIGHT);
        transport(s, x + (w - 140) / 2, 200, TEXT, LIGHT, TEXT, V_BG);
    }
    bottom_hints(252, V_BG, V_LINE, LIGHT);
}

/* ---------- biblioteca ---------- */
static void ic_folder(int x, int y, Uint32 c) { rrect(x, y + 3, 22, 17, 2, c); rrect(x, y, 10, 6, 2, c); }
static void ic_chevron(int x, int cy, Uint32 c) { thickLineRGBA(R, x, cy - 4, x + 4, cy, 2, RGB(c)); thickLineRGBA(R, x + 4, cy, x, cy + 4, 2, RGB(c)); }
static void draw_library(const UiState *s) {
    clear(BG);
    topbar(s, s->crumb ? s->crumb : "Biblioteca", BG, GREY, TEXT, LINE);
    /* menu lateral */
    rect(110, 23, 1, 201, LINE);
    static const char *menu[VIEW_COUNT] = { "Canciones", "Artistas", "Álbumes", "Carpetas" };
    for (int i = 0; i < VIEW_COUNT; i++) {
        int y = 31 + i * 26, on = i == s->view;
        if (on) {
            rrect(6, y, 98, 22, 5, s->menu_focus ? 0x2a2a30 : SELBG);
            rect(6, y + 2, 2, 18, ACCENT);
            if (s->menu_focus) rrect_o(6, y, 98, 22, 5, ACCENT);
        }
        txt(on ? b10 : f10, menu[i], 16, y + 4, on ? 0xffffff : GREY, 0, 0);
    }
    /* autoria, siempre a la vista bajo el menu */
    txt(f9, "Hecho por", 16, 140, DIM, 90, 0);
    txt(f9, "Luis Alberto", 16, 152, GREY, 90, 0);
    txt(f9, "Pino Contreras", 16, 164, GREY, 90, 0);
    txt(f9, "github.com/", 16, 176, DIM, 90, 0);
    txt(f9, "psicalberto", 16, 188, DIM, 90, 0);
    char cnt[32]; snprintf(cnt, sizeof cnt, "%d canciones", s->ntracks);
    txt(f9, cnt, 16, 204, DIM, 0, 0);
    /* lista */
    if (s->nitems == 0) txt(f10, s->ntracks ? "Carpeta vacía" : "No hay canciones en MUSIC", 290, 110, GREY, 0, 2);
    for (int r = 0; r < LIB_ROWS; r++) {
        int i = s->top + r;
        if (i >= s->nitems) break;
        const LibItem *it = &s->items[i];
        int y = 28 + r * 32, sel = i == s->sel && !s->menu_focus;
        if (i == s->sel) rrect(118, y, W - 128, 30, 5, sel ? SELBG : 0x141416);
        char sub[200];
        int tx = 155, tw = W - 155 - 60;
        Uint32 tc = TEXT;
        switch (it->type) {
        case IT_TRACK: {
            rrect(125, y + 4, 22, 22, 3, fmt_color(s->tracks[it->track]));
            if (it->track == s->cur) { if (s->paused) ic_pause(136, y + 15, 9, 0x140a02); else ic_play(136, y + 15, 9, 0x140a02); tc = ACCENT; }
            const char *ar = lib_artist(it->track), *al = lib_album(it->track);
            if (s->view == VIEW_ARTISTS) snprintf(sub, sizeof sub, "%s", al[0] ? al : ar);
            else if (s->view == VIEW_ALBUMS) snprintf(sub, sizeof sub, "%s", ar);
            else snprintf(sub, sizeof sub, "%s%s%s", ar, al[0] ? " · " : "", al);
            const char *e = ext_name(s->tracks[it->track]);
            int ew = txtw(b8, e) + 8;
            rrect_o(W - 16 - ew, y + 9, ew, 13, 2, 0x3a3a40);
            txt(b8, e, W - 16 - ew + 4, y + 10, LIGHT, 0, 0);
            break; }
        case IT_ARTIST: {
            disc(136, y + 15, 11, 0x2a2a30);
            /* inicial con espacios: texturas de 1 letra muy estrecha salen corruptas en la PSP */
            char ini[12] = " ";
            int l = (it->label[0] & 0x80) ? ((it->label[0] & 0xE0) == 0xC0 ? 2 : 3) : 1;
            memcpy(ini + 1, it->label, l);
            ini[1 + l] = ' '; ini[2 + l] = 0;
            txt(b10, ini, 136, y + 6, LIGHT, 0, 2);
            snprintf(sub, sizeof sub, "%d %s", it->count, it->count == 1 ? "canción" : "canciones");
            tw = W - 155 - 40; ic_chevron(W - 24, y + 15, GREY);
            break; }
        case IT_ALBUM: {
            rrect(125, y + 4, 22, 22, 3, CARD); rrect_o(125, y + 4, 22, 22, 3, CARDB);
            disc(136, y + 15, 8, 0x111113); disc(136, y + 15, 3, ACCENT);
            snprintf(sub, sizeof sub, "%s · %d %s", lib_artist(it->track), it->count, it->count == 1 ? "canción" : "canciones");
            tw = W - 155 - 40; ic_chevron(W - 24, y + 15, GREY);
            break; }
        default: {
            ic_folder(125, y + 5, 0xe5c07b);
            snprintf(sub, sizeof sub, "%d %s", it->count, it->count == 1 ? "canción" : "canciones");
            tw = W - 155 - 40; ic_chevron(W - 24, y + 15, GREY);
            break; }
        }
        txt(b10, it->label, tx, y + 1, tc, tw, 0);
        txt(f9, sub, tx, y + 15, GREY, tw, 0);
    }
    /* barra de reproduccion mini */
    rect(0, 224, W, 28, 0x121214);
    rect(0, 224, W, 1, LINE);
    if (s->cur >= 0) {
        rrect(14, 229, 18, 18, 3, fmt_color(s->tracks[s->cur]));
        if (s->paused) ic_pause(23, 238, 8, 0x140a02); else ic_play(23, 238, 8, 0x140a02);
        int x = 40 + txt(b9, lib_title(s->cur), 40, 231, TEXT, 150, 0) + 8;
        x += txt(f9, lib_artist(s->cur), x, 231, GREY, 90, 0) + 10;
        float p = s->len > 0 ? (float)s->pos / s->len : 0; if (p > 1) p = 1;
        int bw = W - 60 - x;
        if (bw > 20) { rrect(x, 237, bw, 2, 1, CARDB); rrect(x, 237, (int)(bw * p) + 1, 2, 1, ACCENT); }
        char a[16]; fmt_time(a, sizeof a, s->pos);
        txt(f9, a, W - 14, 230, GREY, 0, 1);
    } else txt(f9, "Elige una canción y pulsa X", 14, 231, GREY, 0, 0);
    /* ayuda segun donde este el cursor */
    int x = 10, y = 256;
    if (s->menu_focus) {
        x = hint(x, y, B_UPDOWN, NULL, "Elegir vista", DIM);
        x = hint(x, y, B_LEFTRIGHT, NULL, "Ir a la lista", DIM);
        x = hint(x, y, B_TRI, NULL, "Aleatorio", DIM);
        if (s->cur >= 0) x = hint(x, y, B_TEXT, "SELECT", s->paused ? "Seguir" : "Pausa", DIM);
        hint(x, y, B_TEXT, "START", "Ahora suena", DIM);
    } else {
        int track = s->nitems > 0 && s->items[s->sel].type == IT_TRACK;
        x = hint(x, y, B_CROSS, NULL, track ? "Reproducir" : "Abrir", DIM);
        x = hint(x, y, B_CIRCLE, NULL, "Atrás", DIM);
        x = hint(x, y, B_LEFTRIGHT, NULL, "Menú", DIM);
        x = hint(x, y, B_TEXT, "L/R", "Página", DIM);
        x = hint(x, y, B_SQUARE, NULL, "Parar", DIM);
        hint(x, y, B_TEXT, "START", "Ahora suena", DIM);
    }
}

/* Cada fuente se lee UNA vez a memoria y todos sus tamanos salen de ahi.
 * Abrir cada tamano desde archivo deja un descriptor abierto por fuente y en la
 * PSP real el noveno falla ("not a regular file or pipe"). */
static void *font_data[3];
static int font_size[3];
static void *read_file(const char *path, int *size) {
    SDL_RWops *rw = SDL_RWFromFile(path, "rb");
    if (!rw) return NULL;
    Sint64 n = SDL_RWsize(rw);
    void *buf = n > 0 ? SDL_malloc((size_t)n) : NULL;
    if (buf && SDL_RWread(rw, buf, 1, (size_t)n) != (size_t)n) { SDL_free(buf); buf = NULL; }
    SDL_RWclose(rw);
    *size = (int)n;
    return buf;
}
static TTF_Font *open_mem(int idx, int pt) {
    if (!font_data[idx]) return NULL;
    TTF_Font *f = TTF_OpenFontRW(SDL_RWFromConstMem(font_data[idx], font_size[idx]), 1, pt);
    if (f) TTF_SetFontHinting(f, TTF_HINTING_LIGHT);
    return f;
}
int ui_init(SDL_Renderer *r, const char *dir) {
    R = r;
    if (TTF_Init() < 0) return -1;
    static const char *files[3] = { "OpenSans-Regular.ttf", "OpenSans-Bold.ttf", "Caveat.ttf" };
    for (int i = 0; i < 3; i++) {
        char p[256];
        snprintf(p, sizeof p, "%s/fonts/%s", dir, files[i]);
        font_data[i] = read_file(p, &font_size[i]);
        if (!font_data[i] && i < 2) return -2 - i;   /* Open Sans es imprescindible */
    }
    f8 = open_mem(0, 10); f9 = open_mem(0, 11); f10 = open_mem(0, 11); f12 = open_mem(0, 13);
    b8 = open_mem(1, 10); b9 = open_mem(1, 10); b10 = open_mem(1, 12); b20 = open_mem(1, 20);
    if (!f8 || !f9 || !f10 || !f12 || !b8 || !b9 || !b10 || !b20) return -5;
    /* letra manuscrita del casete: si falla, Open Sans */
    hw13 = open_mem(2, 14); hw19 = open_mem(2, 21);
    if (!hw13) hw13 = open_mem(0, 12);
    if (!hw19) hw19 = open_mem(1, 16);
    if (!hw13 || !hw19) return -6;
    return 0;
}
/* pantalla de aviso (p. ej. mientras se buscan las canciones) */
void ui_message(const char *title, const char *sub) {
    g_frame++;
    clear(BG);
    disc(W / 2, 100, 26, 0x111113); ring(W / 2, 100, 20, CARDB); disc(W / 2, 100, 9, ACCENT); disc(W / 2, 100, 3, BG);
    txt(b10, title, W / 2, 140, TEXT, 0, 2);
    if (sub && sub[0]) txt(f9, sub, W / 2, 160, GREY, 0, 2);
    /* autoria: discreta, al pie de la pantalla de inicio y de reposo */
    txt(f9, "Musica PSP " APP_VERSION, W / 2, 230, DIM, 0, 2);
    txt(f9, "Luis Alberto Pino Contreras · github.com/psicalberto", W / 2, 245, DIM, 0, 2);
}
/* ---------- panel del ecualizador (encima del estilo) ---------- */
static void draw_eq(const UiState *s) {
    boxRGBA(R, 0, 23, W - 1, 251, 0, 0, 0, 150);
    int X = 62, Y = 32, PW = W - 2 * X, PH = 216;
    rrect(X, Y, PW, PH, 8, 0x141416);
    rrect_o(X, Y, PW, PH, 8, CARDB);
    txt(b10, "Ecualizador", X + 16, Y + 9, TEXT, 0, 0);
    /* preajuste:  L  Nombre  R */
    int rx = X + PW - 16 - txtw(b8, "R");
    glyph(rx, Y + 10, B_TEXT, "R", DIM);
    int nx = rx - 8 - txtw(b10, eq_presets[s->eq_preset].name);
    txt(b10, eq_presets[s->eq_preset].name, nx, Y + 9, ACCENT, 0, 0);
    glyph(nx - 8 - txtw(b8, "L") - 4, Y + 10, B_TEXT, "L", DIM);
    rect(X + 12, Y + 32, PW - 24, 1, LINE);
    static const char *lab[EQ_BANDS + 1] = { "60 Hz", "250 Hz", "1 kHz", "4 kHz", "12 kHz", "Volumen" };
    int top = Y + 52, hgt = 100, mid = top + hgt / 2;
    /* cinco bandas y, separada a la derecha, la columna del refuerzo de volumen */
    int x0 = X + 34, step = (PW - 68 - 20) / EQ_BANDS;
    rect(x0 + (EQ_BANDS - 1) * step + step / 2 + 10, Y + 44, 1, 140, LINE);
    for (int b = 0; b <= EQ_BANDS; b++) {
        int vol = b == EQ_BANDS;
        int cx = x0 + b * step + (vol ? 20 : 0), sel = b == s->eq_band;
        if (sel) rrect(cx - 26, Y + 40, 52, 148, 6, SELBG);
        int db = vol ? s->boost : s->eq_db[b];
        /* volumen: 0..+12 ocupa todo el riel (desde abajo); bandas: -12..+12 desde el centro */
        int base = vol ? top + hgt : mid;
        int ky = vol ? top + hgt - db * hgt / BOOST_MAX_DB : mid - db * hgt / (2 * EQ_MAX_DB);
        rrect(cx - 2, top, 4, hgt, 2, CARDB);
        if (!vol) rect(cx - 9, mid, 18, 1, DIM);
        if (db) { int y0 = db > 0 ? ky : base, y1 = db > 0 ? base : ky; rect(cx - 2, y0, 4, y1 - y0, sel ? ACCENT : 0x6a6a72); }
        disc(cx, ky, 7, sel ? ACCENT : LIGHT);
        char v[12]; snprintf(v, sizeof v, db > 0 ? "+%d dB" : "%d dB", db);
        txt(sel ? b9 : f9, v, cx, top + hgt + 10, sel ? TEXT : GREY, 0, 2);
        txt(sel ? b9 : f9, lab[b], cx, top + hgt + 25, sel ? ACCENT : DIM, 0, 2);
    }
    txt(f9, s->eq_band == EQ_BANDS ? "Sube todo el volumen; el limitador evita el recorte"
                                   : "Al mover un nivel se guarda como \"Personal\"", W / 2, Y + PH - 20, DIM, 0, 2);
}
void ui_draw(const UiState *s, unsigned frame) {
    g_frame = frame;
    vu_update(s);
    g_eq_shown = s->screen == SCREEN_PLAYING && s->eq_open;
    if (s->screen == SCREEN_LIBRARY) draw_library(s);
    else {
        if (s->style == STYLE_CASETE) draw_casete(s);
        else if (s->style == STYLE_VINILO) draw_vinilo(s);
        else draw_hifi(s);
        if (s->eq_open) draw_eq(s);
    }
}
