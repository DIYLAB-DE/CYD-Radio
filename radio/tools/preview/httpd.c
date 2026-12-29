// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE.

#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#include "esp_http_server.h"

#include "httpd.h"

// Behaves like the web server of the IDF as far as main/web.c notices: one request at a time, few connections, a limit for the head, the rest of a body is discarded, a failed handler ends the connection.

#define CLIENTS_MAX 8    ///< connections at the same time at most
#define HEAD_MAX    8192 ///< buffer for the head of a request
#define TIMEOUT_MS  300  ///< the board waits 5 seconds
#define SEND_BUFFER 4096 ///< bytes an answer may be ahead of the browser, about as many as on the board
#define ROUTES_MAX  4    ///< registered handlers at most

/**
 * @brief A connection
 */
typedef struct
{
    int fd;         ///< socket, -1 for an unused entry
    unsigned used;  ///< number of the last request
    size_t pending; ///< bytes of the body received together with the head
    size_t left;    ///< bytes of the body not read yet
    char head[HEAD_MAX];
    char *body; ///< first pending byte
} client_t;

static httpd_config_t s_config;
static httpd_uri_t s_routes[ROUTES_MAX];
static int s_nroutes;
static int s_listen = -1;
static client_t s_clients[CLIENTS_MAX];
static unsigned s_requests;

esp_err_t httpd_start(httpd_handle_t *handle, const httpd_config_t *config)
{
    const char *port = getenv("CYD_PORT");
    const int on = 1;
    struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons((uint16_t)atoi(port ? port : "8080")), .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
    s_config = *config;
    for (int i = 0; i < CLIENTS_MAX; i++)
        s_clients[i].fd = -1;
    s_listen = socket(AF_INET, SOCK_STREAM, 0);
    setsockopt(s_listen, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on);
    if (bind(s_listen, (struct sockaddr *)&a, sizeof a) != 0 || listen(s_listen, config->backlog_conn) != 0)
    {
        perror("Port");
        exit(1);
    }
    *handle = &s_config;
    return ESP_OK;
}

esp_err_t httpd_register_uri_handler(httpd_handle_t handle, const httpd_uri_t *uri)
{
    if (s_nroutes == s_config.max_uri_handlers || s_nroutes == ROUTES_MAX)
        return ESP_FAIL;
    s_routes[s_nroutes++] = *uri;
    return ESP_OK;
}

bool httpd_uri_match_wildcard(const char *reference, const char *uri, size_t len)
{
    return strcmp(reference, "*") == 0;
}

static const char *find_header(httpd_req_t *r, const char *field, size_t *len)
{
    const client_t *c = r->aux;
    const size_t n = strlen(field);
    for (const char *line = strstr(c->head, "\r\n"); line && line[2] != '\r'; line = strstr(line + 2, "\r\n"))
    {
        if (strncasecmp(line + 2, field, n) != 0 || line[2 + n] != ':')
            continue;
        const char *value = line + 3 + n;
        value += strspn(value, " ");
        *len = strcspn(value, "\r");
        return value;
    }
    return NULL;
}

size_t httpd_req_get_hdr_value_len(httpd_req_t *r, const char *field)
{
    size_t len = 0;
    find_header(r, field, &len);
    return len;
}

esp_err_t httpd_req_get_hdr_value_str(httpd_req_t *r, const char *field, char *val, size_t size)
{
    size_t len;
    const char *value = find_header(r, field, &len);
    if (!value)
        return ESP_FAIL;
    snprintf(val, size, "%.*s", (int)len, value);
    return len < size ? ESP_OK : ESP_FAIL;
}

int httpd_req_to_sockfd(httpd_req_t *r)
{
    return ((client_t *)r->aux)->fd;
}

int httpd_req_recv(httpd_req_t *r, char *buf, size_t len)
{
    client_t *c = r->aux;
    len = len < c->left ? len : c->left;
    if (len == 0)
        return 0;
    ssize_t n = (ssize_t)(len < c->pending ? len : c->pending);
    if (n > 0)
    {
        memcpy(buf, c->body, (size_t)n);
        c->body += n;
        c->pending -= (size_t)n;
    }
    else
    {
        n = recv(c->fd, buf, len, 0);
        if (n < 0)
            return errno == EAGAIN ? HTTPD_SOCK_ERR_TIMEOUT : HTTPD_SOCK_ERR_FAIL;
    }
    c->left -= (size_t)n;
    return (int)n;
}

int httpd_send(httpd_req_t *r, const char *buf, size_t len)
{
    const ssize_t n = send(((client_t *)r->aux)->fd, buf, len, MSG_NOSIGNAL);
    return n < 0 ? HTTPD_SOCK_ERR_FAIL : (int)n;
}

static void close_client(client_t *c)
{
    close(c->fd);
    c->fd = -1;
}

// Receives the head of a request, returns false if the connection has ended or the head is unusable.
static bool read_head(client_t *c)
{
    size_t len = 0;
    char *end;
    c->head[0] = 0;
    while (!(end = strstr(c->head, "\r\n\r\n")))
    {
        const ssize_t n = recv(c->fd, c->head + len, sizeof c->head - 1 - len, 0);
        if (n <= 0)
            return false;
        len += (size_t)n;
        c->head[len] = 0;
    }
    c->body = end + 4;
    c->pending = len - (size_t)(c->body - c->head);
    end[3] = 0; // the last header field still ends with a line end, an empty line follows
    if ((size_t)(end - c->head) > s_config.max_req_hdr_len)
    {
        static const char answer[] = "HTTP/1.1 431 Request Header Fields Too Large\r\nContent-Length: 0\r\n\r\n";
        send(c->fd, answer, sizeof answer - 1, MSG_NOSIGNAL);
        return false;
    }
    return true;
}

static bool serve(client_t *c)
{
    static httpd_req_t r;
    char method[8];
    size_t len;
    memset(&r, 0, sizeof r);
    r.aux = c;
    if (!read_head(c) || sscanf(c->head, "%7s %512s", method, (char *)r.uri) != 2)
        return false;
    c->used = ++s_requests;
    const char *length = find_header(&r, "Content-Length", &len);
    r.content_len = c->left = length ? strtoul(length, NULL, 10) : 0;
    r.method = strcmp(method, "GET") == 0 ? HTTP_GET : strcmp(method, "POST") == 0 ? HTTP_POST
                                                                                   : 0;
    for (int i = 0; i < s_nroutes; i++)
    {
        if ((int)s_routes[i].method != r.method)
            continue;
        if (s_routes[i].handler(&r) != ESP_OK)
            return false;
        char rest[32];
        while (c->left > 0)
        {
            if (httpd_req_recv(&r, rest, sizeof rest) <= 0)
                return false;
        }
        return true;
    }
    static const char answer[] = "HTTP/1.1 405 Method Not Allowed\r\nContent-Length: 0\r\n\r\n";
    send(c->fd, answer, sizeof answer - 1, MSG_NOSIGNAL);
    return false;
}

static void accept_client(void)
{
    const struct timeval timeout = { .tv_usec = TIMEOUT_MS * 1000 };
    const int on = 1, size = SEND_BUFFER;
    client_t *c = &s_clients[0];
    for (int i = 0; i < s_config.max_open_sockets; i++)
    {
        // A free entry, otherwise the one unused for the longest time
        if (s_clients[i].fd < 0 || (c->fd >= 0 && s_clients[i].used < c->used))
            c = &s_clients[i];
    }
    if (c->fd >= 0)
        close_client(c);
    c->fd = accept(s_listen, NULL, NULL);
    c->used = s_requests;
    setsockopt(c->fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof timeout);
    setsockopt(c->fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof timeout);
    setsockopt(c->fd, SOL_SOCKET, SO_SNDBUF, &size, sizeof size);
    setsockopt(c->fd, IPPROTO_TCP, TCP_NODELAY, &on, sizeof on);
}

void httpd_host_serve(int ms)
{
    struct timeval wait = { .tv_usec = ms * 1000 };
    fd_set set;
    int max = s_listen;
    FD_ZERO(&set);
    FD_SET(s_listen, &set);
    for (int i = 0; i < CLIENTS_MAX; i++)
    {
        if (s_clients[i].fd < 0)
            continue;
        FD_SET(s_clients[i].fd, &set);
        max = s_clients[i].fd > max ? s_clients[i].fd : max;
    }
    if (select(max + 1, &set, NULL, NULL, &wait) <= 0)
        return;
    for (int i = 0; i < CLIENTS_MAX; i++)
    {
        client_t *c = &s_clients[i];
        if (c->fd >= 0 && FD_ISSET(c->fd, &set) && !serve(c))
            close_client(c);
    }
    if (FD_ISSET(s_listen, &set))
        accept_client();
}
