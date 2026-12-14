TARGET = musicapsp
OBJS = main.o dec_mp3.o dec_mp3sw.o dec_ogg.o dec_flac.o
LIBS = -lFLAC -lvorbisfile -lvorbis -logg -lmpg123 -lpspaudio -lpspmp3 -lpsppower -lm
BUILD_PRX = 1
CFLAGS = -O2 -Wall $(EXTRA_CFLAGS)
ASFLAGS = $(CFLAGS)
EXTRA_TARGETS = EBOOT.PBP
PSP_EBOOT_TITLE = Musica PSP
PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak
