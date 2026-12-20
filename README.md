# Musica PSP

*[Read in English](README.en.md)*

Reproductor de música homebrew para PSP: MP3, OGG Vorbis y FLAC, con biblioteca
por artistas, álbumes y carpetas, ecualizador de 5 bandas, vúmetro y cuatro estilos
de pantalla (Hi-Fi, casete transparente, vinilo y vidrio oscuro).

## Funciones

- **Formatos:** MP3 por el hardware de la PSP (Media Engine), con decodificación
  por software (mpg123) cuando el hardware no lo acepta; OGG Vorbis; FLAC de 16 y
  24 bits, hasta 96 kHz.
- **Biblioteca:** Canciones, Artistas, Álbumes y Carpetas, a partir de las
  carpetas de `ms0:/MUSIC` (`Artista/Álbum/canción`; las etiquetas ID3 todavía
  no se leen). La lista se guarda en `biblioteca.txt` para abrir rápido; para ver
  música nueva, elige **Actualizar** en el menú de la biblioteca, o mantén R al
  abrir la app.
- **Reproducción:** aleatorio sin repeticiones y continuar
  donde se dejó al volver a abrir la app o al despertar la consola.
- **Sonido:** ecualizador de 5 bandas (60 Hz, 250 Hz, 1 kHz, 4 kHz y 12 kHz) con
  preajustes y uno personal, refuerzo de volumen de hasta +12 dB y limitador
  para que no distorsione.
- **Estilos:** ▲ ▼ en "Ahora suena" cambia entre Hi-Fi, casete, vinilo y vidrio
  oscuro (panel a pantalla completa con vúmetro, forma de onda y espectro).
- **Batería:** con el interruptor HOLD la pantalla se apaga y la música sigue
  sonando; con MP3 además baja la velocidad del procesador.

## Controles

| Botón | Biblioteca | Ahora suena |
|---|---|---|
| X | Abrir / reproducir | Reproducir la lista si no suena nada |
| O | Atrás | Pausa / seguir |
| ◄ ► | Cambiar entre menú y lista | |
| ▲ ▼ | Moverse | Cambiar de estilo |
| L / R | Página anterior / siguiente | Canción anterior / siguiente |
| △ | Aleatorio | Aleatorio |
| □ | Parar | Parar |
| SELECT | Pausa | Ecualizador |
| START | Ir a "Ahora suena" | Ir a la biblioteca |

El volumen se maneja con los botones de volumen de la propia PSP.

En el ecualizador: ◄ ► elige la banda, ▲ ▼ cambia el nivel y L / R cambia de
preajuste. Al cambiar un nivel, el ajuste se guarda como "Personal". La última
columna, **Volumen**, sube todo el sonido (útil con audífonos); si aun así se
oye bajo, revisa que AVLS esté desactivado en Ajustes → Ajustes de sonido.

## Modelos compatibles

- **Probado** solo en una PSP Street (E1004) con el firmware personalizado
  ARK-4.
- **Debería funcionar**, sin haberlo probado, en PSP 1000, 2000 y 3000 con
  firmware modificado (ARK-4, PRO o ME).
- También funciona en el emulador [PPSSPP](https://www.ppsspp.org/).

## Instalación en la PSP

1. Descarga el archivo `MusicaPSP-vX.Y.zip` de la última versión en la
   sección **Releases** de este repositorio. El `EBOOT.PBP` compilado no está en
   el código fuente: se publica solo ahí (o puedes compilarlo tú, ver abajo).
2. Conecta la PSP al ordenador en modo USB.
3. Descomprime el zip en la raíz de la Memory Stick. Queda la carpeta
   `PSP/GAME/MusicaPSP` con:
   - `EBOOT.PBP`
   - `luz.prx` (apaga la pantalla con HOLD; sin él la app funciona igual,
     pero la pantalla queda encendida)
   - la carpeta `fonts/` completa
4. Copia tu música en la carpeta `MUSIC` de la raíz de la Memory Stick. Puedes
   organizarla en subcarpetas, por ejemplo `MUSIC/Artista/Álbum/`.
5. Desconecta la PSP y abre **Musica PSP** desde el menú Juego.

```
ms0:/
├── MUSIC/
│   └── Artista/Álbum/01 - Canción.mp3
└── PSP/GAME/MusicaPSP/
    ├── EBOOT.PBP
    ├── luz.prx
    └── fonts/
```

La app guarda sus ajustes (estilo, ecualizador y última canción) en
`PSP/GAME/MusicaPSP/ajustes.txt`. En la misma carpeta escribe `log.txt` con lo
que pasa en cada sesión (canciones, carga del audio y del dibujo, memoria) y
guarda la sesión anterior en `log_anterior.txt`: si la app se cierra sola, ahí
queda lo último que alcanzó a anotar.

## Compilación

Hace falta el kit [pspdev](https://github.com/pspdev/pspdev), que ya trae SDL2,
SDL2_ttf, libvorbis, libFLAC y mpg123. Lo más sencillo es su imagen de
contenedor:

```sh
podman run --rm -v "$PWD":/src:Z -w /src docker.io/pspdev/pspdev:latest make
```

Con Docker es igual, cambiando `podman` por `docker` (y quitando `:Z` si no
usas SELinux). Si tienes pspdev instalado en el sistema, basta con `make`.

El resultado es `EBOOT.PBP` y `luz/luz.prx` (un pequeño módulo de kernel que solo
cambia el brillo de la pantalla; ARK-4 permite cargarlo). Para medir tiempos de decodificación y dibujo
(se escriben en `ms0:/perf.txt`):

```sh
make clean && make EXTRA_CFLAGS=-DPERF
```

El icono `ICON0.PNG` se regenera con:

```sh
python3 make_icon.py fonts ICON0.PNG
```

`tools/ppsspp_ctl.py` es un pequeño cliente del depurador de PPSSPP para
pulsar botones y hacer capturas en pruebas automáticas.

## Licencia

El código es libre, bajo licencia [MIT](LICENSE). Las bibliotecas y fuentes
incluidas tienen sus propias licencias, todas compatibles: ver
[TERCEROS.md](TERCEROS.md).
