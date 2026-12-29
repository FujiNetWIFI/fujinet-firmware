#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "afp.h"
#include "lowlevel.h"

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

/* Lists the root of a server at this port that speaks AFP 2.2, without a
 * login.  Copies the first name. */
int helper_first_name(int port, int encoding, char * name, size_t name_len)
{
	static struct afp_versions version={"AFP2.2",22};
	struct addrinfo hints, * address=NULL;
	struct afp_file_info * files=NULL, * next;
	struct afp_server * server;
	struct afp_volume volume;
	char service[8];
	int ret;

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
	server->path_encoding=encoding;
	server->logged_in=1;
	memset(&volume,0,sizeof(volume));
	volume.server=server;
	volume.mounted=AFP_VOLUME_MOUNTED;

	ret=ll_readdir(&volume,"/",&files,0);
	if (files) snprintf(name,name_len,"%s",files->name);
	for (;files;files=next) {
		next=files->next;
		free(files);
	}
	afp_server_remove(server);
	freeaddrinfo(address);
	return ret;
}
