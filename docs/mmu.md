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

## Causa de la copia GE

VitaMips coloca actualmente el arena de listas en K0 `0x88040000`. PSPSDK GU
activa su vista uncached con `pointer | 0x40000000`, pero sobre ese puntero el
resultado es `0xc8040000`: K2 cached, no KU1 uncached. Sony normalmente entrega
a GU un puntero KU0 como `0x088...`, cuyo alias se convierte en `0x488...`.

Esto explica las pruebas anteriores:

- quitar `publish_list()` dejó datos antiguos;
- hacer writeback sobre K0 no limpió líneas creadas por el alias K2;
- reescribir por K1 recuperó los píxeles exactos;
- mover sin más el arena a `0x08040000` tampoco bastó en VitaMips: ARM recibió
  212 palabras antiguas y cero primitivas, por lo que la ventana CDRAM KU0/KU1
  no está habilitada con la configuración bare-metal heredada.

La próxima investigación no es una TLB: es revertir la protección/apertura que
Sony aplica a las ventanas KU de CDRAM y sondear sus aliases sin alterar los
registros. `publish_list()` se conserva hasta demostrar esa ruta.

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
3. Sólo entonces repetir una lectura KU controlada, sin tocar protección.
4. Revertir el código Sony que configura `0xbc000000..48` y la apertura CDRAM.
5. Sólo si se entiende cada bit, probar una modificación opt-in con snapshot y
   rollback completo.
6. Mover el arena GU a KU0 y retirar `publish_list()` únicamente si la regresión
   de framebuffer conserva píxeles, SHA-256 y telemetría.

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
los 8 MiB de la ventana CDRAM. Falta revertir qué permisos codifica `C` para
KU0/KU1 bajo SceCompat; no se deducirá cambiándolo a prueba y error.

Un segundo sample guardó correctamente la línea por K1, pero la primera lectura
KU1 de `0x48040000` disparó una excepción que el vector actual confundió con
IRQ (`stage=40`, contador superior a diez millones). No se escribió ningún
registro de protección. El sample se retiró para impedir despliegues
accidentales y no se repetirá hasta disponer de telemetría de excepción general.
