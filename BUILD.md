# Diablout auf macOS 26 bauen

Das Repository enthält den Starter, den Konverter und die angepasste DevilutionX-Engine in `src/`. Alle Befehle im Hauptverzeichnis einer frischen Quellcodekopie ausführen. Für das fertige ZIP gilt die [Installationsanleitung](README.md#installation).

## Apple Silicon

Apples Command Line Tools bei Bedarf mit `xcode-select --install` installieren. Natives Homebrew unter `/opt/homebrew` verwenden. CMake lädt beim ersten Build weitere Bibliotheken aus dem Internet.

```bash
brew install cmake gettext python@3.12 ffmpeg sdl2-compat sdl2_image
/opt/homebrew/bin/python3.12 -m venv .venv
.venv/bin/python -m pip install Pillow==11.3.0
./build.sh
```

Die App liegt in `build/devilutionx.app`. Jetzt die eigenen Spieldaten gemäß [Schritt 4](README.md#installation) neben `play.sh` ablegen. Die Konvertierung findet lokal statt.

```bash
./play.sh --check
./play.sh
```

## Bibliotheken ändern und neu verlinken

Die Originalquellen von [libsmackerdec](https://github.com/diasurgical/libsmackerdec/tree/0aaaf8c94a097b009d844db0d44dd7cd0ff81922) und [SDL_audiolib](https://github.com/realnc/SDL_audiolib/tree/cc1bb6af8d4cf5e200259072bde1edd1c8c5137e) liegen in `vendor/`. Lizenztexte stehen in `licenses/`. Für SDL_audiolib ersetzt DevilutionX beim Build den Logging-Header. In einer frischen Quellcodekopie vor dem ersten Build diese Anpassung übernehmen und anschließend die Bibliotheken nach Bedarf bearbeiten.

```bash
mkdir -p local/libsmackerdec local/SDL_audiolib
tar -xzf vendor/libsmackerdec.tar.gz -C local/libsmackerdec --strip-components=1
tar -xzf vendor/SDL_audiolib.tar.gz -C local/SDL_audiolib --strip-components=1
cp src/3rdParty/SDL_audiolib/aulib_log.h local/SDL_audiolib/src/
```

Mit den lokalen Quellen bauen und verlinken.

```bash
./build.sh -DFETCHCONTENT_SOURCE_DIR_LIBSMACKERDEC="$PWD/local/libsmackerdec" \
  -DFETCHCONTENT_SOURCE_DIR_SDL_AUDIOLIB="$PWD/local/SDL_audiolib"
```

Nach weiteren Änderungen genügt `cmake --build build --parallel 6`.

## Test und Paket

Nach erfolgreichem `./play.sh --check` startet `.venv/bin/python -B tools/release/check.py .` die Tests mit temporären Profilen. Für die Demo `--demo` ergänzen.

Nach einem Standardbuild erzeugt `.venv/bin/python -B tools/release/stage.py dist/Diablout-Alpha1-DemoRC` das ZIP samt Prüfsumme. Ein neues Zielverzeichnis verwenden. Zum ZIP gehört der Quellcode desselben Commits, der in `BUILD.txt` steht. Keine lokalen Spiel- oder Profildaten weitergeben.
