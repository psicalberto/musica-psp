/* MP3 por software (libmpg123): plan B para lo que el Media Engine rechaza
 * (por ejemplo MP3 a 22/24/16 kHz). */
#include <stdio.h>
#include <mpg123.h>
#include "decoder.h"

static mpg123_handle *mh = NULL;
static int sch = 2, inited = 0;
static long srate = 44100;
static short tmp[2048 * 2];

static void sw_close(void) {
    if (mh) { mpg123_close(mh); mpg123_delete(mh); }
    mh = NULL;
}
static int sw_open(const char *path, int *rate, int *chans, int *kbps) {
    if (!inited) { mpg123_init(); inited = 1; }
    mh = mpg123_new(NULL, NULL);
    if (!mh) return -1;
    /* FUZZY: saltar estimando el byte en vez de recorrer cuadro a cuadro (en temas largos
       tardaba segundos). Solo donde la estimacion es buena: tasa fija o con tabla Xing.
       En tasa variable sin Xing caia a decenas de segundos: ahi salto exacto, aunque lento. */
    int xing = 0, cbr = 0;
    if (mp3_probe(path, &xing, &cbr) < 0) xing = cbr = 0;
    mpg123_param(mh, MPG123_FLAGS, MPG123_QUIET | (xing || cbr ? MPG123_FUZZY : 0), 0);
    if (mpg123_open(mh, path) != MPG123_OK) { sw_close(); return -1; }
    long r; int ch, enc;
    if (mpg123_getformat(mh, &r, &ch, &enc) != MPG123_OK) { sw_close(); return -1; }
    mpg123_format_none(mh);
    mpg123_format(mh, r, ch, MPG123_ENC_SIGNED_16);
    struct mpg123_frameinfo fi;
    *kbps = mpg123_info(mh, &fi) == MPG123_OK ? fi.bitrate : 0;
    *rate = srate = r;
    off_t n = mpg123_length(mh);
    if (n > 0 && r > 0) dec_len = (int)(n / r);
    dec_len_est = !xing && !cbr;
    *chans = sch = ch;
    return 0;
}
static int sw_read(short *out, int frames) {
    int w = 0;
    while (w < frames) {
        size_t want = (frames - w) * sch * 2, done = 0;
        if (want > sizeof tmp) want = sizeof tmp;
        int e = mpg123_read(mh, (unsigned char *)tmp, want, &done);
        int k = done / (2 * sch);
        to_stereo(out + 2 * w, tmp, k, sch);
        w += k;
        if (e == MPG123_NEW_FORMAT || (e == MPG123_OK && done)) continue;
        if (e != MPG123_OK || !done) break;
    }
    return w;
}
static int sw_seek(int sec) { return mpg123_seek(mh, (off_t)sec * srate, SEEK_SET) < 0 ? -1 : 0; }
const Decoder dec_mp3sw = { "MP3", 222, sw_open, sw_read, sw_close, sw_seek };
