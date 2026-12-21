/* Non-blocking POSIX TCP transport for mac030-host's virtual Hayes modem. */
#include "modem_tcp.h"

#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

static void set_nonblock_nodelay(int fd)
{
	int flags = fcntl(fd, F_GETFL, 0);
	if (flags >= 0)
		fcntl(fd, F_SETFL, flags | O_NONBLOCK);
	int one = 1;
	setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
#ifdef SO_NOSIGPIPE
	setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
#endif
}

static void tcp_close_conn(void *ctx)
{
	modem_tcp_t *t = (modem_tcp_t *)ctx;
	if (t->conn_fd >= 0) {
		close(t->conn_fd);
		t->conn_fd = -1;
	}
	t->connecting = false;
	t->connected = false;
}

static void tcp_close_listen(void *ctx)
{
	modem_tcp_t *t = (modem_tcp_t *)ctx;
	if (t->listen_fd >= 0) {
		close(t->listen_fd);
		t->listen_fd = -1;
	}
}

void modem_tcp_init(modem_tcp_t *t)
{
	t->listen_fd = -1;
	t->conn_fd = -1;
	t->connecting = false;
	t->connected = false;
}

void modem_tcp_shutdown(modem_tcp_t *t)
{
	tcp_close_conn(t);
	tcp_close_listen(t);
}

static int tcp_connect(void *ctx, const char *host, uint16_t port)
{
	modem_tcp_t *t = (modem_tcp_t *)ctx;
	tcp_close_conn(t);

	char port_str[16];
	snprintf(port_str, sizeof port_str, "%u", (unsigned)port);
	struct addrinfo hints, *res = NULL;
	memset(&hints, 0, sizeof hints);
	hints.ai_family = AF_UNSPEC;
	hints.ai_socktype = SOCK_STREAM;
	if (getaddrinfo(host, port_str, &hints, &res) != 0 || !res)
		return -1;

	int fd = -1;
	int connected_now = -1;
	for (struct addrinfo *ai = res; ai; ai = ai->ai_next) {
		fd = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
		if (fd < 0)
			continue;
		set_nonblock_nodelay(fd);
		int rc = connect(fd, ai->ai_addr, ai->ai_addrlen);
		if (rc == 0) {
			connected_now = 0;
			break;
		}
		if (errno == EINPROGRESS) {
			connected_now = 1;
			break;
		}
		close(fd);
		fd = -1;
	}
	freeaddrinfo(res);
	if (fd < 0)
		return -1;

	t->conn_fd = fd;
	t->connecting = (connected_now == 1);
	t->connected = (connected_now == 0);
	return connected_now;
}

static int tcp_listen(void *ctx, uint16_t port)
{
	modem_tcp_t *t = (modem_tcp_t *)ctx;
	tcp_close_listen(t);

	int fd = socket(AF_INET, SOCK_STREAM, 0);
	if (fd < 0)
		return -1;
	int one = 1;
	setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
	set_nonblock_nodelay(fd);

	struct sockaddr_in addr;
	memset(&addr, 0, sizeof addr);
	addr.sin_family = AF_INET;
	addr.sin_addr.s_addr = htonl(INADDR_ANY);
	addr.sin_port = htons(port);
	if (bind(fd, (struct sockaddr *)&addr, sizeof addr) != 0 || listen(fd, 2) != 0) {
		close(fd);
		return -1;
	}
	t->listen_fd = fd;
	return 0;
}

static int tcp_accept(void *ctx)
{
	modem_tcp_t *t = (modem_tcp_t *)ctx;
	if (t->listen_fd < 0 || t->conn_fd >= 0)
		return 0;
	int cfd = accept(t->listen_fd, NULL, NULL);
	if (cfd < 0)
		return 0;
	set_nonblock_nodelay(cfd);
	t->conn_fd = cfd;
	t->connecting = false;
	t->connected = true;
	return 1;
}

static int tcp_poll_state(void *ctx)
{
	modem_tcp_t *t = (modem_tcp_t *)ctx;
	if (t->conn_fd < 0)
		return MODEM_TSTATE_IDLE;
	if (t->connecting) {
		struct pollfd pfd = { t->conn_fd, POLLOUT, 0 };
		int r = poll(&pfd, 1, 0);
		if (r == 0)
			return MODEM_TSTATE_CONNECTING;
		int err = 0;
		socklen_t elen = sizeof err;
		if (r < 0 || getsockopt(t->conn_fd, SOL_SOCKET, SO_ERROR, &err, &elen) != 0 || err != 0) {
			tcp_close_conn(t);
			return MODEM_TSTATE_CLOSED;
		}
		t->connecting = false;
		t->connected = true;
		return MODEM_TSTATE_CONNECTED;
	}
	if (t->connected) {
		struct pollfd pfd = { t->conn_fd, POLLIN | POLLHUP | POLLERR, 0 };
		int r = poll(&pfd, 1, 0);
		if (r > 0 && (pfd.revents & POLLERR)) {
			tcp_close_conn(t);
			return MODEM_TSTATE_CLOSED;
		}
		if (r > 0 && (pfd.revents & POLLIN)) {
			uint8_t peek;
			ssize_t n = recv(t->conn_fd, &peek, 1, MSG_PEEK);
			if (n == 0 || (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK)) {
				tcp_close_conn(t);
				return MODEM_TSTATE_CLOSED;
			}
		}
		return MODEM_TSTATE_CONNECTED;
	}
	return MODEM_TSTATE_IDLE;
}

static int tcp_read(void *ctx, uint8_t *buf, size_t max_len)
{
	modem_tcp_t *t = (modem_tcp_t *)ctx;
	if (t->conn_fd < 0 || !t->connected)
		return -1;
	ssize_t n = recv(t->conn_fd, buf, max_len, 0);
	if (n > 0)
		return (int)n;
	if (n == 0) {
		tcp_close_conn(t);
		return -1;
	}
	if (errno == EAGAIN || errno == EWOULDBLOCK)
		return 0;
	tcp_close_conn(t);
	return -1;
}

static int tcp_write(void *ctx, const uint8_t *buf, size_t len)
{
	modem_tcp_t *t = (modem_tcp_t *)ctx;
	if (t->conn_fd < 0 || !t->connected)
		return -1;
	int flags = 0;
#ifdef MSG_NOSIGNAL
	flags |= MSG_NOSIGNAL;
#endif
	ssize_t n = send(t->conn_fd, buf, len, flags);
	if (n >= 0)
		return (int)n;
	if (errno == EAGAIN || errno == EWOULDBLOCK)
		return 0;
	tcp_close_conn(t);
	return -1;
}

static const modem_transport_t tcp_tr = {
	tcp_connect,
	tcp_listen,
	tcp_accept,
	tcp_close_conn,
	tcp_close_listen,
	tcp_poll_state,
	tcp_read,
	tcp_write,
};

const modem_transport_t *modem_tcp_transport(void)
{
	return &tcp_tr;
}
