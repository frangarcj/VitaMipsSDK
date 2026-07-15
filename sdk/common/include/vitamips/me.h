#ifndef VITAMIPS_ME_H
#define VITAMIPS_ME_H

#include <stdint.h>

#define VITAMIPS_ME_MODE            6u
#define VITAMIPS_ME_CHANNEL         2u
#define VITAMIPS_ME_BOOT            0xC5Eu
#define VITAMIPS_ME_EXEC_SHORT      0xC5Fu
#define VITAMIPS_ME_EXEC_LONG       0xC60u
#define VITAMIPS_ME_SHORT_ARGS      4u
#define VITAMIPS_ME_LONG_ARGS       9u
#define VITAMIPS_ME_MAX_SUBCOMMAND  399u
#define VITAMIPS_ME_ERROR_INVALID_SUBCOMMAND ((int32_t)0x80000003u)

#endif
