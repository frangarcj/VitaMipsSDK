#include <psp2/io/fcntl.h>
#include <razor.h>

#include <stdio.h>

extern "C" {
/* Before GXM starts. The snapshot lands where tools/razor-capture.sh fetches it. */
void vitamips_razor_init(void)
{
  /* The recorder keeps pointers into this. */
  static char options[96];
  static const char path[] = "ux0:data/VitaMips/frame.sgx";
  /* Razor's own open fails with EINVAL on a file that does not exist yet. */
  SceUID fd = sceIoOpen(path, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0777);
  if (fd >= 0)
    sceIoClose(fd);
  snprintf(options, sizeof(options), "capture=%s,capture-frame=%d", path, VITAMIPS_RAZOR);
  razor::initialize(options);
}

void vitamips_razor_register(void *base, unsigned int bytes)
{
  razor::register_buffer(base, bytes);
}

void vitamips_razor_frame(void)
{
  razor::frame();
}
}
