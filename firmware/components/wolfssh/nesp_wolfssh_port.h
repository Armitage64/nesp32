/* Included before each of wolfSSH's files (CMakeLists.txt, and the tests'
 * build). wolfSSH asks the server for a terminal of the type in the
 * environment's TERM only where it has sys/ioctl.h (HAVE_SYS_IOCTL_H);
 * without it the type is always "xterm", whose sequences NESterm does not
 * all have. ESP-IDF's sys/ioctl.h has ioctl() but not a terminal's size:
 * these are given here, and ioctl() on the console fails, so wolfSSH asks
 * for 80 by 24 and nesp_ssh tells the server the real size after. */
#ifndef NESP_WOLFSSH_PORT_H
#define NESP_WOLFSSH_PORT_H

#include <sys/ioctl.h>
#include <unistd.h>

#ifdef ESP_PLATFORM
#ifndef TIOCGWINSZ
#define TIOCGWINSZ 0x5413
struct winsize {
    unsigned short ws_row;
    unsigned short ws_col;
    unsigned short ws_xpixel;
    unsigned short ws_ypixel;
};
#endif
#endif

#endif
