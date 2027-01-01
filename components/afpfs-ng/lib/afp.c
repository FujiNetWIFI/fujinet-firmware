
/*
 *  afp.c
 *
 *  Copyright (C) 2006 Alex deVries
 *  Portions copyright (C) 2007 Derrik Pates
 *
 */



#include "afp.h"
#include <config.h>

#include <stdio.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <sys/types.h>
#include <sys/socket.h>

#include "afp_protocol.h"
#include "libafpclient.h"
#include "server.h"
#include "dsi.h"
#include "dsi_protocol.h"
#include "utils.h"
#include "afp_replies.h"
#include "afp_internal.h"
#include "did.h"
#include "forklist.h"
#include "codepage.h"
#include "server_match.h"
#include "afp_socket.h"

struct afp_versions      afp_versions[] = {
            { "AFPVersion 1.1", 11 },
            { "AFPVersion 2.0", 20 },
            { "AFPVersion 2.1", 21 },
            { "AFP2.2", 22 },
            { "AFPX03", 30 },
            { "AFP3.1", 31 },
            { "AFP3.2", 32 },
            { NULL, 0}
        };

static int afp_blank_reply(struct afp_server *server, char * buf, unsigned int size, void * ignored);

int (*afp_replies[])(struct afp_server * server,char * buf, unsigned int len, void * other) = {
	NULL, afp_byterangelock_reply, afp_blank_reply, NULL,
	afp_blank_reply, NULL, afp_createdir_reply, afp_blank_reply, /* 0 - 7 */
	afp_blank_reply, afp_enumerate_reply, afp_blank_reply, afp_blank_reply, 
	NULL, NULL, NULL, NULL,                       /* 8 - 15 */
	afp_getsrvrparms_reply, afp_getvolparms_reply, afp_login_reply, afp_login_reply,
	afp_blank_reply, afp_mapid_reply, afp_mapname_reply, afp_blank_reply,  /*16 - 23 */
	afp_volopen_reply, NULL, afp_openfork_reply, afp_read_reply,
	afp_blank_reply, afp_blank_reply, afp_blank_reply, afp_blank_reply,    /*24 - 31 */
	NULL, afp_write_reply, afp_getfiledirparms_reply, afp_blank_reply,
	afp_changepassword_reply, afp_getuserinfo_reply, afp_getsrvrmsg_reply, NULL,      /*32 - 39 */

	NULL, NULL, NULL, NULL,
	NULL, NULL, NULL, NULL,                       /*40 - 47 */
	afp_opendt_reply, afp_blank_reply, NULL, afp_geticon_reply,
	NULL, NULL, NULL, NULL,                       /*48 - 55 */
	afp_blank_reply, NULL, afp_getcomment_reply, afp_byterangelockext_reply,
	afp_readext_reply, afp_writeext_reply, 
	NULL, NULL,                       /*56 - 63 */
	afp_getsessiontoken_reply,afp_blank_reply, NULL, NULL,
	afp_enumerateext2_reply, NULL, NULL, NULL,    /*64 - 71 */
	afp_listextattrs_reply, NULL, NULL, NULL,
	afp_blank_reply, NULL, afp_blank_reply, afp_blank_reply,                       /*72 - 79 */

	NULL, NULL, NULL, NULL,
	NULL, NULL, NULL, NULL,
	NULL, NULL, NULL, NULL,
	NULL, NULL, NULL, NULL,
	NULL, NULL, NULL, NULL,

	NULL, NULL, NULL, NULL,
	NULL, NULL, NULL, NULL,
	NULL, NULL, NULL, NULL,
	NULL, NULL, NULL, NULL,
	NULL, NULL, NULL, NULL,

	NULL, NULL, NULL, NULL,
	NULL, NULL, NULL, NULL,
	NULL, NULL, NULL, NULL,
	NULL, NULL, NULL, NULL,
	NULL, NULL, NULL, NULL,

	NULL, NULL, NULL, NULL,
	NULL, NULL, NULL, NULL,
	NULL, NULL, NULL, NULL,
	NULL, NULL, NULL, NULL,
	NULL, NULL, NULL, NULL,

	NULL, NULL, NULL, NULL,
	NULL, NULL, NULL, NULL,
	NULL, NULL, NULL, NULL,
	NULL, NULL, NULL, NULL,
	NULL, NULL, NULL, NULL,

	NULL, NULL, NULL, NULL,
	NULL, NULL, NULL, NULL,
	NULL, NULL, NULL, NULL,
	NULL, NULL, NULL, NULL,
	NULL, NULL, NULL, NULL,

	NULL, NULL, NULL, NULL,
	NULL, NULL, NULL, NULL,
	NULL, NULL, NULL, NULL,
	NULL, NULL, NULL, NULL,
	NULL, NULL, NULL, NULL,

	NULL, NULL, NULL, NULL,
	NULL, NULL, NULL, NULL,
	NULL, NULL, NULL, NULL,
	NULL, NULL, NULL, NULL,
	NULL, NULL, NULL, NULL,

	NULL, NULL, NULL, NULL,
	NULL, NULL, NULL, NULL,
	NULL, NULL, NULL, NULL,
	NULL, NULL, NULL, NULL,

};

/* 
 * afp_server_identify()
 *
 * Identifies a server
 *
 * Right now, this only does identification using the machine_type
 * given in getsrvrinfo, but this could later use mDNS to get 
 * more details.
 */
void afp_server_identify(struct afp_server * s)
{
	if (strcmp(s->machine_type,"Netatalk")==0)
		s->server_type=AFPFS_SERVER_TYPE_NETATALK;
	else if (strcmp(s->machine_type,"AirPort")==0)
		s->server_type=AFPFS_SERVER_TYPE_AIRPORT;
	else if (strcmp(s->machine_type,"Macintosh")==0)
		s->server_type=AFPFS_SERVER_TYPE_MACINTOSH;
	else
		s->server_type=AFPFS_SERVER_TYPE_UNKNOWN;
}

/* This is the simplest afp reply */
static int afp_blank_reply(struct afp_server *server, char * buf, unsigned int size, void * ignored)
{
	struct {
		struct dsi_header header __attribute__((__packed__));
	} * reply = (void *) buf;
	return reply->header.return_code.error_code;
}

/* Handle a reply packet */
int afp_reply(unsigned short subcommand, struct afp_server * server, void * other) 
{
	int ret=0;

	/* No AFP packet is valid if it is smaller than a DSI header. */

	if (server->data_read<sizeof(struct dsi_header))
		return -1;

	if (afp_replies[subcommand]) {
		ret=(*afp_replies[subcommand])(server,
			server->incoming_buffer,
			server->data_read, other);
	} else {
		log_for_client(NULL,AFPFSD,LOG_WARNING,
			"AFP subcommand %d not supported\n",subcommand);
	}
	return ret;
}


static struct afp_server * server_base=NULL;

/* The DSI event-loop thread walks this list while other threads connect and
 * disconnect servers, so every traversal and every mutation is serialised by
 * server_list_mutex.
 *
 * The lock alone is not enough, because the loop then goes on to use the
 * server it found: dsi_recv() reads into server->incoming_buffer, which
 * afp_server_remove() frees.  The loop therefore publishes the server it is
 * about to use in server_in_loop (under the lock) and clears it when done,
 * and afp_server_remove() waits for that to clear before unlinking.
 *
 * The loop must NOT simply hold the lock across dsi_recv().  The AFP socket
 * is blocking -- nothing in this library sets O_NONBLOCK -- so a server that
 * stops mid-message parks the loop inside read() indefinitely, and with the
 * lock held that stalls every other AFP caller, including the console.  That
 * was observed as a completely dead device.
 *
 * Two more rules:
 *   - the mutex is NOT recursive, because pthread_cond_wait() only drops one
 *     level of a recursive mutex;
 *   - never hold it across anything that waits for the loop thread
 *     (afp_logout() with DSI_DO_WAIT, or any waiting dsi_send()), or the loop
 *     can never run to deliver the reply. */
static pthread_mutex_t server_list_mutex;
static pthread_cond_t  server_loop_cond;
static pthread_once_t  server_list_once = PTHREAD_ONCE_INIT;
static struct afp_server * server_in_loop = NULL;

static void server_list_init(void)
{
	pthread_mutex_init(&server_list_mutex,NULL);
	pthread_cond_init(&server_loop_cond,NULL);
}

void afp_server_list_lock(void)
{
	pthread_once(&server_list_once,server_list_init);
	pthread_mutex_lock(&server_list_mutex);
}

void afp_server_list_unlock(void)
{
	pthread_mutex_unlock(&server_list_mutex);
}

/* Caller must already hold the list lock.  Marks the server the event loop is
 * about to read from, so afp_server_remove() cannot free it underneath. */
void afp_server_loop_set(struct afp_server * s)
{
	server_in_loop=s;
}

/* Called by the event loop with no lock held, once it has finished with the
 * server it marked. */
void afp_server_loop_clear(void)
{
	afp_server_list_lock();
	server_in_loop=NULL;
	pthread_cond_broadcast(&server_loop_cond);
	afp_server_list_unlock();
}

/* An attention handler has its own thread.  afp_server_remove() waits for it as
 * well, so the handler must not remove its server. */
void afp_server_attention_begin(struct afp_server * server)
{
	afp_server_list_lock();
	server->attention_handlers++;
	afp_server_list_unlock();
}

void afp_server_attention_end(struct afp_server * server)
{
	afp_server_list_lock();
	server->attention_handlers--;
	pthread_cond_broadcast(&server_loop_cond);
	afp_server_list_unlock();
}

static void wake_requests(struct afp_server * server)
{
	struct dsi_request * request;

	pthread_mutex_lock(&server->request_queue_mutex);
	for (request=server->command_requests;request;request=request->next) {
		pthread_mutex_lock(&request->waiting_mutex);
		request->done_waiting=1;
		pthread_cond_signal(&request->waiting_cond);
		pthread_mutex_unlock(&request->waiting_mutex);
	}
	pthread_mutex_unlock(&server->request_queue_mutex);
}

int server_still_valid(struct afp_server * server)
{
	struct afp_server * s;
	int valid=0;

	afp_server_list_lock();
	for (s=server_base;s;s=s->next)
		if (s==server) { valid=1; break; }
	afp_server_list_unlock();
	return valid;
}

static void add_server(struct afp_server *newserver)
{
	struct afp_server * s;

	afp_server_list_lock();
	/* A reconnect comes through here with a server that is already listed. */
	for (s=server_base;s;s=s->next)
		if (s==newserver) break;
	if (s==NULL) {
		newserver->next=server_base;
		server_base=newserver;
	}
	afp_server_list_unlock();
}

struct afp_server * get_server_base(void) 
{
	return server_base;
}

/* The status probe in afp_server_full_connect() never logs in, so it is
 * never handed out. */
static int server_reusable(struct afp_server * server, const char * username)
{
	return afp_login_reusable(server->logged_in,server->username,username);
}

struct afp_server * find_server_by_signature(char * signature,
	const char * username)
{
	struct afp_server * s, * found=NULL;

	afp_server_list_lock();
	for (s=server_base;s;s=s->next) {
		if ((memcmp(s->signature,signature,AFP_SIGNATURE_LEN)==0) &&
			server_reusable(s,username)) {
			found=s;
			break;
		}
	}
	afp_server_list_unlock();
	return found;
}

struct afp_server * find_server_by_name(char * name)
{
	struct afp_server * s, * found=NULL;

	afp_server_list_lock();
	for (s=server_base; s; s=s->next) {
		if (strcmp(s->server_name_utf8,name)==0) { found=s; break; }
		if (strcmp(s->server_name,name)==0) { found=s; break; }
	}
	afp_server_list_unlock();
	return found;
}

struct afp_server * find_server_by_address(struct addrinfo * address,
	const char * username)
{
    struct afp_server *s, *found=NULL;

	afp_server_list_lock();
	for (s=server_base;s;s=s->next) {
		if ((s->used_address!=NULL) &&
			afp_addrinfo_has(address,s->used_address->ai_addr) &&
			server_reusable(s,username)) {
			found=s;
			break;
		}
	}
	afp_server_list_unlock();
    return found;
}

int something_is_mounted(struct afp_server * server)
{
	int i;


	for (i=0;i<server->num_volumes;i++) {
		if (server->volumes[i].mounted != AFP_VOLUME_UNMOUNTED ) 
			return 1;
	}
	return 0;
}

int afp_unmount_all_volumes(struct afp_server * server) 
{

        int i;
        for (i=0;i<server->num_volumes;i++) {
                if (server->volumes[i].mounted == AFP_VOLUME_MOUNTED) {
                        if (afp_unmount_volume(&server->volumes[i]))
                                return 1;
		}
        }
	return 0;
}


int afp_unmount_volume(struct afp_volume * volume)
{

	struct afp_server * server;

	if (volume==NULL)
		return -1;

	server=volume->server;
	if (volume->mounted != AFP_VOLUME_MOUNTED) {
		return -1;
	}

	volume->mounted=AFP_VOLUME_UNMOUNTING;

	/* close the volume */

	afp_flush(volume);

	free_entire_did_cache(volume);
	remove_fork_list(volume);
	if (volume->dtrefnum) afp_closedt(server,volume->dtrefnum);
	volume->dtrefnum=0;

	if (libafpclient->unmount_volume)
		libafpclient->unmount_volume(volume);

	volume->mounted=AFP_VOLUME_UNMOUNTED;

	/* Figure out if this is the last volume of the server */

	if (something_is_mounted(server)) return 0;

	/* Logout */
	afp_logout(server,DSI_DONT_WAIT /* don't wait */);

	afp_server_remove(server);

	return -1;

}

/* Runs on the event loop, so it must not wait for the server.  The files stay
 * allocated because their owners may still be using them. */
void afp_server_closed_by_peer(struct afp_server * server)
{
	struct afp_volume * volume;
	int idx;

	/* Whoever removes the server shuts its socket down and does the rest. */
	if (server->being_removed) return;

	for (idx=0;idx<server->num_volumes;idx++) {
		volume=&server->volumes[idx];
		if (volume->mounted!=AFP_VOLUME_MOUNTED) continue;
		volume->dtrefnum=0;
		volume->mounted=AFP_VOLUME_UNMOUNTED;
		if (libafpclient->unmount_volume)
			libafpclient->unmount_volume(volume);
	}
	/* A login still in progress is removed by its caller. */
	if (server->logged_in) server->closed_by_peer=1;
	server->logged_in=0;
}

static void free_volume_contents(struct afp_volume * volume)
{
	struct afp_file_info * fork, * next;

	free_entire_did_cache(volume);
	for (fork=volume->open_forks;fork;fork=next) {
		next=fork->largelist_next;
		free(fork);
	}
	volume->open_forks=NULL;
}

/* Frees the servers that ended their session.  Not for the event loop:
 * afp_server_remove() waits for it. */
void afp_server_reap_closed(void)
{
	struct afp_server * server;
	int idx;

	for (;;) {
		afp_server_list_lock();
		for (server=server_base;server;server=server->next)
			if (server->closed_by_peer &&
				(server->connect_state==SERVER_STATE_DISCONNECTED) &&
				(server->command_requests==NULL))
				break;
		/* Claimed, so that no other thread frees it as well. */
		if (server) server->closed_by_peer=0;
		afp_server_list_unlock();
		if (server==NULL) return;

		for (idx=0;idx<server->num_volumes;idx++)
			free_volume_contents(&server->volumes[idx]);
		afp_server_remove(server);
	}
}

void afp_free_server(struct afp_server ** sp)
{
	struct dsi_request * p, *next;
	struct afp_volume * volumes;
	struct afp_server * server;

	if (sp==NULL) return;
	
	server=*sp;

	if (!server) return;

	for (p=server->command_requests;p;) {
		log_for_client(NULL,AFPFSD,LOG_NOTICE,"FSLeft in queue: %p, id: %d command: %d\n",                p,p->requestid,p->subcommand);
		next=p->next;
		/* Same rule as dsi_remove_from_request_queue(): on ESP-IDF these
		 * two are heap objects in internal DRAM, and freeing the struct
		 * alone leaks them. */
		pthread_cond_destroy(&p->waiting_cond);
		pthread_mutex_destroy(&p->waiting_mutex);
		free(p);
		p=next;
	}

	volumes=server->volumes;

	loop_disconnect(server);

	if (server->incoming_buffer) free(server->incoming_buffer);
	if (server->attention_buffer) free(server->attention_buffer);
	if (volumes) free(volumes);
	if (server->address) freeaddrinfo(server->address);

	free(server);

	*sp=NULL;
}

int afp_server_remove(struct afp_server *s) 
{
	
	struct afp_server *s2;


	if (s==NULL)
		goto out;

	wake_requests(s);

	/* Unlink and free as one atomic step, so the event-loop thread can
	 * never be walking the list while this server is being freed. */
	afp_server_list_lock();

	/* ...and wait out the loop if it is currently reading from this server.
	 * shutdown() is what makes that bounded: the loop may be parked in a
	 * blocking read() on a server that went quiet, and shutting the socket
	 * down forces that read() to return so the loop can let go. */
	s->being_removed=1;
	while (server_in_loop==s || s->attention_handlers) {
		if (server_in_loop==s && s->fd>=0) shutdown(s->fd,SHUT_RDWR);
		wake_requests(s);
		pthread_cond_wait(&server_loop_cond,&server_list_mutex);
	}

	if (s==server_base) {
		server_base=s->next;
		afp_free_server(&s);
		afp_server_list_unlock();
		goto out;
	}

	for (s2=server_base;s2;s2=s2->next) {
		if (s==s2->next) {
			s2->next=s->next;
			afp_free_server(&s);
			afp_server_list_unlock();
			goto out;
		}
	}
	afp_server_list_unlock();
	return -1;
out:
	return 0;

}

struct afp_server * afp_server_init(struct addrinfo * address)
{
	struct afp_server * s;
	struct passwd *pw;

	if ((s = malloc(sizeof(*s)))==NULL) 
		return NULL;
	memset((void *) s, 0, sizeof(*s));
	s->exit_flag = 0;
	s->path_encoding=kFPUTF8Name;  /* This is a default */
	s->next=NULL;
	s->bufsize=4096;
	s->incoming_buffer=malloc(s->bufsize);

	s->attention_quantum=AFP_DEFAULT_ATTENTION_QUANTUM;
	s->attention_buffer=malloc(s->attention_quantum);
	if ((s->incoming_buffer==NULL) || (s->attention_buffer==NULL)) {
		free(s->incoming_buffer);
		free(s->attention_buffer);
		free(s);
		return NULL;
	}
	s->attention_len=0;

	s->connect_state=SERVER_STATE_DISCONNECTED;
	s->address = address;

	/* FIXME this shouldn't be set here */
	pw=getpwuid(geteuid());
	memcpy(&s->passwd,pw,sizeof(struct passwd));
	return s;
}

static void setup_default_outgoing_token(struct afp_token * token)
{
	char foo[] = {0x54,0xc0,0x75,0xb0,0x15,0xe6,0x1c,0x13,
	0x86,0x75,0xd2,0xc2,0xfd,0x03,0x4e,0x3b};
	token->length=16;
	memcpy(token->data,foo,16);
}

static int resume_token(struct afp_server * server)
{

	struct afp_token outgoing_token;
	time_t now;
	int ret;

	/* Get the time */

	time(&now);

	/* Setup the outgoing token */
	setup_default_outgoing_token(&outgoing_token);

	ret=afp_getsessiontoken(server,kReconnWithTimeAndID,
		(unsigned int) now,
		&outgoing_token,&server->token);

	return ret;

}
static int setup_token(struct afp_server * server)
{

	time_t now;
	int ret;
	struct afp_token outgoing_token;

	/* Get the time */

	time(&now);

	/* Setup the outgoing token */
	setup_default_outgoing_token(&outgoing_token);

	ret=afp_getsessiontoken(server,kLoginWithTimeAndID,
		(unsigned int) now,
		&outgoing_token,&server->token);

	return ret;

}

static int login_errno(int result)
{
	switch (result) {
	case ETIMEDOUT:
		return ETIMEDOUT;
	case -1:
		return EIO;
	case kFPAuthContinue:
	case kFPBadUAM:
	case kFPBadVersNum:
		return EPROTONOSUPPORT;
	case kFPNoServer:
	case kFPServerGoingDown:
		return ECONNREFUSED;
	default:
		return EACCES;
	}
}

/* When this fails, errno says why. */
int afp_server_login(struct afp_server *server, 
	char * mesg, unsigned int *l, unsigned int max) 
{
	int rc;

	rc=afp_dologin(server,server->using_uam,
		server->username,server->password);

	switch(rc) {
	case -1:
		*l+=snprintf(mesg,max-*l,
			"Could not find a valid UAM\n");
		goto error;
	case kFPAuthContinue:
		*l+=snprintf(mesg,max-*l,
			"Authentication method unsupported by AFPFS\n");
		goto error;
	case kFPBadUAM:
		*l+=snprintf(mesg,max-*l,
			"Specified UAM is unknown\n");
		goto error;
	case kFPBadVersNum:
		*l+=snprintf(mesg,max-*l,
			"Server does not support this AFP version\n");
		goto error;
	case kFPCallNotSupported:
	case kFPMiscErr:
		*l+=snprintf(mesg,max-*l,
			"Already logged in\n");
		break;
	case kFPNoServer:
		*l+=snprintf(mesg,max-*l,
			"Authentication server not responding\n");
		goto error;
	case kFPPwdExpiredErr:
	case kFPPwdNeedsChangeErr:
		*l+=snprintf(mesg,max-*l,
			"Warning: password needs changing\n");
		goto error;
	case kFPServerGoingDown:
		*l+=snprintf(mesg,max-*l,
			"Server going down, so I can't log you in.\n");
		goto error;
	case kFPUserNotAuth:
		*l+=snprintf(mesg,max-*l,
			"Authentication failed\n");
		goto error;
	case 0: break;
	default:
		*l+=snprintf(mesg,max-*l,
			"Unknown error, maybe username/passwd needed?\n");
		goto error;
	}

	if (server->flags & kSupportsReconnect) {
		/* Get the session */

		if (server->need_resume) {
			resume_token(server); 
			server->need_resume=0;
		} else {
			setup_token(server);
		}
	}

	return 0;
error:
	errno=login_errno(rc);
	return 1;
}


struct afp_volume * find_volume_by_name(struct afp_server * server, 
	const char * volname)
{
	int i;
	struct afp_volume * using_volume=NULL;
	char converted_volname[AFP_VOLUME_NAME_LEN];

	memset(converted_volname,0,AFP_VOLUME_NAME_LEN);

	convert_utf8pre_to_utf8dec(volname,strlen(volname),
		converted_volname,AFP_VOLUME_NAME_LEN);

 	for (i=0;i<server->num_volumes;i++)  {
		if (strcmp(converted_volname,
			server->volumes[i].volume_name_printable)==0) 
		{
			using_volume=&server->volumes[i];
			goto out;
		}
	}
out:

	return using_volume;
}

int afp_connect_volume(struct afp_volume * volume, struct afp_server * server,
	char * mesg, unsigned int * l, unsigned int max)
{
	unsigned short bitmap=
			kFPVolAttributeBit|kFPVolSignatureBit|
			kFPVolCreateDateBit|kFPVolIDBit |
			kFPVolNameBit;
	char new_encoding;
     	int ret;

	if (server->using_version->av_number>=30) 
		bitmap|= kFPVolNameBit|kFPVolBlockSizeBit;

	ret = afp_volopen(volume,bitmap,
		(strlen(volume->volpassword)>0) ? volume->volpassword : NULL);
	switch(ret){
	case kFPAccessDenied:
		*l+=snprintf(mesg,max-*l,
			"Incorrect volume password\n");
		goto error;
	case kFPNoErr:
		break;
	case kFPBitmapErr:
	case kFPMiscErr:
	case kFPObjectNotFound:
	case kFPParamErr:
		*l+=snprintf(mesg,max-*l,
			"Could not open volume\n");
		goto error;
	case ETIMEDOUT:
		*l+=snprintf(mesg,max-*l,
			"Timed out waiting to open volume\n");
		goto error;
	}

	/* It is said that if a volume's encoding will be the same 
	 * the server's. */
	if (volume->attributes & kSupportsUTF8Names)
		new_encoding=kFPUTF8Name;
	else
		new_encoding=kFPLongName;

	if (new_encoding != server->path_encoding) {
		*l+=snprintf(mesg,max-*l,
			"Volume %s changes the server's encoding\n",
			volume->volume_name_printable);
	}

	server->path_encoding=new_encoding;

	if (volume->signature != AFP_VOL_FIXED) {
		*l+=snprintf(mesg,max-*l,
			"Volume %s does not support fixed directories\n",
			volume->volume_name_printable);
		afp_unmount_volume(volume);
		goto error;

	}

	if (server->using_version->av_number >=30) {
		if ((volume->server->server_type==AFPFS_SERVER_TYPE_NETATALK) &&
			(~ volume->attributes & kSupportsUnixPrivs)) {
			volume->extra_flags &=~VOLUME_EXTRA_FLAGS_VOL_SUPPORTS_UNIX;
		} else {
			volume->extra_flags |= VOLUME_EXTRA_FLAGS_VOL_SUPPORTS_UNIX;
		}
	} else {
		/* This is very odd, but AFP 2.x doesn't give timestamps for directories */

	}
	
	/* Decide how the server's uid/gid map onto ours.  Upstream afpfs-ng
	 * does this from its fuse mount path, which this library-only build
	 * does not have, so volume->mapping stayed AFP_MAPPING_UNKNOWN and
	 * translate_uidgid_to_client() failed for every path -- ll_getattr()
	 * then returned -EIO, so isDirectory()/exists() failed on everything
	 * while directory listing (which never translates) worked fine. */
	afp_detect_mapping(volume);

	volume->mounted=AFP_VOLUME_MOUNTED;

	return 0;
error:
	return 1;
}

int afp_server_reconnect(struct afp_server * s, char * mesg,
	unsigned int *l, unsigned int max)
{
	int i;
	struct afp_volume * v;
	unsigned char ended=s->closed_by_peer;	/* connecting clears it */

        if (afp_server_connect(s,0))  {
		*l+=snprintf(mesg,max-*l,"Error resuming connection to %s\n",
			s->server_name_printable);
                return 1;
        }

        dsi_opensession(s);

	if(afp_server_login(s,mesg,l,max)) {
		s->closed_by_peer=ended;
		return 1;
	}
	if (ended) s->logged_in=1;

         for (i=0;i<s->num_volumes;i++) {
                v=&s->volumes[i];
                if (strlen(v->mountpoint)) {
			if (afp_connect_volume(v,v->server,mesg,l,max))
				*l+=snprintf(mesg,max-*l,
                                        "Could not mount %s\n",
					v->volume_name_printable);
                }
        }

        return 0;
}


int afp_server_connect(struct afp_server *server, int full)
{
	int 	error = 0;
	struct 	timeval t1, t2;
	struct 	addrinfo *address;
	char	log_msg[64];
	char	ip_addr[INET6_ADDRSTRLEN];

	address = server->address;
   	while (address) 
	{
		switch(address->ai_family) 
		{
			case AF_INET6:
			    inet_ntop(AF_INET6, &(((struct sockaddr_in6 *)address->ai_addr)->sin6_addr),
			            ip_addr, INET6_ADDRSTRLEN);
			break;
			case AF_INET:
			    inet_ntop(AF_INET, &(((struct sockaddr_in *)address->ai_addr)->sin_addr),
			            ip_addr, INET6_ADDRSTRLEN);
			break;
			default:
				snprintf(ip_addr, 23, "unknown address family");
			break;
		}

		snprintf(log_msg, sizeof(log_msg), "trying %s ...", ip_addr);

		log_for_client(NULL, AFPFSD, LOG_NOTICE, log_msg);

       	server->fd = socket(address->ai_family,
                        address->ai_socktype, address->ai_protocol);

        if (server->fd >= 0) 
		{
        	    afp_sock_prepare(server->fd);
        	    if (connect(server->fd, address->ai_addr, address->ai_addrlen) == 0)
        	        break;
        	    error = afp_sock_errno();
        	    afp_sock_close(server->fd);
        	    server->fd	= -1;
       	}
        address	= address->ai_next;
   	}

	if(server->fd < 0)
	{
		if (!error) error = afp_sock_errno();
		goto error;
	}

	server->exit_flag		= 0;
	server->lastrequestid	= 0;
	server->closed_by_peer	= 0;
	server->connect_state	= SERVER_STATE_CONNECTED;
	server->used_address	= address;

	add_server(server);

	add_fd_and_signal(server->fd);
	if (!full) {
		return 0;
	}

	/* Get the status, and calculate the transmit time.  We use this to
	* calculate our rx quantum. */
	gettimeofday(&t1,NULL);

	if ((error=dsi_getstatus(server))!=0) 
		goto error;
	gettimeofday(&t2,NULL);

        afp_server_identify(server);

	if ((t2.tv_sec - t1.tv_sec) > 0)
		server->tx_delay= (t2.tv_sec - t1.tv_sec) * 1000;
	else
		server->tx_delay= (t2.tv_usec - t1.tv_usec) / 1000;

	/* Calculate the quantum based on our tx_delay and a threshold */
	/* For now, we'll just set a default */
	/* This is the default in 10.4.x where x > 7 */
	server->rx_quantum = 128 * 1024;


	return 0;
error:
	/* dsi_getstatus() can also return -1 or a negative AFP error. */
	return (error>0) ? -error : -EIO;
}

struct afp_versions * pick_version(unsigned char *versions,
	unsigned char requested) 
{
	/* Pick the right version number.  This means either the 
	   one requested or the last one. Set both the number and the
	   string. */
	int i;
	char version_num=0;
	char found_version=0;
	struct afp_versions * p;
	char highest=0;

	if (requested)
		requested= min(requested,AFP_MAX_SUPPORTED_VERSION);

	for (i=0;versions[i] && (i<SERVER_MAX_VERSIONS);i++) {
		version_num=versions[i];
		highest=max(highest,version_num);
		if (versions[i]==requested) {
			found_version=1;
			break;
		}
	};

	if (!found_version)
		version_num=highest;

	for (p=afp_versions;p->av_name;p++) {
		if (p->av_number==version_num) {
			return p;
		}
	}
	return NULL;
}

int pick_uam(unsigned int uam2, unsigned int uam1)
{

	int i;
	for (i=15;i>=0;i--) {
		if ( ((1<<i)) & (uam2 & uam1)) return (1<<i);

	}
	return -1;
}

int afp_list_volnames(struct afp_server * server, char * names, int max)
{
	int len=0;
	int i;

	for (i=0;i<server->num_volumes;i++) {
		if (i<server->num_volumes-1) 
			len+=snprintf(names+len,max-len,"%s, ",
				server->volumes[i].volume_name_printable);
		else 
			len+=snprintf(names+len,max-len,"%s",
				server->volumes[i].volume_name_printable);
	}
	return len;
}


