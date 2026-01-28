#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <pthread.h>
#include <signal.h>  

#define PORT 8080
#define BUFFER_SIZE 2048

int sockfd;
int offline_done = 0; 

void sigint_handler(int sig) {
    (void)sig;
    const char *logout = "\\logout\n";
    if (sockfd > 0) {
        send(sockfd, logout, strlen(logout), 0);  
        shutdown(sockfd, SHUT_RDWR);              
        close(sockfd);
    }
    printf("\nClient exiting (sent logout).\n");
    exit(0);
}

void *recv_handler(void *arg) {
    char buf[BUFFER_SIZE];

    while (1) {
        int n = recv(sockfd, buf, BUFFER_SIZE - 1, 0);
        if (n <= 0) {
            printf("\nDisconnected from server.\n");
            exit(0);
        }
        buf[n] = '\0';

        if (!offline_done) {
            char *marker = strstr(buf, "__OFFLINE_END__");
            if (marker) {
                offline_done = 1;
                *marker = '\0'; 
            }
        }

        printf("%s", buf);
        if (offline_done) {
            printf("\n> ");  
        }
        fflush(stdout);
    }
}

void send_input() {
    char input[BUFFER_SIZE];
    if (fgets(input, sizeof(input), stdin) == NULL) {
        printf("Input error\n");
        exit(1);
    }
    input[strcspn(input, "\r\n")] = 0; 
    send(sockfd, input, strlen(input), 0);
    send(sockfd, "\n", 1, 0); 
}

int main() {
    struct sockaddr_in server_addr;

    signal(SIGINT, sigint_handler);

    sockfd = socket(AF_INET, SOCK_STREAM, 0);
    if (sockfd < 0) {
        perror("Socket creation failed");
        exit(1);
    }

    server_addr.sin_family = AF_INET;
    server_addr.sin_port = htons(PORT);
    server_addr.sin_addr.s_addr = inet_addr("127.0.0.1");

    if (connect(sockfd, (struct sockaddr*)&server_addr, sizeof(server_addr)) < 0) {
        perror("Connect failed");
        exit(1);
    }

    char buffer[BUFFER_SIZE];


    int n = recv(sockfd, buffer, sizeof(buffer) - 1, 0);
    if (n <= 0) {
        printf("Disconnected from server.\n");
        exit(0);
    }
    buffer[n] = '\0';
    printf("%s", buffer);
    fflush(stdout);

    send_input(); 

    n = recv(sockfd, buffer, sizeof(buffer) - 1, 0);
    buffer[n] = '\0';
    printf("%s", buffer);
    fflush(stdout);

    send_input(); 

    n = recv(sockfd, buffer, sizeof(buffer) - 1, 0);
    buffer[n] = '\0';
    printf("%s", buffer);
    send_input(); 
    
    n = recv(sockfd, buffer, sizeof(buffer) - 1, 0);
    buffer[n] = '\0';
    printf("%s", buffer);
    send_input(); 

    n = recv(sockfd, buffer, sizeof(buffer) - 1, 0);
    if (n <= 0) {
        printf("Disconnected from server.\n");
        exit(0);
    }
    buffer[n] = '\0';
    printf("%s", buffer);

    if (strstr(buffer, "BLOCKED") || strstr(buffer, "Auth Failed")) {
        close(sockfd);
        exit(0);
    }

    pthread_t recv_thread;
    pthread_create(&recv_thread, NULL, recv_handler, NULL);

    while (!offline_done) {
        usleep(100000);
    }

char recipient[32], message[BUFFER_SIZE];
while (1) {
    printf("\nMenu:\n1. Send a message\n2. Block a user\n3. Unblock a user\n4. Exit\nChoice: ");
    int choice;
    if (scanf("%d", &choice) != 1) { 
        while (getchar() != '\n'); 
        continue;
    }
    getchar(); 

    if (choice == 1) {
        printf("> Recipient: ");
        if (fgets(recipient, sizeof(recipient), stdin) == NULL) continue;
        recipient[strcspn(recipient, "\r\n")] = 0;
        if (strlen(recipient) == 0) continue;

        printf("> Message: ");
        if (fgets(message, sizeof(message), stdin) == NULL) continue;
        message[strcspn(message, "\r\n")] = 0;
        if (strlen(message) == 0) continue;

        send(sockfd, recipient, strlen(recipient), 0);
        send(sockfd, "\n", 1, 0);
        send(sockfd, message, strlen(message), 0);
        send(sockfd, "\n", 1, 0);

    } else if (choice == 2) {
        char block_user[32];
        printf("Enter username to block: ");
        if (fgets(block_user, sizeof(block_user), stdin) == NULL) continue;
        block_user[strcspn(block_user, "\r\n")] = 0;
        if (strlen(block_user) == 0) continue;

        char buf[BUFFER_SIZE];
        snprintf(buf, sizeof(buf), "/block %s", block_user);
        send(sockfd, buf, strlen(buf), 0);
        send(sockfd, "\n", 1, 0);
        printf("[SERVER] Block request sent for user '%s'\n", block_user);

    }
    else if(choice==3){
        char unblock_user[32];
        printf("Enter username to unblock: ");
        if (fgets(unblock_user, sizeof(unblock_user), stdin) == NULL) continue;
        unblock_user[strcspn(unblock_user, "\r\n")] = 0;
        if (strlen(unblock_user) == 0) continue;

        char buf[BUFFER_SIZE];
        snprintf(buf, sizeof(buf), "/unblock %s", unblock_user);
        send(sockfd, buf, strlen(buf), 0);
        send(sockfd, "\n", 1, 0);
        printf("[SERVER] Unblock request sent for user '%s'\n", unblock_user);
    }
    else if (choice == 4) {
        printf("Exiting...\n");
        close(sockfd);
        exit(0);
    } else {
        printf("Invalid choice!\n");
    }
}


    close(sockfd);
    return 0;
}
