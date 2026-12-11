/* Host test driver for the install screen (install_screen_test.sh):
 *   install_screen_test TITLE_DIR IMAGE   -> prints install_screen_run's result
 * SPDX-License-Identifier: MIT */
#include "install_screen.h"

#include <stdarg.h>
#include <stdio.h>

static void notify(const char *format, ...)
{
    va_list arguments;
    va_start(arguments, format);
    printf("notify: ");
    vprintf(format, arguments);
    printf("\n");
    va_end(arguments);
}

int main(int argc, char **argv)
{
    if (argc != 3)
        return 2;
    printf("%d\n", install_screen_run(argv[1], argv[2], "Grand Theft Auto - San Andreas", "PPSA99540", notify));
    return 0;
}
