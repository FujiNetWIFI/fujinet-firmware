/*
 *  server_match.c
 *
 *  Decides whether an existing server login can serve a new request.
 *  Kept free of the rest of the library so it can be tested alone.
 */

#include <string.h>

#include "server_match.h"

int afp_sockaddr_equal(const struct sockaddr * first, const struct sockaddr * second)
{
	if ((first==NULL) || (second==NULL)) return 0;
	if (first->sa_family!=second->sa_family) return 0;

	switch (first->sa_family) {
	case AF_INET: {
		const struct sockaddr_in * first_in=(const struct sockaddr_in *) first;
		const struct sockaddr_in * second_in=(const struct sockaddr_in *) second;
		return (first_in->sin_port==second_in->sin_port) &&
			(first_in->sin_addr.s_addr==second_in->sin_addr.s_addr);
	}
	case AF_INET6: {
		const struct sockaddr_in6 * first_in6=(const struct sockaddr_in6 *) first;
		const struct sockaddr_in6 * second_in6=(const struct sockaddr_in6 *) second;
		return (first_in6->sin6_port==second_in6->sin6_port) &&
			(memcmp(&first_in6->sin6_addr,&second_in6->sin6_addr,
				sizeof(first_in6->sin6_addr))==0);
	}
	}
	return 0;
}

int afp_addrinfo_has(const struct addrinfo * list, const struct sockaddr * addr)
{
	const struct addrinfo * entry;

	for (entry=list;entry;entry=entry->ai_next)
		if (afp_sockaddr_equal(entry->ai_addr,addr)) return 1;
	return 0;
}

int afp_same_user(const char * first, const char * second)
{
	if (first==NULL) first="";
	if (second==NULL) second="";
	return strcmp(first,second)==0;
}

int afp_login_reusable(int logged_in, const char * have_user,
	const char * want_user)
{
	return logged_in && afp_same_user(have_user,want_user);
}
