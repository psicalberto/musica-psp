# Componentes de terceros

El código de Musica PSP está bajo licencia MIT (ver `LICENSE`). El `EBOOT.PBP`
compilado incluye, enlazadas de forma estática, estas bibliotecas de
[pspdev](https://github.com/pspdev), cada una con su propia licencia:

| Componente | Licencia | Notas |
|---|---|---|
| PSPSDK | BSD | Kit de desarrollo de PSP |
| SDL2 | zlib | |
| SDL2_ttf | zlib | Usa FreeType (FreeType License / GPLv2): *Portions of this software are copyright © The FreeType Project (www.freetype.org). All rights reserved.* |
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
