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
/* Textos que no caben en una textura (512 px) o en la cache (95 bytes): se parten en tramos,
 * a ser posible por un espacio, y solo se crean las texturas de los que se ven. */
#define SEG_PX 240
#define SEG_MAX 32
typedef struct { TTF_Font *f; char s[256]; int n, w; short off[SEG_MAX + 1], x[SEG_MAX + 1]; unsigned used; } LongText;
static LongText longs[24];

static const LongText *long_text(TTF_Font *f, const char *s) {   /* n == 0: cabe en una textura normal */
    size_t len = strlen(s);
    if (len >= sizeof longs[0].s) return NULL;
    LongText *c = &longs[0];
    for (int i = 0; i < 24; i++) {
        if (longs[i].f == f && !strcmp(longs[i].s, s)) { longs[i].used = g_frame; return &longs[i]; }
        if (!longs[i].f || longs[i].used < c->used) c = &longs[i];
    }
    int h;
    c->f = f; c->used = g_frame; c->n = 0; c->w = 0;
    memcpy(c->s, s, len + 1);
    if (TTF_SizeUTF8(f, s, &c->w, &h) != 0 || (c->w <= 500 && len < sizeof cache[0].s)) return c;
    size_t pos = 0;
    while (pos < len && c->n < SEG_MAX) {
        int ext, cnt = 0;
        if (TTF_MeasureUTF8(f, s + pos, SEG_PX, &ext, &cnt) != 0 || cnt < 1) cnt = 1;
        size_t e = pos, sp = 0;
        while (cnt-- > 0 && e < len) {
            size_t k = e + 1;
            while (k < len && (s[k] & 0xC0) == 0x80) k++;   /* letra UTF-8 entera */
            if (k - pos >= sizeof cache[0].s) break;
            e = k;
            if (s[e - 1] == ' ') sp = e;
        }
        if (e < len && sp) e = sp;
        c->off[c->n] = (short)pos;
        c->n++;
        pos = e;
        /* donde empieza el tramo siguiente: ancho de todo lo anterior */
        char pre[256]; int pw = c->w;
        if (pos < len) { memcpy(pre, s, pos); pre[pos] = 0; TTF_SizeUTF8(f, pre, &pw, &h); }
        c->off[c->n] = (short)pos; c->x[c->n] = (short)pw;
    }
    return c;
}
static unsigned g_mq0;   /* fotograma en el que empieza a contar la marquesina */
static int marquee(int w, int maxw) {
    int extra = w - maxw, p = ((g_frame - g_mq0) / 2) % (extra + 150);
    return p < 60 ? 0 : (p < 60 + extra ? p - 60 : extra);
}
static int txt_long(const LongText *l, int x, int y, Uint32 col, int maxw) {
    int off = l->w > maxw ? marquee(l->w, maxw) : 0;
    for (int k = 0; k < l->n; k++) {
        int sx = l->x[k] - off, w, h;
        if (sx >= maxw) break;
        if (l->x[k + 1] - off <= 0) continue;
        char seg[96]; int n = l->off[k + 1] - l->off[k];
        memcpy(seg, l->s + l->off[k], n); seg[n] = 0;
        SDL_Texture *t = text_tex(l->f, seg, col, &w, &h);
        if (!t) continue;
        int c0 = sx < 0 ? -sx : 0, cw = w - c0;
        if (sx + c0 + cw > maxw) cw = maxw - sx - c0;
        if (cw <= 0) continue;
        SDL_Rect src = { c0, 0, cw, h }, d = { x + sx + c0, y, cw, h };
        SDL_RenderCopy(R, t, &src, &d);
    }
    return l->w < maxw ? l->w : maxw;
}
/* align: 0 izquierda, 1 derecha, 2 centro. Si no cabe en maxw, se desplaza (marquesina). Devuelve ancho. */
static int txt(TTF_Font *f, const char *s, int x, int y, Uint32 col, int maxw, int align) {
    int w, h;
    if (maxw > 0 && align == 0 && strlen(s) >= 18) {   /* con menos letras siempre cabe en una textura */
        const LongText *l = long_text(f, s);
        if (l && l->n) return txt_long(l, x, y, col, maxw);
    }
    SDL_Texture *t = text_tex(f, s, col, &w, &h);
    if (!t) return 0;
    if (maxw <= 0 || w <= maxw) {
        int dx = align == 1 ? x - w : align == 2 ? x - w / 2 : x;
        SDL_Rect src = { 0, 0, w, h }, d = { dx, y, w, h };
        SDL_RenderCopy(R, t, &src, &d);
        return w;
    }
    int off = marquee(w, maxw);
    SDL_Rect src = { off, 0, maxw, h }, d = { x, y, maxw, h };
    SDL_RenderCopy(R, t, &src, &d);
    return maxw;
}
/* texto quieto: si no cabe en maxw, se corta por una letra entera y acaba en "…".
 * Medir es caro en la PSP: el resultado se guarda y solo se calcula al cambiar el texto. */
typedef struct { TTF_Font *f; int maxw; char s[256], out[96]; unsigned used; } CutText;
static CutText cuts[32];
static const char *cut_text(TTF_Font *f, const char *s, int maxw) {
    size_t len = strlen(s);
    if (len >= sizeof cuts[0].s) return s;
    CutText *c = &cuts[0];
    for (int i = 0; i < 32; i++) {
        if (cuts[i].f == f && cuts[i].maxw == maxw && !strcmp(cuts[i].s, s)) { cuts[i].used = g_frame; return cuts[i].out; }
        if (!cuts[i].f || cuts[i].used < c->used) c = &cuts[i];
    }
    c->f = f; c->maxw = maxw; c->used = g_frame;
    memcpy(c->s, s, len + 1);
    int w, h, ext, cnt = 0;
    if (len < sizeof c->out && TTF_SizeUTF8(f, s, &w, &h) == 0 && w <= maxw) { memcpy(c->out, s, len + 1); return c->out; }
    if (TTF_MeasureUTF8(f, s, maxw, &ext, &cnt) != 0) cnt = 0;
    size_t n = 0;
    for (int i = 0; i < cnt && n < len; i++) {
        size_t k = n + 1;
        while (k < len && (s[k] & 0xC0) == 0x80) k++;
        if (k > sizeof c->out - 4) break;
        n = k;
    }
    memcpy(c->out, s, n);
    for (;;) {   /* quitar letras hasta que quepa con el "…" */
        while (n > 0 && s[n - 1] == ' ') n--;
        memcpy(c->out + n, "…", 4);
        if (n == 0 || (TTF_SizeUTF8(f, c->out, &w, &h) == 0 && w <= maxw)) break;
        do n--; while (n > 0 && (s[n] & 0xC0) == 0x80);
    }
    return c->out;
}
static int txt_cut(TTF_Font *f, const char *s, int x, int y, Uint32 col, int maxw) {
    int w, h;
    SDL_Texture *t = text_tex(f, cut_text(f, s, maxw), col, &w, &h);
    if (!t) return 0;
    if (w > maxw) w = maxw;   /* nunca se desplaza */
    SDL_Rect src = { 0, 0, w, h }, d = { x, y, w, h };
    SDL_RenderCopy(R, t, &src, &d);
    return w;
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
    static unsigned last;   /* fotogramas de 60 Hz desde la ultima vez: a 30 fps cae igual de rapido */
    int st = (int)(g_frame - last); last = g_frame;
    if (st < 1) st = 1;
    if (st > 4) st = 4;
    for (int k = 0; k < st; k++)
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
    char t[256], ar[96], al[96];
    tinfo(s->cur, t, sizeof t, ar, sizeof ar, al, sizeof al);
    /* texto a la izquierda, controles arriba a la derecha y avance a todo el ancho sobre el vumetro */
    int x = 18, tx = W - x - 135, w = tx - x - 16;
    meta_badges(s, x, 42);
    txt(b20, t, x, 68, 0xffffff, w, 0);
    txt(f12, ar, x, 102, LIGHT, w, 0);
    txt(f10, al, x, 124, GREY, w, 0);
    transport(s, tx, 82, TEXT, GREY, TEXT, BG);
    progress(s, x, 168, W - 2 * x, CARDB, ACCENT, 0xffffff, GREY);
    /* vumetro estereo con escala en dB */
    enum { SEGS = 54 };   /* 54 segmentos de 6 px + 2 de separacion = ancho exacto, hasta donde acaba el avance */
    int vx = 32, vw = SEGS * 8 - 2;
    txt(f9, "L", 19, 205, GREY, 0, 0);
    txt(f9, "R", 19, 218, GREY, 0, 0);
    vu_bar(vx, 210, vw, 7, SEGS, 0, 0, 0, 0x1f1f22);
    vu_bar(vx, 223, vw, 7, SEGS, 1, 0, 0, 0x1f1f22);
    static const int marks[] = { -40, -30, -20, -12, -6, -3, 0 };
    for (int i = 0; i < 7; i++) {
        char m[8]; snprintf(m, sizeof m, "%d", marks[i]);
        int mx = vx + (int)(vw * (marks[i] + 48) / 48.0f);
        txt(f9, m, mx, 233, DIM, 0, 2);
    }
    txt(f9, "dB", 19, 233, DIM, 0, 0);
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
    char t[256], ar[96], al[96];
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
    char t[256], ar[96], al[96];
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

/* ---------- estilo vidrio: graficos neon sobre vidrio oscuro, a pantalla completa ----------
 * Todo se dibuja con SDL_RenderGeometry en tandas (una llamada por cada ~500 vertices).
 * El espectro sale de una FFT de 1024 puntos sobre la copia del ultimo bloque de audio
 * (dsp_scope), calculada solo cuando llega un bloque nuevo y solo con este estilo a la vista. */
#define VD_TOPBG  0x050a26
#define VD_BOTBG  0x04081e
#define VD_CY     0x82dcff   /* celeste */
#define VD_CB     0x5aa0ff   /* azul claro */
#define VD_VI     0xc878ff   /* violeta */
#define VD_TL     0x96c8ff   /* texto azulado */
static SDL_Color vc(Uint32 c, int a) { return g_col((Uint8)(c >> 16), (Uint8)(c >> 8), (Uint8)c, (Uint8)(a < 0 ? 0 : a > 255 ? 255 : a)); }
static void b_room(int nv) { if (g_nv + nv > GEO_MAXV || g_ni + nv * 2 > GEO_MAXV * 6) g_draw(R); }
static void b_rect(float x, float y, float w, float h, SDL_Color c) {
    b_room(4);
    int a = g_vert(x, y, c), b = g_vert(x + w, y, c), d = g_vert(x + w, y + h, c), e = g_vert(x, y + h, c);
    g_tri(a, b, d); g_tri(a, d, e);
}
static void b_vgrad(float x, float y, float w, float h, SDL_Color top, SDL_Color bot) {
    b_room(4);
    int a = g_vert(x, y, top), b = g_vert(x + w, y, top), d = g_vert(x + w, y + h, bot), e = g_vert(x, y + h, bot);
    g_tri(a, b, d); g_tri(a, d, e);
}
static void b_line(float x1, float y1, float x2, float y2, float w, SDL_Color c) { b_room(4); g_quadline(x1, y1, x2, y2, w, c); }

/* fondo: azul muy oscuro con una luz azul intensa "detras del vidrio" y un reflejo diagonal.
 * Malla de 16 x 10 con color por vertice: el chip grafico funde los colores. */
static void vd_background(float pulse) {
    enum { NX = 16, NY = 11 };
    static const float ys[NY] = { 0, 22, 50, 80, 110, 140, 170, 200, 230, 252, 272 };
    /* intensidades de cada vertice, calculadas una sola vez; por fotograma solo se escala la luz */
    static float m1[NY][NX + 1], m2[NY][NX + 1], mr[NY][NX + 1];
    static int ready = 0;
    if (!ready) {
        for (int r = 0; r < NY; r++)
            for (int i = 0; i <= NX; i++) {
                float u = (float)i / NX, v = ys[r] / H;
                float dx = u - 0.55f, dy = (v - 0.42f) * 0.8f, g1 = 1 - sqrtf(dx * dx + dy * dy) * 1.5f;
                float ex = u - 0.10f, ey = (v - 0.95f) * 0.9f, g2 = 1 - sqrtf(ex * ex + ey * ey) * 2.2f;
                float rf = 1 - fabsf(u * 0.55f + v * 0.45f - 0.38f) * 9;
                m1[r][i] = g1 < 0 ? 0 : g1 * g1; m2[r][i] = g2 < 0 ? 0 : g2 * g2; mr[r][i] = rf < 0 ? 0 : rf * 0.5f;
            }
        ready = 1;
    }
    for (int r = 0; r + 1 < NY; r++) {
        b_room((NX + 1) * 2 + 8);
        int base = g_nv;
        for (int k = 0; k < 2; k++) {
            float y = ys[r + k];
            for (int i = 0; i <= NX; i++) {
                float x = W * (float)i / NX, v = y / H;
                SDL_Color c;
                if (y <= 22) c = vc(VD_TOPBG, 255);
                else if (y >= 252) c = vc(VD_BOTBG, 255);
                else {
                    float g1 = m1[r + k][i] * pulse, g2 = m2[r + k][i], rf = mr[r + k][i];
                    c = g_col((Uint8)(5 + 14 * g1 + 8 * g2 + 10 * rf), (Uint8)(10 + 30 * g1 + 14 * g2 + 16 * rf),
                              (Uint8)(38 + 95 * g1 + 50 * g2 + 30 * rf - 10 * v), 255);
                }
                g_vert(x, y, c);
            }
        }
        for (int i = 0; i < NX; i++) {
            int a = base + i, b = a + 1, d = base + NX + 1 + i + 1, e = base + NX + 1 + i;
            g_tri(a, b, d); g_tri(a, d, e);
        }
    }
    g_draw(R);
}

/* FFT compleja de 1024 puntos (radix 2, en su sitio) */
#define VD_N 1024
static float vd_re[VD_N], vd_im[VD_N], vd_win[VD_N], vd_cos[VD_N / 2], vd_sin[VD_N / 2];
static short vd_rev[VD_N];
static void vd_fft_init(void) {
    for (int i = 0; i < VD_N; i++) {
        vd_win[i] = 0.5f - 0.5f * cosf(2 * (float)M_PI * i / (VD_N - 1));
        int r = 0; for (int b = 0; b < 10; b++) if (i & (1 << b)) r |= 1 << (9 - b);
        vd_rev[i] = (short)r;
    }
    for (int i = 0; i < VD_N / 2; i++) { vd_cos[i] = cosf(2 * (float)M_PI * i / VD_N); vd_sin[i] = -sinf(2 * (float)M_PI * i / VD_N); }
}
static void vd_fft(void) {
    for (int i = 0; i < VD_N; i++) if (vd_rev[i] > i) {
        float t = vd_re[i]; vd_re[i] = vd_re[vd_rev[i]]; vd_re[vd_rev[i]] = t;
        t = vd_im[i]; vd_im[i] = vd_im[vd_rev[i]]; vd_im[vd_rev[i]] = t;
    }
    for (int len = 2; len <= VD_N; len <<= 1) {
        int half = len >> 1, step = VD_N / len;
        for (int i = 0; i < VD_N; i += len)
            for (int j = 0; j < half; j++) {
                float wr = vd_cos[j * step], wi = vd_sin[j * step];
                int a = i + j, b = a + half;
                float xr = vd_re[b] * wr - vd_im[b] * wi, xi = vd_re[b] * wi + vd_im[b] * wr;
                vd_re[b] = vd_re[a] - xr; vd_im[b] = vd_im[a] - xi;
                vd_re[a] += xr; vd_im[a] += xi;
            }
    }
}
#define VD_BARS 80
static float vd_bar[VD_BARS], vd_cap[VD_BARS];
static int vd_lo[VD_BARS], vd_hi[VD_BARS], vd_rate;
static float vd_tilt[VD_BARS];   /* dB que se suman a cada banda (la musica cae en los agudos) */
/* ondas mini: pico de cada bloque (~23 ms), los ultimos 44 bloques = ~1 s */
#define VD_MINI 44
static float vd_mini[2][VD_MINI];
static unsigned vd_seq;
/* bandas logaritmicas de 40 Hz a 16 kHz sobre los bins de la FFT */
static void vd_bands(int rate) {
    vd_rate = rate;
    for (int b = 0; b < VD_BARS; b++) {
        float f0 = 40.0f * powf(400.0f, (float)b / VD_BARS), f1 = 40.0f * powf(400.0f, (float)(b + 1) / VD_BARS);
        int lo = (int)(f0 * VD_N / rate), hi = (int)(f1 * VD_N / rate);
        if (lo < 1) lo = 1;
        if (hi < lo) hi = lo;
        if (hi > VD_N / 2 - 1) hi = VD_N / 2 - 1;
        if (lo > hi) lo = hi;
        vd_lo[b] = lo; vd_hi[b] = hi;
        vd_tilt[b] = 3.0f * log2f(40.0f * powf(400.0f, (b + 0.5f) / VD_BARS) / 1000.0f);
    }
}
static void vd_spectrum(const UiState *s) {
    static int init = 0;
    if (!init) { vd_fft_init(); init = 1; }
    int rate = s->rate > 0 ? s->rate : 44100;
    if (rate != vd_rate) vd_bands(rate);
    int live = s->cur >= 0 && !s->paused;
    static unsigned last;
    int st = (int)(g_frame - last); last = g_frame;   /* fotogramas de 60 Hz transcurridos */
    if (st < 1) st = 1;
    if (st > 4) st = 4;
    /* ondas mini: el pico del ultimo bloque, uno por dibujo (~1,5 s a la vista) */
    for (int c = 0; c < 2; c++) {
        memmove(vd_mini[c], vd_mini[c] + 1, (VD_MINI - 1) * sizeof(float));
        vd_mini[c][VD_MINI - 1] = live ? sqrtf(s->vu_peak[c] / 32767.0f) : 0;
    }
    unsigned seq = dsp_scope_seq;
    float target[VD_BARS];
    int fresh = live && seq - vd_seq >= 2;   /* la FFT, cada dos bloques (~21 por segundo) */
    if (fresh) {
        vd_seq = seq;
        for (int i = 0; i < VD_N; i++) { vd_re[i] = (dsp_scope[2 * i] + dsp_scope[2 * i + 1]) * 0.5f * vd_win[i]; vd_im[i] = 0; }
        vd_fft();
        const float full = 32768.0f * VD_N / 4;   /* seno a fondo de escala con ventana de Hann */
        for (int b = 0; b < VD_BARS; b++) {
            float m = 0;
            for (int k = vd_lo[b]; k <= vd_hi[b]; k++) { float p = vd_re[k] * vd_re[k] + vd_im[k] * vd_im[k]; if (p > m) m = p; }
            float db = 10.0f * log10f(m / (full * full) + 1e-12f) + vd_tilt[b];
            float t = (db + 52.0f) / 40.0f;        /* -52..-12 dB: la musica real llena la altura */
            target[b] = t < 0 ? 0 : t > 1 ? 1 : t;
        }
    }
    for (int b = 0; b < VD_BARS; b++) {
        float t = fresh ? target[b] : -1;
        if (t > vd_bar[b]) vd_bar[b] += (t - vd_bar[b]) * 0.7f;   /* sube rapido */
        else if ((vd_bar[b] -= (live ? 0.022f : 0.05f) * st) < 0) vd_bar[b] = 0;
        if (vd_bar[b] > vd_cap[b]) vd_cap[b] = vd_bar[b];
        else if ((vd_cap[b] -= 0.008f * st) < 0) vd_cap[b] = 0;
    }
}

/* historial de la onda: una columna cada 4 fotogramas (~10 s a la vista) */
#define VD_COLS 148
static float vd_amp[2][VD_COLS];
static unsigned char vd_flash[VD_COLS];
static int vd_sec[VD_COLS];
static unsigned vd_colid[VD_COLS], vd_nextid;
static void vd_history(const UiState *s) {
    static float acc[2], avg;
    static int last_cur = -2, last_pos = 0, since_flash;
    static unsigned last_push;
    if (s->cur != last_cur || s->pos < last_pos - 1) {   /* otra cancion, o la misma desde antes: empezar limpio */
        last_cur = s->cur;
        memset(vd_mini, 0, sizeof vd_mini);
        memset(vd_amp, 0, sizeof vd_amp); memset(vd_flash, 0, sizeof vd_flash);
        for (int i = 0; i < VD_COLS; i++) vd_sec[i] = -1;
        avg = 0; acc[0] = acc[1] = 0; last_push = g_frame;
    }
    last_pos = s->pos;
    if (s->cur < 0 || s->paused) return;
    for (int c = 0; c < 2; c++) { float a = s->vu_peak[c] / 32767.0f; if (a > acc[c]) acc[c] = a; }
    if (g_frame - last_push < 4) return;   /* una columna cada 4 fotogramas de 60 Hz, a 30 o 60 fps */
    last_push = g_frame;
    memmove(vd_amp[0], vd_amp[0] + 1, (VD_COLS - 1) * sizeof(float));
    memmove(vd_amp[1], vd_amp[1] + 1, (VD_COLS - 1) * sizeof(float));
    memmove(vd_flash, vd_flash + 1, VD_COLS - 1);
    memmove(vd_sec, vd_sec + 1, (VD_COLS - 1) * sizeof(int));
    memmove(vd_colid, vd_colid + 1, (VD_COLS - 1) * sizeof(unsigned));
    float m = 0;
    for (int c = 0; c < 2; c++) { vd_amp[c][VD_COLS - 1] = sqrtf(acc[c]); if (acc[c] > m) m = acc[c]; acc[c] = 0; }
    /* destello en los golpes: bien por encima del nivel reciente */
    since_flash++;
    vd_flash[VD_COLS - 1] = m > 0.3f && m > avg * 1.6f && since_flash > 12;
    if (vd_flash[VD_COLS - 1]) since_flash = 0;
    avg = avg * 0.9f + m * 0.1f;
    vd_sec[VD_COLS - 1] = s->pos;
    vd_colid[VD_COLS - 1] = vd_nextid++;
}
/* brillo del vidrio: reflejo fijo bajo la barra de arriba y un destello diagonal
 * que cruza lento (~9 s); se suma a lo de abajo, son solo 3 cuadrilateros */
static void vd_shine(const UiState *s) {
    SDL_SetRenderDrawBlendMode(R, SDL_BLENDMODE_ADD);
    b_vgrad(0, 23, W, 34, vc(0x6496ff, 26), vc(0x6496ff, 0));
    b_rect(0, 23, W, 1, vc(0x8cbeff, 70));
    static unsigned t0;
    unsigned t = (g_frame - t0) % 540;           /* 540 fotogramas = 9 s a 60 fps */
    if (t < 200) {                                 /* cruza en ~3,3 s y descansa */
        float u = t / 200.0f, cx = -120 + u * (W + 240), sk = 90, w = 46;
        int a = (int)(34 * sinf(u * (float)M_PI));
        SDL_Color in = vc(0xa0c8ff, a), out = vc(0xa0c8ff, 0);
        b_room(6);
        int p0 = g_vert(cx - w + sk, 24, out), p1 = g_vert(cx + sk, 24, in), p2 = g_vert(cx + w + sk, 24, out);
        int q0 = g_vert(cx - w - sk, 251, out), q1 = g_vert(cx - sk, 251, in), q2 = g_vert(cx + w - sk, 251, out);
        g_tri(p0, p1, q1); g_tri(p0, q1, q0); g_tri(p1, p2, q2); g_tri(p1, q2, q1);
    }
    (void)s;
    g_draw(R);
    SDL_SetRenderDrawBlendMode(R, SDL_BLENDMODE_BLEND);
}
static unsigned vd_hash(unsigned x) { x ^= x >> 16; x *= 0x7feb352d; x ^= x >> 15; x *= 0x846ca68b; x ^= x >> 16; return x; }

static void draw_vidrio(const UiState *s) {
    g_reset();
    vd_spectrum(s);
    /* la luz de detras del vidrio late con los graves */
    static float pulse = 0;
    float bass = (vd_bar[4] + vd_bar[8] + vd_bar[12] + vd_bar[16]) * 0.25f;
    pulse += (bass - pulse) * (bass > pulse ? 0.35f : 0.06f);
    vd_background(0.8f + 0.45f * pulse);
    vd_shine(s);
    topbar(s, "Ahora suena", VD_TOPBG, VD_TL, TEXT, 0x16245a);
    vd_history(s);
    int playing = s->cur >= 0;

    /* --- izquierda: medidores L/R por segmentos --- */
    for (int c = 0; c < 2; c++) {
        int x0 = 14 + c * 20, n = 22, pki = vu_pk[c] > 0.02f ? (int)(vu_pk[c] * n) : -1;
        for (int k = 0; k < n; k++) {
            float yb = 160 - k * 6.0f;
            int on = (k + 0.5f) / n <= vu_lv[c];
            b_rect(x0, yb - 4, 13, 4, vc(k == pki ? 0xffffff : VD_CY, on || k == pki ? 235 : 40));
        }
    }
    /* --- centro: lineas de tiempo y onda estereo de puntos --- */
    const int X0 = 72, X1 = 368;
    const float CW = (X1 - X0) / (float)VD_COLS;
    char lab[8][8]; int labx[8], nlab = 0;
    for (int i = 1; i < VD_COLS; i++)
        if (vd_sec[i] >= 0 && vd_sec[i] != vd_sec[i - 1] && vd_sec[i] % 2 == 0) {
            float x = X0 + i * CW;
            b_rect(x, 36, 1, 104, vc(VD_CB, 60));
            if (nlab < 8 && x < X1 - 24) { fmt_time(lab[nlab], sizeof lab[0], vd_sec[i]); labx[nlab++] = (int)x + 3; }
        }
    b_rect(X1, 30, 1.5f, 116, vc(0xc8ebff, 200));   /* ahora */
    for (int c = 0; c < 2; c++) {
        float cy = c ? 114 : 62;
        b_rect(X0, cy, X1 - X0, 1, vc(VD_CB, 55));
        /* cada columna es una franja vertical: brillante al centro y desvanecida en las
           puntas (2 cuadrilateros, 6 vertices; antes 3 puntos = 12). Alto y brillo varian
           un poco por columna, para que se vea granulado como los puntos. */
        for (int i = 0; i < VD_COLS; i++) {
            float a = vd_amp[c][i];
            if (a <= 0.01f) continue;
            unsigned h = vd_hash(vd_colid[i] * 2 + c);
            float x = X0 + i * CW, up = a * 21.0f * (0.65f + (h & 255) / 730.0f), dn = a * 21.0f * (0.65f + ((h >> 8) & 255) / 730.0f);
            SDL_Color mid = vc(VD_CB, 150 + (int)((h >> 16) & 90)), end = vc(VD_CB, 0);
            b_room(6);
            int t0 = g_vert(x, cy - up, end), t1 = g_vert(x + 1.5f, cy - up, end);
            int m0 = g_vert(x, cy, mid), m1 = g_vert(x + 1.5f, cy, mid);
            int d0 = g_vert(x, cy + dn, end), d1 = g_vert(x + 1.5f, cy + dn, end);
            g_tri(t0, t1, m1); g_tri(t0, m1, m0); g_tri(m0, m1, d1); g_tri(m0, d1, d0);
        }
    }
    g_draw(R);
    SDL_SetRenderDrawBlendMode(R, SDL_BLENDMODE_ADD);   /* brillo: se suma a lo de abajo */
    for (int i = 0; i < VD_COLS; i++) if (vd_flash[i]) {
        float x = X0 + i * CW + 0.75f;
        b_rect(x - 2, 38, 4, 102, vc(0xaaf0ff, 50));
        b_rect(x - 1, 38, 2, 102, vc(0xaaf0ff, 110));
        b_rect(x - 0.4f, 38, 0.8f, 102, vc(0xffffff, 255));
    }
    g_draw(R);
    SDL_SetRenderDrawBlendMode(R, SDL_BLENDMODE_BLEND);
    for (int i = 0; i < nlab; i++) txt(f9, lab[i], labx[i], 24, VD_TL, 0, 0);

    /* --- derecha: dos ondas mini (del ultimo bloque) y anillo del espectro --- */
    const int RX0 = 384, RX1 = 472;
    if (playing) {                              /* ~1 s de historia: el mas nuevo a la derecha */
        for (int i = 0; i < VD_MINI; i++) {     /* envolvente suave rellena, canal izquierdo */
            float a = (i > 0 ? (vd_mini[0][i] + vd_mini[0][i - 1]) * 0.5f : vd_mini[0][i]);
            a = 1 + a * 10;
            b_rect(RX0 + i * 2, 40 - a, 2, 2 * a, vc(VD_CY, 150));
        }
        for (int i = 0; i < VD_MINI; i++) {     /* picos, canal derecho */
            float a = 1 + vd_mini[1][i] * 14;
            b_rect(RX0 + i * 2 + 0.5f, 72 - a, 1, 2 * a, vc(VD_CB, 220));
        }
    }
    b_rect(RX0, 54, RX1 - RX0, 1, vc(VD_CB, 80));
    b_rect(RX0, 88, RX1 - RX0, 1, vc(VD_CB, 80));
    {
        const float cx = 428, cy = 164, r0 = 25;
        enum { SP = 48 };
        float tx[SP], ty[SP];
        static float spin = 0, rc[SP], rs[SP], dc[40], ds[40], dr[40];
        static int ready = 0;
        if (!ready) {                                        /* senos y cosenos una sola vez */
            for (int i = 0; i < SP; i++) { float ang = 2 * (float)M_PI * i / SP - (float)M_PI / 2; rc[i] = cosf(ang); rs[i] = sinf(ang); }
            for (int i = 0; i < 40; i++) {
                unsigned h = vd_hash(i * 7 + 3);
                float ang = 2 * (float)M_PI * (h & 1023) / 1024.0f;
                dc[i] = cosf(ang); ds[i] = sinf(ang); dr[i] = r0 - 2 - ((h >> 10) & 7);
            }
            ready = 1;
        }
        static unsigned last_spin;
        if (playing && !s->paused) spin += 0.004f * (float)(g_frame - last_spin > 4 ? 4 : g_frame - last_spin);
        last_spin = g_frame;
        for (int i = 0; i < SP; i++) {
            int j = i < SP / 2 ? i : SP - 1 - i;            /* simetrico: graves arriba */
            float v = vd_bar[j * (VD_BARS - 8) / (SP / 2)];
            float rr = r0 + 2 + v * v * 18;
            tx[i] = cx + rc[i] * rr; ty[i] = cy + rs[i] * rr;
            b_line(cx + rc[i] * r0, cy + rs[i] * r0, tx[i], ty[i], 1, vc(VD_VI, 110));
        }
        for (int i = 0; i < SP; i++) b_line(tx[i], ty[i], tx[(i + 1) % SP], ty[(i + 1) % SP], 1.2f, vc(VD_VI, 230));
        float sc = cosf(spin), ss = sinf(spin);             /* giro lento: una rotacion por fotograma */
        for (int i = 0; i < 40; i++) {
            float c = dc[i] * sc - ds[i] * ss, sn = ds[i] * sc + dc[i] * ss;
            b_rect(cx + c * dr[i] - 0.7f, cy + sn * dr[i] - 0.7f, 1.4f, 1.4f, vc(0xe6b4ff, 210));
        }
    }
    g_draw(R);

    /* --- espectro rosa abajo, a todo el ancho --- */
    SDL_SetRenderDrawBlendMode(R, SDL_BLENDMODE_ADD);
    const float base = 249, maxh = 34, step = 468.0f / VD_BARS;
    for (int b = 0; b < VD_BARS; b++) {
        float h = vd_bar[b] * maxh, x = 6 + b * step;
        if (h < 1) h = 1;
        b_rect(x - 1, base - h - 1, 4.2f, h + 1, vc(0xff40c0, 40));                     /* halo */
        b_vgrad(x, base - h, 2.2f, h, vc(0xffb4fa, 255), vc(0xeb28c8, 170));          /* barra */
        float ch = vd_cap[b] * maxh;
        if (ch > 2) b_rect(x, base - ch - 2, 2.2f, 1.2f, vc(0xffebff, 230));          /* punta */
    }
    b_rect(0, base, W, 1, vc(0xff78e6, 160));
    g_draw(R);
    SDL_SetRenderDrawBlendMode(R, SDL_BLENDMODE_BLEND);

    /* --- textos e iconos --- */
    txt(b9, "L", 17, 163, VD_TL, 0, 0);
    txt(b9, "R", 37, 163, VD_TL, 0, 0);
    ic_next(14, 190, 9, VD_CY, -1);
    ring(32, 190, 8, VD_CY);
    if (s->paused || !playing) ic_play(32, 190, 8, VD_CY); else ic_pause(32, 190, 8, VD_CY);
    ic_next(50, 190, 9, VD_CY, 1);
    if (!playing) {
        txt(b10, "Nada sonando", (X0 + X1) / 2, 80, TEXT, 0, 2);
        txt(f9, s->qlen > 0 ? "X: reproducir la lista  ·  START: biblioteca" : "Pulsa START para ir a la biblioteca", (X0 + X1) / 2, 98, VD_TL, 0, 2);
    } else {
        char t[256], ar[96], al[96], b[64], k[16];
        tinfo(s->cur, t, sizeof t, ar, sizeof ar, al, sizeof al);
        progress(s, X0, 151, X1 - X0, 0x2a3f8a, 0xdcf5ff, 0xebfaff, 0xd2ebff);
        /* el titulo deja ~100 px a su derecha para el formato, justo despues del nombre */
        int tw = txt(b20, t, X0, 168, 0xffffff, X1 - X0 - 104, 0);
        int fx = X0 + tw + 12;
        snprintf(b, sizeof b, "%s%s%s", ar, ar[0] && al[0] ? "  ·  " : "", al);
        txt(f10, b, X0 + 2, 196, 0xbedcff, X1 - X0 - 6, 0);
        fmt_khz(k, sizeof k, s->src_rate ? s->src_rate : s->rate);
        if (s->bits) snprintf(b, sizeof b, "%s · %d bit", s->fmt, s->bits);
        else snprintf(b, sizeof b, "%s · %d kbps", s->fmt, s->kbps);
        txt(b9, b, fx, 171, VD_TL, 0, 0);
        snprintf(b, sizeof b, "%s · %s", k, s->chans == 2 ? "estéreo" : "mono");
        txt(f9, b, fx, 184, VD_TL, 0, 0);
    }
    bottom_hints(252, VD_BOTBG, 0, VD_TL);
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
        int y = 29 + i * 24, on = i == s->view, foco = s->menu_focus && s->menu_sel == i;
        if (on) {
            rrect(6, y, 98, 22, 5, foco ? 0x2a2a30 : SELBG);
            rect(6, y + 2, 2, 18, ACCENT);
        }
        if (foco) rrect_o(6, y, 98, 22, 5, ACCENT);
        txt(on ? b10 : f10, menu[i], 16, y + 4, on ? 0xffffff : GREY, 0, 0);
    }
    /* accion: volver a buscar las canciones sin cerrar la app */
    {
        int y = 29 + VIEW_COUNT * 24 + 4, foco = s->menu_focus && s->menu_sel == MENU_REFRESH;
        rect(12, y - 4, 86, 1, LINE);
        if (foco) { rrect(6, y, 98, 22, 5, 0x2a2a30); rrect_o(6, y, 98, 22, 5, ACCENT); }
        txt(foco ? b10 : f10, "Actualizar", 16, y + 4, foco ? 0xffffff : GREY, 0, 0);
    }
    /* autoria, siempre a la vista bajo el menu */
    txt(f9, "@nopi", 16, 158, GREY, 90, 0);
    txt(f9, "github.com/", 16, 172, DIM, 90, 0);
    txt(f9, "psicalberto/", 16, 183, DIM, 90, 0);
    txt(f9, "musica-psp", 16, 194, DIM, 90, 0);
    char cnt[32]; snprintf(cnt, sizeof cnt, "%d canciones", s->ntracks);
    txt(f9, cnt, 16, 208, DIM, 0, 0);
    /* lista */
    if (s->nitems == 0) txt(f10, s->ntracks ? "Carpeta vacía" : "No hay canciones en MUSIC", 290, 110, GREY, 0, 2);
    /* solo se desplaza la fila elegida, y empieza desde el principio al llegar a ella */
    static int m_sel = -1, m_view, m_track, m_type, m_n;
    static unsigned m_start, m_last, m_lista;
    unsigned lista = 5381;   /* en que lista estamos: al entrar en otra carpeta tambien se empieza de nuevo */
    for (const char *p = s->crumb ? s->crumb : ""; *p; p++) lista = lista * 33 + (unsigned char)*p;
    if (g_frame - m_last > 2 || lista != m_lista) m_sel = -2;   /* se vuelve de otra pantalla o cambia la lista */
    m_last = g_frame; m_lista = lista;
    if (s->nitems > 0 && s->sel < s->nitems) {
        const LibItem *c = &s->items[s->sel];
        int foco = s->menu_focus ? -1 : s->sel;
        if (foco != m_sel || s->view != m_view || c->track != m_track || c->type != m_type || s->nitems != m_n) m_start = g_frame;
        m_sel = foco; m_view = s->view; m_track = c->track; m_type = c->type; m_n = s->nitems;
    }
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
        const char *name = it->type == IT_TRACK ? lib_title(it->track) : it->label;
        if (sel) {
            g_mq0 = m_start;
            txt(b10, name, tx, y + 1, tc, tw, 0);
            txt(f9, sub, tx, y + 15, GREY, tw, 0);
            g_mq0 = 0;
        } else {
            txt_cut(b10, name, tx, y + 1, tc, tw);
            txt_cut(f9, sub, tx, y + 15, GREY, tw);
        }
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
    if (s->menu_focus && s->menu_sel == MENU_REFRESH) {
        x = hint(x, y, B_CROSS, NULL, "Buscar canciones nuevas", DIM);
        x = hint(x, y, B_UPDOWN, NULL, "Elegir vista", DIM);
        x = hint(x, y, B_TRI, NULL, "Aleatorio", DIM);
        if (s->cur >= 0) x = hint(x, y, B_TEXT, "SELECT", s->paused ? "Seguir" : "Pausa", DIM);
        hint(x, y, B_TEXT, "START", "Ahora suena", DIM);
    } else if (s->menu_focus) {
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
    txt(f9, "@nopi · github.com/psicalberto/musica-psp", W / 2, 245, DIM, 0, 2);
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
        else if (s->style == STYLE_VIDRIO) draw_vidrio(s);
        else draw_hifi(s);
        if (s->eq_open) draw_eq(s);
    }
}
