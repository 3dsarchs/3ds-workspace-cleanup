# Compilar y verificar / Build and verify

**0.2.0-alpha.1 · Windows x64 · MIT · solo lectura / read-only.**

La edición portable y el instalador se generan del mismo código. No hace falta Python en la PC que usa la aplicación. Para compilar, usá Python 3.10 o superior, GCC y windres de MinGW-w64 x64, y NSIS con soporte `amd64-unicode` (3.11 o posterior). El script no instala dependencias, no firma ni publica. No requiere rutas privadas.

The default build always defines `WC_ENABLE_RECYCLE=0`. It requires no signing certificate, Python runtime on the target, hosting credentials or network access during compilation. Build from a clean, trusted source tree; the script replaces only its three named outputs in `dist/`.

## Linux / Debian 13

Paquetes del sistema / Distribution packages: `python3 gcc-mingw-w64-x86-64-win32 binutils-mingw-w64-x86-64 mingw-w64-x86-64-dev nsis nsis-common`. El compilador debe aparecer en PATH como `x86_64-w64-mingw32-gcc`. Para pruebas locales de reglas, agregá `gcc` nativo.

```sh
python3 installer/build.py
(cd dist && sha256sum -c SHA256SUMS.txt)
gcc -std=c11 -Wall -Wextra -Iinclude src/policy.c tests/test_policy.c -o dist/test_policy
./dist/test_policy
python3 -m unittest discover -s tests -v
```

Para verificar que el instalador contiene el mismo ejecutable, con 7-Zip / Verify the embedded app without running the installer:

```sh
7z x -so dist/3DS-Workspace-Cleanup-Setup-x64.exe 3DS-Workspace-Cleanup-x64.exe | cmp - dist/3DS-Workspace-Cleanup-x64.exe
```

## Windows / PowerShell

Agregá a PATH las herramientas x64 de [MSYS2](https://www.msys2.org/) y [NSIS](https://nsis.sourceforge.io/Download) con sus stubs x64. La integración continua usa `mingw-w64-ucrt-x86_64-gcc` y [`mingw-w64-ucrt-x86_64-nsis`](https://packages.msys2.org/packages/mingw-w64-ucrt-x86_64-nsis). Elegí herramientas de una misma distribución.

Use native Windows Python, with x64 MinGW-w64 and makensis on PATH. Example from a standard UCRT64 installation:

```powershell
$env:Path = "C:\msys64\ucrt64\bin;$env:Path"
$env:NSISDIR = "C:\msys64\ucrt64\share\nsis"
python installer/build.py
Get-FileHash .\dist\*.exe -Algorithm SHA256
Get-Content .\dist\SHA256SUMS.txt
```

Compará ambos valores completos. SHA-256 detecta diferencias con una referencia confiable, **no acredita la identidad del editor**. Si no confiás en el origen o Windows muestra una alerta, no continúes ni desactives protecciones. Los binarios de esta versión no tienen firma Authenticode.

## Prueba descartable / Disposable smoke test

Solo en una VM Windows x64 nueva con perfil local y disco NTFS, sin instalación previa de esta app. No usar en el equipo de trabajo. Only in a fresh disposable Windows VM, never on a working profile:

```powershell
python installer/smoke.py --disposable-vm
```

Esta prueba instala y desinstala la aplicación en el perfil de la VM. Comprueba el ejecutable instalado, el acceso en Inicio, el registro HKCU, el rechazo de una segunda instalación, la clasificación de un duplicado sintético, la exclusión de respaldos y la conservación de un informe ajeno al desinstalador. No interactúa con la Papelera. El flujo `.github/workflows/windows-native.yml` define esta prueba, no demuestra que haya pasado.

This is not a visual GUI test, a SmartScreen attestation or a Recycle Bin test. Before broad use, manually check the wizard, launch via Start, keyboard navigation, folder picker, scan cancellation and high-DPI layout on Windows 10 1803+ and Windows 11. Use synthetic files and report the OS build, exact input tree, expected and observed behavior without sharing personal paths.

## Reproducibilidad / Reproducibility

En la compilación Linux de referencia se usaron MinGW-w64 GCC 14.2.0 (win32), binutils 2.44, cabeceras MinGW-w64 12 y NSIS 3.11 de Debian 13. El enlazador omite la fecha PE, el instalador no conserva la hora del archivo y el orden de las fuentes es fijo. La licencia MIT y el manifiesto `asInvoker` van en el ejecutable.

Run the same build twice and compare both SHA-256 lines. Pin the same compiler, runtime, linker, resource tools, NSIS data and source bytes, including line endings. Builds from different toolchains may legitimately differ. Run Windows smoke tests on the actual binaries before calling a release validated.
