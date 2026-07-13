#ifndef VITAMIPS_ARM_SERVICES_INPUT_H
#define VITAMIPS_ARM_SERVICES_INPUT_H

#include <stdint.h>

#include <vitamips/rpc.h>

uint32_t vitamips_arm_input_map_buttons(uint32_t vita_buttons);
void vitamips_arm_input_publish(volatile VitaMipsShared *shared,
                                uint64_t timestamp, uint32_t vita_buttons,
                                uint8_t lx, uint8_t ly,
                                uint8_t rx, uint8_t ry);

#endif
