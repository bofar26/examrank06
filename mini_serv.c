/* ************************************************************************** */
/*                                                                            */
/*                                                        :::      ::::::::   */
/*   mini_serv.c                                        :+:      :+:    :+:   */
/*                                                    +:+ +:+         +:+     */
/*   By: mipang <mipang@student.42.fr>              #+#  +:+       +#+        */
/*                                                +#+#+#+#+#+   +#+           */
/*   Created: 2026-12-16 17:05:45 by mipang            #+#    #+#             */
/*   Updated: 2026-12-16 17:05:45 by mipang           ###   ########.fr       */
/*                                                                            */
/* ************************************************************************** */

#include <unistd.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <sys/_types/_fd_setsize.h>

typedef struct s_client
{
    int     id;
    char    *in;
    char    *out;
    size_t  sent;
} t_client;

t_client clients[FD_SETSIZE];
fd_set active;
int server_fd;
int max_fd;
int next_id;

void fatal(void)
{
    write(2, "Fatal error\n", 12);
    exit(1);
}

void append(char **buf, const char *text)
{
    size_t len = *buf ? strlen(*buf) : 0;
    char *tmp = realloc(*buf, len + strlen(text) + 1);

    if (!tmp)
        fatal();
    *buf = tmp;
    strcpy(*buf + len, text);
}

void consume(char *buf, size_t n)
{
    size_t i = 0;

    while (buf[n + i])
    {
        buf[i] = buf[n + i];
        i++;
    }
    buf[i] = '\0';
}

void broadcast(int sender, const char *text)
{
    for (int fd = 0; fd <= max_fd; fd++)
    {
        if (fd == server_fd || fd == sender
            || !FD_ISSET(fd, &active))
            continue;

        if (clients[fd].sent)
        {
            consume(clients[fd].out, clients[fd].sent);
            clients[fd].sent = 0;
        }
        append(&clients[fd].out, text);
    }
}

void add_client(void)
{
    int fd = accept(server_fd, NULL, NULL);
    char msg[64];

    if (fd < 0)
        return;

    if (fd >= FD_SETSIZE)
    {
        close(fd);
        return;
    }

    clients[fd].id = next_id++;
    FD_SET(fd, &active);

    if (fd > max_fd)
        max_fd = fd;

    sprintf(msg, "server: client %d just arrived\n",
        clients[fd].id);
    broadcast(fd, msg);
}

void remove_client(int fd)
{
    char msg[64];

    sprintf(msg, "server: client %d just left\n",
        clients[fd].id);

    FD_CLR(fd, &active);
    close(fd);

    free(clients[fd].in);
    free(clients[fd].out);

    bzero(&clients[fd], sizeof(clients[fd]));

    while (max_fd > server_fd
        && !FD_ISSET(max_fd, &active))
        max_fd--;

    broadcast(fd, msg);
}

void receive_message(int fd)
{
    char buf[4096];
    char prefix[64];
    char *start;
    char *end;

    ssize_t n = recv(fd, buf, sizeof(buf) - 1, 0);

    if (n <= 0)
    {
        remove_client(fd);
        return;
    }

    buf[n] = '\0';
    append(&clients[fd].in, buf);

    sprintf(prefix, "client %d: ", clients[fd].id);

    start = clients[fd].in;

    while ((end = strstr(start, "\n")) != NULL)
    {
        char saved = end[1];

        end[1] = '\0';

        broadcast(fd, prefix);
        broadcast(fd, start);

        end[1] = saved;
        start = end + 1;
    }

    if (!*start)
    {
        free(clients[fd].in);
        clients[fd].in = NULL;
    }
    else
        consume(clients[fd].in,
            start - clients[fd].in);
}

void send_message(int fd)
{
    t_client *c = &clients[fd];

    size_t len = strlen(c->out + c->sent);

    ssize_t n = send(fd, c->out + c->sent, len,
        MSG_DONTWAIT | MSG_NOSIGNAL);

    if (n <= 0)
        return;

    c->sent += n;

    if (!c->out[c->sent])
    {
        free(c->out);
        c->out = NULL;
        c->sent = 0;
    }
}

void init_server(char *port)
{
    struct sockaddr_in addr;

    server_fd = socket(AF_INET, SOCK_STREAM, 0);

    if (server_fd < 0 || server_fd >= FD_SETSIZE)
        fatal();

    bzero(&addr, sizeof(addr));

    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(2130706433);
    addr.sin_port = htons(atoi(port));

    if (bind(server_fd, (struct sockaddr *)&addr,
            sizeof(addr)) < 0
        || listen(server_fd, 10) < 0)
        fatal();

    FD_ZERO(&active);
    FD_SET(server_fd, &active);

    max_fd = server_fd;
}

int main(int ac, char **av)
{
    fd_set rd, wr;

    if (ac != 2)
    {
        write(2, "Wrong number of arguments\n", 26);
        return (1);
    }

    init_server(av[1]);

    while (1)
    {
        rd = active;
        FD_ZERO(&wr);

        for (int fd = 0; fd <= max_fd; fd++)
            if (FD_ISSET(fd, &active) && clients[fd].out)
                FD_SET(fd, &wr);

        if (select(max_fd + 1, &rd, &wr, NULL, NULL) < 0)
            fatal();

        for (int fd = 0; fd <= max_fd; fd++)
        {
            if (FD_ISSET(fd, &rd))
            {
                if (fd == server_fd)
                    add_client();
                else
                    receive_message(fd);
            }

            if (FD_ISSET(fd, &active)
                && FD_ISSET(fd, &wr)
                && clients[fd].out)
                send_message(fd);
        }
    }
}
