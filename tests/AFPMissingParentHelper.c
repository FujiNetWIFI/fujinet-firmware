#include <pthread.h>
#include <stdio.h>
#include <string.h>

#include "afp.h"
#include "did.h"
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
	libafpclient_register(NULL);
	libafpclient->loop_started=loop_started;
	afp_main_quick_startup(NULL);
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
	server->logged_in=1;
	pthread_mutex_init(&volume.did_cache_mutex,NULL);
	pthread_mutex_init(&volume.open_forks_mutex,NULL);
	volume.server=server;
	volume.mounted=AFP_VOLUME_MOUNTED;
	return 0;
}

void helper_unmount(void)
{
	struct addrinfo * address=volume.server->address;

	free_entire_did_cache(&volume);
	afp_server_remove(volume.server);
	freeaddrinfo(address);
}

int helper_creat(const char * path)
{
	return ml_creat(&volume,path,0644);
}

int helper_unlink(const char * path)
{
	return ml_unlink(&volume,path);
}

int helper_mkdir(const char * path)
{
	return ml_mkdir(&volume,path,0755);
}

int helper_rmdir(const char * path)
{
	return ml_rmdir(&volume,path);
}

int helper_rename(const char * from, const char * dest)
{
	return ml_rename(&volume,from,dest);
}

int helper_utime(const char * path)
{
	struct utimbuf times;

	memset(&times,0,sizeof(times));
	return ml_utime(&volume,path,&times);
}
