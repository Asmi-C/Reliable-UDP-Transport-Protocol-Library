#include <ksocket.h>
int main(int argc, char *argv[])
{
    if (argc < 5)
    {
        printf("Few arguments");
        exit(1);
    }
    int local_port = atoi(argv[2]);
    int remote_port = atoi(argv[4]);
    int sockfd = k_socket(AF_INET, SOCK_KTP, 0);
    if (sockfd < 0)
    {
        printf("Socket Error\n");
        exit(1);
    }
    if (k_bind(sockfd, argv[1], local_port, argv[3], remote_port) < 0)
    {
        printf("Bind Error\n");
        exit(1);
    }
    char filename[100];
    sprintf(filename, "receved_%d.txt", local_port);
    FILE *fp = fopen(filename, "w");
    if (fp == NULL)
    {
        perror("File open error");
        exit(1);
    }
    sleep(4);
    char buffer[MSG_SIZE];
    while (1)
    {
        int n = k_recvfrom(sockfd, buffer, MSG_SIZE, 0, NULL, 0);
        if (n < 0)
        {
            if (errno == ENOMESSAGE || errno == ETIMEDOUT)
            {
                sleep(1);
                continue;
            }

            perror("user2: k_recv");
            fclose(fp);
            k_close(sockfd);
            exit(1);
        }
        printf("User2: received %d bytes\n", n);
        if (memcmp(buffer, "$", 1) == 0)
        {
            printf("User2: EOF marker received\n");
            break;
        }
        fwrite(buffer, 1, n, fp);
        fflush(fp);
    }
    fclose(fp);
    k_close(sockfd);
}