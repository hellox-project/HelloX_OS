
/*
 * ssh.c - HelloX SSH2 client session wrapper (user-space).
 *
 * This module adapts the PuTTY-derived SSH2 protocol core (see the
 * cipher/ directory) to the HelloX user-space runtime. It provides:
 *   - the small block allocator (ssh_new/ssh_rnew/ssh_free) used by the
 *     protocol core through the snewn/sresize/sfree macros;
 *   - a session API (connect, account, terminal, send, teardown);
 *   - a background receive thread, driven by CreateUserThread, which
 *     reads raw socket bytes and feeds them into ssh_msg_analyze().
 *
 * The kernel-space counterpart of this file lives in kernel/ssh/ssh.c;
 * the difference here is that kernel thread APIs and the shell's global
 * thread handle are replaced by user-space equivalents.
 */

#include "ssh_def.h"
#include "ssh/ssh.h"

/* 4-byte size header stored in front of every allocated block. */
#define MEM_HEAD 4

/* Handle of the background receive thread of the current session. */
static HANDLE s_pSsh_Recv_ThreadObj = NULL;

/* ------------------------------------------------------------------ */
/* Small block allocator used by the protocol core.                    */
/* ------------------------------------------------------------------ */
void* ssh_new(int size)
{
	uint32* p = (uint32*)malloc(size + MEM_HEAD);

	if (NULL == p)
	{
		return NULL;
	}

	memset(p, 0, size + MEM_HEAD);
	*p = size;
	p++;

	return (void*)p;
}

void* ssh_rnew(void* p, int nsize)
{
	uint32* np = NULL;

	np = (uint32*)ssh_new(nsize);
	if (np && p)
	{
		uint32* op = (uint32*)p;
		int cpsize = 0;

		op--;
		cpsize = (int)(*op);

		if (cpsize > nsize)
		{
			cpsize = nsize;
		}

		memcpy(np, p, cpsize);
		ssh_free(p);
	}

	return np;
}

void ssh_free(void* p)
{
	uint32* op = (uint32*)p;

	if (op)
	{
		op--;
		free(op);
	}
}

/* ------------------------------------------------------------------ */
/* Background receive thread.                                          */
/* ------------------------------------------------------------------ */
static DWORD ssh_recv_thread(LPVOID p)
{
	ssh_session* ssh_obj = (ssh_session*)p;
	ssh_callbk pcall = (ssh_callbk)ssh_obj->pcb;
	uint8* recvbuf = NULL;
	int ret = S_OK;

	recvbuf = (uint8*)ssh_new(SSH_NETBUF_LEN);
	if (NULL == recvbuf)
	{
		ssh_obj->error_id = SSH_ERROR_NETWORK;
		pcall(SSH_OTHER_ERROR, NULL, 0, ssh_obj->wp);
		ExitThread(0);
		return 0;
	}

	while (1)
	{
		int recvlen = recv(ssh_obj->sd, recvbuf, SSH_NETBUF_LEN, 0);

		if (recvlen <= 0)
		{
			/* Connection closed or fatal transport error. */
			ssh_obj->error_id = SSH_ERROR_NETWORK;
			pcall(SSH_NETWORK_ERROR, NULL, 0, ssh_obj->wp);
			break;
		}

		ret = ssh_msg_analyze(ssh_obj, (uint8*)recvbuf, recvlen);
		if (ret != S_OK && ret != S_NEED_MORE_DATA)
		{
			break;
		}
	}

	if (ret == S_OTHER_ERR)
	{
		ssh_callbk pcall2 = (ssh_callbk)ssh_obj->pcb;
		pcall2(SSH_OTHER_ERROR, NULL, 0, ssh_obj->wp);
	}

	closesocket(ssh_obj->sd);
	ssh_free(recvbuf);

	ExitThread(0);
	return 0;
}

/* ------------------------------------------------------------------ */
/* Session API.                                                        */
/* ------------------------------------------------------------------ */
void* ssh_new_seesion(char* server, int port, ssh_callbk pcall,
	unsigned int wparam)
{
	ssh_session* ssh_obj = NULL;

	ssh_obj = (ssh_session*)ssh_new(sizeof(ssh_session));
	if (NULL == ssh_obj)
	{
		return NULL;
	}

	ssh_obj->pcb = (void*)pcall;
	ssh_obj->wp = wparam;
	ssh_obj->sd = -1;

	strncpy(ssh_obj->address, server, sizeof(ssh_obj->address) - 1);
	ssh_obj->address[sizeof(ssh_obj->address) - 1] = 0;
	ssh_obj->port = port;

	return (void*)ssh_obj;
}

int ssh_set_terminal(void* p, int rows, int cols)
{
	ssh_session* ssh_obj = (ssh_session*)p;

	if (NULL == ssh_obj)
	{
		return S_FALSE;
	}

	ssh_obj->term_rows = rows;
	ssh_obj->term_cols = cols;

	return S_OK;
}

int ssh_set_account(void* p, char* user, char* passwd)
{
	ssh_session* ssh_obj = (ssh_session*)p;

	if (NULL == ssh_obj)
	{
		return S_FALSE;
	}

	strncpy(ssh_obj->username, user, sizeof(ssh_obj->username) - 1);
	ssh_obj->username[sizeof(ssh_obj->username) - 1] = 0;
	strncpy(ssh_obj->password, passwd, sizeof(ssh_obj->password) - 1);
	ssh_obj->password[sizeof(ssh_obj->password) - 1] = 0;

	return TRUE;
}

int ssh_start_seesion(void* p)
{
	ssh_session* ssh_obj = (ssh_session*)p;
	struct sockaddr_in sin;
	int len = sizeof(sin);

	if (NULL == ssh_obj)
	{
		return FALSE;
	}

	ssh_obj->sd = (int)socket(AF_INET, SOCK_STREAM, 0);
	_hx_printf("[ssh] socket() = %d\r\n", ssh_obj->sd);
	if (ssh_obj->sd < 0)
	{
		ssh_obj->error_id = SSH_ERROR_NETWORK;
		return FALSE;
	}

	memset(&sin, 0, sizeof(sin));
	sin.sin_family = AF_INET;
	sin.sin_port = htons(ssh_obj->port);
	sin.sin_addr.s_addr = inet_addr(ssh_obj->address);

	_hx_printf("[ssh] sin: family=%d port=%d addr=0x%X sizeof(sin)=%d sizeof(sockaddr)=%d\r\n",
		(int)sin.sin_family, ssh_obj->port,
		(unsigned int)sin.sin_addr.s_addr, (int)sizeof(sin),
		(int)sizeof(struct sockaddr));

	{
		int _cr = connect(ssh_obj->sd, (struct sockaddr*)&sin, len);
		_hx_printf("[ssh] connect() = %d, len=%d, port=%d, addr=0x%X\r\n",
			_cr, len, ssh_obj->port, (unsigned int)sin.sin_addr.s_addr);
		if (_cr < 0)
		{
			closesocket(ssh_obj->sd);
			ssh_obj->sd = -1;
			ssh_obj->error_id = SSH_ERROR_NETWORK;
			return FALSE;
		}
	}

	s_pSsh_Recv_ThreadObj = CreateUserThread(
		THREAD_STATUS_READY,
		PRIORITY_LEVEL_HIGH,
		ssh_recv_thread,
		p,
		"ssh_recv");

	if (NULL == s_pSsh_Recv_ThreadObj)
	{
		closesocket(ssh_obj->sd);
		ssh_obj->sd = -1;
		ssh_obj->error_id = SSH_ERROR_NETWORK;
		return FALSE;
	}

	return TRUE;
}

int ssh_get_errid(void* p)
{
	ssh_session* ssh_obj = (ssh_session*)p;

	if (ssh_obj)
	{
		return ssh_obj->error_id;
	}

	return SSH_ERROR;
}

int ssh_send_msg(void* p, const char* buf, int len)
{
	ssh_session* ssh_obj = (ssh_session*)p;

	if (NULL == ssh_obj)
	{
		return S_FALSE;
	}

	if (ssh_obj->error_id != SSH_ERROR_NO)
	{
		return S_FALSE;
	}

	ssh_send_text(ssh_obj, buf, len);

	return S_OK;
}

void ssh_free_seesion(void* p)
{
	ssh_session* ssh_obj = (ssh_session*)p;

	if (NULL == ssh_obj)
	{
		return;
	}

	/* Unblock and stop the background receive thread. */
	if (ssh_obj->sd >= 0)
	{
		closesocket(ssh_obj->sd);
		ssh_obj->sd = -1;
	}

	if (s_pSsh_Recv_ThreadObj)
	{
		WaitForThisObjectEx(s_pSsh_Recv_ThreadObj, 5000);
		DestroyUserThread(s_pSsh_Recv_ThreadObj);
		s_pSsh_Recv_ThreadObj = NULL;
	}

	/* Release cipher/mac/compression contexts. */
	if (ssh_obj->sc_cipher_ctx && ssh_obj->sccipher)
	{
		ssh_obj->sccipher->free_context(ssh_obj->sc_cipher_ctx);
	}
	if (ssh_obj->cs_cipher_ctx && ssh_obj->cscipher)
	{
		ssh_obj->cscipher->free_context(ssh_obj->cs_cipher_ctx);
	}
	if (ssh_obj->cs_mac_ctx && ssh_obj->csmac)
	{
		ssh_obj->csmac->free_context(ssh_obj->cs_mac_ctx);
	}
	if (ssh_obj->sc_mac_ctx && ssh_obj->scmac)
	{
		ssh_obj->scmac->free_context(ssh_obj->sc_mac_ctx);
	}
	if (ssh_obj->cs_comp_ctx && ssh_obj->cscomp)
	{
		ssh_obj->cscomp->compress_cleanup(ssh_obj->cs_comp_ctx);
	}
	if (ssh_obj->sc_comp_ctx && ssh_obj->sccomp)
	{
		ssh_obj->sccomp->decompress_cleanup(ssh_obj->sc_comp_ctx);
	}

	ssh_free(ssh_obj->hostkey_str);
	ssh_free(ssh_obj->deferred_send_data);
	ssh_free(ssh_obj->mainchan);
	ssh_free(ssh_obj->v_s);
	ssh_free(ssh_obj->v_c);
	ssh_free(ssh_obj->trans_state);
	ssh_free(ssh_obj);
}
