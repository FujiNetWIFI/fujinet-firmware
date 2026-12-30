#include <pthread.h>
#include <sys/select.h>
#include <time.h>

#include "AFPTestClient.h"

static pthread_mutex_t mutex=PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t selected=PTHREAD_COND_INITIALIZER;
static int selects;
static int widest_select;

/* The event loop calls this one instead of the C library's. */
int pselect(int nfds, fd_set * readfds, fd_set * writefds, fd_set * exceptfds,
	const struct timespec * timeout, const sigset_t * sigmask)
{
	struct timeval limit;

	(void) sigmask;
	pthread_mutex_lock(&mutex);
	selects++;
	if (nfds>widest_select) widest_select=nfds;
	pthread_cond_signal(&selected);
	pthread_mutex_unlock(&mutex);

	limit.tv_sec=timeout->tv_sec;
	limit.tv_usec=timeout->tv_nsec/1000;
	return select(nfds,readfds,writefds,exceptfds,&limit);
}

/* Connects to this port and closes the connection.  Returns its socket's
 * number, or -1. */
int helper_connect_once(int port)
{
	struct afp_server * server=helper_connect(port);
	int number;

	if (server==NULL) return -1;
	number=server->fd;
	helper_remove(server);
	return number;
}

/* The largest first argument of select(), once the loop has gone round. */
int helper_widest_select(void)
{
	int target, widest;

	pthread_mutex_lock(&mutex);
	/* The first of the two may already have been on its way. */
	target=selects+2;
	while (selects<target) pthread_cond_wait(&selected,&mutex);
	widest=widest_select;
	pthread_mutex_unlock(&mutex);
	return widest;
}
