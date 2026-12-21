UNAME_S := $(shell uname -s)

ifeq ($(UNAME_S),Darwin)
    CC = clang
    PKG_CONFIG_PATH := /usr/local/opt/libpq/lib/pkgconfig:$(PKG_CONFIG_PATH)
    PLATFORM_FLAGS = -D_DARWIN_C_SOURCE
else
    CC = gcc
    PLATFORM_FLAGS = -D_GNU_SOURCE
endif

PKG_CFLAGS := $(shell PKG_CONFIG_PATH="$(PKG_CONFIG_PATH)" pkg-config --cflags libpq libsodium)
PKG_LIBS := $(shell PKG_CONFIG_PATH="$(PKG_CONFIG_PATH)" pkg-config --libs libpq libsodium)

CFLAGS = -Wall -Wextra -g \
         -Iinclude \
         $(PLATFORM_FLAGS) \
         $(PKG_CFLAGS)

LDFLAGS =

LDLIBS = $(PKG_LIBS) -lpthread

SRC = $(shell find . -path "./root" -prune -o -type f -name "*.c" -print)
OBJ = $(SRC:.c=.o)

TARGET = server

all: $(TARGET)

$(TARGET): $(OBJ)
	$(CC) $(OBJ) $(LDFLAGS) $(LDLIBS) -o $(TARGET)

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	find . -type f -name "*.o" -delete
	rm -f $(TARGET)

.PHONY: all clean
