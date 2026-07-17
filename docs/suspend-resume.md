# Suspend/resume lifecycle

Estado: núcleo portable implementado y con regresiones host; detección por
salto de reloj integrada en el runner; validación con botón de power
pendiente en hardware (`40-suspend-resume`).

## El problema

El runner VitaMips es una aplicación Vita normal que hospeda el payload
Allegrex bajo SceCompat, igual que ScePspemu. Cuando la Vita suspende (botón
power), el kernel congela todo el proceso — y con él el Allegrex emulado. Al
reanudar, el reloj de pared ha saltado hacia delante. Sin tratamiento, ese
salto llega al payload como un delta enorme del reloj monotónico y todos los
timers PSP disparan a la vez; además el bucle del runner, que medía su
ventana en tiempo de pared absoluto, se cortaba antes de tiempo.

## Contrato SceCompat (inferido)

`sceCompatSetSuspendSema(sema1, sema2)` y `sceCompatSuspendResume(unk)`
existen en `psp2/compat.h`. Adrenaline engancha `sceCompatSuspendResume`
(hash `0x324112CA`) y en la transición re-bloquea USB/PS y reanuda POPS,
delegando luego en el original — confirma que es el punto de transición,
pero la dirección exacta del handshake de dos semáforos no está documentada
públicamente y los stubs de import del `pspemu_eboot.elf` local están sin
resolver. Por eso VitaMips **no** depende de ese handshake para lo esencial.

## Diseño: detección por salto de reloj

El mecanismo primario no necesita reversing y no puede perderse un resume:
el bucle del runner itera cada ~1ms; si entre dos iteraciones el reloj de
pared salta más de 2 s, el proceso estuvo congelado — un suspend que ya
terminó. `vitamips_vita_platform_note_gap` lo acredita como un
suspend/resume atómico. La ventana de ejecución del runner se mide ahora en
tiempo **monotónico**, así que un suspend no la acorta.

## Máquina de estados portable

`vitamips/lifecycle.h` + `sdk/common/src/lifecycle.c`
(`test_lifecycle.c`), host-testeable:

- Estados RUNNING → QUIESCING → SUSPENDED → RESUMING → RUNNING.
- `begin_suspend(raw)` registra el instante y congela la monotónica;
  `confirm_suspended`; `begin_resume(raw)` suma el intervalo al acumulador;
  `complete_resume` incrementa la **época** (palabra de commit, la última).
- `monotonic(raw) = raw - acumulador`, con congelación en QUIESCING/
  SUSPENDED para que nunca salte ni retroceda. Tras el resume la monotónica
  continúa exactamente donde se congeló y avanza sólo el tiempo despierto.
- Un gap no positivo (reloj que no avanzó o retrocedió por edición de RTC)
  no acredita nada.

El bloque vive en CDRAM compartida en `VITAMIPS_LIFECYCLE_ADDR`
(`0xA8000500`), fuera de los 256 bytes llenos de `VitaMipsShared` y de las
colas de request/trace. ARM es el único escritor; MIPS sólo lee.

## Lado ARM

`vitamips_vita_platform_publish_clock` publica la monotónica **corregida**
(oculta el intervalo suspendido) y el realtime crudo (el reloj de pared sí
avanzó). `_suspend`/`_resume`/`_note_gap` conducen la máquina de estados. El
runner registra el resume en el log (`epoch`, `suspended_us`).

## Lado MIPS

La monotónica corregida llega de forma transparente por el snapshot de reloj
existente (con su clamp), así que **los timers PSP son a prueba de suspend
sin cambios en el payload**. `vitamips/mips/lifecycle.h` añade accesores de
época/tiempo suspendido y una notificación de power cooperativa
(`vitamips_mips_power_register` + `_poll`) que dispara con
`PSP_POWER_CB_RESUME_COMPLETE` al detectar un cambio de época. Es una
notificación nativa VitaMips, no el subsistema de callbacks por cbid de PSP
(que el payload aún no implementa) — documentado como tal.

## Sample 40

`40-suspend-resume` corre ~30 s, verifica que la monotónica nunca retrocede,
y si el usuario pulsa power y despierta, exige un resume con
`RESUME_COMPLETE` y `suspended_us > 0`. Sin suspender también pasa (la
invariante monotónica se cumple igual). Es manual: requiere pulsar el botón
de power durante la captura.

## Pendiente

- Confirmar en hardware la dirección del handshake `SetSuspendSema` y, si
  aporta, añadir el quiesce limpio del transporte **antes** del freeze
  (evitar congelar con una request Kermit a medias). Hoy el detector de gap
  cubre la corrección de tiempo; el quiesce previo es una mejora de robustez.
- Re-armado explícito de GXM/display en resume si el smoke muestra que el
  framebuffer se invalida (el blit por vblank ya re-publica cada frame).
- Callbacks PSP por cbid reales cuando exista el subsistema de callbacks.
