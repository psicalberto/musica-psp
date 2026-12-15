/* Interfaz comun de decodificadores: todos entregan audio estereo de 16 bits. */
#ifndef DECODER_H
#define DECODER_H

typedef struct {
    const char *name;      /* "MP3", "OGG", "FLAC" */
    int cpu_mhz;           /* velocidad de CPU suficiente para este formato */
    /* abre el archivo; devuelve <0 si no puede */
    int (*open)(const char *path, int *rate, int *chans, int *kbps);
    /* llena 'frames' cuadros estereo intercalados; devuelve los escritos (menos = fin) */
    int (*read)(short *out, int frames);
    void (*close)(void);
    /* salta al segundo 'sec' desde el principio; 0 si pudo, -1 si no (sigue donde iba),
     * -2 si no pudo y la cancion volvio al principio */
    int (*seek)(int sec);
} Decoder;

extern const Decoder dec_mp3, dec_mp3sw, dec_ogg, dec_flac;
/* datos extra que rellena open(): duracion (s), bits y frecuencia originales (FLAC) */
extern int dec_len, dec_bits, dec_src_rate;
/* 1 si dec_len es una estimacion poco fiable (MP3 de tasa variable sin cabecera Xing) */
extern int dec_len_est;
/* MP3: mira si tiene cabecera Xing/Info y si la tasa es fija (cabeceras al 25, 50 y 75 %) */
int mp3_probe(const char *path, int *xing, int *cbr);
/* registro en log.txt (main.c) */
void logmsg(const char *fmt, ...);

/* copia k cuadros de 'in' (mono o estereo) a 'out' estereo */
static inline void to_stereo(short *out, const short *in, int k, int ch) {
    if (ch == 2) { for (int i = 0; i < 2 * k; i++) out[i] = in[i]; }
    else for (int i = 0; i < k; i++) out[2 * i] = out[2 * i + 1] = in[i];
}
#endif
