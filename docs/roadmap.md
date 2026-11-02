# Plan vivo de VitaMips SDK

Estado: hoja de ruta activa, revisada el 2026-07-26. Marcar aquí cada tarea al
completarla y registrar la evidencia (test offline, build o prueba en Vita). La
visión de arquitectura está en `future-framework.md`; los límites del entorno
están en `baremetal-boundary.md`.

## Objetivo

Construir un SDK bilateral para ejecutar aplicaciones MIPS bare-metal en el
Allegrex de Vita y descargar servicios en ARM mediante SceCompat/Kermit.

La experiencia MIPS debe parecerse a PSPSDK siempre que sea razonable:

```c
#include <pspctrl.h>
#include <pspaudio.h>
#include <pspiofilemgr.h>
```

Los headers y tipos pueden proceder de PSPSDK, pero las implementaciones serán
locales o proxies de servicios ARM. No se enlazarán stubs de syscalls del kernel
PSP.

## Ruta crítica actual hacia POPS/PSX en alta resolución

1. Construir la base de ejecución PSX: mapa fastmem software, publicación
   segura del code cache, tests CPU/GTE headless y DRC R3000A→Allegrex
   (fases 8.7 y 9).
2. Completar sólo el GE que exijan cargas reales: clipping homogéneo,
   normales/pesos/iluminación, coherencia alpha/stencil, fog y los casos de
   textura/LOD aún rechazados (fases 8.3–8.5).
3. Conectar el frontend GPU del emulador al renderer GE/GXM aprovechando la
   extensión explícita 960x544 ya implementada, sin cambiar el contrato PSP
   de 480x272.
4. Integrar input, audio SPU, filesystem/ROM y medir el pipeline N/N-1 antes
   del primer arranque ZN-1 (fase 9).
5. [Cerrado] Robustez de suspend/resume y teardown bajo trabajo en vuelo:
   ownership por request Kermit, drain por canal, barrera PowerLock,
   restauración de regiones CDRAM y timeouts dependency-safe. Los ciclos
   repetidos con gpSP, GE, audio y MSFS activos pasaron en hardware; se conserva
   como gate de regresión cuando cambie lifecycle, no como trabajo pendiente.

La reproducción completa de contratos Sony de controller/display y las
ampliaciones generales de ThreadMan quedan como compatibilidad bajo demanda:
no bloquean por sí solas el primer camino POPS.

## Corte de estado — 2026-07-26 (base `0ea3f9d` + robustez local)

La revisión de los 26 commits desde `2f6d01f` confirma un avance sólido de
robustez y rendimiento, pero no cierra todavía el GE ni el lifecycle:

- [x] Cada canal Kermit conserva un snapshot inmutable de su request y puede
      drenarse sin que una request asíncrona de GE, audio o MSFS reutilice el
      almacenamiento de otra.
- [x] El backend GE usa arenas de vértices rotatorias protegidas por fences,
      divide primitivas grandes y publica métricas de high-water/stalls.
- [x] GXM tiene rollback por etapas, rollback de present fallido, scanout sin
      bloqueo y load/store forzado de depth/stencil entre spans.
- [x] La caché transformada respeta generaciones `TFLUSH` y puede revalidar
      por contenido una entrada de una generación anterior sin repetir la
      transformación.
- [x] La caché persistente de shaders valida versión, fuente, ABI y checksum;
      un arranque caliente evita recompilar los programas fijos.
- [x] `ZBP`/`ZBW` ya se decodifican y se exponen en telemetría. Esto sólo
      prepara el contrato: el render target de profundidad PSP sigue abierto.
- [x] El suspend en vuelo añade gate MIPS de PowerLock, drain de canales,
      worker de power dedicado y reactivación de regiones CDRAM tras resume.
- [x] Hacer dependency-safe los timeouts de suspend/transporte: el unwind
      reintenta tras cerrar productores y nunca destruye servicios/GXM si un
      worker que aún puede tocarlos no ha confirmado su salida.
- [x] Fijar el transporte como process-lifetime: cualquier segundo start se
      rechaza antes de sobrescribir UIDs/slots, incluso si el primer intento
      falló o sus rutas terminaron después.
- [x] Restablecer region clip y viewport de superficie completa al entrar en
      el quad de scanout, además de fijar depth/stencil/cull; una lista ya no
      puede recortar el present posterior mediante estado raster heredado.
- [x] Corregir la telemetría del runner interactivo tras la prueba gpSP:
      mide los presents del scanout real (59.3--59.9 fps en Vita), expone sus
      skips, registra cada resultado normal 0/1/2 una sola vez para no inundar
      CatLog y etiqueta el motivo de parada (`timeout`, chord, exit, excepción
      o retorno del host).
- [x] Añadir una máscara/telemetría de estado GE no soportado y rechazar el
      draw si afecta al resultado, en vez de ignorar silenciosamente opcodes
      desconocidos. El brazo `default:` del decodificador registra cada
      opcode no implementado (bitset de 256 + contador de palabras + contador
      de draws saltados BEZIER/SPLINE/TRANSFER_START; NOP y TEXSYNC quedan
      excluidos como no-ops reales) y mantiene taints vivos para el
      subconjunto cuyo argumento actual hace imposible un resultado correcto
      (ORIGIN pegajoso; color test/logic op/reverse normal/pixel masks
      siguen su bit de enable, como estado PSP persistente). El backend
      rechaza draws mientras haya taint (`reject_draw`, log acotado) y el
      heartbeat del runner emite `hb ge-unsupported: words/draws/flags/mask`
      solo cuando hay algo registrado. Cubierto en `test_ge` (host,
      ASan/UBSan); pendiente solo de observarlo en la próxima sesión de
      hardware.
- [x] Gate de Vita: secuencias suspend/resume durante gpSP con GE, audio y
      MSFS activos, seguidas de salida ordenada. Evidencia: tras el fix de
      raíz `8fb57ab` (quiesce Kermit lado MIPS + re-arm de protección CDRAM
      en cold resume, causa del BSOD al despertar),
      `vita-gpsp-interactive.log` (2026-07-26 19:01) registra dos secuencias
      completas de suspend/ack/resume durante gpSP con cero `wk_bad` y sin
      timeouts; validación confirmada 2026-07-27.
  - [x] Primer ciclo real durante gpSP (2026-07-26): suspend y resume
        completados, el payload siguió sin excepción y recuperó 59/60 tras
        un bajón transitorio coincidente con los eventos AppMgr.

## Decisiones fijadas

- [x] Allegrex ejecuta bare-metal; no existe kernel PSP ni loader de PRX.
- [x] SceCompat ofrece 16 colas de modo equivalentes y 3 canales de respuesta.
- [x] En VitaMips standalone se pueden usar los 16 modos.
- [x] VitaMips decide el routing de las 16 colas, pero primero reutiliza los
      contratos especializados de SceCompat que estén identificados.
- [x] Solo se crea un contrato VitaMips cuando no exista uno Sony adecuado o
      una ruta nativa diferente tenga una ventaja explícita.
- [x] Datos grandes mediante el contrato Sony aplicable o, en su ausencia,
      CDRAM compartida con Kermit como control/doorbell.
- [x] API nativa rápida más una capa de compatibilidad fuente PSPSDK.
- [x] Tests offline obligatorios antes de pruebas en hardware.
- [x] Los samples deterministas de hardware hacen fallar `deploy.sh` si falta
      su marcador funcional, no solo si falta el log de arranque.
- [x] Caso guía: emulador de arcade basado en PSX, empezando cerca de ZN-1.

## Fase 2.5 — Arquitectura antes de compatibilidad PSPSDK

- [x] Eliminar dependencias de build hacia el repositorio PoC `VitaMips`.
- [x] Integrar runner Vita, payload packager, PCBC, SDK, tests y samples bajo
      `VitaMipsSDK`.
- [x] Separar lifecycle SceCompat en `sdk/arm/vita/platform`.
- [x] Dedicar un worker a cada ruta `(mode, channel)` porque la espera de Sony
      bloquea por modo; el productor MIPS síncrono serializa el canal físico.
- [x] Crear registro extensible por `(mode, channel, command)`.
- [x] Mantener deduplicación por ruta sólo para RPC VitaMips con secuencia;
      nunca deduplicar contratos Sony por inferencia.
- [x] Extraer clock, log y display como servicios con backends inyectados.
- [x] Reducir el runner ARM a composition root y loop de aplicación.
- [x] Importar tests de protocolo para que la suite sea autocontenida.
- [x] Documentar ownership y dirección de dependencias.
- [x] Añadir HAL y sample de inspección read-only de los cuatro system timers.
- [x] Ejecutar `03-timer-probe` en Vita: los cuatro quedan estáticos en cero,
      con control cero, base `0x3fffff` y prescalers `-1/-1`; prueba read-only.
- [x] Discutir y fijar el papel de Newlib ARM frente a Newlib MIPS.

La decisión Newlib necesaria para continuar está cerrada: heaps y estado libc
independientes, con servicios explícitos para operaciones de plataforma. Véase
`docs/newlib-boundary.md`.

## Auditoría transversal de SceCompat

Esta auditoría precede al diseño de cada servicio. El inventario y la regla de
selección viven en `docs/scecompat-contracts.md`.

- [x] Inventariar exports públicos de SceCompat por subsistema.
- [x] Separar transporte Kermit de contratos especializados SceCompat.
- [x] Controller: localizar productor ARM, `WriteSharedCtrl`, mailbox MIPS y
      palabra de commit.
- [ ] Controller: resolver NID `0x9EF7501D` y `0xBFC00188` sin bloquear el
      subset actual.
- [ ] Controller: reproducir ring Sony de 64 muestras y wakeups/event flags.
- [x] Display: localizar `FrameBufferInit`, `LCDCSync`, `SetDisplayConfig`,
      `GetPrimaryHead` y el consumidor `kermit_display`.
- [x] Display bring-up: implementar un límite adaptado con framebuffer PSP y
      VBlank real, declarando que todavía no equivale al contrato Sony.
- [x] Revalidar en Vita `06-display-vblank` sin RPC: `pspDebug` visible y
      `vblank before=157 after=160 delta=3 PASS` (2026-07-14).
- [ ] Display Sony: completar argumentos, shared state, eventos y buffering de
      `FrameBufferInit`, `LCDCSync` y `kermit_display`.
- [ ] Interrupts: catalogar códigos de `Interrupt`/`WaitIntr` y ownership.
- [ ] Shared32: catalogar locations conocidas y sus efectos laterales.
- [x] Power/peripherals y suspend: fijar semántica y lifecycle.
  - [x] Máquina de estados portable de lifecycle (RUNNING/QUIESCING/
        SUSPENDED/RESUMING), época de commit y regresiones host. No conserva
        un falso acumulador de sueño: la monotónica usa process-time y se
        congela con SceCompat. Ver `docs/suspend-resume.md`.
  - [x] Handshake `SetSuspendSema(prepare, prepared)` en hilo dedicado,
        status 1 transitorio y quiesce de la display queue antes del ACK,
        siguiendo el hilo `ScePspemuPrepareSuspend` desensamblado.
  - [x] Ruta ARM de resume reproducida sin heurística: el runner drena la cola
        AppMgr real; `0x10000001`/`ON_RESUME (0x10000003)` más status 1
        conducen `sceCompatSuspendResume(1)` y el commit del epoch.
  - [x] Monotónica ARM→MIPS basada en process-time, como ScePspemu, y misma
        base para todos los timestamps compartidos; los timers no saltan.
  - [x] Lado MIPS: accesores de época y notificación de power cooperativa
        (`RESUME_COMPLETE`) para código de aplicación.
  - [x] Ruta cold-resume MIPS portada de pcff/sysmem: descriptor firmado por
        ciclo, imagen BFC, contexto Allegrex completo de 1024 bytes y retorno
        no local desde el callback frío. VIRQ10 sólo despierta al worker; el
        contexto se guarda desde `vitamips_mips_power_poll`, como el thread
        Sony y no desde el dispatcher IRQ.
  - [x] Tres cold resumes consecutivos del sample 40 verificados en la misma
        sesión: `epoch=3`, `irq=3`; en el veredicto de `epoch=2`,
        `resumes=2`, flags `0x40000`, PASS, marcador e input vivos. Además del
        worker fuera de VIRQ, `SuspendIntc/ResumeIntc` conservan
        `BC300008/018/028` y rearman `PSP_MECODEC_INT` en cada ciclo.
  - [x] Reverse del cierre real: AppMgr `0x20000001` hace retornar
        `ScePspemuMain`; un hilo dedicado ejecuta drain, `sceCompatStop`,
        `sceCompatUninit` y `sceAppMgrExitToLiveboardForGameApp`. Stop baja el
        clock Compat y limpia el provider; Uninit libera el GUID del proceso.
  - [x] Reverse del menú especial del botón PS: SceShellUtil entrega el evento
        impose 1 al callback de ScePspemu y éste abre el CommonDialog privado
        de `SceCompatDialogPlugin`. `button_close_psp_menu` sólo termina ese
        diálogo; no solicita la salida de la aplicación ni llama a SceCompat.
  - [x] Propagar la petición AppMgr de cierre sin descartarla: `poll_power`
        marca `exit_requested` en vez de descartar `0x20000001`, el runner
        rompe el bucle principal al verlo, y el teardown ahora une los hilos
        de transporte (`transport_join`) antes de `sceCompatStop`, en vez de
        parar Compat mientras un worker sigue en
        `sceCompatWaitAndGetRequest`/`sceCompatReturnValueEx`. Al final llama
        `sceAppMgrExitToLiveboardForGameApp` sólo si el cierre vino de esa
        petición real, no de START/timeout.
  - [x] Validado en Vita (2026-07-19) con `40-suspend-resume`: cerrar por
        `kill` remoto de VitaCompanion y por el gesto real de Shell/LiveArea
        dan el mismo resultado — sólo se dispara el semáforo de suspend
        existente (`suspend ack: status=2`), nunca `exit_requested`. El
        proceso muere fuera del bucle principal en ambos casos (nunca
        aparece `runner stopping`). Hipótesis: `0x20000001` sólo lo encola
        AppMgr para el título privilegiado real de ScePspemu, no para un VPK
        homebrew genérico; ver research/pspemu_shutdown_flow.md. Reordenar
        más `poll_power` sin evidencia nueva no tiene sentido.
  - [x] Investigado vía código fuente de Adrenaline (2026-07-19, no aplica a
        VitaMipsSDK): confirma la hipótesis de categoría/identidad y añade el
        matiz — Adrenaline no resuelve esto, lo evita. Se instala bajo el
        titleid reservado real de Sony `PSPEMUCFW`
        (`adrenaline_compat.h:31`, `bubble/CMakeLists.txt`), fuerza el tipo
        de bubble de LSDB de `1` ("normal") a `2` ("pspemu") parcheando
        `sceLsdbGetType` en el Shell (`vsh/main.c`), y además bloquea el
        botón PS/Home durante la emulación
        (`sceShellUtilLock(..., SCE_PS_BTN_2)`) para que el usuario nunca
        pueda invocar el gesto de Shell que dispara `0x20000001`; su "salida"
        llama directamente a `ScePspemuErrorExit` del binario real de Sony.
        No reimplementa el protocolo AppMgr en ningún sitio (grep completo:
        cero resultados). Ver research/pspemu_shutdown_flow.md. Conclusión
        para VitaMipsSDK: no hay receta de homebrew para este trato
        cooperativo sin ocupar/suplantar el titleid de sistema reservado
        más un parche de kernel al tipo LSDB — fuera de alcance mientras se
        use un titleid homebrew normal. `exit_requested` queda implementado
        y correcto para si algún día cambia el empaquetado, pero no se
        espera que se dispare; el cierre seguirá siendo un kill directo del
        kernel como se observó en hardware.
  - [x] Extender el quiesce previo al ACK al tráfico Kermit en vuelo y rearmar
        la protección CDRAM al volver. El gate con gpSP cubre simultáneamente
        transporte, GE, audio y MSFS; no hizo falta reinicializar GXM/display.
  - [x] Ciclos repetidos de hardware y recovery durante carga real de gpSP con
        requests, listas GE y audio activos, sin `wk_bad` ni timeouts
        (validación confirmada 2026-07-27).
- [ ] Audio, filesystem y cualquier servicio nuevo: completar su fila de
      auditoría antes de diseñar ABI propio.

## Fase 5 — MSFS y límite Newlib

- [x] Revertir ambos extremos de `kermit_msfs` y fijar modo 3, canal 0 y
      comandos `C5D..C6F`.
- [x] Implementar el core ARM testeable para `open/close/read/write/lseek`.
- [x] Confinar rutas `ms0:` y rechazar prefijos Vita, `..`, `.` y backslashes.
- [x] Añadir una política ARM `TRUSTED_NATIVE` opt-in para aplicaciones que
      necesiten rutas Vita absolutas; `ms0:` conserva su raíz y el traversal
      continúa prohibido. La variante avisa al arrancar y no elude permisos del
      kernel Vita.
- [x] Añadir backend Vita con handles opacos y raíz
      `ux0:data/VitaMips/ms0`.
- [x] Añadir cliente MIPS compartido y conectar Newlib.
- [x] Añadir sample `08-msfs` de round-trip mediante API libc normal.
- [x] Build offline y tests ASan/UBSan.
- [x] Añadir `mkdir/rmdir/rename/remove` de extremo a extremo con los comandos
      Sony `C61/C66/C68/C6C` y símbolos declarados por PSPSDK.
- [x] Añadir `getstat C69` con ABI wire `0x58`, `sceIoGetstat` y `stat()` de
      Newlib; modo y tamaño verificados en Vita.
- [x] Añadir `dopen/dread/dclose C5F/C65/C64` con dirent wire `0x160`, handles
      tipados y neutralización del puntero privado ARM.
- [x] Añadir `chstat C5D` y `chdir C6D`; el cwd vive en MIPS, ARM valida el
      destino y todas las rutas relativas se califican antes de cruzar Kermit.
- [x] Recuperar y admitir explícitamente `devctl 0x02425818` (capacidad con
      salida normalizada de 20 bytes) e `ioctl 0x02415050`. Los demás comandos
      se rechazan: no existe un passthrough genérico que amplíe autoridad.
- [x] Integrar `init C63` perezoso y `exit C6E` en el lifecycle del módulo con
      el argumento de dispositivo de 12 bytes; ARM bloquea operaciones fuera
      de lifecycle y cierra los handles restantes al salir.
- [x] Implementar `_fstat` mediante el registro MIPS handle→ruta y `C69`, con
      actualización tras rename, y traducir resultados negativos y errores
      PSP `0x800100xx` al `errno` de Newlib.
- [x] Exponer la familia async sin callbacks como adaptación de finalización
      inmediata. Concurrencia real, prioridades y callbacks esperan a un
      scheduler MIPS.
- [x] Añadir `sceIoOpen/Close/Read/Write/Lseek` con los tipos y declaraciones
      de PSPSDK sobre el mismo cliente, sin enlazar stubs de syscalls PSP.
- [x] Validar `08-msfs` en Vita: el contenido vuelve intacto y el sample emite
      `[MIPS] MSFS round trip PASS`. El primer intento demostró que el buffer de
      pila MIPS conservaba datos cacheados; el cliente usa ahora un bounce de
      CDRAM alineado y su alias KSEG1 uncached, sin invalidar líneas parciales
      pertenecientes a la pila activa. La regresión ampliada escribe y lee
      16.641 bytes en dos chunks, mezcla Newlib con `sceIo*` y completa 9/9
      requests sin timeout. En trusted usa una ruta nativa fuera de la raíz
      `ms0` virtual. La regresión stdio/path/stat/directorio completa 41/41
      requests, sin bad ni timeout, y limpia archivo y directorio al terminar.
      La regresión final añade `chstat` y dos cambios de cwd, usa rutas relativas
      para stdio y `sceIo*`, y completa 44/44 requests sin bad ni timeout. La
      ampliación de lifecycle, `_fstat`, capacidad, ioctl allowlisted y async
      inmediato completó 52/52 requests. La regresión definitiva añadió la
      traducción integrada de un `stat` inexistente a `ENOENT` y completó 53/53
      requests; `C6E` fue el último comando y no hubo bad ni timeout.
- [x] Añadir `09-kermit-basic`: ping constante y marcador PASS utilizable como
      test de humo, sin depender de EXTRA, MSFS ni GXM. Tras corregir la
      evidencia histórica, el bring-up usa primero el camino realmente probado
      por el PoC: `EXTRA_2`/modo 15, canal 0 y slot `0xA8000100`.
- [x] Hacer pasar `09-kermit-basic` en Vita. La prueba anterior en modo 5/canal
      1 dejó `0005e000/a8000200` en el slot sin despertar el waiter; queda como
      futura regresión del canal AUDIO, no como baseline inicial. La sonda del
      modo 15/canal 0 llegó después a procesar 17/17 requests en ARM y recibió
      17 IRQ de respuesta MIPS, demostrando ambas direcciones físicas. El fallo
      restante estaba en la finalización bare-metal: el código reelevaba la IRQ
      sin semáforo y esperaba una bandera `.bss` cacheada. `93e7306` usa ahora
      el destino local conocido y un contador CDRAM uncached. Una validación
      después de reiniciar reprodujo el fallo anterior a la entrega: se pidió
      el bit `0x10`, `BC300050` devolvió `0x2000` y ARM no recibió la request.
      Por tanto no era estado residual. Al impedir que GCC insertase el flanco
      en línea y recuperar la frontera de llamada de Sony, la prueba pasó en
      hardware: `raise=0/0/0x10`, una request y una respuesta, `timeout=0` y
      `[MIPS] Kermit ping PASS`. El build de este sample verifica además esa
      forma en el ELF enlazado antes de permitir el despliegue. El gate se
      actualizó el 2026-07-26 tras el split async: el `jal` vive ahora en
      `vitamips_kermit_request_begin`, mientras `mfic`/`mtic` permanecen en
      `raise_compat_interrupt`; el payload-only vuelve a compilar y validar.
      El PASS se endurece a ocho round-trips: el primer ABI ARM corregido dejó
      `response_addr=0x887fff80`, pero sin devolver el ACK de respuesta el slot
      no avanzaba a la segunda request. Un latch por canal reproduce ahora el
      éxito único del semáforo Sony sin convertir el eco en otro ACK. Tras
      sustituir el `ClearDcache` global por el flush de rango que hace Sony, la
      aceptación completó 398/398 requests, respuestas y heartbeats en nueve
      segundos, sin fallo ni timeout; el smoke test de ocho vueltas pasa.
- [x] Separar la dirección del sample upstream en `10-upstream-interrupt`:
      ARM llama `sceCompatInterrupt(1)` después de instalar el handler MIPS.
- [x] Validar `10-upstream-interrupt` tras un ciclo limpio: el export devolvió
      0, MIPS imprimió `upstream interrupt PASS`, entró una vez al ISR y observó
      `pending=0x00020000`. ARM→MIPS y el vector Allegrex quedan cubiertos por
      un gate separado del round-trip `09`.

## Estado heredado del PoC

Corrección de evidencia (2026-07-14): `VitaMips/vita-debug.log`, que muestra
el round-trip estable, tiene fecha 2026-07-12 23:42. Los commits de extracción
`VitaMipsSDK/7ec16ae` y `VitaMips/a5ba0d3` son del 2026-07-13 18:50. Por tanto,
ese log demuestra el PoC monolítico no versionado, pero **no** demuestra que la
primera versión extraída al SDK funcionase. La reconstrucción exacta de
`a5ba0d3 + e24f759` compila y pasa 103192 checks offline, pero en hardware falla
igual que `09`: publica requests sin despertar `sceCompatWaitAndGetRequest`.

- [x] Arranque PCBC del payload en `0x88600000`.
- [x] Vector de excepción Allegrex e IRQ compat revalidado aisladamente en el
      SDK con sample 10: `sceCompatInterrupt(1)=0`, una IRQ y
      `pending=0x00020000`.
- [x] Round-trip Kermit estable en modo 15/canal físico 0 ya reproducido en el
      SDK: 398 requests/respuestas en nueve segundos, sin fallo ni timeout. Los
      canales 1 y 2 siguen siendo pruebas independientes pendientes.
- [x] Reverse del proveedor SceCompat y de sus 16 colas.
- [x] Transporte de buffer probado con contratos Sony AUDIO y ME.
- [x] Render GXM visible desde el launcher ARM.
- [x] Contrato experimental propio sobre `MODE_EXTRA_2` implementado.
- [x] Suite offline inicial con layouts, colas, routing, rangos y EXTRA.
- [x] Restaurar el orden de bootstrap del PoC/Sony: PCBC y special request
      antes de tocar el ABI CDRAM (`7db7db8`).
- [x] Aislar el runner a una sola ruta por sample y hacer que el smoke test
      empiece por el modo 15/canal 0 probado (`60cabc2`).
- [x] Añadir una traza MIPS del slot, handshake de bus y readbacks del flanco
      (`147042a`): confirmó `000FE000/A8000100`, `0xB -> 0xF` y
      `BC300050: 0 -> 0 -> 0x10` en una generación sana.
- [x] Corregir la finalización según `kermit.elf+0xF0`: descriptor ARM de tres
      argumentos, destino CDRAM, latch equivalente al semáforo de cuenta 1 y
      un único ACK por request (`7c2d330`, `f5adcb1`).
- [x] Repetir `09` tras reiniciar. El `0x2000` no era estado residual: se
      corrigieron la frontera MMIO y el flush global heredado. La aceptación
      sostenida completó 398 vueltas (`5a44e5d`, `f213250`).
- [ ] Resolver la alteración observada en los argumentos del experimento EXTRA.
- [ ] Validar en hardware el contrato propio definitivo sin reutilizar ME.

## Fase 0 — Congelar la base

- [x] Elegir nombre y versión inicial: VitaMipsSDK `0.1.0-dev`.
- [x] Crear el árbol `sdk/{common,mips,arm}`, `samples`, `tests` y `tools`.
- [x] Mover código del PoC sin cambiar comportamiento:
  - [x] CRT y linker a `sdk/mips/crt`.
  - [x] IRQ, caché y MMIO a `sdk/mips/runtime`.
  - [x] Kermit request/response a `libvitamips_mips.a`.
  - [x] Lifecycle SceCompat a `sdk/arm/vita/platform`.
  - [x] Completar el registro de servicios y workers por ruta bloqueante.
  - [x] ABI wire a `sdk/common`.
- [x] Mantener el PoC del triángulo como sample/regresión: su `main.c` MIPS
      vive en `samples/triangle` y el launcher existente lo empaqueta.
- [x] Hacer que la suite offline compile contra ABI y dispatcher extraídos.

Evidencia 2026-07-13:

- `make -C VitaMipsSDK test`: 103192 checks de ABI/modelo y test de la máquina
  de estados ARM, ambos con ASan/UBSan.
- `make -C VitaMipsSDK mips`: genera `libvitamips_mips.a`.
- `VitaMips/build.sh`: compila payload, launcher ARM y VPK.
- Payload MIPS extraído: 2544 bytes antes de PCBC y 4256 bytes empaquetado; el
  payload ya no compila el runtime monolítico de `VitaMips/payload/main.c`.

Hecho cuando: el VPK conserva el comportamiento actual, los tests pasan y el
payload de sample ya no contiene implementación genérica del runtime.

## Fase 1 — Sample `01-hello-libc`

Fuente de referencia:
`$PSPDEV/psp/sdk/samples/libcglue/light_elf/main.c`.

- [x] Importar una copia funcionalmente intacta para conformance.
- [x] No fue necesaria una variante temporal `bringup`; el source de
      conformance compila por la ruta final.
- [x] Completar CRT:
  - [x] poner a cero `.bss`;
  - [x] conservar `.data` inicializada en su dirección final dentro del flat
        binary; este formato no requiere copia en runtime;
  - [x] alinear pila y reservar 128 KiB de guard;
  - [x] llamar `main(0, NULL)`;
  - [x] definir comportamiento al retornar de `main` mediante `_exit`.
- [x] Compilar usando los headers reales de PSPSDK.
- [x] Neutralizar por GC, de forma documentada, el metadata `PSP_MODULE_INFO`.
- [x] Implementar `_write()` mediante un ring MIPS→ARM.
- [x] Implementar `printf("Hello World!\n")` usando Newlib.
- [x] Mostrar el texto en log ARM con contadores `head/tail/dropped` observables.
- [x] Añadir test offline del ring de log, overflow y wrap de contadores.

Evidencia offline 2026-07-13:

- El source de PSPSDK compila a un payload bare-metal de 17628 bytes.
- El ELF final no contiene símbolos sin resolver ni secciones de import PSP.
- Se genera `VitaMips-hello-libc.vpk` y se observó `[MIPS] Hello World!` en
  hardware real.

Evidencia hardware 2026-07-13:

- Vita real: `puts -> _write -> ring CDRAM -> ARM` produjo de forma sostenida
  `[MIPS] Hello World!` por el puerto 8080.
- El primer intento llegó a `stage=4` pero no escribió: el CRT no incluía
  `.sbss` en el rango puesto a cero. Se corrigió el linker y se inicializó `$gp`.
- El consumidor ARM procesa como máximo un bloque por tick para que un productor
  infinito no impida input, telemetría ni teardown.

Hecho cuando: el source de conformance compila sin cambios funcionales y el
texto producido por Allegrex se observa de forma estable en la Vita.

## Fase 2 — libc y heap bare-metal

No reimplementar toda libc: usar Newlib de PSPDEV con glue propio. No enlazar
`libcglue.a`, `libpspkernel` ni stubs PSP.

- [x] Definir símbolos de linker `__heap_start`, `__heap_end` y stack guard.
- [x] Implementar `_sbrk()` con comprobación de overflow y límites del linker.
- [x] Habilitar `malloc`, `calloc`, `realloc` y `free`.
- [x] Implementar `_exit()` y estado observable hacia ARM.
- [x] Implementar `_gettimeofday()`, `CLOCK_REALTIME` desde SceRtc Vita y
      monotónico desde `sceKernelGetSystemTimeWide()`.
- [x] Implementar inicialmente con `ENOSYS` explícito:
  - [x] `_read`;
  - [x] `_close`;
  - [x] `_fstat`;
  - [x] `_isatty`;
  - [x] `_lseek`.
- [x] Implementar hooks de lock/reentrancy de Newlib para un solo thread.
- [x] Prohibir libc desde contexto IRQ y documentarlo.
- [x] Añadir allocator lineal separado para offsets de CDRAM compartida.
- [x] Añadir tests de:
  - [x] alineación y agotamiento de heap;
  - [x] realloc y liberación;
  - [x] `snprintf`, `strtol` y formatting;
  - [x] errores y `errno`;
  - [x] límites, overflow y preservación de datos.

Evidencia hardware 2026-07-13 (`02-libc-heap`):

- PASS: malloc, calloc y zero-fill, realloc y preservación, free.
- PASS: snprintf, strtol, errno/ENOSYS, fstat e isatty.
- PASS: reloj monotónico ARM y `_gettimeofday` con época Unix desde SceRtc.
- `RESULT PASS failures=0`; `_exit(0)` observado como `stage=256`.
- Payload bare-metal 82664 bytes, sin símbolos pendientes ni imports PSP.

Hecho cuando: un sample usa memoria dinámica y formatting bajo tests offline y
en hardware sin depender del kernel PSP.

## Fase 3 — Compatibilidad PSPSDK básica

Discusión Newlib cerrada para bring-up: heaps independientes y operaciones de
plataforma mediante adaptadores/servicios, nunca compartiendo estado libc.

Crear `libvitamips_pspcompat.a`. Los headers serán los originales de PSPSDK y
los símbolos los proporcionará VitaMips.

- [ ] Fijar una revisión soportada de PSPSDK cuando sea necesario; durante
      bring-up se usan headers instalados sin prometer una revisión exacta.
- [x] Clasificar APIs como compatible, adaptada o no disponible.
- [x] Hacer que funciones no soportadas fallen al enlazar, no silenciosamente.
- [x] No enlazar accidentalmente `-lpspkernel`, `-lpspctrl` o `-lpspaudio`.
- [x] Implementar debug básico:
  - [x] `pspDebugScreenInit`;
  - [x] `pspDebugScreenPrintf`;
  - [x] cursor/clear mínimos con backend de log documentado.
- [x] Implementar lifecycle mínimo:
  - [x] `sceKernelExitGame`;
  - [x] delays sobre snapshot monotónico integrados como espera del scheduler;
  - [x] ThreadMan cooperativo con contextos, prioridades, sleep/wakeup y wait;
  - [x] callbacks de audio ejecutados en threads MIPS, nunca desde IRQ/VBlank.
- [x] Publicar macros de capacidades `VITAMIPS_HAS_*`.

Evidencia 2026-07-13:

- `libvitamips_pspcompat.a` implementa debug y lifecycle sin stubs PSP.
- CRT ejecuta módulos enlazados, rollback, `.preinit_array`, `.init_array` y
  `.fini_array`; test host verifica orden y parada inversa.
- El source original `template/elf_template/main.c` enlaza sin imports PSP.
- Vita real produjo `[MIPS] Hello World` mediante `pspDebugScreenPrintf`.

Hecho cuando: un usuario compila con headers PSPSDK conocidos y el linker deja
claro qué superficie está realmente implementada.

## Fase 3.5 — Display básico y `pspDebugScreen` visible

- [x] Implementar `sceDisplaySetMode/GetMode` para LCD 480x272.
- [x] Implementar `sceDisplaySetFrameBuf/GetFrameBuf` sobre CDRAM reservada.
- [x] Publicar en MIPS el VCount real de `SceDisplay` Vita.
- [x] Implementar `sceDisplayWaitVblankStart`, waits y aliases CB sin callbacks.
- [x] Importar la fuente 8x8 BSD de PSPSDK y rasterizar en MIPS.
- [x] Mantener mirror de texto hacia el log ARM.
- [x] Escalar el framebuffer 480x272 a la superficie Vita 960x544.
- [x] Añadir test offline de publicación coherente y contador.
- [x] Añadir y ejecutar el sample `06-display-vblank`.
- [x] Revertir el servidor `kermit_display.elf`, no sólo sus clientes.
- [x] Modelar framebuffer activo/pendiente y activación NEXTVSYNC.
- [x] Implementar HCount de 286 líneas, VBlank de 14 líneas y waits multi.
- [x] Publicar VBlank y timestamp atómicamente desde ARM.
- [x] Añadir extensión opt-in 960x544 sin alterar `sceDisplay` PSP.
- [x] Ejecutar el sample `07-vita-native-display` en hardware.

Evidencia hardware 2026-07-13:

- `04-pspsdk-template`: `[MIPS] Hello World`, `stage=256`, sin requests/bad.
- `06-display-vblank`: `before=163 after=166 delta=3 PASS`, `stage=256`,
  `requests=0`, `bad=0`.
- `07-vita-native-display`: framebuffer 960x544 aceptado, `result=0`,
  `vcount=169 PASS`, `stage=256`, `requests=0`, `bad=0`.
- Una regresión tras reiniciar detectó CDRAM persistente (`702 -> 165`); el
  runtime invalida ahora el snapshot de timing de la generación anterior. La
  repetición produjo `before=163 after=166 delta=3 PASS`.

Pendiente para compatibilidad completa: brightness/hold/resume, event flags,
callbacks/scheduler y operaciones privadas LCDC/DMA/GE. La semántica pública
recuperada y sus límites están en `docs/kermit-display.md`.

## Fase 4 — Sample `05-controller`

Referencia:
`$PSPDEV/psp/sdk/samples/controller/basic/main.c`.

- [x] Crear conversión ARM de input Vita a layout PSP.
- [x] Descartar el snapshot CDRAM provisional tras localizar el contrato Sony.
- [x] Publicar mediante `sceCompatWriteSharedCtrl`.
- [x] Leer mailbox `0xBFC00120` con commit `0xBFC00140` como `kermit_ctrl`.
- [x] Implementar:
  - [x] `sceCtrlSetSamplingCycle`;
  - [x] `sceCtrlSetSamplingMode`;
  - [x] `sceCtrlPeekBufferPositive`;
  - [x] `sceCtrlReadBufferPositive`.
- [x] Mapear botones, sticks izquierdo y derecho.
- [x] Definir timestamps PSP compatibles.
- [x] Añadir test offline de layout, mapping y campos reservados.
- [x] Ejecutar primero una variante sin thread de callback.
- [x] Mantener el sample original de PSPSDK como referencia de conformance
      posterior, cuando exista ThreadMan/callbacks.

Evidencia 2026-07-13 del transporte provisional: 180 lecturas en Vita real,
ambos sticks visibles, `stage=256`, `requests=0`, `bad=0`.

Evidencia del contrato Sony: layout de 16 bytes, conversión de botones,
reservados a cero y suite offline. En Vita real, la implementación
`sceCompatWriteSharedCtrl` completó 180 lecturas con ambos sticks visibles,
`stage=256`, `requests=0` y `bad=0`, usando además el nuevo framebuffer visible
de `pspDebugScreen`. El subset conserva sólo la última muestra; el historial
interno Sony de 64 entradas queda como capability ausente explícita.

Hecho cuando: Allegrex lee input real sin un RPC síncrono por frame.

## Fase 5 — Filesystem

- [x] Auditar `kermit_msfs`, `kermit_flashfs` y el worker ARM de `pspemu`.
- [x] Recuperar el mapa `C5D..C6F`, layouts y direcciones de buffers.
- [x] Confirmar modo 3/canal 0 para MSFS y modo 4/canal 0 para FlashFS.
- [x] Adaptar el transporte ARM a un worker bloqueante por ruta Kermit.
- [x] Implementar proveedor ARM MSFS con raíz confinada y handles opacos.
- [x] Implementar cliente MIPS del contrato Sony de modo 3.
- [x] Implementar handles ARM seguros y tabla de descriptores MIPS.
- [x] Implementar `sceIoOpen/Read/Write/Lseek/Close`; `08-msfs` escribe el
      archivo con Newlib y lo abre, posiciona, lee y cierra con `sceIo*`. La
      regresión multichunk completa nueve requests/respuestas sin timeout.
- [x] Traducir una raíz `ms0:/` configurable a almacenamiento Vita.
- [x] Conectar hooks Newlib `open/read/write/lseek/close` al mismo servicio.
- [x] Validar `fopen/fwrite/fread/fclose` sobre esos hooks en Vita, usando el
      mismo archivo que después abre y lee la superficie `sceIo*`.
- [x] Implementar y validar `sceIoMkdir/Rmdir/Rename/Remove`.
- [x] Completar buffers compartidos y chunks grandes: bounce uncached de
      `0x4000` y bucle productor MIPS hasta short read/write, EOF o error,
      siguiendo la ubicación de la lógica observada en `kermit_msfs`.
- [x] Validar paths, tamaños, ownership y errores del subset actual.
- [x] Añadir filesystem falso host para tests offline.

Hecho: el mismo archivo se escribe y lee mediante stdio de Newlib y mediante
`sceIo*`, con datos multichunk idénticos y lifecycle de ruta completo.

## Fase 6 — Sample `11-wavegen`

Referencia: `$PSPDEV/psp/sdk/samples/audio/wavegen/main.c`.

- [x] Compilar y ejecutar `sinf`, `modf` y `libm` en Allegrex.
  - [x] Reproducir el bootstrap de Sony habilitando CU1/CU2 globalmente en el
        CRT bare-metal e inicializar FCSR; el ELF enlazado se inspecciona en
        cada build para evitar regresiones.
  - [x] Confirmar la corrección en hardware: 64 requests lógicas ejecutadas,
        32.768 frames y 512 bloques Vita nativos de 64 frames, cero timeouts y
        `wavegen audio PASS`.
- [x] Soportar `printf` con floats o documentar una opción de tamaño reducido.
- [x] Crear una sonda callback-free con el oscilador de PSPSDK que genera un
      bloque PCM local; permite validar matemáticas y formato antes del
      transporte de audio.
- [x] Enlazar la sonda con `libm` y verificar automáticamente que el ELF no
      contiene símbolos pendientes ni import stubs PSP; ocupa 155.300 bytes
      antes del empaquetado PCBC.
- [x] Revertir ambos extremos de `kermit_audio`: modo 5/canal 1, comandos
      `0x3DF..0x3E4` y ABI de `0x3E4` con PCM, frames, volumen y frecuencia.
- [x] Registrar la familia completa `0x3DF..0x3E4` y reproducir sus respuestas
      observadas, incluida la respuesta cero de enqueue para `0x3E4`.
- [x] Eliminar la colisión del antiguo `AUDIO_PROBE=0x3E4`: los contratos Sony
      de audio y ME nunca se deduplican usando argumentos como secuencia.
- [x] Implementar el stream PCM MIPS→ARM sobre `0x3E4` con bounce MIPS
      uncached, validación portable y worker dedicado en canal 1.
- [x] Crear backend ARM de audio Vita sobre puerto BGM `SceAudioOut` fijo a
      44.1 kHz/estéreo/64 frames, con resampling streaming.
- [x] Implementar API nativa `vitamips_audio_output`.
- [x] Implementar compatibilidad de salida:
  - [x] `sceAudioChReserve`/`sceAudioChRelease`;
  - [x] output normal/bloqueante, panning, length/config/volume/rest;
  - [x] ocho voces mezcladas en Allegrex antes de Kermit;
  - [x] `sceAudioSRC*` y `sceAudioOutput2*`;
  - [x] `pspaudiolib` con cuatro threads y doble buffer como PSPSDK.
- [x] Ejecutar callbacks de rellenado en ThreadMan MIPS cooperativo.
- [x] Reproducir la cola ARM de ocho entradas, el hilo consumidor y su
      conversión a bloques nativos de 64 frames sin romper ownership del
      buffer MIPS.
- [x] Reutilizar el VBlank real ya implementado para el ritmo visual del
      sample callback-free; el ritmo PCM lo impone `sceAudioOutOutput`.
- [ ] Integrar input para cambiar frecuencia y forma de onda.
- [ ] Mantener una copia original intacta como prueba final.

Evidencia hardware 2026-07-15:

- `12-threadman`: `events=1,2,11,12 count=4 PASS`, preservación FPU y cero RPC.
- `11-wavegen`: 64/64 requests realmente ejecutadas, 32.768 frames, 512
  bloques Vita nativos, cero errores y PASS.
- `13-audiolib`: callbacks concurrentes `4/4`, panning, SRC no alineado de
  257 frames a 22.05 kHz y Output2 de 128 frames; 8/8 requests ejecutadas,
  107 bloques nativos, cero errores y PASS.
- `14-audio-audible`: prueba humana de ~4.5 segundos, 440 Hz izquierda,
  660 Hz derecha y ambos canales simultáneos; 193/193 callbacks, 196/196
  requests ejecutadas, 3.136 bloques nativos y cero errores.
- El audio de entrada/micrófono y routing queda fuera de este contrato de
  salida y requiere reverse separado.

Hecho cuando: el sample genera audio estable, responde a controles y conserva
la forma de uso de PSPSDK.

## Fase 7 — Servicios extensibles

Base ME antes de exponer servicios nuevos:

- [x] Revertir el worker Vita de modo 6 y separar los envelopes externos
      `0xC5E/0xC5F/0xC60` del subcomando ME en `args[0]`.
- [x] Añadir un core ARM portable con ABI low-word, límite de 400 operaciones
      largas y tests offline.
- [ ] Elegir la primera operación ME requerida por un sample real y revertir
      ambos extremos completos, incluidos sus buffers KermitMemory.
- [ ] Registrar canal 2 sólo cuando exista ese backend, sin reutilizar el
      antiguo handler gráfico como falsa compatibilidad ME.

- [x] Definir descriptor compartido `VitaMipsServiceDescriptor` (28 bytes
      de wire: id, ABI major.minor, capabilities, command_base, región
      compartida, transporte, modo/canal, dinámico). Ver `docs/services.md`.
- [x] Permitir registrar un par cliente MIPS/servidor ARM sin tocar el
      runtime: tabla de descriptores ARM + `vitamips_service_negotiate` /
      `vitamips_service_rpc` en MIPS.
- [x] Asignar dinámicamente modo 0..15 y canal 0..2: modo libre más bajo no
      reservado al registrar (antes de arrancar el transporte), canal por la
      política de routing Sony; los modos legacy 3/5/6/15 quedan congelados
      y reservados.
- [x] Reservar el servicio de control en modo 15 canal 0 (`0xE100`).
- [x] Negociar `service_id`, versión ABI (major igual, minor >=) y
      capabilities, con descriptor completo por bloque CDRAM y respuesta
      empaquetada de 64 bits como fallback; rechazos tipados sin inventar
      descriptores.
- [x] Tipar transports RPC, RING y SNAPSHOT en el descriptor. Las regiones
      RING/SNAPSHOT de los servicios legacy se declararán al migrarlos.
- [x] Serializar servicios que compartan canal: ARM ya serializa por worker
      y el cliente MIPS falla con `ERR_BUSY` la request anidada sobre un
      canal en vuelo en vez de interbloquearse.
- [x] Plantilla de servicio (echo) con protocolo común, cliente MIPS,
      servidor ARM, tests host (`test_control`) y sample `39-service-echo`.
      El generador declarativo sigue abierto en la deuda.
- [x] Registro de IDs sin colisiones: enum append-only compartido y rechazo
      de duplicados en la tabla.
- [x] Validar `39-service-echo` en Vita: negociación dinámica, `calls=8/8`,
      rechazo de id inexistente `reject=1` y PASS.
- [x] Corregir y validar visualmente `39-service-echo`: sus `printf` sólo
      alimentaban CatLog y dejaban visible eDRAM heredada, que parecía un
      stride incorrecto. Ahora inicializa `pspDebugScreen`, publica
      `0xa8200000` como 480x272/stride 512/8888 y arma captura directa sin
      lista GE. Captura real 960x544 revisada el 2026-07-26: escala 2x exacta,
      filas estables y sin corrimiento de pitch.
- [x] Arquitectura host en dos niveles (`docs/host-architecture.md`):
      `libvitamips_host` con teardown único ordenado y deberes periódicos
      del bucle, contrato `VitaMipsServiceOps` (bundle con descriptor,
      comandos y ciclo de vida), harness de banco separado del runner y
      runner de referencia reducido a composición. Tests offline en
      `test_service_ops`; builds verificados para triangle/09/08/11/15/39/
      40/10/42.
- [x] Rango de IDs de aplicación `0x1000..0x10ff` en el ABI de registro,
      validado por el control plane, para servicios definidos fuera del SDK.
- [x] Sample `42-host-contract`: main ARM propio de la aplicación sobre
      `libvitamips_host`, servicio custom `sample.counter` negociado
      dinámicamente y payload MIPS que lo verifica junto a echo.
- [x] Superficie única de servicios (paso 5): GE/audio/MSFS/control siempre
      compilados y registrados; el payload activa por negociación. Solo
      quedan como knobs la política MSFS trusted, los diagnósticos GE y los
      dos defines de banco (timeout suspend, interrupt upstream).
- [x] Payload desde fichero (paso 7): runner opt-in con
      `VITAMIPS_PAYLOAD_FROM_FILE=1` que carga
      `ux0:data/VitaMips/payload.bin` (fichero presente pero inválido falla
      ruidosamente); `PAYLOAD_ONLY=1 ./deploy.sh` sube solo el payload
      cifrado y relanza.
- [x] Validar `42-host-contract` en Vita: `adds=8/8 stat=1 echo=1 reject=1`
      y PASS por el ring de log. Confirmado validado 2026-07-27; el log de
      esa sesión no quedó archivado en el repo (los `calls=8/8 ... PASS`
      conservados son del 39-service-echo).
- [x] Revalidar en Vita la serie `d91184e..c96383d`. Cubierta de facto por
      las sesiones de hardware posteriores (2026-07-24..26): gpSP ejercita
      Kermit/GE/audio/MSFS y el flujo `PAYLOAD_ONLY` en cada iteración, la
      serie GU de la fase 8.5 revalidó el camino de 15-gu-triangle por
      píxel, y el gate de suspend/resume cubre 40-suspend-resume.
      Confirmado 2026-07-27.

Hecho cuando: un tercero puede añadir un servicio sin modificar el núcleo del
runtime ni conocer los registros Kermit.

## Fase 8 — GE de PSP sobre GXM

Progreso funcional estimado del GE general: **78%**. Es una estimación
ponderada por rutas de uso y validación real en Vita, no un porcentaje de
opcodes: la ruta habitual que necesita gpSP está aproximadamente al 92%, pero
siguen abiertos pesos/morph, combinaciones de textura/LOD y coordenadas por
normal/environment, coherencia stencil-alpha y scheduler completo. Depth D16,
clipping homogéneo e iluminación quedan cerrados en sus subconjuntos definidos;
las tareas restantes pertenecen a otros bloques del GE.

Decisión de arquitectura: el antiguo `VitaMipsDrawList` no es una API pública
ni la base del renderer. Sólo queda como evidencia histórica del puente
MIPS→ARM→GXM. Las aplicaciones enlazan la GU/GUM real de PSPSDK, que produce
display lists GE, y VitaMips implementa la frontera `sceGe*` observada por esas
librerías. El reverse de `ge.prx` indica que Sony conserva ese contrato de
dispositivo delante del MIPS; no existe un servicio Kermit GE equivalente a
audio o MSFS que podamos activar sin más.

Pipeline fijado:

```text
PSPSDK GU/GUM (MIPS) -> sceGe + scheduler MIPS -> lista en CDRAM
  -> doorbell VitaMips -> decoder GE portable -> IR
  -> Cg generado/caché vitaShaRK -> programas GXM -> framebuffer/display
```

- [x] Separar conceptualmente GU (productor user-mode) de GE (contrato y cola).
- [x] Confirmar mediante reverse que `ge.prx` usa MMIO GE y no importa Kermit.
- [x] Elegir vitaShaRK/SceShaccCg como compilador dinámico de shaders Cg.
- [x] Fase 8.1 — primer triángulo GU real:
  - [x] definir ABI compartida mínima para submit/fence sin serializar
        primitivas inventadas;
  - [x] implementar decoder host de `BASE`, `OFFSET`, `VADDR`, `VTYPE`,
        `JUMP`, `PRIM`, `FINISH` y `END`;
  - [x] cubrir listas truncadas, stalls, aliases del productor, saltos y
        rangos CDRAM con tests offline;
  - [x] implementar el subset MIPS `sceGeListEnQueue`, update-stall y sync;
  - [x] enlazar un sample con `libpspgu.a`, sin reimplementar `sceGu*`;
  - [x] compilar en ARM shaders Cg 2D con color por vértice;
  - [x] ejecutar el triángulo en Vita y guardar la traza como regresión
        (`34` words, `136` bytes, `1` primitive, `sync=0`, 2026-07-15).
- [x] Fase 8.2 — estado raster básico: clear, viewport, scissor, cull, depth.
  - [x] Revertir en `libpspgu.a` los comandos y encodings producidos por GU.
  - [x] Mantener un banco de registros GE persistente entre display lists.
  - [x] Decodificar region/viewport/offset/scissor/cull/depth y `CMODE`.
  - [x] Reproducir el clear de GU como sprite y bajarlo a color/depth/stencil
        GXM sin inventar un opcode de clear.
  - [x] Añadir regresiones host para encodings, clear y persistencia de estado.
  - [x] Compilar el sample PSPSDK con clear y triángulo recortado/profundidad.
  - [x] Ejecutar clear y draw en una escena/lista en Vita y conservar la traza
        (`276` bytes, `69/51` words, `2` primitives, `sync=0`, sin timeouts).
  - [x] Volcar el framebuffer y validar clear uniforme y frontera exacta del
        scissor (`x=831` dentro, `x=832` fuera en la superficie Vita).
  - [x] Añadir patrones enfrentados que distingan inequívocamente cull y depth
        y verificarlos por píxel en una captura de hardware.
- [x] Completar el backend D16 de depth PSP: mapear `ZBP`/`ZBW` directamente
      como superficie GXM D16 lineal sobre CDRAM, incluir el target en la
      identidad de escena y forzar load/store entre cambios. El sample 55
      alterna A→B→A→B, observa `switches=3`, recupera desde MIPS
      A=`40000/0` y B=`0/50000`, conserva ambos rechazos `GEQUAL`, termina con
      `520` bytes, seis primitivas, `sync=0` y SHA-256
      `21c988488d55094adbaa721ba9bdd7a821332398b847ddc3e255b8d9c1ce04fd`.
      GXM no ofrece D16+S8: stencil permanece privado y su alias con alpha
      sigue en 8.5; un clear depth+stencil se divide sin alterar el SHA de 34.
- [ ] Fase 8.3 — formatos de vértice, índices y transformaciones 3D/GUM.
  - [x] Revertir `sceGumDrawArray`, `sceGumUpdateMatrix` y los comandos
        model/view/projection/texture emitidos por `sceGuSetMatrix`.
  - [x] Mantener GUM/VFPU en MIPS y persistir matrices GE en el decoder ARM.
  - [x] Soportar RGBA8888 + posición float 3D con índices de 8 y 16 bits.
  - [x] Aplicar matrices PSP en un shader GXM generado por vitaShaRK.
  - [x] Ejecutar un quad GUM rotado e indexado y validarlo por píxeles
        (`356` bytes, `89/83` words, `2` primitives, `sync=0`).
  - [x] Normalizar colores 5650/5551/4444/8888 y posiciones S8/S16/F32 con
        las reglas de alineación y stride de PSPSDK.
  - [x] Validar perspectiva, profundidad, RGB565/S16 e índices U8 con un cubo
        GUM (`380` bytes, `95/89` words, `2` primitives, `sync=0`).
  - [x] Decodificar strides compuestos con UV y normales cuando textura e
        iluminación están desactivadas, sin perder offsets/alineación.
  - [x] Canalización de vértices completa (`63-gu-vertex-pipeline`, 10/10 en Vita
        2026-11-01): S8/S16 y UV en 3D escalan por 128/32768, el stride se alinea al
        mayor componente, morph, bones con pesos, `NREV`, vértices sin color con el
        color de material, y through mode ignora la iluminación.
  - [x] Añadir points, lines, line strip, triangle strip/fan y sprites para
        `GU_TRANSFORM_2D`, con galería y validación por framebuffer.
  - [x] Expandir points, lines y sprites 3D después de model/view/projection y
        viewport, no en coordenadas de objeto.
  - [x] Añadir clipping homogéneo portable de points/lines/sprites contra
        near, far y W positivo antes de la expansión en pantalla. Los line
        strips recortados se emiten como pares independientes para no unir
        huecos; un elemento fuera no descarta los válidos del mismo `PRIM`.
        El sample 56 valida los tres planos, `512` bytes, `sync=0`, ocho
        píxeles exactos y SHA-256
        `00a541b625135d22feb46c81845d6ab40062695233f72685177205bcf9cf8e2b`.
        El sample 19 conserva todos sus oráculos con SHA actualizado
        `5ec41a2e5f17a99ff6359583770b83d702f8c5965ce21881d5a773aeb8c66c84`.
- [ ] Fase 8.4 — texturas, swizzle, mipmaps y CLUT.
  - [x] Revertir en `libpspgu.a` los registros emitidos por
        `sceGuTexMode/Image/Filter/Wrap/Func/Scale/Offset`.
  - [x] Persistir los ocho niveles de dirección/tamaño y el estado básico de
        formato, función, filtro y wrap en el decoder portable.
  - [x] Consumir UV U8/U16/F32 en el vértice canónico y conservarlas al bajar
        sprites y primitivas de pantalla.
  - [x] Implementar RGBA8888 lineal 2D, un mip, nearest/linear,
        repeat/clamp y `MODULATE`/`REPLACE` mediante Cg/GXM.
  - [x] Validar un sprite texturizado PSPSDK en Vita (`220` bytes, `55/49`
        words, `sync=0`, captura exacta y sin timeout Kermit).
  - [x] Revertir `sceGuClutMode/Load`, persistir CBP/CBPH/CLOAD/CMODE y
        reproducir shift, mask, CSA y orden de nibbles de PSPSDK.
  - [x] Añadir formatos directos 5650/5551/4444 y CLUT T4/T8 mediante los
        formatos GXM nativos `BGR/ABGR` y `P4/P8`; convertir sólo paletas PSP
        de 16 bits. Validar 20 colores exactos y una CLUT 5650 de un bloque en
        Vita (`628` bytes, `157/111` words, `sync=0`, sin timeout), conservando
        el SHA-256 completo de la referencia RGBA.
  - [x] Renderizar el TIM 5551 de Lena procedente de SuperPSX mediante GU real
        (`260` bytes, `65/51` words, `sync=0`) y fijar captura por píxeles.
  - [x] Implementar CLUT T16/T32 sin expansión RGBA: transformar cada índice
        PSP a P8 y remapear como máximo 256 colores a una paleta GXM.
  - [x] Implementar DXT1/DXT3/DXT5 manteniendo UBC1/UBC2/UBC3 comprimido:
        invertir el layout interno PSP de color/alfa y swizzlear bloques para
        GXM. Validar los cinco formatos restantes con 20 colores exactos en
        Vita (`616` bytes, `154/108` words, `sync=0`, sin timeout).
  - [ ] Evitar toda copia repetida con caché de texturas/dirty tracking medido.
    - [x] Preparar mapeo CDRAM compartido opt-in con fallback para formatos
          directos y T4/T8 con stride compatible.
    - [x] Validar en Vita el lifecycle del mapeo y el framebuffer de datos
          inmutables: cinco texturas usan CDRAM directo, pasan 21 píxeles y
          conservan el SHA-256 completo de la ruta con copia.
    - [x] Reproducir `sceKernelDcacheWritebackRange`/`WritebackInvalidateRange`
          desde `sysmem/start.S` y probar una textura 5650 creada en `.bss`:
          GXM la consume sin copia y conserva las 21 aserciones y el SHA-256.
          Habilitar la ruta compartida por defecto con opt-out y fallback.
    - [x] Sondear los huecos GXM `0x96/0x97`: el inicializador público devuelve
          `SCE_GXM_ERROR_INVALID_VALUE`; no son P16/P32 disponibles. Mantener
          el remapeo fiel shift/mask/CSA de T16/T32 a P8.
    - [x] Cachear los resultados transformados de T16/T32 y DXT entre listas,
          con clave de descriptor y generación estricta de `TFLUSH`: mientras
          no cambia la generación, un hit no vuelve a recorrer fuente/CLUT.
    - [x] Revalidar por hash de contenido las entradas de una generación
          anterior y promoverlas a la generación actual sin repetir el
          remapeo/transformación. El gate de hardware observa
          `revalidated=4` manteniendo las 21 aserciones y el SHA-256.
    - [ ] Medir en texturas grandes el coste del fingerprint frente a repetir
          remapeo/transformación y sustituir FNV-1a si otro dirty tracker ofrece
          mejor rendimiento sin debilitar la semántica de `TFLUSH`.
    - [x] Ejecutar en Vita el gate endurecido con padding T16 mutable y
          revalidación entre generaciones: `revalidated=4`, `sync=0/0`, 21
          aserciones y SHA-256
          `6ff5e4daabaa05e2bf7655f77f4044421e6c6259dc0f461dd050df7604d08312`.
  - [x] Añadir texturas 3D con interpolación en perspectiva y matriz UV para
        `GU_TEXTURE_COORDS` y `GU_TEXTURE_MATRIX` proyectada desde posición o
        UV. Los modos por normal y environment siguen pendientes como modos de
        generación de coordenadas de textura.
  - [x] Invertir el swizzle PSP de texeles en tiles de 16 bytes por 8 filas
        para formatos directos y T4/T8/T16/T32. El sample GU real 29 pasa en
        Vita (`220` bytes, `55/49` words, `sync=0`) y su captura es bit a bit
        idéntica a la referencia lineal: SHA-256
        `cba0e4af9e2079d744cd76b1c70d2a5231ac119522e590cd04344f261c0cae09`.
  - [ ] Revertir y validar por separado la combinación de swizzle PSP con
        DXT1/DXT3/DXT5; hasta entonces se rechaza explícitamente.
  - [x] Revertir `TLEVEL 0xc8` y `TSLOPE 0xd0`, conservar modo, bias signed
        1/16 y pendiente float24 en el estado portable.
  - [x] Empaquetar niveles PSP de direcciones/strides independientes en una
        cadena lineal GXM para formatos directos y LOD automático con bias 0.
        El sample 30 selecciona rojo en magnificación y verde en minificación
        (`240` bytes, `60/54` words, `sync=0`), pasa ocho píxeles y fija SHA-256
        `b2a1915d2422914fb6bdbde360f33d0f12b03ef2c9f8bcf5eb5cd8a2788d2133`.
  - [ ] Completar LOD CONST/SLOPE y bias no cero, y cadenas mip CLUT, DXT y
        swizzled sin aproximar la semántica PSP.
- [ ] Fase 8.5 — alpha/stencil/blend, fog, iluminación y shaders por estado.
  - [x] Revertir en `libpspgu.a` los contratos `ABE 0x21`, `ATE 0x22`,
        `ATEST 0xDB`, `BLEND 0xDF` y `FIXA/FIXB 0xE0/0xE1`, y conservarlos
        en el banco de registros portable.
  - [x] Implementar alpha test exacto de 8 bits en variantes de fragment shader
        separadas. ARM convierte cualquier máscara en ocho pesos binarios y el
        shader reconstruye `alpha & mask` con dos operaciones vectoriales;
        mantener el shader base sin `discard` evita afectar draws sin ATEST.
  - [x] Implementar blend RGB con `SceGxmBlendInfo`, creando y cacheando el
        fragment program parcheado por estado, como requiere GXM. Soportar
        ADD/SUB/RSUB/MIN/MAX y factores PSP 0..5; preservar alpha destino
        porque el alpha del framebuffer PSP representa stencil.
  - [x] Validar en Vita el sample PSPSDK `32-gu-alpha-blend`: mezcla alpha
        50% sobre azul y pares descartado/aceptado por `GU_GREATER`. Lista de
        `264` bytes, `66/60` words, cinco primitivas, `sync=0` y captura exacta
        SHA-256 `92a4bb2ce817f687cf9a87e6bc9bd99a93bccad4e412c5969fca38e657297e14`.
  - [x] Reproducir cualquier máscara ATEST sin la variante bitwise que había
        desestabilizado vitaShaRK. El modelo offline agota las 65.536 parejas
        alpha/mask; el sample 33 valida máscara no contigua `0xa5` en Vita:
        `208` bytes, `52/46` words, tres primitivas, `sync=0` y SHA-256
        `3b5b2ef1d625adb94b99a456ce8bf6ae98cb1ac4454c7e7299419128b9a2d50f`.
  - [x] Revertir `STE 0x24`, `STEST 0xDC` y `SOP 0xDD`; decodificar función,
        referencia, máscara y operaciones fail/zfail/zpass. Traducir NEVER,
        ALWAYS, EQUAL, NOTEQUAL, LESS, LEQUAL, GREATER, GEQUAL y las seis
        operaciones PSP al stencil S8 nativo de GXM.
  - [x] Validar clear, REPLACE y EQUAL con el sample 34: `220` bytes, `55/49`
        words, tres primitivas, `sync=0`, recorte exacto por stencil y SHA-256
        `f1ef1ca6d3c05a51bb3efa31f87f87715ce5e35bf76e5754f70cde258eed32c5`.
  - [ ] Sincronizar las escrituras stencil S8 con el alpha del color buffer.
        En PSP comparten almacenamiento; separarlos en Vita afecta lecturas
        posteriores mediante `DST_ALPHA` y la resolución 1/4/8-bit según el
        formato de framebuffer.
  - [x] Mapear `GU_FIX` exacto: `0x000000`→ZERO y `0xffffff`→ONE (aditivo
        puro y replace), con la caché de blend keyed por factores GXM.
        Constantes arbitrarias, factores 2x y `GU_ABS` siguen fallando el
        draw hasta que exista un camino de shader.
  - [x] Validar en Vita `38-gu-blend-fix`: `bytes=244`, `sync=0`, cuatro
        primitivas, present completo y PASS visual (cian aditivo, franja azul
        intacta y replace rojo).
  - [x] Comprobación por píxel de `38-gu-blend-fix` con
        `verify-blend-fix-frame.sh`: PASS en Vita 2026-11-01.
  - [x] Revertir el contrato de fog: `sceGuFog` emite `0xCF` color, `0xCD`
        far float24 y `0xCE` slope `1/(far-near)`; `GU_FOG` habilita `0x1F`.
        Persistido en el decoder con regresión host.
  - [x] Bajar fog lineal a los shaders 3D con y sin textura, calculando el
        factor en espacio de vista y mezclando sólo RGB; through-mode conserva
        el color sin fog. El sample 44 GUM valida en Vita blanco a near=3,
        mezcla 50% a z=6 y azul exacto a far=9: `532` bytes, cuatro primitivas,
        `sync=0`, píxeles deterministas y SHA-256
        `2eb49ba7319912414efff98f00a0abedc417de94299fd2e9aa64687d2a0f01e9`.
        El sample 45 cubre además textura 8888 + 3D + fog: `596` bytes,
        cuatro primitivas, `sync=0`, mezcla exacta de los cuatro cuadrantes y
        SHA-256
        `c95d5c051f0c6a84733bba3cbcaa414cb4e6010a4a783fb5db955a5c9fb71f2b`.
  - [x] Revertir y persistir el núcleo de iluminación emitido por PSPSDK:
        enable de cuatro luces, material emissive/ambient/diffuse/specular,
        color material, ambiente global, tipo/posición y colores de luz.
        Decodificar normales S8/S16/F32 en el vértice canónico.
  - [x] Implementar el primer subconjunto deliberadamente acotado: framebuffer
        5650, triángulos 3D sin textura, ambiente + emissive y hasta cuatro
        luces direccionales difusas. El sample 46 valida una luz con
        `dot(N,L)=1`, `sqrt(1/2)` y 0
        con píxeles `e72021`, `ad2021`, `212021`: `572` bytes, cuatro
        primitivas, `sync=0` y SHA-256
        `dbe125e0dfd7127527688372d17ee918230dc284b70d16554581490270f04b76`.
        El fog 3D mantiene bit a bit su SHA anterior tras ampliar el shader.
        El sample 47 suma una roja +Z y otra verde +X: `664` bytes, cinco
        primitivas, `sync=0`, píxeles `b51010`, `10b210`, `848210`, `101010`
        y SHA-256
        `084f15449c04d8630a9e6b417e3929ae793960d90c5926cc51c579aaa90fc7ed`.
  - [x] Revertir `sceGuLightAtt` (`0x7b..0x86`) e implementar luces point en
        los cuatro slots con atenuación constante, lineal y cuadrática en
        espacio de vista. El sample 48 mantiene `dot(N,L)=1` y valida factores
        3/4, 1/2 y 1/4: `608` bytes, cuatro primitivas, `sync=0`, píxeles
        `a51010`, `731010`, `421010` y SHA-256
        `595068775b042373b806ef4e66331b6a3efbe50091662a49a612b7b1150d89cb`.
        El sample 47 conserva bit a bit su SHA direccional después del cambio.
  - [x] Revertir `sceGuLightSpot`: dirección `0x6f..0x7a`, exponente
        `0x87..0x8a` y cutoff `0x8b..0x8e`; bajar el cono como
        `pow(dot(spotDir,L), exponent)` dentro del umbral y cero fuera. El
        sample 49 valida full diffuse, gradiente con exponente 2 y rechazo por
        cutoff: `644` bytes, cuatro primitivas, `sync=0`, píxeles
        `d61010`, `841010/7b1010/731010`, `101010` y SHA-256
        `9fb00c089c6dc84f692a73083d56fb4e696315ad41df4e51d62f60c50e32cf80`.
        Samples 47 y 48 retienen sus capturas exactas tras ampliar el shader.
  - [x] Combinar textura 3D con iluminación diffuse direccional/point/spot en
        el color primario que consume `MODULATE`. El sample 50 valida en Vita
        un panel iluminado y otro sólo con ambiente: `568` bytes, tres
        primitivas, `sync=0`, ocho píxeles exactos y SHA-256
        `87677a46db0cbf71ef67edbcefe7fbfda2b5e4aa97ce478649daf36d7a0c887c`.
        Samples 31 (textura sin lighting) y 45 (textura+fog) conservan sus
        capturas exactas con el shader ampliado.
  - [x] Revertir `sceGuSpecular` (`0x5b` float24) y añadir specular Blinn-Phong
        con el vector de vista fijo PSP, color de material/vértice y color por
        luz. Implementar tanto single-color antes de textura como
        separate-specular añadido después. El sample 51 valida en Vita
        potencia 2, rutas texturizada/no texturizada y el orden respecto a
        `MODULATE`: `728` bytes, cinco primitivas, `sync=0`, píxeles
        `840000`, `210000`, `ff0000`, `840000` y SHA-256
        `602c6f3be0a3d31beec02186862ee239f6065d0605ebb37d19d30fba35d9aa18`.
        Samples 47, 50 y 21 conservan sus capturas exactas.
  - [x] Añadir ambient por luz con atenuación/cono compartidos y el modo
        `GU_POWERED_DIFFUSE`, conservando los dos bits del tipo de cálculo en
        vez de degradar el valor 2 a diffuse normal. El sample 52 valida en
        Vita ambient con normal invertida, diffuse ordinario, powered diffuse
        con potencia 2 y powered diffuse texturizado: `756` bytes, cinco
        primitivas, `sync=0`, píxeles `0000ff`, `b50000`, `840000`, `100000`
        y SHA-256
        `a07de0d9c79e1fb2a4653a4517fd6c0a3802039215edbea68fac83b3900f4659`.
        Sample 51 conserva su captura exacta.
  - [x] Reproducir el alpha primario de lighting como alpha ambiente global
        por alpha de material, sustituyendo este último por vertex alpha cuando
        color-material ambient está activo. El sample 53 lo hace observable
        mediante SRC_ALPHA sobre azul: alpha fijo 1/4 produce `4200bd` y alpha
        desde vértice 1/8 produce `2100de`; `508` bytes, tres primitivas,
        `sync=0` y SHA-256
        `6b3a8381a72fda5c262563f113660a0e186383d80f1f49a809639397321831f5`.
        Sample 52 conserva su captura exacta.
  - [x] Iluminar en espacio de mundo: las normales pasan por la matriz de mundo
        tal cual y las luces no usan la de vista, según las medidas de PSP real que
        recoge el PPSSPP local. Sustituye la inversa-transpuesta de model-view que
        se usó hasta 2026-11-01. El sample 54 ahora espera `1/sqrt(5)` (`730000`).
  - [x] Cerrar la proyección con `w` negativo: un vértice detrás del ojo
        dividía por `|w|` y proyectaba geometría espejada. El rechazo inicial
        de todo el draw queda sustituido por el clipping por elemento del
        sample 56, que conserva los hermanos válidos del mismo `PRIM`.
- [ ] Fase 8.6 — scheduler fiel: listas múltiples, `CALL/RET`, `SIGNAL`,
      callbacks, break/continue y actualización incremental del stall.
  - [x] Hacer que `sceGuSync`/`sceGeListSync` espere también la notificación
        de fragmentos GXM: SUBMIT sin cuerpo con `VITAMIPS_GE_SUBMIT_GPU_WAIT`
        y `sceGxmNotificationWait` sobre el fence de la última escena GE.
        Validado en Vita 2026-10-12 con la probe `57-ge-gpu-sync`
        (antes `hits=0/3` en 6-8 ms; ahora `hits=3/3 PASS`, ~240 ms de GPU) y
        el sample 55 sin su espera de 30 vblanks (PASS + verificador).
  - [x] Entregar `finish_func` tras el retiro GPU, no tras el decoder, y
        responder `sceGeDrawSync(1)` con DRAWING mientras quede un fence
        pendiente. ARM publica el último fence retirado en una palabra
        compartida desde el tick del host y MIPS la lee uncached, sin viaje
        Kermit. Validado en Vita 2026-11-01 con la probe
        `58-ge-finish-retire`: antes `passed=0/3` (`polls=1`, el callback leía
        el clear o el centinela); ahora `passed=3/3 blocking=1`, ~200 sondeos
        en DRAWING durante ~240 ms y el píxel final dentro del callback. Límite
        conocido: sin interrupciones, los callbacks sólo se entregan cuando el
        guest llama al GE. Falta comprobar gpSP a 60 fps con este cambio.
  - [x] La captura PPM del harness retenía el lock GXM durante su escritura
        de ~3,5 s a ux0 y cualquier petición GE en esa ventana excedía el
        timeout Kermit. Ahora sólo el drain GPU y la copia del front buffer
        van bajo lock y el archivo se escribe con un único `sceIoWrite`.
        Validado 2026-10-12: la probe 57 pasa 3/3 solapada con la captura y
        el sample 55 conserva su SHA-256 `21c98848…`. El bucle del host
        sigue ocupado durante la escritura, así que el reloj del guest se
        congela en esa ventana (sólo afecta a mediciones de tiempo).
  - [x] Revertir en `libpspgu.a` `sceGuCallList` (`BASE`+`CALL`, y la pareja
        `SIGNAL_CALL 0x11`+`END` del call mode 1), el `RET` que emite
        `sceGuFinish` en contexto `GU_CALL`, y `sceGuSignal`
        (`SIGNAL (sel<<16)|payload` + `END`). Confirmar en uofw que el
        selector son los bits 16..23 y que el handler recibe los 16 bajos.
  - [x] Implementar `CALL/RET` con la pila hardware real de profundidad 2
        (`RADR1/RADR2` + `OADR1/OADR2`): `RET` restaura también `OFFSET`;
        el tercer `CALL` anidado y el `RET` sin pareja fallan la lista.
  - [x] Resolver objetivos de flujo fuera del rango sometido con ventanas
        CDRAM acotadas de 1024 palabras e invalidación exacta por ventana,
        con re-resolución cuando el callee agota su ventana.
  - [x] Decodificar `SIGNAL SUSPEND/CONTINUE` como pareja `SIGNAL`+`END`
        obligatoria (secuencia mala = fallo; stall entre ambos no ejecuta la
        señal). Otros behaviors se rechazan explícitamente.
  - [x] Publicar señales y FINISH en un `VitaMipsGeEventBlock` compartido
        (offset CDRAM en `args[3]`, writeback ARM, lectura MIPS uncached) y
        entregar los callbacks PSP `signal_func`/`finish_func` desde ahí,
        exactamente una vez, en orden de lista.
  - [x] Regresiones host: CALL/RET en rango y por resolver, overflow y
        underflow de pila, parejas SIGNAL malformadas/estancadas y bloque de
        eventos a nivel de servicio.
  - [x] Validar en Vita `35-gu-call-list`: señales `0x51/0x52`, finish
        `0x77`, `sync=0`, PASS y present visible.
  - [x] Comprobación por píxel con `verify-call-list-frame.sh`: PASS en Vita
        2026-11-01.
  - [x] Ejecución incremental del stall sin re-decodificar: el decoder
        registra `stall_pc` y reanuda ahí (`resume_pc`) conservando banco de
        registros, pila CALL y `OFFSET`; ARM mantiene un contexto por cola y
        rechaza continuaciones desincronizadas; el backend GXM suspende la
        escena sin present, conserva el arena de vértices y prohíbe evicción
        de texturas hasta acabar la lista.
  - [x] Someter eager en `sceGeListUpdateStallAddr` en orden estricto de
        encolado (una lista estancada bloquea las posteriores, como el GE) y
        entregar las señales de cada span exactamente una vez: el handler
        SUSPEND corre tras su span y antes de lo grabado después.
  - [x] Validar en Vita `36-gu-signal-stream`: el handler recolorea vértices
        entre spans (cian = streaming fiel, magenta = batch), `sync=0`,
        señal `0x66`, finish `0x88`, ≥3 spans, PASS y present visible.
  - [x] Comprobación por píxel con `verify-signal-stream-frame.sh`: PASS en Vita
        2026-11-01.
  - [x] Timing exacto de SUSPEND con `break_on_suspend`: el segmento se
        corta justo tras la pareja SIGNAL/END aunque el grant continúe, el
        handler corre y el mismo grant se reanuda; CONTINUE sigue dentro del
        segmento (Sony reanuda antes de llamar al handler). Reanudar en la
        frontera exacta del stall devuelve STALLED, no memoria ajena.
  - [x] `sceGeBreak(0/1)`, `sceGeContinue` y `sceGeListEnQueueHead` con el
        contrato de uofw: pausa/reset con códigos SCE exactos, head sólo
        sobre cabeza pausada (nueva lista pausada, la anterior re-encolada),
        rechazo de direcciones duplicadas pendientes, y scan de listas sin
        stall que salta parejas SIGNAL/END (sólo un END desnudo termina).
  - [x] Validar en Vita `37-ge-queue`: códigos de error, nada ejecuta en
        pausa y orden de callbacks `B1,B2,A1,A2` (head antes que la lista
        anterior). PASS tras ampliar el margen de boot ARM (`dfddae6`).
  - [ ] Timing CONTINUE asíncrono real (handler concurrente tras reanudar)
        y contextos GE (`PspGeContext`) cuando un sample real lo exija.
- [ ] Fase 8.7 — segmentos Allegrex, protección y base de fastmem software.
  - [x] Confirmar en Vita `Config.M=0`: Allegrex no anuncia Config1 ni tiene
        TLB programable; prohibir `tlbr/tlbwi/tlbwr` en el probe.
  - [x] Fijar desde uOFW KU0/KU1/K0/K1 y el error actual: aplicar el bit 30 a
        un arena K0 produce K2 cached, no el KU1 uncached esperado por PSPSDK.
  - [x] Volcar en solo lectura `0xbc000000..0xbc00000c` y `0xbc100040`, que
        implementan protección/apertura gruesa en lugar de traducción virtual.
        Vita devolvió cuatro veces `0xCCCCCCCC` y `0xF0000003`: 32 bloques de
        256 KiB cubren exactamente los 8 MiB CDRAM (2026-07-16).
  - [x] Sondear con escritura restaurada los aliases K0/K1/KU0/KU1 sobre una
        palabra reservada y registrar qué ventana CDRAM habilita SceCompat.
    - [x] Separar excepción de memoria de IRQ y añadir Cause/EPC/BadVAddr. El
          control `10-upstream-interrupt` conserva IRQ normal; el probe KU1
          termina una sola vez con DBE (`code=7`, `cause=0x1C`, `irq=0`).
          `BadVAddr` no se actualiza para DBE; el EPC identifica el `lw`.
    - [x] Añadir recuperación guardada ensamblador/C: una excepción durante el
          probe restaura el word y el registro, reanuda por un EPC explícito y
          no publica una excepción fatal.
    - [x] Validar en Vita `27-memory-alias-probe`: KU0=KU1=seed y registro
          `0xCCCCCCCC -> 0xCCCCCCFC -> 0xCCCCCCCC`.
    - [x] Probe KU sobre la RAM de usuario: el "KU imposible más allá de 8 MiB"
          era una inferencia falsa. `60-ku-user-ram` (Vita 2026-11-01) lee y
          escribe por KU0 y KU1 en `0x08800000..0x0c000000` sin abrir nada y sin
          fallos: KU1 uncached, KU0 cached. El hueco ARM `0x0a000000..0x0b000000`
          también responde al Allegrex, pero tiene datos que no son nuestros.
  - [x] Revertir la inicialización Sony de protección antes de modificar bits:
        `sysmem.elf:0xABE0` implementa el nibble por bloque; Power Lock/TryLock
        usa `F`, Unlock usa `0` y loadexec restaura `C`. La prueba usa sólo la
        transición Sony `C -> F -> C`, opt-in y con rollback completo.
  - [x] Mantener CRT, pila, heap y MMIO en K0/K1 durante el bring-up; sólo el
        arena GE explícita abre los bloques 1-2 como KU0/KU1.
  - [x] Implementar regiones CDRAM KU opt-in con tokens, ocho propietarios,
        referencias por bloque y rollback del CRT. Vita validó dos regiones
        solapadas con `CCCCCCCC -> CCCCCFFC -> CCCCCFFC -> CCCCCFCC ->
        CCCCCCCC` y aliases `08040000/48040000`.
  - [x] Usar la región validada para un arena GE KU0 cuyo
        `pointer | 0x40000000` es el KU1 uncached que usa PSPSDK/GU; el módulo
        enlazado adquiere 512 KiB al arrancar y los libera al parar.
  - [x] Eliminar `publish_list()` de las listas GU de aplicación administradas.
        Vita validó `15-gu-triangle` con `direct=1 copy=1` y sus píxeles/SHA
        exactos; la única copia es la lista K0 interna de `sceGuInit`.
        `22-gu-texture-formats` validó `direct=1`, los cinco formatos por
        `shared-cdram`, las 21 aserciones y el mismo SHA-256 anterior.
  - [x] Repetir el smoke de hardware tras integrar el gestor KU (2026-07-16):
        Kermit `398/398`, display `delta=3`, audio `64/64` y filesystem 53
        requests; todos terminaron PASS, sin timeout, bad request ni excepción.
  - [x] Diseñar PSX fastmem sin page faults. Resuelto por adopción, no
        desde cero: SuperPSX (`~/Fun/ps2/superpsx`) ya implementa el modelo
        exacto que Allegrex exige — `mem_lut` software de 65536 entradas
        (páginas de 64 KiB, mirrors kuseg/kseg incluidos) + fast paths
        inline con range-check en el JIT, cero mmap/señales/guard pages.
        Ver docs/superpsx-port.md (auditoría 2026-07-27).
  - [ ] Publicar code cache DRC con writeback D-cache e invalidate I-cache;
        usar canarios/límites software porque no existen guard pages TLB.
        SuperPSX ya publica con `sceKernelDcacheWritebackAll` +
        `sceKernelIcacheInvalidateAll` (la pareja que nuestro CRT conserva);
        queda validarlo bare-metal en la etapa 1 del port.
- [x] Mantener en RAM los programas fijos y variantes alpha/blend ya
      implementadas, con caché por el estado que afecta al programa GXM.
- [x] Persistir en disco los GXP fijos producidos por vitaShaRK con formato
      versionado y validación de fuente, ABI y checksum; el warm start omite
      el compilador. Extender la clave al añadir fog/iluminación dinámica.
- [x] Ampliar la visibilidad ARM/GXM de la RAM del guest más allá de 8 MiB. El
      plan de 64 MiB contiguos era falso: `sceCompatAllocCdramWithHole` respalda
      64 MiB para el Allegrex pero en ARM son dos bloques con los mismos offsets,
      `0x08000000..0x0a000000` y `0x0b000000..0x0c000000`, y un hueco sin mapear
      de 16 MiB (`sceKernelGetMemBlockInfoByAddr` en Vita 2026-11-01). El contrato
      RPC sigue en 8 MiB; `vitamips_guest_ram_offset` acota los datos por puntero
      y rechaza el hueco, GXM mapea los dos bloques y un layout distinto en otro
      firmware cae a 8 MiB. El sample `59-ge-user-ram` pasa de `passed=0` a 8/8:
      texturas directas, swizzled, T8+CLUT y vértices en ambos bloques, y el hueco
      rechazado sin perder la lista siguiente. gpSP sigue a 59-60/60.
- [x] Listas GE en RAM de usuario. `61-gu-list-user-ram` pasa de `passed=0` a 3/3
      en Vita 2026-11-01: lista GU real en `0x08900000` con `sceGuCallList` a
      `0x0b100000`, más allá de la primera ventana del resolver.
- [x] Decidido no enlazar `linker-bigmem.x` en KU0: gpSP tiene las cachés de
      traducción en `.bss` y SuperPSX el buffer del JIT en el heap, y `j`/`jal` no
      llegan desde código en K0 a código en KU0. Las listas usan direcciones KU0
      explícitas (sample 61) o `VITAMIPS_GE_VISIBLE`. El heap de bigmem termina
      ahora en `0x8a000000`, antes del hueco que el GE no puede leer.
- [x] Un draw rechazado ya no aborta su lista: se salta y se cuenta
      (`hb ge: rejected=`).
- [ ] Sustituir el crecimiento monotónico de la caché/arena de texturas por
      almacenamiento reclamable protegido por fences, con fallback explícito
      en vez de degradarse definitivamente al agotarse.
- [ ] Inventario GE (cruzado con uofw): los 233 comandos decodificados
      (`ge_audit.py`), que no es lo mismo que emulados. `PCE` solo se guarda, porque su
      efecto no está medido. `sceGeEdramSetAddrTranslation` solo guarda su valor porque
      la profundidad es lineal, como en los renderers GPU de PPSSPP; ver "Known limits"
      en `docs/ge.md`. Revalidado contra PPSSPP actual (2026-11-02) con
      `68-ge-measured`: profundidad de CALL, espejos, pow de la luz, visor, normal cero,
      rectángulos, blend FIX, niebla, stencil por pasos, q <= 0, CLUT por mipmap y
      `TSIZE`, que tenía ancho y alto cambiados desde julio. El resto, validado en Vita 2026-11-02 con `64-gu-fragment-ops`,
      `65-ge-flow-transfer`, `66-gu-texture-modes` y `67-ge-stencil-alpha`, los 31
      verificadores de frame y los samples 57-63. gpSP se mantiene en 57-60/60 y
      SuperMips en ~60 fps. Límites conocidos en `docs/ge.md`.
  - [x] Memoria: 48 MiB visibles, listas en RAM de usuario y heap fuera del hueco.
  - [x] `SHADE`: `GU_FLAT` colorea cada primitiva con su último vértice, también con
        luces posicionales (se ilumina en la CPU). `sceGuInit` deja el modo en flat,
        así que los samples con degradados piden `GU_SMOOTH`.
  - [x] Fragmentos: color test, logic op, `PMSK1/2`, cualquier blend, `DTE`/`DITH1-4`
        y `MIN/MAX_DEPTH`, con programas native-colour generados por estado.
  - [x] Texturas: `DECAL`/`BLEND`+`TEC`/`ADD`, doblado de color, env map, UV por
        normal, CLUT leída en `CLOAD`, DXT, cadenas de mips, LOD `CONST`/`SLOPE` con
        `tex2Dlod`, muestreo strided en sitio y lectura en orden de la lista.
  - [x] Stencil como alpha del framebuffer, por dibujo en los dos sentidos.
  - [x] `sceGuCopyImage` en orden de lista, por GPU salvo solape real de rectángulos.
  - [x] Flujo y API: `BBOX`/`BJUMP`; `SIGNAL` `PAUSE`/`SYNC`/`JUMP`/`CALL`/`RET`;
        `sceGeSaveContext`, `RestoreContext`, `GetCmd`, `GetMtx`, `GetStack`.
  - [x] Pesos, morph, `BEZIER`/`SPLINE`, vértices inmediatos, líneas antialias, sprites
        3D iluminados, con textura y niebla, y clears con cualquier primitiva.
  - [x] Targets de cualquier tamaño, 64 colas y señales sin límite por tramo.
- [x] Coste del stencil por lista, medido con `67-ge-stencil-alpha`: la carga desde el
      alpha es una pasada de GPU con el plano como superficie de color `U8_R`, sin copia
      por CPU. A 480x272 baja de 9,6 ms a 5,2 ms y a 960x544 de 32 ms a 9,6 ms, ya dentro
      de un frame. Los 256 valores de alpha sobreviven la ida y la vuelta.
- [x] Alrededor de una salida de cada 14 se congelaba el proceso entero dentro de
      `sceCompatStop` y retenía `eboot.bin` (12 de 175 lanzamientos; ya pasaba en
      `91d5dd5`, 3 de 40). No cambiaba con quiesce del lado MIPS ni parando antes el
      worker de suspend. El cierre ya no llama a `sceCompatStop`: vuelve a LiveArea y
      termina el proceso, y el kernel recoge el resto (0 de 80, y todos los siguientes
      lanzamientos funcionan). La causa del congelado sigue sin conocerse.
- [ ] `~/Fun/flycast-vita-sync-lab/scripts/vita_remote.py` sigue enviando `destroy`,
      que VitaCompanion 1.08 ya no tiene.
- [x] SuperMips a 960x544: la corrupción no venía de `ext_target` ni de las
      escenas por frame (`scenesPerFrame=8` la deja igual). El ZBP por defecto de
      `libpspgu` asume altura PSP y cae dentro del framebuffer, y el backend
      escribía depth con el test apagado. Corregido y validado en Vita 2026-11-01.
- [x] SuperMips iba a ~15 listas/s: la espera de audio bloqueante hacía `yield`
      y los canales de `pspaudiolib`, de mayor prioridad, dejaban sin CPU al hilo
      principal. Ahora es una espera real (35+ listas/s; gpSP sigue a 59-60/60).
- [ ] SuperMips termina 3-4 escenas GXM por lista porque cada `sceGuDrawArray`
      adelanta el stall y cada stall cierra la escena. Sin evidencia de que
      corrompa (`scenesPerFrame=8` no cambia nada), pero medir su coste.
- [x] Leer eventos AppMgr durante el status 2 de Compat, para que `destroy` pare un
      runner vivo, guardando ON_RESUME para el status 1. Validado el cierre en
      Vita 2026-11-01.
- [ ] Revalidar suspend/resume (sample 40, botón de encendido) tras ese cambio: se
      hizo commit sin esta prueba, por decisión explícita.
- [ ] Ampliar el presupuesto de vértices GE cuando un título lo roce (hoy
      `VITAMIPS_GXM_GE_VERTEX_CAPACITY` = 4096 → 682 quads GU_SPRITES por
      escena; supermips mide ~310-410 vía su heartbeat). Dos palancas, en
      orden: (1) subir la capacidad — coste 144 KB por arena (+432 KB las
      tres) por cada +4096 vértices de 36 B, techo lejano en índices u16;
      (2) deduplicar por índices reales el lowering de sprites: hoy emite 6
      vértices/quad (4 únicos + 2 duplicados) y el draw ya es indexado pero
      con índices identidad (`ge.c`), así que emitir 4 vértices + patrón
      `0,1,2,2,1,3` daría 682 → 1024 quads sin memoria extra. Strips no
      sirven: los quads sueltos exigen degenerados que devuelven el coste.
      No tocar antes de resolver la corrupción de SuperMips — camino caliente
      validado; el disparador es `quad_high_water`/`dropped` del heartbeat.
- [x] Mantener 480x272 como semántica PSP y ofrecer 960x544 como extensión
      explícita, no como cambio silencioso de `sceDisplay` (`c5b0612`).

## Fase 9 — Camino al emulador PSX (port de SuperPSX)

Plan detallado en **docs/superpsx-port.md** (2026-07-27). La base no se
escribe desde cero: se porta el target PSP de SuperPSX al estilo gpSP
(compilar contra el SDK sin stubs, cerrar los huecos que destape, validar
por etapas). El dynarec ya emite Allegrex nativo, el fastmem ya es tabla
software y la GPU ya habla sceGu/GE, así que las piezas de abajo se
redefinen como etapas del port:

- [x] Usar el mapa software de 8.7 como cimiento — es el `mem_lut` + SMRV
      que SuperPSX ya trae (ver 8.7 y docs/superpsx-port.md).
- [x] Etapa 0: rama `vitamips` en superpsx; enlaza contra el SDK sin stubs
      PSP no autorizados. Cerrada en `superpsx` commit `e20b586`; enlazan el
      emulador y los playgrounds `jit`/`int`/`gte`.
- [x] Etapa 1: `jit_playground`/`int_playground`/`gte_playground` como
      payloads headless en Allegrex (cubre "tests CPU" y "tests GTE/VFPU").
      Vita 2026-10-12, runner FROM_FILE, `superpsx` `e20b586`: JIT 110/110
      (igual que PPSSPP), intérprete 73/73, GTE 1963/1963 con C vs VFPU
      1150/1150 y `max_delta=0`; sin excepciones ni log descartado. El JIT
      verde valida la publicación del code cache bare-metal; `setjmp` no
      lo usa ningún camino (el riesgo del plan queda disuelto).
- [ ] Etapa 2: BIOS/shell PSX con GPU por el servicio GE a 480×272 (VRAM
      PSX en la eDRAM emulada); vigilar `hb ge-unsupported` (TRANSFER de
      sceGuCopyImage, PMSK) y los reject_draw como medición de gaps.
  - [x] La BIOS arranca en Vita (2026-10-12, `superpsx` `bfc97ec`):
        `PS-X Realtime Kernel Ver.2.5`, `System ROM Version 2.2`, ~100 %
        de velocidad tras el logo y cero rechazos GE. Huecos del SDK
        cerrados por el camino: `VITAMIPS_GE_VISIBLE` (`5318c71`), eDRAM
        emulada abierta a usuario (`5318c71`) y target GXM 1024×512 para
        FBW 1024 con depth privado si el ZBW no cubre (`d2feef2`).
        Config en `ms0:/superpsx.ini` (`boot = bios`, `audio = disabled`)
        y BIOS en `ms0:/bios/SCPH1001.BIN`.
  - [x] Pantalla negra: el blit VRAM PSX → framebuffer muestreaba una
        copia CPU tomada antes de que corrieran los draws GP0 de la misma
        lista. `413c4af` muestrea ventanas con TBW > ancho directamente
        por la GPU. La causa final fue `TSIZE` con ancho y alto
        intercambiados (`424c962`). Intro y menú se ven bien (2026-11-02).
  - [x] 100 % de velocidad en el menú con 58,9 fps de scanout (2026-11-02). Medido con
        OpenRazor: la GPU arrancaba a 41 MHz (`b6c7dfb`); los programas de fragmento
        bajaron de 16,2 a 5,6 ms por frame; y los ids de lista reutilizados hacían que
        esperar a la lista anterior esperase a la actual, 7 ms por frame sin hacer nada.
  - [ ] Audio: se oía regular con la emulación por debajo del 100 %; volver a oírlo ahora.
  - [ ] Crash Bandicoot se juega hasta N. Sanity Beach (2026-11-02), desde `.cue` y con botones sintéticos,
        y la imagen se ve bien. Se colgaba a los 14 s: `vpool_buf[1]` de SuperPSX caía sobre el estado de
        display en `0x08101000`, dentro de la sección GE-visible, y dejaba `vblank_sequence` impar para
        siempre; el estado está ahora en `0xA803F000`. El negro tras la intro era el juego esperando un botón.
        Velocidad: logos e intro 83-98 %, carga 35 %, **nivel 22 %**. En el nivel las listas se alternan: pesada
        (~1300 draws, ~64 ms de worker ARM, ~50 µs por draw) y ligera (0,16 ms). Cada ciclo de dos vblanks son
        ~150 ms: ~94 ms de MIPS (JIT ~28, primitivas de SuperPSX ~39) y ~56 ms esperando a la lista pesada. La GPU
        solo gasta ~7 ms estimados. Encolar sin bloquear no ayuda aquí: SuperPSX reutiliza el búfer de esa lista
        al frame siguiente. Agrupar draws tampoco: en un frame del nivel solo 11 de 1292 draws comparten estado con
        el anterior (~5 vértices por draw y 215 combinaciones de textura y paleta). Sin tocar el guest, el tope es
        ~35 % con coste cero de worker; el resto es CPU del emulador (JIT y primitivas de SuperPSX).
  - [x] Pruebas desatendidas: `VITAMIPS_RUN_SECONDS` mantiene la consola
        despierta con PowerLock y `sceKernelPowerTick`, y sale limpia al acabar.
- [ ] Etapa 3: SPU por el servicio de audio (bloques 512, pacing upstream
      por audio; caer a vcount si repite el síntoma 42 Hz de gpSP).
- [ ] Etapa 4: ISO/CUE + memcards por MSFS; `superpsx.ini` desde ux0;
      arrancar un juego real, guardar y recargar.
- [ ] Etapa 5: ps1-tests (48 EXEs con ground truth) dentro del emulador en
      Vita + comparación VRAM con el tooling Python; perfilado del dynarec
      en Allegrex@333.
- [ ] Etapa 6 (después): enhanced 960×544 por el target extendido y
      servicios nuevos si hacen falta (transfer GE nativo, ME para MDEC).
- [ ] Medir pipeline N/N-1.
- [ ] Arrancar un target ZN-1 mínimo (arcade; hereda todo lo anterior).

## Fase 9b — Port de gpSP como carga real intermedia

El port de gpSP (`../gpsp`, rama `vitamips`) compila y enlaza contra el SDK
sin stubs PSP: dynarec MIPS incluido, GU/GE por `-lpspgu` sobre nuestro
`sceGe*`, y SDL 1.2 reducido a shim sobre ThreadMan cooperativo + `sceAudio`.
Huecos del SDK que destapó y ya se cerraron:

- [x] `sceRtcGetCurrentTick`/`sceRtcGetTickResolution` sobre el reloj
      monotónico (`pspcompat_rtc.c`).
- [x] `opendir`/`readdir`/`closedir` propios sobre MSFS (`posix_dirent.c`);
      evita los objetos POSIX de Newlib y sus dependencias
      `getdents`/`_fcntl`/`__lock___dd_hash_mutex`.
- [x] `chdir`/`getcwd` con normalización de `..` en `libcglue.c`; MSFS recibe
      siempre rutas absolutas y ambos cwd quedan sincronizados.
- [x] Juego completo de objetos `__lock___*` de Newlib.

Pendiente para ejecutarlo:

- [x] Medir la RAM más allá de la ventana compartida. Evidencia en Vita
      (sample `43-user-ram-probe`, 2026-07-24): `0x08800000..0x0c000000`
      responde entera — 56 MiB contiguos con lectura, escritura, coherencia
      del alias cacheado K0 y ejecución de código copiado (stub devolvió
      `0x600d`), sin tocar los registros de protección `0xbc000000` (solo
      cubren los primeros 8 MiB). Coincide con el comentario del PoC: 
      sceCompat respalda 64 MiB aunque el contrato use 8. AVISO grabado en
      el probe: pinchar más allá de `0x0c000000` no genera excepción sino
      que cuelga el bus del Allegrex y SceCompat queda inutilizable hasta
      reiniciar la consola; ningún probe debe cruzar ese límite.
- [x] Partir el layout del linker (`linker-bigmem.x`): carga en la ventana
      CDRAM (asserts de tamaño), estáticos del SDK fijados en `0x88500000`,
      `.bss` + heap (50 MiB) en `0x88800000..0x8bf00000`; `pcbctool` acepta
      hasta 0x1E0000 (el límite de 1 MiB era solo del buffer de la
      herramienta).
- [x] Los buffers que el GE lee siguen en CDRAM: región VRAM del port vía
      `vitamips_cdram_user_region_acquire()` en la eDRAM emulada
      (0x08300000) y listas GU en KU0 dentro de esa región (libpspgu
      calcula la vista uncached como `ptr|0x40000000`, solo válida en KU0).
- [x] Shims VBLANK/audio validados en hardware bajo el dynarec; lección:
      en el scheduler cooperativo de prioridad estricta cualquier hilo
      siempre-listo por encima de main (32) lo mata de inanición — los
      shims corren a 0x28/0x30.
- [x] Empaquetado pcbctool + runner FROM_FILE (payload desde
      `ux0:data/VitaMips/payload.bin`, ciclo de iteración ~90 s).
- [x] Repetir gpSP con runner FROM_FILE sin deadline (2026-07-26): más de
      75 s, siete ventanas posteriores al antiguo corte, sin `runner stopping`,
      `_exit` ni excepción. El cierre observado antes era el timeout de 9 s
      del harness de samples usado al empaquetarlo embebido.

**2026-07-25 — EL JUEGO CORRE EN LA VITA** (SDK `a68b12b`, gpsp `0bc967c`;
evidencia `vita-gpsp-sma2.png`): SMA2 arranca, se ve y se oye. Cadena de
arreglos: tres context-cast del refactor runner-sobre-host (msfs, audio y
ge — este último hacía que el decodificador ARM mapeara las listas desde
un puntero basura; localizado con bisect en hardware hasta `40b9b98`),
rotación de inmediatos en el emisor del dynarec PSP (`mips_emit.h`),
vértices GE sin componente de color (decodifican blanco opaco), eDRAM
emulada movida fuera de la página Kermit compartida, y retención del blit
periódico mientras llegan presents del GE (parpadeo negro/juego).

**Dirección aprobada 2026-07-25: camino a `kermit_ge.prx`.** El ABI PSP
(`sceGe*`/`sceDisplay*`) es la frontera: toda mejora vive del lado ARM
para que el día de mañana `pspcompat_ge`/`pspcompat_display` se empaquete
como módulo PSP real. Plan en tres pasos: (1) display correcto — emular
el *scanout* — **HECHO** (etapa A `1a0dbd6`: quad GPU zero-copy a 60 Hz;
etapa B `aee04b1`: el GE renderiza EN la memoria del framebuffer a
480×272 → memoria como única verdad, sin heurísticas, semántica de
hardware; medido 60/60 con 0/300 skips. Tres minas desactivadas: mapeo
CDRAM de GXM era read-only (primer write de color = GPU crash), render
targets exigen dimensiones alineadas a 32 (480×288 + valid region 272),
y el scanout no debe bloquear jamás en AddEntry — contador de flips
pendientes vía callback); (2) modos de display
960×544 — **HECHO** (SDK `c5b0612`, gpsp `ea0cc50`): FBW/stride ≥960
selecciona el modo extremo a extremo (escena GE 960×544, normalización
2D por uniform, viewport/clips por escena; latch de modo en display —
las republicaciones clásicas de libpspgu desde su callback FINISH no
pueden encoger la vista). gpSP HD: GBA por GE a ×3 entero (720×480),
evidencia vita-gpsp-sma2-hd3x.png; juego 59-60/60, vídeo 45-55 fps.
Nota: 32bpp doble buffer sigue sin caber en 2 MiB de eDRAM; gpSP usa
buffer único 16bpp. Futuro: modo trick estilo PPSSPP (coords PSP sobre
superficie N× privada; el uniform uInvHalf es el gancho); (3)
postprocesado en el quad de scanout (sharp-bilinear, corrección de
color, rejilla LCD) — un solo punto por el que pasa todo.

Pendiente de la fase (rendimiento y pulido):

- [x] Velocidad 100% y ~60 fps de vídeo (2026-07-25, SDK `768c955`,
      gpsp `ef81ebd`). Cadena de causas medida en hardware:
      (1) pacing por `sceDisplayGetVcount()` (el subintr cooperativo
      marcaba 42 Hz); (2) submit GE asíncrono — begin/finish en el
      transporte, una lista en vuelo mientras el juego emula (espera
      medida 4-9 µs frente a 6.5 ms síncronos), con hook de drenaje para
      servicios que comparten canal; (3) la espera del audio cede la CPU
      (spin de nops quemaba ~500 ms/s); (4) bloques de audio de 512
      frames y sin el resync PSP que esperaba un vblank dentro del frame
      (picos busy 28-40 ms → 12-23 ms). Resultado: intro 59.9 fps con
      0/300 skips; escenas cargadas 42-55 fps; velocidad de juego
      59-60/60 siempre. Robustez GE: listas con error se consumen y sus
      slots se reutilizan (antes un fallo congelaba el vídeo para
      siempre); triple buffer en el presentador.
- [x] Revalidar en hardware la suite de frames GE tras los vértices sin color:
      18/18 casos pasan con captura en formato exacto (2026-07-26).
- [x] El solapamiento real de gpSP ya usa ownership por request Kermit y drain
      de canal para GE asíncrono, audio y MSFS sin alias de argumentos.
- [ ] Mapeo de mandos dentro del juego y navegador sin autoload.
- [ ] Calidad de audio bajo carga.
- [ ] Añadir postprocesado opcional al único quad de scanout: sharp-bilinear,
      corrección de color y rejilla LCD, sin alterar el framebuffer PSP.

## Validación continua

Estas casillas son gates que se repiten en cada cambio, no trabajo pendiente
de una sola ejecución; se dejan abiertas deliberadamente:

Último corte local (2026-08-14, rama `queue-present`): pasan desde cero los 27
ejecutables de test portable bajo ASan/UBSan, las librerías y el payload MIPS
`supermips` (sin símbolos pendientes ni imports PSP), y el launcher ARM/VPK;
también pasa `git diff --check`. El payload mide 130.768 bytes y el VPK 263.706
bytes.

- [ ] `make test` pasa con ASan y UBSan.
- [ ] Compila el payload MIPS.
- [ ] Compila el launcher ARM y el VPK.
- [ ] No aparecen stubs PSP/kernel no autorizados en símbolos sin resolver.
- [ ] Se registra tamaño de payload y uso de RAM/CDRAM.
- [ ] Si cambia transporte, caché, IRQ o lifecycle: prueba en Vita con evidencia.

## Deuda y preguntas abiertas

- [ ] ¿Nombre final: VitaMips, VitaMipsSDK u otro?
- [ ] ¿Allocator local simple, TLSF u otro tras medir cargas reales?
- [x] Scheduler cooperativo MIPS mínimo; callbacks nunca integrados en VBlank.
- [ ] Ampliar ThreadMan con preempción, objetos de sincronización, callbacks y
      contexto VFPU completo cuando un sample real lo exija.
- [ ] ¿Modo fijo por servicio o asignación negociada al arrancar?
- [ ] ¿Formato declarativo para generar clientes/servidores de servicios?
- [ ] ¿Política de ABI y compatibilidad entre versiones del launcher/payload?
- [x] Dejar el build MIPS warning-clean corrigiendo los dos formatos de
      `pspcompat_ge.c` (2026-07-26).
