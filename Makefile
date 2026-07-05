CC = gcc

CFLAGS = -Wall -Wextra -Wpedantic -O2 # Add -g for debugging symbols and -O2 for optimization while testing performance with apache benchmark

TARGET = server

SRC = src/main.c \
	src/client.c \
	src/http.c \
	src/queue.c \
	src/epoll_utils.c \
	src/utils.c

$(TARGET): $(SRC)
	$(CC) $(CFLAGS) -o $(TARGET) $(SRC) -pthread

run: $(TARGET)
	./$(TARGET)

clean:
	rm -f $(TARGET)