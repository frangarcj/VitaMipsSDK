# Transporte Kermit MIPS ↔ ARM

Estado: estructura y secuencia con confianza `HIGH`; nombres internos parcialmente inferidos.

## Alcance: Kermit no es todo SceCompat

Las colas request/response descritas aquí son sólo una familia de contratos de
SceCompat. Mando, SRAM compartida, sincronización de display, interrupciones y
lifecycle tienen exports dedicados y pueden saltarse las colas Kermit.
VitaMipsSDK debe auditar esas rutas antes de inventar un command de modo. La
política activa y la evidencia del mando están en
`VitaMipsSDK/docs/scecompat-contracts.md`.

## Capas

Kermit no ejecuta servicios de audio, ME, filesystem o GE. Transporta requests entre dos dominios:

```text
MIPS: kermit.prx
  -> SRAM compartida + mailbox IRQ
ARM kernel: krm.skprx / SceCompat
  -> cola de 16 requests por modo
ARM user: proceso PspEmu NPXS10028
  -> un worker espera un modo y ejecuta su handler
```

Esto importa para `kermit_ge.prx`: el transporte existente ya puede llevar un modo nuevo solo si el lado ARM que consume la cola puede modificarse o interceptarse. Un PRX MIPS por sí solo no puede registrar un handler ARM.

## Direcciones compartidas

| Vista MIPS | Vista ARM | Contenido |
|---:|---:|---|
| `0xBFC00000` | `0xE8100000` | SRAM compartida de 0x1000 bytes |
| `0xBFC00800` | `0xE8100800` | 7 command-source slots |
| `0xBFC00840` | `0xE8100840` | 3 response slots |
| `0xBFC008C0` | `0xE81008C0` | 16 virtual-interrupt slots |
| — | `0xE5070000` | mailbox ARM |

El SceCompat real registra siete IRQ ARM (`0x44..0x4A`) con un handler común que
calcula los slots `0x800..0x830`. Esto corrige la conjetura antigua de diez slots
desde `0x7E0`. La API pública de respuesta solo admite los canales 0..2.

## Request

`SceKermitRequest` mide exactamente 0x80 bytes:

| Offset | Tamaño | Campo |
|---:|---:|---|
| `0x00` | 4 | command ID |
| `0x04` | 4 | semaphore ID |
| `0x08` | 4 | dirección MIPS del resultado de 64 bits |
| `0x0C` | 4 | padding/estado |
| `0x10` | 0x70 | 14 argumentos de 64 bits |

En el command slot se publica separadamente `(mode << 16) | command_id` y la dirección MIPS de esta request.

## Secuencia MIPS → ARM

1. El productor MIPS espera que uno de los tres canales esté libre.
2. Limpia/inicializa una request alineada a 0x40.
3. Escribe command ID y argumentos; los punteros se preparan mediante `sceKermitMemory_driver` según dirección, tamaño y sentido.
4. Publica `mode_command` y `request_addr` en el command slot.
5. Hace `sceKernelDcacheWritebackInvalidateRange` de la request alineada y
   dispara una interrupción mailbox hacia ARM; no barre toda la D-cache.
6. El ISR ARM extrae `mode = mode_command >> 16`, encola el puntero en una cola circular de 16 elementos y señala el semáforo del modo.
7. El worker ARM llama `sceCompatWaitAndGetRequest(mode, channel)`. SceCompat invalida exactamente 0x80 bytes de request y devuelve una dirección traducida.
8. El worker procesa `request->cmd`, traduce buffers CDRAM y obtiene un resultado de 64 bits.
9. Llama `sceCompatReturnValueEx(channel, {sema_id,response_addr}, result)`.
10. SceCompat escribe el response slot, ejecuta barriers y dispara la IRQ de respuesta.
11. MIPS copia el resultado a `response_addr` y señala el semáforo de la
    request. El handler Sony solo reeleva el bit de respuesta si
    `sceKernelSignalSema` devuelve éxito. En bare-metal, un latch rearmado por
    cada request reproduce el semáforo de cuenta máxima 1: devuelve exactamente
    un acknowledgement e ignora su eco hasta la request siguiente.
12. El productor libera el canal.

La firma del paso 9 es importante y se confirmó en el wrapper exportado de
SceCompat `0x81002CA0` y su rutina interna `0x810015B4`: `r0` contiene el canal,
`r1` apunta al descriptor de 8 bytes y el resultado de 64 bits viaja separado
en `r2:r3`. Una declaración provisional de dos argumentos llegó a pasar el
ping por el contenido accidental de registros volátiles, pero dejó la mitad
alta del resultado (`0x564D4950`) en el campo `response_addr`. El SDK declara y
prueba ahora los tres argumentos y el layout exacto del descriptor.

## Colas y backpressure

- Hay 16 colas lógicas, una por modo.
- Cada cola contiene 16 punteros a request.
- Hay tres canales físicos de respuesta.
- Si una cola está llena, SceCompat conserva una request pendiente en el command slot y no acusa recibo hasta liberar espacio.
- Los locks principales usan timeout de cinco segundos.
- Los virtual interrupts ARM → MIPS usan un flag por interrupción y un spin de hasta un segundo antes de sobrescribirlo.

## Coherencia

- ARM invalida la caché sobre los 0x80 bytes de request después de sacarla de la cola.
- La traducción pública observada es aproximadamente:

```c
arm_addr = cdram_base + (mips_addr & 0x03ffffff);
```

- Los response slots viven en SRAM y se publican con `dsb` antes de tocar mailbox.
- Los buffers apuntados por `args[]` necesitan tratamiento explícito mediante los helpers KermitMemory; publicar solo la request no hace coherente su contenido.

## ME observado

`kermit_me_wrapper` usa el modo 6:

| Command | Argumentos | Uso inferido |
|---:|---:|---|
| `0xC5E` | 0 | iniciar servicio ME Vita-side |
| `0xC5F` | 4 | dispatcher ME corto |
| `0xC60` | 9 | dispatcher ME largo |

Estos commands no son los commands internos de `sceMeCore`. Por ejemplo, el command interno 389 se envía como uno de los argumentos de `0xC5F/0xC60`.

## Audio observado

`pcff_elf/kd/kermit_audio.elf` confirma el mismo ABI fuera del ME. Todas las
requests se alinean a 0x40, se limpian y se envían con modo 5. Los commands
observados incluyen `0x3DF`, `0x3E0..0x3E4`.

La request `MODE_AUDIO/0x3E4` es el precedente directo para transportar un
buffer más metadatos:

```text
sceKermitMemory_driver_AAF047AC(request, 0, buffer, count * 4, 1)
request.args[1] = count
request.args[2] = scalar2
request.args[3] = scalar3
sceKermitRequest(request, 5, 0x3E4, 4, 0, &response)
```

El helper `AAF047AC` recibe `(request, arg_index, buffer, size, direction)` y
prepara el argumento de buffer; el caller no escribe después `args[0]`. Esto
demuestra que los buffers externos no son arenas implícitas: deben declararse
como un argumento Kermit y recibir preparación de dirección/coherencia antes
del kick. VitaMips adopta el mismo patrón para su buffer de geometría.

La implementación se localizó en `kermit_lowio.elf` @ `0x5D48`. Si
`direction & 1`, llama al helper de writeback `0x5974`; después, si el índice es
menor que 14, escribe el valor de 32 bits del puntero en la mitad baja de
`args[index]`. Para CDRAM PSP `0x08000000..0x087FFFFF`, el helper de coherencia
no crea una copia auxiliar. El argumento debe usar esa dirección PSP, no el
alias MIPS kseg1 `0xA8000000..` empleado por el productor para escribir.

Validación VitaMips en hardware: `kermit-real-audio-probe-19d` completó 364/364
round-trips con `MODE_AUDIO/0x3E4`, y `kermit-audio-draw-19f` completó 336/336
transportando un buffer de geometría que el worker ARM mapeó y entregó a GXM;
ambas pruebas terminaron con `bad=0 fail=0`. Una prueba antigua con
`MODE15/cmd1` y buffer no llegó al worker, pero el
reverse del proveedor descarta que SceCompat lo rechazase por el modo o por los
argumentos: el kernel solo extrae `mode`, acepta todo `0..15` y encola un
puntero opaco. Los contratos `(mode, command)` existen entre productor y worker,
no como validaciones dentro de SceCompat.

## PoC gráfico final sobre ME

La build `kermit-me-draw-20a` deja libre el contrato de audio y reutiliza
`MODE_ME/0xC60` en el canal físico 2. Mantiene la forma real de nueve argumentos
de `kermit_me_wrapper`: el subcommand interno 2 prepara `args[2]` como buffer de
entrada y toma su tamaño de `args[3]`. El interceptor ARM de VitaMips usa
`args[4..6]` para vertex count, color y secuencia y entrega el buffer a GXM.

Validación en hardware: 299 requests MIPS, 299 responses, 299 returns ARM,
`bad=0 fail=0`. Ésta es la base congelada del PoC.

## Contrato experimental VitaMips sobre EXTRA_2

La build `kermit-extra-shared-21b` prueba un ABI propiedad de VitaMips sobre
`MODE_EXTRA_2` (15), command `0xE001` y canal físico 0. No intenta reutilizar
un preparador de buffers Sony: la request transporta escalares y un descriptor
mediante un offset relativo a la ventana CDRAM.

```text
args[0].lo = color
args[0].hi = sequence
args[1].lo = CDRAM-relative packet offset
args[1].hi = packet size (0x40)
```

El wrapper ARM de `pspemu` en `0x810064D0` demuestra que SceCompat no copia ni
reescribe `args[]`: obtiene un token, lo desplaza una posición para recuperar la
dirección, mapea esa dirección y devuelve el `uint16_t` inicial como command.
La observación experimental `0x40/0x180 -> 0x2000/0x2000` no puede atribuirse a
SceCompat: el proveedor no lee ni escribe `args[]`. Su causa sigue abierta entre
reutilización/ownership de la request, caché, solape de memoria o el worker ARM.
No debe añadirse un gate por `consumer_available`: el experimento síncrono ya
demostró que ese edge solo llega inicialmente y que esperarlo de nuevo bloquea
la segunda request.

El paquete `VitaMipsExtraDraw` comienza con magic `VXEX`, versión, tamaño y
secuencia, seguido por color y tres pares XY en fixed point 1/1024. El worker
ARM comprueba límites de la ventana, tamaño, magic, versión y secuencia antes
de entregar la geometría a GXM. De esta forma Kermit transporta la notificación
y VitaMips posee explícitamente el contrato de memoria; ningún argumento es un
puntero MIPS o una dirección física que SceCompat pueda reinterpretar.

Estado: implementado y compilado. Falta validación en hardware; el servidor
FTP de la Vita dejó de completar el saludo durante el primer intento de subida.

### Reverse del receptor Vita

`pspemu_eboot.elf` concentra todas las llamadas a los imports en dos wrappers:

- `0x810064D0`: recibe `(mode, &request)`, selecciona canal 1 únicamente para
  modo 5, canal 2 únicamente para modo 6 y canal 0 para el resto; llama
  `sceCompatWaitAndGetRequest`, convierte el token a dirección con `token << 1`,
  mapea CDRAM/LPDDR/SRAM, guarda el puntero y devuelve `request->command` como
  `uint16_t`.
- `0x81006560`: selecciona el canal con la misma regla, espera la interrupción
  y entrega el `uint64_t` mediante `sceCompatReturnValueEx`.

Los callsites de `0x810064D0` confirman workers para modos 3–13. Los modos 14 y
15 no tienen caller ni dispatcher Sony en este ejecutable. EXTRA conserva el
transporte común por canal 0, pero su semántica solo puede existir si otra
aplicación aporta productor y consumidor.

El wrapper no inspecciona argc ni transforma ningún argumento. El proveedor
SceCompat tampoco lo hace: invalida los `0x80` bytes de la request y transporta
su puntero. En el PoC síncrono, la llegada del valor de respuesta
(`channel+7`) es la serialización que permite reutilizar el objeto; el edge
observado en `channel+4` no se repone por request.

## Estado del receptor

Las copias instaladas de `NPXS10028/eboot.bin` y `os0/kd/krm.skprx` conservan segmentos cifrados (`segment_info.encryption == 1`). El extractor plaintext debe rechazarlas; un dump válido mediante FAGDec o una ruta equivalente es necesario para decompilar los handlers `0xC5E..0xC60`.

Este bloqueo inicial se resolvió posteriormente con un ELF ARM válido; véase
`research/arm_me_dispatch.md`. El worker `0xC60` implementa HLE en ARM y deriva
commands concretos hacia servicios Vita cuando corresponde.

## Revalidación del receptor en firmware 3.60 (2026-07-13)

Se extrajo y descifró directamente `os0:kd/bootimage.skprx` de la Vita de
pruebas y, de éste, `compat.elf` (SHA-256 del bootimage:
`2124efa2c7abe67e4d28218be6fffd63ce643447e90c8ec87598e643b8353d2f`). El
receptor real confirma el modelo anterior:

- El ISR `compat.elf+0xC8` atiende las IRQ ARM `0x44..0x4A`, usa el slot de
  SRAM `0x800 + (irq-0x44)*8`, extrae `slot.command >> 16` y acepta cualquier
  modo `0..15`.
- Cada modo tiene su propio semáforo y ring de 16 entradas. La rutina interna
  `compat.elf+0x1068`, usada por `sceCompatWaitAndGetRequest`, valida
  `mode <= 15` y `channel <= 2`, desencola el puntero e invalida exactamente
  `0x80` bytes.
- La inicialización registra y habilita los siete handlers y crea los 16
  semáforos. Esta parte no depende de los dispatchers de `pspemu_eboot`.

Una sonda ARM dejó simultáneamente un waiter en cada modo `0..15` mientras el
payload emitía por el canal 0. Ningún waiter despertó. El handshake de ready sí
completó (`BD000000: 0xB -> 0xF`) y el payload alcanzó la escritura de
`BC300050`, pero no hubo respuesta ni entrada en el ISR MIPS. Además, un build
aislado del commit SDK `586fc3c`, anterior a MSFS, reprodujo el mismo fallo.
Por tanto, la regresión no está en el contrato EXTRA/MSFS ni en el dispatcher
por rutas: está antes del encolado por modo, en el slot/flanco MIPS->ARM o en la
entrega de la IRQ `0x44`.

La siguiente sonda copia desde MIPS el command slot real y los valores
intermedios del clear/set de `BC300050` al bloque diagnóstico CDRAM. No debe
inferirse el slot leyendo `cdram+0x800`: el command slot pertenece a la SRAM
compartida `0xBFC00800`, no a CDRAM. `sceCompatReadShared32` tampoco permite un
offset SRAM arbitrario; sus locations públicas son enumeradas, por lo que
`0x200/0x201` devuelve `0x80020005`.

### Regresión mínima aislada (2026-07-14)

`samples/09-kermit-basic` elimina del experimento EXTRA, MSFS, geometría y
dispatch semántico: publica un ping constante `0xE000` por el routing Sony de
modo 5/canal 1 y espera un valor constante. La sonda confirmó simultáneamente:

- el worker ARM ya está bloqueado en `sceCompatWaitAndGetRequest(5, 1)` antes
  de liberar al productor;
- el command slot contiene `0005e000/a8000200`;
- el handshake de bus pasa de `BD000000=0xB` a `0xF`;
- se ejecuta el clear/readback/set/readback de `BC300050` copiado del
  `kermit.elf` real;
- ninguna request llega al worker y no aparece IRQ de respuesta.

También se revirtió `sceKernelEnableIntr(31)`: `interruptman` conserva la
tabla de interrupciones ya habilitadas y fuerza `0x2000000f | bit31` sobre
`BC300008`. No es correcto sustituir el registro global por el mínimo
`0xa000000f`; VitaMips hace RMW para reproducir esa semántica. La prueba del
sample sigue fallando tras esta corrección, por lo que la interrupción 31 MIPS
no es la causa de la falta de IRQ `0x44` en ARM.

Como control independiente, `06-display-vblank` pasa en la misma sesión
(`delta=3 PASS`) y presenta `pspDebug` en la Vita. PCBC, CDRAM compartida,
clock/VBlank ARM->MIPS y display permanecen sanos; el bloqueo queda limitado a
la puerta MIPS->ARM de Kermit.

### Sonda de flanco y finalización (2026-07-14)

Una generación posterior en modo 15/canal 0 confirmó el transporte físico
completo: ARM desencoló y ejecutó 17/17 requests, mientras MIPS recibió las IRQ
de respuesta `0x80`. La traza tomada dentro del productor registró el slot
`000FE000/A8000100`, el handshake `BD000000: 0xB -> 0xF` y el readback de
`BC300050: 0 -> 0 -> 0x10`.

El fallo estaba entonces en el cliente bare-metal. Reelevar siempre `0x80`
produjo tres IRQ por request, pero el handler Sony de `kermit.elf+0xF0` solo lo
hace si `sceKernelSignalSema` tiene éxito. VitaMips no posee ese semáforo PSP:
usa un latch para generar un solo acknowledgement por request e ignorar el eco
posterior. El campo leído como `response_addr` en la
sonda contenía `0x564D4950`, parte del valor de respuesta, por lo que tampoco se
desreferencia como puntero. El runtime conserva su propio destino y publica la
finalización con un contador CDRAM uncached.

La corrección se probó de nuevo después de reiniciar la Vita y reprodujo el
mismo fallo anterior a la entrega: se solicitó el bit `0x10`, el readback de
`BC300050` fue `0x2000` y no hubo request ARM ni IRQ MIPS. Por tanto no era un
estado residual de SceCompat. La diferencia conocida frente a la generación
que entregó 17/17 requests es que GCC había insertado en línea la secuencia de flanco
dentro del productor. Se mantiene como una llamada no inline, igual que la
frontera que presenta `kermit.elf`, para comprobar de forma aislada ese orden
MMIO antes de cambiar el ABI de slots o la finalización.

La prueba aislada pasó en la Vita tras el reinicio: el readback fue
`0 -> 0 -> 0x10`, ARM procesó la request, MIPS recibió la respuesta y el sample
imprimió `Kermit ping PASS` con cero timeouts. Esto conserva como explicación
operativa la frontera/temporización de llamada que usa Sony; no demuestra que
una llamada C sea por sí misma un requisito del registro. Para evitar volver a
perder la generación comprobada, `09-kermit-basic` inspecciona el ELF enlazado
y falla el build si `vitamips_kermit_request` deja de llamar a
`raise_compat_interrupt` o desaparece la suspensión/restauración `mfic/mtic`.

El smoke test se endureció después a ocho respuestas. La segunda request se
quedaba en la fase anterior al mailbox dentro del `ClearDcache` global heredado
del PoC. El productor Sony llama en cambio al import
`sceKernelDcacheWritebackInvalidateRange` (`kermit.elf+0x4FC`) con la request y
su tamaño alineado. El runtime reproduce el caso normal de esa rutina desde
`sysmem/start.S`: líneas de 64 bytes mediante `cache 0x1B` y `sync` final.

La aceptación en Vita completó 398 vueltas en nueve segundos:
`req=398`, `heartbeat=398`, `wk_requests=398`, `seen=398`, cero fallos y cero
timeouts. Las 796 entradas del ISR son exactamente dos por vuelta: la respuesta
y el eco del ACK, que el latch ya desarmado ignora. El último `pending=0x80` es
ese eco observado antes del teardown, no una request bloqueada. El descriptor
de retorno conservó además la dirección MIPS válida `0x887FFF80`.
