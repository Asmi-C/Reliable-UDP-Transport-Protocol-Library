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
    struct sockaddr_in client_addr;
    client_addr.sin_family = AF_INET;
    client_addr.sin_port = htons(remote_port);
    client_addr.sin_addr.s_addr = inet_addr(argv[3]);
    FILE *fp = fopen("txt2.txt", "r");
    if (!fp)
    {
        printf("File open error\n");
        exit(1);
    }
    sleep(2);
    int msg_cnt = 0;
    char buffer[MSG_SIZE];
    while (1)
    {
        int n = fread(buffer, 1, MSG_SIZE - 1, fp);
        if (n == 0)
        {
            printf("End of file reached\n");
            buffer[0] = '$'; // EOF
            n = 1;
        }
        while (1)
        {
            int r = k_sendto(sockfd, buffer, n, 0, (struct sockaddr *)&client_addr, sizeof(client_addr));
            if (r >= 0)
                break;
            if (errno == ENOSPACE || errno == ENOTBOUND)
            {
                sleep(1);
                continue;
            }
            perror("k_sendto error");
            fclose(fp);
            long long tx = k_get_txcnt(sockfd);
            printf("Total DATA transmissions: %lld\n", tx);
            printf("Messages from file: %d\n", msg_cnt);
            printf("Average transmissions per message: %.6f\n", (double)tx / msg_cnt);
            k_close(sockfd);
            exit(1);
        }
        printf("User 1: Sent %d bytes\n", n);
        if (buffer[0] != '$')
            msg_cnt++;
        if (buffer[0] == '$')
            break;
    }
    fclose(fp);
    sleep(20);
    long long tx = k_get_txcnt(sockfd);
    printf("P= %f\n", P);
    printf("Total DATA transmissions: %lld\n", tx);
    printf("Messages from file: %d\n", msg_cnt);
    printf("Average transmissions per message: %.6f\n", (double)tx / msg_cnt);
    k_close(sockfd);
}