/* luz.prx - modulo de kernel de Musica PSP: apaga y enciende la retroiluminacion
 * de la pantalla (para el modo HOLD). La app lo carga desde su carpeta; si no
 * carga, la app funciona igual pero sin apagar la pantalla. */
#include <pspkernel.h>
#include <pspsdk.h>
#include <pspdisplay_kernel.h>

PSP_MODULE_INFO("MusicaLuz", 0x1006, 1, 0);
PSP_NO_CREATE_MAIN_THREAD();

static int brillo = -1, brillo_unk = 0;   /* brillo que habia antes de apagar */

/* devuelve el brillo tal como se leyo (-1: la lectura no hizo nada; sirve en log.txt
 * para saber si el firmware resolvio las funciones del driver de pantalla) */
int luz_apagar(void) {
    int k1 = pspSdkSetK1(0);
    static int leido = -1;
    if (brillo < 0) {
        int l = -1, u = 0;
        sceDisplayGetBrightness(&l, &u);
        leido = l;
        brillo = l > 0 && l <= 100 ? l : 72;   /* si no se pudo leer, un brillo medio */
        brillo_unk = u;
    }
    sceDisplaySetBrightness(0, 0);
    pspSdkSetK1(k1);
    return leido;
}
int luz_encender(void) {
    int k1 = pspSdkSetK1(0);
    int b = brillo;
    if (brillo > 0) sceDisplaySetBrightness(brillo, brillo_unk);
    brillo = -1;
    pspSdkSetK1(k1);
    return b;
}
int module_start(SceSize args, void *argp) { return 0; }
int module_stop(SceSize args, void *argp) { luz_encender(); return 0; }
