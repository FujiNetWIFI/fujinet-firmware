#include <pthread.h>
#include <stdio.h>
#include <string.h>

#include "AFPTestClient.h"
#include "did.h"

static pthread_mutex_t loop_mutex=PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t loop_condition=PTHREAD_COND_INITIALIZER;
static int loop_running;

static void loop_started(void)
{
	pthread_mutex_lock(&loop_mutex);
	loop_running=1;
	pthread_cond_signal(&loop_condition);
	pthread_mutex_unlock(&loop_mutex);
}

int helper_start_loop(void)
{
	static int requested;
	int error;

	if (!requested) {
		libafpclient_register(NULL);
		libafpclient->loop_started=loop_started;
		error=afp_main_quick_startup(NULL);
		if (error!=0) return error;
		requested=1;
	}
	pthread_mutex_lock(&loop_mutex);
	while (!loop_running) pthread_cond_wait(&loop_condition,&loop_mutex);
	pthread_mutex_unlock(&loop_mutex);
	return 0;
}

struct addrinfo * helper_resolve(int port)
{
	struct addrinfo hints, * address=NULL;
	char service[8];

	memset(&hints,0,sizeof(hints));
	hints.ai_family=AF_INET;
	hints.ai_socktype=SOCK_STREAM;
	snprintf(service,sizeof(service),"%d",port);
	if (getaddrinfo("127.0.0.1",service,&hints,&address)!=0) return NULL;
	return address;
}

struct afp_server * helper_connect(int port)
{
	struct addrinfo * address=helper_resolve(port);
	struct afp_server * server;

	if (address==NULL) return NULL;
	/* The library logs through this table and it starts out NULL. */
	libafpclient_register(NULL);
	server=afp_server_init(address);
	if (server==NULL) {
		freeaddrinfo(address);
		return NULL;
	}
	if (afp_server_connect(server,0)!=0) {
		helper_remove(server);
		return NULL;
	}
	return server;
}

int helper_remove(struct afp_server * server)
{
	/* The library keeps the address but never frees it. */
	struct addrinfo * address=server->address;
	int ret=afp_server_remove(server);

	freeaddrinfo(address);
	return ret;
}

int helper_mount_volume(int port, struct afp_volume * volume)
{
	static struct afp_versions version={"AFP3.2",32};

	memset(volume,0,sizeof(*volume));
	if (helper_start_loop()!=0) return -1;
	volume->server=helper_connect(port);
	if (volume->server==NULL) return -1;
	volume->server->using_version=&version;
	volume->server->path_encoding=kFPUTF8Name;
	volume->server->logged_in=1;
	pthread_mutex_init(&volume->did_cache_mutex,NULL);
	pthread_mutex_init(&volume->open_forks_mutex,NULL);
	volume->mounted=AFP_VOLUME_MOUNTED;
	return 0;
}

void helper_unmount_volume(struct afp_volume * volume)
{
	free_entire_did_cache(volume);
	helper_remove(volume->server);
	pthread_mutex_destroy(&volume->did_cache_mutex);
	pthread_mutex_destroy(&volume->open_forks_mutex);
}
