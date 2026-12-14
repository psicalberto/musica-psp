/* Biblioteca: vistas por canciones, artistas, albumes y carpetas */
#ifndef LIBRARY_H
#define LIBRARY_H

enum { VIEW_SONGS, VIEW_ARTISTS, VIEW_ALBUMS, VIEW_FOLDERS, VIEW_COUNT };
enum { IT_TRACK, IT_ARTIST, IT_ALBUM, IT_FOLDER };

typedef struct {
    int type;        /* IT_* */
    int track;       /* cancion (IT_TRACK) o una cancion representativa del grupo */
    int count;       /* canciones dentro (grupos) */
    char label[96];
} LibItem;

typedef struct {
    int view, level;      /* level 0: lista principal; 1: dentro de un artista/album */
    char key[256];        /* artista, album o carpeta relativa a MUSIC ("" = raiz) */
    char key2[96];        /* artista del album */
} LibPos;

int lib_init(char (*tracks)[256], int n);   /* -1 si falta memoria */
/* carpeta (relativa a MUSIC) en la que se entra desde un elemento IT_FOLDER */
int lib_folder_key(const LibPos *p, int track, char *out, int n);
const char *lib_title(int t);
const char *lib_artist(int t);
const char *lib_album(int t);
/* rellena 'out' con los elementos de la posicion; devuelve cuantos */
int lib_build(const LibPos *p, LibItem *out, int max, char *crumb, int crumbn);
#endif
