HelloX OS only has character shell in kernel mode, now please implement a graphic shell for HelloX:
1. Switch to graphic mode;
2. Print out system prompt, i.e, the string"[system-view]", then show a cursor for user's input;
3. Once a key is stroke, save the key into a buffer, and send a message to kernel(use stub rouinte SendDeviceMessage first);
4. When a enter is stroke, change line and print out system prompt again;
5. Use a good looking font;
6. Should implement a simple window mechanism, with slide bar in right side;
7. Use the code under this directory directly, it's the API and C lib of HelloX os;
8. Compile to PE format with reloc section, freestanding mode;
9. Do not use Nuklear, just draw raw window. On demand rendering, do not render the whole screen only for a key input;
10. Slide bar on right should move up and down;
11. Terminal buffer at least 1024 lines, the C lib offers malloc/free, you can use them;
12. Entry point is main, not _hx_main. _hx_main is C lib's entry, please link the gshell and C lib together;

Please write a implement solution for approve, then begin the development and test it in HelloX VM.

All new write source code should be put into ./gshell directory of current dir(~/hellox/v190/gshell).

