CC = gcc

CFLAGS = -Wall -Wextra -Wpedantic -g

TARGET = server

SRC = server.c

$(TARGET): $(SRC)
	$(CC) $(CFLAGS) -o $(TARGET) $(SRC) -pthread

run: $(TARGET)
	./$(TARGET)

clean:
	rm -f $(TARGET)