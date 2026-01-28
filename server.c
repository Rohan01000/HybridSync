#include<stdio.h>
#include<string.h>
#include<pthread.h>
#include<unistd.h>
#include<arpa/inet.h>
#include<stdlib.h>
#include<mysql/mysql.h>
#include<errno.h>
#include<signal.h>
#include <stdbool.h>
#include <ctype.h>


#define PORT 8080
#define BUFSIZE 2048
#define MAX_CLIENTS 10

typedef struct
{
    struct sockaddr_in addr;
    int sockfd;
    int uid;
    char username[32];
    bool login;
    int is_admin;
    bool isreader;
    bool iswriter;

}client_t ;

client_t *clients[MAX_CLIENTS];
pthread_mutex_t client_mutex=PTHREAD_MUTEX_INITIALIZER;


pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;    
pthread_mutex_t rw_mutex = PTHREAD_MUTEX_INITIALIZER;  
int read_count = 0; 
int writer_present=0;

static _Atomic unsigned int uid_counter =1;    

void queue_add(client_t *cl){
    pthread_mutex_lock(&client_mutex);
    
    for(int i=0;i<MAX_CLIENTS;i++){
        if(!clients[i]){
            clients[i]=cl;
            break;
        }
    }
    pthread_mutex_unlock(&client_mutex);
}

void queue_remove(int uid){
    pthread_mutex_lock(&client_mutex);
    
    for(int i=0;i<MAX_CLIENTS;i++){
        if(clients[i] && clients[i]->uid==uid){
            clients[i]->login=false;
            clients[i]=NULL;
            break;
        }
    }
    pthread_mutex_unlock(&client_mutex);
}

void block_user(client_t *cli,char *username,MYSQL *conn){
    char query[256];

    username[strcspn(username, "\r\n")] = '\0';
    cli->username[strcspn(cli->username, "\r\n")] = '\0';

    snprintf(query,sizeof(query),"INSERT INTO user_blocks(sender_id,receiver_id) VALUES((SELECT id FROM users WHERE username = '%s'), (SELECT id FROM users WHERE username='%s')) ",cli->username,username);

    if(mysql_query(conn,query)){
        char msg[BUFSIZE];
        snprintf(msg,sizeof(msg),"Failed to block user %s\n",username);
        send(cli->sockfd,msg,strlen(msg),0);
    }
    else{
        char msg[BUFSIZE];
        snprintf(msg,sizeof(msg),"USER %s blocked Successfully\n",username);
        send(cli->sockfd,msg,strlen(msg),0);
    }
}

void unblock_user(client_t *cli,char *username,MYSQL *conn){
    
    char query[256];
    snprintf(query, sizeof(query),
        "DELETE FROM user_blocks WHERE sender_id=(SELECT id FROM users WHERE username='%s') AND receiver_id=(SELECT id FROM users WHERE username='%s')",
        cli->username, username);
    if(mysql_query(conn, query) == 0) {
        char msg[BUFSIZE];
        snprintf(msg, sizeof(msg), "User %s has been unblocked successfully\n", username);
        send(cli->sockfd, msg, strlen(msg), 0);
    }


}

void send_msg(MYSQL *conn, char *recipient, char *msg, char *sender, client_t *cli) {

    int online = 0;
    
    char query[512];
    
    sender[strcspn(sender, "\r\n")] = '\0';
    recipient[strcspn(recipient, "\r\n")] = '\0';


    snprintf(query,sizeof(query),"SELECT 1 FROM user_blocks WHERE sender_id =(SELECT id from users WHERE username='%s') AND receiver_id =(SELECT id from users WHERE username='%s') LIMIT 1",recipient,sender);

    if(mysql_query(conn,query)==0){
        MYSQL_RES *res = mysql_store_result(conn);
        if(res && mysql_num_rows(res)>0){
            char buffer[BUFSIZE];
            snprintf(buffer,BUFSIZE,"You cannot send text to %s You are Blocked!!\n",recipient);
            send(cli->sockfd,buffer,strlen(buffer),0);
            mysql_free_result(res);
            return;
        }
        mysql_free_result(res);
    }

    pthread_mutex_lock(&client_mutex);

    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (clients[i] && strcmp(clients[i]->username, recipient) == 0) {
            online = 1;
            char buffer[BUFSIZE];
            snprintf(buffer, BUFSIZE, "%s : %s", sender, msg);
            write(clients[i]->sockfd, buffer, strlen(buffer));
            break;
        }
    }
    pthread_mutex_unlock(&client_mutex);


    snprintf(query, sizeof(query), "SELECT id FROM users WHERE username='%s' LIMIT 1", recipient);

    if (mysql_query(conn, query)) {
        fprintf(stderr, "[DB ERROR] %s\n", mysql_error(conn));
        return;
    }

    MYSQL_RES *res = mysql_store_result(conn);
    if (mysql_num_rows(res) == 0) {
        mysql_free_result(res);
        pthread_mutex_lock(&client_mutex);
        for (int i = 0; i < MAX_CLIENTS; i++) {
            if (clients[i] && strcmp(clients[i]->username, sender) == 0) {
                char buffer[BUFSIZE];
                snprintf(buffer, BUFSIZE, "Recipient '%s' does not exist!\n", recipient);
                write(clients[i]->sockfd, buffer, strlen(buffer));
                break;
            }
        }
        pthread_mutex_unlock(&client_mutex);
        return;
    }
    mysql_free_result(res);

    snprintf(query, sizeof(query),
             "INSERT INTO messages (sender_id, receiver_id, message) "
             "VALUES ((SELECT id FROM users WHERE username='%s'), "
             "(SELECT id FROM users WHERE username='%s'), '%s')",
             sender, recipient, msg);

    if (mysql_query(conn, query)) {
        fprintf(stderr, "[DB ERROR] %s\n", mysql_error(conn));
    } else {
        printf("[DB] Stored message from %s -> %s: %s\n", sender, recipient, msg);
    }

    if (!online) {
        pthread_mutex_lock(&client_mutex);
        for (int i = 0; i < MAX_CLIENTS; i++) {
            if (clients[i] && strcmp(clients[i]->username, sender) == 0) {
                char buffer[BUFSIZE];
                snprintf(buffer, BUFSIZE, "[SERVER] %s is offline, message stored\n", recipient);
                write(clients[i]->sockfd, buffer, strlen(buffer));
                break;
            }
        }
        pthread_mutex_unlock(&client_mutex);
    }
}




void notify_all(char *message, int exclude_uid) {
    pthread_mutex_lock(&client_mutex);
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (clients[i] && clients[i]->uid != exclude_uid) {
            send(clients[i]->sockfd, message, strlen(message), 0);
        }
    }
    pthread_mutex_unlock(&client_mutex);
}

int recv_line(int sock,char *buf,int max_len){
    int i=0;
    char c;

    while(i<max_len-1){
        int n=recv(sock,&c,1,0);
        if(n<=0) 
        return n;
        if(c=='\n') break;
        buf[i++]=c;
    }
    buf[i]='\0';
    return i;
}

void sendblockusers(MYSQL *conn) {
    char query[1024];
    char message[1024]={0};
    strcpy(message, "\\blockedusers ");

    if (mysql_query(conn, "SELECT username FROM users WHERE id IN (SELECT user_id FROM blocked_users)")) {
        fprintf(stderr, "[DB ERROR] %s\n", mysql_error(conn));
        return;
    }

    MYSQL_RES *res = mysql_store_result(conn);
    if (!res) return;

    MYSQL_ROW row;
    int first = 1;
    while ((row = mysql_fetch_row(res))) {
        if (!first) strcat(message, ",");
        strcat(message, row[0]);
        first = 0;
    }
    mysql_free_result(res);

    strcat(message, "\n");  

    pthread_mutex_lock(&client_mutex);
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (clients[i] && clients[i]->login && clients[i]->is_admin == 1) {
            send(clients[i]->sockfd, message, strlen(message), 0);
            send(clients[i]->sockfd, "\n",1, 0);
        }
    }
    pthread_mutex_unlock(&client_mutex);
}


void sendtoAdmin() {

    char message[1024]={0};
    strcpy(message, "\\onlineusers ");
    pthread_mutex_lock(&client_mutex);
    
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if(clients[i] && clients[i]->login){
            strcat(message, clients[i]->username);
            strcat(message, ",");
        }
    }
    pthread_mutex_unlock(&client_mutex);

    int len = strlen(message);
    if (len > 0 && message[len - 1] == ',') {
        message[len - 1] = '\0';
    }

    pthread_mutex_lock(&client_mutex);
    for(int i=0;i<MAX_CLIENTS;i++){
        if(clients[i] && clients[i]->login && clients[i]->is_admin){
            send(clients[i]->sockfd, message, strlen(message), 0);
            send(clients[i]->sockfd, "\n",1, 0);
            
        }
    }
    pthread_mutex_unlock(&client_mutex);

}

void handle_disconnect(client_t *cli, MYSQL *conn) {
    if (!cli) return;

    printf("[SERVER] Disconnecting user: %s (UID %d)\n", cli->username, cli->uid);

    if (cli->isreader) {
        pthread_mutex_lock(&mutex);
        read_count--;
        if (read_count == 0){
            pthread_mutex_unlock(&rw_mutex); 
        }
        pthread_mutex_unlock(&mutex);
    }
    else if (cli->iswriter) {
        pthread_mutex_lock(&mutex);
        writer_present = 0;
        pthread_mutex_unlock(&rw_mutex);
        pthread_mutex_unlock(&mutex);
    }


    char notify_msg[BUFSIZE];
    snprintf(notify_msg, BUFSIZE, "[SERVER]: User %s has disconnected\n", cli->username);
    notify_all(notify_msg, cli->uid);

    close(cli->sockfd);
    queue_remove(cli->uid);
    sendtoAdmin();

    printf("[DEBUG] User %s disconnected and resources freed.\n", cli->username);

}

void offline_messages(client_t *cli,MYSQL *conn){
    char query[1024];
    char msg[1024];
    MYSQL_RES *res;
    MYSQL_ROW row;

    snprintf(query, sizeof(query), "SELECT u.username, m.message, m.sent_at FROM messages m JOIN users u ON m.sender_id = u.id WHERE m.receiver_id=%d OR m.sender_id = %d ORDER BY m.sent_at ASC", cli->uid,cli->uid);


    if (mysql_query(conn, query) == 0) {
        res = mysql_store_result(conn);
        while ((row = mysql_fetch_row(res))) {
            char offline_msg[BUFSIZE];
            snprintf(offline_msg, sizeof(offline_msg)-1, "OFFLINE_MSG %s : %s\n", row[0], row[1]); 
            send(cli->sockfd, offline_msg, strlen(offline_msg), 0);
        }
        mysql_free_result(res);
    }

    send(cli->sockfd, "__OFFLINE_END__\n", strlen("__OFFLINE_END__\n"), 0);

}

void *handle_client(void *args){

    client_t  *cli=(client_t *) args;
    MYSQL *conn=mysql_init(NULL);
    if(conn==NULL){
        fprintf(stderr,"mysql_init() failed\n");
        exit(1);
    }

    if(!mysql_real_connect(conn,"localhost","root","Rohan123","chat_app",0,NULL,0)){
        fprintf(stderr,"MYSQL CONNECTION FAILED\n");
        close(cli->sockfd);
        free(cli);
        pthread_exit(NULL);
    }
    char query[512];


    printf("Connected to MySQL database\n");

    char username[32];
    char password[32];
    char role[32];
    char buffer[BUFSIZE];

    MYSQL_RES *res;
    MYSQL_ROW row;

    char* info="Do You Want To:\n1.Sign Up\n2.Login\n";
    send(cli->sockfd,info,strlen(info),0);

    if(recv_line(cli->sockfd, buffer, sizeof(buffer))<=0){
    close(cli->sockfd);
    free(cli);
    pthread_exit(NULL);
    
    }

    if(buffer[0]=='1'){
        info="Enter Your Username\n";
        send(cli->sockfd,info,strlen(info),0);
        if (recv_line(cli->sockfd, username, sizeof(username)) <= 0) {
            close(cli->sockfd);
            free(cli);
            pthread_exit(NULL);
        }
        info="Enter Your Password\n";
        send(cli->sockfd,info,strlen(info),0);
        if (recv_line(cli->sockfd, password, sizeof(password)) <= 0) {
            close(cli->sockfd);
            free(cli);
            pthread_exit(NULL);
        }
        info="Enter Your Role\n";
        send(cli->sockfd,info,strlen(info),0);
        if (recv_line(cli->sockfd, role, sizeof(role)) <= 0) {
            close(cli->sockfd);
            free(cli);
            pthread_exit(NULL);
        }

        snprintf(query, sizeof(query), "SELECT id FROM users WHERE username='%s' LIMIT 1", username);
        if(mysql_query(conn, query)) {
            fprintf(stderr, "[DB ERROR] %s\n", mysql_error(conn));
            close(cli->sockfd);
            free(cli);
            pthread_exit(NULL);
        }

        MYSQL_RES *res = mysql_store_result(conn);
        if(mysql_num_rows(res) > 0) {
            char *msg = "Username already taken. Try another.\n";
            send(cli->sockfd, msg, strlen(msg), 0);
            mysql_free_result(res);
            close(cli->sockfd);
            free(cli);
            pthread_exit(NULL);
        }
        mysql_free_result(res);

        snprintf(query,sizeof(query),
                "INSERT INTO users (username,password) VALUES ('%s','%s')", username, password);

        if(mysql_query(conn, query)) {
            fprintf(stderr, "[DB ERROR] %s\n", mysql_error(conn));
            close(cli->sockfd);
            free(cli);
            pthread_exit(NULL);
        }

        cli->uid = (int) mysql_insert_id(conn);
        strcpy(cli->username, username);


        char *msg="You are Signed Up Enjoy Texting!!\n";
        send(cli->sockfd,msg,strlen(msg),0);
        cli->login=true;
        cli->is_admin=0;
            for (int i = 0; role[i]; i++) {
                role[i] = tolower(role[i]);
        }

        

        sendtoAdmin();
    }

    else if(buffer[0]=='2'){

        info="Enter Your Username\n";
        send(cli->sockfd,info,strlen(info),0);
        if (recv_line(cli->sockfd, username, sizeof(username)) <= 0) {
            close(cli->sockfd);
            free(cli);
            pthread_exit(NULL);
        }
        info="Enter Your Password\n";
        send(cli->sockfd,info,strlen(info),0);
        if (recv_line(cli->sockfd, password, sizeof(password)) <= 0) {
            close(cli->sockfd);
            free(cli);
            pthread_exit(NULL);
        }
        
        info="Enter Your Role\n";
        send(cli->sockfd,info,strlen(info),0);
        if (recv_line(cli->sockfd, role, sizeof(role)) <= 0) {
            close(cli->sockfd);
            free(cli);
            pthread_exit(NULL);
        }

    username[strcspn(username, "\r\n")] = '\0';
    password[strcspn(password, "\r\n")] = '\0';
    role[strcspn(role, "\r\n")] = '\0';

    snprintf(query,sizeof(query),"SELECT e.id FROM blocked_users as e JOIN users AS u ON u.id = e.id WHERE u.username='%s' AND u.password='%s' LIMIT 1",username,password);

    if(mysql_query(conn, query)) {
    fprintf(stderr, "[DB ERROR] %s\n", mysql_error(conn));
    close(cli->sockfd);
    free(cli);
    pthread_exit(NULL);
    }

    res=mysql_store_result(conn);

    if(mysql_num_rows(res)>0){
        char *msg="You are BLOCKED!!\n";
        send(cli->sockfd,msg,strlen(msg),0);
        close(cli->sockfd);
        free(cli);
        pthread_exit(NULL);
        exit(1);
    }

    mysql_free_result(res);
        
    

    printf("[DEBUG] Received credentials -> Username: '%s', Password: '%s'\n", username, password);


   
    
    snprintf(query,sizeof(query),"SELECT id FROM users WHERE username='%s' AND password='%s' LIMIT 1",username,password  );
    if(mysql_query(conn,query)){
        fprintf(stderr,"MYSQL QUERY ERROR\n");
        close(cli->sockfd);
        free(cli);
        pthread_exit(NULL);
        exit(1);
    }

    res=mysql_store_result(conn);
    
    if(mysql_num_rows(res)==0){
        char *msg ="Auth Failed Closing\n";

        write(cli->sockfd,msg,strlen(msg));
        close(cli->sockfd);
        free(cli);
        mysql_free_result(res);
        pthread_exit(NULL);

    }
    
    
    row=mysql_fetch_row(res);
    cli->uid=atoi(row[0]);
    strcpy(cli->username,username);
    mysql_free_result(res);

    snprintf(query, sizeof(query),
         "SELECT id, is_admin FROM users WHERE username='%s' AND password='%s' LIMIT 1",
         username, password);

    if(mysql_query(conn, query)) {
        fprintf(stderr, "[DB ERROR] %s\n", mysql_error(conn));
        close(cli->sockfd);
        free(cli);
        pthread_exit(NULL);
    }

    res = mysql_store_result(conn);

    if(mysql_num_rows(res) == 0){
        char *msg = "Auth Failed\n";
        send(cli->sockfd, msg, strlen(msg), 0);
        close(cli->sockfd);
        free(cli);
        mysql_free_result(res);
        pthread_exit(NULL);
    }

    row = mysql_fetch_row(res);
    cli->uid = atoi(row[0]);
    int is_admin = atoi(row[1]);
    strcpy(cli->username, username);
    mysql_free_result(res);




   

    if(is_admin == 1){
        char *msg = "__ADMIN__\n";
        send(cli->sockfd, msg, strlen(msg), 0);
        cli->login = true;
        cli->is_admin=1;
        sendtoAdmin();
    }
    else{

        
        char *msg="You are Logged In!!\n";
        send(cli->sockfd,msg,strlen(msg),0);
        cli->login=true;
        cli->is_admin=0;
        sendtoAdmin();

    }
    }

    for (int i = 0; role[i]; i++) {
        role[i] = tolower(role[i]);
    }
    if(cli->is_admin==0){
     if (strcmp(role, "reader") == 0) {
        pthread_mutex_lock(&mutex);
        while (writer_present == 1) {
            pthread_mutex_unlock(&mutex);
            char msg[] = "[SERVER] Writer is present. Waiting...\n";
            send(cli->sockfd, msg, strlen(msg), 0);
            sleep(2); 
            pthread_mutex_lock(&mutex);

        }

        read_count++;
        if (read_count == 1)
            pthread_mutex_lock(&rw_mutex);
        cli->isreader = true;
        cli->iswriter = false;
        pthread_mutex_unlock(&mutex);
        send(cli->sockfd, "ACCESS_GRANTED\n", strlen("ACCESS_GRANTED\n"), 0);
        printf("[ACCESS] User %s granted READER access\n", cli->username);
            
    }
    else if (strcmp(role, "writer") == 0) {
        pthread_mutex_lock(&mutex);
        
        while (read_count > 0 || writer_present == 1) {
                pthread_mutex_unlock(&mutex);
                send(cli->sockfd, "WAIT_WRITER\n", strlen("WAIT_WRITER\n"), 0);
                sleep(1); 
                pthread_mutex_lock(&mutex);
        }
        writer_present = 1; 
        
        pthread_mutex_unlock(&mutex); 
        pthread_mutex_lock(&rw_mutex);
        
        cli->isreader = false;
        cli->iswriter = true;
        send(cli->sockfd, "ACCESS_GRANTED\n", strlen("ACCESS_GRANTED\n"), 0);
        printf("[ACCESS] User %s granted WRITER access\n", cli->username);
    }

    }
        sendblockusers(conn);
    

    snprintf(query, sizeof(query), "SELECT u.username, m.message, m.sent_at FROM messages m JOIN users u ON m.sender_id = u.id WHERE m.receiver_id=%d OR m.sender_id = %d ORDER BY m.sent_at ASC", cli->uid,cli->uid);

    if (cli->login && cli->isreader) {
        char msg[] = "[SERVER] Reader mode enabled. You can only view messages.\n";
        send(cli->sockfd, msg, strlen(msg), 0);

        offline_messages(cli, conn);

        while (1) {
            char temp[BUFSIZE];
            int len = recv_line(cli->sockfd, temp, sizeof(temp) - 1);

            if (len > 0) {
                char warn[] = "[SERVER] You cannot send messages in Reader mode.\n";
                send(cli->sockfd, warn, strlen(warn), 0);
            } 
            else if (len == 0) {
                printf("[-] Reader %s disconnected\n", cli->username);

                pthread_mutex_lock(&mutex);
                read_count--;
                if (read_count == 0) {
                    pthread_mutex_unlock(&rw_mutex);
                }
                pthread_mutex_unlock(&mutex);

                cli->isreader = false;

                close(cli->sockfd);
                queue_remove(cli->uid);
                free(cli);
                pthread_exit(NULL);
            }

            usleep(100000); 
        }
    }

    printf("[+] User %s (UID) %d connected\n",username,cli->uid);
    fflush(stdout);

    char notify_msg[BUFSIZE];
    snprintf(notify_msg, BUFSIZE, "[SERVER]: User %s is online\n", cli->username);
    notify_all(notify_msg, cli->uid);

    
   if(cli->login && cli->iswriter){
        send(cli->sockfd, "__OFFLINE_END__\n", strlen("__OFFLINE_END__\n"), 0);

        while(1){
            char recipient[32]; 
            char message[BUFSIZE]; 
            
            int len = recv_line(cli->sockfd, recipient, sizeof(recipient) - 1);
            
            if (len <= 0) {
                printf("[DEBUG] Writer %s disconnected on recipient read (len: %d)\n", cli->username, len);
                handle_disconnect(cli, conn); 
                pthread_exit(NULL);       
            }
            
            if(cli->login && strncmp(recipient, "/unblock ", 9) == 0) {
                unblock_user(cli, recipient + 9, conn);
                continue;
            }
            
            if(cli->login && strncmp(recipient, "/block ", 7) == 0){
                block_user(cli, recipient + 7, conn);
                continue; 
            }
            
            if (strcmp(recipient, "\\logout") == 0) {
                printf("[DEBUG] Client requested logout\n");
                handle_disconnect(cli, conn);
                pthread_exit(NULL);
            }

            int len2 = recv_line(cli->sockfd, message, sizeof(message) - 1);
            
            if (len2 <= 0) {
                printf("[DEBUG] Writer %s disconnected on message read (len: %d)\n", cli->username, len2);
                handle_disconnect(cli, conn); 
                pthread_exit(NULL);          
            }
            
            if(cli->login){
                send_msg(conn, recipient, message, cli->username, cli);
            }
            else{
                char *msg = "You are not Logged in\n";
                write(cli->sockfd, msg, strlen(msg));
                queue_remove(cli->uid);
            }
        }
    }
        printf("[-] User %s (UID) %d disconnected",username,cli->uid);
    fflush(stdout);
    
    snprintf(notify_msg, BUFSIZE, "[SERVER]: User %s has disconnected\n", cli->username);
    notify_all(notify_msg, cli->uid);

    
    
    close(cli->sockfd);
    sendtoAdmin();
    queue_remove(cli->uid);
    free(cli);
    pthread_detach(pthread_self());
    return NULL;

}



int main(){
    int serverfd,newsock;

    struct sockaddr_in server_addr,client_addr;
    pthread_t tid;
    
    signal(SIGPIPE,SIG_IGN);

    serverfd =socket(AF_INET,SOCK_STREAM,0);

    server_addr.sin_family=AF_INET;
    server_addr.sin_addr.s_addr=INADDR_ANY;
    server_addr.sin_port=htons(PORT);
    
    bind(serverfd,(struct sockaddr*)&server_addr,sizeof(server_addr));
    
    listen(serverfd,10);
    
    printf("Server started on PORT %d\n",PORT);
    
    while(1){
        socklen_t addr_size;
        addr_size=sizeof(client_addr);
        newsock=accept(serverfd,(struct sockaddr*)&client_addr,&addr_size);

        if(newsock < 0){
            perror("accept failed");
            continue;
        }

        pthread_mutex_lock(&client_mutex);
        int client_count = 0;
        for (int i = 0; i < MAX_CLIENTS; i++)
            if (clients[i]) client_count++;
        pthread_mutex_unlock(&client_mutex);

        if(client_count>=MAX_CLIENTS){
            char *msg="SERVER FULL!!!! TRY LATER\n";
            write(newsock,msg,strlen(msg));
            close(newsock);
            continue;
        }

        client_t *cli= (client_t*) malloc(sizeof(client_t));
        cli->addr=client_addr;
        cli->sockfd=newsock;
        cli->login=false;  
        cli->uid=uid_counter++;
        cli->is_admin = 0;
        cli->isreader = false;
        cli->iswriter = false;

        queue_add(cli);
        pthread_create(&tid,NULL,&handle_client,(void *)cli);

    }

    return 0;
    
}