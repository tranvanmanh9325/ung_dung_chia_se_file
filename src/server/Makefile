CC = gcc

CFLAGS = -Wall -Wextra -g \
         -Iinclude \
         $(shell pkg-config --cflags libpq libsodium)

LDFLAGS =

LDLIBS = $(shell pkg-config --libs libpq libsodium) -lpthread

SRC = $(shell find . -type f -name "*.c")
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
