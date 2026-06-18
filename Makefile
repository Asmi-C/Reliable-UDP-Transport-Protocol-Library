CC = gcc
CFLAGS = -Wall
library: ksocket.c ksocket.h
	$(CC) -c ksocket.c -o ksocket.o
	ar rcs libksocket.a ksocket.o
start: initksocket.c library
	$(CC) $(CFLAGS) -I. initksocket.c -L. -lksocket -o Daemon
user1: user1.c library
	$(CC) $(CFLAGS) -I. user1.c -L. -lksocket -o user1
user2: user2.c library
	$(CC) $(CFLAGS) -I. user2.c -L. -lksocket -o user2

all: library start user1 user2
clean:
	rm -f *.o *.a Daemon user1 user2
run1: user1
	./user1 127.0.0.1 30063 127.0.0.1 30064
run2: user2
	./user2 127.0.0.1 30064 127.0.0.1 30063
run3: user1
	./user1 127.0.0.1 30065 127.0.0.1 30066
run4:user2
	./user2 127.0.0.1 30066 127.0.0.1 30065