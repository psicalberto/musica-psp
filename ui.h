#ifndef UI_H
#define UI_H
#include <SDL2/SDL.h>
#include "library.h"
#include "dsp.h"

#define APP_VERSION "0.8.3"

enum { STYLE_HIFI, STYLE_CASETE, STYLE_VINILO, STYLE_VIDRIO, STYLE_COUNT };
enum { SCREEN_LIBRARY, SCREEN_PLAYING };

typedef struct {
    char (*tracks)[256];
    int ntracks, sel, top, cur;
    int paused, shuffle, battery;
    int pos, len;                 /* segundos */
    const char *fmt;
    int kbps, rate, src_rate, bits, chans;
    int style, screen;
    /* biblioteca */
    const LibItem *items;
    int nitems, view, menu_focus, menu_sel;   /* menu_sel: fila del menu con el foco */
    const char *crumb;
    int qpos, qlen;
    /* vumetro (ultimo bloque de audio, 0..32767) */
    int vu_rms[2], vu_peak[2];
    /* ecualizador */
    int eq_open, eq_band, eq_preset, eq_db[EQ_BANDS];   /* eq_band == EQ_BANDS: columna del volumen */
    int boost;                                         /* refuerzo de volumen (dB) */
} UiState;

#define LIB_ROWS 6
#define MENU_REFRESH VIEW_COUNT        /* fila "Actualizar" bajo las vistas */
#define MENU_ROWS (VIEW_COUNT + 1)
int ui_init(SDL_Renderer *r, const char *appdir);
void ui_draw(const UiState *s, unsigned frame);
void ui_message(const char *title, const char *sub);
#endif
