# Makefile for CPE-2600 Lab 15 - TCP Voting Machine
CC     = gcc
CFLAGS = -Wall -g

all: Server Client

Server: Server.o Poll.o
	$(CC) $(CFLAGS) -o $@ $^ -pthread

Client: Client.o
	$(CC) $(CFLAGS) -o $@ $^

# any .o is built from its .c (and Poll.h); $< is the source, $@ the target
%.o: %.c Poll.h
	$(CC) $(CFLAGS) -c $< -o $@

test: all
	./tests/run_tests.sh

clean:
	rm -f Server Client *.o *.txt

.PHONY: all test clean