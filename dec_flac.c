/* FLAC por software (libFLAC). 88.2/96 kHz se reducen a la mitad. */
#include <stdio.h>
#include <string.h>
#include <FLAC/stream_decoder.h>
#include "decoder.h"

#define FIFO_FRAMES 16384
static FLAC__StreamDecoder *dec = NULL;
static short fifo[FIFO_FRAMES * 2];
static int fcount = 0, srate = 0, sch = 0, sbps = 0, decim = 0;
static FLAC__uint64 total = 0;

static FLAC__StreamDecoderWriteStatus write_cb(const FLAC__StreamDecoder *d, const FLAC__Frame *fr,
                                               const FLAC__int32 *const buf[], void *cd) {
    int n = fr->header.blocksize, step = decim ? 2 : 1;
    int ch = fr->header.channels, bps = fr->header.bits_per_sample;
    for (int i = 0; i < n && fcount < FIFO_FRAMES; i += step) {
        FLAC__int32 l = buf[0][i], r = ch > 1 ? buf[1][i] : l;
        if (bps > 16) { l >>= bps - 16; r >>= bps - 16; }
        else if (bps < 16) { l <<= 16 - bps; r <<= 16 - bps; }
        fifo[2 * fcount] = (short)l;
        fifo[2 * fcount + 1] = (short)r;
        fcount++;
    }
    return FLAC__STREAM_DECODER_WRITE_STATUS_CONTINUE;
}
static void meta_cb(const FLAC__StreamDecoder *d, const FLAC__StreamMetadata *m, void *cd) {
    if (m->type == FLAC__METADATA_TYPE_STREAMINFO) {
        srate = m->data.stream_info.sample_rate;
        sch = m->data.stream_info.channels;
        sbps = m->data.stream_info.bits_per_sample;
        total = m->data.stream_info.total_samples;
    }
}
static void err_cb(const FLAC__StreamDecoder *d, FLAC__StreamDecoderErrorStatus s, void *cd) {}

static void flac_close(void) {
    if (dec) { FLAC__stream_decoder_finish(dec); FLAC__stream_decoder_delete(dec); }
    dec = NULL;
}
static int flac_open(const char *path, int *rate, int *chans, int *kbps) {
    fcount = srate = sch = sbps = decim = 0; total = 0;
    dec = FLAC__stream_decoder_new();
    if (!dec) return -1;
    FLAC__stream_decoder_set_md5_checking(dec, false);
    if (FLAC__stream_decoder_init_file(dec, path, write_cb, meta_cb, err_cb, NULL)
        != FLAC__STREAM_DECODER_INIT_STATUS_OK) { flac_close(); return -1; }
    if (!FLAC__stream_decoder_process_until_end_of_metadata(dec) || srate == 0 || sbps < 4 || sbps > 32) {
        flac_close(); return -1;
    }
    *kbps = 0;
    FILE *f = fopen(path, "rb");
    if (f) {
        fseek(f, 0, SEEK_END);
        long sz = ftell(f);
        fclose(f);
        if (total > 0) *kbps = (int)((double)sz * 8 * srate / total / 1000);
    }
    dec_bits = sbps; dec_src_rate = srate;
    if (total > 0) dec_len = (int)(total / srate);
    if (srate > 48000 && srate % 2 == 0) { decim = 1; srate /= 2; }
    if (srate > 48000) { flac_close(); return -1; }
    *rate = srate;
    *chans = sch > 2 ? 2 : sch;
    return 0;
}
static int flac_read(short *out, int frames) {
    while (fcount < frames) {
        if (FLAC__stream_decoder_get_state(dec) == FLAC__STREAM_DECODER_END_OF_STREAM) break;
        if (!FLAC__stream_decoder_process_single(dec)) break;
    }
    int k = fcount < frames ? fcount : frames;
    memcpy(out, fifo, k * 4);
    fcount -= k;
    memmove(fifo, fifo + 2 * k, fcount * 4);
    return k;
}
static int flac_seek(int sec) {
    FLAC__uint64 s = (FLAC__uint64)sec * (decim ? srate * 2 : srate);
    if (total > 0 && s >= total) return -1;
    fcount = 0;   /* lo decodificado antes ya no vale; el salto escribe el cuadro nuevo */
    if (FLAC__stream_decoder_seek_absolute(dec, s)) return 0;
    if (FLAC__stream_decoder_get_state(dec) == FLAC__STREAM_DECODER_SEEK_ERROR) FLAC__stream_decoder_flush(dec);
    return -1;
}
const Decoder dec_flac = { "FLAC", 222, flac_open, flac_read, flac_close, flac_seek };
