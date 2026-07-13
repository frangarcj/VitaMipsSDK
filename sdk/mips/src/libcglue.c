#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/lock.h>
#include <sys/stat.h>
#include <sys/types.h>

#include <vitamips/log.h>
#include <vitamips/mips/runtime.h>

extern char __heap_start[];
extern char __heap_end[];
static char *g_heap_cursor;

struct __lock {
  int unused;
};

/* Objects referenced by Newlib's stdio and malloc implementations. VitaMips
   is single-threaded for now, therefore the retargetable operations are no-op. */
struct __lock __lock___sfp_recursive_mutex;
struct __lock __lock___malloc_recursive_mutex;

void __retarget_lock_init(_LOCK_T *lock) { *lock = &__lock___sfp_recursive_mutex; }
void __retarget_lock_init_recursive(_LOCK_T *lock) { __retarget_lock_init(lock); }
void __retarget_lock_close(_LOCK_T lock) { (void)lock; }
void __retarget_lock_close_recursive(_LOCK_T lock) { (void)lock; }
void __retarget_lock_acquire(_LOCK_T lock) { (void)lock; }
void __retarget_lock_acquire_recursive(_LOCK_T lock) { (void)lock; }
int __retarget_lock_try_acquire(_LOCK_T lock) { (void)lock; return 1; }
int __retarget_lock_try_acquire_recursive(_LOCK_T lock)
{
  (void)lock;
  return 1;
}
void __retarget_lock_release(_LOCK_T lock) { (void)lock; }
void __retarget_lock_release_recursive(_LOCK_T lock) { (void)lock; }

ssize_t _write(int fd, const void *buffer, size_t size)
{
  volatile VitaMipsShared *shared;
  if (fd != 1 && fd != 2) {
    errno = EBADF;
    return -1;
  }
  shared = vitamips_mips_shared();
  if (shared->last_error == 40)
    shared->last_error = 41;
  (void)vitamips_log_write(&shared->log, (const char *)buffer, size);
  /* stdout is deliberately lossy/non-blocking: report consumption to Newlib
     and expose overflow through log.dropped instead of stalling Allegrex. */
  return (ssize_t)size;
}

void *_sbrk(ptrdiff_t increment)
{
  char *previous;
  uintptr_t current;
  uintptr_t next;
  if (!g_heap_cursor)
    g_heap_cursor = __heap_start;
  previous = g_heap_cursor;
  current = (uintptr_t)g_heap_cursor;
  if (increment >= 0) {
    if ((uintptr_t)increment > (uintptr_t)__heap_end - current) {
      errno = ENOMEM;
      return (void *)-1;
    }
  } else if ((uintptr_t)(-increment) > current - (uintptr_t)__heap_start) {
    errno = EINVAL;
    return (void *)-1;
  }
  next = current + increment;
  g_heap_cursor = (char *)next;
  return previous;
}

int _close(int fd) { (void)fd; errno = ENOSYS; return -1; }
ssize_t _read(int fd, void *buffer, size_t size)
{
  (void)fd; (void)buffer; (void)size; errno = ENOSYS; return -1;
}
off_t _lseek(int fd, off_t offset, int whence)
{
  (void)fd; (void)offset; (void)whence; errno = ENOSYS; return (off_t)-1;
}
int _fstat(int fd, struct stat *st)
{
  if ((fd == 1 || fd == 2) && st) {
    st->st_mode = S_IFCHR;
    return 0;
  }
  errno = EBADF;
  return -1;
}
int _isatty(int fd) { return fd == 1 || fd == 2; }
int _getpid(void) { return 1; }
int _kill(int pid, int signal)
{
  (void)pid; (void)signal; errno = EINVAL; return -1;
}

void _exit(int status)
{
  volatile VitaMipsShared *shared = vitamips_mips_shared();
  shared->last_error = 0x100 + status;
  for (;;) { }
}
