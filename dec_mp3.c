/* MP3 por hardware (Media Engine, sceMp3) */
#include <pspkernel.h>
#include <pspmp3.h>
#include <pspiofilemgr.h>
#include <string.h>
#include "decoder.h"

static unsigned char mp3Buf[16 * 1024] __attribute__((aligned(64)));
static unsigned char pcmBuf[16 * (1152 / 2)] __attribute__((aligned(64)));
static SceUID fd = -1;
static int h = -1, mch = 2, remf = 0, mrate = 44100;
static short *rem;

static int id3_size(SceUID f) {
    unsigned char b[10];
    sceIoLseek32(f, 0, PSP_SEEK_SET);
    if (sceIoRead(f, b, 10) != 10 || memcmp(b, "ID3", 3) != 0) return 0;
    int s = ((b[6] & 0x7f) << 21) | ((b[7] & 0x7f) << 14) | ((b[8] & 0x7f) << 7) | (b[9] & 0x7f);
    return s + 10 + ((b[5] & 0x10) ? 10 : 0);
}
static int fill(void) {
    unsigned char *dst; SceInt32 w, pos;
    if (sceMp3GetInfoToAddStreamData(h, &dst, &w, &pos) < 0) return -1;
    if (sceIoLseek32(fd, pos, PSP_SEEK_SET) < 0) return -1;
    int r = sceIoRead(fd, dst, w);
    if (r <= 0) return r;
    return sceMp3NotifyAddStreamData(h, r) < 0 ? -1 : r;
}
static void mp3_close(void) {
    if (h >= 0) sceMp3ReleaseMp3Handle(h);
    if (fd >= 0) sceIoClose(fd);
    h = -1; fd = -1;
}
static int mp3_open(const char *path, int *rate, int *chans, int *kbps) {
    fd = sceIoOpen(path, PSP_O_RDONLY, 0777);
    if (fd < 0) return -1;
    SceMp3InitArg a;
    memset(&a, 0, sizeof a);
    a.mp3StreamStart = id3_size(fd);
    a.mp3StreamEnd = sceIoLseek32(fd, 0, PSP_SEEK_END);
    a.mp3Buf = mp3Buf; a.mp3BufSize = sizeof mp3Buf;
    a.pcmBuf = pcmBuf; a.pcmBufSize = sizeof pcmBuf;
    h = sceMp3ReserveMp3Handle(&a);
    if (h < 0) { mp3_close(); return -1; }
    fill();
    if (sceMp3Init(h) < 0) { mp3_close(); return -1; }
    sceMp3SetLoopNum(h, 0);
    *rate = mrate = sceMp3GetSamplingRate(h);
    *chans = mch = sceMp3GetMp3ChannelNum(h);
    *kbps = sceMp3GetBitRate(h);
    if (*kbps > 0) dec_len = (int)((long long)(a.mp3StreamEnd - a.mp3StreamStart) * 8 / (*kbps * 1000));
    remf = 0;
    return 0;
}
static int mp3_read(short *out, int frames) {
    int w = 0, errs = 0;
    while (w < frames) {
        if (remf == 0) {
            if (sceMp3CheckStreamDataNeeded(h) > 0 && fill() < 0) break;
            short *b;
            int n = sceMp3Decode(h, &b);
            /* un cuadro roto (p. ej. justo tras un salto) no termina la cancion: se salta */
            if (n < 0 && ++errs <= 8) continue;
            if (n <= 0) break;
            errs = 0;
            rem = b; remf = n / (2 * mch);
        }
        int k = remf < frames - w ? remf : frames - w;
        to_stereo(out + 2 * w, rem, k, mch);
        rem += k * mch; remf -= k; w += k;
    }
    return w;
}
/* el Media Engine salta por cuadros MP3: 1152 muestras (MPEG-1) o 576 (MPEG-2/2.5) */
static int mp3_seek(int sec) {
    int spf = sceMp3GetMPEGVersion(h) == 3 ? 1152 : 576;   /* 3 = MPEG-1 */
    if (sceMp3ResetPlayPositionByFrame(h, (SceUInt32)((long long)sec * mrate / spf)) < 0) return -1;
    remf = 0;
    return 0;
}
const Decoder dec_mp3 = { "MP3", 222, mp3_open, mp3_read, mp3_close, mp3_seek };
