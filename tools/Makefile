CC ?= gcc
CFLAGS := -I../include -I. -Wall -Wextra -Wno-unused-parameter -pedantic -std=c99 -O2 -s
LDFLAGS := -lm

ifeq ($(OS),Windows_NT)
  EXEEXT := .exe
else
  EXEEXT :=
endif

# Only tools required during normal PC builds (EXTERNAL_DATA=1)
BUILD_PROGRAMS := textconv aiff_extract_codebook vadpcm_enc skyconv
# Tools built on demand by extract_assets.py when extracting from baserom.us.z64
EXTRACT_PROGRAMS := n64graphics mio0 aifc_decode
ALL_PROGRAMS := $(BUILD_PROGRAMS) $(EXTRACT_PROGRAMS)

default: all

n64graphics_SOURCES := n64graphics.c utils.c
n64graphics_CFLAGS  := -DN64GRAPHICS_STANDALONE

mio0_SOURCES := libmio0.c
mio0_CFLAGS := -DMIO0_STANDALONE

textconv_SOURCES := textconv.c utf8.c hashtable.c

aifc_decode_SOURCES := aifc_decode.c

aiff_extract_codebook_SOURCES := aiff_extract_codebook.c

vadpcm_enc_SOURCES := sdk-tools/adpcm/vadpcm_enc.c sdk-tools/adpcm/vpredictor.c sdk-tools/adpcm/quant.c sdk-tools/adpcm/util.c sdk-tools/adpcm/vencode.c
vadpcm_enc_CFLAGS := -Wno-unused-result -Wno-uninitialized -Wno-sign-compare -Wno-absolute-value

skyconv_SOURCES := skyconv.c n64graphics.c utils.c

all: $(addsuffix $(EXEEXT),$(BUILD_PROGRAMS))

clean:
	$(RM) $(addsuffix $(EXEEXT),$(ALL_PROGRAMS))

define COMPILE
$(1)$(EXEEXT): $($(1)_SOURCES)
	$(CC) $(CFLAGS) $($(1)_CFLAGS) $$^ -o $$@ $(LDFLAGS) $($(1)_LDFLAGS)
ifneq ($(EXEEXT),)
$(1): $(1)$(EXEEXT)
.PHONY: $(1)
endif
endef

$(foreach p,$(ALL_PROGRAMS),$(eval $(call COMPILE,$(p))))

.PHONY: all clean default
