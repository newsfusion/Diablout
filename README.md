# Diablout · Alpha 1 RC für Mac

Alpha-Testversion für macOS 26 auf Apple Silicon. Einzelspieler mit Maus und Tastatur. Diablout ist eine inoffizielle, modifizierte Fassung von DevilutionX mit geändertem Spielablauf, eigener Oberfläche und lokaler Datenkonvertierung. Englisches Fallout 2 ist immer erforderlich. Für alle 16 Ebenen brauchst du zusätzlich die Diablo-1-Vollversion.

**Selbst bauen** · [Anleitung für den Quellcode](BUILD.md). Die angepasste Engine ist in diesem Repository unter `src/` enthalten.

## Lizenz

Der eigene Diablout-Code und unsere Änderungen an DevilutionX stehen unter der [Sustainable Use License 1.0](LICENSE.md). Weitergabe nur kostenlos und für nicht kommerzielle Zwecke. [Änderungen, Credits und Drittanbieterrechte](NOTICE.md) beachten. Spielinhalte und Fremdbibliotheken haben eigene Rechte und Lizenzbedingungen.

## Installation

1. Unter „Releases“ auf GitHub die Dateien `Diablout-Alpha1-DemoRC.zip` und `Diablout-Alpha1-DemoRC.zip.sha256` herunterladen. Die automatisch erzeugten Quellcodearchive enthalten kein spielbares Paket. Im Terminal in den Download-Ordner wechseln. Mit `shasum -a 256 -c Diablout-Alpha1-DemoRC.zip.sha256` prüfen. Bei Fehler erneut beziehen.
2. ZIP in einen beschreibbaren Ordner entpacken. Den Ordner getrennt von beiden Originalspielen und anderen DevilutionX-Installationen halten. Für die Konvertierung nach dem Kopieren der Originaldaten mindestens 2 GiB frei halten.
3. Terminal öffnen, `cd ` mit Leerzeichen eingeben, entpackten Ordner ins Terminal ziehen und Eingabe drücken. Die folgenden Befehle setzen Apples Command Line Tools und ein natives Homebrew unter /opt/homebrew voraus. Bei fehlenden Entwicklerwerkzeugen zuerst `xcode-select --install` ausführen und Installation abschließen.

```bash
brew install python@3.12 ffmpeg sdl2-compat sdl2_image
/opt/homebrew/bin/python3.12 -m venv .venv
.venv/bin/python -m pip install Pillow==11.3.0
```

4. Aus der englischen Fallout-2-Installation beide DAT-Dateien und die Musik kopieren. Für die Demo reichen 17arroyo.acm und 18modoc.acm. Für die Vollversion alle sieben Titel und zusätzlich DIABDAT.MPQ aus Diablo 1 neben play.sh ablegen. Optional wind1.acm und wind2.acm für den Stereo-Wind im Hauptmenü mitkopieren. Fehlen sie, nutzt Diablout Windgeräusche aus master.dat. Die Musik liegt lose unter sound/music. Falls die Ordner fehlen, im Terminal anlegen.

```bash
mkdir -p fallout-gamedata/english-game-data fallout-gamedata/base-game-data/sound/music
```

```text
Diablout-Alpha1-DemoRC/
  play.sh
  DIABDAT.MPQ       # nur für die Vollversion
  fallout-gamedata/
    english-game-data/
      master.dat
      critter.dat
    base-game-data/sound/music/
      17arroyo.acm   05raider.acm   18modoc.acm   24redd.acm
      14necro.acm    08vats.acm     16follow.acm
```

5. Mit `./play.sh --check` Dateien prüfen und konvertieren. Mehrere Minuten einplanen, das Terminal offen lassen. Nach „Diablout Alpha 1 bereit“ mit `./play.sh` starten. Künftig reicht dieser Startbefehl. Die App im Unterordner ist ein interner Bestandteil. Der Launcher aktiviert den Profilschutz und startet Diablo ohne Hellfire.

## Demo und Wechsel zur Vollversion

Ohne DIABDAT.MPQ startet die Demo. Beim ersten Start lädt der Paketstarter [spawn.mpq](https://github.com/diasurgical/devilutionx-assets/releases/latest/download/spawn.mpq) von GitHub (rund 25 MB) und prüft SHA-256. Eine passende Datei neben play.sh wird auch offline erkannt. Bei Verbindungsfehler erneut starten. Bei falscher Prüfsumme eine vorhandene spawn.mpq aus diesem Ordner verschieben und erneut versuchen.

Beide Helden können in der Stadt handeln, speichern und die ersten zwei Tempelebenen erkunden. An der Treppe zu Ebene 3 endet die Demo mit einem Hinweis. Du bleibst auf Ebene 2 und kannst zurückgehen. Storyquests und bestimmte Gespräche sind gesperrt.

Eine gültige DIABDAT.MPQ hat Vorrang. Bei einem Fehler das Original erneut kopieren oder die Datei für den Demostart aus dem Ordner verschieben. Mit allen sieben Musikstücken und DIABDAT.MPQ startet die volle Kampagne. Einstellungen, konvertierte Dateien, Spielstände und Truhe liegen getrennt in `userdata-demo` und `userdata`. Reparatur betrifft nur den ausgewählten Modus.

**Für die Vollversion einen neuen Helden anlegen.** Es gibt keinen Import. Die Engine verwendet unterschiedliche Archivkennwörter und Gegenstandsnummern. Ein manueller Versuch mit Kopien ist ungeprüft und auf eigenes Risiko. Beide Profile vorher sichern und niemals vorhandene Spielstände überschreiben.

## Erster Ausflug

Im Einzelspiel einen neuen Helden anlegen. Beide Modelle haben dieselben Startwerte. Im Ort bei Slug Vorräte kaufen und durch den Tempel hinabsteigen. Linksklick bewegt oder greift an. Zum Feuern Maustaste halten. W wechselt zwischen den beiden Waffensets. Mit I das Inventar öffnen und im zweiten Set eine Nahkampfwaffe bereithalten.

Du startest mit 200 Patronen in Reserve. Die Trommel zeigt das Magazin, AMMO den gemeinsamen Vorrat. Bei leerem Magazin stehen bleiben, damit das automatische Nachladen abschließt. Slug verkauft Pakete mit 40 oder 120 Patronen. Der Geigerzähler warnt vor Strahlung. Abstand zu Abfall und verseuchten Flüssen halten, RadAway zur Behandlung verwenden.

Handbücher schalten Fähigkeiten frei. Über SKILLS auswählen und per Rechtsklick einsetzen. Abklingzeiten beachten. Für den Rückweg Treppe, Maintenance Shaft Map oder die erlernte Fähigkeit Return Radio verwenden. Über Esc speichern.

## Probleme, Updates und Entfernung

- Fehlende Dateien am angegebenen Pfad ergänzen. Bei Bibliotheksfehlern die Homebrew-Pakete oben prüfen.
- Diablout wird ohne Apple-Developer-ID-Signatur und ohne Notarisierung verteilt. Falls macOS beim ersten Start den Entwickler nicht verifizieren kann, prüfe die Herkunft und die ZIP-Prüfsumme. Nur wenn du der Quelle vertraust und die Prüfsumme stimmt, öffne „Systemeinstellungen → Datenschutz & Sicherheit“ und wähle für Diablout bzw. devilutionx „Dennoch öffnen“. Bestätige die Rückfrage und starte erneut mit `./play.sh`. [Apple-Anleitung](https://support.apple.com/de-de/102445)
- Bei einer Warnung vor Schadsoftware, einer beschädigten Datei oder einer abweichenden Prüfsumme brich ab und melde den Fehler dem Projektteam. Lass Gatekeeper aktiviert.
- Nach abgebrochener oder beschädigter Konvertierung `./play.sh --repair --check` ausführen. Das erneuert die generierte Mod. Die Originaldaten bleiben unverändert.
- Vor Updates Spiel schließen und beide Profilordner separat sichern. Neue Version frisch entpacken. Aus der Sicherung nur Spielstände und Truhe (Dateien mit Endung .sv) in den jeweiligen neuen Profilordner desselben Modus übernehmen und über play.sh starten. Bei Problemen alte Version mit unveränderter Sicherung verwenden.
- **Nie mit abgeschalteter Mod speichern.** Gegenstände können verloren gehen. Keine Originalprofile importieren. Für die Deinstallation nach der Sicherung den separaten Diablout-Ordner entfernen. Originalspiele und gemeinsam genutzte Programme behalten.

## Testhinweise

Schwierigkeitsgrad im späteren Spiel, Sprachmix, Soundabstimmung und Controller sind noch in Prüfung. Bei sehr vielen Gegenständen am Boden kann weitere Beute ausbleiben. Bitte keine Spieldateien oder generierten Mod-Dateien weitergeben. Fehler über GitHub Issues melden. Keine persönlichen Daten, Spielstände oder vollständigen Logs veröffentlichen.

```text
Version aus BUILD.txt und macOS-Version
Heldenmodell, Ebene und Seed (falls bekannt)
Schritte zum Wiederholen
Erwartetes Ergebnis / tatsächliches Ergebnis
Fehlermeldung und letzte Terminalzeilen ohne persönliche Pfade
```
