#ifndef VITAMIPS_GE_H
#define VITAMIPS_GE_H

#include <stddef.h>
#include <stdint.h>

#define VITAMIPS_GE_MODE             15u
#define VITAMIPS_GE_CHANNEL          0u
#define VITAMIPS_GE_SUBMIT           0xE010u
/* SUBMIT args[2] flag (beside the queue id and the continuation bit 16):
   a body-less request that returns once the GPU has retired every scene
   already decoded. A decoded list is only queued GXM work; PSP sync also
   means the GE finished writing memory. */
#define VITAMIPS_GE_SUBMIT_GPU_WAIT  0x20000u
/* SUBMIT args[2] flag: a body-less query of the GE state. args[1] is 0, args[3]
   the VitaMipsGeQuery, and args[0] a guest address when it needs a buffer. */
#define VITAMIPS_GE_SUBMIT_QUERY     0x40000u
#define VITAMIPS_GE_MAX_LIST_WORDS   0x20000u
#define VITAMIPS_GE_LIST_ARENA_ADDR  0x08040000u
#define VITAMIPS_GE_LIST_ARENA_SIZE  0x00080000u
/* PSP user RAM, past the 8 MiB shared window. */
#define VITAMIPS_GE_USER_RAM_ADDR    0x08800000u
/* Emulated PSP eDRAM (2 MiB): CPU-drawable CDRAM between the debug
   framebuffer (0x08200000+0x88000) and the payload window (0x08600000). */
#define VITAMIPS_GE_EDRAM_PSP_ADDR   0x08300000u
#define VITAMIPS_GE_EDRAM_SIZE       0x00200000u
/* The GE's own view of eDRAM, 0x04000000 and its mirrors up to 0x047fffff. Depth is
   linear here, which is what the 0x04600000 mirror shows on a PSP. */
#define VITAMIPS_GE_EDRAM_WINDOW     0x04000000u
#define VITAMIPS_GE_EDRAM_WINDOW_END 0x04800000u

static inline uint32_t vitamips_ge_edram_address(uint32_t address)
{
  uint32_t physical = address & 0x1fffffffu;
  if (physical >= VITAMIPS_GE_EDRAM_WINDOW &&
      physical < VITAMIPS_GE_EDRAM_WINDOW_END)
    return VITAMIPS_GE_EDRAM_PSP_ADDR + (physical & (VITAMIPS_GE_EDRAM_SIZE - 1u));
  return address;
}

/* The GE core has exactly two return-address registers (RADR1/RADR2 at
   0xBD400110/0xBD400114); deeper nesting requires the driver's software
   stack behind SIGNAL_CALL, which is a separate contract. */
#define VITAMIPS_GE_CALL_STACK_DEPTH 2u
#define VITAMIPS_GE_MAX_SIGNALS      16u
/* The driver's software stack behind SIGNAL CALL/RET. */
#define VITAMIPS_GE_SOFT_STACK_DEPTH 32u
/* Immediate vertices queued between flushes. */
#define VITAMIPS_GE_MAX_IMMEDIATE    64u

#define VITAMIPS_GE_VTYPE_TEXTURE_MASK (3u << 0)
#define VITAMIPS_GE_VTYPE_COLOR_5650   (4u << 2)
#define VITAMIPS_GE_VTYPE_COLOR_5551   (5u << 2)
#define VITAMIPS_GE_VTYPE_COLOR_4444   (6u << 2)
#define VITAMIPS_GE_VTYPE_COLOR_8888   (7u << 2)
#define VITAMIPS_GE_VTYPE_COLOR_MASK   (7u << 2)
#define VITAMIPS_GE_VTYPE_NORMAL_MASK  (3u << 5)
#define VITAMIPS_GE_VTYPE_VERTEX_S8    (1u << 7)
#define VITAMIPS_GE_VTYPE_VERTEX_S16   (2u << 7)
#define VITAMIPS_GE_VTYPE_VERTEX_F32   (3u << 7)
#define VITAMIPS_GE_VTYPE_VERTEX_MASK  (3u << 7)
#define VITAMIPS_GE_VTYPE_WEIGHT_MASK  (3u << 9)
#define VITAMIPS_GE_VTYPE_INDEX_U8     (1u << 11)
#define VITAMIPS_GE_VTYPE_INDEX_U16    (2u << 11)
#define VITAMIPS_GE_VTYPE_INDEX_MASK   (3u << 11)
#define VITAMIPS_GE_VTYPE_WEIGHTS_MASK (7u << 14)
#define VITAMIPS_GE_VTYPE_MORPH_MASK   (7u << 18)
#define VITAMIPS_GE_VTYPE_TRANSFORM_2D (1u << 23)
#define VITAMIPS_GE_VTYPE_CLEAR_2D     0x0080011cu
#define VITAMIPS_GE_VTYPE_BASIC_2D \
  (VITAMIPS_GE_VTYPE_COLOR_8888 | VITAMIPS_GE_VTYPE_VERTEX_F32 | \
   VITAMIPS_GE_VTYPE_TRANSFORM_2D)
#define VITAMIPS_GE_VTYPE_BASIC_3D \
  (VITAMIPS_GE_VTYPE_COLOR_8888 | VITAMIPS_GE_VTYPE_VERTEX_F32)

enum VitaMipsGeCommand {
  VITAMIPS_GE_CMD_NOP = 0x00,
  VITAMIPS_GE_CMD_VADDR = 0x01,
  VITAMIPS_GE_CMD_IADDR = 0x02,
  VITAMIPS_GE_CMD_PRIM = 0x04,
  /* Commands below this comment are decoded only far enough to be
     REJECTED or RECORDED as unsupported; see record_unsupported() in
     ge.c and the unsupported_* telemetry in VitaMipsGeState. */
  VITAMIPS_GE_CMD_BEZIER = 0x05,
  VITAMIPS_GE_CMD_SPLINE = 0x06,
  VITAMIPS_GE_CMD_BOUNDING_BOX = 0x07,
  VITAMIPS_GE_CMD_JUMP = 0x08,
  VITAMIPS_GE_CMD_BJUMP = 0x09,
  VITAMIPS_GE_CMD_CALL = 0x0A,
  VITAMIPS_GE_CMD_RET = 0x0B,
  VITAMIPS_GE_CMD_END = 0x0C,
  VITAMIPS_GE_CMD_SIGNAL = 0x0E,
  VITAMIPS_GE_CMD_FINISH = 0x0F,
  VITAMIPS_GE_CMD_BASE = 0x10,
  VITAMIPS_GE_CMD_VTYPE = 0x12,
  VITAMIPS_GE_CMD_OFFSET = 0x13,
  VITAMIPS_GE_CMD_ORIGIN = 0x14,
  VITAMIPS_GE_CMD_REGION1 = 0x15,
  VITAMIPS_GE_CMD_REGION2 = 0x16,
  VITAMIPS_GE_CMD_LIGHTING_ENABLE = 0x17,
  VITAMIPS_GE_CMD_LIGHT0_ENABLE = 0x18,
  VITAMIPS_GE_CMD_LIGHT1_ENABLE = 0x19,
  VITAMIPS_GE_CMD_LIGHT2_ENABLE = 0x1A,
  VITAMIPS_GE_CMD_LIGHT3_ENABLE = 0x1B,
  VITAMIPS_GE_CMD_DEPTH_CLAMP_ENABLE = 0x1C,
  VITAMIPS_GE_CMD_CULL_ENABLE = 0x1D,
  VITAMIPS_GE_CMD_TEXTURE_ENABLE = 0x1E,
  VITAMIPS_GE_CMD_FOG_ENABLE = 0x1F,
  VITAMIPS_GE_CMD_DITHER_ENABLE = 0x20,
  VITAMIPS_GE_CMD_BLEND_ENABLE = 0x21,
  VITAMIPS_GE_CMD_ALPHA_TEST_ENABLE = 0x22,
  VITAMIPS_GE_CMD_DEPTH_TEST_ENABLE = 0x23,
  VITAMIPS_GE_CMD_STENCIL_TEST_ENABLE = 0x24,
  VITAMIPS_GE_CMD_COLOR_TEST_ENABLE = 0x27,
  VITAMIPS_GE_CMD_LOGIC_OP_ENABLE = 0x28,
  VITAMIPS_GE_CMD_BONE_MATRIX_NUMBER = 0x2A,
  VITAMIPS_GE_CMD_BONE_MATRIX_DATA = 0x2B,
  VITAMIPS_GE_CMD_MORPH_WEIGHT_0 = 0x2C,
  VITAMIPS_GE_CMD_ANTIALIAS_ENABLE = 0x25,
  VITAMIPS_GE_CMD_PATCH_CULL_ENABLE = 0x26,
  VITAMIPS_GE_CMD_PATCH_DIVISION = 0x36,
  VITAMIPS_GE_CMD_PATCH_PRIMITIVE = 0x37,
  VITAMIPS_GE_CMD_PATCH_FACING = 0x38,
  VITAMIPS_GE_CMD_MODEL_MATRIX_NUMBER = 0x3A,
  VITAMIPS_GE_CMD_MODEL_MATRIX_DATA = 0x3B,
  VITAMIPS_GE_CMD_VIEW_MATRIX_NUMBER = 0x3C,
  VITAMIPS_GE_CMD_VIEW_MATRIX_DATA = 0x3D,
  VITAMIPS_GE_CMD_PROJECTION_MATRIX_NUMBER = 0x3E,
  VITAMIPS_GE_CMD_PROJECTION_MATRIX_DATA = 0x3F,
  VITAMIPS_GE_CMD_TEXTURE_MATRIX_NUMBER = 0x40,
  VITAMIPS_GE_CMD_TEXTURE_MATRIX_DATA = 0x41,
  VITAMIPS_GE_CMD_VIEWPORT_X_SCALE = 0x42,
  VITAMIPS_GE_CMD_VIEWPORT_Y_SCALE = 0x43,
  VITAMIPS_GE_CMD_VIEWPORT_Z_SCALE = 0x44,
  VITAMIPS_GE_CMD_VIEWPORT_X_CENTER = 0x45,
  VITAMIPS_GE_CMD_VIEWPORT_Y_CENTER = 0x46,
  VITAMIPS_GE_CMD_VIEWPORT_Z_CENTER = 0x47,
  VITAMIPS_GE_CMD_TEXTURE_U_SCALE = 0x48,
  VITAMIPS_GE_CMD_TEXTURE_V_SCALE = 0x49,
  VITAMIPS_GE_CMD_TEXTURE_U_OFFSET = 0x4A,
  VITAMIPS_GE_CMD_TEXTURE_V_OFFSET = 0x4B,
  VITAMIPS_GE_CMD_OFFSET_X = 0x4C,
  VITAMIPS_GE_CMD_OFFSET_Y = 0x4D,
  VITAMIPS_GE_CMD_SHADE_MODE = 0x50,
  VITAMIPS_GE_CMD_REVERSE_NORMAL = 0x51,
  VITAMIPS_GE_CMD_COLOR_MATERIAL = 0x53,
  VITAMIPS_GE_CMD_MATERIAL_EMISSIVE = 0x54,
  VITAMIPS_GE_CMD_MATERIAL_AMBIENT = 0x55,
  VITAMIPS_GE_CMD_MATERIAL_DIFFUSE = 0x56,
  VITAMIPS_GE_CMD_MATERIAL_SPECULAR = 0x57,
  VITAMIPS_GE_CMD_MATERIAL_ALPHA = 0x58,
  VITAMIPS_GE_CMD_MATERIAL_SPECULAR_POWER = 0x5B,
  VITAMIPS_GE_CMD_AMBIENT_COLOR = 0x5C,
  VITAMIPS_GE_CMD_AMBIENT_ALPHA = 0x5D,
  VITAMIPS_GE_CMD_LIGHT_MODE = 0x5E,
  VITAMIPS_GE_CMD_LIGHT0_TYPE = 0x5F,
  VITAMIPS_GE_CMD_LIGHT1_TYPE = 0x60,
  VITAMIPS_GE_CMD_LIGHT2_TYPE = 0x61,
  VITAMIPS_GE_CMD_LIGHT3_TYPE = 0x62,
  VITAMIPS_GE_CMD_LIGHT0_X = 0x63,
  VITAMIPS_GE_CMD_LIGHT0_Y = 0x64,
  VITAMIPS_GE_CMD_LIGHT0_Z = 0x65,
  VITAMIPS_GE_CMD_LIGHT1_X = 0x66,
  VITAMIPS_GE_CMD_LIGHT1_Y = 0x67,
  VITAMIPS_GE_CMD_LIGHT1_Z = 0x68,
  VITAMIPS_GE_CMD_LIGHT2_X = 0x69,
  VITAMIPS_GE_CMD_LIGHT2_Y = 0x6A,
  VITAMIPS_GE_CMD_LIGHT2_Z = 0x6B,
  VITAMIPS_GE_CMD_LIGHT3_X = 0x6C,
  VITAMIPS_GE_CMD_LIGHT3_Y = 0x6D,
  VITAMIPS_GE_CMD_LIGHT3_Z = 0x6E,
  VITAMIPS_GE_CMD_LIGHT0_SPOT_X = 0x6F,
  VITAMIPS_GE_CMD_LIGHT0_SPOT_Y = 0x70,
  VITAMIPS_GE_CMD_LIGHT0_SPOT_Z = 0x71,
  VITAMIPS_GE_CMD_LIGHT1_SPOT_X = 0x72,
  VITAMIPS_GE_CMD_LIGHT1_SPOT_Y = 0x73,
  VITAMIPS_GE_CMD_LIGHT1_SPOT_Z = 0x74,
  VITAMIPS_GE_CMD_LIGHT2_SPOT_X = 0x75,
  VITAMIPS_GE_CMD_LIGHT2_SPOT_Y = 0x76,
  VITAMIPS_GE_CMD_LIGHT2_SPOT_Z = 0x77,
  VITAMIPS_GE_CMD_LIGHT3_SPOT_X = 0x78,
  VITAMIPS_GE_CMD_LIGHT3_SPOT_Y = 0x79,
  VITAMIPS_GE_CMD_LIGHT3_SPOT_Z = 0x7A,
  VITAMIPS_GE_CMD_LIGHT0_ATTENUATION_0 = 0x7B,
  VITAMIPS_GE_CMD_LIGHT0_ATTENUATION_1 = 0x7C,
  VITAMIPS_GE_CMD_LIGHT0_ATTENUATION_2 = 0x7D,
  VITAMIPS_GE_CMD_LIGHT1_ATTENUATION_0 = 0x7E,
  VITAMIPS_GE_CMD_LIGHT1_ATTENUATION_1 = 0x7F,
  VITAMIPS_GE_CMD_LIGHT1_ATTENUATION_2 = 0x80,
  VITAMIPS_GE_CMD_LIGHT2_ATTENUATION_0 = 0x81,
  VITAMIPS_GE_CMD_LIGHT2_ATTENUATION_1 = 0x82,
  VITAMIPS_GE_CMD_LIGHT2_ATTENUATION_2 = 0x83,
  VITAMIPS_GE_CMD_LIGHT3_ATTENUATION_0 = 0x84,
  VITAMIPS_GE_CMD_LIGHT3_ATTENUATION_1 = 0x85,
  VITAMIPS_GE_CMD_LIGHT3_ATTENUATION_2 = 0x86,
  VITAMIPS_GE_CMD_LIGHT0_SPOT_EXPONENT = 0x87,
  VITAMIPS_GE_CMD_LIGHT1_SPOT_EXPONENT = 0x88,
  VITAMIPS_GE_CMD_LIGHT2_SPOT_EXPONENT = 0x89,
  VITAMIPS_GE_CMD_LIGHT3_SPOT_EXPONENT = 0x8A,
  VITAMIPS_GE_CMD_LIGHT0_SPOT_CUTOFF = 0x8B,
  VITAMIPS_GE_CMD_LIGHT1_SPOT_CUTOFF = 0x8C,
  VITAMIPS_GE_CMD_LIGHT2_SPOT_CUTOFF = 0x8D,
  VITAMIPS_GE_CMD_LIGHT3_SPOT_CUTOFF = 0x8E,
  VITAMIPS_GE_CMD_LIGHT0_AMBIENT = 0x8F,
  VITAMIPS_GE_CMD_LIGHT0_DIFFUSE = 0x90,
  VITAMIPS_GE_CMD_LIGHT0_SPECULAR = 0x91,
  VITAMIPS_GE_CMD_LIGHT1_AMBIENT = 0x92,
  VITAMIPS_GE_CMD_LIGHT1_DIFFUSE = 0x93,
  VITAMIPS_GE_CMD_LIGHT1_SPECULAR = 0x94,
  VITAMIPS_GE_CMD_LIGHT2_AMBIENT = 0x95,
  VITAMIPS_GE_CMD_LIGHT2_DIFFUSE = 0x96,
  VITAMIPS_GE_CMD_LIGHT2_SPECULAR = 0x97,
  VITAMIPS_GE_CMD_LIGHT3_AMBIENT = 0x98,
  VITAMIPS_GE_CMD_LIGHT3_DIFFUSE = 0x99,
  VITAMIPS_GE_CMD_LIGHT3_SPECULAR = 0x9A,
  VITAMIPS_GE_CMD_TEXTURE_ADDRESS_0 = 0xA0,
  VITAMIPS_GE_CMD_TEXTURE_BUFFER_WIDTH_0 = 0xA8,
  VITAMIPS_GE_CMD_CLUT_ADDRESS = 0xB0,
  VITAMIPS_GE_CMD_CLUT_ADDRESS_HIGH = 0xB1,
  VITAMIPS_GE_CMD_TRANSFER_SRC = 0xB2,
  VITAMIPS_GE_CMD_TRANSFER_SRC_WIDTH = 0xB3,
  VITAMIPS_GE_CMD_TRANSFER_DST = 0xB4,
  VITAMIPS_GE_CMD_TRANSFER_DST_WIDTH = 0xB5,
  VITAMIPS_GE_CMD_TEXTURE_SIZE_0 = 0xB8,
  VITAMIPS_GE_CMD_TEXTURE_MAP_MODE = 0xC0,
  VITAMIPS_GE_CMD_TEXTURE_SHADE = 0xC1,
  VITAMIPS_GE_CMD_TEXTURE_MODE = 0xC2,
  VITAMIPS_GE_CMD_TEXTURE_FORMAT = 0xC3,
  VITAMIPS_GE_CMD_CLUT_LOAD = 0xC4,
  VITAMIPS_GE_CMD_CLUT_MODE = 0xC5,
  VITAMIPS_GE_CMD_TEXTURE_FILTER = 0xC6,
  VITAMIPS_GE_CMD_TEXTURE_WRAP = 0xC7,
  VITAMIPS_GE_CMD_TEXTURE_LEVEL = 0xC8,
  VITAMIPS_GE_CMD_TEXTURE_FUNCTION = 0xC9,
  VITAMIPS_GE_CMD_TEXTURE_ENV_COLOR = 0xCA,
  VITAMIPS_GE_CMD_TEXTURE_FLUSH = 0xCB,
  VITAMIPS_GE_CMD_TEXTURE_SYNC = 0xCC,
  /* sceGuFog(near, far, color) emits far, 1/(far-near) and the color. */
  VITAMIPS_GE_CMD_FOG_FAR = 0xCD,
  VITAMIPS_GE_CMD_FOG_SLOPE = 0xCE,
  VITAMIPS_GE_CMD_FOG_COLOR = 0xCF,
  VITAMIPS_GE_CMD_TEXTURE_SLOPE = 0xD0,
  VITAMIPS_GE_CMD_CULL_DIRECTION = 0x9B,
  VITAMIPS_GE_CMD_FRAMEBUFFER_POINTER = 0x9C,
  VITAMIPS_GE_CMD_FRAMEBUFFER_WIDTH = 0x9D,
  VITAMIPS_GE_CMD_DEPTHBUFFER_POINTER = 0x9E,
  VITAMIPS_GE_CMD_DEPTHBUFFER_WIDTH = 0x9F,
  VITAMIPS_GE_CMD_FRAMEBUFFER_FORMAT = 0xD2,
  VITAMIPS_GE_CMD_CLEAR_MODE = 0xD3,
  VITAMIPS_GE_CMD_SCISSOR1 = 0xD4,
  VITAMIPS_GE_CMD_SCISSOR2 = 0xD5,
  VITAMIPS_GE_CMD_MIN_DEPTH = 0xD6,
  VITAMIPS_GE_CMD_MAX_DEPTH = 0xD7,
  VITAMIPS_GE_CMD_COLOR_TEST = 0xD8,
  VITAMIPS_GE_CMD_COLOR_REF = 0xD9,
  VITAMIPS_GE_CMD_COLOR_MASK = 0xDA,
  VITAMIPS_GE_CMD_ALPHA_TEST = 0xDB,
  VITAMIPS_GE_CMD_STENCIL_TEST = 0xDC,
  VITAMIPS_GE_CMD_STENCIL_OP = 0xDD,
  VITAMIPS_GE_CMD_DEPTH_FUNC = 0xDE,
  VITAMIPS_GE_CMD_BLEND_MODE = 0xDF,
  VITAMIPS_GE_CMD_BLEND_FIXED_SRC = 0xE0,
  VITAMIPS_GE_CMD_BLEND_FIXED_DST = 0xE1,
  VITAMIPS_GE_CMD_DITHER_0 = 0xE2,
  VITAMIPS_GE_CMD_LOGIC_OP = 0xE6,
  VITAMIPS_GE_CMD_DEPTH_MASK = 0xE7,
  VITAMIPS_GE_CMD_MASK_RGB = 0xE8,
  VITAMIPS_GE_CMD_MASK_ALPHA = 0xE9,
  VITAMIPS_GE_CMD_TRANSFER_START = 0xEA,
  VITAMIPS_GE_CMD_TRANSFER_SRC_POS = 0xEB,
  VITAMIPS_GE_CMD_TRANSFER_DST_POS = 0xEC,
  VITAMIPS_GE_CMD_TRANSFER_SIZE = 0xEE,
  /* Immediate vertex registers; IMM_ALPHA_PRIM is the one that emits. */
  VITAMIPS_GE_CMD_IMM_X = 0xF0,
  VITAMIPS_GE_CMD_IMM_Y = 0xF1,
  VITAMIPS_GE_CMD_IMM_Z = 0xF2,
  VITAMIPS_GE_CMD_IMM_S = 0xF3,
  VITAMIPS_GE_CMD_IMM_T = 0xF4,
  VITAMIPS_GE_CMD_IMM_Q = 0xF5,
  VITAMIPS_GE_CMD_IMM_COLOR = 0xF6,
  VITAMIPS_GE_CMD_IMM_ALPHA_PRIM = 0xF7,
  VITAMIPS_GE_CMD_IMM_FOG = 0xF8,
  VITAMIPS_GE_CMD_IMM_SPECULAR = 0xF9
};

enum VitaMipsGeClearFlag {
  VITAMIPS_GE_CLEAR_COLOR = 1u,
  VITAMIPS_GE_CLEAR_STENCIL = 2u,
  VITAMIPS_GE_CLEAR_DEPTH = 4u
};

/* SIGNAL argument: behavior selector in bits 16..23, callback payload in
   bits 0..15. Sony's _sceGeListInterrupt dispatches on the selector and
   passes the low 16 bits to the registered signal handler. */
enum VitaMipsGeSignalBehavior {
  VITAMIPS_GE_SIGNAL_SUSPEND = 0x01,
  VITAMIPS_GE_SIGNAL_CONTINUE = 0x02,
  VITAMIPS_GE_SIGNAL_PAUSE = 0x03,
  VITAMIPS_GE_SIGNAL_SYNC = 0x08,
  VITAMIPS_GE_SIGNAL_JUMP = 0x10,
  VITAMIPS_GE_SIGNAL_CALL = 0x11,
  VITAMIPS_GE_SIGNAL_RET = 0x12,
  VITAMIPS_GE_SIGNAL_RJUMP = 0x13,
  VITAMIPS_GE_SIGNAL_RCALL = 0x14,
  VITAMIPS_GE_SIGNAL_OJUMP = 0x15,
  VITAMIPS_GE_SIGNAL_OCALL = 0x16,
  VITAMIPS_GE_SIGNAL_RTBP0 = 0x20,
  VITAMIPS_GE_SIGNAL_OTBP0 = 0x28,
  VITAMIPS_GE_SIGNAL_RCBP = 0x30,
  VITAMIPS_GE_SIGNAL_OCBP = 0x38
};

enum VitaMipsGeDecodeResult {
  VITAMIPS_GE_DECODE_OK = 0,
  VITAMIPS_GE_DECODE_STALLED = 1,
  /* A SUSPEND signal stopped the segment (break_on_suspend): the handler
     must run before the words after the SIGNAL/END pair execute. */
  VITAMIPS_GE_DECODE_SUSPENDED = 2,
  VITAMIPS_GE_DECODE_INVALID = -1,
  VITAMIPS_GE_DECODE_UNSUPPORTED_FLOW = -2,
  VITAMIPS_GE_DECODE_ADDRESS_OVERFLOW = -3,
  VITAMIPS_GE_DECODE_DRAW_FAILED = -4,
  VITAMIPS_GE_DECODE_BAD_FLOW_TARGET = -5,
  VITAMIPS_GE_DECODE_BAD_SIGNAL = -8,
  VITAMIPS_GE_DECODE_SOFT_STACK = -9
};

/* VitaMipsGePrimitive.type beyond the GE's own primitive numbers: other work the
   decoder hands to the same backend callback. */
enum VitaMipsGeDrawKind {
  VITAMIPS_GE_DRAW_BEZIER = 8,
  VITAMIPS_GE_DRAW_SPLINE = 9,
  VITAMIPS_GE_DRAW_TRANSFER = 10,
  /* Returns a positive value when the box may be visible. */
  VITAMIPS_GE_DRAW_BOUNDING_BOX = 11,
  /* CLOAD: the palette is read now, not when a draw later samples it. */
  VITAMIPS_GE_DRAW_CLUT_LOAD = 12
};

typedef struct VitaMipsGeRasterState {
  float viewport_x_scale;
  float viewport_y_scale;
  float viewport_z_scale;
  float viewport_x_center;
  float viewport_y_center;
  float viewport_z_center;
  float fog_far;
  float fog_slope;
  uint32_t fog_color;
  uint32_t blend_fixed_src;
  uint32_t blend_fixed_dst;
  uint16_t offset_x;
  uint16_t offset_y;
  uint16_t region_x1;
  uint16_t region_y1;
  uint16_t region_x2;
  uint16_t region_y2;
  uint16_t scissor_x1;
  uint16_t scissor_y1;
  uint16_t scissor_x2;
  uint16_t scissor_y2;
  uint16_t min_depth;
  uint16_t max_depth;
  uint8_t cull_enabled;
  uint8_t cull_direction;
  uint8_t depth_test_enabled;
  uint8_t depth_func;
  uint8_t depth_write_enabled;
  uint8_t alpha_test_enabled;
  uint8_t alpha_func;
  uint8_t alpha_ref;
  uint8_t alpha_mask;
  uint8_t stencil_test_enabled;
  uint8_t stencil_func;
  uint8_t stencil_ref;
  uint8_t stencil_mask;
  uint8_t stencil_fail;
  uint8_t stencil_zfail;
  uint8_t stencil_zpass;
  uint8_t blend_enabled;
  uint8_t blend_op;
  uint8_t blend_src;
  uint8_t blend_dst;
  uint8_t texture_enabled;
  uint8_t lighting_enabled;
  uint8_t fog_enabled;
  uint8_t clear_enabled;
  uint8_t clear_flags;
  /* SHADE: zero is flat, which is what libpspgu's sceGuInit leaves. */
  uint8_t shade_smooth;
  uint8_t color_test_enabled;
  uint8_t color_func;
  uint8_t logic_enabled;
  uint8_t logic_op;
  uint8_t dither_enabled;
  uint8_t depth_clamp_enabled;
  uint8_t antialias_enabled;
  uint8_t reserved;
  uint32_t color_ref;
  uint32_t color_mask;
  uint32_t mask_rgb;
  uint32_t mask_alpha;
  uint32_t texture_env;
  /* One packed row per DITH command: four signed nibbles. */
  uint16_t dither_rows[4];
  /* Draw target published by FBP/FBW/PSM: full PSP address (eDRAM offsets
     already rebased onto the emulated eDRAM window), stride in pixels and
     PSP framebuffer pixel format. The backend renders into this memory. */
  uint32_t frame_address;
  uint16_t frame_stride;
  uint8_t frame_format;
  uint8_t frame_reserved;
  /* Depth-buffer pointer/width published by ZBP/ZBW, decoded exactly like
     FBP/FBW (same address/stride split, no separate high-address command).
     The Vita backend binds these PSP-visible bytes directly as a linear GXM
     D16 surface. Stencil remains a separate private S8D24 path because GXM
     has no combined D16+S8 format; framebuffer-alpha/stencil aliasing is a
     separate fidelity block. */
  uint32_t depth_address;
  uint16_t depth_stride;
  uint8_t depth_reserved[2];
} VitaMipsGeRasterState;

typedef struct VitaMipsGeTextureState {
  uint32_t address[8];
  uint16_t buffer_width[8];
  uint16_t width[8];
  uint16_t height[8];
  float scale_u;
  float scale_v;
  float offset_u;
  float offset_v;
  uint32_t flush_sequence;
  uint32_t clut_address;
  uint8_t pixel_format;
  uint8_t max_mip_level;
  uint8_t shared_clut;
  uint8_t swizzled;
  uint8_t min_filter;
  uint8_t mag_filter;
  uint8_t wrap_u;
  uint8_t wrap_v;
  uint8_t function;
  uint8_t component;
  uint8_t color_doubling;
  uint8_t clut_format;
  uint8_t clut_shift;
  uint8_t clut_mask;
  uint8_t clut_start;
  uint8_t clut_blocks;
  uint8_t map_mode;
  uint8_t projection_mode;
  uint8_t shade_u_light;
  uint8_t shade_v_light;
  uint8_t level_mode;
  int8_t level_bias_16;
  uint8_t reserved[2];
  float level_slope;
} VitaMipsGeTextureState;

typedef struct VitaMipsGeLightState {
  float position[3];
  float attenuation[3];
  float spot_direction[3];
  float spot_exponent;
  float spot_cutoff;
  uint32_t ambient_color;
  uint32_t diffuse_color;
  uint32_t specular_color;
  uint8_t enabled;
  uint8_t type;
  uint8_t kind;
  uint8_t reserved;
} VitaMipsGeLightState;

typedef struct VitaMipsGeLightingState {
  uint32_t material_emissive;
  uint32_t material_ambient;
  uint32_t material_diffuse;
  uint32_t material_specular;
  uint32_t ambient_color;
  float material_specular_power;
  VitaMipsGeLightState light[4];
  uint8_t material_alpha;
  uint8_t ambient_alpha;
  uint8_t color_material;
  uint8_t mode;
} VitaMipsGeLightingState;

/* Backend-only normalized vertex. It must never be used as a PSP VTYPE. */
typedef struct VitaMipsGeVertex VitaMipsGeVertex;
struct VitaMipsGeVertex {
  uint32_t color;
  float x;
  float y;
  float z;
  float u;
  float v;
  float nx;
  float ny;
  float nz;
  /* Screen-space primitives carry what the 3D vertex shader would compute:
     fog factor (1 is no fog) and the separate specular colour. */
  float fog;
  uint32_t specular;
  /* Screen-space primitives lose their clip w, which SLOPE mip selection reads. */
  float w;
};

typedef struct VitaMipsGeSoftFrame {
  uint32_t return_address;
  uint32_t offset;
  uint32_t base;
  uint32_t call_return[VITAMIPS_GE_CALL_STACK_DEPTH];
  uint32_t call_offset[VITAMIPS_GE_CALL_STACK_DEPTH];
  uint8_t call_depth;
} VitaMipsGeSoftFrame;

typedef struct VitaMipsGeTransferState {
  uint32_t src;
  uint32_t src_width;
  uint32_t dst;
  uint32_t dst_width;
  uint32_t src_pos;
  uint32_t dst_pos;
  uint32_t size;
} VitaMipsGeTransferState;

typedef struct VitaMipsGePatchState {
  uint16_t division_u;
  uint16_t division_v;
  uint8_t primitive;
  uint8_t facing;
  uint8_t cull_enabled;
} VitaMipsGePatchState;

typedef struct VitaMipsGeImmediateState {
  uint32_t x, y, z, s, t, q, color, specular, fog;
  uint32_t count;
  uint32_t primitive;
} VitaMipsGeImmediateState;

typedef struct VitaMipsGeState {
  uint32_t command[256];
  /* PSP GE affine matrices contain four float3 columns; projection is 4x4. */
  float model_matrix[12];
  float view_matrix[12];
  float projection_matrix[16];
  float texture_matrix[12];
  /* Eight affine bones, written through one running cursor. */
  float bone_matrix[96];
  float morph_weight[8];
  uint32_t base;
  uint32_t offset;
  uint32_t vertex_address;
  uint32_t index_address;
  uint32_t vertex_type;
  uint32_t finish_id;
  uint32_t list_address;
  uint32_t words_consumed;
  uint32_t primitive_count;
  /* GE address of the first unexecuted word when a decode returns STALLED;
     a later segment resumes exactly there via VitaMipsGeExec.resume_pc. */
  uint32_t stall_pc;
  /* Unsupported-command telemetry, persistent across lists like the rest
     of the state (NOP and TEXSYNC excluded — true no-ops here): one bit per
     command byte ever swallowed by the decoder's default arm, and a word count. */
  uint32_t unsupported_mask[8];
  uint32_t unsupported_words;
  /* Draws the backend refused: the list carries on without them. */
  uint32_t rejected_draws;
  VitaMipsGeRasterState raster;
  VitaMipsGeTextureState texture;
  VitaMipsGeLightingState lighting;
  VitaMipsGeTransferState transfer;
  VitaMipsGePatchState patch;
  VitaMipsGeImmediateState immediate;
  VitaMipsGeSoftFrame soft_stack[VITAMIPS_GE_SOFT_STACK_DEPTH];
  uint32_t soft_depth;
  VitaMipsGeVertex immediate_vertices[VITAMIPS_GE_MAX_IMMEDIATE];
  /* Execution-local flow state: two hardware return-address/origin pairs
     (RADR1/OADR1, RADR2/OADR2) and the SIGNAL events raised by this list. */
  uint32_t call_return[VITAMIPS_GE_CALL_STACK_DEPTH];
  uint32_t call_offset[VITAMIPS_GE_CALL_STACK_DEPTH];
  uint32_t signal_events[VITAMIPS_GE_MAX_SIGNALS];
  uint32_t signal_count;
  uint8_t call_depth;
  uint8_t matrix_cursor[4];
  uint8_t bone_cursor;
  uint8_t reverse_normal;
  uint8_t bbox_result;
  uint8_t saw_finish;
  uint8_t saw_end;
  /* A PAUSE signal waiting for the next FINISH, and its argument. */
  uint8_t pause_pending;
  uint32_t pause_argument;
} VitaMipsGeState;

typedef struct VitaMipsGePrimitive {
  uint32_t type;
  uint32_t count;
  uint32_t vertex_address;
  uint32_t index_address;
  uint32_t vertex_type;
  /* Curves: control points and the edge types of a spline. */
  uint16_t patch_u;
  uint16_t patch_v;
  uint8_t patch_utype;
  uint8_t patch_vtype;
  /* Transfers: 32 bits per pixel, else 16. */
  uint8_t transfer_32bit;
  /* Immediate vertices, already in canonical form, replace vertex_address. */
  const VitaMipsGeVertex *canonical;
} VitaMipsGePrimitive;

typedef struct VitaMipsGeVertexBasic2D {
  uint32_t color;
  float x;
  float y;
  float z;
} VitaMipsGeVertexBasic2D;


typedef struct VitaMipsGeVertexClear2D {
  uint32_t color;
  uint16_t x;
  uint16_t y;
  uint16_t z;
  uint16_t reserved;
} VitaMipsGeVertexClear2D;

enum VitaMipsGeQuery {
  VITAMIPS_GE_QUERY_SAVE_CONTEXT = 1,
  VITAMIPS_GE_QUERY_RESTORE_CONTEXT = 2,
  /* The operand travels in the bits above the query number. */
  VITAMIPS_GE_QUERY_GET_COMMAND = 3,
  VITAMIPS_GE_QUERY_GET_MATRIX = 4,
  VITAMIPS_GE_QUERY_GET_STACK = 5
};

/* PspGeContext: every register word, then the matrices the registers cannot
   rebuild once read out of their FIFO-like data commands. */
#define VITAMIPS_GE_CONTEXT_WORDS 512u
#define VITAMIPS_GE_CONTEXT_MATRIX_WORDS (96u + 12u + 12u + 16u + 12u)

typedef int (*VitaMipsGeDrawCallback)(void *context,
                                     const VitaMipsGeState *state,
                                     const VitaMipsGePrimitive *primitive);

/* Resolve a GE address that leaves the submitted list range (CALL, RET and
   JUMP targets). Returns a readable window of at least one word and stores
   its word count in word_limit, or NULL when the address is not executable
   memory. The window may be shorter than the flow target's list; the decoder
   re-resolves at the consumed position when it runs off the window. */
typedef const uint32_t *(*VitaMipsGeResolve)(void *context, uint32_t address,
                                             uint32_t *word_limit);

typedef struct VitaMipsGeExec {
  VitaMipsGeResolve resolve;
  void *resolve_context;
  /* Nonzero: continue a stalled list at this GE address (state->stall_pc of
     the previous segment) instead of at the head of the submitted words.
     The register file, call stack and OFFSET carry over untouched. */
  uint32_t resume_pc;
  /* Nonzero: return VITAMIPS_GE_DECODE_SUSPENDED at a SUSPEND signal so the
     caller can run the handler before later words execute (Sony ordering).
     Callers without resumable contexts leave this clear and keep the
     whole-segment delivery. */
  uint8_t break_on_suspend;
  uint8_t reserved[3];
} VitaMipsGeExec;

/* Execution report shared MIPS<->ARM: one 32-bit word per SIGNAL argument
   (behavior in bits 16..23, callback payload in bits 0..15) plus the FINISH
   state, so the MIPS queue can run PSP callbacks without rescanning lists.
   gpu_fence is the fence the span's last scene retires with: the list is only
   complete once VITAMIPS_GE_RETIRED_ADDR reaches it. Zero means decoding is
   completion (a backend without fences). */
typedef struct VitaMipsGeEventBlock {
  uint32_t signal_count;
  uint32_t finish_id;
  uint32_t saw_finish;
  uint32_t gpu_fence;
  uint32_t signals[VITAMIPS_GE_MAX_SIGNALS];
} VitaMipsGeEventBlock;

static inline uint32_t vitamips_ge_signal_behavior(uint32_t event)
{
  return (event >> 16) & 0xffu;
}

/* The GE only updates depth for pixels that went through the depth test:
   ZMSK alone writes nothing while the test is off. */
static inline int vitamips_ge_depth_write_enabled(
    const VitaMipsGeRasterState *raster)
{
  return raster->depth_test_enabled && raster->depth_write_enabled;
}

static inline uint32_t vitamips_ge_signal_id(uint32_t event)
{
  return event & 0xffffu;
}

void vitamips_ge_state_init(VitaMipsGeState *state);
void vitamips_ge_state_begin_list(VitaMipsGeState *state);
/* Start a continuation segment of the same list: per-segment counters and
   the signal log reset, while flow state and list results persist. */
void vitamips_ge_state_begin_segment(VitaMipsGeState *state);
void vitamips_ge_alpha_mask_weights(uint8_t mask, float weights[8]);
uint8_t vitamips_ge_alpha_mask_reference(uint8_t reference, uint8_t mask);
void vitamips_ge_state_save(const VitaMipsGeState *state, uint32_t *context);
void vitamips_ge_state_restore(VitaMipsGeState *state, const uint32_t *context);
/* PSP_GE_MATRIX_* selector: 0..7 bones, then world, view, projection and texgen.
   Returns the number of floats written, or 0 for an unknown selector. */
uint32_t vitamips_ge_state_matrix(const VitaMipsGeState *state, uint32_t selector,
                                  float *output);
int vitamips_ge_decode(VitaMipsGeState *state, const uint32_t *words,
                       uint32_t word_count, VitaMipsGeDrawCallback draw,
                       void *draw_context);
int vitamips_ge_decode_exec(VitaMipsGeState *state, const uint32_t *words,
                            uint32_t word_count, VitaMipsGeDrawCallback draw,
                            void *draw_context, const VitaMipsGeExec *exec);

static inline uint32_t vitamips_ge_make_command(uint32_t command,
                                                uint32_t argument)
{
  return (command << 24) | (argument & 0x00ffffffu);
}

static inline uint64_t vitamips_ge_submit_metadata(uint32_t sequence,
                                                   uint32_t list_offset)
{
  return ((uint64_t)sequence << 32) | list_offset;
}

/* GU_DIRECT applies bit 30 to a KU0 list. The GE module opens its CDRAM arena
   with Sony protection F, and user RAM needs no opening, so the producer view
   of both is the real uncached KU1 alias. Already-segmented producer addresses
   survive unchanged. */
static inline uint32_t vitamips_ge_mips_producer_alias(uint32_t address)
{
  uint32_t physical = address & 0x1fffffffu;
  if ((address & 0xe0000000u) == 0u) {
    if (physical >= VITAMIPS_GE_LIST_ARENA_ADDR &&
        physical < VITAMIPS_GE_LIST_ARENA_ADDR +
                   VITAMIPS_GE_LIST_ARENA_SIZE)
      return physical | 0x40000000u;
    if (physical >= VITAMIPS_GE_USER_RAM_ADDR)
      return physical | 0x40000000u;
    return physical | 0x80000000u;
  }
  return address;
}

/* A list at a KU address in user RAM runs in place: the GE reads memory, and the
   producer owns any cache flush, as on a PSP. K0 lists keep their publication. */
static inline int vitamips_ge_user_ram_list(uint32_t address)
{
  uint32_t segment = address & 0xe0000000u;
  return (segment == 0u || segment == 0x40000000u) &&
      (address & 0x1fffffffu) >= VITAMIPS_GE_USER_RAM_ADDR;
}

static inline int vitamips_ge_direct_list_range(uint32_t physical,
                                                uint32_t size)
{
  return size != 0u && size <= VITAMIPS_GE_LIST_ARENA_SIZE &&
         physical >= VITAMIPS_GE_LIST_ARENA_ADDR &&
         physical - VITAMIPS_GE_LIST_ARENA_ADDR <=
             VITAMIPS_GE_LIST_ARENA_SIZE - size;
}

uint32_t vitamips_ge_direct_list_count(void);
uint32_t vitamips_ge_published_list_count(void);
uint32_t vitamips_ge_span_count(void);

_Static_assert(sizeof(VitaMipsGeVertexBasic2D) == 16,
               "basic GE vertex layout");
_Static_assert(sizeof(VitaMipsGeVertex) == 48,
               "canonical GE vertex layout");
_Static_assert(sizeof(VitaMipsGeVertexClear2D) == 12,
               "PSPSDK GU clear vertex layout");
_Static_assert(sizeof(VitaMipsGeEventBlock) == 80,
               "GE event block wire layout");

#endif
