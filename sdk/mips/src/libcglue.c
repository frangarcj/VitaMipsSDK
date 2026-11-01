#include <errno.h>
#include <fcntl.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <sys/lock.h>
#include <sys/stat.h>
#include <sys/types.h>

#include <vitamips/log.h>
#include <vitamips/memory.h>
#include <vitamips/mips/runtime.h>
#include <vitamips/mips/msfs.h>

extern char __heap_start[];
extern char __heap_end[];
static VitaMipsBumpHeap g_heap;

struct __lock {
  int unused;
};

/* Objects referenced by Newlib's stdio and malloc implementations. VitaMips
   threading is cooperative, therefore the retargetable operations are no-op. */
struct __lock __lock___sfp_recursive_mutex;
struct __lock __lock___malloc_recursive_mutex;
struct __lock __lock___sinit_recursive_mutex;
struct __lock __lock___atexit_recursive_mutex;
struct __lock __lock___at_quick_exit_mutex;
struct __lock __lock___env_recursive_mutex;
struct __lock __lock___tz_mutex;
struct __lock __lock___dd_hash_mutex;
struct __lock __lock___arc4random_mutex;

static int msfs_failure(int64_t result)
{
  errno = vitamips_msfs_decode_errno(result);
  return -1;
}

static void copy_msfs_stat(struct stat *output,
                           const VitaMipsMsfsStat *wire)
{
  memset(output, 0, sizeof(*output));
  output->st_mode = (mode_t)(wire->mode & 0777u);
  switch (wire->mode & VITAMIPS_PSP_S_IFMT) {
  case VITAMIPS_PSP_S_IFDIR: output->st_mode |= S_IFDIR; break;
  case VITAMIPS_PSP_S_IFREG: output->st_mode |= S_IFREG; break;
  default: break;
  }
  output->st_size = (off_t)wire->size;
}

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
    int result = vitamips_msfs_write(fd, buffer, (uint32_t)size);
    return result < 0 ? msfs_failure(result) : result;
  }
  shared = vitamips_mips_shared();
  if (shared->last_error == 40)
    shared->last_error = 41;
  {
    /* Apply back-pressure so a line longer than the 64-byte ring is not
       truncated: write each byte, and when the ring is full wait for ARM to
       drain before continuing. The wait is bounded so a host that stopped
       draining cannot hang the Allegrex - only then is the remainder dropped
       (via log.dropped), so the counter still means "actually lost". */
    const char *data = (const char *)buffer;
    size_t remaining = size;
    while (remaining) {
      uint32_t head = shared->log.head;
      if (head - shared->log.tail < VITAMIPS_LOG_CAPACITY) {
        shared->log.data[head % VITAMIPS_LOG_CAPACITY] = *data++;
        vitamips_log_barrier();
        shared->log.head = head + 1u;
        remaining--;
      } else {
        uint32_t spins = 0;
        while (spins++ < 40000000u &&
               shared->log.head - shared->log.tail >= VITAMIPS_LOG_CAPACITY)
          vitamips_log_barrier();
        if (shared->log.head - shared->log.tail >= VITAMIPS_LOG_CAPACITY) {
          shared->log.dropped += (uint32_t)remaining;
          vitamips_log_barrier();
          break;
        }
      }
    }
  }
  return (ssize_t)size;
}

void *_sbrk(ptrdiff_t increment)
{
  void *previous;
  if (g_heap.end == 0 && !vitamips_bump_heap_init(
          &g_heap, vitamips_malloc_heap_start((uintptr_t)__heap_start),
          (uintptr_t)__heap_end)) {
    errno = ENOMEM;
    return (void *)-1;
  }
  if (!vitamips_bump_sbrk(&g_heap, increment, &previous)) {
    errno = increment < 0 ? EINVAL : ENOMEM;
    return (void *)-1;
  }
  return previous;
}

int _open(const char *path, int flags, int mode)
{
  uint32_t psp_flags;
  switch (flags & O_ACCMODE) {
  case O_RDONLY: psp_flags = VITAMIPS_PSP_O_RDONLY; break;
  case O_WRONLY: psp_flags = VITAMIPS_PSP_O_WRONLY; break;
  case O_RDWR: psp_flags = VITAMIPS_PSP_O_RDWR; break;
  default: errno = EINVAL; return -1;
  }
  if (flags & O_APPEND) psp_flags |= VITAMIPS_PSP_O_APPEND;
  if (flags & O_CREAT) psp_flags |= VITAMIPS_PSP_O_CREAT;
  if (flags & O_TRUNC) psp_flags |= VITAMIPS_PSP_O_TRUNC;
  if (flags & O_EXCL) psp_flags |= VITAMIPS_PSP_O_EXCL;
  {
    int result = vitamips_msfs_open(path, psp_flags, (uint32_t)mode);
    return result < 0 ? msfs_failure(result) : result;
  }
}
int _close(int fd)
{
  int result = vitamips_msfs_close(fd);
  return result < 0 ? msfs_failure(result) : result;
}
ssize_t _read(int fd, void *buffer, size_t size)
{
  int result = vitamips_msfs_read(fd, buffer, (uint32_t)size);
  return result < 0 ? msfs_failure(result) : result;
}
off_t _lseek(int fd, off_t offset, int whence)
{
  int64_t result = vitamips_msfs_lseek(fd, offset, whence);
  if (result < 0) { msfs_failure(result); return (off_t)-1; }
  return (off_t)result;
}
int _fstat(int fd, struct stat *st)
{
  VitaMipsMsfsStat wire;
  int result;
  if (!st) {
    errno = EINVAL;
    return -1;
  }
  if ((fd == 1 || fd == 2) && st) {
    memset(st, 0, sizeof(*st));
    st->st_mode = S_IFCHR;
    return 0;
  }
  result = vitamips_msfs_fstat(fd, &wire);
  if (result < 0)
    return msfs_failure(result);
  copy_msfs_stat(st, &wire);
  return 0;
}
int _stat(const char *path, struct stat *st)
{
  VitaMipsMsfsStat wire;
  int result;
  if (!path || !st) {
    errno = EINVAL;
    return -1;
  }
  result = vitamips_msfs_getstat(path, &wire);
  if (result < 0)
    return msfs_failure(result);
  copy_msfs_stat(st, &wire);
  return 0;
}
/* Working-directory tracking. Relative components are resolved here so
   getcwd() stays truthful; MSFS always receives the absolute result, keeping
   the ARM-side cwd in lockstep. Paths are "dev:" or "dev:/a/b". */
#define CWD_MAX 512 /* matches the MSFS module's cwd storage */
static char g_cwd[CWD_MAX] = "ms0:";

static int cwd_resolve(const char *path, char *output, size_t size)
{
  char scratch[CWD_MAX * 2];
  const char *device_end = strchr(path, ':');
  char *component;
  size_t used;

  if (device_end != NULL) {
    /* Device-qualified: take the path as the new base. */
    if (strlen(path) >= sizeof(scratch))
      return -1;
    strcpy(scratch, path);
  } else {
    const char *base_end = strchr(g_cwd, ':');
    size_t base_length = base_end != NULL ?
        (size_t)(base_end - g_cwd) + 1u : strlen(g_cwd);
    if (path[0] == '/') {
      /* Device-relative absolute: keep only the device prefix. */
      if (base_length + strlen(path) >= sizeof(scratch))
        return -1;
      memcpy(scratch, g_cwd, base_length);
      strcpy(scratch + base_length, path);
    } else {
      if (strlen(g_cwd) + 1u + strlen(path) >= sizeof(scratch))
        return -1;
      strcpy(scratch, g_cwd);
      strcat(scratch, "/");
      strcat(scratch, path);
    }
  }

  device_end = strchr(scratch, ':');
  if (device_end == NULL)
    return -1;
  used = (size_t)(device_end - scratch) + 1u;
  if (used >= size)
    return -1;
  memcpy(output, scratch, used);
  output[used] = '\0';

  component = (char *)device_end + 1;
  while (*component != '\0') {
    char *next;
    size_t length;
    while (*component == '/')
      component++;
    if (*component == '\0')
      break;
    next = strchr(component, '/');
    length = next != NULL ? (size_t)(next - component) : strlen(component);
    if (length == 1 && component[0] == '.') {
      /* stay */
    } else if (length == 2 && component[0] == '.' && component[1] == '.') {
      char *slash = strrchr(output, '/');
      if (slash != NULL)
        *slash = '\0';
    } else {
      if (used + 1u + length >= size)
        return -1;
      strcat(output, "/");
      strncat(output, component, length);
    }
    used = strlen(output);
    component += length;
  }
  return 0;
}

int chdir(const char *path)
{
  char resolved[CWD_MAX];
  int result;

  if (path == NULL || path[0] == '\0') {
    errno = EINVAL;
    return -1;
  }
  if (cwd_resolve(path, resolved, sizeof(resolved)) != 0) {
    errno = ENAMETOOLONG;
    return -1;
  }
  result = vitamips_msfs_chdir(resolved);
  if (result < 0)
    return msfs_failure(result);
  strcpy(g_cwd, resolved);
  return 0;
}

char *getcwd(char *buffer, size_t size)
{
  if (buffer == NULL || size == 0) {
    errno = EINVAL;
    return NULL;
  }
  if (strlen(g_cwd) >= size) {
    errno = ERANGE;
    return NULL;
  }
  strcpy(buffer, g_cwd);
  return buffer;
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
