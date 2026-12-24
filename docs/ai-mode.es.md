# AI Mode: leer en compañía

Con el AI Mode activado, el agente de IA que ya usas lee contigo: *qué quiere decir
este párrafo*, *mira esta figura*, *de qué iba este capítulo*. No hace falta que
copies nada, y no controla tu equipo. [English](ai-mode.md).

Hay dos modos, y está desactivado hasta que eliges uno:

| Modo | Qué hace tu agente | Dónde habláis |
|---|---|---|
| **Solo mirar** | Ve lo que lees | En su propia ventana |
| **Participar** | Además subraya, deja notas, lee en voz alta y te responde | En la página, junto al texto |

## Activarlo

1. *Ajustes > AI Mode*, y elige *Solo mirar* o *Participar*.
2. Pulsa *Copiar el prompt* y pégalo en el chat de tu agente. Lleva la dirección, la
   contraseña y todo lo que el agente necesita para empezar.
3. Abre un documento y pregunta.

Sirve cualquier agente que pueda usar una terminal, o hacer peticiones HTTP, **en
este equipo**: Claude Code, Codex, Gemini CLI, un agente dentro de tu editor... Uno
que solo vive en una página web o en el móvil no puede llegar a tu equipo.

El prompt sirve también los días siguientes, hasta que pulses *Nueva contraseña*.
Cada vez que quieras compañía, pégalo en una conversación nueva.

### La otra forma: MCP

Si tu programa admite servidores MCP locales, conéctalo una vez y no te harán falta
ni el prompt ni la contraseña. Está al final de la misma página de ajustes:

| Programa | Cómo |
|---|---|
| Claude Code | *Copiar el comando* y pegarlo en una terminal |
| Claude Desktop | *Copiar la configuración* y añadirla a `claude_desktop_config.json` (*Settings > Developer > Edit config*). Después, vuelve a abrir el programa |
| ChatGPT (la aplicación de Windows) y Codex | *Copiar para ChatGPT y Codex* y añadirlo al final de `config.toml`, en la carpeta `.codex` de tu usuario. Después, vuelve a abrir el programa |
| Otros | Un servidor local («stdio»): el comando es `Rida.exe` y su argumento, `--mcp` |

Con la aplicación ChatGPT, lee antes [ChatGPT y Codex](#chatgpt-y-codex).

Si mueves `Rida.exe` de carpeta, vuelve a conectarlo. Para hablar en la página, pídele
que se quede escuchando: «acompáñame en Rīdā y quédate escuchando».

## Solo mirar

Hablas en la ventana de tu agente, y él mira tu pantalla cuando preguntas. «Esto»
es, por este orden:

1. **la parte que has enmarcado**: mantén <kbd>Alt</kbd> y arrastra sobre la página,
   o usa el botón de la barra inferior. Para figuras, fórmulas y libros escaneados.
   Se queda hasta que pulsas su cruz;
2. **el texto que has seleccionado**;
3. **donde estaba el ratón**, aunque hayas ido a la otra ventana a escribir.

También puedes pedirle que te siga mientras lees.

## Participar

### Preguntar en la página

- **Sobre un texto:** selecciónalo y pulsa la estrella, o <kbd>Ctrl</kbd>+<kbd>E</kbd>.
- **Sobre una parte de la página:** mantén <kbd>Alt</kbd> y arrastra, o usa el botón
  de la barra inferior.
- **Sobre toda la página:** *Preguntar*, en las conversaciones del panel lateral, o
  con el botón derecho.

Se abre una caja al lado. Escribe, o elige una de las preguntas habituales.
<kbd>Intro</kbd> envía, y <kbd>Mayús</kbd>+<kbd>Intro</kbd> cambia de línea. La caja
dice qué hace tu agente:

| Ves | Significa |
|---|---|
| Un punto encendido, *Escuchando* | Recibe al momento lo que escribas |
| Un punto encendido, *Pensando*, y tres puntos que rebotan donde irá la respuesta | Tiene tu pregunta y prepara la respuesta |
| Un punto encendido, *Trabajando en ello* | Consulta algo en Rīdā, sin una pregunta tuya |
| Un punto gris, *Te sigue* | Ve por dónde vas, pero no recibe preguntas |
| Un punto gris, *No está escuchando* | La pregunta espera a que vuelva. Si se ha parado, dile en su chat que siga escuchando |

La caja se abre en el margen de la página o, si no hay sitio, junto a aquello por lo que
preguntas, sin taparlo. **Arrástrala por la parte de arriba** para ponerla en otro lugar; con
un doble clic ahí vuelve a su sitio. Con la caja cerrada, los puntos rebotan en el globo de la
página y en la lista del panel lateral, y la marca de arriba de la ventana lleva un punto
encendido mientras haya un agente conectado. Si en cinco minutos no hay respuesta,
los puntos se paran y la caja lo dice.

### Cuánto tarda una respuesta

Depende de tu agente, no de la conexión. Tu pregunta le llega al momento, porque todo ocurre
dentro de este equipo. A partir de ahí, él decide cómo trabajar: puede responder con lo que
tiene delante, o leer antes varios capítulos para responderte mejor, y eso puede llevar desde
segundos hasta minutos. Un modelo más rápido, o con menos esfuerzo de razonamiento, contesta
antes. Si tienes prisa, díselo: «respóndeme en breve, sin mirar el resto del libro».

### Varias cajas, una conversación

Cada caja trata de un lugar, pero detrás de todas está el mismo agente, en la misma sesión.
Puedes preguntar por una fórmula, abrir otra caja dos páginas después y decir «¿qué relación
tiene con lo anterior?»: por lo general lo sabrá, aunque la caja parezca nueva. Depende del
agente, de cuánto recuerde dentro de una sesión, y no de Rīdā.

**Puedes seguir con otro agente** en una caja que empezaste con uno distinto. Cada mensaje
conserva el nombre de quien lo escribió, y la caja toma el del último. Con tu pregunta, el
nuevo recibe los últimos 12 mensajes de esa caja, sean de quien sean, y puede leer los
anteriores y las demás cajas del documento. No recibe lo que hablaste fuera de Rīdā, en la
ventana del otro agente. Si quieres que mire más atrás, díselo: «lee todo lo que hemos hablado
en este documento».

### Al terminar

Despídete antes de cerrar nada: «¡Gracias por todo! Aquí terminamos por hoy. Deja de escuchar
y cierra el servidor y todo lo que hayas abierto». Así tu agente puede terminar bien lo que
empezó: el comando con el que escucha y, si creó uno, su propio servidor. Si cierras su
programa sin más, algo de eso puede quedarse funcionando.

El servidor de Rīdā es otra cosa, y no tienes que ocuparte de él: se cierra con Rīdā, o al
desactivar el AI Mode, y a quien estuviera escuchando se le avisa.

### Lo que deja

- **Marcas** en sus propios colores. El globo abre la conversación, y un punto indica
  que hay algo que no has leído.
- **Respuestas con su formato**: listas, tablas, código y fórmulas, como una derivación paso
  a paso. Una fórmula demasiado ancha se puede desplazar de lado, y al copiar obtienes su
  LaTeX. Una que no se entiende, o que está incompleta, lleva un pequeño aviso al lado, y tu
  agente se entera para poder corregirla. Tú también puedes escribir fórmulas, entre `$`. Las imágenes no se cargan, y un
  enlace enseña su dirección antes de pulsarlo.
- **Respuestas para elegir**, cuando las ofrece, con un clic.
- **Pasajes** debajo de una respuesta: pulsa uno para ir allí. La flecha de la barra
  inferior te trae de vuelta.
- **Todo junto**, en el panel lateral, pestaña *Conversaciones con tu agente*. Desde
  ahí puedes copiarlo todo, o quitar de una vez lo que han marcado los agentes.

Si te gusta una de sus marcas, el marcador de su caja la guarda como un subrayado
tuyo. Lo que quitas se puede deshacer durante un momento.

### Qué le permites

| Permiso | Si lo desactivas |
|---|---|
| Hablar primero | Se le pide que espere tus preguntas |
| Llevarte a un sitio | Te dice dónde está, y no mueve tu página |
| Leer en voz alta | Solo escribe |
| Tus notas | No ve lo que has subrayado y escrito |
| Tu biblioteca | No ve qué otros documentos tienes |

El primero es una petición al agente; los otros cuatro los hace cumplir Rīdā. Tus
subrayados se pueden seguir viendo en una imagen de la página.

## Dónde están las conversaciones

En este equipo, en la carpeta `companion` del perfil de Rīdā, un archivo por cada
documento, aparte de tus notas. Siguen ahí cuando vuelves a abrir el documento,
también con el AI Mode desactivado, y van con él si le cambias el nombre en Rīdā. Al
quitarlas en el panel lateral se quitan del disco.

## Privacidad

- Está **desactivado** hasta que tú lo activas.
- Rīdā no envía nada a internet para esto. Solo responde a programas de este equipo,
  y solo con la contraseña. No se puede llegar desde otros equipos, ni desde una
  página web abierta en tu navegador.
- **Lo que lea el agente puede ir a los servidores de su empresa**, con sus
  condiciones. Tenlo en cuenta antes de abrir un documento privado con el modo
  activado.
- Con la contraseña entra cualquier programa de este equipo. No pegues el prompt donde
  otros puedan leerlo. *Nueva contraseña* echa a quien tenga la anterior.
- Nunca puede cambiar tus documentos ni tus propias notas, abrir o eliminar nada, ni
  ver otros programas.
- Mientras está activado hay una marca arriba en la ventana. Brilla cuando se lee
  algo, y al pulsarla te lleva a los ajustes.
- Al desactivarlo deja de compartir al instante, también lo que estuviera a medias.

## ChatGPT y Codex

**En resumen: en la aplicación ChatGPT, usa Codex y no un chat de ChatGPT.** Sirve el mismo
prompt, y responde en la página como cualquier otro agente. Lo que decide es el permiso que
tiene.

Un chat de ChatGPT ejecuta sus comandos
[aislados](https://learn.chatgpt.com/docs/agent-approvals-security), sin red, y desde ahí no se
llega ni a este mismo equipo. Por eso ChatGPT dice que no puede conectarse mientras Rīdā
dice que nadie ha preguntado: los dos tienen razón. Es un límite de ese programa. Otros, como
Antigravity o Claude Code, se conectan solo con el prompt.

A Codex le pasa lo mismo si sus permisos son los restringidos. Qué puedes hacer:

1. **Usa Codex con el prompt.** Se ha visto funcionar con sus permisos en *Full access*, que
   quita el aislamiento. Ten en cuenta que eso vale para todo lo que haga en tu equipo y no solo
   para Rīdā: elígelo solo si ya trabajas así.
2. **Conéctalo por MCP**, con *Copiar para ChatGPT y Codex*, como se explica
   [arriba](#la-otra-forma-mcp). Se hace una vez, y no necesita la red que les falta.
3. **Deja que te pregunte.** En los [permisos](https://learn.chatgpt.com/codex/permission-modes),
   debajo del cuadro donde le escribes, elige *Ask for approval*, y dile: «haz la petición fuera
   del sandbox». Con *Approve for me* decide un revisor propio, que puede negarse sin
   preguntarte.
4. **Usa otro agente** para leer.

## Si no funciona

| Qué pasa | Por qué |
|---|---|
| El agente dice que no puede conectarse | Rīdā está cerrada, o el modo desactivado. Si funciona dentro de un contenedor, una máquina virtual o la nube, `127.0.0.1` es otro equipo: usa uno que funcione en este Windows |
| Lo mismo, con Rīdā abierto, el modo activado y *Ningún agente ha preguntado todavía* | Su terminal no tiene red. Mira [ChatGPT y Codex](#chatgpt-y-codex) |
| Tarda en responder | Está trabajando, no esperando a la red: mira [cuánto tarda una respuesta](#cuánto-tarda-una-respuesta) |
| «wrong_password» | La has renovado: copia el prompt otra vez |
| Responde en su chat y no en la página | Dile: «responde en Rīdā, con reply» |
| No está escuchando | Terminó su turno. Dile: «sigue escuchando» |
| «The app is closed, or its AI Mode is off», por MCP | Lo mismo que el primero. Si abres Rīdā con `--data`, el agente necesita el mismo `--data`: copia el comando otra vez |
| Habla de otra página | Responde con lo que vio antes: dile que vuelva a mirar |
| No entiende una página escaneada | Hace falta un modelo que pueda ver imágenes |

## Para los agentes, y para quien programe uno

[ai-mode-reference.md](ai-mode-reference.md) (en inglés): cada herramienta,
argumento, campo, límite y error, por HTTP y por MCP, con ejemplos reales. Es el
mismo texto que el agente recibe de Rīdā.
