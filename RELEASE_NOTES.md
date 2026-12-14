# 0.2.0-alpha.1 · 3DS Workspace Cleanup

**Vista previa local de solo lectura.** Para Windows x64, versión 10 (1803 o posterior) u 11, con un volumen NTFS fijo. No libera espacio, mueve archivos, instala servicios ni crea tareas programadas. Las cifras son tamaños lógicos para revisión.

## Elegí una sola opción

- **Portable:** `3DS-Workspace-Cleanup-x64.exe`. No instala nada.
- **Instalador:** `3DS-Workspace-Cleanup-Setup-x64.exe`. Instala la misma aplicación y su desinstalador en `%LOCALAPPDATA%\Programs\3DS Workspace Cleanup`, con acceso en Inicio y registro en Aplicaciones de Windows para el usuario actual. No abre la aplicación automáticamente. No requiere privilegios de administrador.
- **Comprobación:** compará los valores de `Get-FileHash .\*.exe -Algorithm SHA256` con `SHA256SUMS.txt` de una fuente de confianza. **Sin firma digital.** SmartScreen puede advertir que no reconoce al editor. No desactives las protecciones; si no podés verificar la procedencia, no ejecutes el archivo.

Primero usá una carpeta de prueba fuera de Descargas, OneDrive y Temp. Creá dos archivos TXT idénticos en carpetas distintas y colocá uno en `master`. Revisá que se proponga la otra copia y que no se modifique ninguna. En proyectos reales, igualdad de contenido no implica que una ruta pueda desaparecer: puede ser un vínculo necesario. Los informes TSV incluyen nombres relativos: revisalos antes de compartirlos.

Para quitar la instalación, cerrá la aplicación y usá **Configuración → Aplicaciones → 3DS Workspace Cleanup → Desinstalar**. El desinstalador apunta únicamente al ejecutable, su propio archivo, el acceso directo y la entrada del registro. No borra la carpeta si contiene otros archivos. Para actualizar esta alfa, desinstalá la versión previa antes de instalar la nueva.

## English

Read-only Windows x64 preview for fixed NTFS volumes. Choose **either** the portable executable or per-user setup. The installer adds the same app, an uninstaller, a Start menu shortcut and an HKCU uninstall entry. No automatic launch, services or scheduled cleanup. Uninstall through Windows Settings before reinstalling. Unrelated files stay in place. The unsigned binaries may trigger SmartScreen. Compare SHA-256 with a trusted source, keep security protections on and do not run an untrusted file.

The native app and the Python 0.1 prototype are distinct. The native preview reviews selected local files and eligible old temporary files; it does not reclaim space. Scheduled reports and user-confirmed Recycle Bin actions are not enabled in this release.

## Estado / Verification

La compilación cruzada en Linux produjo dos pares de binarios idénticos con las mismas herramientas. Se comprobaron el formato PE x64, el nivel `asInvoker`, las sumas SHA-256 y la coincidencia exacta entre la aplicación portable y la incluida en el instalador. **Pendiente:** ejecutar en Windows real y validar instalación, interfaz, análisis y desinstalación. La prueba de la Papelera no corresponde a esta edición.

Cross-built and statically inspected, not yet Windows-runtime validated. See [BUILD.md](BUILD.md) for the disposable Windows test and reproducibility instructions.
