# Port de SuperPSX sobre VitaMipsSDK

Plan para llevar `~/Fun/ps2/superpsx` (emulador PSX para PS2 y PSP, ~32K
líneas) a la Vita sobre VitaMipsSDK, al estilo del port de gpSP: compilar el
target PSP existente contra nuestro SDK sin stubs, cerrar los huecos que
destape, y validar por etapas en hardware. No se crean servicios nuevos en
esta fase; todo pasa por GE/audio/MSFS/ctrl ya validados. Sustituye el
"diseño fastmem desde cero" de la fase 8.7: SuperPSX ya trae el modelo
correcto para Allegrex.

## Por qué encaja (auditoría 2026-07-27)

El target PSP de SuperPSX ya tomó, upstream, casi todas las decisiones que
nuestro entorno bare-metal exige:

- **Dynarec R3000A→MIPS nativo.** No emite x86: codifica opcodes MIPS crudos
  (`EMIT_*` en `dynarec.h`) y en PSP emite Allegrex directamente. Publica el
  code cache con `sceKernelDcacheWritebackAll` + `sceKernelIcacheInvalidateAll`
  — la pareja exacta que nuestro CRT/psputils conserva y que la fase 8.7
  pedía ("writeback D-cache e invalidate I-cache"). Code buffer de 4 MiB,
  SMC por generaciones de página + epochs, parcheo diferido de saltos.
- **Fastmem software, no page faults.** `mem_lut` de 65536 entradas (páginas
  de 64 KiB) + fast paths inline con range-check en el JIT (SMRV). Cero
  `mmap`, cero señales, cero guard pages — exactamente la restricción de
  Allegrex que el roadmap pedía diseñar. El path TLB experimental es
  PS2-only y buggy: se ignora.
- **GPU por sceGu/GE.** `src/platform/psp/gpu_psp_*.c` emite con
  `sceGuDrawArray`, VRAM PSX (1 MiB) en `sceGeEdramGetAddr()` + caché de
  texturas EDRAM (7 slots LRU) — cabe en nuestra eDRAM emulada de 2 MiB y
  entra por el mismo camino GE que ya validó gpSP.
- **Audio modo 5.** `sceAudioChReserve` + `sceAudioOutputBlocking`, bloques
  de 512 muestras estéreo 44100 — la envolvente exacta de nuestro servicio,
  con la lección de yield-wait ya aplicada en el SDK (768c955).
- **Monohilo.** Un solo thread extra (callback de HOME, sin trabajo de
  emulación) — encaja trivialmente en nuestro ThreadMan cooperativo; el
  chord del runner sustituye al exit callback.
- **Presupuesto de RAM ~10 MiB** (2 RAM PSX + 0.5 BIOS + 0.5 SPU + 4 code
  buffer + LUT + shadow VRAM) — holgado en la ventana de 56 MiB medida
  (`0x08800000..0x0c000000`) con el layout `linker-bigmem.x` de gpSP.

## Huecos que el port va a destapar (previstos)

Del lado SDK (mismo patrón que los que gpSP destapó y cerramos):

1. **Enlace**: `-lpsppower` (stub mínimo), `sceKernelGetSystemTimeLow`
   (sobre nuestro reloj monotónico, como se hizo con sceRtc), `fstat` en
   libcglue/MSFS (gpSP validó open/read/lseek/stat; fstat hay que
   verificarlo), `setjmp/longjmp` de newlib en bare-metal (registros + FPU;
   verificar con el probe antes de confiar en él para excepciones de CPU).
2. **GE `sceGuCopyImage`** → comandos TRANSFER (0xB2-0xB5, 0xEA), hoy
   registrados como no soportados por la telemetría nueva (9fe854a).
   SuperPSX tiene fallback a memcpy, así que no bloquea el arranque, pero
   el block transfer GE es el primer candidato a feature nueva de fase 8
   que este port financia. La telemetría `hb ge-unsupported` dirá si el
   fallback basta o cuánto cuesta. AVISO acoplado: el shim de
   `sceKernelDcacheInvalidateRange` (etapa 0) es writeback-invalidate, no
   el hit-invalidate de Sony; es equivalente mientras ningún productor
   externo escriba buffers sombreados por la CPU, pero implementar el
   TRANSFER exige convertirlo en hit-invalidate fiel en el mismo cambio
   (tripwire comentado en pspcompat_utils.c).
3. **Máscara/stencil GP0(E6)**: el backend PSP la parsea y la ignora
   (upstream); si algún juego la usa de verdad, en nuestro stack aparecerá
   como PMSK en la telemetría. No es regresión del port.
4. **Logging**: 223 printf con `ENABLE_HOST_LOG`/`ENABLE_DEBUG_LOG` ON por
   defecto — apagarlos o enrutarlos al ring de log del SDK (CatLog muere
   con volumen; lección de gpSP).

Del lado SuperPSX (gaps upstream que NO son del port, solo se anotan):
XA-ADPCM y CDDA sin implementar (la mayor laguna de audio de juego), reverb
SPU almacenado sin procesar, readback VRAM GP0(C0) stub en PSP, polylines y
texture windowing sin implementar en PSP, GP1 mayormente stubs en PSP.

## Etapas

**Etapa 0 — rama `vitamips` en superpsx. CERRADA (2026-07-27).** Como en
gpSP: rama propia, diff upstream mínimo, y un `vitamips/Makefile` propio
(no CMake: replica las listas de fuentes PSP y deja `CMakeLists.txt`
intacto) que enlaza contra `libvitamips_pspcompat` + `libvitamips_mips` con
`linker-bigmem.x`. Enlazan limpios `superpsx.elf` y los tres playgrounds
(`jit`/`int`/`gte`), cero símbolos sin resolver y cero stubs de import PSP
— el mismo check que la suite aplica a supermips. `superpsx.bin` son
356 KiB frente al límite de 0x1e0000; `make -C vitamips payloads` deja los
`.bin` cifrados por pcbctool listos para el runner FROM_FILE.

Huecos reales que destapó el enlace, todos cerrados del lado SDK: `_times`
(newlib `clock()`, microsegundos sobre el reloj monotónico),
`sceKernelIcacheInvalidateAll`, `sceKernelDcacheInvalidateRange` y la
familia `sceKernelGetSystemTime{,Wide,Low}`. `setjmp`/`longjmp` resuelven
desde newlib sin nada extra (y hoy ni se usan: `cpu.c` ya aborta el bloque
por retorno explícito, no por salto largo). `fstat`, `-lpsppower` y
`pspdebug` ya estaban cubiertos.

Hallazgo para la etapa 2, medido en el ELF enlazado: `display_list[2]`
(2 MiB de listas GU de `gpu_psp_core.c`) cae en `.bss` de user RAM, en
0x88882700 — fuera de la ventana CDRAM 0x08000000..0x08800000, así que el
ARM no puede leerla y toda submission GE fallaría. Hay que moverla a una
región CDRAM (precedente gpSP: `vitamips_cdram_user_region_acquire`); el
hueco libre entre el arena de listas y la eDRAM emulada
(0x080c0000..0x08300000, 2.25 MiB) le da sitio. El buffer de código de
4 MiB (`tcache_data`, 0x88ac3d00) y `psx_ram`/`psx_vram_shadow` (heap, tras
`.bss`) sí están donde deben: user RAM ejecutable, lejos de 0x8c000000.

**Etapa 1 — playgrounds headless en Allegrex. CERRADA (2026-10-12).**
En la Vita, con el runner `VITAMIPS_PAYLOAD_FROM_FILE=1` y los payloads de
`make -C vitamips payloads` (`superpsx` `e20b586`): `jit_playground`
110/110 (la misma cifra que PPSSPP; PS2 suma 25 tests de VU0 hasta 135),
`int_playground` 73/73 y `gte_playground` 1963/1963 — GTE en C 1150/1150
contra lo esperado y C vs VFPU 1150/1150 con `max_delta=0`. Ninguna
excepción MIPS ni línea de log descartada. El dynarec verde demuestra que
la publicación del code cache (`sceKernelDcacheWritebackAll` +
`sceKernelIcacheInvalidateAll`) es correcta en bare-metal; `setjmp` no
aparece en ningún camino del emulador ni de los playgrounds.

Plan original de la etapa (cierra "tests CPU SuperPSX headless" de fase 9). `jit_playground` e `int_playground` enlazan el
dynarec/intérprete reales con stubs de HW y se autovalidan — son el payload
VitaMips perfecto: sin GPU, sin audio, salida por printf al ring. Luego
`gte_playground` (compara GTE exacto vs VFPU — ejercita VFPU bajo nuestro
CRT, que ya salva estado FPU en ThreadMan; la lección del scheduler
cooperativo de gpSP aplica: prioridades 0x28/0x30 para shims). Criterio:
mismos resultados que en PPSSPP; "CPU: 0 errores", GTE dentro de tolerancia.

**Etapa 2 — en curso (2026-10-12).** La BIOS arranca en la Vita y el
emulador alcanza ~100 % tras el logo con cero rechazos GE; el hallazgo de
`display_list` se resolvió con `VITAMIPS_GE_VISIBLE` (listas y pools de
vértices en 0x080c0000..0x08200000, enlazados en KU0 para que el alias
KU1 de libpspgu sea válido). Más huecos destapados: la eDRAM emulada
debía estar abierta a usuario (SuperPSX la limpia por `|0x40000000` y el
store cuelga sin excepción), FBW 1024 no es el modo extendido sino la
superficie fuera de pantalla de 1024×512, y su ZBW por defecto (512) no
puede respaldar esa escena en GXM. Queda la pantalla negra: render-to-
texture dentro de la misma lista (ver roadmap, etapa 2).

Plan original de la etapa:

**Etapa 2 — BIOS y shell PSX con GPU por GE, 480×272.** VRAM PSX en la
eDRAM emulada, render por el servicio GE, input digital por sceCtrl, sin
audio. Vigilar `hb ge-unsupported` (TRANSFER, PMSK) y los rechazos de
`reject_draw`: cada uno es un gap medido, no un misterio visual. Criterio:
logo/shell del BIOS estable en captura, telemetría GE acotada.

**Etapa 3 — SPU por el servicio de audio.** Mantener el pacing upstream
(audio blocking como reloj) y medir; si el pacing pelea con nuestro tick
(síntoma gpSP: 42 Hz), cambiar a `sceDisplayGetVcount` como hizo gpSP.
Criterio: shell con audio, sin drops sostenidos del ring.

**Etapa 4 — ISO/CUE + memcards por MSFS.** open/read/lseek ya validados por
gpSP; CUE resuelve el BIN relativo (chdir/getcwd ya existen). Memcards
128 KiB file-backed. `superpsx.ini` desde ux0. Criterio: arrancar un juego
real desde ISO, guardar y recargar partida.

**Etapa 5 — rendimiento y validación continua.** ps1-tests (48 EXEs con
ground truth de hardware) corriendo dentro del emulador sobre la Vita vía
runner FROM_FILE + capturas; comparación de VRAM con el tooling Python
host-side existente. GTE VFPU on para juego, off para la suite exacta.
Perfilar dynarec en Allegrex@333 (PSX es un R3000A@33: el margen es el
mismo que le sobra al EE@294 de PS2).

**Etapa 6 — enhanced (después).** El backend PSP renderiza a 480×272 fijo;
nuestro target extendido FBW≥960 es el gancho natural para el "camino
barato" que el propio estado_y_plan de superpsx describe. También aquí
entrarían servicios nuevos si hicieran falta (p. ej. transfer GE nativo,
ME para MDEC). Fuera del alcance de este plan.

## Qué NO hay que hacer

- Ni shim SDL (a diferencia de gpSP), ni menú (PSP no tiene: se arranca por
  argumentos/ini), ni threads, ni rewrite del dynarec (ya es Allegrex), ni
  diseño fastmem nuevo (la LUT+SMRV upstream ES el diseño de 8.7).
- No tocar el path TLB de PS2 ni el VU0: en PSP son stubs deliberados.

## Riesgos

- `setjmp` bare-metal para excepciones mid-block: disuelto, ningún camino
  lo usa (la etapa 1 lo confirmó; `cpu.c` aborta por retorno explícito).
- El code buffer de 4 MiB convive con `.bss`+heap de 50 MiB en la ventana
  bigmem: sin guard pages, los canarios software de 8.7 siguen aplicando.
- CI de superpsx solo compila (nunca ejecuta): el primer "corre de verdad"
  del target PSP puede destapar bugs upstream que PPSSPP toleraba — por eso
  la etapa 1 va antes que el BIOS.
