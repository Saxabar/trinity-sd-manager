# Build with w64devkit (https://github.com/skeeto/w64devkit)
#   make            build/TrinityGUI.exe
#   make test       logic and window tests on simulated cards; needs Python 3 and SAMdisk.exe:
#                   make test SAMDISK=C:/path/to/SAMdisk.exe
B = build
CF = -std=gnu17 -O2 -Wall -Wextra -Wno-format-truncation -municode -Isrc
LIBS = -lcomctl32 -lcomdlg32 -lshell32 -lgdi32 -ladvapi32 -lole32
SRC = src/core.c src/unpack.c src/windisk.c
SAMDISK ?= SAMdisk.exe

all: $(B)/TrinityGUI.exe
$(B):
	mkdir -p $(B)
src/app.ico: src/icon.py
	python src/icon.py
$(B)/app.o: src/app.rc src/app.manifest src/app.ico | $(B)
	cd src && windres app.rc -O coff -o ../$@
$(B)/TrinityGUI.exe: src/main.c $(SRC) src/core.h $(B)/app.o
	gcc $(CF) -mwindows src/main.c $(SRC) $(B)/app.o -s -o $@ $(LIBS)

$(B)/test.exe: test/test.c $(SRC) src/core.h | $(B)
	gcc $(CF) test/test.c $(SRC) -ladvapi32 -o $@
# Window that tests itself on a simulated card, without administrator rights (see src/selftest.c)
$(B)/TrinityGUI-selftest.exe: src/main.c src/selftest.c $(SRC) src/core.h src/app.rc src/app.manifest src/app.ico | $(B)
	sed 's/requireAdministrator/asInvoker/' src/app.manifest > $(B)/app.manifest
	cp src/app.rc src/app.ico $(B)/
	cd $(B) && windres app.rc -O coff -o selftest.o
	gcc $(CF) -mwindows -DSELFTEST src/main.c $(SRC) $(B)/selftest.o -o $@ $(LIBS)

test: test-logic test-window
test-logic: $(B)/test.exe
	mkdir -p test/data
	python test/make_card.py
	python test/make_images.py "$(SAMDISK)"
	$(B)/test.exe test/data test/fake-samdisk.cmd "$(SAMDISK)"
test-window: $(B)/TrinityGUI-selftest.exe
	python test/selftest.py $(B)/TrinityGUI-selftest.exe "$(SAMDISK)"

clean:
	rm -rf $(B) test/data
.PHONY: all test test-logic test-window clean
