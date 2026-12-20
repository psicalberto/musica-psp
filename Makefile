TARGET = musicapsp
OBJS = main.o ui.o library.o dsp.o dec_mp3.o dec_mp3sw.o dec_ogg.o dec_flac.o MusicaLuz.o
SDL_LIBS = $(filter-out -lSDL2main -pthread,$(shell psp-pkg-config --libs SDL2_ttf sdl2)) -lpthread
LIBS = -lFLAC -lvorbisfile -lvorbis -logg -lmpg123 $(SDL_LIBS) -lpspmp3 -lpspaudio -lpsppower -lpsprtc -lm
BUILD_PRX = 1
CFLAGS = -O2 -Wall -Wno-format-truncation $(EXTRA_CFLAGS)
ASFLAGS = $(CFLAGS)
EXTRA_TARGETS = EBOOT.PBP
PSP_EBOOT_TITLE = Musica PSP
PSP_EBOOT_ICON = ICON0.PNG
PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak

# modulo de kernel para apagar la pantalla con HOLD (luz/luz.prx, va junto al EBOOT)
# y el stub con el que la app llama a sus funciones
all: luz/luz.prx
luz/luz.prx: luz/main.c luz/exports.exp
	$(MAKE) -C luz
MusicaLuz.S: luz/exports.exp
	psp-build-exports -s $<
clean: clean-luz
clean-luz:
	$(MAKE) -C luz clean
	rm -f MusicaLuz.S
