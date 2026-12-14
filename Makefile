TARGET = musicapsp
OBJS = main.o ui.o library.o dsp.o dec_mp3.o dec_mp3sw.o dec_ogg.o dec_flac.o
SDL_LIBS = $(filter-out -lSDL2main -pthread,$(shell psp-pkg-config --libs SDL2_ttf sdl2)) -lpthread
LIBS = -lFLAC -lvorbisfile -lvorbis -logg -lmpg123 $(SDL_LIBS) -lpspmp3 -lpspaudio -lpsppower -lm
BUILD_PRX = 1
CFLAGS = -O2 -Wall -Wno-format-truncation $(EXTRA_CFLAGS)
ASFLAGS = $(CFLAGS)
EXTRA_TARGETS = EBOOT.PBP
PSP_EBOOT_TITLE = Musica PSP
PSP_EBOOT_ICON = ICON0.PNG
PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak
