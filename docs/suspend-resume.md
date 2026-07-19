# Suspend/resume lifecycle

Estado: tres cold resumes consecutivos están verificados en hardware en una
misma sesión (`epoch=3`, `irq=3`; el veredicto intermedio en `epoch=2` mostró
`resumes=2`, flags `0x40000`, monotónica válida y `PASS`). El segundo suspend
llegaba al ACK ARM pero no generaba otra VIRQ10
porque faltaban los handlers suspend/resume de InterruptMan. VitaMips separa
ahora IRQ y worker, y conserva/restaura el estado del INTC igual que PCFF.

## Contrato SceCompat observado

El runner VitaMips hospeda Allegrex bajo SceCompat, como ScePspemu. El
desensamblado de `pspemu_eboot.elf` muestra un hilo dedicado con este contrato:

1. crea los semáforos `prepare` y `prepared` y los registra mediante
   `sceCompatSetSuspendSema`;
2. espera `prepare`, que señala el kernel;
3. si `sceCompatGetStatus()` devuelve 1, espera hasta 10 s a que el estado
   transitorio llegue a 2; si no llega, usa el passthrough de señal sin
   ejecutar quiesce;
4. en estado 2, detiene productores/sincroniza display y señala `prepared`;
5. por separado, `ScePspemuMain` drena la cola AppMgr; los eventos
   `0x10000001` y `SCE_APPMGR_SYSTEMEVENT_ON_RESUME` (`0x10000003`) entran en
   la ruta que observa `sceCompatGetStatus()==1`, prepara el estado de resume
   y llama `sceCompatSuspendResume(1)`.

VitaMips reproduce el handshake en `VitaMipsSuspendAck`. Antes del ACK drena
la display queue mediante el callback de quiesce y, en estado 2, señala
`prepared`; el kernel puede congelar el proceso inmediatamente después. El
bucle principal del runner, no el hilo de ACK, drena la misma cola AppMgr y
llama `sceCompatSuspendResume(1)` sólo después del evento real y del estado 1.
El latch del ACK se conserva como diagnóstico de orden, pero no fabrica el
evento. No se llama ante un estado 1 aislado: ese fue el falso resume que
retrasaba la entrada en deep sleep.

## Cold resume Allegrex

El lado MIPS reproduce `pcff_elf/kd/kermit_power.elf` y las rutinas
`sceSuspendForKernel_67B59042/B2C9640B` de `sysmem.elf`:

1. VIRQ10 no suspende: el handler Sony @`module+0xad0` activa el bit `0x20`
   del event flag de power y retorna; el worker @`0x13c4` consume el bit y
   construye el evento suspend `0x202`;
2. en cada ciclo, el worker construye un descriptor de 0x80 bytes
   (`flags=0x06060110`, callback en `+0x30`), codifica `descriptor|1` mediante
   dos SHA-1 y el fuse ID de `BC100090/94`, y publica el resultado en
   `BFC001FC`;
3. después de publicar la firma, conserva una imagen de los primeros 4 KiB
   de BFC, igual que `kermit_power` copia BFC a `module+0x4700`;
4. desde el contexto normal del worker guarda 1024 bytes de Allegrex (GPR
   callee-saved, FPU, CP0 y VFPU), repone la imagen BFC, hace
   writeback/barriers, escribe `ABD78000=1` y queda en el bucle terminal;
5. el callback frío preserva `BFC00200..BFC0021C`, repone los 4 KiB, restaura
   esas ocho palabras y llama al restore de sysmem con valor 1;
6. el guardado original retorna al worker con valor 1; Sony ejecuta
   `sceKernelDispatchResumeHandlers(0)`, restaura después los registros Kermit
   mediante el evento `0x10000`, limpia su estado y vuelve a esperar el
   siguiente bit `0x20`.

`pcff_elf/kd/interruptman.elf` registra `SuspendIntc` y `ResumeIntc` en el
slot 29. El primero empaqueta `BC300008/018/028`, deja en `BC300008` la máscara
base `0x2000000f` y pone a cero los otros dos registros. El segundo ejecuta la
transformación inversa y repone la máscara habilitada, incluido el bit 31 de
`PSP_MECODEC_INT`. Restaurar sólo los registros privados de Kermit
`BC300040..50` permitía el primer retorno, pero dejaba la línea física sin
rearmar y el contador de IRQ permanecía en 1. VitaMips reproduce ambos
handlers alrededor del save/restore y después ejecuta el evento Kermit
`0x10000`, en ese mismo orden.

VitaMips reproduce el worker cooperativamente: VIRQ10 sólo activa
`g_power_pending`; `vitamips_mips_power_poll()` consume ese latch, arma el
descriptor y guarda desde el stack de aplicación. Esto es parte del contrato
del poll, no una heurística. Guardar dentro del dispatcher de IRQ permitió un
primer retorno accidental pero dejó la ruta no reentrante para el segundo.

No se usa el `1/2/3/0` del special request de arranque para el resume: el
camino terminal real de `kermit_power` escribe `ABD78000=1`, ejecuta su
segunda barrera y espera indefinidamente a que el bootstrap frío tome control.

## Relojes

`sceKernelGetSystemTimeWide`, `sceKernelGetProcessTimeWide`,
`sceRtcGetCurrentTick` y el RTC calendario observado desde este proceso se
detienen durante el suspend. Por tanto, una divergencia entre contadores no
detecta de forma fiable el resume ni permite medir su duración física.

La monotónica ARM→MIPS se publica directamente desde
`sceKernelGetProcessTimeWide`, la misma base usada por ScePspemu. Se congela
con el proceso, de modo que los timers PSP no reciben un salto al despertar.
Todos los timestamps absolutos compartidos, incluido VBlank, usan esa misma
base.

## Máquina de estados compartida

`vitamips/lifecycle.h` y `sdk/common/src/lifecycle.c` implementan
RUNNING → QUIESCING → SUSPENDED → RESUMING → RUNNING. ARM es el único
escritor. `complete_resume` incrementa `epoch` como última palabra de commit.

El bloque vive en CDRAM compartida en `VITAMIPS_LIFECYCLE_ADDR`
(`0xA8000500`). El mapping ARM es `uncached_cdram` y MIPS lo lee mediante su
alias KU1 sin caché, por lo que no hace falta un writeback adicional para
publicar el epoch.

## Lado MIPS y sample 40

`vitamips_mips_power_poll()` compara el epoch y dispara el callback registrado
con `PSP_POWER_CB_RESUME_COMPLETE` una vez por cambio. Es una notificación
cooperativa propia de VitaMips, no los callbacks PSP por cbid, que siguen
pendientes.

El sample 40 espera hasta unos 90 s de ticks despiertos para permitir el
primer ciclo manual. Después conserva el veredicto, sigue llamando al poll y
mueve un marcador indefinidamente, por lo que permite repetir suspends en la
misma sesión. Los tres ciclos verificados demostraron que Allegrex, VBlank
emulado, input y el blit PSP→GXM siguen vivos; una pantalla final estática no
habría bastado.

## Pendiente

- Ampliar la prueba manual de repetición más allá de los tres ciclos ya
  verificados; cada vuelta debe incrementar `epoch` y `resumes` y mantener
  input/movimiento.
- Después, suspender con request Kermit, lista GE y audio en vuelo.
- Ampliar el quiesce más allá de la display queue cuando cada productor tenga
  una primitiva de drain/cancel segura.
- Re-armar GXM/display en resume sólo si un smoke repetido demuestra que el
  scanout o los sync objects se invalidan.
- Implementar los handlers PSP reales de suspend/resume por cbid.
