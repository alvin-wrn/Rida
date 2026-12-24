<p align="center"><img src="assets/logo.svg" width="110" alt=""></p>

<h1 align="center">Rīdā</h1>

<p align="center"><b>Lee a solas, o trae tu propio agente de IA.</b><br>
Pregunta por cualquier pasaje, ecuación o ilustración sin salir de la página.</p>

<p align="center">Un lector de documentos ligero para Windows, escrito desde cero en C99.<br>
EPUB, PDF, DjVu, Word, Markdown y HTML. Sin librerías, sin frameworks, sin entorno de ejecución.</p>

<p align="center"><a href="#descargar">Descargar</a> · <a href="docs/tour.es.md">Recorrido</a> · <a href="#compilar">Compilar</a> · <a href="#crear-complementos">Crear complementos</a> · <a href="README.md">English</a></p>

![Una pregunta sobre una ecuación, que un modelo responde en la página; la siguiente la responde otro, que continúa desde ahí](docs/images/agents.gif)

<p align="center"><sub>Una conversación, dos modelos: el segundo continúa lo que dijo el primero. Sus respuestas son reales; las esperas están acortadas.<br>
Funciona con el agente que ya usas, como Claude Code, Codex o Antigravity, y está desactivado hasta que tú lo activas. <a href="docs/ai-mode.es.md">Cómo funciona</a></sub></p>

## Descargar

**[Descargar Rīdā](https://github.com/alvin-wrn/Rida/releases/latest/download/Rida.exe)**: un
solo archivo de 1,9 MB para Windows de 64 bits, sin nada que instalar. A partir de ahí se
actualiza sola, o solo te avisa, como prefieras. Todas las versiones están en
[Releases](https://github.com/alvin-wrn/Rida/releases).

Windows puede avisar de que «protegió su PC», porque el programa no está firmado. Se
abre con *Más información > Ejecutar de todas formas*. Lo compila GitHub a partir del
código que ves aquí; también puedes [compilarlo tú](#compilar).

## Qué hace

![Biblioteca](docs/images/library.png)

- **Abre** EPUB 2 y 3, PDF, DjVu, Word (docx), Markdown (con fórmulas en LaTeX) y HTML. Cada formato es un
  complemento; solo descargas los que usas.
- **Rápido.** Los archivos se abren leyendo su índice, no su contenido. Las
  páginas se dibujan por partes en otros hilos, y solo lo que está en pantalla.
  Usa la tarjeta gráfica que más conviene, la que elijas o el procesador.
- **Encuentra tus documentos** en las carpetas que elijas o en todo el equipo,
  sin las que dejes fuera.
- **En orden.** Portadas o una lista con las columnas que elijas, colecciones propias,
  filtros por colección, estado, etiqueta y tipo, varios documentos a la vez y
  una papelera por si te arrepientes.
- **A tu gusto.** Color de la hoja, contraste, brillo y calidez; cualquier fuente,
  también las que añadas; una o dos páginas, desplazando o página a página. Los libros
  de texto adaptable pueden desplazarse sin cortes o como páginas separadas.
- **En compañía.** Con el [AI Mode](docs/ai-mode.es.md), desactivado hasta que tú lo activas,
  tu agente de IA ve la página, el texto que seleccionas y lo que señalas, también en
  libros escaneados. Déjale solo mirar, o también participar: pregunta sobre un pasaje o
  una parte de la página, y te responde al lado, con fórmulas, tablas y código si hace
  falta, subraya y deja notas.
- **Tu lector predeterminado, si quieres.** Ajustes muestra qué abre cada formato y te lleva
  a la página de Windows donde se elige.
- **Recuerda.** Posición, marcadores, subrayados, notas y tiempo de lectura. Todo
  se queda en tu equipo, y los subrayados siguen a su texto si el archivo cambia.
- **Ampliable.** Temas, idiomas, formatos y extensiones se buscan, instalan,
  actualizan y desactivan desde la propia aplicación, y se guardan en la carpeta
  que elijas.

| | |
|---|---|
| ![Índice](docs/images/reader-contents.png) | ![Estilo de lectura](docs/images/reader-style.png) |
| Índice plegable, marcadores y subrayados | Colores, luz, disposición y texto |
| ![Dibujo](docs/images/reader-draw.png) | ![Citas](docs/images/quotes.png) |
| Dibuja sobre cualquier página | Listas de citas de todos tus documentos |
| ![Búsquedas web](docs/images/reader-web.png) | ![Carpetas](docs/images/browser.png) |
| Tus propias búsquedas web | Un explorador que enseña lo que hay dentro |
| ![AI Mode](docs/images/reader-ai.png) | ![Estadísticas](docs/images/statistics.png) |
| Pregunta a tu agente de IA sobre un pasaje, en la página | Qué lees y cuándo, solo para ti |

Todas las vistas, una a una: [recorrido por Rīdā](docs/tour.es.md).

## Conviene saber sobre el AI Mode

- **En la aplicación ChatGPT, usa Codex y no un chat de ChatGPT.** El chat ejecuta sus comandos
  aislados, sin red, ni siquiera hacia tu propio equipo: es un límite de ese programa y no de la
  conexión. Codex sí puede conectarse, según sus permisos, y por MCP pueden los dos:
  [cómo hacerlo](docs/ai-mode.es.md#chatgpt-y-codex). Otros agentes que usan una terminal,
  como Antigravity o Claude Code, se conectan solo con el prompt.
- **Lo que tarde una respuesta depende de tu agente.** Tu pregunta le llega al momento, porque
  todo ocurre dentro de tu equipo. Si tarda, es que está pensando, o leyendo más del libro
  para responderte mejor.
- **Varias cajas, una conversación.** Detrás de todas está el mismo agente en la misma sesión.
  Pregúntale en una nueva por «lo anterior» y por lo general sabrá de qué hablas; eso depende
  del agente. También puedes seguir con otro distinto: recibe lo que se habló antes en esa caja.
- **Despídete antes de cerrarlo:** «¡Gracias por todo! Aquí terminamos por hoy. Deja de escuchar y cierra
  el servidor y todo lo que hayas abierto». Así termina bien lo que empezó. El servidor de Rīdā se
  cierra solo, con Rīdā.

Todo sobre él: [AI Mode](docs/ai-mode.es.md).

## Por qué sin dependencias

Un EPUB es una página web metida en una caja, y lo habitual es incluir un navegador
entero con el lector. Rīdā tiene su propio motor, con lo que usan los documentos y
nada más: sin scripts, sin red y sin animaciones. Lo mismo pasa con el PDF, las
fuentes, las imágenes y la interfaz. El programa ocupa alrededor de 1,9 MB, y todo
lo que hace se puede leer en este repositorio.

Qué funciona de CSS, qué no y por qué: [docs/css-support.md](docs/css-support.md) (en
inglés).

## Teclas

| Tecla | Hace |
|---|---|
| Ctrl+O, Ctrl+L, Ctrl+, | abrir un archivo, biblioteca, ajustes |
| Ctrl+F, F3, Mayús+F3 | buscar, siguiente, anterior |
| Ctrl+A, Ctrl+C | seleccionar todo, copiar |
| Ctrl+D | poner un marcador |
| Ctrl+B, Ctrl+T | panel lateral, estilo de lectura |
| Ctrl+G | ir a una página |
| Alt+Izquierda, Alt+Derecha | volver a donde estabas antes de seguir un enlace, y otra vez adelante; también los botones laterales del ratón |
| Rueda, pulsada | desplazarse alejando el ratón de ese punto |
| Ctrl+rueda, Ctrl+0 | zoom o tamaño del texto, tamaño normal |
| Espacio, Av Pág, flechas | moverse |
| F11 | pantalla completa |
| En la biblioteca: flechas, Intro | elegir un documento, abrirlo |
| Ctrl+clic, Mayús+clic, Ctrl+A | elegir varios, un tramo, todos |
| F2, Supr | cambiar el nombre, eliminar |

Las extensiones añaden las suyas: Ctrl+M guarda una nota, Ctrl+Q una cita y
Ctrl+Mayús+D dibuja.

## Privacidad

No hay cuentas, y no se mide ni se envía nada. Rīdā usa la red para leer el catálogo
de complementos y saber si hay una Rīdā más nueva (al abrirse y una vez al día; cada cosa
se puede desactivar), para mostrar las páginas de los complementos y para descargar los que
instalas y las versiones nuevas. Las búsquedas web
se abren en tu navegador, y solo cuando pulsas el botón. Si activas el
[AI Mode](docs/ai-mode.es.md#privacidad), programas tuyos en este equipo pueden ver lo que
lees, y lo que hagan con ello depende de ellos.

## Cómo se hace

El desarrollo de Rīdā lo dirige un programador humano con experiencia real tanto en
desarrollo web como en desarrollo nativo con C, que decide qué se hace, cómo debe funcionar
y qué está a la altura. La escritura del código se delega en agentes de inteligencia
artificial.

## Compilar

Hace falta [WinLibs](https://winlibs.com) o cualquier otro GCC de MinGW-w64 en el
PATH.

```
build.bat
build\release\Rida.exe
```

`build.bat debug app`, `build.bat pdf` o `build.bat tests` compilan solo eso. Los
programas de `build\release\tests` comprueban todo lo que se puede comprobar sin una
ventana.

## Crear complementos

Las guías están en inglés:

| | |
|---|---|
| [Temas e idiomas](docs/themes-and-languages.md) | un archivo JSON, sin programar |
| [Extensiones](docs/extensions.md) | una DLL que reacciona a lo que pasa y añade órdenes, vistas, dibujos y ajustes |
| [Referencia de la API](docs/api-extensions.md) | cada evento, función y control |
| [Formatos](docs/formats.md) | una DLL que enseña a Rīdā a abrir algo nuevo, con su referencia |
| [Cómo publicar](docs/publishing.md) | un pull request; el resto es automático |

## Licencia

[MIT](LICENSE)

## Apoyar el proyecto

Rīdā es gratis y no reserva nada para quien paga. Si te resulta útil y quieres
apoyar su desarrollo, puedes hacerlo en Patreon. Siempre se agradece, nunca se
espera. ♡

[![Apóyame en Patreon](https://img.shields.io/badge/Ap%C3%B3yame%20en-Patreon-C37B52?style=for-the-badge&logo=patreon&logoColor=white)](https://www.patreon.com/c/alvin_wrn)

## Otros proyectos

Cuando considero que un proyecto está listo para usarse, lo comparto en Twitter, por si te interesa.

[![Sigue a @alvin_wrn en X](https://img.shields.io/badge/Seguir-%40alvin__wrn-C37B52?style=for-the-badge&logo=x&logoColor=white)](https://x.com/alvin_wrn)
