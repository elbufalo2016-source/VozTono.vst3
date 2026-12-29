# VozTono 0.1

## Opcion A: compilar en tu computadora
Necesitas CMake 3.22+, Git y Visual Studio 2022 con C++ (Windows) o Xcode (macOS).
En la carpeta del proyecto:

    cmake -B build -DCMAKE_BUILD_TYPE=Release
    cmake --build build --config Release

## Opcion B: sin instalar nada (GitHub)
Sube el contenido a un repositorio (incluida la carpeta oculta .github),
abre Actions, "Compilar VozTono", y descarga el resultado.

## Instalar
Copia la carpeta VozTono.vst3 a:
- Windows: C:\Program Files\Common Files\VST3
- macOS: /Library/Audio/Plug-Ins/VST3
En macOS, al no estar firmado, puede que el sistema lo bloquee.

## Usar
Pon VozTono como efecto en la pista del microfono, activa la monitorizacion y canta.
Usa audifonos. Arrastra el boton MIDI a una pista de tu DAW (el MIDI va a 120 BPM).

## Limites de esta version
Los acordes son sugerencias (uno cada 2 segundos). La melodia no se guarda con el proyecto.
JUCE tiene su propia licencia: revisala antes de vender el plugin.
