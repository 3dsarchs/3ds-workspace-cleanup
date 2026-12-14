# 3DS Workspace Cleanup

**What grew since last time, and which copies are genuinely identical?**  
**¿Qué creció desde la última medición y cuáles copias son realmente idénticas?**

Local, read-only reporting for development, design, media and other workspaces. It works on a folder you choose, does not upload anything, and has no deletion or trash command.

## Vista previa para Windows / Windows preview

- **C/Win32 (0.2.0-alpha.1):** interfaz local para detectar duplicados exactos y temporales candidatos. Compilación, análisis con datos ficticios, instalación y desinstalación verificados en [GitHub Actions para Windows x64](https://github.com/3dsarchs/3ds-workspace-cleanup/actions/runs/49201961543). Esta vista previa no envía archivos a la Papelera.
- **Python (0.1):** prototipo de auditoría de solo lectura, con historial de tamaños y comparación entre mediciones. El ejemplo rápido de abajo corresponde a este prototipo.

Este repositorio comparte el código; no distribuye el instalador aún. La selección manual de carpetas y archivos y el envío a la Papelera, sin borrado permanente, están en el [plan de la próxima entrega](NEXT_PREVIEW_ES.md). Para compilar la vista previa nativa, ver [BUILD.md](BUILD.md).

The native Windows preview scans locally and never moves or deletes files. See [BUILD.md](BUILD.md) for build and synthetic test instructions.

## Inicio rápido / Quick start

Python 3.10+. No dependencies. Use paths to your workspace and write the reports **outside** the workspace so the reports themselves do not change the measurement. Open the extracted repository folder in a terminal first.

```sh
python examples/demo.py
python workspace_cleanup.py snapshot "mi-proyecto" > antes.json
# Do some normal work, then measure again.
python workspace_cleanup.py snapshot "mi-proyecto" > despues.json
python workspace_cleanup.py diff antes.json despues.json
python workspace_cleanup.py duplicates "mi-proyecto" --protect "master"
```

The demo uses only disposable synthetic files: 62,400 logical bytes of growth, including one exact duplicate of 2,400 bytes. Protecting `master` marks the original as kept, while the duplicate is listed for review only. Use `--min-bytes 1` to include very small nonempty files; the default is 1 MiB.

## Qué significa el informe

- **Crecimiento:** cambio del tamaño lógico de los archivos por carpeta. No es una medición del espacio físico liberable del disco. Una fecha cambiada no se reporta como aumento de tamaño.
- **Duplicados:** agrupa archivos ordinarios independientes con el mismo tamaño y SHA-256. Las coincidencias no demuestran qué copia utiliza un programa. Los candidatos son para revisar, no para borrar a ciegas. `--protect` se puede repetir para marcar originales que deben quedar; si no se marca ninguno, el primer nombre solo es un punto de partida para la revisión.
- **Fuera del alcance:** no sigue enlaces simbólicos, reparse points/junctions o cambios de volumen detectables; no cuenta hardlinks como recuperables. La comparación rechaza mediciones con errores de lectura. Reporta por qué se saltó una entrada.
- **Limitaciones:** no detecta renombrados, no resuelve dependencias ni estima compresión, deduplicación del sistema, archivos dispersos o copias en la nube. Corre el análisis sobre una carpeta estable, sin procesos escribiendo en ella. Los informes contienen nombres **relativos**: revisalos antes de compartirlos.
- **Salida:** JSON. Código 0 correcto, 2 entrada inválida/ilegible, 3 informe parcial con errores de lectura.

## Scope and safety

Snapshots record relative filenames, timestamps and logical sizes. Diff shows changes by file and top-level folder, and rejects different scopes or failed scans. For equal-size candidates the duplicate command computes SHA-256 and checks that the file still matches its inventory while reading it. Hardlinked files and unknown file identities are excluded. A duplicate report is not a recommendation to delete important files or a promise of reclaimed disk space. The CLI does not classify application caches, move files or modify input files.

## Development / Desarrollo

```sh
python -m unittest discover -s tests -v
```

Initial direction: validate on Windows and collect repeatable examples from developers and creators; then add opt-in classification rules with evidence. A safe quarantine and restore workflow is proposed for a later version, not implemented. MIT license.
