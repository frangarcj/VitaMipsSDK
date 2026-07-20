#include <psppower.h>

#include <stdint.h>

/*
 * scePower clock control for the Vita PSP-compat (Allegrex) core.
 *
 * The pspsdk scePower API is the boundary apps code against. Behind it, two
 * kinds of mechanism exist; this file uses the first and documents the second:
 *
 *   (a) DIRECT MMIO  — what the guest can do itself, validated on hardware.
 *   (b) KERMIT RPC   — what belongs to the host/secure side (extension point).
 *
 * What the reverse engineering + hardware measurement established (see
 * research/allegrex_clock_establishment.md):
 *
 *   - The compat core runs at a HOST-locked base of 333 MHz. SceCompat sets it
 *     at emulation start via scePowerSetCompatClockFrequency(333), which
 *     quantizes to a discrete mode and calls ScePervasiveForDriver 0x7D02215D
 *     (SceLowio 0x81001290) -> `smc #0` secure-call index 0x114. The actual
 *     PLL/CPR register lives behind TrustZone; neither the guest nor os0:kd can
 *     touch it. So a PSP payload cannot raise its own base clock.
 *
 *   - The guest CAN divide that base down, per clock domain, through the sysreg
 *     clock-domain ratio registers, and this is honored exactly on hardware:
 *         0xBC200000  CPU domain,  0xBC200004  BUS domain
 *       num[24:16]/den[8:0], 9-bit each. Measured: CPU num 0x1ff/0x100/0x080/
 *       0x040 -> 333/171/83/41 MHz (speed scales 1:1 with the ratio).
 *     kermit_lowio derives the numerator as freq*K/base with den pinned 0x1ff,
 *     K=511 for CPU and K=1022 for BUS (the bus domain carries an implicit /2).
 *
 *   - The fine PLL multiplier 0xBC1000FC and the PLL index/relock 0xBC100068 are
 *     writable but INERT for execution speed on the compat Tachyon (the base is
 *     secure-owned), and the relock apply bit hangs if driven unsafely. We do
 *     NOT use them.
 *
 * Consequence: any requested clock <= base is realized directly via the domain
 * ratio; a request above the base cannot be satisfied (the host tops out at 333
 * and rejects more). Switching the host compat mode itself (e.g. 333<->222 for
 * DVFS/power) is a host action reachable only by RPC'ing the ARM runner over
 * Kermit, which would call scePowerSetCompatClockFrequency host-side. That path
 * is left as a documented hook (VITAMIPS_COMPAT_CLOCK_KERMIT below): it adds
 * nothing a guest can observe beyond the divider for freq <= 333, so it is not
 * wired to a live ARM service here.
 */

#define REG32(address) (*(volatile uint32_t *)(uintptr_t)(address))
#define R_CPU_RATIO 0xBC200000u
#define R_BUS_RATIO 0xBC200004u
#define RATIO_DEN   0x1ffu

/* Host-locked compat base. Fixed at 333 by SceCompat's boot-time
   scePowerSetCompatClockFrequency(333); the guest cannot change it. */
#define COMPAT_BASE_MHZ 333
#define K_CPU 511  /* kermit_lowio setCpuClockByFreq multiplier */
#define K_BUS 1022 /* kermit_lowio setBusClockByFreq multiplier (bus /2)  */

/* SCE_ERROR_INVALID_VALUE, as used elsewhere in this SDK. */
#define POWER_ERROR_INVALID_VALUE ((int)0x800001feu)

/* Logical shadow, seeded with the PSP power-on default (222/111). Used only as
   a fallback if a domain register ever reads back as unprogrammed. */
static int g_cpu_mhz = 222;
static int g_bus_mhz = 111;

static void sync_bus(void)
{
  __asm__ volatile ("sync" ::: "memory");
}

static int clamp_int(int value, int lo, int hi)
{
  if (value < lo)
    return lo;
  if (value > hi)
    return hi;
  return value;
}

/* Program one clock domain: num = round(freq * K / base), den pinned 0x1ff. */
static void set_domain(uint32_t reg, int freq_mhz, int k)
{
  int num = (freq_mhz * k + COMPAT_BASE_MHZ / 2) / COMPAT_BASE_MHZ;
  num = clamp_int(num, 1, (int)RATIO_DEN);
  REG32(reg) = ((uint32_t)num << 16) | RATIO_DEN;
  sync_bus();
}

/* Decode a domain register back to MHz: freq = base * num / K. */
static int get_domain(uint32_t reg, int k, int shadow)
{
  uint32_t r = REG32(reg);
  int num = (int)((r >> 16) & 0x1ffu);
  int den = (int)(r & 0x1ffu);
  if (den == 0)
    return shadow;
  return (int)((int64_t)COMPAT_BASE_MHZ * num / k);
}

int scePowerSetClockFrequency(int pllfreq, int cpufreq, int busfreq)
{
  /* Exact constraints from psppower.h. The base is host-locked at 333, so any
     pll/cpu above it is unreachable and rejected rather than silently clamped. */
  if (pllfreq < 19 || pllfreq > COMPAT_BASE_MHZ ||
      cpufreq < 1 || cpufreq > COMPAT_BASE_MHZ ||
      busfreq < 1 || busfreq > 167 ||
      cpufreq > pllfreq || busfreq * 2 > pllfreq)
    return POWER_ERROR_INVALID_VALUE;

  set_domain(R_CPU_RATIO, cpufreq, K_CPU);
  set_domain(R_BUS_RATIO, busfreq, K_BUS);
  g_cpu_mhz = cpufreq;
  g_bus_mhz = busfreq;
  return 0;
}

int scePowerSetCpuClockFrequency(int cpufreq)
{
  if (cpufreq < 1 || cpufreq > COMPAT_BASE_MHZ)
    return POWER_ERROR_INVALID_VALUE;
  set_domain(R_CPU_RATIO, cpufreq, K_CPU);
  g_cpu_mhz = cpufreq;
  return 0;
}

int scePowerSetBusClockFrequency(int busfreq)
{
  /* Real scePower ties the bus to cpu/2; we accept an explicit value and let
     the domain ratio realize it against the fixed base. */
  if (busfreq < 1 || busfreq > 167)
    return POWER_ERROR_INVALID_VALUE;
  set_domain(R_BUS_RATIO, busfreq, K_BUS);
  g_bus_mhz = busfreq;
  return 0;
}

int scePowerGetCpuClockFrequencyInt(void)
{
  return get_domain(R_CPU_RATIO, K_CPU, g_cpu_mhz);
}

int scePowerGetCpuClockFrequency(void)
{
  return scePowerGetCpuClockFrequencyInt();
}

float scePowerGetCpuClockFrequencyFloat(void)
{
  return (float)scePowerGetCpuClockFrequencyInt();
}

int scePowerGetBusClockFrequencyInt(void)
{
  return get_domain(R_BUS_RATIO, K_BUS, g_bus_mhz);
}

int scePowerGetBusClockFrequency(void)
{
  return scePowerGetBusClockFrequencyInt();
}

float scePowerGetBusClockFrequencyFloat(void)
{
  return (float)scePowerGetBusClockFrequencyInt();
}
