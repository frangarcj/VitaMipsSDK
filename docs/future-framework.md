# Visión futura de VitaMips después del PoC

Estado: ideas de arquitectura capturadas durante la entrevista. No son alcance
del PoC actual ni compromisos de ABI.

La ejecución y el seguimiento de tareas continúan en `roadmap.md`.

## Caso de uso guía

El caso que debe orientar el crecimiento es un emulador de placas arcade
basadas en PlayStation, empezando por una plataforma próxima a PSX estándar
(probablemente Sony ZN-1).

La división deseada se parece a la arquitectura PspEmu de Sony:

```text
Allegrex bare-metal
  CPU R3000A / DRC MIPS->MIPS
  GTE
  scheduler de la máquina emulada
  DMA, timers e IRQ
  producción de comandos GPU y audio

ARM/Vita
  controles
  filesystem y carga de ROM
  servicios Vita
  traducción GPU PSX -> GXM
  salida de audio
  frontend, lifecycle y presentación
```

El objetivo no es ejecutar un firmware PSP. La instancia PspEmu pertenece por
completo a la aplicación y el payload Allegrex no tiene kernel PSP, PRX ni
scheduler de sistema.

## API futura

Una API parecida a PSPSDK facilitaría ports, pero sería compatibilidad de fuente:
las funciones se implementarían localmente o como proxies ARM, no mediante
syscalls PSP existentes.

Se contemplan dos niveles:

- capa compatible, familiar y potencialmente síncrona;
- capa nativa, basada en buffers, rings y operaciones asíncronas grandes.

Kermit debería funcionar principalmente como doorbell/control. Los datos grandes
permanecerían en CDRAM compartida con ownership explícito y doble/triple buffer.

## Memoria y ejecución

- Estado caliente y scheduler emulado permanecen locales al Allegrex.
- RAM PSX, comandos GPU, audio e input se colocan en memoria compartida cuando
  ARM necesita consumirlos.
- El runtime debe usar offsets/direcciones PSP de 32 bits, nunca punteros ARM.
- El modelo de frame preferido es pipeline N/N-1 como el de Sony, pendiente de
  validación dinámica.
- No se prevé inicialmente un runner PC ni un scheduler MIPS genérico.

## SuperPSX como núcleo futuro

`../ps2/superpsx` ya aporta:

- DRC R3000A -> MIPS con backend Allegrex;
- intérprete de referencia;
- GTE y rutas VFPU;
- scheduler PSX, DMA, timers, IRQ, SPU, MDEC, CD-ROM y SIO;
- backend PSP y tests de precisión CPU/GTE;
- licencia MIT.

La integración futura debe conservar el core y sustituir la plataforma PSP:
kernel APIs, filesystem, input, audio y GE pasarían al runtime VitaMips/ARM.
El código PSP actual ronda 364 KiB, pero su BSS supera 11 MiB debido sobre todo
a caches y buffers gráficos; habrá que externalizarlos a CDRAM y eliminar el
renderer PSP.

## Orden posterior al PoC

1. Ejecutar tests CPU headless de SuperPSX en Allegrex bare-metal.
2. Ejecutar tests GTE/VFPU.
3. Transportar el stream GPU hacia ARM/GXM.
4. Añadir input compartido y audio mediante ring.
5. Arrancar un target ZN-1 mínimo.
6. Extraer de la implementación real las partes reutilizables de un SDK.

No se debe empezar esta integración hasta cerrar una base Kermit correcta,
reproducible y documentada en VitaMips.
