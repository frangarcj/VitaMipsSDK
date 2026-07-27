# Segmentación y protección de memoria en VitaMips

## Veredicto de hardware

Allegrex no tiene una MMU/TLB programable. El probe en Vita devolvió
`Config.M=0`, por lo que CP0 no anuncia `Config1`; las fuentes técnicas de PSP
y uOFW coinciden en que las instrucciones y registros TLB no están disponibles.
VitaMips no debe ejecutar `tlbr`, `tlbwi` ni `tlbwr` ni diseñar fastmem alrededor
de page faults.

Sí existen segmentos fijos y protección gruesa de memoria:

```text
KU0 0x00000000  cached,   user/supervisor/kernel
KU1 0x40000000  uncached, user/supervisor/kernel
K0  0x80000000  cached,   kernel
K1  0xa0000000  uncached, kernel
K2  0xc0000000  cached,   supervisor/kernel
K3  0xe0000000  cached,   kernel
```

Los cuatro segmentos conservan los 29 bits físicos bajos. uOFW expresa por
ello `UUNCACHED(ptr)` como `(ptr & 0x1fffffff) | 0x40000000` y `KUNCACHED(ptr)`
como `(ptr & 0x1fffffff) | 0xa0000000`. Los registros `0xbc000000..0xbc00000c`
aplican protección por bloques y `0xbc100040` controla tamaño/apertura; no
proporcionan remapeo virtual arbitrario.

## Causa histórica y resolución de la copia GE

VitaMips colocaba el arena de listas en K0 `0x88040000`. PSPSDK GU activa su
vista uncached con `pointer | 0x40000000`, pero sobre ese puntero el resultado
era `0xc8040000`: K2 cached, no KU1 uncached. Sony normalmente entrega a GU un
puntero KU0 como `0x088...`, cuyo alias se convierte en `0x488...`.

Esto explica las pruebas anteriores:

- quitar `publish_list()` dejó datos antiguos;
- hacer writeback sobre K0 no limpió líneas creadas por el alias K2;
- reescribir por K1 recuperó los píxeles exactos;
- mover sin más el arena a `0x08040000` tampoco bastó: sin abrir su bloque ARM
  recibió palabras antiguas y cero primitivas, porque la ventana CDRAM KU0/KU1
  no está habilitada con la configuración bare-metal heredada.

La investigación no es una TLB: es la protección/apertura que Sony aplica a
las ventanas KU de CDRAM. El PRX real ya permite fijar la transición correcta:
`sysmem.elf` exporta el NID `0x83B5226D` en `0xABE0` y modifica exactamente un
nibble por bloque de 256 KiB. `kermit_power.elf` usa `F` al completar
`scePowerVolatileMemLock`, `0` en `scePowerVolatileMemUnlock`, y
`loadexec_01g.elf` vuelve a poner `C` sobre `0x88400000..0x887fffff`.

Por tanto, para VitaMips, `C` es el estado Sony ordinario que deja utilizables
K0/K1 pero no KU0/KU1; `F` es el estado Sony que expone también la ventana de
usuario.

AVISO sobre el alcance de esta conclusión (2026-07-27): todo lo anterior se
midió sobre la región BAJA (0x08000000..0x087fffff), cuyo propósito en una
PSP real es proteger el kernel frente a código de usuario. NO se ha probado
acceso KU sobre la ventana bigmem (0x08800000+), que en PSP real es RAM de
usuario y pudo no estar gated nunca; bajo Adrenaline el kernel PSP completo
hace su init de memoria y el homebrew usa esos punteros KUSEG con
normalidad. "KU imposible más allá de 8 MiB" es hoy una inferencia, no una
medición — probe pendiente en el roadmap (fase 8.7); si pasa, un relink de
`linker-bigmem.x` a base KUSEG elimina el caso especial de las listas GU. El sample transaccional usa esa transición, no valores descubiertos
por fuerza bruta. El módulo GE adquiere ahora `0x08040000..0x080bffff` con la
política Sony `F`: la aplicación entrega KU0 y PSPSDK escribe la lista
directamente por KU1 `0x48040000`. Esa ruta no ejecuta `publish_list()`. El
fallback se conserva sólo para listas fuera del arena administrada, como la
lista interna K0 que `libpspgu` envía durante `sceGuInit()`.

## Consecuencias para un emulador PSX

La ausencia de MMU elimina el fastmem basado en reservar el espacio virtual de
PSX y capturar page faults. El diseño eficiente en Allegrex debe combinar:

- RAM y mirrors mediante máscaras cuando el rango sea inequívoco;
- tabla de páginas software de primer nivel para separar RAM, BIOS y MMIO;
- fast path inline del DRC para RAM y slow path sólo para MMIO/excepciones;
- code cache en memoria física disponible con escritura, D-cache writeback e
  I-cache invalidate explícitos antes de ejecutar;
- dirty tracking/SMC por páginas software o instrumentación del DRC;
- límites y canarios software, porque no habrá guard pages virtuales reales.

La protección hardware por bloques puede ayudar a separar user/kernel o a
diagnosticar regiones grandes, pero no sustituye las páginas, permisos RW/RX ni
mirrors necesarios por un emulador. No debe convertirse en dependencia del DRC
sin medir primero el coste y la granularidad real bajo SceCompat.

## Orden seguro

1. `25-mmu-probe` registra CP0 Config y los controles de protección en solo
   lectura, y el build rechaza cualquier instrucción TLB.
2. Separar excepciones generales del ISR y capturar Cause/EPC/BadVAddr.
3. Repetir una lectura KU controlada, sin tocar protección, y clasificar el
   fallo real.
4. Revertir el código Sony que configura `0xbc000000..48` y sus consumidores.
5. Probar `C -> F -> C` sobre un único bloque con snapshot, restauración del
   dato y un guard de excepción que también ejecuta el rollback.
6. Mover el arena GU a KU0 y retirar `publish_list()` de esa ruta sólo después
   de conservar píxeles, SHA-256 y telemetría en hardware. Completado para las
   listas de aplicación; las listas K0 externas mantienen el fallback acotado.

## Gates de aceptación

- El probe confirma `Config.M=0` y no contiene instrucciones TLB.
- Se conserva un volcado de protección/apertura heredado de SceCompat.
- Los cuatro aliases se caracterizan sin depender de datos CDRAM residuales.
- Cualquier escritura de configuración tiene rollback y no entra al bootstrap
  por defecto.
- GE sin copia conserva las regresiones de texturas, Kermit, audio y filesystem.
- El roadmap PSX no promete guard pages ni page-fault fastmem inexistentes.

## Evidencia Vita 2026-07-16

`25-mmu-probe` completó sin requests Kermit ni interrupciones:

```text
status=6010ff01 cause=00000000 prid=31040125
config=00000480 M=0 badvaddr=1a01e120
protect=cccccccc/cccccccc/cccccccc/cccccccc size=f0000003
no programmable TLB PASS
```

Los 32 nibbles de protección corresponden a 32 bloques de 256 KiB, exactamente
los 8 MiB de la ventana CDRAM. El reversing posterior de Power y loadexec fijó
la transición Sony `C -> F -> C`, validada después en hardware.

El nuevo dispatcher separó y diagnosticó la misma lectura KU1 sin tocar
protección:

```text
MIPS exception: count=1 code=7 cause=0000001c
epc=88610920 badvaddr=1a01e120 status=6010ff02
```

`ExcCode=7` es DBE (Data Bus Error), no una excepción de traducción. El EPC
apunta exactamente al `lw 0x48040000`; `BadVAddr` conserva un valor antiguo y
no es significativo para DBE. El contador quedó en uno, `irq=0`, y ARM detuvo
SceCompat de inmediato: la tormenta anterior era exclusivamente el error del
vector que trataba toda excepción como IRQ.

### Evidencia de reversing Sony

- `sysmem.elf` publica `sceKernelSetDdrMemoryProtection` (`0x83B5226D`) en
  `0xABE0`; su bucle RMW de `0xAC4C..0xACA4` coincide con la forma de uOFW.
- `loadexec_01g.elf:0x2DC8..0x2DD4` llama con
  `(0x88400000, 0x00400000, 0xC)`.
- `kermit_power.elf:0xD80` y `0xEA4`, dentro de Lock/TryLock, llaman con `F`;
  `0xF84`, dentro de Unlock, llama con `0`; el cierre del módulo en `0x27B4`
  vuelve a usar `F` cuando procede.
- En todo el conjunto de 142 PRX/ELF extraídos sólo esos dos módulos importan
  el NID. Esto acota la semántica a RAM volátil/apertura, no a una MMU oculta.

`27-memory-alias-probe` implementa la siguiente validación. Guarda el word por
K1, abre sólo el bloque físico `0x08040000` de `C` a `F`, lee por KU0 y KU1 y
restaura primero el dato y después el registro completo. Una carga ensamblador
de una sola instrucción tiene una dirección de recuperación explícita: si un
alias aún genera DBE, el handler restaura ambos valores antes de `eret` y el
sample informa del fallo sin convertirlo en excepción fatal.

En Vita produjo exactamente:

```text
protect before=cccccccc open=ccccccfc after=cccccccc
seed=5e494d55 ku0=5e494d55 ku1=5e494d55
memory aliases and rollback PASS
```

## Política de regiones KU

La API `vitamips_cdram_user_region_acquire()` abre exclusivamente los bloques
de 256 KiB tocados por un rango físico y devuelve sus punteros KU0/KU1. Cada
adquisición obtiene un token de un registro de ocho slots; las referencias se
cuentan por bloque, de modo que servicios parcialmente solapados no se cierran
la memoria entre sí.

El primer propietario guarda el nibble heredado, los siguientes reutilizan el
estado `F`, y el último `release` restaura exactamente el valor guardado. Los
RMW se ejecutan con interrupciones suspendidas. El CRT llama además a
`vitamips_cdram_user_region_release_all()` después de destructores y
`module_stop` como red de seguridad; no sustituye el release normal del
servicio.

La apertura sólo cambia visibilidad de segmentos. No limpia ni publica caché:
el productor sigue teniendo que usar KU1, o ejecutar el writeback/invalidate
adecuado antes de ceder ownership. Tampoco se abren automáticamente el payload,
la pila o todo el heap.

### Evidencia Vita de ownership 2026-07-16

`28-cdram-region-lifecycle` adquirió los bloques 1-2 y después otra región
sobre el bloque 2. El registro evolucionó así:

```text
CCCCCCCC -> CCCCCFFC -> CCCCCFFC -> CCCCCFCC -> CCCCCCCC
```

El bloque solapado permaneció en `F` tras liberar al primer propietario y se
restauró a `C` sólo con el segundo. Los aliases devueltos fueron `08040000` y
`48040000`; el sample terminó `PASS` sin excepción ni tráfico Kermit.

### Regresión de servicios tras integrar KU

Los smokes de hardware del 2026-07-16 confirmaron que el gestor opt-in no
altera los servicios que permanecen en K0/K1:

- Kermit completó 398 requests y 398 respuestas, con `timeout=0`;
- display observó tres VBlank exactos (`165 -> 168`) sin tráfico Kermit;
- audio completó 64 requests, 32.768 frames y 512 bloques nativos sin errores;
- MSFS completó el round trip confinado de 16.641 bytes en 53 requests.

Los cuatro terminaron `PASS`, sin bad request ni excepción MIPS.
