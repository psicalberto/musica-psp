/* OGG Vorbis por software (libvorbisfile; Tremor de pspdev da audio corrupto) */
#include <stdio.h>
#include <vorbis/vorbisfile.h>
#include "decoder.h"

static OggVorbis_File vf;
static int open_ok = 0, och = 2;
static short tmp[2048 * 2];

static int ogg_open(const char *path, int *rate, int *chans, int *kbps) {
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    if (ov_open(f, &vf, NULL, 0) < 0) { fclose(f); return -1; }
    open_ok = 1;
    vorbis_info *vi = ov_info(&vf, -1);
    if (!vi || vi->channels < 1 || vi->channels > 2) { ov_clear(&vf); open_ok = 0; return -1; }
    *rate = vi->rate;
    *chans = och = vi->channels;
    double tt = ov_time_total(&vf, -1);
    if (tt > 0) dec_len = (int)tt;
    long br = ov_bitrate(&vf, -1);
    *kbps = br > 0 ? br / 1000 : vi->bitrate_nominal / 1000;
    return 0;
}
static int ogg_read(short *out, int frames) {
    int w = 0;
    while (w < frames) {
        int want = (frames - w) * och * 2;
        if (want > (int)sizeof tmp) want = sizeof tmp;
        int bs;
        long r = ov_read(&vf, (char *)tmp, want, 0, 2, 1, &bs);
        if (r == OV_HOLE) continue;   /* hueco en el archivo: seguir */
        if (r <= 0) break;            /* fin o error */
        int k = r / (2 * och);
        to_stereo(out + 2 * w, tmp, k, och);
        w += k;
    }
    return w;
}
static void ogg_close(void) { if (open_ok) ov_clear(&vf); open_ok = 0; }
static int ogg_seek(int sec) { return open_ok && ov_time_seek(&vf, (double)sec) == 0 ? 0 : -1; }
const Decoder dec_ogg = { "OGG", 222, ogg_open, ogg_read, ogg_close, ogg_seek };
