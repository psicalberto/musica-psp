/* Musica PSP v0.8.2 - reproductor de musica para PSP con interfaz grafica
 * MP3 (Media Engine o mpg123), OGG Vorbis y FLAC; estilos Hi-Fi, casete y vinilo. */
#define SDL_MAIN_HANDLED
#include <SDL2/SDL.h>
#include <pspkernel.h>
#include <pspctrl.h>
#include <pspaudio.h>
#include <pspmp3.h>
#include <psputility.h>
#include <pspiofilemgr.h>
#include <psppower.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <pspdebug.h>
#include <pspdisplay.h>
#include <strings.h>
#include <psprtc.h>
#include <malloc.h>
#include "decoder.h"
#include "ui.h"
#include "library.h"
#include "dsp.h"
#ifdef SHOTS
#include <pspdisplay.h>
static void shot(const char *name) {
    void *fb; int bw, fmt;
    sceDisplayGetFrameBuf(&fb, &bw, &fmt, PSP_DISPLAY_SETBUF_IMMEDIATE);
    char p[64]; snprintf(p, sizeof p, "ms0:/shot_%s_%d_%d.raw", name, bw, fmt);
    SceUID f = sceIoOpen(p, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
    if (f < 0) return;
    int bpp = fmt == 3 ? 4 : 2;
    sceIoWrite(f, (void *)((unsigned)fb | 0x40000000), bw * 272 * bpp);
    sceIoClose(f);
}
#endif

PSP_MODULE_INFO("MusicaPSP", 0, 0, 8);   /* version visible: APP_VERSION en ui.h */
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);
PSP_HEAP_SIZE_KB(16384); /* fija: dejar memoria libre para ARK-4, codecs e hilos */

#define MAX_TRACKS 2048
#define PATH_LEN 256

static char (*tracks)[PATH_LEN];
static int ntracks = 0;

static volatile int g_running = 1;
static volatile int g_req = -1, g_stop = 0, g_cur = -1, g_paused = 0, g_shuffle = 0;
static volatile int g_hold = 0;   /* interruptor HOLD: pantalla en reposo */
/* suspension: g_susp para el audio mientras la consola duerme (los archivos abiertos
 * dejan de valer); al despertar se vuelve a abrir la cancion en el mismo segundo */
static volatile int g_susp = 0, g_woke = 0;
static volatile unsigned g_pwr_flags = 0;   /* avisos de energia vistos (para log.txt) */
static volatile int g_wake_track = -1, g_wake_pos = 0, g_wake_paused = 0;
static int g_req_pos = 0, g_req_paused = 0;   /* con g_req: empezar en ese segundo / en pausa */
/* volumen: siempre al maximo; se regula con los botones de volumen de la PSP */
static const int g_vol = PSP_AUDIO_VOLUME_MAX;
/* cola de reproduccion: g_queue es el orden en que suena (barajado si hay
 * aleatorio) y g_qorig el orden de la lista. La protege g_qlock, porque la
 * tocan el hilo de audio (al acabar una cancion) y el bucle de botones. */
static int *g_queue, *g_qorig;
static volatile int g_qlen = 0, g_qpos = 0;
static SceUID g_qlock = -1;
#define QLOCK()   sceKernelWaitSema(g_qlock, 1, NULL)
#define QUNLOCK() sceKernelSignalSema(g_qlock, 1)
static volatile int g_pos = 0, g_len = 0, g_rate = 0, g_kbps = 0, g_chans = 0, g_bits = 0, g_srate = 0;
static volatile const char *g_fmt = "";
int dec_len, dec_bits, dec_src_rate, dec_len_est;
/* ---------- diagnostico en log.txt (para entender una caida en la consola real) ----------
 * Cada hilo anota en que fase va y cuenta vueltas (latidos). Un hilo vigia avisa en el
 * registro si alguno deja de avanzar (cuelgue), y el bucle principal escribe una linea de
 * estado de vez en cuando. Si el registro no termina en "salida normal", la app se cayo
 * despues de la ultima linea. */
static volatile const char *g_fase_ui = "inicio", *g_fase_audio = "espera";
/* carga del hilo de audio entre lineas de estado: decodificar + ecualizador por bloque */
static volatile unsigned g_au_sum = 0, g_au_max = 0, g_au_n = 0, g_au_late = 0;
static volatile unsigned g_latido_ui = 0, g_latido_audio = 0;
static volatile int g_sw = 0;   /* 1 = la pista actual se decodifica por software (mpg123) */

/* ---------- registro de arranque (log.txt en la carpeta de la app) ---------- */
static char g_logpath[300] = "ms0:/PSP/GAME/MusicaPSP/log.txt";
static SceUID g_logsema = -1;   /* un hilo a la vez escribe en log.txt */
void logmsg(const char *fmt, ...) {
    char b[512];
    va_list ap; va_start(ap, fmt);
    int n = vsnprintf(b, sizeof b - 2, fmt, ap);
    va_end(ap);
    if (n < 0) return;
    if (n > (int)sizeof b - 2) n = sizeof b - 2;
    b[n++] = '\n';
    if (g_logsema >= 0) sceKernelWaitSema(g_logsema, 1, NULL);
    static int nlin = 0;   /* tope: unas horas de lineas de estado, sin llenar la Memory Stick */
    if (++nlin == 1501) { static const char t[] = "(tope de lineas alcanzado: no se anota mas)\n"; memcpy(b, t, sizeof t - 1); n = sizeof t - 1; }
    if (nlin <= 1501) {
        SceUID f = sceIoOpen(g_logpath, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_APPEND, 0777);
        if (f >= 0) { sceIoWrite(f, b, n); sceIoClose(f); }
    }
    if (g_logsema >= 0) sceKernelSignalSema(g_logsema, 1);
}
/* muestra el error en pantalla y espera a que se pulse HOME */
static volatile int g_running;
static void fatal(const char *msg, const char *detail) {
    logmsg("ERROR: %s %s", msg, detail ? detail : "");
    pspDebugScreenInit();
    pspDebugScreenPrintf("\n  Musica PSP no pudo arrancar\n\n  %s\n  %s\n\n  Detalle guardado en log.txt\n  Pulsa HOME para salir.\n", msg, detail ? detail : "");
    while (g_running) sceDisplayWaitVblankStart();
    sceKernelExitGame();
}

/* ---------- luz de la pantalla (modulo de kernel luz.prx, opcional) ----------
 * Con HOLD se apaga la retroiluminacion. Hace falta un modulo de kernel (ARK-4 lo
 * permite); si no carga (emulador, otro firmware) la app sigue como antes. */
int luz_apagar(void);
int luz_encender(void);
static int g_luz = 0, g_luz_off = 0, g_luz_resync = 0;
static void luz_cargar(const char *appdir) {
    char p[300]; snprintf(p, sizeof p, "%s/luz.prx", appdir);
    SceIoStat stt;
    if (sceIoGetstat(p, &stt) < 0) { logmsg("luz: no esta luz.prx (la pantalla no se apagara con HOLD)"); return; }
    SceUID m = sceKernelLoadModule(p, 0, NULL);
    int r = -1, st = 0;
    if (m >= 0) r = sceKernelStartModule(m, 0, NULL, &st, NULL);
    g_luz = m >= 0 && r >= 0;
    logmsg("luz: carga 0x%08X inicio 0x%08X -> %s", m, r, g_luz ? "ok" : "sin apagado de pantalla");
}
static void luz(int on) {
    if (!g_luz || on == !g_luz_off) return;
    int r = on ? luz_encender() : luz_apagar();
    g_luz_off = !on;
    static int nl = 0;
    if (!(on && r < 0) && nl++ < 10) logmsg(on ? "luz encendida (brillo restaurado %d)" : "luz apagada (brillo leido %d)", r);
}

/* ---------- salida con HOME ---------- */
static int exit_cb(int a, int b, void *c) { g_running = 0; return 0; }
/* el callback solo anota; escribir en la Memory Stick lo hace el bucle principal */
static int power_cb(int unk, int flags, void *arg) {
    g_pwr_flags |= flags & (PSP_POWER_CB_POWER_SWITCH | PSP_POWER_CB_SUSPENDING | PSP_POWER_CB_STANDBY |
                            PSP_POWER_CB_RESUMING | PSP_POWER_CB_RESUME_COMPLETE);
    if ((flags & (PSP_POWER_CB_SUSPENDING | PSP_POWER_CB_STANDBY)) && !g_susp) {
        /* antes de dormir: recordar la cancion (o la que estaba pedida) y el segundo */
        if (g_req >= 0) { g_wake_track = g_req; g_wake_pos = g_req_pos; g_wake_paused = g_req_paused; }
        else { g_wake_track = g_cur; g_wake_pos = g_pos; g_wake_paused = g_paused; }
        g_susp = 1;
    }
    if (flags & (PSP_POWER_CB_RESUMING | PSP_POWER_CB_RESUME_COMPLETE)) {
        if (!g_susp) {   /* se perdio el aviso de dormir: retomar lo que sonaba ahora */
            g_wake_track = g_cur; g_wake_pos = g_pos; g_wake_paused = g_paused;
            g_susp = 1;
        }
        g_woke = 1;
    }
    return 0;
}
static int cb_thread(SceSize a, void *p) {
    int id = sceKernelCreateCallback("exit", exit_cb, NULL);
    sceKernelRegisterExitCallback(id);
    int pid = sceKernelCreateCallback("energia", power_cb, NULL);
    if (pid >= 0) scePowerRegisterCallback(-1, pid);
    sceKernelSleepThreadCB();
    return 0;
}

/* ---------- ajustes guardados (estilo, ecualizador y donde se quedo) ---------- */
static char g_cfgpath[300];
static int cfg_style = STYLE_HIFI, cfg_preset = 0, cfg_personal[EQ_BANDS], cfg_boost = 0;
static char cfg_track[PATH_LEN];   /* cancion que sonaba (ruta) */
static int cfg_sec = 0;            /* y por que segundo iba */
static void load_settings(void) {
    SceUID f = sceIoOpen(g_cfgpath, PSP_O_RDONLY, 0);
    if (f < 0) return;
    char b[768];
    int n = sceIoRead(f, b, sizeof b - 1);
    sceIoClose(f);
    if (n <= 0) return;
    b[n] = 0;
    char *l = strstr(b, "estilo=");
    if (l) cfg_style = atoi(l + 7);
    if ((l = strstr(b, "preajuste="))) cfg_preset = atoi(l + 10);
    if ((l = strstr(b, "personal="))) {
        l += 9;
        for (int i = 0; i < EQ_BANDS && *l; i++) { cfg_personal[i] = atoi(l); while (*l && *l != ',' && *l != '\n') l++; if (*l == ',') l++; }
    }
    if ((l = strstr(b, "cancion="))) {
        l += 8;
        int k = 0;
        while (l[k] && l[k] != '\n' && k < PATH_LEN - 1) { cfg_track[k] = l[k]; k++; }
        cfg_track[k] = 0;
    }
    if ((l = strstr(b, "segundo="))) cfg_sec = atoi(l + 8);
    if ((l = strstr(b, "refuerzo="))) cfg_boost = atoi(l + 9);
    if (cfg_boost < 0 || cfg_boost > BOOST_MAX_DB) cfg_boost = 0;
    if (cfg_sec < 0) cfg_sec = 0;
    if (cfg_style < 0 || cfg_style >= STYLE_COUNT) cfg_style = STYLE_HIFI;
    if (cfg_preset < 0 || cfg_preset >= eq_npresets) cfg_preset = 0;
    for (int i = 0; i < EQ_BANDS; i++)
        if (cfg_personal[i] < -EQ_MAX_DB || cfg_personal[i] > EQ_MAX_DB) cfg_personal[i] = 0;
}
#define CFG_REC 512
static void save_settings(void) {
    char b[768];
    int n = snprintf(b, sizeof b, "estilo=%d\npreajuste=%d\npersonal=%d,%d,%d,%d,%d\nrefuerzo=%d\ncancion=%s\nsegundo=%d\n", cfg_style, cfg_preset,
                     cfg_personal[0], cfg_personal[1], cfg_personal[2], cfg_personal[3], cfg_personal[4], cfg_boost, cfg_track, cfg_sec);
    if (n >= (int)sizeof b) n = sizeof b - 1;
    /* registro de tamano fijo y sin truncar: el archivo no cambia de tamano (ni la FAT),
       asi un apagado a mitad no lo deja vacio */
    if (n < CFG_REC) { memset(b + n, ' ', CFG_REC - 1 - n); b[CFG_REC - 1] = '\n'; n = CFG_REC; }
    SceUID f = sceIoOpen(g_cfgpath, PSP_O_WRONLY | PSP_O_CREAT, 0777);
    if (f >= 0) { sceIoWrite(f, b, n); sceIoClose(f); }
}
/* ganancias del preajuste elegido ("Personal" = las del usuario) */
static void preset_gains(int p, int *db) {
    for (int i = 0; i < EQ_BANDS; i++) db[i] = p == eq_npresets - 1 ? cfg_personal[i] : eq_presets[p].db[i];
}

/* ---------- busqueda de canciones ---------- */
static const Decoder *pick(const char *p) {
    const char *e = strrchr(p, '.');
    if (!e) return NULL;
    if (!strcasecmp(e, ".mp3")) return &dec_mp3;
    if (!strcasecmp(e, ".ogg") || !strcasecmp(e, ".oga")) return &dec_ogg;
    if (!strcasecmp(e, ".flac")) return &dec_flac;
    return NULL;
}
static SDL_Renderer *g_ren;
static void scan(const char *dir, int depth) {
    if (depth > 5 || ntracks >= MAX_TRACKS) return;
    SceUID d = sceIoDopen(dir);
    if (d < 0) return;
    SceIoDirent e;
    memset(&e, 0, sizeof e);
    while (sceIoDread(d, &e) > 0 && ntracks < MAX_TRACKS) {
        if (e.d_name[0] != '.') {
            char p[PATH_LEN];
            snprintf(p, sizeof p, "%s/%s", dir, e.d_name);
            if (FIO_S_ISDIR(e.d_stat.st_mode)) scan(p, depth + 1);
            else if (pick(e.d_name)) {
                strcpy(tracks[ntracks++], p);
                if (ntracks % 25 == 0) {
                    char b[48]; snprintf(b, sizeof b, "%d encontradas", ntracks);
                    ui_message("Buscando canciones…", b); SDL_RenderPresent(g_ren);
                }
            }
        }
        memset(&e, 0, sizeof e);
    }
    sceIoDclose(d);
}
static int cmp(const void *a, const void *b) { return strcasecmp(a, b); }

/* ---------- biblioteca guardada (biblioteca.txt en la carpeta de la app) ----------
 * Recorrer todas las carpetas de MUSIC es lo lento de abrir la app (412 ms con 171
 * canciones en la PSP real). La lista se guarda y al abrir se carga tal cual (~20 ms),
 * sin comprobar si MUSIC cambio: comprobarlo costaba casi lo mismo que buscar (320 ms),
 * porque hay que abrir cada carpeta de album. Para ver musica nueva: "Actualizar" en el
 * menu de la biblioteca, o mantener R al abrir. Si una cancion guardada ya no esta, la
 * lista se borra y el siguiente arranque busca de nuevo. */
static char g_bibpath[300];
#define BIB_MAGIC "MusicaPSP biblioteca 2"
/* carga la lista guardada; devuelve cuantas canciones o -1 */
static int bib_load(void) {
    SceUID f = sceIoOpen(g_bibpath, PSP_O_RDONLY, 0);
    if (f < 0) return -1;
    int size = (int)sceIoLseek(f, 0, PSP_SEEK_END);
    sceIoLseek(f, 0, PSP_SEEK_SET);
    char *b = size > 0 && size <= MAX_TRACKS * PATH_LEN + 64 ? malloc(size + 1) : NULL;
    int got = b ? sceIoRead(f, b, size) : -1;
    sceIoClose(f);
    if (!b || got != size) { free(b); return -1; }
    b[size] = 0;
    int n = -1, k = 0;
    char *line = b, *nl = strchr(line, '\n');
    if (nl) *nl = 0;
    if (strncmp(line, BIB_MAGIC " ", sizeof BIB_MAGIC) != 0 ||
        sscanf(line + sizeof BIB_MAGIC, "%d", &n) != 1 || n < 0 || n > MAX_TRACKS) {
        free(b); return -1;
    }
    while (nl && k < n) {
        line = nl + 1;
        nl = strchr(line, '\n');
        if (nl) *nl = 0;
        size_t l = strlen(line);
        if (l && line[l - 1] == '\r') line[--l] = 0;
        if (!l) continue;
        /* solo rutas que la app misma pudo haber guardado */
        if (l >= PATH_LEN || (strncmp(line, "ms0:/MUSIC/", 11) && strncmp(line, "ef0:/MUSIC/", 11)) || !pick(line)) break;
        memcpy(tracks[k++], line, l + 1);
    }
    free(b);
    return k == n ? n : -1;
}
static void bib_save(void) {
    size_t cap = 64 + (size_t)ntracks * PATH_LEN, len = 0;
    char *b = malloc(cap);
    if (!b) return;
    len += snprintf(b, cap, BIB_MAGIC " %d\n", ntracks);
    for (int i = 0; i < ntracks; i++) len += snprintf(b + len, cap - len, "%s\n", tracks[i]);
    SceUID f = sceIoOpen(g_bibpath, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
    int ok = f >= 0 && sceIoWrite(f, b, len) == (int)len;
    if (f >= 0) sceIoClose(f);
    if (!ok) sceIoRemove(g_bibpath);   /* nunca dejar una lista a medias */
    free(b);
    logmsg("biblioteca guardada: %s", ok ? "si" : "no se pudo escribir");
}
/* una cancion no abre: si es porque ya no esta, la lista guardada quedo vieja */
static void bib_check_missing(int i) {
    SceIoStat stt;
    /* solo si de verdad "no existe" y la Memory Stick responde (al despertar puede tardar) */
    if (sceIoGetstat(tracks[i], &stt) == (int)0x80010002 &&
        sceIoGetstat(!strncmp(tracks[i], "ef0:", 4) ? "ef0:/MUSIC" : "ms0:/MUSIC", &stt) >= 0 &&
        sceIoRemove(g_bibpath) >= 0)
        logmsg("falta %s: se buscara de nuevo al abrir la app", tracks[i]);
}
/* recorre MUSIC entera de nuevo y guarda la lista */
static void search_tracks(const char *por) {
    logmsg("buscando canciones (%s)...", por);
    ui_message("Buscando canciones…", ""); SDL_RenderPresent(g_ren);
    unsigned t0 = sceKernelGetSystemTimeLow();
    ntracks = 0;
    scan("ms0:/MUSIC", 0);
    scan("ef0:/MUSIC", 0); /* memoria interna de la PSP Go */
    qsort(tracks, ntracks, PATH_LEN, cmp);
    logmsg("canciones encontradas: %d (busqueda %u ms)", ntracks,
           (sceKernelGetSystemTimeLow() - t0) / 1000);
    /* si la consola se suspendio a mitad, la lista pudo quedar cortada: no se guarda */
    if (g_susp || g_woke) logmsg("suspension durante la busqueda: la lista no se guarda");
    else bib_save();
}

/* ---------- audio ---------- */
#define BLOCK 1024
static short outbuf[2][BLOCK * 2] __attribute__((aligned(64)));
#ifdef PERF
static volatile unsigned p_dec_max = 0, p_gap_max = 0, p_late = 0, p_blocks = 0;
#endif
static void set_cpu(int mhz) { scePowerSetClockFrequency(mhz, mhz, mhz / 2); }

static int play_track(int i, int start, int start_paused) {
    const Decoder *d = pick(tracks[i]);
    int rate = 0, ch = 0, kbps = 0;
    if (!d) return 1;
    /* continuar a mitad de un MP3: el Media Engine de la PSP real no puede empezar a mitad
       del archivo (log.txt de la consola: siempre cuadro=80671402), asi que esa cancion va
       por software (mpg123); las siguientes vuelven al Media Engine */
    if (d == &dec_mp3 && start > 0) d = &dec_mp3sw;
    set_cpu(d->cpu_mhz);
    dec_len = dec_bits = dec_src_rate = dec_len_est = 0;
    if (d->open(tracks[i], &rate, &ch, &kbps) < 0) {
        if (d == &dec_mp3sw && start > 0) { d = &dec_mp3; start = 0; logmsg("mp3: mpg123 no abre; Media Engine desde el inicio"); }
        else if (d == &dec_mp3) d = &dec_mp3sw;   /* el Media Engine no lo acepta: por software */
        else { bib_check_missing(i); return 1; }
        set_cpu(d->cpu_mhz);
        dec_len = dec_bits = dec_src_rate = dec_len_est = 0;
        if (d->open(tracks[i], &rate, &ch, &kbps) < 0) { bib_check_missing(i); return 1; }
    }
    int result = 1, cur = 0, mhz = d->cpu_mhz;
    long played = 0;
    const char *fin = "fin del archivo";
    int fin_n = 0;
    {
        const char *b = strrchr(tracks[i], '/');
        logmsg("pista %d: %s (%s%s, %d Hz, %d kbps, %d s) desde %d s%s", i, b ? b + 1 : tracks[i], d->name,
               d == &dec_mp3sw ? " por software" : "", rate, kbps, dec_len, start, start_paused ? " en pausa" : "");
    }
    dsp_reset();
#ifdef PERF
    unsigned last_out = 0;   /* por cancion: el hueco entre pistas no cuenta como retraso */
#endif
    if (sceAudioSRCChReserve(BLOCK, rate, 2) >= 0) {
        g_rate = rate; g_chans = ch; g_kbps = kbps; g_fmt = d->name; g_sw = (d == &dec_mp3sw);
        g_len = dec_len; g_bits = dec_bits; g_srate = dec_src_rate;
        QLOCK(); g_cur = i; g_pos = 0; QUNLOCK();
        /* continuar donde se quedo */
        if (start > 0 && d->seek && (dec_len <= 0 || dec_len_est || start < dec_len - 1)) {
            g_pos = start;   /* mientras salta, la pantalla ya muestra el segundo */
            unsigned t0 = sceKernelGetSystemTimeLow();
            g_fase_audio = "saltar al segundo guardado";
            int sk = d->seek(start);   /* -2: volvio al inicio */
            if (d == &dec_mp3sw)
                logmsg("mp3: continuar por software a %d s: %s en %u ms (duracion %d s%s)", start, sk == 0 ? "ok" : "fallo, desde el inicio",
                       (sceKernelGetSystemTimeLow() - t0) / 1000, dec_len, dec_len_est ? ", estimada" : "");
            if (sk == 0) played = (long)start * rate;
            else g_pos = 0;
        }
        if (start_paused) g_paused = 1;
        fin = "salida de la app";
        unsigned au_last = 0;   /* hora de la ultima salida de audio */
        while (g_running) {
            g_latido_audio++;
            if (g_req >= 0 || g_stop) { result = 0; fin = g_stop ? "detenida" : "otra cancion pedida"; break; }
            /* salvaguarda: si el decodificador no avisa del final, no sonar en silencio sin fin */
            if (dec_len > 0 && !dec_len_est && played / rate > dec_len + dec_len / 2 + 10) { fin = "salvaguarda de duracion"; break; }
            /* duracion estimada (MP3 de tasa variable sin Xing): si se pasa, la barra crece con lo sonado */
            if (dec_len_est && played / rate >= g_len) g_len = played / rate + 1;
            if (g_paused || g_susp) { g_fase_audio = g_susp ? "suspension" : "pausa"; au_last = 0; sceKernelDelayThread(20000); continue; }
#ifdef PERF
            unsigned t0 = sceKernelGetSystemTimeLow();
#endif
            /* con HOLD y MP3 por el Media Engine basta una CPU mas lenta (ahorra bateria) */
            int want = (g_hold && d == &dec_mp3) ? (dsp_busy() ? 166 : 133) : d->cpu_mhz;   /* con EQ o refuerzo, margen */
            if (want != mhz) { set_cpu(want); mhz = want; }
            g_fase_audio = "decodificar";
            unsigned au_t0 = sceKernelGetSystemTimeLow();
            int n = d->read(outbuf[cur], BLOCK);
            g_fase_audio = "ecualizador";
            if (n > 0) dsp_process(outbuf[cur], n, rate, !g_hold);   /* ecualizador y vumetro */
            {
                unsigned au_t1 = sceKernelGetSystemTimeLow(), au_d = au_t1 - au_t0;
                g_au_sum += au_d; g_au_n++; if (au_d > g_au_max) g_au_max = au_d;
                if (au_last && au_t1 - au_last > (unsigned)(2 * BLOCK * 1000000 / rate)) g_au_late++;
            }
#ifdef PERF
            unsigned t1 = sceKernelGetSystemTimeLow();
            if (t1 - t0 > p_dec_max) p_dec_max = t1 - t0;
            if (last_out && t1 - last_out > p_gap_max) p_gap_max = t1 - last_out;
            if (last_out && t1 - last_out > (unsigned)(2 * BLOCK * 1000000 / rate)) p_late++;
            p_blocks++;
#endif
            if (n <= 0) { if (g_susp) continue; fin = "fin del archivo"; if (n < 0) { fin = "error del decodificador"; fin_n = n; } break; }   /* el archivo dejo de valer al dormir */
            if (n < BLOCK) memset(outbuf[cur] + 2 * n, 0, (BLOCK - n) * 4);
            g_fase_audio = "salida de audio";
            sceAudioSRCOutputBlocking(g_vol, outbuf[cur]);
            au_last = sceKernelGetSystemTimeLow();
#ifdef PERF
            last_out = sceKernelGetSystemTimeLow();
#endif
            cur ^= 1;
            played += n;
            g_pos = played / rate;
            if (n < BLOCK) { fin = "fin del archivo"; break; }
        }
        g_fase_audio = "liberar canal";
        while (sceAudioSRCChRelease() < 0) sceKernelDelayThread(1000);
        logmsg("pista %d: termina a %d s de %d (%s%s%s)", i, g_pos, dec_len, fin,
               (dec_len > 0 && !dec_len_est && g_pos + 3 < dec_len && !strcmp(fin, "fin del archivo")) ? ", antes de tiempo" : "",
               fin_n ? ", ver codigo" : "");
        if (fin_n) logmsg("pista %d: codigo del decodificador 0x%08X", i, fin_n);
    } else logmsg("pista %d: no se pudo reservar el canal de audio", i);
    g_sw = 0;
    g_fase_audio = "cerrar archivo";
    d->close();
    g_fase_audio = "espera";
    if (mhz != 222) set_cpu(222);   /* si se bajo por HOLD, volver a la normal */
    return result;
}
/* ---------- cola (llamar con g_qlock tomado) ---------- */
/* baraja la cola (Fisher-Yates) dejando 'first' al principio */
static void q_shuffle(int first) {
    int n = g_qlen;
    for (int i = 0; i < n; i++) g_queue[i] = g_qorig[i];
    for (int i = 0; i < n; i++) if (g_queue[i] == first) { g_queue[i] = g_queue[0]; g_queue[0] = first; break; }
    for (int i = n - 1; i > 1; i--) { int j = 1 + rand() % i; int t = g_queue[i]; g_queue[i] = g_queue[j]; g_queue[j] = t; }
    g_qpos = 0;
}
/* vuelve al orden de la lista, manteniendo la cancion actual */
static void q_unshuffle(int cur) {
    int n = g_qlen;
    g_qpos = 0;
    for (int i = 0; i < n; i++) { g_queue[i] = g_qorig[i]; if (g_qorig[i] == cur) g_qpos = i; }
}
/* nueva cola con la lista 'list'; empieza en list[start] */
static void q_set(const int *list, int n, int start) {
    for (int i = 0; i < n; i++) g_qorig[i] = list[i];
    g_qlen = n;
    if (g_shuffle) q_shuffle(list[start]);
    else { for (int i = 0; i < n; i++) g_queue[i] = list[i]; g_qpos = start; }
}
/* avanza en la cola (dir +1 / -1). wrap: al pasar del final vuelve al principio
 * (botones L/R); si no, devuelve -1 en el final (fin de la lista). */
static int q_step(int dir, int wrap) {
    int n = g_qlen;
    if (n <= 0) return -1;
    int p = g_qpos + dir;
    if (p < 0 || p >= n) {
        if (!wrap) return -1;
        if (g_shuffle && p >= n) q_shuffle(g_queue[n - 1]), p = 1 % n;   /* nueva vuelta barajada */
        else p = (p + n) % n;
    }
    g_qpos = p;
    return g_queue[p];
}
static int audio_thread(SceSize a, void *p) {
    while (g_running) {
        g_latido_audio++;
        QLOCK();
        int r = g_req, rpos = g_req_pos, rpau = g_req_paused;
        if (r >= 0) { g_req = -1; g_paused = 0; g_req_pos = g_req_paused = 0; }
        QUNLOCK();
        if (r >= 0) {
            int fin = play_track(r, rpos, rpau);
            QLOCK();
            if (fin && g_running && g_req < 0 && !g_stop && !g_susp) {
                int nx = q_step(+1, 0);
                if (nx >= 0) g_req = nx;
                else g_qpos = 0;          /* fin de la lista: se para; X la empieza otra vez */
            }
            QUNLOCK();
        } else sceKernelDelayThread(20000);
        QLOCK();
        if (g_stop) { g_stop = 0; g_req = -1; }
        if (g_req < 0) g_cur = -1;
        QUNLOCK();
    }
    return 0;
}

/* vigia: si un hilo deja de avanzar 5 s, lo anota (una vez por cuelgue) */
static int vigia_thread(SceSize a, void *p) {
    unsigned lu = g_latido_ui, la = g_latido_audio;
    int su = 0, sa = 0, au = 0, aa = 0;
    while (g_running) {
        sceKernelDelayThread(1000000);
        if (g_susp || g_woke) { lu = g_latido_ui; la = g_latido_audio; su = sa = 0; continue; }
        if (g_latido_ui != lu) { lu = g_latido_ui; su = 0; if (au) { logmsg("vigia: el bucle principal volvio a avanzar"); au = 0; } }
        else if (++su == 5) {
            logmsg("vigia: el bucle principal no avanza hace 5 s (fase: %s; audio: %s, cancion %d en %d s)",
                   g_fase_ui, g_fase_audio, g_cur, g_pos);
            au = 1;
        }
        if (g_latido_audio != la) { la = g_latido_audio; sa = 0; if (aa) { logmsg("vigia: el audio volvio a avanzar"); aa = 0; } }
        else if (++sa == 5) {
            logmsg("vigia: el audio no avanza hace 5 s (fase: %s, cancion %d en %d s; pantalla: %s)",
                   g_fase_audio, g_cur, g_pos, g_fase_ui);
            aa = 1;
        }
    }
    return 0;
}

/* cola = las canciones de la carpeta de t (sin subcarpetas); *qp = lugar de t en ella */
static int folder_queue(int t, int *qtmp, int *qp) {
    const char *sl = strrchr(tracks[t], '/');
    int dl = sl ? (int)(sl - tracks[t]) : 0, q = 0;
    *qp = 0;
    for (int i = 0; i < ntracks; i++)
        if (!strncmp(tracks[i], tracks[t], dl) && tracks[i][dl] == '/' && !strchr(tracks[i] + dl + 1, '/')) {
            if (i == t) *qp = q;
            qtmp[q++] = i;
        }
    return q;
}
/* numero de la cancion con esa ruta en la lista nueva (ordenada con cmp), o -1 */
static int find_track(const char *path) {
    int lo = 0, hi = ntracks - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2, c = strcasecmp(path, tracks[mid]);
        if (c == 0) {   /* puede haber rutas que solo cambian en mayusculas: mirar las vecinas */
            for (int i = mid; i >= 0 && !strcasecmp(path, tracks[i]); i--) if (!strcmp(path, tracks[i])) return i;
            for (int i = mid + 1; i < ntracks && !strcasecmp(path, tracks[i]); i++) if (!strcmp(path, tracks[i])) return i;
            return -1;
        }
        if (c < 0) hi = mid - 1; else lo = mid + 1;
    }
    return -1;
}
/* "Actualizar" del menu de la biblioteca: buscar de nuevo sin cerrar la app.
 * Con la lista nueva cambian los numeros de las canciones, asi que primero se para
 * el audio; al terminar, si la cancion que sonaba sigue ahi, continua en el mismo
 * segundo (su carpeta es la cola, como al abrir la app). Devuelve 0 si se actualizo. */
static int refresh_library(int *qtmp) {
    g_fase_ui = "actualizar biblioteca";
    char path[PATH_LEN] = "";
    int sec = 0, was_paused = g_paused;
    QLOCK();
    if (g_cur >= 0) { snprintf(path, sizeof path, "%s", tracks[g_cur]); sec = g_pos; }
    g_req = -1; g_stop = 1;
    QUNLOCK();
    ui_message("Actualizando la biblioteca…", ""); SDL_RenderPresent(g_ren);
    for (int w = 0; w < 300 && (g_stop || g_cur >= 0); w++) sceKernelDelayThread(10000);
    if (g_stop || g_cur >= 0) { logmsg("actualizar: el audio no se detuvo, no se toca la lista"); return -1; }
    /* la cola se guarda por rutas (en el orden de la lista) para rehacerla con los numeros nuevos */
    QLOCK();
    int qn = g_qlen;
    char (*qpaths)[PATH_LEN] = qn > 0 ? malloc((size_t)qn * PATH_LEN) : NULL;
    if (qpaths) for (int i = 0; i < qn; i++) memcpy(qpaths[i], tracks[g_qorig[i]], PATH_LEN);
    QUNLOCK();
    search_tracks("Actualizar del menu");
    if (lib_init(tracks, ntracks) < 0) fatal("Sin memoria para la biblioteca", NULL);
    int t = path[0] ? find_track(path) : -1, q = 0, qp = 0;
    if (qpaths) {   /* misma cola, sin las canciones que ya no estan */
        for (int i = 0; i < qn; i++) {
            int k = find_track(qpaths[i]);
            if (k < 0) continue;
            if (k == t) qp = q;
            qtmp[q++] = k;
        }
        free(qpaths);
    } else if (qn > 0 && t >= 0) q = folder_queue(t, qtmp, &qp);   /* sin memoria: su carpeta */
    if (t >= 0 && q == 0) q = folder_queue(t, qtmp, &qp);
    if (q == 0) { for (int i = 0; i < ntracks; i++) qtmp[i] = i; q = ntracks; qp = 0; }
    QLOCK();
    q_set(qtmp, q, qp);
    if (t >= 0) { g_req_pos = sec; g_req_paused = was_paused; g_req = t; }
    QUNLOCK();
    logmsg("actualizar: cola de %d canciones (antes %d)", q, qn);
    if (path[0]) logmsg(t >= 0 ? "actualizar: sigue %s en %d s" : "actualizar: ya no esta %s", path, sec);
    return 0;
}

int main(int argc, char *argv[]) {
    int t = sceKernelCreateThread("cb", cb_thread, 0x11, 0xFA0, 0, 0);
    if (t >= 0) sceKernelStartThread(t, 0, 0);
    sceCtrlSetSamplingCycle(0);
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_DIGITAL);
    set_cpu(222);

    /* carpeta de la app (para las fuentes) */
    char appdir[PATH_LEN] = "ms0:/PSP/GAME/MusicaPSP";
    if (argc > 0 && argv[0] && strchr(argv[0], '/')) {
        snprintf(appdir, sizeof appdir, "%s", argv[0]);
        *strrchr(appdir, '/') = 0;
    }

    snprintf(g_logpath, sizeof g_logpath, "%s/log.txt", appdir);
    snprintf(g_cfgpath, sizeof g_cfgpath, "%s/ajustes.txt", appdir);
    load_settings();
    {   /* el registro anterior queda en log_anterior.txt (si la app se cayo, ahi esta lo que paso) */
        char prev[320];
        snprintf(prev, sizeof prev, "%s/log_anterior.txt", appdir);
        sceIoRemove(prev);
        if (sceIoRename(g_logpath, prev) < 0) sceIoRemove(g_logpath);
    }
    g_logsema = sceKernelCreateSema("log", 0, 1, 1, NULL);
    logmsg("Musica PSP v" APP_VERSION " - argv[0]=%s", argc > 0 && argv[0] ? argv[0] : "(nada)");
    {
        ScePspDateTime tm;
        if (sceRtcGetCurrentClockLocalTime(&tm) >= 0)
            logmsg("hora de la consola: %04d-%02d-%02d %02d:%02d:%02d", tm.year, tm.month, tm.day, tm.hour, tm.minute, tm.second);
    }
    luz_cargar(appdir);
    logmsg("carpeta=%s memoria libre=%d KB", appdir, (int)(sceKernelTotalFreeMemSize() / 1024));

    SDL_SetMainReady();
    if (SDL_Init(SDL_INIT_VIDEO) < 0) fatal("SDL_Init fallo:", SDL_GetError());
    logmsg("SDL_Init ok");
    SDL_Window *win = SDL_CreateWindow("Musica PSP", 0, 0, 480, 272, 0);
    if (!win) fatal("No se pudo crear la ventana:", SDL_GetError());
    logmsg("ventana ok");
    SDL_Renderer *ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!ren) { logmsg("renderer con vsync fallo: %s", SDL_GetError()); ren = SDL_CreateRenderer(win, -1, 0); }
    if (!ren) fatal("No se pudo crear el renderizador:", SDL_GetError());
    logmsg("renderer ok");
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
    int ue = ui_init(ren, appdir);
    if (ue < 0) {
        char b[200];
        snprintf(b, sizeof b, "codigo %d, %s (fuentes en %s/fonts)", ue, SDL_GetError(), appdir);
        SDL_Quit();
        fatal("No se pudieron cargar las fuentes:", b);
    }
    logmsg("fuentes ok");

    g_ren = ren;
    ui_message("Abriendo la biblioteca…", ""); SDL_RenderPresent(ren);
    tracks = malloc(MAX_TRACKS * PATH_LEN);
    if (!tracks) fatal("Sin memoria para la lista de canciones", NULL);
    snprintf(g_bibpath, sizeof g_bibpath, "%s/biblioteca.txt", appdir);
    {
        unsigned t0 = sceKernelGetSystemTimeLow();
        SceCtrlData p0;
        sceCtrlPeekBufferPositive(&p0, 1);
        int forzar = (p0.Buttons & PSP_CTRL_RTRIGGER) != 0;   /* R al abrir: buscar de nuevo */
        int n = forzar ? -1 : bib_load();
        if (n >= 0) {
            ntracks = n;
            logmsg("biblioteca guardada: %d canciones (lectura %u ms)", n, (sceKernelGetSystemTimeLow() - t0) / 1000);
        } else search_tracks(forzar ? "R al abrir" : "no hay lista guardada o no vale");
    }
    if (lib_init(tracks, ntracks) < 0) fatal("Sin memoria para la biblioteca", NULL);
    /* del tamano maximo: con "Actualizar" la lista puede crecer */
    g_queue = malloc(MAX_TRACKS * sizeof(int));
    g_qorig = malloc(MAX_TRACKS * sizeof(int));
    int *qtmp = malloc(MAX_TRACKS * sizeof(int));
    LibItem *items = malloc(MAX_TRACKS * sizeof(LibItem));
    if (!g_queue || !g_qorig || !qtmp || !items) fatal("Sin memoria para la biblioteca", NULL);
    g_qlock = sceKernelCreateSema("cola", 0, 1, 1, NULL);
    if (g_qlock < 0) fatal("No se pudo crear el semaforo de la cola", NULL);
    srand(sceKernelGetSystemTimeLow());
    for (int i = 0; i < ntracks; i++) qtmp[i] = i;
    q_set(qtmp, ntracks, 0);
    /* continuar donde se quedo: la cola es su carpeta, y empieza en pausa */
    int resume = -1;
    for (int i = 0; cfg_track[0] && i < ntracks; i++) if (!strcmp(tracks[i], cfg_track)) { resume = i; break; }
    if (resume >= 0) {
        int qp, q = folder_queue(resume, qtmp, &qp);
        q_set(qtmp, q, qp);
        g_req_pos = cfg_sec; g_req_paused = 1; g_req = resume;
        logmsg("continuar: %s en %d s", cfg_track, cfg_sec);
    }

    int err = sceUtilityLoadModule(PSP_MODULE_AV_AVCODEC);
    if (err >= 0 || err == 0x80020139) err = sceUtilityLoadModule(PSP_MODULE_AV_MP3);
    if (err >= 0 || err == 0x80020139) err = sceMp3InitResource();
    logmsg("modulos MP3: 0x%08X", err);

    SceUID at = sceKernelCreateThread("audio", audio_thread, 0x12, 0x40000, PSP_THREAD_ATTR_USER | PSP_THREAD_ATTR_VFPU, 0);
    sceKernelStartThread(at, 0, 0);
    logmsg("hilo de audio 0x%08X, entrando al bucle principal", at);
    SceUID vt = sceKernelCreateThread("vigia", vigia_thread, 0x11, 0x8000, PSP_THREAD_ATTR_USER, 0);
    if (vt >= 0) sceKernelStartThread(vt, 0, 0);
    logmsg("hilo vigia 0x%08X", vt);

    UiState st;
    memset(&st, 0, sizeof st);
    st.tracks = tracks; st.ntracks = ntracks; st.cur = -1;
    st.screen = resume >= 0 ? SCREEN_PLAYING : SCREEN_LIBRARY; st.style = cfg_style;
    st.eq_preset = cfg_preset;
    preset_gains(cfg_preset, st.eq_db);
    dsp_set_eq(st.eq_db);
    st.boost = cfg_boost;
    dsp_set_boost(cfg_boost);
    unsigned t_woke = 0;
    int susp_ticks = 0, susp_saved = 0;
    int dirty = 0, was_hold = 0;   /* dirty: fotogramas hasta guardar los ajustes */
    int sv_cur = -2, sv_pos = -100, sv_wait = 0;   /* ultima cancion/segundo guardados */
    LibPos pos;
    memset(&pos, 0, sizeof pos);
    char crumb[300];
    int nitems = lib_build(&pos, items, MAX_TRACKS, crumb, sizeof crumb);
    int menu_focus = 0, menu_sel = 0;   /* menu_sel: fila del menu (0..VIEW_COUNT-1 vistas, MENU_REFRESH) */
    int back_sel[16], back_top[16], depth = 0;   /* para volver con O al mismo sitio */
    unsigned old = 0, frame = 0;
    int hold = 0;
    SceCtrlData pad;
    unsigned fr_sum = 0, fr_max = 0, fr_n = 0;   /* tiempo de dibujo (para la linea de estado) */
    SceInt64 t_app = sceKernelGetSystemTimeWide(), t_est = t_app;
    int n_est = 0;
    while (g_running) {
        g_latido_ui++;
        g_fase_ui = "botones";
        {   /* linea de estado: cada 30 s los primeros 10 min, despues cada 2 min */
            SceInt64 tn = sceKernelGetSystemTimeWide();
            if (tn - t_est >= (n_est < 20 ? 30000000LL : 120000000LL)) {
                t_est = tn; n_est++;
                int secs = (int)((tn - t_app) / 1000000LL);
                unsigned an = g_au_n, as = g_au_sum, am = g_au_max, al = g_au_late;
                g_au_sum = g_au_max = g_au_n = g_au_late = 0;
                struct mallinfo mi = mallinfo();
                logmsg("estado %d:%02d: cancion %d en %d s%s%s, %s%s, estilo %d, pantalla %d, dibujo media %u us max %u us, "
                       "audio media %u us max %u us de %u us, tardios %u, monton usado %d KB, libre %d KB (bloque %d KB), pila audio libre %d KB, cpu %d MHz, bateria %d%%",
                       secs / 60, secs % 60, g_cur, g_pos, g_paused ? " (pausa)" : "", g_hold ? " (HOLD)" : "",
                       (const char *)g_fmt, g_sw ? " por software" : "", st.style, st.screen, fr_n ? fr_sum / fr_n : 0, fr_max,
                       an ? as / an : 0, am, g_rate > 0 ? (unsigned)(BLOCK * 1000000LL / g_rate) : 0, al,
                       (int)(mi.uordblks / 1024), (int)(sceKernelTotalFreeMemSize() / 1024), (int)(sceKernelMaxFreeMemSize() / 1024),
                       (int)(sceKernelGetThreadStackFreeSize(at) / 1024), scePowerGetCpuClockFrequency(),
                       scePowerIsBatteryExist() ? scePowerGetBatteryLifePercent() : -1);
                fr_sum = fr_max = fr_n = 0;
            }
        }
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) if (ev.type == SDL_QUIT) g_running = 0;
        sceCtrlPeekBufferPositive(&pad, 1);
        unsigned now = pad.Buttons, pr = now & ~old;
        /* al despertar de la suspension: esperar a la Memory Stick y volver a abrir la cancion */
        if (g_susp && !susp_saved) {   /* va a dormir: guardar donde iba, si el bucle alcanza a correr */
            susp_saved = 1;
            if (g_wake_track >= 0) { snprintf(cfg_track, sizeof cfg_track, "%s", tracks[g_wake_track]); cfg_sec = g_wake_pos; save_settings(); }
        }
        /* respaldo: si el aviso de despertar se perdio, el bucle sigue corriendo con g_susp
           puesto (mientras duerme no corre); tras ~5 s se trata como despertar */
        if (g_susp && !g_woke) { susp_ticks += g_hold ? 6 : 1; if (susp_ticks > 300) { g_woke = 1; logmsg("despertar sin aviso (respaldo)"); } }
        if (g_woke) {
            if (!t_woke) {
                t_woke = sceKernelGetSystemTimeLow() | 1;
                if (g_luz) { g_luz_off = 1; g_luz_resync = 1; }   /* no se sabe como dejo la luz el sistema */
                logmsg("despertar: avisos 0x%08X, cancion %d en %d s", g_pwr_flags, g_wake_track, g_wake_pos);
            } else if (sceKernelGetSystemTimeLow() - t_woke > 1500000) {
                QLOCK();
                /* si mientras tanto se pidio otra cancion (L/R, X), se respeta */
                if (g_wake_track >= 0 && g_req < 0 && (g_cur < 0 || g_cur == g_wake_track)) {
                    g_req_pos = g_wake_pos; g_req_paused = g_wake_paused; g_req = g_wake_track;
                }
                g_susp = 0; g_woke = 0; g_pwr_flags = 0; g_wake_track = -1;
                QUNLOCK();
                t_woke = 0; susp_ticks = 0; susp_saved = 0;
            }
        }
        /* HOLD: no se dibuja nada y se apaga la luz; la musica sigue y la CPU baja si se puede */
        g_hold = (now & PSP_CTRL_HOLD) != 0;
        if (g_hold) {
            g_fase_ui = "HOLD";
            if (!was_hold) logmsg("HOLD activado (cancion %d en %d s)", g_cur, g_pos);
            if (!was_hold || (g_luz_resync && !g_woke)) {
                if (!was_hold) { ui_message("Pantalla en reposo", "HOLD activado: la música sigue sonando"); SDL_RenderPresent(ren); }
                if (g_luz_resync) { g_luz_off = 0; g_luz_resync = 0; }   /* tras despertar: volver a apagar */
                luz(0);
            }
            if (!was_hold) {
                was_hold = 1;
                if (g_cur >= 0) { snprintf(cfg_track, sizeof cfg_track, "%s", tracks[g_cur]); cfg_sec = sv_pos = g_pos; sv_cur = g_cur; save_settings(); }
            }
            /* en el bolsillo: guardar al cambiar de pista y, como mucho, cada 2 min */
            if (g_cur >= 0 && (g_cur != sv_cur || g_pos - sv_pos >= 120)) {
                sv_cur = g_cur; sv_pos = g_pos;
                snprintf(cfg_track, sizeof cfg_track, "%s", tracks[g_cur]); cfg_sec = g_pos;
                save_settings();
            }
            old = now;
            sceKernelDelayThread(100000);
            continue;
        }
        if (was_hold) logmsg("HOLD desactivado (cancion %d en %d s)", g_cur, g_pos);
        if (was_hold || g_luz_resync) { g_luz_resync = 0; luz(1); }
        was_hold = 0;
        const unsigned rep = PSP_CTRL_UP | PSP_CTRL_DOWN;
        if (now & rep) { if (++hold > 20 && hold % 4 == 0) pr |= now & rep; } else hold = 0;
        old = now;

        if (pr & PSP_CTRL_START) { st.screen = st.screen == SCREEN_LIBRARY ? SCREEN_PLAYING : SCREEN_LIBRARY; st.eq_open = 0; }
        if (pr & PSP_CTRL_SQUARE) g_stop = 1;
        if ((pr & PSP_CTRL_TRIANGLE) && !st.eq_open) {
            QLOCK();
            int cur = g_qlen > 0 ? g_queue[g_qpos] : -1;
            g_shuffle = !g_shuffle;
            if (g_qlen > 0) { if (g_shuffle) q_shuffle(cur); else q_unshuffle(cur); }
            QUNLOCK();
        }
        /* SELECT: pausa desde la biblioteca (en "Ahora suena" cambia el estilo) */
        if (st.screen == SCREEN_LIBRARY && (pr & PSP_CTRL_SELECT) && g_cur >= 0) g_paused = !g_paused;

        if (st.screen == SCREEN_LIBRARY) {
            int rebuild = 0;
            if (menu_focus) {
                if (pr & (PSP_CTRL_UP | PSP_CTRL_DOWN)) {
                    menu_sel = (menu_sel + (pr & PSP_CTRL_UP ? MENU_ROWS - 1 : 1)) % MENU_ROWS;
                    if (menu_sel < VIEW_COUNT) {   /* en "Actualizar" se sigue viendo la ultima vista */
                        pos.view = menu_sel;
                        pos.level = 0; pos.key[0] = pos.key2[0] = 0; depth = 0;
                        st.sel = st.top = 0; rebuild = 1;
                    }
                }
                if (menu_sel == MENU_REFRESH && (pr & PSP_CTRL_CROSS)) {
                    if (refresh_library(qtmp) == 0) {
                        st.ntracks = ntracks;
                        sv_cur = -1; sv_pos = -100; sv_wait = 0;   /* sin guardar ajustes hasta que vuelva a sonar */
                        pos.level = 0; pos.key[0] = pos.key2[0] = 0; depth = 0;
                        st.sel = st.top = 0; rebuild = 1;
                    }
                    sceCtrlPeekBufferPositive(&pad, 1); old = pad.Buttons;   /* lo pulsado mientras buscaba no cuenta */
                } else if ((pr & (PSP_CTRL_RIGHT | PSP_CTRL_CROSS)) && nitems > 0) { menu_focus = 0; menu_sel = pos.view; }
            } else {
                if (nitems > 0) {
                    if (pr & PSP_CTRL_UP) st.sel = (st.sel + nitems - 1) % nitems;
                    if (pr & PSP_CTRL_DOWN) st.sel = (st.sel + 1) % nitems;
                    if (pr & PSP_CTRL_LTRIGGER) st.sel = st.sel > LIB_ROWS ? st.sel - LIB_ROWS : 0;
                    if (pr & PSP_CTRL_RTRIGGER) st.sel = st.sel + LIB_ROWS < nitems ? st.sel + LIB_ROWS : nitems - 1;
                }
                if (pr & PSP_CTRL_LEFT) { menu_focus = 1; menu_sel = pos.view; }
                if ((pr & PSP_CTRL_CROSS) && nitems > 0) {
                    LibItem *it = &items[st.sel];
                    if (it->type == IT_TRACK) {
                        /* la cola son las canciones de esta lista */
                        int q = 0, qp = 0;
                        for (int i = 0; i < nitems && q < ntracks; i++)
                            if (items[i].type == IT_TRACK) { if (i == st.sel) qp = q; qtmp[q++] = items[i].track; }
                        QLOCK();
                        q_set(qtmp, q, qp);
                        g_req = it->track;
                        QUNLOCK();
                        st.screen = SCREEN_PLAYING;
                    } else if (depth < 16) {
                        back_sel[depth] = st.sel; back_top[depth] = st.top; depth++;
                        if (it->type == IT_FOLDER) {
                            char k[256];
                            if (lib_folder_key(&pos, it->track, k, sizeof k) == 0) snprintf(pos.key, sizeof pos.key, "%s", k);
                        } else {
                            pos.level = 1;
                            snprintf(pos.key, sizeof pos.key, "%s", it->type == IT_ARTIST ? lib_artist(it->track) : lib_album(it->track));
                            snprintf(pos.key2, sizeof pos.key2, "%s", lib_artist(it->track));
                        }
                        st.sel = st.top = 0; rebuild = 1;
                    }
                }
                if (pr & PSP_CTRL_CIRCLE) {
                    if (depth > 0) {
                        depth--;
                        if (pos.view == VIEW_FOLDERS) { char *sl = strrchr(pos.key, '/'); if (sl) *sl = 0; else pos.key[0] = 0; }
                        else { pos.level = 0; pos.key[0] = pos.key2[0] = 0; }
                        rebuild = 1;
                        nitems = lib_build(&pos, items, MAX_TRACKS, crumb, sizeof crumb);
                        st.sel = back_sel[depth] < nitems ? back_sel[depth] : 0; st.top = back_top[depth];
                        rebuild = 0;
                    } else { menu_focus = 1; menu_sel = pos.view; }
                }
            }
            if (rebuild) nitems = lib_build(&pos, items, MAX_TRACKS, crumb, sizeof crumb);
            if (st.sel >= nitems) st.sel = nitems > 0 ? nitems - 1 : 0;
            if (st.sel < st.top) st.top = st.sel;
            if (st.sel >= st.top + LIB_ROWS) st.top = st.sel - LIB_ROWS + 1;
            if (st.top > st.sel) st.top = st.sel;
        } else if (st.eq_open) {
            /* panel del ecualizador */
            int changed = 0;
            if (pr & PSP_CTRL_LEFT) st.eq_band = (st.eq_band + EQ_BANDS) % (EQ_BANDS + 1);
            if (pr & PSP_CTRL_RIGHT) st.eq_band = (st.eq_band + 1) % (EQ_BANDS + 1);
            if ((pr & (PSP_CTRL_UP | PSP_CTRL_DOWN)) && st.eq_band == EQ_BANDS) {   /* refuerzo de volumen */
                int v = st.boost + (pr & PSP_CTRL_UP ? 1 : -1);
                if (v >= 0 && v <= BOOST_MAX_DB) { st.boost = cfg_boost = v; dsp_set_boost(v); dirty = 90; }
            } else if (pr & (PSP_CTRL_UP | PSP_CTRL_DOWN)) {
                int v = st.eq_db[st.eq_band] + (pr & PSP_CTRL_UP ? 1 : -1);
                if (v >= -EQ_MAX_DB && v <= EQ_MAX_DB) {
                    st.eq_db[st.eq_band] = v;
                    for (int i = 0; i < EQ_BANDS; i++) cfg_personal[i] = st.eq_db[i];
                    st.eq_preset = eq_npresets - 1;
                    changed = 1;
                }
            }
            if (pr & (PSP_CTRL_LTRIGGER | PSP_CTRL_RTRIGGER)) {
                st.eq_preset = (st.eq_preset + (pr & PSP_CTRL_RTRIGGER ? 1 : eq_npresets - 1)) % eq_npresets;
                preset_gains(st.eq_preset, st.eq_db);
                changed = 1;
            }
            if (changed) { dsp_set_eq(st.eq_db); cfg_preset = st.eq_preset; dirty = 90; }
            if (pr & (PSP_CTRL_CIRCLE | PSP_CTRL_SELECT | PSP_CTRL_CROSS)) st.eq_open = 0;
        } else {
            if (pr & PSP_CTRL_SELECT) { st.eq_open = 1; st.eq_band = 0; }
            if (pr & PSP_CTRL_CIRCLE && g_cur >= 0) g_paused = !g_paused;
            if (pr & (PSP_CTRL_CROSS | PSP_CTRL_RTRIGGER | PSP_CTRL_LTRIGGER)) {
                QLOCK();
                if (pr & PSP_CTRL_CROSS && g_cur < 0 && g_qlen > 0) g_req = g_queue[g_qpos];
                if (pr & PSP_CTRL_RTRIGGER && g_cur >= 0) g_req = q_step(+1, 1);
                if (pr & PSP_CTRL_LTRIGGER && g_cur >= 0) g_req = q_step(-1, 1);
                QUNLOCK();
            }
            if (pr & (PSP_CTRL_UP | PSP_CTRL_DOWN)) {
                st.style = (st.style + (pr & PSP_CTRL_DOWN ? 1 : STYLE_COUNT - 1)) % STYLE_COUNT;
                cfg_style = st.style; dirty = 90;
            }
        }
        st.items = items; st.nitems = nitems; st.view = pos.view; st.menu_focus = menu_focus; st.menu_sel = menu_sel; st.crumb = crumb;
        st.qpos = g_qpos; st.qlen = g_qlen;

        st.cur = g_cur; st.paused = g_paused; st.shuffle = g_shuffle;
        for (int c = 0; c < 2; c++) { st.vu_rms[c] = dsp_rms[c]; st.vu_peak[c] = dsp_peak[c]; }
        if (dirty > 0 && --dirty == 0) save_settings();
        /* recordar la cancion y el segundo: al cambiar de pista, cada 60 s y 2 s despues de pausar */
        if (g_cur >= 0) {
            int now_save = g_cur != sv_cur || g_pos - sv_pos >= 60;
            if (!now_save && g_pos != sv_pos && (g_pos < sv_pos || g_paused)) {
                if (sv_wait == 0) sv_wait = 120;
                else if (--sv_wait == 0) now_save = 1;
            }
            if (now_save) {
                sv_cur = g_cur; sv_pos = g_pos; sv_wait = 0;
                snprintf(cfg_track, sizeof cfg_track, "%s", tracks[g_cur]); cfg_sec = g_pos;
                save_settings();
            }
        } else if (sv_cur >= 0) {   /* parada o fin de la lista: no hay nada que continuar */
            sv_cur = -1; sv_pos = -100; sv_wait = 0;
            cfg_track[0] = 0; cfg_sec = 0;
            save_settings();
        }
        st.pos = g_pos; st.len = g_len; st.fmt = (const char *)g_fmt;
        st.kbps = g_kbps; st.rate = g_rate; st.src_rate = g_srate; st.bits = g_bits; st.chans = g_chans;
        if (frame % 120 == 0) st.battery = scePowerIsBatteryExist() ? scePowerGetBatteryLifePercent() : -1;

        /* estilo vidrio a 30 fps: se dibuja un fotograma de cada dos y en el otro solo se
           espera el refresco (los botones se siguen leyendo a 60 Hz). Ahorra CPU y batería. */
        if (st.screen == SCREEN_PLAYING && st.style == STYLE_VIDRIO && (frame & 1)) {
            frame++;
            sceDisplayWaitVblankStart();
            continue;
        }
#ifdef PERF
        static unsigned fsum = 0, fmax = 0, fn = 0, lastsc = 99, lastst = 99;
        unsigned ft0 = sceKernelGetSystemTimeLow();
#endif
        g_fase_ui = "dibujo";
        unsigned fr_t0 = sceKernelGetSystemTimeLow();
        ui_draw(&st, frame++);
        {
            unsigned fd = sceKernelGetSystemTimeLow() - fr_t0;
            fr_sum += fd; fr_n++; if (fd > fr_max) fr_max = fd;
        }
        g_fase_ui = "presentar";
#ifdef PERF
        unsigned fd = sceKernelGetSystemTimeLow() - ft0;
        fsum += fd; if (fd > fmax) fmax = fd; fn++;
        if ((unsigned)st.screen != lastsc || (unsigned)st.style != lastst) {
            if (fn > 30 && lastsc != 99) {
                SceUID lg = sceIoOpen("ms0:/perf.txt", PSP_O_WRONLY | PSP_O_CREAT | PSP_O_APPEND, 0777);
                char b[200];
                int l = snprintf(b, sizeof b, "pantalla=%u estilo=%u dibujo_media=%uus dibujo_max=%uus | audio: decod_max=%uus hueco_max=%uus bloques_tarde=%u de %u\n",
                                 lastsc, lastst, fsum / fn, fmax, p_dec_max, p_gap_max, p_late, p_blocks);
                sceIoWrite(lg, b, l); sceIoClose(lg);
            }
            fsum = fmax = fn = 0; p_dec_max = p_gap_max = p_late = p_blocks = 0;
            lastsc = st.screen; lastst = st.style;
        }
#endif
        SDL_RenderPresent(ren);
#ifdef SHOTS
        switch (frame) {
        case 40: st.sel = 2; break;
        case 60: shot("1biblioteca"); g_req = 3; st.screen = SCREEN_PLAYING; break;
        case 400: shot("2hifi"); st.style = STYLE_CASETE; break;
        case 460: shot("3casete"); st.style = STYLE_VINILO; break;
        case 520: shot("4vinilo"); st.screen = SCREEN_LIBRARY; break;
        case 560: shot("5biblioteca_sonando"); g_running = 0; break;
        }
#endif
    }
    luz(1);
    if (g_cur >= 0) { snprintf(cfg_track, sizeof cfg_track, "%s", tracks[g_cur]); cfg_sec = g_pos; }
    save_settings();
    logmsg("saliendo (HOME)");
    g_stop = 1;
    sceKernelWaitThreadEnd(at, NULL);
    sceMp3TermResource();
    set_cpu(222);
    logmsg("salida normal");
    SDL_Quit();
    sceKernelExitGame();
    return 0;
}
