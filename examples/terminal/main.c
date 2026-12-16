#define SUMMA_DRON_IMPLEMENTATION
#define SUMMA_TERMINAL_IMPLEMENTATION
#include <stdio.h>
#include <string.h>
#include <summa/terminal/terminal.h>

int main(void) {
    SummaTerminal term = {0};
    if (!summa_terminal_init(&term, 48u, 6u))
        return 1;
    const char* demo = "\x1b]2;ExampleTerm\x07\x1b[32msumma$ \x1b[0mecho hello\r\nhello world\r\n";
    summa_terminal_feed(&term, demo, strlen(demo));
    char screen[512];
    summa_terminal_copy_screen_text(&term, screen, sizeof(screen));
    printf("[%s]\n%s\n", term.title, screen);
    summa_terminal_free(&term);
    return 0;
}
