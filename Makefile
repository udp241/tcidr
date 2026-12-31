CC = gcc
CFLAGS = -O2 -s

ifneq ($(OS),Windows_NT)
ifneq ($(findstring mingw,$(CC)),)
OS = Windows_NT
endif
endif

ifeq ($(OS),Windows_NT)
BIN = tcidr.exe
RES = icon.o
LIBS = -static -lws2_32
WINDRES = $(if $(findstring mingw,$(CC)),$(subst gcc,windres,$(CC)),windres)
RM = cmd /c del
else
BIN = tcidr
LIBS = -pthread
endif

$(BIN): tcidr.c $(RES)
	$(CC) $(CFLAGS) $^ -o $@ $(LIBS)

icon.o: tcidr.rc
	$(WINDRES) $< -o $@

clean:
	$(RM) $(BIN) $(RES)

.PHONY: clean
