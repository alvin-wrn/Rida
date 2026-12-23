<p align="center"><img src="assets/logo.svg" width="110" alt=""></p>

# Rīdā

Un lector de documentos para Windows, escrito desde cero en C99. Sin librerías,
sin frameworks y sin entorno de ejecución: solo un compilador de C y lo que
Windows ya trae.

[Read in English](README.md)

- **Abre** EPUB 2 y 3, PDF, DjVu y Word (docx). Cada formato es un complemento;
  solo descargas los que usas.
- **Rápido.** Los archivos se abren leyendo su índice, no su contenido. Las
  páginas se dibujan por partes en otros hilos, y solo lo que está en pantalla.
  Usa la tarjeta gráfica que más conviene, la que elijas o el procesador.
- **A tu gusto.** Color de la hoja, contraste, brillo y calidez; cualquier fuente,
  también las que añadas; una o dos páginas, desplazando o página a página.
- **Recuerda.** Posición, marcadores, subrayados, notas y tiempo de lectura. Todo
  se queda en tu ordenador.
- **Ampliable.** Temas, idiomas, formatos y extensiones se buscan, instalan,
  actualizan y desactivan desde la propia aplicación.

[Cosas que conviene saber](docs/using.md) (en inglés): carpetas, búsquedas web propias, tarjetas gráficas.

## Compilar

Hace falta [WinLibs](https://winlibs.com) o cualquier otro GCC de MinGW-w64 en el
PATH.

```
build.bat
build\release\Rida.exe
```

## Crear complementos

Las guías están en inglés, en [docs](docs): temas e idiomas (un archivo JSON, sin
programar), extensiones, formatos y cómo publicarlos.

## Licencia

[MIT](LICENSE)

## Apoyar el proyecto

Rīdā es gratis y no reserva nada para quien paga. Si te resulta útil y quieres
apoyar su desarrollo, puedes hacerlo en Patreon. Siempre se agradece, nunca se
espera. ♡

[![Apóyame en Patreon](https://img.shields.io/badge/Ap%C3%B3yame%20en-Patreon-C37B52?style=for-the-badge&logo=patreon&logoColor=white)](https://www.patreon.com/c/alvin_wrn)
