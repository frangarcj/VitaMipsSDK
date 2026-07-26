#include <vitamips/mips/cdram.h>

typedef struct VitaMipsCdramRegionSlot {
  uint32_t token;
  uint32_t block_mask;
} VitaMipsCdramRegionSlot;

static VitaMipsCdramRegionSlot g_regions[VITAMIPS_CDRAM_USER_REGION_SLOTS];
static uint16_t g_block_references[32];
static uint8_t g_block_original[32];
static uint32_t g_next_generation = 1u;

static uint32_t suspend_interrupts(void)
{
  uint32_t state;
  __asm__ volatile ("mfic %0, $0; mtic $0, $0; sync"
                    : "=r"(state) :: "memory");
  return state;
}

static void resume_interrupts(uint32_t state)
{
  __asm__ volatile ("sync; mtic %0, $0; nop; nop"
                    :: "r"(state) : "memory");
}

static volatile uint32_t *protection_register(uint32_t block)
{
  return (volatile uint32_t *)(uintptr_t)
      (0xbc000000u + (block / 8u) * 4u);
}

static uint32_t read_protection(uint32_t block)
{
  uint32_t shift = (block & 7u) * 4u;
  return (*protection_register(block) >> shift) & 0xfu;
}

static void write_protection(uint32_t block, uint32_t protection)
{
  volatile uint32_t *reg = protection_register(block);
  *reg = vitamips_memory_protection_replace(*reg, block, protection);
}

static void release_slot(VitaMipsCdramRegionSlot *slot)
{
  uint32_t block;
  for (block = 0; block < 32u; block++) {
    if ((slot->block_mask & (1u << block)) == 0u)
      continue;
    if (g_block_references[block] == 0u)
      continue;
    g_block_references[block]--;
    if (g_block_references[block] == 0u)
      write_protection(block, g_block_original[block]);
  }
  slot->token = 0u;
  slot->block_mask = 0u;
}

int vitamips_cdram_user_region_acquire(uint32_t physical_address,
                                       uint32_t size,
                                       VitaMipsCdramUserRegion *region)
{
  VitaMipsCdramRegionSlot *slot = 0;
  uint32_t first_block;
  uint32_t last_block;
  uint32_t block;
  uint32_t index;
  uint32_t state;
  uint32_t token;

  if (!region || region->token != 0u ||
      !vitamips_cdram_physical_range_valid(physical_address, size))
    return -1;

  first_block = vitamips_memory_protection_block(physical_address);
  last_block = vitamips_memory_protection_block(physical_address + size - 1u);
  state = suspend_interrupts();
  for (index = 0; index < VITAMIPS_CDRAM_USER_REGION_SLOTS; index++) {
    if (g_regions[index].token == 0u) {
      slot = &g_regions[index];
      break;
    }
  }
  if (!slot) {
    resume_interrupts(state);
    return -2;
  }
  for (block = first_block; block <= last_block; block++) {
    if (g_block_references[block] == UINT16_MAX) {
      resume_interrupts(state);
      return -2;
    }
  }

  token = (g_next_generation++ << 8) | (index + 1u);
  if (token == 0u)
    token = (g_next_generation++ << 8) | (index + 1u);
  slot->token = token;
  slot->block_mask = vitamips_cdram_physical_range_block_mask(
      physical_address, size);
  for (block = first_block; block <= last_block; block++) {
    if (g_block_references[block] == 0u)
      g_block_original[block] = (uint8_t)read_protection(block);
    g_block_references[block]++;
    write_protection(block, VITAMIPS_MEMORY_PROTECTION_USER);
  }
  __asm__ volatile ("sync" ::: "memory");
  region->token = token;
  region->physical_address = physical_address;
  region->size = size;
  region->ku0 = (void *)(uintptr_t)(physical_address & 0x1fffffffu);
  region->ku1 = (void *)(uintptr_t)
      ((physical_address & 0x1fffffffu) | 0x40000000u);
  resume_interrupts(state);
  return 0;
}

int vitamips_cdram_user_region_release(VitaMipsCdramUserRegion *region)
{
  uint32_t index;
  uint32_t state;
  if (!region || region->token == 0u)
    return -1;

  state = suspend_interrupts();
  for (index = 0; index < VITAMIPS_CDRAM_USER_REGION_SLOTS; index++) {
    if (g_regions[index].token == region->token) {
      release_slot(&g_regions[index]);
      __asm__ volatile ("sync" ::: "memory");
      region->token = 0u;
      region->physical_address = 0u;
      region->size = 0u;
      region->ku0 = 0;
      region->ku1 = 0;
      resume_interrupts(state);
      return 0;
    }
  }
  resume_interrupts(state);
  return -1;
}

void vitamips_cdram_user_region_release_all(void)
{
  uint32_t index;
  uint32_t state = suspend_interrupts();
  for (index = 0; index < VITAMIPS_CDRAM_USER_REGION_SLOTS; index++)
    if (g_regions[index].token != 0u)
      release_slot(&g_regions[index]);
  __asm__ volatile ("sync" ::: "memory");
  resume_interrupts(state);
}

void vitamips_cdram_user_regions_resume(void)
{
  uint32_t block;
  uint32_t state = suspend_interrupts();

  /* The reference table survives the cold transition, while the hardware
     protection words do not.  Touch only live blocks: inactive blocks must
     retain the protection selected by the resumed firmware. */
  for (block = 0; block < 32u; block++)
    if (g_block_references[block] != 0u)
      write_protection(block, VITAMIPS_MEMORY_PROTECTION_USER);
  __asm__ volatile ("sync" ::: "memory");
  resume_interrupts(state);
}
