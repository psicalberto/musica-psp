/* Procesado del audio: ecualizador de 5 bandas y medida para el vumetro.
 * dsp_process corre en el hilo de audio; dsp_set_eq y la lectura del vumetro
 * en el hilo de la interfaz. */
#ifndef DSP_H
#define DSP_H

#define EQ_BANDS 5
#define EQ_MAX_DB 12
extern const int eq_freq[EQ_BANDS];          /* Hz de cada banda */

/* preajustes */
typedef struct { const char *name; signed char db[EQ_BANDS]; } EqPreset;
extern const EqPreset eq_presets[];
extern const int eq_npresets;                /* el ultimo es "Personal" */

/* cambia las ganancias (dB, -12..12); se aplican en el siguiente bloque */
void dsp_set_eq(const int *db);
/* refuerzo de volumen en dB (0..BOOST_MAX_DB): sube todo y el limitador suave evita el recorte */
#define BOOST_MAX_DB 12
void dsp_set_boost(int db);
/* 1 si el ecualizador o el refuerzo estan trabajando (mas CPU) */
int dsp_busy(void);
/* procesa 'frames' cuadros estereo en su sitio; rate = frecuencia del bloque;
 * meter = 0 no mide el vumetro (pantalla en reposo) */
void dsp_process(short *buf, int frames, int rate, int meter);
/* nueva cancion: borra la memoria de los filtros */
void dsp_reset(void);

/* ultimo bloque: nivel RMS y pico por canal (0..32767) */
extern volatile int dsp_rms[2], dsp_peak[2];
/* las ultimas DSP_SCOPE muestras estereo ya procesadas (intercaladas L,R), para el
 * espectro y las ondas del estilo vidrio; dsp_scope_seq sube con cada bloque.
 * Se escribe en el hilo de audio sin cerrojo: un bloque a medias solo se ve un instante. */
#define DSP_SCOPE 1024
extern short dsp_scope[DSP_SCOPE * 2];
extern volatile unsigned dsp_scope_seq;
#endif
