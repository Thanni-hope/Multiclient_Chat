#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <sys/select.h>

#define MAX_CLIENTS 10
#define BUFFER_SIZE 1024
#define NAME_SIZE 32

struct Client {
    int fd;
    char name[NAME_SIZE];
};

int main() {
    int server_fd;
    struct Client clients[MAX_CLIENTS];
    struct sockaddr_in server_addr;
    fd_set read_fds;
    char buffer[BUFFER_SIZE];

    // init clients
    for (int i = 0; i < MAX_CLIENTS; i++)
        clients[i].fd = -1;

    server_fd = socket(AF_INET, SOCK_STREAM, 0);

    // allow quick port reuse
    int opt = 1;
    setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    server_addr.sin_family = AF_INET;
    server_addr.sin_port = htons(8080);
    server_addr.sin_addr.s_addr = INADDR_ANY;

    bind(server_fd, (struct sockaddr*)&server_addr, sizeof(server_addr));
    listen(server_fd, 5);

    printf("[SERVER] Chat server running on port 8080...\n");

    while (1) {
        FD_ZERO(&read_fds);
        FD_SET(server_fd, &read_fds);
        int max_fd = server_fd;

        // add clients to fd_set
        for (int i = 0; i < MAX_CLIENTS; i++) {
            if (clients[i].fd != -1) {
                FD_SET(clients[i].fd, &read_fds);
                if (clients[i].fd > max_fd)
                    max_fd = clients[i].fd;
            }
        }

        select(max_fd + 1, &read_fds, NULL, NULL, NULL);

        // new connection
        if (FD_ISSET(server_fd, &read_fds)) {
            int new_client = accept(server_fd, NULL, NULL);

            for (int i = 0; i < MAX_CLIENTS; i++) {
                if (clients[i].fd == -1) {
                    clients[i].fd = new_client;
                    strcpy(clients[i].name, "guest");

                    printf("[SERVER] New client connected as guest | fd=%d\n", new_client);

                    char join_msg[BUFFER_SIZE];
                    snprintf(join_msg, sizeof(join_msg),
                             "A new user joined as guest\n");

                    for (int j = 0; j < MAX_CLIENTS; j++) {
                        if (clients[j].fd != -1 && clients[j].fd != new_client) {
                            send(clients[j].fd, join_msg, strlen(join_msg), 0);
                        }
                    }
                    break;
                }
            }
        }

        // existing clients
        for (int i = 0; i < MAX_CLIENTS; i++) {
            int fd = clients[i].fd;

            if (fd != -1 && FD_ISSET(fd, &read_fds)) {
                int bytes = recv(fd, buffer, BUFFER_SIZE - 1, 0);

                // force disconnect (telnet closed / ctrl+] quit)
                if (bytes <= 0) {
                    char leave_msg[BUFFER_SIZE];
                    snprintf(leave_msg, sizeof(leave_msg),
                             "%s has left the chat.\n", clients[i].name);

                    for (int j = 0; j < MAX_CLIENTS; j++) {
                        if (clients[j].fd != -1 && clients[j].fd != fd) {
                            send(clients[j].fd, leave_msg, strlen(leave_msg), 0);
                        }
                    }

                    printf("[SERVER] %s left the chat (connection closed)\n",
                           clients[i].name);
                    close(fd);
                    clients[i].fd = -1;
                } else {
                    buffer[bytes] = '\0';

                    // /quit
                    if (strncmp(buffer, "/quit", 5) == 0) {
                        char leave_msg[BUFFER_SIZE];
                        snprintf(leave_msg, sizeof(leave_msg),
                                 "%s has left the chat.\n", clients[i].name);

                        for (int j = 0; j < MAX_CLIENTS; j++) {
                            if (clients[j].fd != -1 && clients[j].fd != fd) {
                                send(clients[j].fd, leave_msg,
                                     strlen(leave_msg), 0);
                            }
                        }

                        printf("[SERVER] %s left the chat using /quit\n",
                               clients[i].name);
                        close(fd);
                        clients[i].fd = -1;
                        continue;
                    }

                    // /nick newname
                    if (strncmp(buffer, "/nick ", 6) == 0) {
                        char oldname[NAME_SIZE];
                        char newname[NAME_SIZE];

                        strcpy(oldname, clients[i].name);
                        sscanf(buffer + 6, "%s", newname);
                        strcpy(clients[i].name, newname);

                        printf("[SERVER] User renamed: %s -> %s\n",
                               oldname, newname);

                        char notify[BUFFER_SIZE];
                        snprintf(notify, sizeof(notify),
                                 "User %s is now known as %s\n",
                                 oldname, newname);

                        for (int j = 0; j < MAX_CLIENTS; j++) {
                            if (clients[j].fd != -1) {
                                send(clients[j].fd, notify,
                                     strlen(notify), 0);
                            }
                        }
                        continue;
                    }

                    // /list
                    if (strncmp(buffer, "/list", 5) == 0) {
                        char list[BUFFER_SIZE] = "Online users:\n";
                        for (int j = 0; j < MAX_CLIENTS; j++) {
                            if (clients[j].fd != -1) {
                                strcat(list, clients[j].name);
                                strcat(list, "\n");
                            }
                        }
                        send(fd, list, strlen(list), 0);
                        continue;
                    }

                    // /msg <user> <message>
                    if (strncmp(buffer, "/msg ", 5) == 0) {
                        char target[NAME_SIZE];
                        char *p = buffer + 5;

                        // first token after /msg is username
                        if (sscanf(p, "%s", target) != 1) {
                            const char *usage =
                                "Usage: /msg <user> <message>\n";
                            send(fd, usage, strlen(usage), 0);
                            continue;
                        }

                        // move pointer to after username
                        char *body = strchr(p, ' ');
                        if (!body || *(body + 1) == '\0') {
                            const char *usage =
                                "Usage: /msg <user> <message>\n";
                            send(fd, usage, strlen(usage), 0);
                            continue;
                        }
                        body++; // skip space

                        // find target user
                        int target_index = -1;
                        for (int j = 0; j < MAX_CLIENTS; j++) {
                            if (clients[j].fd != -1 &&
                                strcmp(clients[j].name, target) == 0) {
                                target_index = j;
                                break;
                            }
                        }

                        if (target_index == -1) {
                            const char *not_found = "User not found\n";
                            send(fd, not_found, strlen(not_found), 0);
                        } else {
                            char pm[BUFFER_SIZE];
                            snprintf(pm, sizeof(pm),
                                     "[PM from %s] %s",
                                     clients[i].name, body);
                            send(clients[target_index].fd,
                                 pm, strlen(pm), 0);

                            printf("[SERVER] PM %s -> %s: %s\n",
                                   clients[i].name,
                                   clients[target_index].name,
                                   body);
                        }
                        continue;
                    }

                    // normal broadcast
                    char msg[BUFFER_SIZE];
                    snprintf(msg, sizeof(msg), "%s: %s",
                             clients[i].name, buffer);

                    for (int j = 0; j < MAX_CLIENTS; j++) {
                        if (clients[j].fd != -1 && clients[j].fd != fd) {
                            send(clients[j].fd, msg, strlen(msg), 0);
                        }
                    }
                }
            }
        }
    }

    return 0;
}
