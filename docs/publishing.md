# Publishing an add-on

1. Fork the repository and add a folder: `plugins/themes/<id>`,
   `plugins/languages/<id>`, `plugins/extensions/<id>` or `plugins/formats/<id>`.
2. Put a `plugin.json` in it (copy one of the same kind) and a `README.md`. The
   README is the page people see in the app: Markdown, with images if you like.
3. Open a pull request.

Nothing has to be registered. When the pull request is merged, a workflow builds
the DLLs from the source, uploads the new ones, and writes the catalog
(`plugins/index.json`) that every copy of Rīdā reads. **Binaries are never
accepted in a pull request.**

To publish a change, raise `version` in `plugin.json`. A version that was already
published never changes: the app checks the SHA-256 of what it downloads.

To try it before, or to give it to somebody without publishing it, put its folder,
with `plugin.json` and what `entry` names, anywhere in the
[folder of add-ons](using.md#where-add-ons-are-kept).

## `plugin.json`

| Field | |
|---|---|
| `id` | the name of the folder; lowercase letters, digits and hyphens |
| `type` | `format`, `theme`, `language` or `extension` |
| `api` | 1 |
| `version` | `1.0.0` |
| `name`, `author` | as they should be read |
| `description` | a text, or one for each language: `{"en": "...", "es": "..."}` |
| `entry` | the DLL or the JSON file |
| `icon` | SVG path in a 24x24 box (formats and extensions) |
| `extensions` | formats: the file extensions they open |
| `locale` | languages: `es`, `pt-BR` |
| `preview` | themes: window, surface, text, accent, paper |
| `assets` | other files to install, if any |

## Why the API limit does not matter

The catalog and the text files come from `raw.githubusercontent.com` and the DLLs
from a release. Neither is the GitHub API, which allows 60 requests an hour, so
no key and no server are needed.
