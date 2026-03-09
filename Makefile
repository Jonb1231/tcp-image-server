CC = gcc
CFLAGS = -pedantic -std=gnu99 -Wall -Wextra -pthread \
         -I/local/courses/csse2310/include
DEBUG = -g
LDFLAGS = -L/local/courses/csse2310/lib -pthread

.DEFAULT_GOAL := all
.PHONY: all debug clean

all: uqfaceclient uqfacedetect

debug: CFLAGS += $(DEBUG)
debug: all

uqfaceclient.o: src/client.c
	$(CC) $(CFLAGS) -c src/client.c -o uqfaceclient.o

uqfacedetect.o: src/server.c
	$(CC) $(CFLAGS) -c src/server.c -o uqfacedetect.o

uqfaceclient: uqfaceclient.o
	$(CC) $(CFLAGS) uqfaceclient.o -o uqfaceclient $(LDFLAGS)

uqfacedetect: uqfacedetect.o
	$(CC) $(CFLAGS) uqfacedetect.o -o uqfacedetect $(LDFLAGS)

clean:
	rm -f uqfaceclient.o uqfacedetect.o uqfaceclient uqfacedetect
