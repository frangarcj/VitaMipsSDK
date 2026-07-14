# Frontera bare-metal de VitaMips

## Veredicto

El payload Allegrex de VitaMips es bare-metal en el sentido fuerte de software:
no arranca un kernel PSP, no carga módulos PRX, no dispone de scheduler PSP ni
puede llamar a syscalls de PSPSDK. Sin embargo, no controla el SoC desde reset:
el lado ARM y SceCompat preparan PspEmu, CDRAM, PCBC y el mailbox antes de ceder
ejecución al payload.

## Lo que existe en MIPS

- PCBC autentica/descifra el bootcode y lo coloca en `0x88600000`.
- `_start` modifica CP0 Status, instala una pila fija bajo `0x88800000` y salta
  directamente a `main`.
- No hay CRT normal, argumentos de proceso, module loader ni retorno válido de
  `main`.
- El linker produce una imagen plana con `.text/.data/.rodata/.bss` contiguos.
- El payload instala directamente CP0 `$25` como vector de excepción.
- El ISR salva/restaura registros, HI/LO, EPC y el estado global `mtic`.
- El payload programa directamente el controlador de interrupciones Allegrex y
  los registros compat/Kermit MMIO.
- No hay threads, semáforos, mutexes, power manager ni scheduler PSP. Las
  primitivas necesarias son variables, spin loops y secciones con IRQ apagada.

Aunque la compilación usa headers y toolchain PSPSDK, eso no convierte sus APIs
en disponibles. Solo se puede enlazar código autónomo que no dependa de syscalls
PSP; la libc usada debe quedar reducida a rutinas puras incluidas en la imagen.

## Lo que sigue existiendo fuera de MIPS

- La aplicación ARM corre sobre el kernel Vita y usa VitaSDK.
- `sceCompatAllocCdramWithHole`, `sceCompatInitEx` y `sceCompatStart` configuran
  el dominio PspEmu y arrancan el bootcode.
- SceCompat/krm siguen controlando las colas opacas por modo, traducción de
  punteros de request, response slots e IRQ ARM↔MIPS. Los contratos
  `(mode, command)` los implementan el productor MIPS y el worker ARM.
- El hardware/firmware previo a `_start` ya ha inicializado clocks, memoria,
  seguridad y el mailbox especial PCBC.
- El launcher ARM aporta los workers consumidores, GXM, display, filesystem,
  input y lifecycle. No se ejecutan los workers userland originales de Sony.

## Qué no está ejecutándose

- kernel PSP;
- `threadman`, `sysmem`, `iofilemgr` u otros PRX PSP;
- `kermit.prx` original;
- `kermit_audio.prx`, `kermit_me_wrapper.prx` ni productores Sony MIPS;
- POPS o un juego PSP;
- scheduler de threads Allegrex.

Por eso VitaMips posee el dominio productor MIPS completo y puede reutilizar
contratos sin colisionar con productores PSP. SceCompat no conserva su
semántica: solo enruta por modo. Si se reutiliza un worker Sony sí hay que
respetar su ABI; si VitaMips aporta ambos extremos puede definir uno propio,
preferiblemente en EXTRA 14/15.

## Implicación para un SDK

El SDK debe dividirse en:

```text
libvitamips-mips
  CRT bare-metal, IRQ, allocator, scheduler opcional, caché, RPC y APIs proxy

libvitamips-arm
  arranque SceCompat, workers, servicios Vita, memoria compartida y lifecycle
```

Una API parecida a PSPSDK sería una capa de compatibilidad fuente, no una
promesa de disponer del kernel PSP. Cada función deberá implementarse localmente
en el runtime bare-metal o convertirse en un servicio ARM.
