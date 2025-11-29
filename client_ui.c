#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <pthread.h>
#include <ncurses.h>
#include <time.h>

#define BUFFER_SIZE 1024

int sockfd;
WINDOW *chat_win, *user_win, *input_win;
int chat_row = 1;

pthread_mutex_t ui_lock = PTHREAD_MUTEX_INITIALIZER;

/* ✅ TIMESTAMP PRINT */
void print_with_time(const char *msg, int color_pair) {
    time_t now = time(NULL);
    struct tm *t = localtime(&now);
    char timebuf[16];
    strftime(timebuf, sizeof(timebuf), "[%H:%M:%S]", t);

    int max_y, max_x;
    getmaxyx(chat_win, max_y, max_x);

    pthread_mutex_lock(&ui_lock);

    wattron(chat_win, COLOR_PAIR(color_pair));
    mvwprintw(chat_win, chat_row++, 1, "%s %s", timebuf, msg);
    wattroff(chat_win, COLOR_PAIR(color_pair));

    if (chat_row >= max_y - 1) {
        wscrl(chat_win, 1);
        chat_row = max_y - 2;
    }

    wrefresh(chat_win);

    pthread_mutex_unlock(&ui_lock);
}

/* ✅ USER LIST AUTO REFRESH THREAD */
void *user_refresh_thread(void *arg) {
    while (1) {
        sleep(3);
        send(sockfd, "/list\n", 6, 0);
    }
}

/* ✅ RECEIVE THREAD */
void *recv_thread(void *arg) {
    char buffer[BUFFER_SIZE];

    while (1) {
        int bytes = recv(sockfd, buffer, BUFFER_SIZE - 1, 0);
        if (bytes <= 0) {
            print_with_time("[DISCONNECTED]", 5);
            endwin();
            exit(0);
        }

        buffer[bytes] = '\0';

        /* ✅ USERS PANEL UPDATE (CURSOR SAFE) */
        if (strncmp(buffer, "Online users:", 13) == 0) {
            int save_y, save_x;

            pthread_mutex_lock(&ui_lock);
            getyx(input_win, save_y, save_x);

            werase(user_win);
            box(user_win, 0, 0);
            mvwprintw(user_win, 0, 2, " Users ");

            char *line = strtok(buffer, "\n");
            int y = 1;
            while ((line = strtok(NULL, "\n")) != NULL) {
                mvwprintw(user_win, y++, 1, "%s", line);
            }

            wrefresh(user_win);

            wmove(input_win, save_y, save_x);
            wrefresh(input_win);

            pthread_mutex_unlock(&ui_lock);
        }
        else {
            if (strstr(buffer, "[PM") != NULL)
                print_with_time(buffer, 3);   // Private
            else if (strstr(buffer, "joined") || strstr(buffer, "left"))
                print_with_time(buffer, 4);   // Server
            else
                print_with_time(buffer, 2);   // Public
        }
    }
}

/* ✅ SEND THREAD */
void *send_thread(void *arg) {
    char buffer[BUFFER_SIZE];

    while (1) {
        pthread_mutex_lock(&ui_lock);

        werase(input_win);
        box(input_win, 0, 0);
        mvwprintw(input_win, 0, 2, " Input ");
        mvwprintw(input_win, 1, 1, "You> ");
        wmove(input_win, 1, 6);
        wrefresh(input_win);

        pthread_mutex_unlock(&ui_lock);

        echo();
        wgetnstr(input_win, buffer, BUFFER_SIZE - 1);
        noecho();

        strcat(buffer, "\n");
        send(sockfd, buffer, strlen(buffer), 0);

        /* ✅ SHOW OWN MESSAGE */
        if (buffer[0] != '/' || strncmp(buffer, "/msg", 4) == 0) {
            char selfmsg[BUFFER_SIZE];
            sprintf(selfmsg, "You: %s", buffer);
            print_with_time(selfmsg, 1);
        }

        if (strncmp(buffer, "/quit", 5) == 0) {
            endwin();
            close(sockfd);
            exit(0);
        }
    }
}

int main() {
    struct sockaddr_in server_addr;
    pthread_t recv_t, send_t, refresh_t;

    /* ✅ NCURSES INIT */
    initscr();
    cbreak();
    noecho();
    curs_set(1);

    start_color();
    use_default_colors();
    init_pair(1, COLOR_GREEN,  -1);  // You
    init_pair(2, COLOR_WHITE,  -1);  // Public
    init_pair(3, COLOR_YELLOW, -1);  // Private
    init_pair(4, COLOR_CYAN,   -1);  // Server
    init_pair(5, COLOR_RED,    -1);  // Error

    int height, width;
    getmaxyx(stdscr, height, width);

    chat_win  = newwin(height - 4, width - 20, 0, 0);
    user_win  = newwin(height - 4, 20, 0, width - 20);
    input_win = newwin(4, width, height - 4, 0);

    scrollok(chat_win, TRUE);

    box(chat_win, 0, 0);
    box(user_win, 0, 0);
    box(input_win, 0, 0);

    mvwprintw(chat_win, 0, 2, " Chat ");
    mvwprintw(user_win, 0, 2, " Users ");
    mvwprintw(input_win, 0, 2, " Input ");

    wrefresh(chat_win);
    wrefresh(user_win);
    wrefresh(input_win);

    /* ✅ SOCKET */
    sockfd = socket(AF_INET, SOCK_STREAM, 0);

    server_addr.sin_family = AF_INET;
    server_addr.sin_port = htons(8080);
    server_addr.sin_addr.s_addr = inet_addr("127.0.0.1");

    if (connect(sockfd, (struct sockaddr *)&server_addr,
                sizeof(server_addr)) < 0) {
        mvwprintw(chat_win, 1, 1, "Connection failed");
        wrefresh(chat_win);
        getch();
        endwin();
        return 1;
    }

    print_with_time("Connected to server...", 4);

    pthread_create(&recv_t, NULL, recv_thread, NULL);
    pthread_create(&send_t, NULL, send_thread, NULL);
    pthread_create(&refresh_t, NULL, user_refresh_thread, NULL);

    pthread_join(recv_t, NULL);
    pthread_join(send_t, NULL);

    endwin();
    close(sockfd);
    return 0;
}
