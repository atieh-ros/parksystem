# Code-Review Parksystem (Auftrag A04-05 Codeverbesserungen)

Gruppe: Atieh Rostamian, Sabina Lazri

Wir haben den Code Datei für Datei durchgesehen. Grundlage war der Stand im Branch `testdoubles` (Commit `64d2f22`). Für den Vergleich haben wir zusätzlich die ursprüngliche Umsetzung im Branch `main` (Firmware 1.1.0, Auftrag «Implementierung Parkhaus mit Schranke») angeschaut.

Die Zeilennummern beziehen sich auf den Stand **vor** dem Refactoring (`64d2f22` bzw. `main`).

**Priorität:** hoch = macht Fehler wahrscheinlich oder den Code schwer verständlich · mittel = stört beim Lesen · tief = Geschmackssache oder grosser Aufwand für wenig Nutzen

## 1. Findings aus der ursprünglichen Umsetzung (`main`, Firmware 1.1.0)

Diese Punkte haben wir schon im Auftrag Test Doubles (Branch `testdoubles`) umgesetzt, weil man den Code sonst nicht automatisch testen konnte. Sie gehören aber zum Review und sind unser wichtigstes Vorher/Nachher-Beispiel.

| Nr. | Datei | Zeile | Problem | Vorschlag | Prio | Status |
|---|---|---|---|---|---|---|
| B-1 | `pico2_schranken/pico2_schranken.ino` | 624–645 (`aktionEinfahrt`) | Vermischung von Logik und Hardware: Die Funktion der Weboberfläche prüft das Kennzeichen, zählt die Plätze, schreibt in den Flash, bewegt den Servo und setzt den Sync-Timer. Ohne Pico nicht testbar. | Logik in eine eigene Klasse ohne Hardware auslagern, Hardware über Schnittstellen übergeben. | hoch | ✅ umgesetzt in `testdoubles`: `Parkhaus::einfahrt()` in `src/logik/`, Servo über `Schranke` |
| B-2 | `pico2_schranken/pico2_schranken.ino` | 389–405 (`schrankenAktualisieren`) | Eine Funktion macht drei Dinge: Zeit prüfen, Servo schliessen, LED schalten. Direkter Zugriff auf `servo->write()` und `millis()`. | Zeitlogik in die Logik, LED in eine eigene Funktion. | hoch | ✅ umgesetzt in `testdoubles`: `Parkhaus::aktualisieren()` und `ledAktualisieren()` |
| B-3 | `pico2_schranken/pico2_schranken.ino` | 479 (`oeffneAusfahrt`), 462 (`synchronisiere`) | HTTP-Anfragen an Pico 1 mitten in der Ablauflogik. | Kommunikation hinter einer Schnittstelle `Kasse` verstecken. | hoch | ✅ umgesetzt in `testdoubles`: `HttpKasse` in `src/adapter/` |
| B-4 | `pico1_kasse/pico1_kasse.ino` | 71–82 (`Vorgang`, globales Array), 369 (`aktionBezahlen`), 481 (`apiStatus`) | Zahlung, Karenzzeit und Speicherung direkt in den Funktionen der Weboberfläche, globales Array mit Zähler. | Klasse `Kassenlogik` mit `std::vector`, Uhr und Speicher als Schnittstellen. | hoch | ✅ umgesetzt in `testdoubles`: `Kassenlogik` |

## 2. Findings aus dem aktuellen Code (`testdoubles`, Commit `64d2f22`)

| Nr. | Datei | Zeile | Problem | Vorschlag | Prio | Status |
|---|---|---|---|---|---|---|
| R-1 | `pico2_schranken/src/logik/parkhaus.cpp` | 38–49, 118–127 | Duplizierter Code für Ein- und Ausfahrtsschranke: Öffnen, Zeit merken und nach 5 s schliessen steht zweimal fast gleich da, mit vier Variablen `einfahrtOffen_`, `einfahrtSeit_`, `ausfahrtOffen_`, `ausfahrtSeit_`. | Eine Klasse für «Schranke mit automatischem Schliessen», zweimal verwendet. | hoch | ✅ `6897bb2` – neue Klasse `GesteuerteSchranke` |
| R-2 | `pico1_kasse/pico1_kasse.ino` | 254, 319, 343 | Logik in der Weboberfläche: `v->bezahltUm + tarif::KARENZ_SEKUNDEN` dreimal kopiert. Bei einer Änderung der Karenzzeit leicht eine Stelle vergessen. | Funktion `tarif::ausfahrtBis()` in der Tariflogik, mit Test. | hoch | ✅ `32e2bbd` |
| R-3 | `pico1_kasse/pico1_kasse.ino` | 118–133 (`zeitText`) | Funktion mit zwei Bool-Parametern: Beim Aufruf `zeitText(x, false, true)` sieht man nicht, was herauskommt. Der Zweig «hh:mm ohne Sekunden» wird nie aufgerufen (toter Code). | Sprechende Funktionen `datumUhrzeitText()`, `uhrzeitText()`, toten Zweig löschen. | mittel | ✅ `b0e60b8` |
| R-4 | `pico1_kasse/pico1_kasse.ino` 358, 418, 445 · `pico2_schranken/pico2_schranken.ino` 507, 525 | – | Duplizierter Code: `uhr.setzen(strtoul(...t...), atol(...tz...))` fünfmal. | Methode `PicoUhr::setzen(epochText, tzText)`. | mittel | ✅ `dfb7107` |
| R-5 | `pico2_schranken/pico2_schranken.ino` | 241, 406, 583 · 307, 320, 403 · 286–291, 412–415 | Duplizierter Code in der Weboberfläche: Uhrzeit oder «nicht gesetzt» (3×), CSS-Klasse der Anzeige (3×), HTML für den Schrankenstatus (3×). | Hilfsfunktionen `aktuelleUhrzeitText()`, `anzeigeKlasse()`, `schrankenStatusHtml()`. | mittel | ✅ `aa11295` |
| R-6 | `pico2_schranken/pico2_schranken.ino` | 386–457 (`seiteAdmin`) | Lange Funktion (über 70 Zeilen), die sieben Teile der Seite zusammenbaut. Man muss scrollen, um zu verstehen, was die Seite enthält. | Eine Funktion pro Abschnitt, `seiteAdmin()` setzt sie nur zusammen. | mittel | ✅ `65fd5fa` |
| R-7 | `pico2_schranken/pico2_schranken.ino` 203, 550, 554, 581 · `pico1_kasse/src/logik/kassenlogik.cpp` 79 | – | Magic Numbers: IP `192.168.42.1` und Subnetz direkt im Code (dreimal), Cookie-Länge `16`, maximale Länge der Zahlart `30`, Standard-Zahlart als Text. | Benannte Konstanten `AP_IP`, `AP_SUBNETZ`, `KAMERA_URL`, `MIN_TOKEN_LAENGE`, `MAX_ZAHLART_LAENGE`, `STANDARD_ZAHLART`. | mittel | ✅ `8587c72` |
| R-8 | `kennzeichen.h`, `textfelder.h`, `pico_uhr.h`, `servo_schranke.h` in beiden Sketch-Ordnern · `html()`, `geld()`, `CSS` in beiden `.ino` | – | Duplizierter Code zwischen Pico 1 und Pico 2: gleiche Dateien und Funktionen zweimal. | Gemeinsame Bibliothek (z.B. `lib/parksystem_gemeinsam`). | mittel | ❌ nicht umgesetzt, siehe unten |
| R-9 | beide `.ino` | z.B. `apiState`, `hello`, `json`, `html`, `fsOk` | Uneinheitliche Namen: meistens Deutsch, einzelne Namen Englisch. | Einheitlich Deutsch. | tief | ❌ nicht umgesetzt, siehe unten |
| R-10 | beide `.ino`, alle `seite...()` | – | HTML wird über viele `h += "..."` zusammengesetzt, schwer lesbar. | HTML-Vorlagen mit Platzhaltern. | tief | ❌ nicht umgesetzt, siehe unten |
| R-11 | beide `.ino` | Abschnitt «Objekte» | Globale Objekte (`server`, `parkhaus`, `uhr`, ...). | Alles in eine Klasse packen. | tief | ❌ nicht umgesetzt, siehe unten |
| R-12 | `pico2_schranken/pico2_schranken.ino` | 257–269 (`STATUS_SKRIPT`) | Texte «Schranke offen / geschlossen» stehen im JavaScript und in C++. | Text nur an einer Stelle. | tief | ❌ nicht umgesetzt, siehe unten |

## 3. Warum einige Findings nicht umgesetzt sind

- **R-8 Gleiche Dateien in beiden Sketches:** Die Arduino IDE kompiliert nur Dateien im eigenen Sketch-Ordner. Eine gemeinsame Bibliothek müsste jede Person zuerst in den Ordner `libraries` kopieren, sonst kompiliert der Sketch nicht mehr. Das macht die Installation für die Lehrperson und für uns schwieriger. Wir haben uns bewusst für Kopien entschieden. Damit sie gleich bleiben, haben wir bei R-4 beide `pico_uhr.h` gleich geändert und geprüft (`diff`).
- **R-9 Englische Namen:** `/api/state` und `/api/hello` sind die Schnittstelle zwischen den Picos und der Browser-Seite. Eine Umbenennung ändert die URLs, also das Verhalten. Der Nutzen ist klein.
- **R-10 HTML-Vorlagen:** Grosser Umbau der ganzen Weboberfläche. Für die Weboberfläche gibt es keine automatischen Tests, nur manuelle. Das Risiko, etwas kaputt zu machen, ist hoch, und Vorlagen brauchen auf dem Pico mehr Arbeitsspeicher.
- **R-11 Globale Objekte:** Bei Arduino ist das der übliche Aufbau, weil `setup()` und `loop()` darauf zugreifen müssen. Die Logik selbst (`Parkhaus`, `Kassenlogik`) hat keine globalen Variablen mehr, das war das Wichtige.
- **R-12 Texte im JavaScript:** Zwei verschiedene Sprachen, die Texte ändern sich praktisch nie. Ein gemeinsamer Ort würde mehr Code bringen als sparen.

## 4. Regressionstest nach jedem Schritt

Nach jedem Commit haben wir geprüft:

1. `pio test -e native` in beiden Sketch-Ordnern: alle Tests grün (Pico 1: 22 Tests, einer neu für R-2; Pico 2: 25 Tests).
2. Beide Sketches für den Pico W kompiliert.

Ein Beispiel, wo das geholfen hat: Beim Umbenennen von `zeitText()` (R-3) wurde ein Aufruf falsch ersetzt. Das Kompilieren hat den Fehler sofort gemeldet, bevor wir committet haben.

Die Weboberfläche hat keine automatischen Tests. Diese Teile (R-5, R-6, R-7) prüfen wir mit den manuellen Testfällen aus dem Testkonzept auf den Picos: TC-01 (Einfahrt), TC-04 (Ausfahrt), TC-07 und TC-09 (Admin-Panel, manuelle Öffnung), TC-15 (Login), TC-16 (Anzeige freie Plätze).
