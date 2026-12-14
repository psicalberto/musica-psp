/* Biblioteca de Musica PSP: el artista y el album salen de las carpetas
 * MUSIC/Artista/Album/cancion (hasta que leamos las etiquetas). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "library.h"

#define TXT 96
static char (*g_tracks)[256];
static int g_n;
static char (*g_title)[TXT], (*g_artist)[TXT], (*g_album)[TXT];
static int *g_idx;

static const char *rel_path(const char *path) {
    const char *m = strstr(path, "/MUSIC/");
    return m ? m + 7 : path;
}
static void track_info(const char *path, char *title, char *artist, char *album) {
    const char *b = strrchr(path, '/'); b = b ? b + 1 : path;
    const char *p = b;
    while (*p >= '0' && *p <= '9') p++;
    if (p != b) while (*p == ' ' || *p == '-' || *p == '.' || *p == '_') p++;
    if (!*p) p = b;
    snprintf(title, TXT, "%s", p);
    char *e = strrchr(title, '.'); if (e) *e = 0;
    const char *rel = rel_path(path);
    char d1[TXT] = "", d2[TXT] = "";
    const char *s1 = strchr(rel, '/');
    if (s1) {
        snprintf(d1, sizeof d1, "%.*s", (int)(s1 - rel), rel);
        const char *s2 = strchr(s1 + 1, '/');
        if (s2) snprintf(d2, sizeof d2, "%.*s", (int)(s2 - s1 - 1), s1 + 1);
    }
    if (d2[0]) { snprintf(artist, TXT, "%s", d1); snprintf(album, TXT, "%s", d2); }
    else { snprintf(artist, TXT, "Artista desconocido"); snprintf(album, TXT, "%s", d1); }
}
void lib_init(char (*tracks)[256], int n) {
    g_tracks = tracks; g_n = n;
    g_title = malloc((n ? n : 1) * TXT); g_artist = malloc((n ? n : 1) * TXT);
    g_album = malloc((n ? n : 1) * TXT); g_idx = malloc((n ? n : 1) * sizeof(int));
    for (int i = 0; i < n; i++) track_info(tracks[i], g_title[i], g_artist[i], g_album[i]);
}
const char *lib_title(int t) { return t >= 0 && t < g_n ? g_title[t] : ""; }
const char *lib_artist(int t) { return t >= 0 && t < g_n ? g_artist[t] : ""; }
const char *lib_album(int t) { return t >= 0 && t < g_n ? g_album[t] : ""; }

static int by_artist(const void *a, const void *b) {
    int x = *(const int *)a, y = *(const int *)b;
    int c = strcasecmp(g_artist[x], g_artist[y]);
    return c ? c : x - y;
}
static int by_album(const void *a, const void *b) {
    int x = *(const int *)a, y = *(const int *)b;
    int c = strcasecmp(g_album[x], g_album[y]);
    if (!c) c = strcasecmp(g_artist[x], g_artist[y]);
    return c ? c : x - y;
}
static void add(LibItem *out, int *k, int max, int type, int track, const char *label) {
    if (*k >= max) return;
    out[*k].type = type; out[*k].track = track; out[*k].count = 1;
    snprintf(out[*k].label, sizeof out[*k].label, "%s", label);
    (*k)++;
}

int lib_build(const LibPos *p, LibItem *out, int max, char *crumb, int crumbn) {
    int k = 0;
    switch (p->view) {
    case VIEW_SONGS:
        snprintf(crumb, crumbn, "Canciones");
        for (int i = 0; i < g_n; i++) add(out, &k, max, IT_TRACK, i, g_title[i]);
        break;
    case VIEW_ARTISTS:
        if (p->level == 0) {
            snprintf(crumb, crumbn, "Artistas");
            for (int i = 0; i < g_n; i++) g_idx[i] = i;
            qsort(g_idx, g_n, sizeof(int), by_artist);
            for (int j = 0; j < g_n; j++) {
                int t = g_idx[j];
                if (k > 0 && !strcmp(g_artist[out[k - 1].track], g_artist[t])) out[k - 1].count++;
                else add(out, &k, max, IT_ARTIST, t, g_artist[t]);
            }
        } else {
            snprintf(crumb, crumbn, "Artistas  ›  %s", p->key);
            for (int i = 0; i < g_n; i++) if (!strcmp(g_artist[i], p->key)) add(out, &k, max, IT_TRACK, i, g_title[i]);
        }
        break;
    case VIEW_ALBUMS:
        if (p->level == 0) {
            snprintf(crumb, crumbn, "Álbumes");
            for (int i = 0; i < g_n; i++) g_idx[i] = i;
            qsort(g_idx, g_n, sizeof(int), by_album);
            for (int j = 0; j < g_n; j++) {
                int t = g_idx[j];
                if (k > 0 && !strcmp(g_album[out[k - 1].track], g_album[t]) && !strcmp(g_artist[out[k - 1].track], g_artist[t])) out[k - 1].count++;
                else add(out, &k, max, IT_ALBUM, t, g_album[t][0] ? g_album[t] : "(sin álbum)");
            }
        } else {
            snprintf(crumb, crumbn, "Álbumes  ›  %s", p->key[0] ? p->key : "(sin álbum)");
            for (int i = 0; i < g_n; i++)
                if (!strcmp(g_album[i], p->key) && !strcmp(g_artist[i], p->key2)) add(out, &k, max, IT_TRACK, i, g_title[i]);
        }
        break;
    case VIEW_FOLDERS: {
        size_t kl = strlen(p->key);
        snprintf(crumb, crumbn, p->key[0] ? "Carpetas  ›  %s" : "Carpetas", p->key);
        /* primero las subcarpetas, despues las canciones sueltas */
        for (int pass = 0; pass < 2; pass++)
            for (int i = 0; i < g_n; i++) {
                const char *rel = rel_path(g_tracks[i]);
                if (kl) { if (strncmp(rel, p->key, kl) != 0 || rel[kl] != '/') continue; rel += kl + 1; }
                const char *sl = strchr(rel, '/');
                if (pass == 0 && sl) {
                    char seg[TXT];
                    snprintf(seg, sizeof seg, "%.*s", (int)(sl - rel), rel);
                    int found = 0;
                    for (int j = 0; j < k; j++) if (out[j].type == IT_FOLDER && !strcmp(out[j].label, seg)) { out[j].count++; found = 1; break; }
                    if (!found) add(out, &k, max, IT_FOLDER, i, seg);
                } else if (pass == 1 && !sl) add(out, &k, max, IT_TRACK, i, g_title[i]);
            }
        break;
    }
    }
    return k;
}
