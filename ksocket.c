#include "ksocket.h"
int dropMessage(float p)
{
    float r = (float)rand() / RAND_MAX;
    return r < p;
}
ktp *shm()
{
    key_t tok = ftok(SHMPTH, SHM);
    int id = shmget(tok, 0, 0);
    if (id == -1)
        return NULL;
    ktp *SM = (ktp *)shmat(id, NULL, 0);
    return SM;
}
int k_socket(int domain, int type, int protocol)
{
    if (type != SOCK_KTP)
    {
        return -1;
    }
    ktp *SM = shm();
    if (SM == NULL)
        return -1;
    int idx = -1;
    int semid = semget(ftok(SHMPTH, SEM), 0, 0);
    if (semid == -1)
        return -1;
    for (int i = 0; i < N; i++)
    {
        wait1(semid, i);
        if (SM[i].free)
        {
            idx = i;
            break;
        }
        signal1(semid, i);
    }
    if (idx == -1)
    {
        shmdt(SM);
        errno = ENOSPACE;
        return -1;
    }
    // int r = socket(domain, SOCK_DGRAM, protocol);
    // if (r < 0)
    // {
    //     shmdt(SM);
    //     signal1(semid, idx);
    //     return -1;
    // }
    // SM[idx].is_new = true;
    SM[idx].free = false;
    SM[idx].prt_pid = getpid();
    SM[idx].udp_sockfd = -1;
    SM[idx].is_bound = false;
    SM[idx].is_closed = false;
    SM[idx].nospace = false;
    SM[idx].fin_retries = 0;
    SM[idx].tx_cnt = 0;
    memset(SM[idx].snd_buffer, 0, sizeof(SM[idx].snd_buffer));
    memset(SM[idx].rcv_buffer, 0, sizeof(SM[idx].rcv_buffer));
    memset(&SM[idx].src, 0, sizeof(SM[idx].src));
    memset(&SM[idx].dst, 0, sizeof(SM[idx].dst));
    f(&SM[idx].swnd);
    f(&SM[idx].rwnd);
    for (int i = 0; i < BUFFER_SIZE; i++)
        SM[idx].snd_buffer_empty[i] = true;
    SM[idx].fin_time = -1;
    printf("k_socket: KTP Socket %d created by source PID: %d\n", idx, getpid());
    shmdt(SM);
    signal1(semid, idx);
    return idx;
}
int k_bind(int sockfd, char *sourceip, int sourceport, char *destip, int destport)
{
    if (sockfd < 0 || sockfd >= N)
        return -1;
    struct sockaddr_in s;
    memset(&s, 0, sizeof(s));
    s.sin_port = htons(sourceport);
    s.sin_family = AF_INET;
    inet_pton(AF_INET, sourceip, &s.sin_addr);
    int semid = semget(ftok(SHMPTH, SEM), 0, 0);
    if (semid == -1)
        return -1;
    ktp *SM = shm();
    if (SM == NULL)
        return -1;
    wait1(semid, sockfd);
    // if (SM[sockfd].is_bound)
    // {
    //     signal1(semid, sockfd);
    //     shmdt(SM);
    //     errno = EINVAL;
    //     return -1;
    // }
    // if (bind(SM[sockfd].udp_sockfd, (struct sockaddr *)&s, sizeof(s)) < 0)
    // {
    //     signal1(semid, sockfd);
    //     shmdt(SM);
    //     return -1;
    // }
    SM[sockfd].src = s;
    SM[sockfd].dst.sin_port = htons(destport);
    SM[sockfd].dst.sin_family = AF_INET;
    inet_pton(AF_INET, destip, &SM[sockfd].dst.sin_addr);
    // SM[sockfd].is_bound = true;
    printf("k_bind: KTP Socket %d binds (%d,%s) -> (%d,%s)\n", sockfd, sourceport, sourceip, destport, destip);
    signal1(semid, sockfd);
    shmdt(SM);
    return 0;
}
int k_sendto(int sockfd, const void *buf, size_t len, int flags, const struct sockaddr *dest_addr, socklen_t addrlen)
{
    if (sockfd < 0 || sockfd >= N || dest_addr == NULL)
        return -1;
    int semid = semget(ftok(SHMPTH, SEM), 0, 0);
    if (semid == -1)
        return -1;
    ktp *SM = shm();
    if (SM == NULL)
        return -1;
    wait1(semid, sockfd);
    if (!SM[sockfd].is_bound)
    {
        signal1(semid, sockfd);
        shmdt(SM);
        return -1;
    }
    struct sockaddr_in dst_c = *(struct sockaddr_in *)dest_addr;
    if (dst_c.sin_family != SM[sockfd].dst.sin_family ||
        dst_c.sin_port != SM[sockfd].dst.sin_port ||
        dst_c.sin_addr.s_addr != SM[sockfd].dst.sin_addr.s_addr)
    {
        errno = ENOTBOUND;
        signal1(semid, sockfd);
        shmdt(SM);
        return -1;
    }
    for (int i = 0, j = SM[sockfd].swnd.start; i < BUFFER_SIZE; i++, j = (j + 1) % BUFFER_SIZE)
    {
        if (SM[sockfd].snd_buffer_empty[j] == true)
        {
            SM[sockfd].snd_buffer_empty[j] = false;
            char *buf2 = (char *)buf;
            if (len > MSG_SIZE)
            {
                len = MSG_SIZE;
            }
            memcpy(SM[sockfd].snd_buffer[j], buf2, len);
            for (int k = len; k < MSG_SIZE; k++)
            {
                SM[sockfd].snd_buffer[j][k] = '\0';
            }
            SM[sockfd].swnd.timeout[j] = -1;
            printf("k_sendto: Message sent using KTP socket:%d seq no:%d index %d\n", sockfd, SM[sockfd].swnd.seq[j], j);
            signal1(semid, sockfd);
            shmdt(SM);
            return len;
        }
    }
    errno = ENOSPACE;
    signal1(semid, sockfd);
    shmdt(SM);
    return -1;
}
int k_recvfrom(int sockfd, void *buf, size_t len, int flags, const struct sockaddr *dst, socklen_t *dst_len)
{
    if (sockfd < 0 || sockfd >= N)
        return -1;
    int semid = semget(ftok(SHMPTH, SEM), 0, 0);
    if (semid == -1)
        return -1;
    ktp *SM = shm();
    if (SM == NULL)
        return -1;
    wait1(semid, sockfd);
    if (SM[sockfd].free)
    {
        signal1(semid, sockfd);
        shmdt(SM);
        errno = ENOTCONN;
        return -1;
    }
    int x, y = (SM[sockfd].rwnd.start + SM[sockfd].rwnd.size) % WINDOW_SIZE;
    if (SM[sockfd].rwnd.rcv[y])
    {
        memcpy(buf, SM[sockfd].rcv_buffer[y], len);
        int m = SM[sockfd].rwnd.seq[y] - WINDOW_SIZE;
        if (m <= 0)
            m += MAXSEQ;
        printf("k_recvfrom: Message %s received with ksockfd: %d seq_no: %d index: %d\n", (char *)buf, sockfd, m, y);
        x = strlen((char *)buf);
        SM[sockfd].rwnd.rcv[y] = false;
        SM[sockfd].rwnd.size++;
    }
    else
    {
        x = -1;
        errno = ENOMESSAGE;
    }
    signal1(semid, sockfd);
    shmdt(SM);
    return x;
}
int k_close(int sockfd)
{
    int semid = semget(ftok(SHMPTH, SEM), 0, 0);
    if (semid == -1)
        return -1;
    ktp *SM = shm();
    if (SM == NULL)
        return -1;
    wait1(semid, sockfd);
    if (!SM[sockfd].free)
        SM[sockfd].is_closed = true;
    printf("k_close: Closing KTP socket %d\n", sockfd);
    signal1(semid, sockfd);
    shmdt(SM);
    return 0;
}
void f(wnd *window)
{
    window->start = 0;
    window->size = WINDOW_SIZE;
    window->last_ack = 0;
    window->last_sent = 10;
    for (int i = 0; i < WINDOW_SIZE; i++)
    {
        window->seq[i] = i + 1;
        printf("%d ", i + 1);
        window->rcv[i] = false;
        window->timeout[i] = -1;
    }
}
void wait1(int semid, int idx)
{
    struct sembuf op;
    op.sem_num = idx;
    op.sem_op = -1;
    op.sem_flg = 0;
    semop(semid, &op, 1);
}
void signal1(int semid, int idx)
{
    struct sembuf op;
    op.sem_num = idx;
    op.sem_op = 1;
    op.sem_flg = 0;
    semop(semid, &op, 1);
}
long long k_get_txcnt(int fd)
{
    if (fd < 0 || fd >= N)
        return -1;
    int semid = semget(ftok(SHMPTH, SEM), 0, 0);
    if (semid == -1)
        return -1;
    ktp *SM = shm();
    if (SM == NULL)
        return -1;
    wait1(semid, fd);
    long long x = SM[fd].tx_cnt;
    signal1(semid, fd);
    shmdt(SM);
    return x;
}
