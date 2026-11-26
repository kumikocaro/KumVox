# KumVox

Autotune en tiempo real y efectos de voz, hermano de KumAmp: misma interfaz y mismo motor
(grid, escenas, CAMPO, SIMP, NAM, IR), con un motor de voz propio. VST3, AU y aplicación independiente.

**Descargas (Windows y Mac):** [Releases](https://github.com/kumikocaro/KumVox/releases/latest).

## Señal

Entrada → gate → **autotune** → grid de efectos (en el orden que quieras, con ramas en paralelo) → limitador → salida.

## Páginas

- **VOZ**: lo que cantás (negro) y lo que sale (rojo), las doce notas y todos los controles del autotune.
- **GRID**: la cadena de efectos. Escenas A-D.
- **CAMPO / SIMP**: las de KumAmp, con los bloques de voz.

## Autotune

| Control | Qué hace |
|---|---|
| Retune | Cuánto tarda en llegar a la nota. 0 = autotune duro |
| Cantidad / Flex / Humano | Cuánto corrige; deja en paz lo lejano; afloja en notas largas |
| Nervio | Alto: salta de nota con cada temblor (quiebres, trinos) |
| Glide, Vibrato | Desliza entre notas; vibrato agregado |
| Tono, Desafine | Transpone ±24 st, ±100 cents |
| Formante, Ardilla | Tamaño de la garganta; cuánto acompaña a la nota |
| Modo | Escala (20 + a mano), MIDI (la tecla que toques) o Robot (una nota) |
| Demora | En vivo: 5,5 ms. Estudio: 18 a 41 ms según el registro, ataques más limpios |

## Bloques de voz nuevos

Armonía (4 voces: escala, cromático o MIDI), Doblador, Vocoder, Alien (anillo / desplazador),
De-esser, Aire, Glitch, Saturador, Parlante (ampli chico, teléfono, megáfono, radio AM, walkie,
intercom, lata) y Casete. El resto viene de KumAmp.

Armonía, Vocoder (en Melodía y Acorde) y Alien (Seguir voz) leen la voz analizada y siguen al autotune.

## Compilar

    cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
    cmake --build build

Windows (Visual Studio 2022):

    cmake -S . -B build-win -A x64
    cmake --build build-win --config Release

El instalador de Windows sale de `installer/KumVox.iss` (Inno Setup 6) y el de Mac de
`installer/macos/build_pkg.sh` (compilando con `-DKUMVOX_UNIVERSAL=ON`). GitHub Actions hace las dos cosas
en cada push y publica un Release con cada tag `v*`.

Tests: `build/KumVoxVoiceTests`, `build/KumVoxPluginTests_artefacts/Release/KumVoxPluginTests`
(también saca las capturas) y `build/KumVoxHostTest_artefacts/Release/KumVoxHostTest`.
`KumVoxPluginTests --render voz.wav carpeta` pasa una grabación por todos los presets de fábrica.

Licencia: GNU GPLv3.
