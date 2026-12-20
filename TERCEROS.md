# Componentes de terceros

El código de Musica PSP está bajo licencia MIT (ver `LICENSE`). El `EBOOT.PBP`
compilado incluye, enlazadas de forma estática, estas bibliotecas de
[pspdev](https://github.com/pspdev), cada una con su propia licencia. Los textos completos de estas licencias van en
la carpeta `licencias/` del zip de cada versión, en Releases.

| Componente | Licencia | Notas |
|---|---|---|
| PSPSDK | BSD | Kit de desarrollo de PSP |
| SDL2 | zlib | |
| SDL2_ttf | zlib | Usa FreeType (FreeType License / GPLv2): *Portions of this software are copyright © The FreeType Project (www.freetype.org). All rights reserved.* |
| HarfBuzz | "Old MIT" | © Google, Inc. y otros (usada por SDL2_ttf) |
| libpng | PNG Reference Library License v2 | © Cosmin Truta, Glenn Randers-Pehrson y otros |
| zlib | zlib | © Jean-loup Gailly y Mark Adler |
| bzip2 (libbzip2) | BSD (tipo) | *This program, "bzip2", the associated library "libbzip2", and all documentation, are copyright © 1996-2010 Julian R Seward. All rights reserved.* |
| PSPGL | BSD de 3 cláusulas | © 2005 Holger Waechtler, © 2005 Jeremy Fitzhardinge (usada por SDL2 en la PSP) |
| libvorbis, libogg | BSD de 3 cláusulas | © Xiph.Org Foundation |
| libFLAC | BSD de 3 cláusulas | © Xiph.Org Foundation y colaboradores |
| mpg123 (libmpg123) | LGPL 2.1 | Ver abajo |

## mpg123 (LGPL 2.1)

libmpg123 se enlaza estáticamente. La LGPL permite hacerlo siempre que quien
reciba el programa pueda volver a enlazarlo con otra versión de la biblioteca.
Como todo el código fuente de Musica PSP está en este repositorio, con las
instrucciones de compilación del `README.md`, cualquiera puede recompilar el
`EBOOT.PBP` con su propia libmpg123. El código de mpg123 está en
<https://www.mpg123.de/> y en los paquetes de pspdev.

## Fuentes tipográficas (carpeta `fonts/`)

| Fuente | Licencia | Archivo de licencia |
|---|---|---|
| Open Sans (Regular y Bold) | SIL Open Font License 1.1 | `fonts/OFL-OpenSans.txt` |
| Caveat | SIL Open Font License 1.1 | `fonts/OFL-Caveat.txt` |

La OFL permite incluir y distribuir las fuentes con el programa, siempre que
vayan acompañadas de su licencia y no se vendan por separado. Se usan sin
modificar. El icono `ICON0.PNG` se genera con `make_icon.py` usando Open Sans.
