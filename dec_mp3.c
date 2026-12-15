/* MP3 por hardware (Media Engine, sceMp3) */
#include <pspkernel.h>
#include <pspmp3.h>
#include <pspiofilemgr.h>
#include <string.h>
#include "decoder.h"

static unsigned char mp3Buf[16 * 1024] __attribute__((aligned(64)));
static unsigned char pcmBuf[16 * (1152 / 2)] __attribute__((aligned(64)));
static unsigned char scan[4096];
static SceUID fd = -1;
static int h = -1, mch = 2, remf = 0, mrate = 44100, kbps0 = 0, eof = 0, tail = 0;
static int s_start = 0, s_end = 0;   /* bytes de audio: desde el ID3 hasta el final */
static int x_frames = 0, x_bytes = 0, x_toc = 0, spf = 1152;   /* cabecera Xing/Info (VBR) */
static unsigned char toc[100];
static short *rem;

static int id3_size(SceUID f) {
    unsigned char b[10];
    sceIoLseek32(f, 0, PSP_SEEK_SET);
    if (sceIoRead(f, b, 10) != 10 || memcmp(b, "ID3", 3) != 0) return 0;
    int s = ((b[6] & 0x7f) << 21) | ((b[7] & 0x7f) << 14) | ((b[8] & 0x7f) << 7) | (b[9] & 0x7f);
    return s + 10 + ((b[5] & 0x10) ? 10 : 0);
}

/* ---- cabeceras de cuadro MP3 (capa III) ---- */
typedef struct { int ver, rate, len, mono, bi; } Hdr;   /* bi: indice de tasa de bits */   /* ver: 3 = MPEG-1, 2 = MPEG-2, 0 = MPEG-2.5 */
static int parse_hdr(const unsigned char *p, Hdr *o) {
    static const short br1[16] = { 0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 0 };
    static const short br2[16] = { 0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160, 0 };
    static const int sr[3] = { 44100, 48000, 32000 };
    if (p[0] != 0xFF || (p[1] & 0xE0) != 0xE0) return 0;
    int ver = (p[1] >> 3) & 3, layer = (p[1] >> 1) & 3, bi = p[2] >> 4, si = (p[2] >> 2) & 3, pad = (p[2] >> 1) & 1;
    if (ver == 1 || layer != 1 || bi == 0 || bi == 15 || si == 3) return 0;
    int rate = sr[si] >> (ver == 3 ? 0 : ver == 2 ? 1 : 2);
    int br = (ver == 3 ? br1[bi] : br2[bi]) * 1000;
    o->ver = ver; o->rate = rate; o->mono = (p[3] >> 6) == 3; o->bi = bi;
    o->len = (ver == 3 ? 144 : 72) * br / rate + pad;
    return o->len > 4;
}
/* primer cuadro valido a partir de 'pos' (dos cabeceras seguidas que cuadran); -1 si no hay */
static int find_frame(int pos, Hdr *out) {
    if (sceIoLseek32(fd, pos, PSP_SEEK_SET) < 0) return -1;
    int n = sceIoRead(fd, scan, sizeof scan);
    for (int i = 0; i + 4 <= n; i++) {
        Hdr a, b;
        if (!parse_hdr(scan + i, &a)) continue;
        int j = i + a.len;
        if (j + 4 <= n && (!parse_hdr(scan + j, &b) || b.ver != a.ver || b.rate != a.rate)) continue;
        if (out) *out = a;
        return pos + i;
    }
    return -1;
}
/* lee la cabecera Xing/Info del primer cuadro: numero de cuadros y tabla de saltos */
static void read_xing(void) {
    Hdr a;
    x_frames = x_bytes = x_toc = 0;
    int p = find_frame(s_start, &a);
    if (p < 0) return;
    spf = a.ver == 3 ? 1152 : 576;
    int off = (a.ver == 3 ? (a.mono ? 17 : 32) : (a.mono ? 9 : 17)) + 4;
    const unsigned char *x = scan + (p - s_start) + off;
    if (x + 120 > scan + sizeof scan) return;
    if (memcmp(x, "Xing", 4) && memcmp(x, "Info", 4)) return;
    unsigned fl = (x[4] << 24) | (x[5] << 16) | (x[6] << 8) | x[7];
    x += 8;
    if (fl & 1) { x_frames = (x[0] << 24) | (x[1] << 16) | (x[2] << 8) | x[3]; x += 4; }
    if (fl & 2) { x_bytes = (x[0] << 24) | (x[1] << 16) | (x[2] << 8) | x[3]; x += 4; }
    if (fl & 4) { memcpy(toc, x, 100); x_toc = 1; }
}

/* tasa fija si las cabeceras al 25, 50 y 75 % tienen la misma tasa de bits que la primera */
static int probe_cbr(void) {
    Hdr a, b;
    if (find_frame(s_start, &a) < 0) return 0;
    for (int k = 1; k <= 3; k++) {
        int p = s_start + (int)((long long)(s_end - s_start) * k / 4);
        if (find_frame(p, &b) < 0 || b.bi != a.bi) return 0;
    }
    return 1;
}
int mp3_probe(const char *path, int *xing, int *cbr) {
    if (fd >= 0) return -1;   /* el Media Engine tiene un archivo abierto */
    fd = sceIoOpen(path, PSP_O_RDONLY, 0777);
    if (fd < 0) return -1;
    s_start = id3_size(fd);
    s_end = sceIoLseek32(fd, 0, PSP_SEEK_END);
    read_xing();
    *xing = x_frames > 0 || x_toc;
    *cbr = probe_cbr();
    sceIoClose(fd); fd = -1;
    return 0;
}
static int fill(void) {
    unsigned char *dst; SceInt32 w, pos;
    if (eof) return 0;
    if (sceMp3GetInfoToAddStreamData(h, &dst, &w, &pos) < 0) return -1;
    if (w <= 0) { eof = 1; return 0; }
    if (sceIoLseek32(fd, pos, PSP_SEEK_SET) < 0) return -1;
    int r = sceIoRead(fd, dst, w);
    if (r <= 0) { eof = 1; return 0; }   /* fin del archivo: lo que queda en el buffer y se acaba */
    return sceMp3NotifyAddStreamData(h, r) < 0 ? -1 : r;
}
/* (re)abre el Media Engine con el audio desde el byte 'from' */
static int me_fill;      /* bytes del primer relleno (para el registro) */
static long long got;    /* muestras entregadas desde el principio (para el registro) */
static int me_start(int from) {
    if (h >= 0) { sceMp3ReleaseMp3Handle(h); h = -1; sceKernelDelayThread(1000); }
    SceMp3InitArg a;
    memset(&a, 0, sizeof a);
    a.mp3StreamStart = from;
    a.mp3StreamEnd = s_end;
    a.mp3Buf = mp3Buf; a.mp3BufSize = sizeof mp3Buf;
    a.pcmBuf = pcmBuf; a.pcmBufSize = sizeof pcmBuf;
    h = sceMp3ReserveMp3Handle(&a);
    if (h < 0) return h;
    eof = 0; tail = 0; remf = 0;
    me_fill = fill();
    int r = sceMp3Init(h);
    if (r < 0) return r;
    sceMp3SetLoopNum(h, 0);
    return 0;
}
/* decodifica el primer cuadro tras (re)abrir y lo deja listo para mp3_read: confirma que el salto sirvio */
static int prime_tries;
static int prime(void) {
    /* en mitad del archivo el primer cuadro puede depender de los anteriores ("bit reservoir")
       y salir vacio o con error: se insiste unas cuantas veces antes de darlo por perdido */
    int n = 0;
    for (prime_tries = 1; prime_tries <= 8; prime_tries++) {
        if (sceMp3CheckStreamDataNeeded(h) > 0) fill();
        short *b;
        n = sceMp3Decode(h, &b);
        if (n > 0) { rem = b; remf = n / (2 * mch); got += remf; return n; }
        if (n == (int)0x80671402) return n;   /* fin de los datos */
    }
    return n;
}
static int nlog = 0;   /* registro de saltos en log.txt (diagnostico en la consola real), con tope */
#define SLOG(...) do { if (nlog < 60) { nlog++; logmsg(__VA_ARGS__); } } while (0)
static void mp3_close(void) {
    if (h >= 0) sceMp3ReleaseMp3Handle(h);
    if (fd >= 0) sceIoClose(fd);
    h = -1; fd = -1;
}
static int mp3_open(const char *path, int *rate, int *chans, int *kbps) {
    fd = sceIoOpen(path, PSP_O_RDONLY, 0777);
    if (fd < 0) return -1;
    s_start = id3_size(fd);
    s_end = sceIoLseek32(fd, 0, PSP_SEEK_END);
    read_xing();
    int cbr = x_frames > 0 ? 0 : probe_cbr();
    if (me_start(s_start) < 0) { mp3_close(); return -1; }
    got = 0;
    *rate = mrate = sceMp3GetSamplingRate(h);
    *chans = mch = sceMp3GetMp3ChannelNum(h);
    *kbps = kbps0 = sceMp3GetBitRate(h);
    if (x_frames > 0 && mrate > 0) {                  /* VBR con cabecera: duracion exacta */
        dec_len = (int)((long long)x_frames * spf / mrate);
        int bytes = x_bytes > 0 ? x_bytes : s_end - s_start;
        if (dec_len > 0) *kbps = (int)((long long)bytes * 8 / dec_len / 1000);
    } else if (kbps0 > 0) {
        dec_len = (int)((long long)(s_end - s_start) * 8 / (kbps0 * 1000));
        dec_len_est = !cbr;   /* tasa variable sin Xing: la duracion es una estimacion */
    }
    return 0;
}
static int mp3_read(short *out, int frames) {
    int w = 0, errs = 0, last = 0;
    while (w < frames) {
        if (remf == 0) {
            if (sceMp3CheckStreamDataNeeded(h) > 0 && fill() < 0) break;
            if (eof && ++tail > 200) break;           /* tras el final del archivo: solo lo que quedaba en el buffer */
            short *b;
            int n = sceMp3Decode(h, &b);
            last = n;
            if (n == (int)0x80671402) break;          /* fin de los datos */
            /* un cuadro roto o vacio suelto no termina la cancion: se salta */
            if (n <= 0 && !eof && ++errs <= 8) continue;
            if (n <= 0) break;
            errs = 0;
            rem = b; remf = n / (2 * mch); got += remf;
        }
        int k = remf < frames - w ? remf : frames - w;
        to_stereo(out + 2 * w, rem, k, mch);
        rem += k * mch; remf -= k; w += k;
    }
    if (w < frames && !eof && last != (int)0x80671402 && mrate > 0 && got / mrate + 3 < dec_len)
        SLOG("mp3 fin anticipado: n=%08x errs=%d (dur %d)", last, errs, dec_len);
    return w;
}
/* salto: se calcula el byte (tabla Xing si es VBR, si no por tasa fija), se busca
 * el cuadro siguiente y se vuelve a abrir el Media Engine desde ahi */
static int mp3_seek(int sec) {
    int len = s_end - s_start, pos;
    if (sec <= 0) pos = s_start;
    else if (x_toc && dec_len > 0) {
        float pc = sec * 100.0f / dec_len;
        if (pc > 99.9f) pc = 99.9f;
        int i = (int)pc;
        float a = toc[i], b = i < 99 ? toc[i + 1] : 256.0f;
        int bytes = x_bytes > 0 && x_bytes <= len ? x_bytes : len;
        pos = s_start + (int)((a + (b - a) * (pc - i)) / 256.0f * bytes);
    } else if (kbps0 > 0)
        pos = s_start + (int)((long long)sec * kbps0 * 125);
    else return -1;
    if (pos >= s_end - 4) return -1;
    if (pos > s_start) pos = find_frame(pos, NULL);
    if (pos < 0) { SLOG("mp3 salto %d s: sin cuadro valido", sec); return -1; }
    /* plan A: volver a abrir el Media Engine desde ese byte */
    int r = me_start(pos), p = r < 0 ? 0 : prime();
    SLOG("mp3 salto %d s (dur %d, kbps %d, xing %d): byte %d de %d, relleno %d, abrir=%08x, cuadro=%08x en %d intentos",
         sec, dec_len, kbps0, x_frames, pos, s_end, me_fill, r, p, prime_tries);
    if (r >= 0 && p > 0) { got = (long long)sec * mrate; return 0; }
    /* plan B: abrir desde el principio y saltar por numero de cuadro */
    unsigned fr = (unsigned)((long long)sec * mrate / spf);
    r = me_start(s_start);
    int rr = r < 0 ? r : sceMp3ResetPlayPositionByFrame(h, fr);
    p = (r < 0 || rr < 0) ? 0 : prime();
    SLOG("mp3 salto %d s plan B: abrir=%08x, cuadro %u reset=%08x, cuadro=%08x", sec, r, fr, rr, p);
    if (r >= 0 && rr >= 0 && p > 0) { got = (long long)sec * mrate; return 0; }
    /* no se pudo: la cancion sigue desde el principio en vez de cortarse */
    r = me_start(s_start);
    SLOG("mp3 salto %d s fallo: vuelta al inicio=%08x", sec, r);
    got = 0;
    return r >= 0 ? -2 : -1;
}
const Decoder dec_mp3 = { "MP3", 222, mp3_open, mp3_read, mp3_close, mp3_seek };
