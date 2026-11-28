# ZX DOOM build
#   make            -> build/zxdoom.tap, .tzx, .z80
#   make test       -> run the headless test script and save screenshots
# Needs: z88dk (zcc, z88dk-zx0) on PATH, python3 with Pillow, freedoom1.wad

WAD     ?= freedoom1.wad
ORG     := 0x6000
B       := build

all: $(B)/zxdoom.tap $(B)/zxdoom.tzx $(B)/zxdoom.z80

$(B):
	mkdir -p $(B)

$(B)/title.scr: tools/title.py tools/font.py | $(B)
	python3 tools/title.py $@ $(B)/title.png

$(B)/title.zx0: $(B)/title.scr
	z88dk-zx0 -f $< $@

src/assets.h: tools/convert.py tools/wad.py tools/mapconv.py tools/font.py $(B)/title.zx0
	python3 tools/convert.py $(WAD) $@ $(B)/title.zx0

$(B)/zxdoom.tap: src/main.c src/assets.h $(B)/title.scr
	zcc +zx -vn -O2 src/main.c -o $(B)/zxdoom.bin -m -create-app \
	    -Cz--screen=$(B)/title.scr -Cz--blockname=ZXDOOM
	@tail=$$(grep -E '^__bss_compiler_tail ' $(B)/zxdoom.map | sed 's/.*\$$\([0-9A-F]*\).*/\1/'); \
	if [ $$(printf '%d' 0x$$tail) -gt 57344 ]; then \
	    echo "ERROR: program ends at 0x$$tail, overlaps the back buffer at 0xE000"; exit 1; \
	else echo "memory ok: program ends at 0x$$tail (limit 0xE000)"; fi

$(B)/zxdoom.tzx $(B)/zxdoom.z80: $(B)/zxdoom.tap
	python3 tools/mkformats.py $(B)/zxdoom.tap $(B)/zxdoom.bin $(B)/title.scr $(ORG) $(B)/zxdoom.tzx $(B)/zxdoom.z80

test: $(B)/zxdoom.tap
	mkdir -p $(B)/shots
	python3 tools/emu.py $(B)/zxdoom.bin $(B)/zxdoom.map tests/smoke.txt $(B)/shots

clean:
	rm -rf $(B) src/assets.h

.PHONY: all test clean
