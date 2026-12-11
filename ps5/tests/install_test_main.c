/* Host driver for ps5/src/install.c (ps5/tests/install_test.sh).
 *   install_test check FILE          prints install_check_xbe_file's answer
 *   install_test install GAME DUMP   runs install_game, prints its result
 * SPDX-License-Identifier: MIT */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "install.h"

static void tell(const char *format, ...)
{
    va_list args;
    va_start(args, format);
    printf("  notify: ");
    vprintf(format, args);
    putchar('\n');
    va_end(args);
}

int main(int argc, char **argv)
{
    if (argc == 3 && !strcmp(argv[1], "check")) {
        printf("%d\n", install_check_xbe_file(argv[2]));
        return 0;
    }
    if (argc == 4 && !strcmp(argv[1], "install")) {
        printf("%d\n", install_game(argv[2], argv[3], tell));
        return 0;
    }
    fprintf(stderr, "usage: install_test check FILE | install GAME_DIR DUMP_DIR\n");
    return 2;
}
