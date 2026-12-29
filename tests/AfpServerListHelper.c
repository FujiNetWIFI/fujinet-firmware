#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "afp.h"
#include "forklist.h"

static struct addrinfo * resolve(int port)
{
	struct addrinfo hints, * res=NULL;
	char service[8];

	memset(&hints,0,sizeof(hints));
	hints.ai_family=AF_INET;
	hints.ai_socktype=SOCK_STREAM;
	snprintf(service,sizeof(service),"%d",port);
	if (getaddrinfo("127.0.0.1",service,&hints,&res)!=0) return NULL;
	return res;
}

/* Connected but not logged in. */
struct afp_server * helper_connect(int port)
{
	struct addrinfo * address=resolve(port);
	struct afp_server * s;

	if (address==NULL) return NULL;
	/* The library logs through this table and it starts out NULL. */
	libafpclient_register(NULL);
	s=afp_server_init(address);

	if (s==NULL) {
		freeaddrinfo(address);
		return NULL;
	}
	if (afp_server_connect(s,0)!=0) return NULL;
	return s;
}

/* What dsi_send() does with a listed server whose connection dropped. */
int helper_reconnect(struct afp_server * s)
{
	loop_disconnect(s);
	return afp_server_connect(s,0);
}

/* Number of servers in the list, or -1 if the walk does not end. */
int helper_list_length(int limit)
{
	struct afp_server * s;
	int count=0;

	for (s=get_server_base();s;s=s->next)
		if (++count>limit) return -1;
	return count;
}

/* Marks a connected server as logged in, as afp_server_full_connect() does. */
void helper_log_in(struct afp_server * server, const char * user, const char * signature)
{
	strncpy(server->username,user,sizeof(server->username)-1);
	memcpy(server->signature,signature,AFP_SIGNATURE_LEN);
	server->logged_in=1;
}

struct afp_server * helper_find_by_address(int port, const char * user)
{
	struct addrinfo * address=resolve(port);
	struct afp_server * server=find_server_by_address(address,user);

	freeaddrinfo(address);
	return server;
}

struct afp_server * helper_find_by_signature(const char * signature, const char * user)
{
	char copy[AFP_SIGNATURE_LEN];

	memcpy(copy,signature,AFP_SIGNATURE_LEN);
	return find_server_by_signature(copy,user);
}

void helper_start_loop(void)
{
	static int started;

	if (started) return;
	started=1;
	libafpclient_register(NULL);
	afp_main_quick_startup(NULL);
}

/* A login that fails after the session opens: the server offers no AFP
 * version this library knows.  Returns the server, still owned by the caller. */
struct afp_server * helper_failed_login(int port)
{
	unsigned char versions[SERVER_MAX_VERSIONS];
	char user[AFP_MAX_USERNAME_LEN], password[AFP_MAX_PASSWORD_LEN];
	struct afp_server * s=helper_connect(port);

	if (s==NULL) return NULL;
	memset(versions,0,sizeof(versions));
	memset(user,0,sizeof(user));
	memset(password,0,sizeof(password));
	if (afp_server_complete_connection(NULL,s,s->address,versions,0,
		user,password,0,0)!=NULL) return NULL;
	return s;
}

int helper_still_listed(struct afp_server * s)
{
	return server_still_valid(s);
}

int helper_remove(struct afp_server * s)
{
	/* The library keeps the address but never frees it. */
	struct addrinfo * address=s->address;
	int ret=afp_server_remove(s);

	freeaddrinfo(address);
	return ret;
}

static int unmounts;

static int count_unmount(struct afp_volume * volume)
{
	(void) volume;
	unmounts++;
	return 0;
}

/* Logs a connected server in with one volume mounted and one file open.
 * Returns the file, or NULL. */
struct afp_file_info * helper_mount(struct afp_server * server)
{
	struct afp_volume * volume=calloc(1,sizeof(*volume));
	struct afp_file_info * file=calloc(1,sizeof(*file));

	if ((volume==NULL) || (file==NULL)) {
		free(volume);
		free(file);
		return NULL;
	}
	pthread_mutex_init(&volume->did_cache_mutex,NULL);
	pthread_mutex_init(&volume->open_forks_mutex,NULL);
	volume->server=server;
	volume->mounted=AFP_VOLUME_MOUNTED;
	add_opened_fork(volume,file);
	server->volumes=volume;
	server->num_volumes=1;
	server->logged_in=1;
	unmounts=0;
	libafpclient->unmount_volume=count_unmount;
	return file;
}

int helper_unmount_count(void)
{
	return unmounts;
}

int helper_in_use(struct afp_server * server)
{
	return server->logged_in || something_is_mounted(server);
}

unsigned int helper_file_id(struct afp_file_info * file)
{
	return file->forkid;
}

void helper_reap_closed(struct afp_server * server)
{
	struct addrinfo * address=server->address;

	afp_server_reap_closed();
	if (!server_still_valid(server)) freeaddrinfo(address);
}
