#include <errno.h>
#include <string.h>

#include "AFPTestClient.h"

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
