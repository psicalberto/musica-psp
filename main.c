/* Musica PSP - reproductor de MP3 para PSP (prototipo v0.1)
 * Decodifica MP3 con el Media Engine (sceMp3) en un hilo de audio. */
#include <pspkernel.h>
#include <pspdebug.h>
#include <pspctrl.h>
#include <pspdisplay.h>
#include <pspaudio.h>
#include <pspmp3.h>
#include <psputility.h>
#include <pspiofilemgr.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <strings.h>

PSP_MODULE_INFO("MusicaPSP", 0, 0, 1);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER);
PSP_HEAP_SIZE_KB(-1024);

#define P pspDebugScreenPrintf
#define MAX_TRACKS 1024
#define PATH_LEN 256
#define LIST_ROWS 24

static char (*tracks)[PATH_LEN];
static int ntracks = 0;

static volatile int g_running = 1;
static volatile int g_req = -1;      /* pista pedida al hilo de audio */
static volatile int g_stop = 0;
static volatile int g_cur = -1;      /* pista sonando */
static volatile int g_paused = 0;
static volatile int g_shuffle = 0;
static volatile int g_vol = PSP_AUDIO_VOLUME_MAX;
static volatile int g_pos = 0, g_rate = 0, g_kbps = 0, g_chans = 0;

static unsigned char mp3Buf[16 * 1024] __attribute__((aligned(64)));
static unsigned char pcmBuf[16 * (1152 / 2)] __attribute__((aligned(64)));

/* ---------- salida con HOME ---------- */
static int exit_cb(int a, int b, void *c) { g_running = 0; return 0; }
static int cb_thread(SceSize a, void *p) {
    int id = sceKernelCreateCallback("exit", exit_cb, NULL);
    sceKernelRegisterExitCallback(id);
    sceKernelSleepThreadCB();
    return 0;
}

/* ---------- busqueda de canciones ---------- */
static int is_mp3(const char *n) {
    size_t l = strlen(n);
    return l > 4 && strcasecmp(n + l - 4, ".mp3") == 0;
}
static void scan(const char *dir, int depth) {
    if (depth > 4 || ntracks >= MAX_TRACKS) return;
    SceUID d = sceIoDopen(dir);
    if (d < 0) return;
    SceIoDirent e;
    memset(&e, 0, sizeof e);
    while (sceIoDread(d, &e) > 0 && ntracks < MAX_TRACKS) {
        if (e.d_name[0] != '.') {
            char p[PATH_LEN];
            snprintf(p, sizeof p, "%s/%s", dir, e.d_name);
            if (FIO_S_ISDIR(e.d_stat.st_mode)) scan(p, depth + 1);
            else if (is_mp3(e.d_name)) strcpy(tracks[ntracks++], p);
        }
        memset(&e, 0, sizeof e);
    }
    sceIoDclose(d);
}
static int cmp(const void *a, const void *b) { return strcasecmp(a, b); }
static const char *base(const char *p) { const char *s = strrchr(p, '/'); return s ? s + 1 : p; }

/* ---------- audio ---------- */
static int id3_size(SceUID fd) {
    unsigned char h[10];
    sceIoLseek32(fd, 0, PSP_SEEK_SET);
    if (sceIoRead(fd, h, 10) != 10 || memcmp(h, "ID3", 3) != 0) return 0;
    int s = ((h[6] & 0x7f) << 21) | ((h[7] & 0x7f) << 14) | ((h[8] & 0x7f) << 7) | (h[9] & 0x7f);
    return s + 10 + ((h[5] & 0x10) ? 10 : 0);
}
static int fill(SceUID fd, int h) {
    unsigned char *dst; SceInt32 w, pos;
    if (sceMp3GetInfoToAddStreamData(h, &dst, &w, &pos) < 0) return -1;
    if (sceIoLseek32(fd, pos, PSP_SEEK_SET) < 0) return -1;
    int r = sceIoRead(fd, dst, w);
    if (r <= 0) return r;
    if (sceMp3NotifyAddStreamData(h, r) < 0) return -1;
    return r;
}
/* devuelve 1 si la cancion termino sola, 0 si la interrumpieron */
static int play_track(int i) {
    SceUID fd = sceIoOpen(tracks[i], PSP_O_RDONLY, 0777);
    if (fd < 0) return 1;
    SceMp3InitArg a;
    memset(&a, 0, sizeof a);
    a.mp3StreamStart = id3_size(fd);
    a.mp3StreamEnd = sceIoLseek32(fd, 0, PSP_SEEK_END);
    a.mp3Buf = mp3Buf; a.mp3BufSize = sizeof mp3Buf;
    a.pcmBuf = pcmBuf; a.pcmBufSize = sizeof pcmBuf;
    int h = sceMp3ReserveMp3Handle(&a);
    if (h < 0) { sceIoClose(fd); return 1; }
    int result = 1, chan = -1, last = 0;
    long played = 0;
    fill(fd, h);
    if (sceMp3Init(h) >= 0) {
        sceMp3SetLoopNum(h, 0);
        g_rate = sceMp3GetSamplingRate(h);
        g_chans = sceMp3GetMp3ChannelNum(h);
        g_kbps = sceMp3GetBitRate(h);
        g_cur = i; g_pos = 0;
        while (g_running) {
            if (g_req >= 0 || g_stop) { result = 0; break; }
            if (g_paused) { sceKernelDelayThread(20000); continue; }
            if (sceMp3CheckStreamDataNeeded(h) > 0 && fill(fd, h) < 0) break;
            short *buf;
            int n = sceMp3Decode(h, &buf);
            if (n <= 0) break; /* fin de la cancion (o error) */
            if (chan < 0 || n != last) {
                if (chan >= 0) while (sceAudioSRCChRelease() < 0) sceKernelDelayThread(1000);
                chan = sceAudioSRCChReserve(n / (2 * g_chans), g_rate, g_chans);
                last = n;
            }
            played += sceAudioSRCOutputBlocking(g_vol, buf);
            if (g_rate > 0) g_pos = played / g_rate;
        }
    }
    if (chan >= 0) while (sceAudioSRCChRelease() < 0) sceKernelDelayThread(1000);
    sceMp3ReleaseMp3Handle(h);
    sceIoClose(fd);
    return result;
}
static int next_of(int i) { return g_shuffle ? rand() % ntracks : (i + 1) % ntracks; }
static int audio_thread(SceSize a, void *p) {
    while (g_running) {
        int r = g_req;
        if (r >= 0) {
            g_req = -1; g_paused = 0;
            int fin = play_track(r);
            if (fin && g_running && g_req < 0 && !g_stop) g_req = next_of(r);
        } else sceKernelDelayThread(20000);
        if (g_stop) { g_stop = 0; g_req = -1; }
        if (g_req < 0) g_cur = -1;
    }
    return 0;
}

/* ---------- pantalla ---------- */
static void line(int y, unsigned col, const char *fmt, const char *s) {
    char b[70];
    snprintf(b, sizeof b, fmt, s);
    pspDebugScreenSetXY(0, y);
    pspDebugScreenSetTextColor(col);
    P("%-67.67s", b);
}
static void draw(int sel, int top) {
    char b[128];
    line(0, 0xFF00C0FF, " %s", "MUSICA PSP  v0.1");
    line(1, 0xFF606060, "%s", "-------------------------------------------------------------------");
    int c = g_cur;
    line(2, 0xFFFFFFFF, " Sonando: %s", c >= 0 ? base(tracks[c]) : "(nada)");
    if (c >= 0)
        snprintf(b, sizeof b, " %02d:%02d   %d kbps  %d Hz  %s   Vol %3d%%  %s%s",
                 g_pos / 60, g_pos % 60, g_kbps, g_rate, g_chans == 2 ? "estereo" : "mono",
                 g_vol * 100 / PSP_AUDIO_VOLUME_MAX, g_paused ? "[PAUSA] " : "", g_shuffle ? "[ALEATORIO]" : "");
    else
        snprintf(b, sizeof b, " %d canciones   Vol %3d%%  %s", ntracks,
                 g_vol * 100 / PSP_AUDIO_VOLUME_MAX, g_shuffle ? "[ALEATORIO]" : "");
    line(3, 0xFFC0C0C0, "%s", b);
    line(4, 0xFF606060, "%s", "-------------------------------------------------------------------");
    for (int r = 0; r < LIST_ROWS; r++) {
        int i = top + r;
        if (i < ntracks) {
            snprintf(b, sizeof b, "%s%s", i == c ? "> " : "  ", base(tracks[i]));
            line(5 + r, i == sel ? 0xFF00FFFF : (i == c ? 0xFF80FF80 : 0xFFFFFFFF), "%s", b);
        } else line(5 + r, 0xFFFFFFFF, "%s", "");
    }
    line(31, 0xFF909090, "%s", " Arriba/Abajo elegir   X reproducir   O pausa   [] parar");
    line(32, 0xFF909090, "%s", " L/R anterior/siguiente   Izq/Der volumen   Triangulo aleatorio");
}

int main(int argc, char *argv[]) {
    pspDebugScreenInit();
    int t = sceKernelCreateThread("cb", cb_thread, 0x11, 0xFA0, 0, 0);
    if (t >= 0) sceKernelStartThread(t, 0, 0);
    sceCtrlSetSamplingCycle(0);
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_DIGITAL);

    tracks = malloc(MAX_TRACKS * PATH_LEN);
    scan("ms0:/MUSIC", 0);
    scan("ef0:/MUSIC", 0); /* memoria interna de la PSP Go */
    qsort(tracks, ntracks, PATH_LEN, cmp);
    srand(sceKernelGetSystemTimeLow());

    if (ntracks == 0) {
        P("\n MUSICA PSP\n\n No encontre archivos MP3.\n Copialos a la carpeta MUSIC de la Memory Stick.\n\n Pulsa HOME para salir.\n");
        while (g_running) sceDisplayWaitVblankStart();
        sceKernelExitGame();
        return 0;
    }

    int err = sceUtilityLoadModule(PSP_MODULE_AV_AVCODEC);
    if (err >= 0 || err == 0x80020139) err = sceUtilityLoadModule(PSP_MODULE_AV_MP3);
    if ((err >= 0 || err == 0x80020139) && (err = sceMp3InitResource()) >= 0) err = 0;
    if (err < 0) {
        P("\n No pude iniciar el decodificador MP3 (0x%08X).\n Pulsa HOME para salir.\n", err);
        while (g_running) sceDisplayWaitVblankStart();
        sceKernelExitGame();
        return 0;
    }

    SceUID at = sceKernelCreateThread("audio", audio_thread, 0x12, 0x10000, PSP_THREAD_ATTR_USER, 0);
    sceKernelStartThread(at, 0, 0);

    int sel = 0, top = 0, frame = 0;
    unsigned old = 0;
    SceCtrlData pad;
    while (g_running) {
        sceCtrlReadBufferPositive(&pad, 1); /* espera al vblank */
        unsigned now = pad.Buttons, pr = now & ~old;
        /* autorepeticion al mantener arriba/abajo */
        static int hold = 0;
        if (now & (PSP_CTRL_UP | PSP_CTRL_DOWN)) { if (++hold > 20 && hold % 4 == 0) pr |= now & (PSP_CTRL_UP | PSP_CTRL_DOWN); }
        else hold = 0;
        old = now;

        if (pr & PSP_CTRL_UP) sel = (sel + ntracks - 1) % ntracks;
        if (pr & PSP_CTRL_DOWN) sel = (sel + 1) % ntracks;
        if (pr & PSP_CTRL_CROSS) g_req = sel;
        if (pr & PSP_CTRL_CIRCLE && g_cur >= 0) g_paused = !g_paused;
        if (pr & PSP_CTRL_SQUARE) g_stop = 1;
        if (pr & PSP_CTRL_TRIANGLE) g_shuffle = !g_shuffle;
        if (pr & PSP_CTRL_RTRIGGER && g_cur >= 0) g_req = next_of(g_cur);
        if (pr & PSP_CTRL_LTRIGGER && g_cur >= 0) g_req = (g_cur + ntracks - 1) % ntracks;
        if (pr & PSP_CTRL_LEFT) g_vol = g_vol > 0x800 ? g_vol - 0x800 : 0;
        if (pr & PSP_CTRL_RIGHT) g_vol = g_vol < PSP_AUDIO_VOLUME_MAX - 0x800 ? g_vol + 0x800 : PSP_AUDIO_VOLUME_MAX;

        if (sel < top) top = sel;
        if (sel >= top + LIST_ROWS) top = sel - LIST_ROWS + 1;
        if (pr || ++frame % 15 == 0) draw(sel, top);
    }
    sceKernelWaitThreadEnd(at, NULL);
    sceMp3TermResource();
    sceKernelExitGame();
    return 0;
}
