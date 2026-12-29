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

## Siguientes fases

1. Ampliar hasta ocho reinos en guerra, primero en local. Distribuir bases y recursos con distancias equilibradas, colores aleatorios distintos y marcadores de posición que respeten la niebla. Verificar que destruir una base intermedia no termine la partida.
2. Añadir al menú selectores de criaturas, tecnologías y trampas con sus iconos, casillas individuales y opciones para marcar o desmarcar todo. Separar los eventos como día y noche, terremotos y Señor de la Tierra.
3. Mostrar población actual y máxima, ocupación y avance en las banderas de las salas. Revisar si ya se muestran el nivel máximo de cada criatura y la experiencia restante antes de añadir indicadores.
4. Integrar DM en el multijugador existente. Cada persona que entra sustituye a una IA hasta completar ocho reinos. Desactivar el asistente por defecto y ocultarlo durante la partida. Permitirlo solo desde la configuración de DM con una advertencia sobre la ventaja que proporciona.

Para más adelante quedan otros mapas, facciones humanas neutrales y portales adicionales. La posible bonificación de diez criaturas por portal requiere equilibrar primero el acceso desde cada base.
