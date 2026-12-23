# AI Mode: leer en compañía

Con el AI Mode activado, un asistente de IA puede ver lo que lees, para que hables
con él de ello: *qué quiere decir este párrafo*, *mira esta parte de aquí*, *de qué
iba este capítulo*. No controla tu equipo ni hace falta que copies nada.
[English](ai-mode.md).

## Activarlo

1. *Ajustes > AI Mode > Compartir lo que leo*.
2. Conecta tu asistente, una sola vez, con uno de los dos botones de debajo.
3. Abre un documento y pregunta.

| Asistente | Cómo |
|---|---|
| Claude Code | *Copiar el comando* y pegarlo en una terminal |
| Claude Desktop | *Copiar la configuración* y añadirla a `claude_desktop_config.json` (*Settings > Developer > Edit config*). Después, vuelve a abrir el programa |
| Otros | Cualquier programa que admita servidores MCP locales («stdio»): el comando es `Rida.exe` y su argumento, `--mcp` |

Si mueves `Rida.exe` de carpeta, vuelve a conectarlo. Un asistente que solo
funciona en una página web o en el móvil no puede llegar a tu equipo por esta vía.

## Qué ve

- El documento, la página, el texto que hay en pantalla y el índice, y cualquier
  página del documento abierto.
- El texto que seleccionas, con su párrafo.
- Lo que señalas con el ratón, como texto o como imagen. Por eso sirve con libros
  escaneados: pon el ratón encima y di «esto».
- La ventana de Rīdā, tal como la ves. Nunca otros programas.
- Tu biblioteca: títulos, autores, nombres de archivo y por dónde vas en cada uno.

Solo puede mirar. No puede pasar páginas, escribir, eliminar ni abrir nada.

## Privacidad

- Está **desactivado** hasta que tú lo activas.
- Rīdā no envía nada a internet para esto. Responde a programas de tu propio
  usuario, en este equipo, y no abre ningún puerto de red.
- **Lo que lea el asistente puede ir a los servidores de su empresa**, con sus
  condiciones. Tenlo en cuenta antes de abrir un documento privado con el modo
  activado.
- Mientras está activado hay una marca arriba en la ventana. Brilla cuando se lee
  algo, y al pulsarla te lleva al interruptor.
- Al desactivarlo deja de compartir al instante.

## Si no funciona

| Qué pasa | Por qué |
|---|---|
| «The app is closed, or its AI Mode is off» | Abre Rīdā y mira el interruptor. Si la abres con `--data`, el asistente necesita el mismo `--data`: copia el comando otra vez |
| El asistente no sabe qué es Rīdā | No está conectado, o estaba abierto cuando lo conectaste: ciérralo y ábrelo |
| Habla de otra página | Responde con lo que vio antes: dile que vuelva a mirar |
| No entiende una página escaneada | Hace falta un modelo que pueda ver imágenes |

## Para los agentes, y para quien programe uno

[ai-mode-reference.md](ai-mode-reference.md) (en inglés): cada herramienta,
argumento, campo, límite y error, con ejemplos reales. Es el mismo texto que recibe
el asistente con la herramienta `guide`.
