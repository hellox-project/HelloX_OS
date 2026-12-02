/*
 * main.c - HelloX SSH2 command-line client application.
 *
 * This is the user-facing entry point of the SSH client. It parses the
 * command line, optionally prompts for credentials, starts an SSH2
 * session through the session API (ssh/ssh.h), and then drives an
 * interactive keyboard loop: keystrokes are translated and sent to the
 * remote shell, while server output is printed to the console via the
 * asynchronous callback.
 *
 * Usage:
 *   sshclient <host> <port> [username] [password]
 */

#include <hellox.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#include "ssh_def.h"
#include "ssh/ssh.h"

/* Default terminal geometry requested from the remote PTY. */
#define SSH_DEFAULT_ROWS 24
#define SSH_DEFAULT_COLS 80

/* Buffer size used when prompting for credentials. */
#define MAX_INPUT_LEN 64

/* ------------------------------------------------------------------ */
/* Global session state shared between the receive thread callback and */
/* the keyboard loop in the main thread.                               */
/* ------------------------------------------------------------------ */
static int  g_bExit = 0;              /* set when the session must end. */
static int  g_bLoggedIn = 0;          /* set once server text arrives.  */
static void* g_pSshObj = NULL;        /* active session handle.         */

/* Modifier key state (VK_CONTROL/VK_ALT/...) indexed by VK code. */
static int g_key_state[256] = { 0 };

/* ------------------------------------------------------------------ */
/* Output helpers.                                                     */
/* ------------------------------------------------------------------ */

/* Print decoded server text, stripping ANSI/VT100 escape sequences. */
static void print_server_text(const char* src, int len)
{
	char* dst = NULL;

	if (NULL == src || len <= 0)
	{
		return;
	}

	dst = (char*)malloc(len + 1);
	if (NULL == dst)
	{
		return;
	}

	memset(dst, 0, len + 1);
	analyze_str(src, len, dst);
	_hx_printf("%s", dst);
	free(dst);
}

/* ------------------------------------------------------------------ */
/* SSH session callback (invoked from the background receive thread).  */
/* ------------------------------------------------------------------ */
static int SshCallback(unsigned int code, const char* txtbuf,
	unsigned int len, unsigned int wp)
{
	switch (code)
	{
	case SSH_SVR_TEXT:
		print_server_text(txtbuf, (int)len);
		g_bLoggedIn = 1;
		break;

	case SSH_USER_LOGOUT:
		g_bExit = 1;
		_hx_printf("\r\n[ssh] remote session closed.\r\n");
		break;

	case SSH_NETWORK_ERROR:
		g_bExit = 1;
		_hx_printf("\r\n[ssh] connection lost.\r\n");
		break;

	case SSH_AUTH_ERROR:
		g_bExit = 1;
		_hx_printf("\r\n[ssh] authentication failed (bad username or password).\r\n");
		break;

	case SSH_OTHER_ERROR:
		g_bExit = 1;
		_hx_printf("\r\n[ssh] protocol error, err_id=%d\r\n",
			ssh_get_errid(g_pSshObj));
		break;

	default:
		break;
	}

	return 0;
}

/* ------------------------------------------------------------------ */
/* Keyboard helpers.                                                   */
/* ------------------------------------------------------------------ */

/* Block until a key event arrives. Returns the key code, or 0 for an
 * up/ignored event. *is_vk is set when the event is a virtual key. */
static int read_key(int* is_vk)
{
	MSG msg;

	*is_vk = 0;

	GetMessage(&msg);

	switch (msg.command)
	{
	case KERNEL_MESSAGE_AKDOWN:
		return (int)(msg.lParam & 0xFF);

	case KERNEL_MESSAGE_AKUP:
		g_key_state[(int)(msg.lParam & 0xFF)] = 0;
		return 0;

	case KERNEL_MESSAGE_VKDOWN:
		*is_vk = 1;
		return (int)(msg.lParam & 0xFF);

	case KERNEL_MESSAGE_VKUP:
		g_key_state[(int)(msg.lParam & 0xFF)] = 0;
		return 0;

	default:
		return 0;
	}
}

/* True if the virtual key is a pure modifier (not forwarded). */
static int is_modifier_key(int key)
{
	return (key == VK_SHIFT || key == VK_CONTROL || key == VK_ALT ||
		key == VK_CAPS_LOCK || key == VK_MENU ||
		key == VK_LWIN || key == VK_RWIN);
}

/* Translate an ASCII key (with ctrl/alt modifiers applied) into
 * bytes to send to the remote shell. Returns the number of bytes. */
static int translate_ascii(int key, char* out)
{
	if (g_key_state[VK_CONTROL])
	{
		if (key >= 'a' && key <= 'z')
		{
			out[0] = (char)(key - 'a' + 1);
		}
		else if (key >= 'A' && key <= 'Z')
		{
			out[0] = (char)(key - 'A' + 1);
		}
		else
		{
			out[0] = (char)key;
		}
		return 1;
	}
	else if (g_key_state[VK_ALT])
	{
		out[0] = 0x1B;
		out[1] = (char)key;
		return 2;
	}
	else
	{
		out[0] = (char)key;
		return 1;
	}
}

/* Translate a virtual key (cursor/edit keys) into an escape sequence.
 * Returns the number of bytes, or 0 if the key is not forwarded. */
static int translate_vkey(int key, char* out)
{
	switch (key)
	{
	case VK_UPARROW:    out[0] = 0x1B; out[1] = '['; out[2] = 'A'; return 3;
	case VK_DOWNARROW:  out[0] = 0x1B; out[1] = '['; out[2] = 'B'; return 3;
	case VK_RIGHTARROW: out[0] = 0x1B; out[1] = '['; out[2] = 'C'; return 3;
	case VK_LEFTARROW:  out[0] = 0x1B; out[1] = '['; out[2] = 'D'; return 3;
	case VK_HOME:       out[0] = 0x1B; out[1] = '['; out[2] = 'H'; return 3;
	case VK_END:        out[0] = 0x1B; out[1] = '['; out[2] = 'F'; return 3;
	case VK_DELETE:     out[0] = 0x1B; out[1] = '['; out[2] = '3'; out[3] = '~'; return 4;
	case VK_PAGEUP:     out[0] = 0x1B; out[1] = '['; out[2] = '5'; out[3] = '~'; return 4;
	case VK_PAGEDOWN:   out[0] = 0x1B; out[1] = '['; out[2] = '6'; out[3] = '~'; return 4;
	default:
		return 0;
	}
}

/* Read a line of input from the keyboard into buf, echoing characters
 * when 'echo' is set. Returns TRUE on Enter, FALSE on error. */
static int read_line(const char* prompt, char* buf, int maxlen, int echo)
{
	int pos = 0;
	int is_vk = 0;
	int key = 0;

	buf[0] = 0;

	if (prompt)
	{
		_hx_printf("%s", prompt);
	}

	while (1)
	{
		key = read_key(&is_vk);

		if (key == 0)
		{
			continue;
		}

		if (is_vk)
		{
			continue; /* ignore virtual keys while editing. */
		}

		if (key == VK_RETURN)
		{
			_hx_printf("\r\n");
			buf[pos] = 0;
			return 1;
		}
		else if (key == VK_BACKSPACE)
		{
			if (pos > 0)
			{
				pos--;
				buf[pos] = 0;
				if (echo)
				{
					_hx_printf("\b \b");
				}
			}
		}
		else if (key >= 0x20 && key < 0x7F)
		{
			if (pos >= maxlen - 1)
			{
				continue;
			}
			buf[pos++] = (char)key;
			buf[pos] = 0;
			if (echo)
			{
				_hx_printf("%c", (char)key);
			}
		}
	}
}

/* ------------------------------------------------------------------ */
/* Interactive keyboard loop.                                          */
/* ------------------------------------------------------------------ */
static void run_session_loop(void* session)
{
	while (!g_bExit)
	{
		MSG msg;

		if (PeekMessage(&msg))
		{
			int key = (int)(msg.lParam & 0xFF);
			char out[8];
			int n = 0;

			switch (msg.command)
			{
			case KERNEL_MESSAGE_AKDOWN:
				n = translate_ascii(key, out);
				break;

			case KERNEL_MESSAGE_AKUP:
				g_key_state[key] = 0;
				break;

			case KERNEL_MESSAGE_VKDOWN:
				if (is_modifier_key(key))
				{
					g_key_state[key] = 1;
				}
				else
				{
					n = translate_vkey(key, out);
				}
				break;

			case KERNEL_MESSAGE_VKUP:
				g_key_state[key] = 0;
				break;

			default:
				break;
			}

			if (n > 0)
			{
				if (ssh_send_msg(session, out, n) != S_OK)
				{
					g_bExit = 1;
				}
			}
		}
		else
		{
			Sleep(20);
		}
	}
}

/* ------------------------------------------------------------------ */
/* Application entry points.                                           */
/* ------------------------------------------------------------------ */

int main(int argc, char* argv[])
{
	char server[64];
	int port;
	char user[64];
	char pass[64];

	if (argc < 3)
	{
		_hx_printf("Usage: sshclient <host> <port> [username] [password]\r\n");
		return -1;
	}

	strncpy(server, argv[1], sizeof(server) - 1);
	server[sizeof(server) - 1] = 0;
	port = atoi(argv[2]);

	if (argc >= 5)
	{
		strncpy(user, argv[3], sizeof(user) - 1);
		user[sizeof(user) - 1] = 0;
		strncpy(pass, argv[4], sizeof(pass) - 1);
		pass[sizeof(pass) - 1] = 0;
	}
	else
	{
		read_line("Username: ", user, sizeof(user), 1);
		read_line("Password: ", pass, sizeof(pass), 0);
	}

	g_bExit = 0;
	g_bLoggedIn = 0;

	_hx_printf("[main] argc=%d\r\n", argc);
	_hx_printf("[main] argv[0]=%s\r\n", argv[0] ? argv[0] : "(null)");
	_hx_printf("[main] argv[1]=%s\r\n", argv[1] ? argv[1] : "(null)");
	_hx_printf("[main] argv[2]=%s\r\n", argv[2] ? argv[2] : "(null)");
	_hx_printf("[main] argv[3]=%s\r\n", argv[3] ? argv[3] : "(null)");
	_hx_printf("[main] argv[4]=%s\r\n", argv[4] ? argv[4] : "(null)");
	_hx_printf("[main] server=%s port=%d\r\n", server, port);

	g_pSshObj = ssh_new_seesion(server, port, SshCallback, 0);
	if (NULL == g_pSshObj)
	{
		_hx_printf("[ssh] failed to allocate session.\r\n");
		return -1;
	}

	ssh_set_terminal(g_pSshObj, SSH_DEFAULT_ROWS, SSH_DEFAULT_COLS);
	ssh_set_account(g_pSshObj, user, pass);

	if (!ssh_start_seesion(g_pSshObj))
	{
		_hx_printf("[ssh] failed to connect to %s:%d (err=%d).\r\n",
			server, port, ssh_get_errid(g_pSshObj));
		ssh_free_seesion(g_pSshObj);
		g_pSshObj = NULL;
		return -1;
	}

	/* Give the key exchange/authentication a moment to complete. */
	Sleep(200);

	if (g_bExit)
	{
		/* Authentication or transport failed before the shell opened. */
		ssh_free_seesion(g_pSshObj);
		g_pSshObj = NULL;
		return -1;
	}

	_hx_printf("[ssh] connected to %s:%d, type 'exit' to leave.\r\n",
		server, port);

	run_session_loop(g_pSshObj);

	ssh_free_seesion(g_pSshObj);
	g_pSshObj = NULL;

	_hx_printf("[ssh] session closed.\r\n");

	return 0;
}

/* Unified entry point of the HelloX application image. */
int _hx_main(int argc, char* argv[])
{
	_hx_printf("HelloX SSH Client V1.0\r\n");
	return main(argc, argv);
}
