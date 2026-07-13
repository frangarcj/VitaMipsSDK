/*
 * PSP Software Development Kit - https://github.com/pspdev
 * -----------------------------------------------------------------------
 * Licensed under the BSD license, see LICENSE in PSPSDK root for details.
 *
 * Copied from PSPSDK samples/libcglue/light_elf/main.c as a source-level
 * conformance test. Keep functional changes out of this file.
 */

#include <stdio.h>

// Specific psp headers
#include <pspuser.h>
#include <pspdebug.h>
#include <pspdisplay.h>
#include <pspmoduleinfo.h>
#include <sys/socket.h>
#include <errno.h>

// We won't fully disable newlib as we are using printf
// However we can disable timezone, pthreads, pipe and socket support
PSP_DISABLE_NEWLIB_PIPE_SUPPORT()
PSP_DISABLE_NEWLIB_SOCKET_SUPPORT()
PSP_DISABLE_NEWLIB_TIMEZONE_SUPPORT()
PSP_DISABLE_NEWLIB_CWD_SUPPORT()
PSP_DISABLE_AUTOSTART_PTHREAD()

// configure PSP stuff
#define VERS    1
#define REVS    0

PSP_MODULE_INFO("Light Hello World", PSP_MODULE_USER, VERS, REVS);
PSP_MAIN_THREAD_ATTR(PSP_THREAD_ATTR_USER);

int main(int argc, char** argv)
{
    while(1) {
        printf("Hello World!\n");
    }

    return 0;
}
