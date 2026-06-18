#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <stdbool.h>
#include <unistd.h>
#include <signal.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <sys/ipc.h>
#include <sys/shm.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <sys/sem.h>
#include <errno.h>
#include <pthread.h>
#include <time.h>
#define MAX_SOCKETS 10
#define BUFFER_SIZE 10
#define WINDOW_SIZE BUFFER_SIZE
#define MSG_SIZE 512
#define TYPE 4
#define HDR_SIZE (TYPE + 2 * sizeof(int))
#define TOTAL_PACKET_SIZE (HDR_SIZE + MSG_SIZE) // Our message is of form TYPE|SEQ|RWND|MSG
#define SEQ_SIZE 8
#define MAXSEQ (1 << SEQ_SIZE)
#define T 5 // Timeout
#define A 100000
#define N 10
#define P 0.4
#define F 5
#define ENOSPACE ENOSPC
#define ENOTBOUND ENOTCONN
#define ENOMESSAGE ENOMSG
#define SOCK_KTP 10063
#define SHMPTH "/shmfile"
#define SHM 'H'
#define SEM 'K'
typedef struct wnd
{
    int start;             // window start
    int size;              // window size
    int seq[WINDOW_SIZE];  // sequence numbers in window
    int last_sent;         // Last seq no assigned
    int last_ack;          // Last ack sent
    bool rcv[WINDOW_SIZE]; // for receiver
    time_t timeout[WINDOW_SIZE];
} wnd;
typedef struct ktp
{
    bool free; // if process is free
    int prt_pid;
    int udp_sockfd;
    struct sockaddr_in src, dst;
    bool is_bound;
    char snd_buffer[BUFFER_SIZE][MSG_SIZE];
    char rcv_buffer[BUFFER_SIZE][MSG_SIZE];
    bool snd_buffer_empty[BUFFER_SIZE];
    wnd swnd;
    wnd rwnd;
    bool nospace;
    bool is_closed;
    time_t fin_time;
    int fin_retries;
    long long tx_cnt;
} ktp;
int k_socket(int, int, int);
int k_bind(int sockfd, char *sourceip, int sourceport, char *destip, int destport);
int k_sendto(int sockfd, const void *buf, size_t len, int flags, const struct sockaddr *dest_addr, socklen_t addrlen);
int k_recvfrom(int, void *, size_t, int, const struct sockaddr *, socklen_t *);
int k_close(int);
int dropMessage(float p);
long long k_get_txcnt(int fd);
void wait1(int, int);
void signal1(int, int);
void f(wnd *);
ktp *shm();