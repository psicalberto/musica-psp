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
#include <psppower.h>
#include "decoder.h"

PSP_MODULE_INFO("MusicaPSP", 0, 0, 2);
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


/* ---------- salida con HOME ---------- */
static int exit_cb(int a, int b, void *c) { g_running = 0; return 0; }
static int cb_thread(SceSize a, void *p) {
    int id = sceKernelCreateCallback("exit", exit_cb, NULL);
    sceKernelRegisterExitCallback(id);
    sceKernelSleepThreadCB();
    return 0;
}

/* ---------- busqueda de canciones ---------- */
static int is_audio(const char *n) {
    const char *e = strrchr(n, '.');
    return e && (!strcasecmp(e, ".mp3") || !strcasecmp(e, ".ogg") || !strcasecmp(e, ".oga") || !strcasecmp(e, ".flac"));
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
            else if (is_audio(e.d_name)) strcpy(tracks[ntracks++], p);
        }
        memset(&e, 0, sizeof e);
    }
    sceIoDclose(d);
}
static int cmp(const void *a, const void *b) { return strcasecmp(a, b); }
static const char *base(const char *p) { const char *s = strrchr(p, '/'); return s ? s + 1 : p; }

/* ---------- audio ---------- */
#define BLOCK 1024
static short outbuf[2][BLOCK * 2] __attribute__((aligned(64)));
static volatile const char *g_fmt = "";

static const Decoder *pick(const char *p) {
    const char *e = strrchr(p, '.');
    if (!e) return NULL;
    if (!strcasecmp(e, ".mp3")) return &dec_mp3;
    if (!strcasecmp(e, ".ogg") || !strcasecmp(e, ".oga")) return &dec_ogg;
    if (!strcasecmp(e, ".flac")) return &dec_flac;
    return NULL;
}
static void set_cpu(int mhz) { scePowerSetClockFrequency(mhz, mhz, mhz / 2); }

/* devuelve 1 si la cancion termino sola (o no se pudo abrir), 0 si la interrumpieron */
static int play_track(int i) {
    const Decoder *d = pick(tracks[i]);
    int rate = 0, ch = 0, kbps = 0;
    if (!d) return 1;
    set_cpu(d->cpu_mhz);
    if (d->open(tracks[i], &rate, &ch, &kbps) < 0) {
        if (d != &dec_mp3) return 1;
        d = &dec_mp3sw;   /* el Media Engine no lo acepta: por software */
        set_cpu(d->cpu_mhz);
        if (d->open(tracks[i], &rate, &ch, &kbps) < 0) return 1;
    }
    int result = 1, cur = 0;
    long played = 0;
#ifdef DEBUGLOG
    char dp[64]; snprintf(dp, sizeof dp, "ms0:/dbg_%s.raw", d->name);
    SceUID dbg = sceIoOpen(dp, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
    SceUID lg = sceIoOpen("ms0:/dbg_log.txt", PSP_O_WRONLY | PSP_O_CREAT | PSP_O_APPEND, 0777);
    unsigned tmax = 0, tsum = 0, nb = 0, slow = 0, firstslow = 0;
#endif
    if (sceAudioSRCChReserve(BLOCK, rate, 2) >= 0) {
        g_rate = rate; g_chans = ch; g_kbps = kbps; g_fmt = d->name;
        g_cur = i; g_pos = 0;
        while (g_running) {
            if (g_req >= 0 || g_stop) { result = 0; break; }
            if (g_paused) { sceKernelDelayThread(20000); continue; }
#ifdef DEBUGLOG
            unsigned t0 = sceKernelGetSystemTimeLow();
#endif
            int n = d->read(outbuf[cur], BLOCK);
#ifdef DEBUGLOG
            unsigned dt = sceKernelGetSystemTimeLow() - t0;
            if (dt > tmax) tmax = dt;
            tsum += dt; nb++;
            if (dt > (unsigned)(BLOCK * 1000000 / rate)) { slow++; if (!firstslow) firstslow = nb; }
            if (dbg >= 0 && played < rate * 3 && n > 0) sceIoWrite(dbg, outbuf[cur], n * 4);
#endif
            if (n <= 0) break;
            if (n < BLOCK) memset(outbuf[cur] + 2 * n, 0, (BLOCK - n) * 4);
            sceAudioSRCOutputBlocking(g_vol, outbuf[cur]);
            cur ^= 1;
            played += n;
            g_pos = played / rate;
            if (n < BLOCK) break; /* fin de la cancion */
        }
        while (sceAudioSRCChRelease() < 0) sceKernelDelayThread(1000);
    }
#ifdef DEBUGLOG
    if (lg >= 0) {
        char b[256];
        int l = snprintf(b, sizeof b, "%s %s rate=%d ch=%d kbps=%d bloques=%u media=%uus max=%uus presupuesto=%dus lentos=%u (primero en bloque %u)\n",
            d->name, base(tracks[i]), rate, ch, kbps, nb, nb ? tsum / nb : 0, tmax, rate ? BLOCK * 1000000 / rate : 0, slow, firstslow);
        sceIoWrite(lg, b, l); sceIoClose(lg);
    }
    if (dbg >= 0) sceIoClose(dbg);
#endif
    d->close();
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
    line(0, 0xFF00C0FF, " %s", "MUSICA PSP  v0.2");
    line(1, 0xFF606060, "%s", "-------------------------------------------------------------------");
    int c = g_cur;
    line(2, 0xFFFFFFFF, " Sonando: %s", c >= 0 ? base(tracks[c]) : "(nada)");
    if (c >= 0)
        snprintf(b, sizeof b, " %02d:%02d  %s %d kbps  %d Hz  %s  Vol %3d%%  %s%s",
                 g_pos / 60, g_pos % 60, (const char *)g_fmt, g_kbps, g_rate, g_chans == 2 ? "estereo" : "mono",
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
        P("\n MUSICA PSP\n\n No encontre canciones (MP3, OGG o FLAC).\n Copialos a la carpeta MUSIC de la Memory Stick.\n\n Pulsa HOME para salir.\n");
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

    SceUID at = sceKernelCreateThread("audio", audio_thread, 0x12, 0x40000, PSP_THREAD_ATTR_USER, 0);
    sceKernelStartThread(at, 0, 0);

    int sel = 0, top = 0, frame = 0;
#ifdef DEBUGLOG
    for (int i = 0; i < ntracks && g_running; i++) {
        sel = i; g_req = i;
        for (int f = 0; f < 240 && g_running; f++) { sceDisplayWaitVblankStart(); if (f % 15 == 0) draw(sel, 0); }
    }
    g_stop = 1; sceKernelDelayThread(500000); g_running = 0;
#endif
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
    set_cpu(222);
    sceKernelExitGame();
    return 0;
}
