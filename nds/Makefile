# PictoChat for Nintendo DS / DSi.
# Built with BlocksDS (https://blocksds.skylyrac.net), not devkitPro: only BlocksDS's DSWiFi has
# the DSi-mode driver that can join WPA2 networks. Install the libraries once with:
#     wf-pacman -Sy blocksds-mbedtls
BLOCKSDS	?= /opt/blocksds/core
BLOCKSDSEXT	?= /opt/blocksds/external

# Only build when Mbed TLS is installed
MBEDTLS_FOUND	:= $(shell find $(BLOCKSDSEXT)/mbedtls -name libmbedtls.a 2> /dev/null)
ifeq ($(strip $(MBEDTLS_FOUND)),)
.PHONY: all clean
all:
	@echo "Error: Mbed TLS not found. Run: wf-pacman -Sy blocksds-mbedtls"
	@exit 1
clean:
	@echo "  CLEAN"
else

# User config
NAME		:= PictoChat
GAME_TITLE	:= PictoChat
GAME_SUBTITLE	:= PictoChat Online client
GAME_AUTHOR	:= quatric

# pict.chat's pictures, made by tools/convert_assets.py, go into the ROM's filesystem
NITROFSDIR	:= nitrofs

# The ARM7 core has to be built with DSWiFi support
ARM7ELF		:= $(BLOCKSDS)/sys/arm7/main_core/arm7_dswifi.elf

# Libraries
LIBS		:= -ldsupdate -ldswifi9 -lnds9 -lmbedcrypto -lmbedtls -lmbedx509
LIBDIRS		:= libdsupdate \
		   $(BLOCKSDS)/libs/dswifi \
		   $(BLOCKSDS)/libs/libnds \
		   $(BLOCKSDSEXT)/mbedtls

include $(BLOCKSDS)/sys/default_makefiles/rom_arm9/Makefile

# libdsupdate (a submodule: git submodule update --init) checks GitHub for newer releases
LIBDSUPDATE	:= libdsupdate/lib/libdsupdate.a
$(LIBDSUPDATE): $(wildcard libdsupdate/source/* libdsupdate/include/*)
	@$(MAKE) --no-print-directory -C libdsupdate BLOCKSDS=$(BLOCKSDS) BLOCKSDSEXT=$(BLOCKSDSEXT)
$(ELF): $(LIBDSUPDATE)
clean: clean-libdsupdate
.PHONY: clean-libdsupdate
clean-libdsupdate:
	@$(MAKE) --no-print-directory -C libdsupdate clean
endif
