#ifndef PSVITA_RE_KERMIT_PROTOCOL_H
#define PSVITA_RE_KERMIT_PROTOCOL_H

#include <stddef.h>
#include <stdint.h>

/* Wire-format declarations. Addresses are 32-bit PSP/MIPS addresses, never
 * native host pointers. */

/* These service names come from the PSP producers/ARM client. SceCompat itself
 * treats every numeric value 0..15 as an identical opaque queue index. */
enum SceKermitMode {
    SCE_KERMIT_MODE_NONE = 0,
    SCE_KERMIT_MODE_UNKNOWN_1 = 1,
    SCE_KERMIT_MODE_UNKNOWN_2 = 2,
    SCE_KERMIT_MODE_MSFS = 3,
    SCE_KERMIT_MODE_FLASHFS = 4,
    SCE_KERMIT_MODE_AUDIO_OUT = 5,
    SCE_KERMIT_MODE_ME = 6,
    SCE_KERMIT_MODE_LOWIO = 7,
    SCE_KERMIT_MODE_USBPSPCM = 8,
    SCE_KERMIT_MODE_PERIPHERAL = 9,
    SCE_KERMIT_MODE_WLAN = 10,
    SCE_KERMIT_MODE_AUDIO_IN = 11,
    SCE_KERMIT_MODE_USB = 12,
    SCE_KERMIT_MODE_UTILITY = 13,
    SCE_KERMIT_MODE_EXTRA_1 = 14,
    SCE_KERMIT_MODE_EXTRA_2 = 15,
    SCE_KERMIT_MODE_COUNT = 16
};

enum SceKermitVirtualInterrupt {
    SCE_KERMIT_VIRQ_NONE = 0,
    SCE_KERMIT_VIRQ_AUDIO_CH1 = 1,
    SCE_KERMIT_VIRQ_AUDIO_CH2 = 2,
    SCE_KERMIT_VIRQ_AUDIO_CH3 = 3,
    SCE_KERMIT_VIRQ_ME_DMA_CH1 = 4,
    SCE_KERMIT_VIRQ_ME_DMA_CH2 = 5,
    SCE_KERMIT_VIRQ_ME_DMA_CH3 = 6,
    SCE_KERMIT_VIRQ_WLAN_CH1 = 7,
    SCE_KERMIT_VIRQ_WLAN_CH2 = 8,
    SCE_KERMIT_VIRQ_IMPOSE_CH1 = 9,
    SCE_KERMIT_VIRQ_POWER_CH1 = 10,
    SCE_KERMIT_VIRQ_UNKNOWN_CH1 = 11,
    SCE_KERMIT_VIRQ_USBGPS_CH1 = 12,
    SCE_KERMIT_VIRQ_USBPSPCM_CH1 = 13
};

enum SceKermitArgumentMode {
    SCE_KERMIT_ARG_INPUT = 1,
    SCE_KERMIT_ARG_OUTPUT = 2
};

typedef struct SceKermitRequest {
    uint32_t cmd;               /* 0x00: command ID, not mode|command */
    int32_t sema_id;            /* 0x04 */
    uint32_t response_addr;     /* 0x08: MIPS address of uint64 response */
    uint32_t padding_0c;        /* 0x0C */
    uint64_t args[14];          /* 0x10 */
} SceKermitRequest;

typedef struct SceKermitReturnParam {
    int32_t sema_id;
    uint32_t response_addr;
} SceKermitReturnParam;

typedef struct SceKermitCommandSlot {
    uint32_t mode_command;      /* (mode << 16) | command ID */
    uint32_t request_addr;      /* MIPS address of SceKermitRequest */
} SceKermitCommandSlot;

typedef struct SceKermitResponseSlot {
    uint64_t result;            /* 0x00 */
    int32_t sema_id;            /* 0x08 */
    int32_t unknown_0c;         /* 0x0C */
    uint32_t response_addr;     /* 0x10 */
    uint32_t padding_14;        /* 0x14 */
    uint64_t unknown_18;        /* 0x18 */
} SceKermitResponseSlot;

typedef struct SceKermitInterruptSlot {
    int32_t pending;
    int32_t unused;
} SceKermitInterruptSlot;

typedef struct SceCompatSharedSram {
    uint8_t unknown_000[0x800];
    SceKermitCommandSlot command[7];  /* 0x800, ARM IRQ 0x44..0x4A */
    uint8_t unknown_838[0x08];
    SceKermitResponseSlot response[3]; /* 0x840, channels 0..2 */
    uint8_t unknown_8a0[0x20];
    SceKermitInterruptSlot interrupt[16]; /* 0x8C0 */
    uint8_t unknown_940[0x6b8];
    uint32_t unknown_ff8;
    uint32_t unknown_ffc;
} SceCompatSharedSram;

_Static_assert(sizeof(SceKermitRequest) == 0x80, "request size");
_Static_assert(sizeof(SceKermitReturnParam) == 0x08, "return size");
_Static_assert(sizeof(SceKermitCommandSlot) == 0x08, "command size");
_Static_assert(sizeof(SceKermitResponseSlot) == 0x20, "response size");
_Static_assert(sizeof(SceKermitInterruptSlot) == 0x08, "interrupt size");
_Static_assert(offsetof(SceCompatSharedSram, command) == 0x800,
               "command offset");
_Static_assert(offsetof(SceCompatSharedSram, response) == 0x840,
               "response offset");
_Static_assert(offsetof(SceCompatSharedSram, interrupt) == 0x8c0,
               "interrupt offset");
_Static_assert(sizeof(SceCompatSharedSram) == 0x1000, "shared SRAM size");

#endif
