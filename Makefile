CC = gcc
CFLAGS = -O2 -s

ifeq ($(OS),Windows_NT)
BIN = tcidr.exe
RES = icon.o
LIBS = -static -lws2_32
RM = cmd /c del
else
BIN = tcidr
LIBS = -pthread
endif

$(BIN): tcidr.c $(RES)
	$(CC) $(CFLAGS) $^ -o $@ $(LIBS)

icon.o: tcidr.rc
	windres $< -o $@

clean:
	$(RM) $(BIN) $(RES)

.PHONY: clean
