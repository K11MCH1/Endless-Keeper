# Deathmatch para Windows

Los cambios de esta rama se activan únicamente en partidas DM. Se conservan las reglas, la generación, los menús y las partidas guardadas de los demás modos. El menú de DM usa una configuración propia.

## Fase 1 · Duelo individual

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
- La vista previa y el juego comparten la distribución de bases. Cada reino tiene portal, cuatro bloques de gemas, 13 diablillos y 40 000 de oro. El lado del mapa mide 64 casillas para dos a cuatro reinos, 96 para cinco o seis, 112 para siete y 128 para ocho.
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
