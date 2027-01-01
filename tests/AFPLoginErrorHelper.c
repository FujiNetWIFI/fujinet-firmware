#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include "AFPTestClient.h"

static int allocations_until_failure;

static void * failing_malloc(size_t size)
{
	if ((allocations_until_failure>0) && (--allocations_until_failure==0)) return NULL;
	return malloc(size);
}

/* afp.c is compiled here, so that only its own allocations can fail. */
#define malloc failing_malloc
#include "afp.c"
#undef malloc

/* Makes the login methods known and starts the event loop. */
int helper_start(void)
{
	init_uams();
	return helper_start_loop();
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

/* Makes this allocation of afp.c fail, counted from 1.  0 is none. */
void helper_fail_allocation(int number)
{
	allocations_until_failure=number;
}

/* Whether the last helper_fail_allocation() got its failure. */
int helper_allocation_failed(void)
{
	return allocations_until_failure==0;
}
