/* ishell.h - Intent Shell: intent engine for HelloX graphic shell
 *
 * When the user types a command that's not found in gshell's command table,
 * ishell_process() sends it to DeepSeek API (via sysbrain's HTTP/TLS stack)
 * and interprets the response:
 *
 *   [ANSWER]text[/ANSWER]   →  display text via term_puts
 *   [SHELL]cmd1\ncmd2[/SHELL] →  execute command sequence via cmd_dispatch
 *
 * Dependencies:
 *   - sysbrain's deepseek_repl.c HTTP/TLS pattern
 *   - cJSON for JSON parsing
 *   - wolfSSL for TLS
 *   - lwIP sockets (provided by HelloX)
 */

#ifndef __ISHELL_H__
#define __ISHELL_H__

/* System prompt template for DeepSeek.
 * {cmdlist} is replaced by the actual command list at runtime.
 * Tells the model to distinguish between answering questions
 * and generating shell command sequences. */
#define ISHELL_SYSPROMPT_PREFIX \
    "You are a shell command engine for the HelloX operating system. " \
    "A user types natural language or commands into the shell. " \
    "Respond in one of two formats:\n\n" \
    "[ANSWER]...[/ANSWER]\n" \
    "  Use this when the user asks a question or wants information. " \
    "  The text between the tags will be displayed to the user.\n\n" \
    "[SHELL]...[/SHELL]\n" \
    "  Use this when the user's intent requires executing shell commands. " \
    "  Put one command per line. Each command will be executed in sequence.\n\n" \
    "Available commands:\n"

#define ISHELL_SYSPROMPT_SUFFIX \
    "\n" \
    "When the user types a command name with arguments that exists " \
    "in the list above, execute it directly — DO NOT wrap it in [SHELL] or [ANSWER]. " \
    "Only wrap in [SHELL] when the user describes a multi-step task.\n" \
    "If the input is a question or not a shell command, use [ANSWER].\n" \
    "Keep [ANSWER] responses concise. Output in Chinese for Chinese queries.\n"

/* Maximum sizes */
#define ISHELL_INPUT_MAX    256    /* user input line */
#define ISHELL_RESPONSE_MAX (64 * 1024)  /* LLM response buffer */
#define ISHELL_REQ_BUF_SIZE (96 * 1024)  /* HTTP request buffer (sysprompt + user msg) */
#define ISHELL_API_KEY_MAX  256

/* API key file path (on HelloX file system) */
#define ISHELL_API_KEY_FILE "c:\\syscfg\\deepseek.key"
#define ISHELL_CA_CERT_FILE "c:\\syscfg\\ca.pem"

/* DeepSeek API endpoint */
#define DEEPSEEK_HOST        "api.deepseek.com"
#define DEEPSEEK_PORT        443
#define DEEPSEEK_API_PATH    "/chat/completions"

/* Fixed IP for DeepSeek (fallback if DNS fails) */
#define DEEPSEEK_API_ADDR    "119.188.44.230"

/* Response tag markers */
#define ISHELL_TAG_ANSWER_START  "[ANSWER]"
#define ISHELL_TAG_ANSWER_END    "[/ANSWER]"
#define ISHELL_TAG_SHELL_START   "[SHELL]"
#define ISHELL_TAG_SHELL_END     "[/SHELL]"

/* Return values */
#define ISHELL_OK        0
#define ISHELL_FAIL      -1
#define ISHELL_NO_ACTION 1   /* input not touched (e.g., network unavailable) */

/* ===================================================================
 * Public API
 * =================================================================== */

/* Initialize the intent engine (load API key, prepare wolfSSL).
 * Returns 0 on success, -1 on failure. */
int ishell_init(void);

/* Process a user input line through the intent engine.
 * Called when cmd_dispatch() fails to find the command.
 * 
 * If the input is a known command (e.g., "help"), returns ISHELL_NO_ACTION.
 * If the input triggers an API call, synchronously waits for response.
 *
 * Returns:
 *   0            — successfully handled (output printed to terminal)
 *   ISHELL_FAIL  — error (already printed error message)
 *   ISHELL_NO_ACTION — not handled, caller should fall back to "unknown command"
 */
int ishell_process(const char* input);

/* Cleanup wolfSSL and resources. */
void ishell_cleanup(void);

#endif /* __ISHELL_H__ */
