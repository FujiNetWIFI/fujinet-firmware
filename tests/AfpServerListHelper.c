#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <stdatomic.h>

#include "AFPTestClient.h"
#include "dsi.h"
#include "dsi_protocol.h"
#include "forklist.h"
#include "uams_def.h"

/* The whole connect, as a client does it.  Nothing may listen on the port. */
int helper_connect_fails(int port)
{
	struct afp_connection_request request;

	libafpclient_register(NULL);
	memset(&request,0,sizeof(request));
	strcpy(request.url.servername,"127.0.0.1");
	request.url.port=port;
	return afp_server_full_connect(NULL,&request)==NULL;
}

/* What dsi_send() does with a listed server whose connection dropped. */
int helper_reconnect(struct afp_server * s)
{
	loop_disconnect(s);
	return afp_server_connect(s,0);
}

void helper_disconnect(struct afp_server * server)
{
	loop_disconnect(server);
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
	struct addrinfo * address=helper_resolve(port);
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

static atomic_int notice_started, notice_done;

/* Holds the thread that handles the shutdown notice for a while. */
static void slow_log(void * priv, enum loglevels loglevel, int logtype, const char * message)
{
	if (strstr(message,"shutdown notice")==NULL) return;
	notice_started=1;
	usleep(300000);
	notice_done=1;
}

static struct libafpclient slow_client={ .log_for_client=slow_log };

void helper_watch_shutdown_notice(void)
{
	libafpclient_register(&slow_client);
}

int helper_notice_started(void)
{
	return notice_started;
}

int helper_notice_done(void)
{
	return notice_done;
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
	return server->logged_in || something_is_mounted(server) ||
		(server->connect_state==SERVER_STATE_CONNECTED);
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

/* As helper_reap_closed(), while a thread still waits for a reply. */
void helper_reap_with_request(struct afp_server * server)
{
	struct dsi_request * request=calloc(1,sizeof(*request));

	server->command_requests=request;
	helper_reap_closed(server);
	/* A server that is freed takes its requests with it. */
	if (!server_still_valid(server)) return;
	server->command_requests=NULL;
	free(request);
}

/* Connects to a port nobody listens on; returns 0 if that failed, as it should.
 * The address of the ended server is freed if the attempt frees the server. */
int helper_connect_elsewhere(struct afp_server * ended, int port)
{
	struct addrinfo * address=ended->address;
	struct afp_connection_request request;
	struct afp_server * found;

	memset(&request,0,sizeof(request));
	afp_default_url(&request.url);
	strncpy(request.url.servername,"127.0.0.1",sizeof(request.url.servername)-1);
	request.url.port=port;
	found=afp_server_full_connect(NULL,&request);
	if (!server_still_valid(ended)) freeaddrinfo(address);
	return found==NULL ? 0 : -1;
}

/* What dsi_send() does for a request on a server that is not connected.
 * Returns 0 if the login succeeded. */
int helper_log_in_again(struct afp_server * server)
{
	static struct afp_versions version={ "AFP3.2", 32 };
	char message[256];
	unsigned int length=0;

	init_uams();
	server->using_version=&version;
	server->using_uam=UAM_NOUSERAUTHENT;
	return afp_server_reconnect(server,message,&length,sizeof(message));
}

struct dsi_request * dsi_find_request(struct afp_server * server, unsigned short request_id);

/* Whether a reply finds its request, when dsi_send() waits this long for it. */
int helper_reply_finds_request(int wait)
{
	struct afp_server server;
	struct dsi_request request;
	int found;

	memset(&server,0,sizeof(server));
	memset(&request,0,sizeof(request));
	request.requestid=7;
	request.wait=wait;
	server.command_requests=&request;
	pthread_mutex_init(&server.request_queue_mutex,NULL);
	found=dsi_find_request(&server,request.requestid)==&request;
	pthread_mutex_destroy(&server.request_queue_mutex);
	return found;
}

/* Sends a request on a connection that takes no more data. */
int helper_send_on_broken_socket(struct afp_server * server)
{
	struct dsi_header header;

	shutdown(server->fd,SHUT_WR);
	dsi_setup_header(server,&header,DSI_DSITickle);
	return dsi_send(server,(char *) &header,sizeof(header),DSI_DONT_WAIT,
		DSI_DSITickle,NULL);
}
