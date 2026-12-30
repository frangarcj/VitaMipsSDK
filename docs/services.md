# Framework de servicios negociados

Estado: implementado, cubierto por regresiones host y validado en hardware con
el sample `39-service-echo` (`calls=8/8`, `reject=1`, PASS).

## Objetivo

Que un tercero añada un par cliente MIPS / servidor ARM sin tocar el núcleo
del runtime ni conocer los registros Kermit. El transporte físico (SRAM,
mailbox, colas de 16, tres canales de respuesta) queda descrito en
`kermit-transport.md`; este documento define la capa de servicios encima.

## Identidad y descriptor

`vitamips/service_registry.h` es el contrato compartido:

- `VitaMipsServiceId`: registro único de IDs. Solo se añade al final; nunca
  se renumera ni se reutiliza un valor. La tabla ARM rechaza duplicados por
  construcción.
- `VitaMipsServiceDescriptor` (28 bytes, layout de wire): id, versión ABI,
  capabilities, `command_base` (primer command de 16 bits del servicio en su
  modo/canal), región compartida CDRAM opcional (`shared_offset/size`),
  transporte, modo, canal y si la asignación fue dinámica.
- Versión ABI = `(major << 16) | minor`. Un proveedor es compatible si su
  major es igual al pedido y su minor es mayor o igual.

## Transports

- `RPC`: pareja request/response Kermit (la request de 0x80 bytes).
- `RING`: los datos viajan por un ring en memoria compartida y el RPC es
  solo doorbell (el patrón de la cola de audio).
- `SNAPSHOT`: bloque compartido republicado por su productor sin doorbell
  (display, input, clock). Los servicios legacy de este tipo aún no declaran
  su región en el descriptor; viven en la SRAM compartida.

## Plano de control

El servicio de control ocupa el modo 15 canal 0, command `0xE100`
(`VITAMIPS_RPC_NEGOTIATE`). Petición: `args[0]` id, `args[1]` ABI pedida,
`args[2]` capabilities requeridas, `args[3]` offset CDRAM opcional de un
descriptor que ARM rellena y publica con writeback. La respuesta de 64 bits
empaqueta status, modo, canal, transporte, `command_base` y ABI del
proveedor — lo mínimo para operar por RPC aunque el bloque no llegue.
Rechazos: servicio desconocido, ABI incompatible, capabilities ausentes o
request malformada; nunca se inventa un descriptor.

## Asignación de modos

Los servicios legacy conservan su mapa congelado y reservan sus modos:
MSFS 3, audio 5, ME 6, y el plano de control 15 (ping, extra, GE y control
lo comparten legalmente con commands distintos). Los servicios nuevos se
registran ARM-side **antes de arrancar el transporte** con
`vitamips_arm_service_table_add_dynamic`, que asigna determinísticamente el
modo libre más bajo no reservado (compartiendo el menos cargado si se
agotan) y deriva el canal de la política de routing Sony. El modo 0 nunca se
asigna: SceCompat crea su semáforo con cuenta 1 y los demás con 0, así que en
el primer arranque tras encender la consola el worker consume una request que
no existe y el índice de lectura queda desplazado. La negociación es
descubrimiento: no asigna en caliente, informa de lo asignado al arrancar.

## Serialización

El lado ARM serializa por diseño (un worker por ruta modo/canal y el
dispatcher de secuencias). En MIPS, `vitamips_kermit_request` marca el canal
ocupado mientras su respuesta está en vuelo: en un MIPS cooperativo de un
solo núcleo la única forma de observarlo ocupado es una request anidada
desde un callback, que ahora falla con `VITAMIPS_MIPS_ERR_BUSY` en vez de
interbloquearse esperando su propia respuesta.

## Plantilla: el servicio echo

`echo` es el par mínimo completo y la plantilla a copiar:

1. Protocolo común: `vitamips/echo.h` — ABI, `command_base` (0xE200),
   capabilities y la fórmula verificable.
2. Servidor ARM: `sdk/arm/src/services/echo.c` — handler puro y testeable.
3. Registro en el runner: descriptor dinámico en la tabla + handler en el
   transporte con el modo asignado.
4. Cliente MIPS: `vitamips_service_negotiate` + `vitamips_service_rpc`
   (`sdk/mips/src/service.c`), sin conocer modos ni registros.
5. Tests host: `tests/test_control.c` cubre tabla, negociación, rechazos y
   el handler.
6. Sample: `39-service-echo` negocia, verifica 8 RPCs contra la fórmula y
   exige el rechazo de un id inexistente.

Para un servicio nuevo: añadir el ID al final del enum, repetir los seis
pasos y nada más — ni el transporte ni el runtime cambian.

## Pendiente

- Declarar las regiones RING/SNAPSHOT de los servicios legacy en sus
  descriptores cuando se migren a negociación.
- El generador declarativo de clientes/servidores sigue siendo una pregunta
  abierta del roadmap; la plantilla manual es el contrato de momento.
