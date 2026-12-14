TARGET = musicapsp
OBJS = main.o
LIBS = -lpspaudio -lpspmp3
BUILD_PRX = 1
CFLAGS = -O2 -Wall
ASFLAGS = $(CFLAGS)
EXTRA_TARGETS = EBOOT.PBP
PSP_EBOOT_TITLE = Musica PSP
PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak
