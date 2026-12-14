/* Primitivas dibujadas con SDL_RenderGeometry: una llamada por figura.
 * Sustituyen a las de SDL2_gfx (que dibujan punto a punto o linea a linea
 * y saturan el chip grafico). Mismas firmas, asi el resto del codigo no cambia. */
#ifndef GEO_H
#define GEO_H
#include <SDL2/SDL.h>
#include <math.h>

#define GEO_MAXV 512
static SDL_Vertex g_vb[GEO_MAXV];
static int g_ib[GEO_MAXV * 6];
static int g_nv, g_ni;

static inline void g_reset(void) { g_nv = g_ni = 0; }
static inline int g_vert(float x, float y, SDL_Color c) {
    if (g_nv >= GEO_MAXV) return GEO_MAXV - 1;
    g_vb[g_nv].position.x = x; g_vb[g_nv].position.y = y;
    g_vb[g_nv].color = c; g_vb[g_nv].tex_coord.x = g_vb[g_nv].tex_coord.y = 0;
    return g_nv++;
}
static inline void g_tri(int a, int b, int c) {
    if (g_ni + 3 > GEO_MAXV * 6) return;
    g_ib[g_ni++] = a; g_ib[g_ni++] = b; g_ib[g_ni++] = c;
}
static inline void g_draw(SDL_Renderer *r) { if (g_ni) SDL_RenderGeometry(r, NULL, g_vb, g_nv, g_ib, g_ni); g_reset(); }
static inline int g_segs(float rad) { int n = (int)(rad * 0.7f) + 10; return n < 10 ? 10 : n > 64 ? 64 : n; }
static inline SDL_Color g_col(Uint8 r, Uint8 g, Uint8 b, Uint8 a) { SDL_Color c = { r, g, b, a }; return c; }

/* poligono convexo relleno (abanico desde el primer punto) */
static inline void g_poly(SDL_Renderer *R, const float *x, const float *y, int n, SDL_Color c) {
    g_reset();
    int b = g_nv;
    for (int i = 0; i < n; i++) g_vert(x[i], y[i], c);
    for (int i = 1; i + 1 < n; i++) g_tri(b, b + i, b + i + 1);
    g_draw(R);
}
static inline void g_quadline(float x1, float y1, float x2, float y2, float w, SDL_Color c) {
    float dx = x2 - x1, dy = y2 - y1, l = sqrtf(dx * dx + dy * dy);
    if (l < 0.01f) { dx = 1; dy = 0; l = 1; }
    float nx = -dy / l * w * 0.5f, ny = dx / l * w * 0.5f;
    int a = g_vert(x1 + nx, y1 + ny, c), b = g_vert(x2 + nx, y2 + ny, c);
    int d = g_vert(x2 - nx, y2 - ny, c), e = g_vert(x1 - nx, y1 - ny, c);
    g_tri(a, b, d); g_tri(a, d, e);
}
/* contorno de rectangulo redondeado: puntos del perimetro */
static inline int g_rr_pts(float x1, float y1, float x2, float y2, float rad, float *px, float *py) {
    float mx = (x2 - x1) / 2, my = (y2 - y1) / 2;
    if (rad > mx) rad = mx;
    if (rad > my) rad = my;
    if (rad < 0) rad = 0;
    const int k = 6; int n = 0;
    float cx[4] = { x2 - rad, x1 + rad, x1 + rad, x2 - rad }, cy[4] = { y1 + rad, y1 + rad, y2 - rad, y2 - rad };
    for (int q = 0; q < 4; q++)
        for (int i = 0; i <= k; i++) {
            float a = -(float)M_PI / 2 * q - (float)M_PI / 2 * i / k;
            px[n] = cx[q] + cosf(a) * rad; py[n] = cy[q] + sinf(a) * rad; n++;
        }
    return n;
}

/* ---- reemplazos con la firma de SDL2_gfx ---- */
/* rectangulo tambien con triangulos: SDL_RenderFillRect se dibuja fuera de orden
 * respecto a la geometria en el renderizador de PSP y quedaba tapado */
static inline int geo_box(SDL_Renderer *R, Sint16 x1, Sint16 y1, Sint16 x2, Sint16 y2, Uint8 r, Uint8 g, Uint8 b, Uint8 a) {
    float px[4] = { x1, x2 + 1, x2 + 1, x1 }, py[4] = { y1, y1, y2 + 1, y2 + 1 };
    g_poly(R, px, py, 4, g_col(r, g, b, a));
    return 0;
}
static inline int geo_rectangle(SDL_Renderer *R, Sint16 x1, Sint16 y1, Sint16 x2, Sint16 y2, Uint8 r, Uint8 g, Uint8 b, Uint8 a) {
    geo_box(R, x1, y1, x2, y1, r, g, b, a); geo_box(R, x1, y2, x2, y2, r, g, b, a);
    geo_box(R, x1, y1, x1, y2, r, g, b, a); geo_box(R, x2, y1, x2, y2, r, g, b, a);
    return 0;
}
static inline int geo_roundedBox(SDL_Renderer *R, Sint16 x1, Sint16 y1, Sint16 x2, Sint16 y2, Sint16 rad, Uint8 r, Uint8 g, Uint8 b, Uint8 a) {
    float px[32], py[32];
    int n = g_rr_pts(x1, y1, x2 + 1, y2 + 1, rad, px, py);
    g_poly(R, px, py, n, g_col(r, g, b, a));
    return 0;
}
static inline int geo_roundedRectangle(SDL_Renderer *R, Sint16 x1, Sint16 y1, Sint16 x2, Sint16 y2, Sint16 rad, Uint8 r, Uint8 g, Uint8 b, Uint8 a) {
    float ox[32], oy[32], ix[32], iy[32];
    int n = g_rr_pts(x1, y1, x2 + 1, y2 + 1, rad, ox, oy);
    g_rr_pts(x1 + 1, y1 + 1, x2, y2, rad - 1, ix, iy);
    SDL_Color c = g_col(r, g, b, a);
    g_reset();
    for (int i = 0; i < n; i++) { g_vert(ox[i], oy[i], c); g_vert(ix[i], iy[i], c); }
    for (int i = 0; i < n; i++) { int j = (i + 1) % n; g_tri(2 * i, 2 * j, 2 * j + 1); g_tri(2 * i, 2 * j + 1, 2 * i + 1); }
    g_draw(R);
    return 0;
}
static inline int geo_filledCircle(SDL_Renderer *R, Sint16 x, Sint16 y, Sint16 rad, Uint8 r, Uint8 g, Uint8 b, Uint8 a) {
    SDL_Color c = g_col(r, g, b, a);
    float cx = x + 0.5f, cy = y + 0.5f, rr = rad + 0.5f;
    int n = g_segs(rr);
    g_reset();
    int m = g_vert(cx, cy, c);
    for (int i = 0; i < n; i++) { float t = 2 * (float)M_PI * i / n; g_vert(cx + cosf(t) * rr, cy + sinf(t) * rr, c); }
    for (int i = 0; i < n; i++) g_tri(m, 1 + i, 1 + (i + 1) % n);
    g_draw(R);
    return 0;
}
static inline int geo_arcband(SDL_Renderer *R, float cx, float cy, float rad, float th, float a0, float a1, SDL_Color c) {
    int n = g_segs(rad) * (a1 - a0) / (2 * (float)M_PI) + 2;
    if (n < 3) n = 3;
    g_reset();
    for (int i = 0; i <= n; i++) {
        float t = a0 + (a1 - a0) * i / n;
        g_vert(cx + cosf(t) * (rad + th / 2), cy + sinf(t) * (rad + th / 2), c);
        g_vert(cx + cosf(t) * (rad - th / 2), cy + sinf(t) * (rad - th / 2), c);
    }
    for (int i = 0; i < n; i++) { g_tri(2 * i, 2 * i + 2, 2 * i + 3); g_tri(2 * i, 2 * i + 3, 2 * i + 1); }
    g_draw(R);
    return 0;
}
static inline int geo_aacircle(SDL_Renderer *R, Sint16 x, Sint16 y, Sint16 rad, Uint8 r, Uint8 g, Uint8 b, Uint8 a) {
    return geo_arcband(R, x + 0.5f, y + 0.5f, rad, 1.0f, 0, 2 * (float)M_PI, g_col(r, g, b, a));
}
static inline int geo_arc(SDL_Renderer *R, Sint16 x, Sint16 y, Sint16 rad, Sint16 s, Sint16 e, Uint8 r, Uint8 g, Uint8 b, Uint8 a) {
    return geo_arcband(R, x + 0.5f, y + 0.5f, rad, 1.2f, s * (float)M_PI / 180, e * (float)M_PI / 180, g_col(r, g, b, a));
}
static inline int geo_filledTrigon(SDL_Renderer *R, Sint16 x1, Sint16 y1, Sint16 x2, Sint16 y2, Sint16 x3, Sint16 y3, Uint8 r, Uint8 g, Uint8 b, Uint8 a) {
    float px[3] = { x1, x2, x3 }, py[3] = { y1, y2, y3 };
    g_poly(R, px, py, 3, g_col(r, g, b, a));
    return 0;
}
static inline int geo_thickLine(SDL_Renderer *R, Sint16 x1, Sint16 y1, Sint16 x2, Sint16 y2, Uint8 w, Uint8 r, Uint8 g, Uint8 b, Uint8 a) {
    g_reset(); g_quadline(x1 + 0.5f, y1 + 0.5f, x2 + 0.5f, y2 + 0.5f, w, g_col(r, g, b, a)); g_draw(R);
    return 0;
}
static inline int geo_aaline(SDL_Renderer *R, Sint16 x1, Sint16 y1, Sint16 x2, Sint16 y2, Uint8 r, Uint8 g, Uint8 b, Uint8 a) {
    return geo_thickLine(R, x1, y1, x2, y2, 1, r, g, b, a);
}
static inline int geo_aatrigon(SDL_Renderer *R, Sint16 x1, Sint16 y1, Sint16 x2, Sint16 y2, Sint16 x3, Sint16 y3, Uint8 r, Uint8 g, Uint8 b, Uint8 a) {
    SDL_Color c = g_col(r, g, b, a);
    g_reset();
    g_quadline(x1 + .5f, y1 + .5f, x2 + .5f, y2 + .5f, 1, c);
    g_quadline(x2 + .5f, y2 + .5f, x3 + .5f, y3 + .5f, 1, c);
    g_quadline(x3 + .5f, y3 + .5f, x1 + .5f, y1 + .5f, 1, c);
    g_draw(R);
    return 0;
}
static inline int geo_filledPolygon(SDL_Renderer *R, const Sint16 *vx, const Sint16 *vy, int n, Uint8 r, Uint8 g, Uint8 b, Uint8 a) {
    float px[32], py[32];
    if (n > 32) n = 32;
    for (int i = 0; i < n; i++) { px[i] = vx[i]; py[i] = vy[i]; }
    g_poly(R, px, py, n, g_col(r, g, b, a));
    return 0;
}
static inline int geo_aapolygon(SDL_Renderer *R, const Sint16 *vx, const Sint16 *vy, int n, Uint8 r, Uint8 g, Uint8 b, Uint8 a) {
    SDL_Color c = g_col(r, g, b, a);
    g_reset();
    for (int i = 0; i < n; i++) { int j = (i + 1) % n; g_quadline(vx[i] + .5f, vy[i] + .5f, vx[j] + .5f, vy[j] + .5f, 1, c); }
    g_draw(R);
    return 0;
}

#define boxRGBA geo_box
#define rectangleRGBA geo_rectangle
#define roundedBoxRGBA geo_roundedBox
#define roundedRectangleRGBA geo_roundedRectangle
#define filledCircleRGBA geo_filledCircle
#define aacircleRGBA geo_aacircle
#define arcRGBA geo_arc
#define filledTrigonRGBA geo_filledTrigon
#define thickLineRGBA geo_thickLine
#define aalineRGBA geo_aaline
#define aatrigonRGBA geo_aatrigon
#define filledPolygonRGBA geo_filledPolygon
#define aapolygonRGBA geo_aapolygon
#endif
