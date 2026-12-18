
CC = gcc

PQ_PREFIX = $(shell brew --prefix libpq)
SODIUM_PREFIX = $(shell brew --prefix libsodium)

CFLAGS = -Wall -Wextra \
         -Iinclude \
         -I$(PQ_PREFIX)/include \
         -I$(SODIUM_PREFIX)/include

LDFLAGS = -L$(PQ_PREFIX)/lib \
          -L$(SODIUM_PREFIX)/lib

LDLIBS = -lpq -lsodium

SRC = $(shell find . -type f -name "*.c")
OBJ = $(SRC:.c=.o)

TARGET = server

all: $(TARGET)

$(TARGET): $(OBJ)
	$(CC) $(OBJ) $(LDFLAGS) $(LDLIBS) -o $(TARGET)

clean:
	find . -type f -name "*.o" -delete
	rm -f $(TARGET)

.PHONY: all clean
