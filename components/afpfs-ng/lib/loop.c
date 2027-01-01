/*
 *  loop.c
 *
 *  Copyright (C) 2007 Alex deVries
 *
 */

#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <utime.h>
#include <stdlib.h>
#include <getopt.h>
#include <unistd.h>
#include <sys/time.h>
#include <signal.h>

#include "afp.h"
#include "dsi.h"
#include "utils.h"
#include "afp_socket.h"

#ifndef AFPFS_POLL_LOOP
#define SIGNAL_TO_USE SIGUSR2
#endif

static unsigned char exit_program=0;

static pthread_t ending_thread;
static pthread_t main_thread = (pthread_t)NULL;

static int loop_started=0;
static pthread_cond_t loop_started_condition=PTHREAD_COND_INITIALIZER;
static pthread_mutex_t loop_started_mutex=PTHREAD_MUTEX_INITIALIZER;


void trigger_exit(void)
{
	exit_program=1;
}

#ifndef AFPFS_POLL_LOOP
void termination_handler(int signum)
{
	switch (signum) {
	case SIGINT:
	case SIGTERM:
		trigger_exit();
		break;
	default:
		break;

	}

	signal(SIGNAL_TO_USE, termination_handler);
		
}
#endif

#define max(a,b) (((a)>(b)) ? (a) : (b))

static fd_set rds;
static int max_fd=0;

static void add_fd(int fd)
{
	FD_SET(fd,&rds);

	if ((fd+1) > max_fd) max_fd=fd+1;
}

static void rm_fd(int fd)
{
	FD_CLR(fd,&rds);
	/* lwIP refuses a select() above FD_SETSIZE, so this must also shrink
	 * when the last one goes. */
	while (max_fd>0 && !FD_ISSET(max_fd-1,&rds)) max_fd--;
}

void signal_main_thread(void)
{
#ifndef AFPFS_POLL_LOOP
	if (main_thread) 
		pthread_kill(main_thread,SIGNAL_TO_USE);
#endif
}

static int ending=0;
void * just_end_it_now(void * ignore)
{
	if (ending) return NULL;
	ending=1;
	if (libafpclient->forced_ending_hook) 
		libafpclient->forced_ending_hook();
	exit_program=2;
	signal_main_thread();
	return NULL;
}

/*This is a hack to handle a problem where the first pthread_kill doesnt' work*/
static unsigned char firsttime=0; 
void add_fd_and_signal(int fd)
{
	add_fd(fd);
	signal_main_thread();
	if (!firsttime) {
		firsttime=1;
		signal_main_thread();
	}
	
}

void rm_fd_and_signal(int fd)
{
	rm_fd(fd);
	signal_main_thread();
}

void loop_disconnect(struct afp_server *s)
{

        if (s->connect_state!=SERVER_STATE_CONNECTED)
                return;

        rm_fd_and_signal(s->fd);

	/* Handle disconnect */
        afp_sock_close(s->fd);

	s->connect_state=SERVER_STATE_DISCONNECTED;
	s->need_resume=1;
}

static int process_server_fds(fd_set * set, int max_fd, int ** onfd)
{

	struct afp_server * s;
	int ret;
	int rc=0;

	/* Pick the server under the list lock and publish it, then let go of the
	 * lock before touching the network.  Another thread tearing a session
	 * down calls afp_server_remove(), which frees the server AND the
	 * incoming_buffer dsi_recv() reads into; the published mark makes it
	 * wait rather than free underneath us.
	 *
	 * The lock is deliberately NOT held across dsi_recv(): the AFP socket is
	 * blocking, so a server that goes quiet mid-message parks this thread in
	 * read() for as long as it likes, and holding the lock there stalls every
	 * other AFP caller (observed as a completely unresponsive device). */
	afp_server_list_lock();
	s = get_server_base();
	for (;s;s=s->next) {
		if (s->next==s) printf("Danger, recursive loop\n");
		if (FD_ISSET(s->fd,set)) break;
	}
	if (s) afp_server_loop_set(s);
	afp_server_list_unlock();

	if (!s) return 0;

	ret=dsi_recv(s);
	*onfd=&s->fd;
	if (ret==-1) {
		afp_server_closed_by_peer(s);
		loop_disconnect(s);
		rc=-1;
	} else {
		rc=1;
	}

	/* Only now may the server be freed. */
	afp_server_loop_clear();
	return rc;
}

static void deal_with_server_signals(fd_set *set, int * max_fd) 
{

	if (exit_program==1) {
		pthread_create(&ending_thread,NULL,just_end_it_now,NULL);
	}

}

void afp_wait_for_started_loop(void) 
{
	pthread_mutex_lock(&loop_started_mutex);
	while (!loop_started)
		pthread_cond_wait(&loop_started_condition,&loop_started_mutex);
	pthread_mutex_unlock(&loop_started_mutex);
}

static void * afp_main_quick_startup_thread(void * other)
{
	afp_main_loop(-1);
	return NULL;
}


int afp_main_quick_startup(pthread_t * thread)
{
	pthread_t loop_thread;
	pthread_attr_t attr;
	int error;
	pthread_attr_init(&attr);
	/* The default ESP32 pthread stack (3072 bytes) is too small:
	 * dsi_recv + signal handling overflows it, corrupting DSI reply buffers.
	 * 6144 bytes is sufficient for the pselect/recv event loop.
	 * Note: pthread_attr_setstack is not implemented on ESP32 (stub), so we
	 * cannot place the stack in PSRAM; setstacksize allocates from internal RAM.
	 * Hardware MPI must be disabled (CONFIG_MBEDTLS_HARDWARE_MPI not set) so
	 * that mbedtls_mpi_exp_mod uses software bignum and does not require
	 * DMA-accessible (internal-RAM) operand buffers. */
	pthread_attr_setstacksize(&attr, 6144);
	error=pthread_create(&loop_thread, &attr, afp_main_quick_startup_thread, NULL);
	pthread_attr_destroy(&attr);
	/* Without the loop, every request would wait for good. */
	if (error) return -1;
	if (thread)
		memcpy(thread, &loop_thread, sizeof(pthread_t));
	return 0;
}


int afp_main_loop(int command_fd) {
	fd_set ords, oeds;
	struct timespec tv;
	int ret;
	int fderrors=0;
#ifndef AFPFS_POLL_LOOP
	sigset_t sigmask, orig_sigmask;
#endif

	main_thread=pthread_self();

	FD_ZERO(&rds);
	if (command_fd>=0) 
		add_fd(command_fd);



#ifndef AFPFS_POLL_LOOP
	sigemptyset(&sigmask);
	sigaddset(&sigmask,SIGNAL_TO_USE);
	sigprocmask(SIG_BLOCK,&sigmask,&orig_sigmask);

	signal(SIGNAL_TO_USE,termination_handler);
	signal(SIGTERM,termination_handler);
	signal(SIGINT,termination_handler);
#endif
	while(1) {

		ords=rds;
		oeds=rds;
		if (loop_started) {
#ifdef AFPFS_POLL_LOOP
			/* signal_main_thread() does nothing in this mode, so a
			 * 30 s wait would miss an fd added after rds was
			 * copied.  Poll; traffic on an fd already in the set
			 * still wakes the select at once. */
			tv.tv_sec=0;
			tv.tv_nsec=100L*1000L*1000L;	/* 100 ms */
#else
			tv.tv_sec=30;
			tv.tv_nsec=0;
#endif
		} else {
			tv.tv_sec=0;
			tv.tv_nsec=0;
		}

#ifdef AFPFS_POLL_LOOP
		ret=pselect(max_fd,&ords,NULL,&oeds,&tv,NULL);
#else
		ret=pselect(max_fd,&ords,NULL,&oeds,&tv,&orig_sigmask);
#endif
			if (exit_program==2) break;
			if (exit_program==1) {
				pthread_create(&ending_thread,NULL,just_end_it_now,NULL);
			}
		if (ret<0) {
			switch(errno) {
			case EINTR:
				deal_with_server_signals(&rds,&max_fd);
				break;
			case EBADF:
				if (fderrors > 100) {
					log_for_client(NULL,AFPFSD,LOG_ERR,
					"Too many fd errors, exiting\n");
					break;
				} 
				fderrors++;
				continue;
			}
			continue;
		}
		fderrors=0;
		if (ret==0) {
			/* Timeout */
			if (loop_started==0) {
				pthread_mutex_lock(&loop_started_mutex);
				loop_started=1;
				pthread_cond_broadcast(&loop_started_condition);
				pthread_mutex_unlock(&loop_started_mutex);
				if (libafpclient->loop_started) 
					libafpclient->loop_started();
			}
		} else {
			int * onfd;
			fderrors=0;
			switch (process_server_fds(&ords,max_fd,&onfd)) {
			case -1: 
				continue;
			case 1:
				continue;
			}
			if (libafpclient->scan_extra_fds) {
				if (libafpclient->scan_extra_fds(
					command_fd,&ords,&max_fd)>0)
					continue;
			}
		}
	}

	return -1;

}

