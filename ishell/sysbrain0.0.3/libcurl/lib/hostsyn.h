#ifndef HEADER_CURL_HOSTSYN_H
#define HEADER_CURL_HOSTSYN_H
#include "curl_setup.h"
#include "curl_addrinfo.h"
#include "hostip.h"
#include <curl/curl.h>
int Curl_resolv_getsock(struct Curl_easy *data, curl_socket_t *socks);
#endif
