# MMU y aliases de memoria en VitaMips

## Objetivo acotado

VitaMips no necesita un sistema de memoria virtual de propósito general. La
primera MMU será una tabla estática de ventanas que resuelva dos problemas
medibles:

1. reproducir la semántica de aliases cached/uncached que PSPSDK espera;
2. dejar una base segura para fastmem y code cache de un emulador PSX.

No habrá procesos, swapping ni refill bajo demanda en esta fase.

## Estado actual y causa del problema GE

SceCompat expone 8 MiB de CDRAM física en `0x08000000..0x087fffff`. VitaMips
arranca la imagen y sus datos en el alias directo cached
`0x88600000..0x887fffff`; para tráfico compartido usa KSEG1 uncached
`0xa8000000..0xa87fffff`.

PSPSDK GU transforma algunos punteros con `pointer | 0x40000000`. Con el arena
actual en `0x88040000`, la lista termina en `0xc8040000`. Esa dirección no es
un alias coherente demostrado por nuestro entorno bare-metal. Por eso
`sceGeListEnQueue` publica hoy cada palabra mediante `0xa8...`: no crea otro
buffer, pero sí reescribe toda la lista para hacerla visible.

El reverse de `ge.prx` muestra que Sony no hace esa copia en el enqueue normal:
conserva los punteros y programa la GE. Las pruebas Vita de VitaMips confirman
la diferencia de entorno:

- quitar la publicación dejó comandos/datos antiguos;
- hacer writeback sobre `0x88...` no limpió todas las líneas sucias creadas a
  través de `0xc8...`;
- el `publish_list()` original recuperó los 157 words, 111 consumidos, seis
  primitivas, 21 píxeles exactos y el SHA-256 de referencia.

La copia es por tanto un workaround de alias virtual, no parte del contrato GE.

## Arquitectura propuesta

El bootstrap permanece en KSEG0/KSEG1, que no depende de la TLB. Una ventana
de aplicación separada tendrá dos direcciones virtuales apuntando a los mismos
frames de CDRAM:

```text
vista cached de aplicación ─┐
                            ├─ mismo PFN CDRAM ─ ARM/GXM
vista uncached (bit 30) ────┘
```

La dirección concreta se fijará después de volcar la TLB heredada y revertir
el mapa Sony. El requisito contractual, más importante que elegirla pronto, es
que `cached_pointer | 0x40000000` seleccione la vista uncached sin cambiar el
offset físico. No se convertirá `0xc8...` en política permanente sólo porque el
bring-up actual haya colocado allí accidentalmente el alias de GU.

Cada descriptor del mapa contiene base virtual, base física, tamaño,
cacheabilidad y permisos. Un modelo portable valida alineación, overflow,
solapes virtuales/físicos permitidos y la relación exacta entre ambos aliases.

## Orden seguro de bring-up

1. Volcar CP0 y todas las entradas TLB con `tlbr`, sin escribirlas.
2. Confirmar el número real de entradas y preservar `Wired` y cualquier mapa
   instalado por SceCompat.
3. Convertir el vector actual, que sólo atiende IRQ, en un dispatcher de
   excepción que capture Cause/EPC/BadVAddr/EntryHi.
4. Instalar una única pareja experimental fuera del mapa heredado, con rollback
   y sample opt-in.
5. Escribir por cached, observar por uncached y ARM, y probar guard pages.
6. Mover únicamente el arena GU y retirar `publish_list()`.
7. Hacer permanente la configuración sólo tras pasar todas las regresiones.

No se limpiará la TLB completa ni se escribirá el índice cero por conveniencia.
Un fallo antes del paso 3 no es recuperable con el ISR actual.

## Qué aporta al futuro emulador PSX

- Acceso fastmem a RAM emulada sin una comprobación de rango en cada load/store
  común del DRC.
- Mirrors de RAM mediante varios virtuales hacia el mismo PFN.
- BIOS de solo lectura y MMIO deliberadamente sin mapear para detectar accesos
  lentos o erróneos.
- Guard pages alrededor de RAM y code cache para convertir corrupción en un
  fallo diagnosticable.
- Separación de vista de escritura del DRC y vista ejecutable/instrucciones,
  con invalidación explícita de I-cache.

Dirty tracking, protección dinámica para código automodificable y un handler
fastmem de fallos son extensiones posteriores. Deben justificarse con perfiles
del DRC R3000A→Allegrex; no forman parte del primer mapa estático.

## Gates de aceptación

- Tests host del mapa y de sus aliases pasan con ASan/UBSan.
- El probe read-only no altera ni una entrada TLB.
- Una pareja opt-in puede instalarse y retirarse conservando el mapa heredado.
- Cached→uncached y cached→ARM ven bytes idénticos tras la operación de caché
  definida por el contrato.
- Un acceso a guard page queda identificado como excepción general.
- GE funciona sin `publish_list()` y mantiene píxeles, SHA-256 y telemetría.
- Reiniciar el sample no depende de CDRAM o TLB residual de la ejecución previa.

## Estado de implementación

El modelo portable ya valida ventanas, guard pages, permisos, traducción y la
relación PSPSDK del bit 30 bajo ASan/UBSan. `25-mmu-probe` lee Config/Config1,
Wired y todas las entradas anunciadas por `Config1.MMUSize`; guarda y restaura
Index, EntryLo0/1, PageMask, EntryHi y el estado de interrupciones alrededor de
`tlbr`. El build inspecciona el ELF y rechaza el sample si aparece `tlbwi` o
`tlbwr`.

Todavía no existe instalador TLB. Antes hacen falta dos evidencias de hardware:
el número/forma real de las entradas heredadas y que el probe retorna sin
alterar Kermit, display ni el siguiente arranque. El primer intento de despliegue
se detuvo antes de subir o lanzar porque VitaCompanion no aceptó la orden de
parada; no se reintentó.
