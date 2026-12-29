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

/* A mounted volume on a server at this port, without a login. */
int helper_mount(int port)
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
	server->path_encoding=kFPUTF8Name;
	server->rx_quantum=server->tx_quantum=1024;
	server->logged_in=1;
	memset(&volume,0,sizeof(volume));
	pthread_mutex_init(&volume.open_forks_mutex,NULL);
	volume.server=server;
	volume.mounted=AFP_VOLUME_MOUNTED;
	volume.extra_flags=VOLUME_EXTRA_FLAGS_NO_LOCKING|
		VOLUME_EXTRA_FLAGS_SHOW_APPLEDOUBLE;
	return 0;
}

void helper_unmount(void)
{
	struct addrinfo * address=volume.server->address;

	afp_server_remove(volume.server);
	freeaddrinfo(address);
	pthread_mutex_destroy(&volume.open_forks_mutex);
}

/* The handle starts out set, as an open that fails has to clear it. */
int helper_open(const char * path, int flags, void ** handle)
{
	struct afp_file_info * file=(struct afp_file_info *) 1;
	int ret=ml_open(&volume,path,flags,&file);

	*handle=file;
	return ret;
}

int helper_close(const char * path, void * handle)
{
	return ml_close(&volume,path,handle);
}

int helper_truncate(const char * path)
{
	return ml_truncate(&volume,path,0);
}

int helper_read_link(const char * path)
{
	char target[AFP_MAX_PATH];

	return ml_readlink(&volume,path,target,sizeof(target));
}

int helper_make_link(const char * target, const char * path)
{
	return ml_symlink(&volume,target,path);
}

int helper_listed_forks(void)
{
	struct afp_file_info * file;
	int count=0;

	for (file=volume.open_forks; file; file=file->largelist_next) count++;
	return count;
}
