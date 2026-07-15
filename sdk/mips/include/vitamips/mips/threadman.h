#ifndef VITAMIPS_MIPS_THREADMAN_H
#define VITAMIPS_MIPS_THREADMAN_H

#ifdef __cplusplus
extern "C" {
#endif

/* Cooperative scheduling point used by blocking VitaMips services. It is a
   no-op until the linked ThreadMan module has initialized the main context. */
void vitamips_thread_yield(void);

#ifdef __cplusplus
}
#endif

#endif
