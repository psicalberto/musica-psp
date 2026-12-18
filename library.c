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
static char **g_title, (*g_artist)[TXT], (*g_album)[TXT];   /* el titulo, entero (sin recortar) */
static int *g_by_artist, *g_by_album;   /* ordenados una sola vez en lib_init */

static const char *rel_path(const char *path) {
    const char *m = strstr(path, "/MUSIC/");
    return m ? m + 7 : path;
}
/* si un recorte dejo una letra UTF-8 a medias al final, quitarla */
static void utf8_trim(char *s) {
    size_t n = strlen(s);
    if (!n || !(s[n - 1] & 0x80)) return;
    size_t i = n - 1;
    while (i > 0 && (s[i] & 0xC0) == 0x80) i--;
    unsigned char c = (unsigned char)s[i];
    size_t need = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
    if (n - i < need) s[i] = 0;
}
static char *track_info(const char *path, char *artist, char *album) {   /* devuelve el titulo (malloc) */
    const char *b = strrchr(path, '/'); b = b ? b + 1 : path;
    const char *e = strrchr(b, '.');   /* la extension se quita del nombre completo */
    if (!e || e == b) e = b + strlen(b);
    const char *p = b;
    while (p < e && *p >= '0' && *p <= '9') p++;
    if (p != b) while (p < e && (*p == ' ' || *p == '-' || *p == '.' || *p == '_')) p++;
    if (p == e) {                      /* solo el numero ("04.mp3", "04 - .mp3"): el titulo es el numero */
        p = b;
        while (e > b + 1 && strchr(" -._", e[-1])) e--;
    }
    size_t tl = (size_t)(e - p);
    char *title = malloc(tl + 1);
    if (!title) return NULL;
    memcpy(title, p, tl); title[tl] = 0;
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
    utf8_trim(artist); utf8_trim(album);
    return title;
}
static int by_artist(const void *a, const void *b);
static int by_album(const void *a, const void *b);
/* libera lo de un lib_init anterior (al actualizar la biblioteca se vuelve a llamar) */
static void lib_free(void) {
    if (g_title) for (int i = 0; i < g_n; i++) free(g_title[i]);
    free(g_title); free(g_artist); free(g_album); free(g_by_artist); free(g_by_album);
    g_title = NULL; g_artist = g_album = NULL; g_by_artist = g_by_album = NULL; g_n = 0;
}
int lib_init(char (*tracks)[256], int n) {
    lib_free();
    g_tracks = tracks; g_n = n;
    int m = n ? n : 1;
    g_title = calloc(m, sizeof *g_title); g_artist = malloc(m * TXT); g_album = malloc(m * TXT);
    g_by_artist = malloc(m * sizeof(int)); g_by_album = malloc(m * sizeof(int));
    if (!g_title || !g_artist || !g_album || !g_by_artist || !g_by_album) return -1;
    for (int i = 0; i < n; i++) if (!(g_title[i] = track_info(tracks[i], g_artist[i], g_album[i]))) return -1;
    for (int i = 0; i < n; i++) g_by_artist[i] = g_by_album[i] = i;
    qsort(g_by_artist, n, sizeof(int), by_artist);
    qsort(g_by_album, n, sizeof(int), by_album);
    return 0;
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
/* tramo de carpeta de la cancion t justo debajo de la carpeta key (longitud kl) */
static const char *folder_seg(int t, size_t kl, int *len) {
    const char *rel = rel_path(g_tracks[t]) + (kl ? kl + 1 : 0);
    const char *sl = strchr(rel, '/');
    *len = sl ? (int)(sl - rel) : 0;
    return rel;
}
int lib_folder_key(const LibPos *p, int t, char *out, int n) {
    size_t kl = strlen(p->key);
    int len;
    const char *seg = folder_seg(t, kl, &len);
    const char *rel = rel_path(g_tracks[t]);
    return snprintf(out, n, "%.*s", (int)(seg - rel) + len, rel) >= n ? -1 : 0;
}
static void add(LibItem *out, int *k, int max, int type, int track, const char *label) {
    if (*k >= max) return;
    out[*k].type = type; out[*k].track = track; out[*k].count = 1;
    char *l = out[*k].label;
    snprintf(l, sizeof out[*k].label, "%s", label);
    if (strlen(label) >= sizeof out[*k].label) {   /* recortado: terminar en "…" */
        l[sizeof out[*k].label - 4] = 0;
        utf8_trim(l);
        strcat(l, "…");
    }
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
            for (int j = 0; j < g_n; j++) {
                int t = g_by_artist[j];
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
            for (int j = 0; j < g_n; j++) {
                int t = g_by_album[j];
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
                    /* se compara el nombre completo (la etiqueta puede ir recortada) */
                    int len = (int)(sl - rel), found = 0;
                    for (int j = 0; j < k; j++) {
                        int ol; const char *os = folder_seg(out[j].track, kl, &ol);
                        if (ol == len && !strncmp(os, rel, len)) { out[j].count++; found = 1; break; }
                    }
                    if (!found) {
                        char seg[TXT];
                        if (len < TXT) snprintf(seg, sizeof seg, "%.*s", len, rel);
                        else {
                            /* nombre demasiado largo: principio + "…" + final, para distinguir carpetas parecidas */
                            int tail = 30;
                            while (tail < len && (rel[len - tail] & 0xC0) == 0x80) tail++;
                            snprintf(seg, 60, "%s", rel);
                            utf8_trim(seg);
                            size_t h = strlen(seg);
                            snprintf(seg + h, sizeof seg - h, "…%.*s", tail, rel + len - tail);
                        }
                        add(out, &k, max, IT_FOLDER, i, seg);
                    }
                } else if (pass == 1 && !sl) add(out, &k, max, IT_TRACK, i, g_title[i]);
            }
        break;
    }
    }
    return k;
}
