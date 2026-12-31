EE_BIN = mdsremote-unpacked.elf
EE_OBJS = main.o mds.o title.o ui.o font.o art_bin.o usbd_irx.o usbserial_irx.o
EE_INCS = -I../common -I$(PS2DEV)/gsKit/include
EE_LIBS = -L$(PS2DEV)/gsKit/lib -lgskit -ldmakit -lpatches -lpad -lm -lc
EE_CFLAGS = -Wextra
all: $(EE_BIN)
	$(EE_STRIP) -s -o ../mdsremote.elf $(EE_BIN)
usbd_irx.c: $(PS2SDK)/iop/irx/usbd.irx
	bin2c $< $@ usbd_irx
usbserial_irx.c: ../iop/usbserial.irx
	bin2c $< $@ usbserial_irx
art_bin.c: art.bin
	bin2c $< $@ art_bin
clean:
	rm -f $(EE_BIN) $(EE_OBJS) *_irx.c ../mdsremote.elf
include $(PS2SDK)/samples/Makefile.pref
include $(PS2SDK)/samples/Makefile.eeglobal
