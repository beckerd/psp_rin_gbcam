#DEFS += -DUSE_GPU
#DEFS += -DDEBUG
MODE=REL
#MODE=DBG

TARGET = rin_rm
OBJS = gbcore/cpu.o gbcore/gb.o gbcore/lcd.o gbcore/sgb.o \
	gbcore/rom.o gbcore/mbc.o gbcore/apu.o gbcore/cheat.o gbcore/camera.o \
	main.o pg.o renderer.o rewind.o menu.o filer.o sound.o saveload.o image.o gz.o menu_rewind.o menu_credits.o tools.o pspcam.o gbprinter.o camstubs.o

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

# Release: clean rebuild, then assemble a ready-to-copy memory stick
# folder in release/RIN_GBCamera_$(VERSION)/ - the whole folder goes to
# ms0:/PSP/GAME/ as-is. Also zips it for attaching to a GitHub Release.
# Process: make release, test release/RIN_GBCamera_*/EBOOT.PBP on real
# hardware, commit, tag, attach the zip to the GitHub Release.
VERSION = v1.2
RELDIR = release/RIN_GBCamera_$(VERSION)

release :
	$(MAKE) clean
	$(MAKE) EBOOT.PBP
	rm -rf $(RELDIR)
	mkdir -p $(RELDIR)/ROMS
	cp -f EBOOT.PBP $(RELDIR)/EBOOT.PBP
	cp -f RINMENU.PNG $(RELDIR)/RINMENU.PNG
	printf 'Put your Game Boy / Game Boy Color ROMs here (.gb/.gbc, also .zip/.gz).\nThe Game Boy Camera ROM (cart type 0xFC) enables the camera.\nNo ROMs are included or distributed with this project.\n' > $(RELDIR)/ROMS/PUT_ROMS_HERE.txt
	cd release && rm -f RIN_GBCamera_$(VERSION).zip && zip -q -r RIN_GBCamera_$(VERSION).zip RIN_GBCamera_$(VERSION)
	@ls -lR release

.PHONY: release
