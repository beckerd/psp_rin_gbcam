#DEFS += -DUSE_GPU
#DEFS += -DDEBUG
MODE=REL
#MODE=DBG

TARGET = rin_rm
OBJS = gbcore/cpu.o gbcore/gb.o gbcore/lcd.o gbcore/sgb.o \
	gbcore/rom.o gbcore/mbc.o gbcore/apu.o gbcore/cheat.o gbcore/camera.o \
	main.o pg.o renderer.o rewind.o menu.o filer.o sound.o saveload.o image.o gz.o menu_rewind.o menu_credits.o tools.o pspcam.o camstubs.o

INCDIR		=

# Modern pspdev toolchain: no legacy ABI flags, -G0 like every current
# pspsdk project. Old code needs gnu89 inline semantics, no strict
# aliasing and downgraded pointer-type errors.
CFLAGS = -Wall -fomit-frame-pointer -G0 -Wdouble-promotion -std=gnu17 -fgnu89-inline -fpermissive -fno-strict-aliasing -fwrapv

ifeq ($(MODE),REL)
CFLAGS += -O2
else
CFLAGS += -O0 -ggdb -gdwarf-2
endif

CXXFLAGS = $(CFLAGS) -fno-exceptions -fno-rtti
ASFLAGS	= $(CFLAGS)

LIBDIR	=
LDFLAGS	= 
# sceUsb / sceJpeg imports come from camstubs.S (weak variants), NOT
# -lpspusb / -lpspjpeg: the SDK's sceJpeg stub lacks the weak flag and
# real firmware then refuses to load the module (library not resident
# until sceUtilityLoadAvModule runs).
LIBS = lib/unziplib.a lib/libpng.a -lz -lc -lm -lpspuser -lpsppower -lpspaudio -lpsprtc -lpspusbcam

BUILD_PRX = 1
PSP_FW_VERSION = 660

EXTRA_TARGETS = EBOOT.PBP
PSP_EBOOT_ICON = ICON0.PNG
PSP_EBOOT_TITLE = Rin 1.32 RM v2

PSPSDK	= $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak

DST = /Users/maciek/git/psp_rin_release/RIN_1_32_RM
SRC = ${TARGET}.prx
install :
	rm -f ${DST}/${SRC}
	rm -f ${DST}/*.elf
	#cp -f *.prx ${DST}
	cp -f *.elf ${DST}
	#chmod 777 ${DST}/*.prx
	chmod 777 ${DST}/*.elf
