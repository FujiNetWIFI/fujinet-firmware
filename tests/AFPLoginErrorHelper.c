#include <errno.h>
#include <pthread.h>
#include <string.h>

#include "afp.h"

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

/* Returns when the loop runs, because it forgets connections made earlier. */
int helper_start(void)
{
	int error;

	libafpclient_register(NULL);
	libafpclient->loop_started=loop_started;
	init_uams();
	error=afp_main_quick_startup(NULL);
	if (error!=0) return error;
	pthread_mutex_lock(&loop_mutex);
	while (!loop_running) pthread_cond_wait(&loop_condition,&loop_mutex);
	pthread_mutex_unlock(&loop_mutex);
	return 0;
}

/* Logs in as a guest and returns the errno it fails with, or 0. */
int helper_login_error(const char * host, int port)
{
	struct afp_connection_request request;

	memset(&request,0,sizeof(request));
	afp_default_url(&request.url);
	request.url.port=port;
	request.uam_mask=default_uams_mask();
	strcpy(request.url.servername,host);

	/* No failure here gives this one. */
	errno=EDOM;
	return (afp_server_full_connect(NULL,&request)!=NULL) ? 0 : errno;
}
