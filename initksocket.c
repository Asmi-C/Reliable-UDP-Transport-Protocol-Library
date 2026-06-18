#include <ksocket.h>
#define CLOSE_SOCKET(i)                        \
    do                                         \
    {                                          \
        FD_CLR(SM[i].udp_sockfd, &master_set); \
        SM[i].free = true;                     \
        close(SM[i].udp_sockfd);               \
        printf("Closed KTP socket %d\n", i);   \
    } while (0)
fd_set master_set;
struct timeval t;
int finish_ack(int sockfd, struct sockaddr_in dst)
{
    char response[TOTAL_PACKET_SIZE];
    char type[TYPE];
    sprintf(type, "FAK");
    // For FAK seq no and rwnd are not needed
    // MESSAGE is also not needed
    int a = htonl(0), b = htonl(0);
    ;
    memcpy(response, type, TYPE);
    memcpy(response + TYPE, &a, sizeof(int));
    memcpy(response + TYPE + sizeof(int), &b, sizeof(int));
    return sendto(sockfd, response, TOTAL_PACKET_SIZE, 0, (struct sockaddr *)&dst, sizeof(dst));
}
int finish(int sockfd, struct sockaddr_in dst)
{
    // FIN is same as FAK but type changes
    char response[TOTAL_PACKET_SIZE];
    char type[TYPE];
    sprintf(type, "FIN");
    // For FAK seq no and rwnd are not needed
    // MESSAGE is also not needed
    int a = htonl(0), b = htonl(0);
    memcpy(response, type, TYPE);
    memcpy(response + TYPE, &a, sizeof(int));
    memcpy(response + TYPE + sizeof(int), &b, sizeof(int));
    return sendto(sockfd, response, TOTAL_PACKET_SIZE, 0, (struct sockaddr *)&dst, sizeof(dst));
}
int acknowledge(int sockfd, struct sockaddr_in dst, int ackno, int rwndsz)
{
    char response[TOTAL_PACKET_SIZE];
    char type[TYPE];
    sprintf(type, "ACK");
    memcpy(response, type, TYPE);
    int a = htonl(ackno), b = htonl(rwndsz);
    memcpy(response + TYPE, &a, sizeof(int));
    memcpy(response + TYPE + sizeof(int), &b, sizeof(int));
    return sendto(sockfd, response, TOTAL_PACKET_SIZE, 0, (struct sockaddr *)&dst, sizeof(dst));
}
int DATA(int sockfd, struct sockaddr_in dst, int seq_no, char message[])
{
    char response[TOTAL_PACKET_SIZE];
    char type[TYPE] = "DATA";
    memcpy(response, type, TYPE);
    int a = htonl(seq_no), b = htonl(0);
    memcpy(response + TYPE, &a, sizeof(int));
    memcpy(response + TYPE + sizeof(int), &b, sizeof(int));
    memcpy(response + TYPE + 2 * sizeof(int), message, MSG_SIZE);
    return sendto(sockfd, response, TOTAL_PACKET_SIZE, 0, (struct sockaddr *)&dst, sizeof(dst));
}
void get(ktp **SM, int *sem)
{
    int shmid = shmget(ftok(SHMPTH, SHM), N * sizeof(ktp), 0);
    *SM = shmat(shmid, NULL, 0);
    *sem = semget(ftok(SHMPTH, SEM), N, 0);
}
void getMsg(char buf[], char type[], int *seq_no, int *rwnd_pb, char message[])
{
    memcpy(type, buf, TYPE);
    type[TYPE] = '\0';
    memcpy(seq_no, buf + TYPE, sizeof(int));
    *seq_no = ntohl(*seq_no);
    memcpy(rwnd_pb, buf + TYPE + sizeof(int), sizeof(int));
    *rwnd_pb = ntohl(*rwnd_pb);
    memcpy(message, buf + TYPE + 2 * sizeof(int), MSG_SIZE);
}
void *R() // handles rcvs
{
    fd_set read_set;
    int maxfd = 0;
    FD_ZERO(&master_set);
    ktp *SM;
    int sem;
    get(&SM, &sem);
    while (1)
    {
        read_set = master_set;
        t.tv_sec = 0;
        t.tv_usec = A;
        int ans = select(maxfd + 1, &read_set, NULL, NULL, &t);
        if (ans < 0)
        {
            perror("Select");
            continue;
        }
        // Data
        int sockfd = -1, n;
        char data[TOTAL_PACKET_SIZE];
        struct sockaddr_in client_addr;
        socklen_t len = sizeof(client_addr);
        for (int i = 0; i < N; i++)
        {
            wait1(sem, i);
            if (!SM[i].free && SM[i].is_bound && FD_ISSET(SM[i].udp_sockfd, &read_set))
            {
                sockfd = SM[i].udp_sockfd;
                n = recvfrom(SM[i].udp_sockfd, data, TOTAL_PACKET_SIZE, 0, (struct sockaddr *)&client_addr, &len);
            }
            signal1(sem, i);
            if (sockfd != -1)
                break;
        }
        if (sockfd != -1)
        {
            if (n < 0)
            {
                perror("Error in receiving bytes");
            }
            else if (n == 0)
            {
                // Client closed
                for (int i = 0; i < N; i++)
                {
                    wait1(sem, i);
                    if (!SM[i].free && SM[i].is_bound && SM[i].udp_sockfd == sockfd)
                    {
                        printf("Thread R: Connection for KTP socket %d closed by client\n", i);
                        SM[i].is_closed = true;
                        // signal1(sem, i);
                    }
                    signal1(sem, i);
                }
            }
            else
            {
                // There is some data/ACK/FIN/FAK
                char type[TYPE + 1], message[MSG_SIZE];
                int seq_no, rwnd_pb;
                for (int i = 0; i < N; i++)
                {
                    wait1(sem, i);
                    if (!SM[i].free && SM[i].is_bound && SM[i].udp_sockfd == sockfd && SM[i].dst.sin_addr.s_addr == client_addr.sin_addr.s_addr && SM[i].dst.sin_port == client_addr.sin_port)
                    {
                        getMsg(data, type, &seq_no, &rwnd_pb, message);
                        if (dropMessage(P))
                        {
                            printf("Thread R: Dropped : %s %d on KTP Socket id %d\n", type, seq_no, i);
                            signal1(sem, i);
                            continue;
                        }
                        if (!strcmp(type, "ACK"))
                        {
                            printf("R: ACK %d %d through ksocket %d\n", seq_no, rwnd_pb, i);
                            /*
                            * receives an ACK message
                            updates the swnd accordingly: slides the window till the last message acknowledged and increases/decreases
                            the window size based on the piggybacked rwnd size in the ACK message
                            */
                            for (int j = SM[i].swnd.start, ctr = 0; ctr < SM[i].swnd.size; j = (j + 1) % WINDOW_SIZE, ctr++)
                            {
                                if (SM[i].swnd.seq[j] == seq_no)
                                {
                                    for (int k = SM[i].swnd.start;; k = (k + 1) % WINDOW_SIZE)
                                    {
                                        SM[i].swnd.timeout[k] = -1;
                                        SM[i].snd_buffer_empty[k] = true;
                                        printf("Changing swnd %d socket %d index from %d to ", i, k, SM[i].swnd.seq[k]);
                                        SM[i].swnd.seq[k] = (SM[i].swnd.last_sent) % (MAXSEQ) + 1;
                                        printf("%d\n", SM[i].swnd.seq[k]);
                                        SM[i].swnd.last_sent = SM[i].swnd.seq[k];
                                        if (k == j)
                                        {
                                            printf("Breaking\n");
                                            break;
                                        }
                                    }
                                    SM[i].swnd.start = (j + 1) % WINDOW_SIZE;
                                    break;
                                }
                            }
                            SM[i].swnd.size = rwnd_pb;
                        }
                        else if (!strcmp(type, "DATA"))
                        {
                            // If msg is in order to be written in buffer
                            // Then send ACK
                            // If not inorder but in the receiver window write in buffer but dont send ACK
                            // If this msg was already written drop
                            printf("Thread R: DATA %d on KTP socket %d\n", seq_no, i);
                            SM[i].nospace = false; // assume space exists
                            int idx = -1;
                            for (int j = SM[i].rwnd.start, cnt = 0; cnt < SM[i].rwnd.size; j = (j + 1) % WINDOW_SIZE, cnt++)
                            {
                                if (SM[i].rwnd.seq[j] == seq_no)
                                {
                                    idx = j;
                                    break;
                                }
                            }
                            if (idx == -1)
                            {
                                acknowledge(SM[i].udp_sockfd, SM[i].dst, SM[i].rwnd.last_ack, SM[i].rwnd.size);
                                signal1(sem, i);
                                // break;
                            }
                            else if (SM[i].rwnd.rcv[idx])
                            {
                                printf("Thread R: Duplicate message received with seq no %d on KTP socket %d\n", seq_no, i);
                                acknowledge(SM[i].udp_sockfd, SM[i].dst, SM[i].rwnd.last_ack, SM[i].rwnd.size); // Resend ack
                                signal1(sem, i);
                                // break;
                            }
                            else
                            {
                                // Not duplicate
                                SM[i].rwnd.rcv[idx] = true;                       // mark received
                                memcpy(SM[i].rcv_buffer[idx], message, MSG_SIZE); // store message in buffer
                                // Now update the rwnd
                                int val = -1;
                                for (int j = SM[i].rwnd.start, cnt = 0; cnt < SM[i].rwnd.size; j = (j + 1) % WINDOW_SIZE, cnt++)
                                {
                                    if (!SM[i].rwnd.rcv[j])
                                        break;
                                    val = j;
                                }
                                if (val != -1)
                                {
                                    SM[i].rwnd.last_ack = SM[i].rwnd.seq[val]; // Seq no of last ack
                                    // Updated the expected seq no slots
                                    for (int j = SM[i].rwnd.start;; j = (j + 1) % WINDOW_SIZE)
                                    {
                                        SM[i].rwnd.seq[j] = (SM[i].rwnd.last_sent) % MAXSEQ + 1;
                                        SM[i].rwnd.last_sent = SM[i].rwnd.seq[j] % MAXSEQ;
                                        if (j == val)
                                            break;
                                    }
                                    // Update receiver window size
                                    SM[i].rwnd.size -= ((val - SM[i].rwnd.start + WINDOW_SIZE) % WINDOW_SIZE + 1);
                                    SM[i].rwnd.start = (val + 1) % WINDOW_SIZE;
                                    printf("Thread R: Sent ACK %d %d through ksocket %d\n", SM[i].rwnd.last_ack, SM[i].rwnd.size, i);
                                    acknowledge(SM[i].udp_sockfd, SM[i].dst, SM[i].rwnd.last_ack, SM[i].rwnd.size);
                                }
                            }
                            if (SM[i].rwnd.size == 0)
                                SM[i].nospace = true;
                        }
                        else if (!strcmp(type, "FIN"))
                        {
                            printf("Thread R: FIN on KTP socket %d\n", i);
                            finish_ack(SM[i].udp_sockfd, SM[i].dst);
                            CLOSE_SOCKET(i);
                        }
                        else if (!strcmp(type, "FAK"))
                        {
                            printf("Thread R: FAK on KTP socket %d\n", i);
                            CLOSE_SOCKET(i);
                        }
                        else
                        {
                            perror("Invalid message type\n");
                        }
                        signal1(sem, i);
                        break;
                    }
                    signal1(sem, i);
                }
            }
        }
        else
        {
            // Timeout do some background tasks
            for (int i = 0; i < N; i++)
            {
                wait1(sem, i);
                if (!SM[i].free)
                { // Port not free
                    if (!SM[i].is_bound)
                    { // But it is not bound yet
                        // Create a socket and bind
                        int fd1 = socket(AF_INET, SOCK_DGRAM, 0);
                        if (fd1 < 0)
                        {
                            perror("Socket");
                        }
                        else
                        {
                            if (bind(fd1, (struct sockaddr *)&SM[i].src, sizeof(SM[i].src)) < 0)
                            {
                                perror("Bind");
                                close(fd1);
                            }
                            else
                            {
                                SM[i].udp_sockfd = fd1;
                                FD_SET(fd1, &master_set);
                                if (fd1 > maxfd)
                                    maxfd = fd1;
                                SM[i].is_bound = true;
                                printf("Thread R: Bound KTP socket %d to UDP socket %d\n", i, SM[i].udp_sockfd);
                            }
                        }
                    }
                    else
                    {
                        if (SM[i].nospace && SM[i].rwnd.size > 0)
                        {
                            acknowledge(SM[i].udp_sockfd, SM[i].dst, SM[i].rwnd.last_ack, SM[i].rwnd.size);
                            // To prevent a deadlock if the current socket receiver got some space
                            // Then receiver should send a duplicate ACK about it's ACK
                        }
                    }
                }
                signal1(sem, i);
            }
        }
    }
}
void *S() // Checks timeouts and sends
{
    ktp *SM;
    int sem;
    get(&SM, &sem);
    while (1)
    {
        sleep(T / 2);
        printf("Sender woke up:\n");
        for (int i = 0; i < N; i++)
        {
            wait1(sem, i);
            if (!SM[i].free && SM[i].is_bound)
            { // Not free and bound
                if (!SM[i].is_closed)
                { // Not yet closed
                    bool timeset = SM[i].swnd.timeout[SM[i].swnd.start] > 0;
                    bool diff_T = ((time(NULL) - SM[i].swnd.timeout[SM[i].swnd.start]) >= T);
                    if (timeset && diff_T)
                    {
                        // Timeout has occured send all the alive packets
                        for (int j = SM[i].swnd.start, cnt = 0; cnt < SM[i].swnd.size; cnt++, j = (j + 1) % WINDOW_SIZE)
                        {
                            if (SM[i].swnd.timeout[j] == -1)
                                break;
                            printf("Thread S:Timeout for socket %d sending :DATA %d \n", i, SM[i].swnd.seq[j]);
                            DATA(SM[i].udp_sockfd, SM[i].dst, SM[i].swnd.seq[j], SM[i].snd_buffer[j]);
                            SM[i].tx_cnt++; // Retransmit this
                            SM[i].tx_cnt++;
                            SM[i].swnd.timeout[j] = time(NULL) + T; // Reassign timer
                        }
                    }
                }
                else
                {
                    // The socket is closed
                    // Fin not yet sent sends it sets fin_time
                    // Fin already sent then ckecks for fin timeout
                    if (SM[i].fin_time == -1)
                    {
                        printf("Thread S: FIN through KTP socket %d\n", i);
                        finish(SM[i].udp_sockfd, SM[i].dst);
                        SM[i].fin_time = time(NULL);
                    }
                    else if (time(NULL) - SM[i].fin_time >= T)
                    {
                        // already sent
                        if (SM[i].fin_retries < F)
                        {
                            // less than max allowable count send again
                            printf("Thread S: FIN retry %d through KTP socket %d\n", SM[i].fin_retries + 1, i);
                            SM[i].fin_retries++;
                            finish(SM[i].udp_sockfd, SM[i].dst);
                            SM[i].fin_time = time(NULL);
                        }
                        else
                        {
                            // max retry count reached close the current socket forcefully
                            printf("Thread S :FIN max retries reached closing socket %d\n", i);
                            CLOSE_SOCKET(i);
                        }
                    }
                }
            }
            signal1(sem, i);
        }
        for (int i = 0; i < N; i++)
        {
            wait1(sem, i);
            if (!SM[i].free && SM[i].is_bound)
            {
                for (int j = SM[i].swnd.start, cnt = 0; cnt < SM[i].swnd.size; cnt++, j = (j + 1) % WINDOW_SIZE)
                {
                    // Check for unsent data
                    if (!SM[i].snd_buffer_empty[j])
                    {
                        if (SM[i].swnd.timeout[j] == -1)
                        {
                            printf("Thread S:DATA %d on KTP socket %d\n", SM[i].swnd.seq[j], i);
                            DATA(SM[i].udp_sockfd, SM[i].dst, SM[i].swnd.seq[j], SM[i].snd_buffer[j]);
                            SM[i].tx_cnt++;
                            SM[i].swnd.timeout[j] = time(NULL) + T;
                        }
                    }
                }
            }
            signal1(sem, i);
        }
    }
}
void *G() // Garbage collector
{
    ktp *SM;
    int sem;
    get(&SM, &sem);
    while (1)
    {
        sleep(T);
        for (int i = 0; i < N; i++)
        {
            wait1(sem, i);
            if (!SM[i].free && !SM[i].is_closed)
            {                                     // Not Free and not closed ==> Active socket
                if (kill(SM[i].prt_pid, 0) == -1) // We check if process is alive or not using signal 0
                {
                    printf("Thread G: Process %d corresponding to KTP socket %d terminated\n", SM[i].prt_pid, i);
                    SM[i].is_closed = true;
                }
            }
            signal1(sem, i);
        }
    }
}
void handler(int sig)
{
    int id1 = shmget(ftok(SHMPTH, SHM), 0, 0);
    int id2 = semget(ftok(SHMPTH, SEM), 0, 0);
    shmctl(id1, IPC_RMID, 0);
    printf("Shared memory removed\n");
    semctl(id2, IPC_RMID, 0);
    printf("Semaphores removed \n");
    exit(0);
}
int main()
{
    signal(SIGINT, handler);
    signal(SIGSEGV, handler);
    srand(time(NULL));
    key_t tok_shm = ftok(SHMPTH, SHM), tok_sem = ftok(SHMPTH, SEM);
    int shmid = shmget(tok_shm, N * sizeof(ktp), IPC_CREAT | 0777);
    ktp *SM = shmat(shmid, NULL, 0);
    for (int i = 0; i < N; i++)
        SM[i].free = true;
    printf("Initialised Shared Memory SM with ID:%d\n", shmid);
    shmdt(SM);
    int semid = semget(tok_sem, N, IPC_CREAT | 0777);
    for (int i = 0; i < N; i++)
        semctl(semid, i, SETVAL, 1);
    printf("Initialised Semaphore with ID: %d\n", semid);
    FD_ZERO(&master_set);
    pthread_t r, s, g;
    pthread_create(&r, NULL, R, NULL);
    pthread_create(&s, NULL, S, NULL);
    pthread_create(&g, NULL, G, NULL);
    pthread_join(r, NULL);
    pthread_join(s, NULL);
    pthread_join(g, NULL);
}
