
/*
 * ssh/ssh.h - HelloX SSH2 client session API (user-space).
 *
 * This header defines the session abstraction and the asynchronous
 * callback codes used by the PuTTY-derived SSH2 protocol core
 * (cipher/ssh_msg.c). It is the user-space counterpart of the kernel
 * header found at kernel/include/ssh/ssh.h.
 *
 * The protocol core is driven by a background receive thread created
 * inside ssh_start_seesion(); it feeds incoming bytes into
 * ssh_msg_analyze() and reports state changes to the application
 * through the ssh_callbk callback registered at session creation time.
 */

#ifndef __SSH_CLIENT_H_
#define __SSH_CLIENT_H_

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/* Internal error ids (set in session->error_id). */
#define SSH_ERROR_NO         0
#define SSH_ERROR_NETWORK    1
#define SSH_ERROR_STEP1      1
#define SSH_ERROR_STEP2      2
#define SSH_ERROR_STEP3      3
#define SSH_ERROR_STEP4      4
#define SSH_ERROR_STEP5      5
#define SSH_ERROR_AUTH       6  /* username or password error */
#define SSH_ERROR_STEP7      7
#define SSH_ERROR_STEP8      8

/* Generic error id. */
#define SSH_ERROR            -1

/*
 * Asynchronous callback codes delivered to the application.
 *   SSH_SVR_TEXT       - decoded server output (txtbuf/len are valid).
 *   SSH_USER_LOGOUT    - remote peer closed the session.
 *   SSH_REQ_ACCOUNT    - reserved (account prompting), currently unused.
 *   SSH_NETWORK_ERROR  - transport failure/disconnect.
 *   SSH_AUTH_ERROR     - username or password rejected.
 *   SSH_OTHER_ERROR    - protocol error, use ssh_get_errid() for detail.
 */
#define SSH_SVR_TEXT        100
#define SSH_USER_LOGOUT     101
#define SSH_REQ_ACCOUNT     102
#define SSH_NETWORK_ERROR   103
#define SSH_AUTH_ERROR      104
#define SSH_OTHER_ERROR     105

/*
 * Application callback. The callback is always invoked from the context
 * of the background receive thread, so it must be fast and must not
 * block. For SSH_SVR_TEXT, txtbuf points to 'len' bytes of decoded
 * server output; the buffer is only valid for the duration of the call.
 */
typedef int (*ssh_callbk)(unsigned int code,
	const char* txtbuf,
	unsigned int len,
	unsigned int wp);

/* Create a session descriptor (does not connect yet). */
void* ssh_new_seesion(char* server, int port, ssh_callbk pcall,
	unsigned int wparam);

/* Set terminal geometry (rows x cols) for the PTY request. */
int ssh_set_terminal(void* p, int rows, int cols);

/* Start the session: connect, perform key exchange and authentication,
 * and spawn the background receive thread. */
int ssh_start_seesion(void* p);

/* Set the account credentials used for password authentication. */
int ssh_set_account(void* p, char* user, char* passwd);

/* Return the current error id. */
int ssh_get_errid(void* p);

/* Send raw bytes to the remote shell (keyboard input). */
int ssh_send_msg(void* p, const char* buf, int len);

/* Tear down the session, close the socket and free all resources. */
void ssh_free_seesion(void* p);

#ifdef __cplusplus
}
#endif

#endif /* __SSH_CLIENT_H_ */
