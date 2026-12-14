#ifndef UI_H
#define UI_H
#include <SDL2/SDL.h>

enum { STYLE_HIFI, STYLE_CASETE, STYLE_VINILO, STYLE_COUNT };
enum { SCREEN_LIBRARY, SCREEN_PLAYING };

typedef struct {
    char (*tracks)[256];
    int ntracks, sel, top, cur;
    int paused, shuffle, vol_pct, battery;
    int pos, len;                 /* segundos */
    const char *fmt;
    int kbps, rate, src_rate, bits, chans;
    int style, screen;
} UiState;

#define LIB_ROWS 6
int ui_init(SDL_Renderer *r, const char *appdir);
void ui_draw(const UiState *s, unsigned frame);
#endif
