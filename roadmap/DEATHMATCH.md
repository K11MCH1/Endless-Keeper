# Deathmatch para Windows

Los cambios de esta rama se activan únicamente en partidas DM. Se conservan las reglas, la generación, los menús y las partidas guardadas de los demás modos. El menú de DM usa una configuración propia.

## Sala multijugador

La entrada actual es **Multijugador → Combate a muerte**. El anfitrión entra directamente en la sala. Los invitados se conectan desde la lista de mundos, que muestra el tipo de partida y las ausencias. La sala admite hasta 14 participantes, con cualquier combinación de jugadores y rivales de IA. La [guía de Deathmatch](../docs/deathmatch.md) describe los equipos, las plazas, el chat, los mapas y la carga sincronizada. Las fases siguientes conservan el historial del prototipo.

## Principio de arquitectura (primer punto a resolver)

DM es un modo independiente dentro del juego, una especie de mod sobre el motor compartido, no «Endless con otras reglas». A nivel de código la separación ya existe (archivos propios de DM, botón propio y menú de configuración propio) y debe mantenerse así. No se duplica el motor ni se crea otro ejecutable; solo se separan las reglas y sistemas que no corresponden a DM.

Primero hay que cerrar la frontera en ejecución:

- **Motor compartido:** criaturas, salas, hechizos, economía, combate, generación de arena, día y noche, y niveles de salas y criaturas.
- **Solo Endless:** Pentagrama y niveles de jugador, Campeón, Keepsakes e Inventario, libros y lore, círculos, biomas, corona, facción no-muerta, cuidador, social, comercio, treguas, estructuras del mundo, eventos y autoguardado en la lista de mundos.
- **Solo DM:** menú, arena, reglas, resultado de partida, Biblioteca como árbol, investigación de la IA, objetos especiales, toggles de eventos y sus propios ajustes y partidas.

Hoy DM pasa por `world_mode_active()`, por eso hereda sistemas Endless. La solución debe ser mínima: un predicado de modo para que lo exclusivo de Endless deje de ejecutarse en DM, con una lista explícita de lo que DM sí activa. Cualquier sistema nuevo de Endless queda fuera de DM por defecto. El juego normal debe conservar exactamente su comportamiento actual. No se borran sistemas de Endless; solo quedan inactivos en DM.

La frontera debe dejar preparado el online futuro sin tocar el que ya existe:

- El perfil DM viaja con las reglas de la partida; la fuente de verdad es `dm_match_active()`/`dm_live_profile()`, no un estado local.
- Todo estado nuevo de DM vive en `Game`, `Dungeon` o reglas de mundo ya sincronizadas y guardadas, con lógica por `PlayerNumber`. Nada de archivos locales ni de asumir `PLAYER0`.
- En esta primera versión no se cambia el protocolo de red. Cuando llegue la Fase 5, cada jugador entra y sustituye a una IA usando la misma base.

Este punto va antes que el resto de ajustes.

## Plan de implementación por fases para la primera versión jugable

No se rehace lo que ya existe: menú DM, botón propio, menú de configuración, arena, generación, reglas de partida, resultado y serialización del borrador en el servidor integrado se conservan. Los cambios amplían o ajustan ese código.

Nota técnica: el arreglo de colisión de IDs (`FmI_DM = 119` y `FM_IDS 160`) ya está reaplicado en el código.

Cada fase se implementa y se prueba antes de pasar a la siguiente. Una fase no debe meter cambios de otra. Todo cambio afecta solo a DM. El orden va de lo más general a lo más fino.

### Fase 1 · Arquitectura y frontera de ejecución

Categoría: base del modo.

- Reaplicar el arreglo de IDs del frontend.
- Crear el predicado de modo mínimo usando `dm_match_active()` y `dm_live_profile()`, con lista explícita de lo que DM sí activa. Lo exclusivo de Endless queda apagado por defecto en DM.
- Separar por capacidades lo que hoy mezcla `world_progress.c`: niveles e investigación de Biblioteca siguen en DM; libros, experiencia de jugador y círculos se cortan.
- Apagar en DM los sistemas exclusivos de Endless: Pentagrama y nivel de jugador, Campeón, Keepsakes e Inventario, libros y lore, biomas, corona y alianzas, social, comercio, treguas, asistente, estructuras de mundo, eventos y autoguardado en la lista de mundos.
- Todo estado nuevo de DM va en `Game`, `Dungeon` o reglas ya sincronizadas, con lógica por `PlayerNumber`. Nada de archivos locales ni `PLAYER0`. No se toca el protocolo de red.

Estado: **implementado y compilado** (2026-12-29). El ejecutable actualizado está desplegado en `C:\Games\EndlessKeeper-DM\x64\EndlessKeeper.exe`.

Qué se hizo:

- Se agregó `world_endless_active()` en `world_stream.c`/`.h` (`world_mode_active() && !dm_match_active()`), la frontera única para lo exclusivo de Endless.
- Se agregó `world_progress_books_active()` en `world_progress.c`/`.h` para separar libros, lore, razzias, copia de desbloqueos de la IA y espera de crecimiento del Dragón de lo que sigue activo en DM (niveles e investigación de Biblioteca, kit inicial y actualización de criaturas del portal, pendientes de las Fases 3 a 5).
- Se cambiaron a `world_endless_active()` las guardas de los módulos exclusivos de Endless: Pentagrama, círculos, Campeón, Keepsakes, Inventario, Cuidador, Asistente, Social, Comercio, Treguas, Coronas, Undead, Misdeeds, jefes, manadas, outposts y misiones de fortaleza, y los efectos de eventos como Fill, Move The Heart, Sword, Reaper, Captives, Siegecamp.
- La XP de jugador y la XP al destruir corazones quedan apagadas en DM.
- El autoguardado sale de inmediato en DM (`world_autosave`), sin escribir en la lista de mundos Endless.
- Se reaplicó `FmI_DM = 119` y `FM_IDS 160`.

Notas para la siguiente fase:

- La consulta de bioma del terreno (`world_biome_at_*`) se mantiene compartida porque la generación del mapa la necesita. Lo que queda apagado en DM es su uso de progresión Endless (libros, lore, manadas, undead y outposts).
- Los paneles y avisos visuales de Endless se ocultan en la Fase 7.
- El kit inicial de Endless todavía se aplica en DM y la investigación/portal siguen usando el código compartido hasta reemplazarlos en las Fases 3 a 5.
- Falta la prueba en pantalla de esta fase: abrir Endless normal y clásico y confirmar que todo sigue igual, y abrir DM para confirmar que no aparecen Pentagrama, Keepsakes, social, comercio, autoguardado ni libros.

Cierre: compila, Endless normal y clásico se comportan exactamente igual, y en DM ya no se ejecutan sistemas de Endless.

### Fase 2 · Acceso y menú

Categoría: frontend.

- Mover Deathmatch de Crear mundo al menú principal como «DeathMatch MOD», con Singleplayer (abre el lobby actual) y Multiplayer deshabilitado. El resto del menú principal no cambia.
- Objetos del menú DM con tres estados: Ausente, Presente sin investigar («?») y Presente e investigado desde el inicio. Por defecto lo elegido queda presente sin investigar (`WgrA_On | WgrH_Researched`). Dejar de forzar `WgrH_Unlocked` en `dm_check`.
- Tesoro, Guarida, Granja y Biblioteca fijas y no desactivables. Si se apaga el Taller, trampas y puertas se apagan con aviso destacado.
- Vision, Enfermedad, Bomba de Tiempo, Sala de Carroñeros, incursiones, asedios, jefes y eventos muertos quedan deshabilitados sin poder elegirse.
- Autoguardado desactivado solo en DM.

Estado: **implementado y compilado** (2026-12-29). El ejecutable actualizado está desplegado en `C:\Games\EndlessKeeper-DM\x64\EndlessKeeper.exe`.

Qué se hizo:

- El botón Deathmatch salió de Crear mundo y pasó al menú principal como «DeathMatch MOD», con una página propia para Singleplayer (abre el lobby actual), Multiplayer deshabilitado y Back. El lobby conserva su Back hacia esa página y el arreglo de IDs (`FmI_DM = 119`, `FM_IDS 161`) está incluido.
- Los objetos del menú DM ahora manejan tres estados en salas, hechizos, puertas y trampas: Ausente, Presente sin investigar (`?`, `WgrA_On | WgrH_Researched`, por defecto para lo investigable) y Presente e investigado desde el inicio (`✓`, `WgrA_On | WgrH_Unlocked`), sin forzar `WgrH_Unlocked` en `dm_check`. Criaturas y eventos mantienen dos estados.
- Tesoro, Guarida, Granja y Biblioteca quedan fijas y no desactivables (`Fijo`). Si se apaga el Taller, trampas y puertas se apagan con él, quedan bloqueadas en sus pestañas y el menú muestra un aviso destacado.
- Vision, Enfermedad, Bomba de Tiempo, Destroy Walls, Armagedón, Sala de Carroñeros y los eventos muertos (incursiones, asedios, jefes, manadas y campanas de alarma) quedan deshabilitados sin poder elegirse.
- El autoguardado ya quedó desactivado en DM en la Fase 1.
- Pruebas: `tests/world_gen/deathmatch_rules.c` actualizado y pasando (`test-dm-rules.exe`), y menú DM verificado en pantalla en modo headless.

Cierre: se navega desde el menú principal, se configuran reglas DM, se inicia el lobby como antes y se vuelve sin romper la lista de mundos normal.

### Fase 3 · Inicio limpio

Categoría: reglas de mundo.

- El jugador empieza con corazón y diablillos, sin habitaciones preconstruidas, pollos ni portal conquistado.
- Oro y diablillos configurables en Economía. El jugador y las IA deben cavar hasta las gemas y conquistar su portal.
- Solo Tesoro, Guarida, Granja y Biblioteca construibles desde el inicio, con coste normal. El resto queda como «?».

Estado: **implementado y compilado** (2026-12-29). El ejecutable actualizado está desplegado en `C:\Games\EndlessKeeper-DM\x64\EndlessKeeper.exe`.

Qué se hizo:

- La arena DM ya no coloca Guarida ni Granja preconstruidas en la base: cada reino empieza solo con el corazón, el área reclamada de 5x5 y los diablillos seleccionados para su bando.
- Economía y recursos permite seleccionar oro inicial (0, 2000, 4000, 10000, 25000 o 50000) y diablillos (2, 4, 8, 12, 13 o 20). Cada IA recibe el doble de ambas cantidades. La distribución de gemas y portales se conserva.
- Cada reino tiene cuatro losas de gemas y un portal neutral, ambos separados de su base por dos losas de tierra. No hay vetas de oro amarillo.
- `world_progress_keeper_set_up` y `apply_rule_items` aplican el kit también a las IA en DM: Tesoro, Guarida, Granja (o Graveyard/Bloody Pool en no-muertos) y Biblioteca construibles; el resto de salas, hechizos, trampas y puertas queda como «?» investigable, a la espera de la Fase 5.
- Las pruebas de generación comprueban los accesos, la propiedad de los portales y que se conservan las cuatro gemas en los ocho puestos de la arena.
- Pendiente: comprobar en pantalla una partida DM nueva (jugador con 13 diablillos y 4000 de oro por defecto, cada IA con 26 y 8000; portal y gemas de cada reino ocultos hasta cavar; sin oro amarillo en el mapa; solo las cuatro salas construibles y el resto en «?»).

Cierre de la fase 3. Comprobar que todos los reinos deben excavar hasta las gemas, conquistar su portal y construir sus salas.

### Fase 4 · Criaturas y libros

Categoría: reglas de mundo.

- Sin círculos en DM. Toda criatura seleccionada puede salir del portal si cumple sus requisitos originales de salas y atracción y el límite de población de 30.
- Corregir `world_progress_growth_waits` para que el Dragón no espere por círculos.
- Bloquear caída de libros al destruir un guardián y los de las razzias. Sin libros, lore, ofrendas, duplicados, captura de libros de hechizo ni fusión en Biblioteca.
- La IA deja de copiar desbloqueos del jugador.

Cierre: se prueban criaturas del menú desde el inicio, el Dragón no queda bloqueado y no cae ningún libro en DM.

Estado: **implementado y compilado** (2026-12-29). El ejecutable actualizado está desplegado en `C:\Games\EndlessKeeper-DM\x64\EndlessKeeper.exe` (SHA-256 `6BE3C6D4BB24E44EFA3ECE42F54A6B2EFDA02072B74276C767A9E135A96D871F`).

Qué se hizo:

- Sin círculos en DM: `update_portal_creatures` aplica solo el estado de las reglas DM (`WgrA_On`, criaturas desbloqueadas desde el inicio) y no aplica los portales bloqueados por círculo de Bile Demon ni Dragón. Se mantienen los requisitos originales de salas, atracción y el límite de 30.
- `world_progress_growth_waits` devuelve `false` de inmediato en DM, así que el Dragón evoluciona sin esperar círculos.
- Libros, lore y ofrendas bloqueados en DM: guardas explícitas por `dm_match_active()` en caída de libros (guardianes, corazón de outpost, jefe, guardián caído), razzias, muerte de héroes de razzia, activación de libros y avisos/iconos de libro; además `world_progress_books_active()` sigue apagado en DM.
- Captura de libros de hechizo bloqueada: capturar una Biblioteca cambia la propiedad de los objetos sin quitar ni añadir hechizos, y `world_progress_book_teaches` devuelve `false` en DM.
- Fusión y duplicados de cajas en Biblioteca bloqueados: `world_progress_box_power` y `world_progress_box_shelved` usan `world_endless_active()`, por lo que en DM cada caja funciona una sola vez y no se fusiona.
- Pruebas: `tests/world_gen/deathmatch_rules.c` ampliado (Bile Demon y Dragón `WgrH_Unlocked`, límite 30 y 0 por portal), recompilado y pasando (`out64\test-dm-rules.exe`).
- Pendiente por decisión del usuario: la IA sigue copiando desbloqueos del jugador (se deja para después, por ser una parte más delicada); y falta la comprobación visual de esta fase en una partida DM nueva.

### Fase 5 · Investigación de la Biblioteca

Categoría: lógica de juego.

Reporte de prueba (2026-12-29): en la partida anterior la Biblioteca investigaba primero Entrenamiento (correcto) y después Create Tunneller (`POWER_TUNNELLER`) como primer hechizo, en vez de Sight of Evil. Pasaba porque se usaba el orden de `config/fxdata/rules.cfg`; corregido al aplicar la lista aprobada de niveles 1 a 5 en esta fase.

- Aplicar la lista aprobada de niveles 1 a 5 (Decisiones, punto 5).
- Coste en oro pagado al iniciar cada investigación, creciente por nivel. Una tarea a la vez: primero los «?» y luego los niveles.
- Banderín de la Biblioteca con nombre y porcentaje de lo investigado (por ejemplo, `Inv. Puente 37%`).
- IA con investigación básica propia sobre la misma base. Sin definir todavía diferencias por dificultad; se observa su comportamiento.

Cierre: investigar en DM descuenta oro, avanza de a una tarea por vez, el banderín muestra el nombre y la IA se desbloquea por su cuenta sin copiar al jugador.

Estado: **implementado y compilado** (2026-12-29). El ejecutable actualizado está desplegado en `C:\Games\EndlessKeeper-DM\x64\EndlessKeeper.exe` (SHA-256 `3D2D270CC2986D142C23867723402F46D53BCA7713DD9E76C55A2A5DEC2CCC3C`).

Qué se hizo:

- Se creó en `world_deathmatch.c`/`.h` la tabla `dm_research[]` con los 40 objetos de la lista aprobada, ordenados por nivel 1 a 5: Entrenamiento, Taller, Sight of Evil, Call to Arms, Alarm Trap, Wooden Door; etc. Incluye nombre interno, tipo, nivel, puntos de investigación y coste en oro.
- Coste y puntos crecientes por nivel: nivel 1 = 250 oro / 1200 puntos; nivel 2 = 500 / 2200; nivel 3 = 850 / 3500; nivel 4 = 1300 / 5200; nivel 5 = 1900 / 7500. Quedan centralizados en la tabla para ajustarlos fácilmente.
- En DM la lista de investigación de cada jugador se arma en `dm_build_research_list` al aplicar el kit, solo con objetos activos en `WgrH_Researched` y en el orden aprobado. Se guarda en `Dungeon.research[]` como el resto de investigaciones; no se tocó el orden de `rules.cfg` para Endless.
- Trampas y puertas en DM quedan como «?» hasta que la Biblioteca las investiga (tipo `RsCat_Trap`/`RsCat_Door`); al completar se habilitan para que el Taller las fabrique y suba de nivel. En Endless el comportamiento anterior queda igual.
- Se agregó `Dungeon.dm_research_paid` (guardado en `schema_dungeon.c`) para pagar el coste una sola vez al iniciar cada tarea. Si no hay oro suficiente, la investigación no avanza ni acumula progreso; se reintenta cuando el jugador tenga oro. El pago se descuenta con `take_money_from_dungeon` y se registra en el log.
- El banderín de la Biblioteca en DM muestra `Inv. <nombre> <porcentaje>%` (por ejemplo `Inv. Puente 37%`) con el nombre localizado del objeto; el texto de mejora `Mej. NN%` sigue igual.
- La IA usa la misma tabla, coste y reglas por `PlayerNumber` (kit aplicado a cada IA en DM). Ya no copia desbloqueos del jugador; investiga por su cuenta con el mismo código de Biblioteca.
- Pruebas: `tests/world_gen/deathmatch_rules.c` ampliado con la tabla de 40 objetos, orden del primer nivel, Tunneller en nivel 4, costes/puntos crecientes y correspondencia con las reglas DM. Recompilado y pasando (`out64\test-dm-rules.exe`, salida 0). Compilación completa con `Recompilar-DM.cmd --batch` y SHA-256 desplegado coincidente con `out64\keeperfx.exe`.
- Pendiente: comprobación visual en partida DM nueva (que la primera investigación sea Entrenamiento y luego Taller/Sight of Evil, que el oro baje al iniciar, que el banderín muestre nombre y porcentaje, que trampas/puertas queden en «?» hasta investigarlas y que la IA investigue sola). Observar el ritmo de la IA antes de definir diferencias por dificultad.

### Fase 6 · Ventana de Biblioteca y Taller

Categoría: interfaz de juego.

- Reutilizar la ventana Library Upgrades adaptada a DM: todos los objetos investigables visibles con nombre, tooltip y coste aunque no se posean; pie con investigación actual y barra; clic en «?» para elegir prioridad; textos sin «research books»; reparto de bibliotecarios definido.
- Trampas y puertas: la Biblioteca abre su habilitado y el Taller las fabrica y sube de nivel. Reutilizar la ventana del Taller solo si hace falta.

Cierre: el árbol completo se puede consultar y elegir desde la ventana, sin objetos «?» mudos y sin rastros de libros.

Estado de la fase 6 al 29/12/2026

Implementada, compilada y desplegada en `C:\Games\EndlessKeeper-DM\x64\EndlessKeeper.exe`. Prueba visual en partida local con renderizado por software a 1024 × 768. Se comprobó la descripción del Taller, el cambio de prioridad de Entrenamiento a Taller, la paginación y las vistas de mejoras. Queda por observar en partida el avance con bibliotecarios, el cambio tras un pago y el paso automático a mejoras al terminar todas las investigaciones.

- La ventana de la Biblioteca en DM abre Investigación. Muestra las tecnologías configuradas para investigar en esta partida en páginas de 14 fichas, con icono, nombre, nivel, oro, descripción y puntos. Conserva visibles las ya investigadas. El pie muestra la tarea actual, el porcentaje y la barra.
- Un clic en «?» sustituye una investigación aún sin pagar. Si la actual ya se pagó, se conserva el progreso y la selección pasa al primer lugar de la cola. Otro clic en esa selección restaura el orden automático. La prioridad se guarda por reino y se envía mediante la orden de enfoque existente.
- Todos los bibliotecarios trabajan en desbloqueos antes de dedicar tiempo y oro a mejoras. La pestaña Mejoras permite elegir el objetivo y activar o desactivar las mejoras. El Taller fabrica y mejora puertas y trampas desbloqueadas por la Biblioteca.
- La prueba de reglas cubre el cambio inmediato, la prioridad después del pago, la sustitución y cancelación de la prioridad, los índices inválidos y la conservación de los puntos y del pago.

### Fase 7 · Limpieza visual de Endless en DM

Categoría: interfaz de juego.

- Ocultar en DM paneles y avisos de Pentagrama, nivel de jugador, Campeón, Keepsakes e Inventario, social, perfil, desbloqueos por libros y ofertas de lore.
- No implementar comercio, social ni treguas.

Cierre: una partida DM no muestra ningún panel, aviso ni botón de Endless.

### Fase 8 · Cierre y no regresión

Categoría: pruebas.

- Prueba de aceptación completa: iniciar sin nada, cavar, primer oro, cuatro salas, investigar, crear ejército, pelear y ganar o perder.
- Comprobar en pantalla lo pendiente de las Fases 1 a 4 del roadmap.
- Abrir una partida Endless y una clásica y confirmar que no cambiaron.

Cierre: bucle DM completo funciona y el juego normal queda intacto.

Quedan fuera de la primera versión: online activo (solo se deja preparada la base), objetos especiales Armagedón y Destroy Walls, eventos opcionales y mapas nuevos.

## Fase 1 · Duelo individual

Nota: donde estas fases choquen con lo acordado en «Decisiones para la primera versión jugable» y «Plan de cierre», prevalece lo acordado (inicio limpio, oro configurable, Biblioteca como árbol de investigación, criaturas sin círculos).

- Un jugador y una IA activa desde el inicio. Se puede elegir su estilo.
- Arena de 64 × 64 con niebla, bases simétricas, portal y cuatro bloques de gemas por reino. El terreno libre es tierra excavable. El perímetro queda cerrado.
- Tecnologías y criaturas disponibles desde el inicio. Se mantienen los requisitos de salas. Sin expediciones ni túneles de criaturas salvajes.
- Cada jugador ve únicamente su propia Llamada a las armas en la mazmorra y en ambos mapas.
- Gana el último corazón en pie. Si caen ambos en el mismo turno hay empate. La simulación se detiene y el resultado permite volver al menú. Sin reaparición.

### Comprobación en Windows

Las pruebas de reglas están en `tests/world_gen/deathmatch_rules.c`. Queda por comprobar en pantalla lo siguiente.

1. Iniciar un duelo nuevo, destruir el corazón rival y volver al menú con el botón.
2. Iniciar otro duelo, perder el corazón propio y volver con Intro o Esc sin recibir la opción de reaparecer.
3. Verificar que la IA ataque sin que aparezca su bandera ni sus círculos. Lanzar una llamada propia y comprobar que sí se ve.
4. Comprobar que la zona libre sigue siendo excavable tras varias noches y que no se ofrece enviar exploradores.
5. Abrir una partida normal y confirmar que mantiene sus reglas y controles.

## Fase 2 · Todos contra todos en local

- El menú permite de una a siete IA. El estilo elegido se aplica al grupo. El jugador conserva el rojo y el botón de sorteo cambia los colores de los rivales.
- La vista previa y el juego comparten la distribución de bases. Cada reino tiene portal, cuatro bloques de gemas y los recursos iniciales de la pestaña Economía. El lado del mapa mide 64 casillas para dos a cuatro reinos, 96 para cinco o seis, 112 para siete y 128 para ocho.
- Las bases se cargan desde el inicio. Los marcadores del mapa y minimapa indican la ubicación inicial sin revelar el terreno ni el ejército. Al caer un rival se retira su marcador. La IA puede buscar otro corazón aunque quede lejos.
- La partida termina cuando cae tu corazón o cuando ya no quedan rivales vivos. El empate requiere que todos los corazones restantes caigan en el mismo turno.

### Vista de depuración

En DM individual, F9 muestra la arena y las criaturas para observar a las IA. Pulsa F9 de nuevo para restaurar la niebla. El cambio es visual y no concede exploración permanente. La vista se reinicia al salir de la partida.

### Pendiente de comprobar en pantalla

1. Crear una partida con siete IA. Comparar los siete marcadores y sus colores con la vista previa y comprobar la niebla.
2. Destruir una base y comprobar que quedan seis rivales y la partida sigue. Verificar la victoria al eliminar al último y la derrota al perder el corazón propio.
3. Iniciar un nuevo duelo y comprobar que la partida anterior no deja marcadores ni bajas.

## Fase 3 · Reglas del menú de DM

- Selección individual o por categoría de criaturas del portal, salas, hechizos, puertas, trampas y eventos. Aplicar conserva los cambios para la partida nueva. Cancelar los descarta.
- El ciclo de luz se puede desactivar sin detener el calendario. Terremotos controla la sacudida de la cámara. El Señor de la Tierra forma parte de los jefes. Las manadas pueden abrir túneles si se activan.
- Se omite la notificación de objetivos en DM. Queda pendiente la prueba en pantalla.

## Fase 4 · Información durante la partida

- El minimapa y la pestaña de información muestran la población actual y el límite de atracción del portal.
- Las banderas de las salas propias indican salud, capacidad usada y total cuando corresponde, y eficiencia. En la biblioteca y el taller, los trabajadores se cuentan aparte del espacio para libros y cajas. Los porcentajes de investigación, fabricación y mejora son compartidos por las salas del mismo tipo.
- Al consultar o poseer una criatura se ven el nivel actual, el máximo de la criatura y la experiencia que falta. Si alcanza el límite de entrenamiento, se muestra el tope vigente.
- Pendiente de revisar en pantalla en Windows.

## Siguiente fase

5. Integrar DM en el multijugador existente. Cada persona que entra sustituye a una IA hasta completar ocho reinos. Desactivar el asistente por defecto y ocultarlo durante la partida. Permitirlo solo desde la configuración de DM con una advertencia sobre la ventaja que proporciona.

Para más adelante quedan otros mapas, facciones humanas neutrales y portales adicionales. La posible bonificación de diez criaturas por portal requiere equilibrar primero el acceso desde cada base.

## Resultado y vida del corazón · 2026-12-29

- En victoria, derrota o empate se oculta la interfaz de partida, incluida la mano, y se suprime el aviso de espera del servidor. El cursor del menú sigue activo.
- Los corazones visibles del jugador y de las IA muestran una barra fina y continua y los puntos de vida actuales y máximos del motor. El color pasa de verde a amarillo al 50 % y a rojo al 25 %.
- En DM cada golpe reinicia la espera de 200 turnos. Al cumplirse, el corazón recupera un 1 % de su vida máxima y repite cada 40 turnos (10 y 2 segundos a 20 turnos/s). No revive corazones destruidos.
- Compilación y pruebas de reglas correctas. Pendiente validar en pantalla las barras y el cierre de partida, incluido esperar más de tres segundos antes de volver al menú.

## Ajustes reportados en pruebas

1. **Inicio de partida DM.** Tanto el jugador como las IA empiezan sin portal conquistado, sin acceso excavado a las gemas y sin salas económicas ya construidas.

2. **Investigación en DM: la Biblioteca como puerta de entrada (prioridad alta).** Orden de trabajo:
   1. **Cerrar habilitado frente a investigado.** Hoy el menú DM marca todo lo elegido como `WgrH_Unlocked` (disponible de golpe). Debe separarse en tres estados por objeto: Ausente, Presente sin investigar ("?") y Presente e investigado desde el inicio. Por defecto, lo seleccionado queda como Presente sin investigar (`WgrA_On | WgrH_Researched`).
   2. **La Biblioteca como único árbol tecnológico.** Similar a la torre de tecnología de Seven Kingdoms o la universidad de Age of Empires II: la Biblioteca investiga salas y hechizos, ordenados por niveles 1 a 5. El Taller fabrica las trampas y puertas cuya investigación abre la Biblioteca. Sin libros: la Biblioteca desbloquea directamente las investigaciones.
   3. **Investigación con coste.** Además del tiempo de bibliotecarios, investigar debe costar oro y exigir Biblioteca (y Taller cuando corresponda). La IA también debe investigar o seguir el ritmo del jugador, no disponer de todo desde el inicio.
   4. **Kit inicial coherente.** Con el inicio limpio, Tesoro, Guarida, Granja (o equivalentes no-muertos) y Biblioteca deben ser construibles desde el inicio; el resto queda como "?" investigable. Las criaturas siguen saliendo del portal según la selección del menú DM.
   5. **Granulado por skill.** Una vez cerrada la base de habilitado/investigado, revisar hechizo por hechizo. Primer caso: Sight of Evil (el radar), investigable y con coste por lanzamiento, pero con un radio inicial considerable en DM en vez del nivel 1 pequeño actual; el radio ampliado también puede aplicar al área revelada inicial si se decide.
   6. **Ventana de la Biblioteca (reutilizar la actual, adaptada a DM).** Hoy la ventana Library Upgrades sirve para subir de nivel lo que ya se posee; los objetos no poseídos son iconos "?" mudos y no clicables, y la investigación de objetos nuevos es automática según `config/fxdata/rules.cfg` [research] (Taller bastante tarde). En DM se modifica esa misma ventana, sin crear otra:
      - Mostrar todos los objetos investigables como slots visibles con nombre, tooltip y coste aunque no se posean, en vez de "?" mudo.
      - Pie de la ventana con lo que se investiga y su barra, igual que "Levelling:" (por ejemplo, "Investigando: Puente 40%").
      - Clic en un "?" para elegir prioridad de investigación; si no, orden automático de DM.
      - Cambiar los textos de "research books" y definir cómo se reparten los bibliotecarios entre investigar y levelar.
      - Primer paso mínimo, antes de tocar la ventana: banderín de la Biblioteca con el nombre del objeto investigado en vez de solo `Inv. NN%` (por ejemplo, `Inv. Puente 37%`) y orden de investigación propio para DM con Entrenamiento y Taller primero. Después se adapta la ventana como árbol tecnológico.

## Decisiones para la primera versión jugable

1. **Objetos fijos del menú DM.** La Biblioteca no es quitable. Tesoro, Guarida y Granja también quedan fijas como salas iniciales. Si se apaga el Taller, las trampas y puertas se apagan con él y el menú lo avisa de forma destacada.
2. **Inicio de partida.** En Economía, el jugador elige su oro y sus diablillos iniciales. Cada IA empieza con el doble de ambos valores. Por defecto, el jugador recibe 4000 de oro y 13 diablillos y cada IA recibe 8000 y 26. Las salas iniciales mantienen su coste normal. Todos los reinos deben descubrir las gemas y conquistar su portal.
3. **Coste y reparto de la investigación.** Investigar cuesta oro, se paga al iniciar cada investigación y el coste sube por nivel. Una sola tarea a la vez: primero los "?" y luego los niveles, como hoy. Idea futura: más bibliotecarios aceleran la investigación, y el tipo y nivel de la criatura que investiga también modifican la velocidad.
4. **Trampas y puertas.** La Biblioteca abre su habilitado; el Taller las fabrica y las sube de nivel. Se reutiliza la ventana actual del Taller, modificada solo si es necesario.
5. **Orden de investigación (lista aprobada).** Las salas fijas desde el inicio siguen siendo Tesoro, Guarida, Granja y Biblioteca.
   - Nivel 1: Entrenamiento, Taller; Sight of Evil, Call to Arms; Alarm Trap; Wooden Door.
   - Nivel 2: Puente, Puesto de Guardia; Speed Monster, Heal; Poison Gas Trap; Braced Door.
   - Nivel 3: Barracones, Prisión; Must Obey, Protect Monster, Lightning Strike; Lightning Trap, Boulder Trap; Iron Door.
   - Nivel 4: Cámara de Tortura; Conceal Monster, Hold Audience, Rebound, Cave-In, Create Tunneller; Lava Trap, Word of Power Trap; Magic Door.
   - Nivel 5: Templo, Cementerio; Slow, Flight, Freeze, Chicken; Sentry Trap, Demolition Trap, Ballista; Secret Door, Midas Door.
   - Hold Audience queda dentro, en nivel 4, por lo fuerte que es con varios rivales.
6. **IA.** Debe investigar y dejar de copiar los desbloqueos del jugador. En esta primera versión no se define si comparte lista, coste y orden ni si tiene retraso por dificultad: se implementa lo básico y se observa cómo se comporta tras los cambios antes de complicarla.
7. **Objetos vetados y toggles muertos.** Vision, Enfermedad, Bomba de Tiempo, Sala de Carroñeros, incursiones, asedios, jefes y demás eventos muertos quedan en el menú DM como entradas deshabilitadas, sin opción a elegirlos, para esta primera versión. Más adelante se estudiará si conviene activarlos igual que Armagedón.
8. **Criaturas sin círculos.** En DM ningún círculo aplica. Toda criatura seleccionada en el menú puede salir del portal desde el inicio si cumple sus requisitos originales de salas y atracción y respeta el límite de población (30 actual). Todos los reinos deben descubrir y conquistar el portal. Corregir `world_progress_growth_waits`, que hoy hace esperar al Dragón según el círculo alcanzado.
9. **Libros.** Bloquear la caída de libros al destruir un guardián y los que traen las razzias. Nada de investigación por libros.
10. **Prueba de aceptación.** Iniciar sin nada, cavar, obtener el primer oro, construir las cuatro salas, investigar, criar ejército, pelear y ganar o perder. Es el bucle básico de un RTS y la partida normal no debe cambiar.
11. **Autoguardado.** En esta primera versión queda solo desactivado en DM. No se guarda en otra lista ni se mezcla con los mundos Endless.
12. **Acceso desde el menú principal.** El botón Deathmatch sale de la pantalla de Crear mundo y pasa al menú de inicio como «DeathMatch MOD». Dentro tiene dos botones: Singleplayer, que muestra lo que ya existe (lobby, configuración y partida actual), y Multiplayer, deshabilitado por ahora. El resto de botones del menú principal no cambia.

## Ideas sin prioridad

- **Armagedón como objeto especial del menú DM.** Disponible en una sección de objetos especiales, seleccionable y desactivada por defecto. Debe quedar claro en su etiqueta qué ocurre: todas las criaturas (de todos los jugadores, IA y futuros usuarios online) son teleportadas al corazón de quien lo invoca, el mapa se revela a todos, no nacen criaturas nuevas en el portal y no se pueden recoger criaturas. No debe estar disponible al inicio: solo tras cierto tiempo de partida y con un coste de nivel de late game, pensado como último recurso (en DM el oro es infinito, así que el coste debe ser alto de verdad). El código actual no bloquea las órdenes ni el control de las criaturas, solo recogerlas; al terminar, quien no tenga criaturas activas pierde.
- **Destroy Walls como objeto especial del mismo grupo.** Misma lógica que Armagedón: seleccionable en la sección de objetos especiales del menú DM y con etiqueta clara de lo que hace (rompe un área de 3x3 de muros fortificados y tierra, con coste por uso). Similar pero no tan imposible: sirve de contrapeso si alguien se encierra en su fortaleza, así que debe llegar antes y costar menos que Armagedón. No disponible desde el inicio, solo tras cierto tiempo o con requisitos, y con coste alto pero pagable. No rompe muros de aliados.
