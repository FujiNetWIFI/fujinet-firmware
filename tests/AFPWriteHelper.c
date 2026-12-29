#include <pthread.h>
#include <stdio.h>
#include <string.h>

#include "afp.h"
#include "midlevel.h"

static struct afp_volume volume;
static pthread_mutex_t start_mutex=PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t start_cond=PTHREAD_COND_INITIALIZER;
static int started;

static void loop_started(void)
{
	pthread_mutex_lock(&start_mutex);
	started=1;
	pthread_cond_signal(&start_cond);
	pthread_mutex_unlock(&start_mutex);
}

/* A mounted volume on a server at this port, without a login.
 * One request writes at most quantum bytes. */
int helper_mount(int port, unsigned int quantum, int locking)
{
	static struct afp_versions version={"AFP3.2",32};
	struct addrinfo hints, * address=NULL;
	struct afp_server * server;
	char service[8];

	/* The loop empties its list of sockets when it starts. */
	if (!started) {
		libafpclient_register(NULL);
		libafpclient->loop_started=loop_started;
		afp_main_quick_startup(NULL);
	}
	pthread_mutex_lock(&start_mutex);
	while (!started) pthread_cond_wait(&start_cond,&start_mutex);
	pthread_mutex_unlock(&start_mutex);

	memset(&hints,0,sizeof(hints));
	hints.ai_family=AF_INET;
	hints.ai_socktype=SOCK_STREAM;
	snprintf(service,sizeof(service),"%d",port);
	if (getaddrinfo("127.0.0.1",service,&hints,&address)!=0) return -1;
	server=afp_server_init(address);
	if (server==NULL || afp_server_connect(server,0)!=0) return -1;

	server->using_version=&version;
	server->tx_quantum=quantum;
	server->logged_in=1;
	memset(&volume,0,sizeof(volume));
	volume.server=server;
	volume.mounted=AFP_VOLUME_MOUNTED;
	if (!locking) volume.extra_flags=VOLUME_EXTRA_FLAGS_NO_LOCKING;
	return 0;
}

void helper_unmount(void)
{
	struct addrinfo * address=volume.server->address;

	afp_server_remove(volume.server);
	freeaddrinfo(address);
}

/* Writes at the start of a file that is already open. */
int helper_write(const char * data, unsigned int size)
{
	struct afp_file_info file;

	memset(&file,0,sizeof(file));
	file.forkid=7;
	return ml_write(&volume,"/file",data,size,0,&file,0,0);
}
