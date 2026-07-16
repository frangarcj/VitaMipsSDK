#include <vitamips/mips/mmu.h>

extern uint32_t vitamips_mmu_read_config1(void);

static uint32_t read_interrupt_state(void)
{
  uint32_t state;
  __asm__ volatile ("mfic %0, $0" : "=r"(state));
  return state;
}

static void write_interrupt_state(uint32_t state)
{
  __asm__ volatile ("sync; mtic %0, $0; sync" :: "r"(state) : "memory");
}

int vitamips_mmu_snapshot(VitaMipsCp0Snapshot *cp0,
                          VitaMipsTlbSnapshot *entries, size_t capacity)
{
  uint32_t saved_interrupts;
  uint32_t saved_index;
  uint32_t saved_entry_lo0;
  uint32_t saved_entry_lo1;
  uint32_t saved_page_mask;
  uint32_t saved_entry_hi;
  uint32_t count;
  uint32_t index;

  if (!cp0 || !entries)
    return -1;

  __asm__ volatile ("mfc0 %0, $12" : "=r"(cp0->status));
  __asm__ volatile ("mfc0 %0, $13" : "=r"(cp0->cause));
  __asm__ volatile ("mfc0 %0, $15" : "=r"(cp0->prid));
  __asm__ volatile ("mfc0 %0, $16" : "=r"(cp0->config));
  if ((cp0->config & 0x80000000u) == 0u)
    return -2;
  cp0->config1 = vitamips_mmu_read_config1();
  count = ((cp0->config1 >> 25) & 0x3fu) + 1u;
  cp0->tlb_entry_count = count;
  __asm__ volatile ("mfc0 %0, $6" : "=r"(cp0->wired));
  __asm__ volatile ("mfc0 %0, $5" : "=r"(cp0->page_mask));
  __asm__ volatile ("mfc0 %0, $10" : "=r"(cp0->entry_hi));
  if (count > VITAMIPS_MMU_MAX_TLB_ENTRIES || capacity < count)
    return -3;

  saved_interrupts = read_interrupt_state();
  __asm__ volatile ("mtic $0, $0; sync" ::: "memory");
  __asm__ volatile ("mfc0 %0, $0" : "=r"(saved_index));
  __asm__ volatile ("mfc0 %0, $2" : "=r"(saved_entry_lo0));
  __asm__ volatile ("mfc0 %0, $3" : "=r"(saved_entry_lo1));
  __asm__ volatile ("mfc0 %0, $5" : "=r"(saved_page_mask));
  __asm__ volatile ("mfc0 %0, $10" : "=r"(saved_entry_hi));

  for (index = 0u; index < count; ++index) {
    __asm__ volatile ("mtc0 %0, $0; sync" :: "r"(index) : "memory");
    __asm__ volatile ("tlbr; sync" ::: "memory");
    entries[index].index = index;
    __asm__ volatile ("mfc0 %0, $2" : "=r"(entries[index].entry_lo0));
    __asm__ volatile ("mfc0 %0, $3" : "=r"(entries[index].entry_lo1));
    __asm__ volatile ("mfc0 %0, $5" : "=r"(entries[index].page_mask));
    __asm__ volatile ("mfc0 %0, $10" : "=r"(entries[index].entry_hi));
  }

  __asm__ volatile ("mtc0 %0, $2" :: "r"(saved_entry_lo0) : "memory");
  __asm__ volatile ("mtc0 %0, $3" :: "r"(saved_entry_lo1) : "memory");
  __asm__ volatile ("mtc0 %0, $5" :: "r"(saved_page_mask) : "memory");
  __asm__ volatile ("mtc0 %0, $10" :: "r"(saved_entry_hi) : "memory");
  __asm__ volatile ("mtc0 %0, $0; sync" :: "r"(saved_index) : "memory");
  write_interrupt_state(saved_interrupts);
  return (int)count;
}
