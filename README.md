# Parksystem mit Schranke – M450

Intelligentes Parksystem mit (simulierter) Kennzeichenerkennung auf zwei Raspberry Pi Pico W, programmiert mit Arduino.

> **Branch `schnittstellen` (Auftrag A07-01):** Die Schnittstelle zwischen den Picos ist genau spezifiziert, auf JSON umgestellt und wird von beiden Seiten getestet: die Kasse als Black Box über HTTP (Ordner [`schnittstellentest/`](schnittstellentest/), pytest), die Schranke mit Test Doubles für die HTTP-Verbindung (`test_schnittstelle`). Spezifikation, Testfälle und Testprotokoll stehen im Dokument [docs/Schnittstellen_testen_Parksystem.pdf](docs/). Firmware 1.3.2 auf beiden Picos (die beiden Picos müssen dieselbe Version haben).
>
> **Branch `refactoring` (Auftrag A04-05):** Code-Review und Refactoring auf Basis von `testdoubles`. Die Findings stehen in [REVIEW.md](REVIEW.md). Das Verhalten der Applikation ist unverändert (Firmware 1.2.1).
>
> **Branch `testdoubles` (Auftrag A02-01):** Die Logik ist von der Hardware getrennt und wird mit Test Doubles automatisch auf dem PC getestet, ohne Pico, Servo und WLAN. Die Firmware (Version 1.2.0) läuft weiterhin auf beiden Picos. Grundlage sind die Umsetzung aus A01-03 (Firmware 1.1.0 auf `main`) und das [Testkonzept](docs/Testkonzept_Parksystem_v1.1.pdf).

## Gruppenmitglieder

- Atieh Rostamian
- Sabina Lazri

Lehrperson: Adrian Elsener

## Automatisierte Tests mit Test Doubles

### Tests ausführen

Die Tests laufen mit PlatformIO Unit Testing (Unity) auf dem PC. Unter Windows braucht es dafür einen C++-Compiler (z.B. MinGW-w64 mit `g++` im `PATH`).

```
cd pico2_schranken
pio test -e native

cd ../pico1_kasse
pio test -e native
```

In VS Code geht es auch über die PlatformIO-Leiste: *Project Tasks → native → Advanced → Test*.

Ergebnis bei uns: **Pico 2: 55 Tests, Pico 1: 36 Tests, alle bestanden** (seit A07-01 inkl. Schnittstellentests).

Die Firmware für den Pico wird wie bisher gebaut (`pio run -e pico -t upload` oder Arduino IDE). Die Tests werden dabei nicht mitkompiliert.

**Funktion auf den Picos:** Nach dem Umbau haben wir Firmware 1.2.0 auf beide Picos geladen und den Hauptablauf von Hand geprüft: Einfahrt, Bezahlung an der Kasse, Ausfahrt und manuelle Öffnung der Ausfahrt im Admin-Panel. Alles hat funktioniert wie mit Firmware 1.1.0.

### Aufbau: Logik von der Hardware getrennt

Jeder Sketch-Ordner ist gleich aufgebaut:

| Ordner | Inhalt | läuft auf |
|---|---|---|
| `src/logik/` | Logik ohne Hardware: `Parkhaus` (Pico 2), `Kassenlogik` und `tarif` (Pico 1), Kennzeichen prüfen, Schnittstellen | Pico **und** PC |
| `src/adapter/` | produktive Implementierungen der Schnittstellen: Servo, HTTP zu Pico 1, LittleFS, `millis()` | nur Pico |
| `*.ino` | Weboberfläche, WLAN und die «Verdrahtung»: hier werden die Adapter erzeugt und der Logik im Konstruktor übergeben | nur Pico |
| `test/doubles/` | Test Doubles (Mock, Stub, Fake, Dummy) | nur PC |
| `test/test_*/` | Testfälle | nur PC |

Die Logik ruft keine Hardware-Funktion mehr direkt auf (`Servo.write()`, `millis()`, `HTTPClient`, `LittleFS`). Sie kennt nur Schnittstellen. Welche Implementierung sie bekommt, entscheidet der Aufrufer (Dependency Injection über den Konstruktor):

```cpp
// pico2_schranken.ino (produktiv)
Parkhaus parkhaus(servoEinfahrt, kassenSchranke, kasse /* KassenClient */, picoUhr, flashSpeicher, flashLogbuch, 5);

// test_parkhaus.cpp (Test)
Parkhaus parkhaus(schrankeMock, schrankeMock2, kasseStub, fakeUhr, fakeSpeicher, logbuchMock, 5);
```

Klassen von Pico 2 (Schranken):

```mermaid
classDiagram
  class Parkhaus {
    +Parkhaus(Schranke ein, Schranke aus, Kasse, Uhr, Speicher, Logbuch, kapazitaet)
    +einfahrt(kennzeichen) Ergebnis
    +ausfahrt(kennzeichen) Ergebnis
    +einfahrtManuellOeffnen(benutzer) bool
    +ausfahrtManuellOeffnen(benutzer) bool
    +aktualisieren()
    +freiePlaetze() int
  }
  class Schranke {
    <<interface>>
    +oeffnen() bool
    +schliessen()
  }
  class Kasse {
    <<interface>>
    +erreichbar() bool
    +status(kz) KassenAuskunft
    +einfahrtMelden(kz, zeit) bool
    +ausfahrtMelden(kz)
  }
  class Uhr {
    <<interface>>
    +jetzt() uint32
    +millisekunden() uint32
  }
  class Speicher {
    <<interface>>
    +offeneSpeichern(liste)
    +offeneLaden() liste
    +archivieren(eintrag)
  }
  class Logbuch {
    <<interface>>
    +eintragen(benutzer, text)
  }
  Parkhaus o-- Schranke
  Parkhaus o-- Kasse
  Parkhaus o-- Uhr
  Parkhaus o-- Speicher
  Parkhaus o-- Logbuch
  Schranke <|.. ServoSchranke : produktiv
  Schranke <|.. KassenSchranke : produktiv
  Schranke <|.. SchrankeMock : Test
  Kasse <|.. KassenClient : produktiv
  Kasse <|.. KasseStub : Test
  Kasse <|.. KasseDummy : Test
  KasseStub <|-- KasseMock : Test
  Uhr <|.. PicoUhr : produktiv
  Uhr <|.. FakeUhr : Test
  Speicher <|.. FlashSpeicher : produktiv
  Speicher <|.. FakeSpeicher : Test
  Logbuch <|.. FlashLogbuch : produktiv
  Logbuch <|.. LogbuchMock : Test
```

Pico 1 (Kasse) ist gleich aufgebaut: `Kassenlogik(Uhr, VorgangSpeicher, Schranke)`, produktiv mit `PicoUhr`, `FlashSpeicher` und `ServoSchranke`, im Test mit `FakeUhr`, `FakeSpeicher` und `SchrankeMock` bzw. `SchrankeDummy`.

### Identifizierte Abhängigkeiten und gewählte Test Doubles

| Abhängigkeit | Wo | Warum im automatischen Test schlecht | Was die Logik wirklich braucht | Test Double | Begründung |
|---|---|---|---|---|---|
| **Schranke** (Servo an GPIO, `Servo.write()`) | Pico 2 Einfahrt, Pico 1 Ausfahrt | Braucht echte Hardware. Ob sich der Arm bewegt, kann man nur von Auge prüfen. | Nur «öffnen» und «schliessen». Bei der Ausfahrt zusätzlich, ob das Öffnen bestätigt wurde. | **Mock** (`SchrankeMock`) | Wichtig ist nicht ein Rückgabewert, sondern *ob* und *wie oft* die Logik den Servo bewegt hätte (öffnet bei gültigem Kennzeichen, bleibt bei «Besetzt» zu, schliesst nach 5 s genau einmal). Das kann nur ein Mock prüfen, der sich die Aufrufe merkt. Mit `bestaetigt = false` spielt er auch eine Kasse ohne Strom nach (TC-19). |
| **Zeit** (`millis()`, Uhrzeit für Ein- und Ausfahrt) | beide | Langsam: Für TC-03 müsste man 40 Minuten warten, für TC-14 sekundengenau stoppen. Nicht deterministisch: jeder Lauf hat andere Zeiten. | Die aktuelle Uhrzeit in Sekunden und eine Laufzeit in Millisekunden. | **Fake** (`FakeUhr`) | Eine einfache, aber funktionierende Uhr, die der Test selbst stellt und vorspult (`vorspulen(16 * 60)`). Ein Stub mit fester Zeit reicht nicht, weil die Zeit *während* des Tests weiterlaufen muss (bezahlen, dann 15:01 später zur Ausfahrt). |
| **Kommunikation zwischen den Picos** (WLAN / HTTP an die Kasse) | Pico 2 | Braucht beide Picos und das WLAN. Ein Unterbruch (TC-13) lässt sich nur durch Ausstecken nachstellen. Antworten hängen vom Zustand von Pico 1 ab. | Antwort auf «ist das Kennzeichen bezahlt?» und «ist die Kasse erreichbar?». | **Stub** (`KasseStub`), **Mock** (`KasseMock`), **Dummy** (`KasseDummy`) | Für die Ausfahrt reicht ein Stub mit fest eingestellter Antwort (`Bezahlt`, `Offen`, `Abgelaufen`, nicht erreichbar). Ob die Antwort *richtig* ist, prüfen wir separat bei Pico 1. Für die Meldung der Einfahrten an Pico 1 (Nachliefern nach WLAN-Unterbruch) braucht es einen Mock, der sich die gemeldeten Kennzeichen merkt. Bei reinen Einfahrtstests spielt die Kasse keine Rolle: Dort bekommt die Logik einen Dummy, der den Test fehlschlagen lässt, falls er doch benutzt wird. |
| **Kamera** bzw. deren Simulation über die Weboberfläche | Pico 2 | Braucht Browser, WLAN und Klicks. | Nur das eingegebene Kennzeichen als Text. | **kein Double nötig** | Die Weboberfläche ruft `parkhaus.einfahrt(text)` auf. Im Test übergeben wir den Text direkt (`""`, `"???"`, `"sg-ÄÖ 42"`). Damit ist die Weboberfläche aus dem Test herausgelöst, ohne dass es ein Objekt zum Ersetzen braucht. |
| **Speicherung** der eingefahrenen Fahrzeuge und Zahlungen (LittleFS im Flash) | beide | Braucht den Flash des Picos. Zustand bleibt von einem Test zum nächsten erhalten, die Tests würden sich gegenseitig beeinflussen. | Liste speichern und wieder laden, Archiv ergänzen. | **Fake** (`FakeSpeicher`) | Vereinfachte Implementierung mit einem `std::vector` statt einer Datei (wie im Beispiel «Datenbank durch ArrayList» aus der Unterlage). Weil die Daten im Objekt bleiben, können wir einen Neustart nachstellen: neues `Parkhaus` mit demselben `FakeSpeicher` (TC-17). |
| **Logbuch** (LittleFS) | Pico 2 | wie Speicherung | Eintrag mit Benutzer und Text | **Mock** (`LogbuchMock`) | Die Testfälle TC-07, TC-09 und TC-19 verlangen einen bestimmten Eintrag (Benutzer `betreiber1`, Text «manuelle Öffnung Ausfahrt»). Der Mock merkt sich die Einträge, der Test prüft sie. |

**Spy:** Einen Spy haben wir nicht verwendet. Ein Spy umschliesst die *produktive* Implementierung. Unsere produktiven Implementierungen (Servo, HTTP, LittleFS) brauchen aber genau die Hardware, die wir im Test vermeiden wollen. Ein Spy wäre bei einem Integrationstest mit echter Hardware sinnvoll, z.B. um die HTTP-Anfragen zwischen den Picos mitzuschreiben.

### Übersicht der automatisierten Testfälle

✔ = vollständig automatisiert, ◐ = Logik automatisiert, ein Teil bleibt manuell (siehe Fazit), ✘ = nicht automatisiert

| Testfall (Testkonzept) | automatisierte Tests | Test Doubles | |
|---|---|---|---|
| TC-01 Einfahrt mit gültigem Kennzeichen | `test_TC01_einfahrt_gueltig_oeffnet_und_speichert` | SchrankeMock, KasseDummy, FakeUhr, FakeSpeicher | ◐ |
| TC-02 Einfahrt mit unlesbarem Kennzeichen | `test_TC02_einfahrt_leer_und_unlesbar_bleibt_zu`, `test_kennzeichen_gueltig_und_ungueltig` | SchrankeMock, KasseDummy | ✔ |
| TC-03 Bezahlung und Tarifberechnung | `test_TC03_40_minuten_kosten_chf_4_50_und_status_bezahlt`, `test_tarif_angebrochene_viertelstunden` | FakeUhr, FakeSpeicher, SchrankeDummy | ✔ |
| TC-04 Ausfahrt nach Bezahlung | `test_TC04_ausfahrt_bezahlt_oeffnet_und_archiviert` | SchrankeMock, KasseMock, FakeUhr, FakeSpeicher | ✔ |
| TC-05 Ausfahrt ohne Bezahlung | `test_TC05_ausfahrt_ohne_bezahlung_bleibt_zu`, `test_status_offen_vor_der_zahlung` | SchrankeMock, KasseStub | ✔ |
| TC-06 Ausfahrt nach abgelaufener Karenzzeit | `test_TC06_ausfahrt_karenzzeit_abgelaufen_bleibt_zu` (Pico 2), `test_TC06_nach_16_minuten_abgelaufen_und_nachzahlung` (Pico 1) | SchrankeMock, KasseStub, FakeUhr | ✔ |
| TC-07 Fallback an der Ausfahrt | `test_TC07_fallback_stufe1_leer_dann_von_hand`, `test_TC07_fallback_stufe2_manuelle_oeffnung_mit_logbuch` | SchrankeMock, KasseStub, LogbuchMock | ◐ |
| TC-08 Parkhaus voll | `test_TC08_parkhaus_voll_kein_sechstes_fahrzeug` | SchrankeMock, KasseDummy | ✔ |
| TC-09 Notfall-Öffnung Einfahrt | `test_TC09_notfall_oeffnung_einfahrt_bei_besetzt` | SchrankeMock, LogbuchMock | ◐ |
| TC-10 Bezahlung mit Quittung | `test_TC10_25_minuten_kosten_chf_3_00_quittungsdaten` | FakeUhr, FakeSpeicher | ◐ |
| TC-11 Kennzeichen mit Sonderzeichen | `test_TC11_kennzeichen_mit_sonderzeichen` (Pico 2), `test_TC11_kennzeichen_mit_sonderzeichen_wird_gefunden` (Pico 1), `test_kennzeichen_wird_normalisiert` | KasseDummy, FakeSpeicher | ✔ |
| TC-12 Ein- und Ausfahrt fast gleichzeitig | `test_TC12_ausfahrt_und_einfahrt_kurz_hintereinander` | SchrankeMock, KasseStub | ◐ |
| TC-13 WLAN-Unterbruch bei der Ausfahrt | `test_TC13_kasse_nicht_erreichbar_bleibt_zu_danach_wieder_ok`, `test_einfahrt_wird_nach_wlan_unterbruch_nachgeliefert` | KasseStub bzw. KasseMock (`online = false`) | ◐ |
| TC-14 Karenzzeit an der Grenze | `test_TC14_karenzzeit_14_30_gilt_noch`, `..._14_55_gilt_noch`, `..._genau_15_00_gilt_noch`, `..._15_10_abgelaufen`, `test_tarif_karenzzeit_grenze` | FakeUhr | ✔ |
| TC-15 Login ins Admin-Panel | – | – | ✘ |
| TC-16 Zählung der freien Plätze | `test_TC16_freie_plaetze_werden_gezaehlt` | SchrankeMock, KasseStub | ✔ |
| TC-17 Neustart von Pico 2 | `test_TC17_offene_parkvorgaenge_ueberstehen_neustart` (Pico 2), `test_TC17_zahlungen_ueberstehen_neustart` (Pico 1) | FakeSpeicher | ◐ |
| TC-18 Tarifwechsel an der 15-Minuten-Grenze (neu, siehe «Manuelle Tests») | `test_TC18_betrag_aendert_sich_an_der_15_minuten_grenze` | FakeUhr | ✔ |
| TC-19 Notfall-Öffnung Ausfahrt bei ausgefallener Kasse (neu, siehe «Manuelle Tests») | `test_TC19_ausfahrt_manuell_kasse_aus_meldet_keine_oeffnung`, `test_F003_bezahlt_aber_schranke_nicht_bestaetigt_bleibt_offen` | SchrankeMock (`bestaetigt = false`), LogbuchMock | ✔ |

Zusätzliche Tests ohne eigenen Testfall im Testkonzept: Schranken schliessen nach genau 5 Sekunden (beide Picos), Einfahrt wird an Pico 1 gemeldet, doppelte Einfahrt, Einfahrt ohne Uhrzeit, zweite Zahlung während der Karenzzeit, höchstens 30 Parkvorgänge in der Kasse, Reset, Hilfeknopf.

**Was die automatischen Tests besser können als die manuellen:** Bei TC-14 haben wir manuell mit der Uhr nur 14:30, 14:55 und 15:10 geprüft (Testkonzept: «ein paar Sekunden Ungenauigkeit»). Automatisch prüfen wir genau 15:00 und 15:01. Zur Kontrolle haben wir in `tarif.h` absichtlich `<=` durch `<` ersetzt: Zwei Tests sind sofort fehlgeschlagen. Ausserdem dauert ein Testlauf ein paar Sekunden statt rund 50 Minuten für Block B.

### Fazit: Was sich nicht automatisieren lässt

Die Logik ist jetzt fast vollständig automatisch getestet. Nicht automatisieren lassen sich die Teile, bei denen genau die echte Hardware oder Umgebung das Prüfziel ist, also das, was wir im Test ersetzt haben:

- **TC-15 Login ins Admin-Panel:** Login, Cookies und Weiterleitungen sind Teil der Weboberfläche im Sketch (`WebServer`). Diese haben wir nicht aus dem Sketch herausgelöst. Automatisieren könnte man das nur mit einem Double für den `WebServer` oder mit einem Browser-Test gegen den echten Pico. Deshalb sind auch TC-07 und TC-09 nur teilweise automatisiert: Die Logik der manuellen Öffnung und der Logbucheintrag sind getestet, der Weg über Login und Klick im Admin-Panel nicht.
- **Reaktionszeit 2 Sekunden (TC-01) und echte Bewegung des Servos:** Der Mock zeigt nur, dass `oeffnen()` aufgerufen wurde. Ob der Arm wirklich hochgeht, in die richtige Richtung dreht und wie schnell, sieht man nur an der Hardware.
- **Echter WLAN-Unterbruch (TC-13) und gleichzeitige Anfragen (TC-12):** Der Stub spielt «nicht erreichbar» nur nach. Ob Pico 2 bei einem echten Timeout nicht abstürzt und zwei Geräte gleichzeitig bedient werden, prüft nur der manuelle Integrationstest mit beiden Picos.
- **Echter Stromunterbruch (TC-17):** Der Fake beweist, dass die Logik die gespeicherten Daten richtig wieder lädt. Ob LittleFS im Flash die Datei wirklich übersteht, zeigt nur der Test am Pico.
- **Darstellung der Quittung und der Displays (TC-10, TC-09 Anzeige «Besetzt»):** Die Daten prüfen wir automatisch, wie sie im Browser aussehen und ob man drucken kann, nicht.
- **Uhrzeitabgleich zwischen Browser, Pico 1 und Pico 2:** Hängt von WLAN und Browser ab.
- **Bedienbarkeit (explorative Session):** Ob jemand ohne Anleitung durchkommt, kann kein automatischer Test beurteilen.

Deshalb bleiben diese Testfälle im Testkonzept manuell. Die automatischen Tests ersetzen den manuellen Testlauf nicht, sie machen ihn aber kürzer: Die ganze Logik ist schon vor dem Hochladen geprüft.

## Kurze Beschreibung der Umsetzung

Das System besteht aus zwei Raspberry Pi Pico W, die über WLAN miteinander sprechen (Aufbau wie im Testkonzept beschrieben).

| | Pico 1 – Kasse | Pico 2 – Schranken |
|---|---|---|
| Sketch | [`pico1_kasse/`](pico1_kasse/pico1_kasse.ino) | [`pico2_schranken/`](pico2_schranken/pico2_schranken.ino) |
| Logik | [`Kassenlogik`](pico1_kasse/src/logik/kassenlogik.h), [`tarif.h`](pico1_kasse/src/logik/tarif.h) | [`Parkhaus`](pico2_schranken/src/logik/parkhaus.h) |
| Weboberfläche | Kassenautomat: Kennzeichen eingeben, Betrag anzeigen, bezahlen (Karte / TWINT / Bargeld simuliert), Quittung optional | Kamera-Simulation für Einfahrt und Ausfahrt, Anzeige freie Plätze, Admin-Panel |
| Hardware | Servo Ausfahrt an GP8 | Servo Einfahrt an GP8 |
| Daten | Parkvorgänge mit Einfahrtszeit und Zahlungen | Offene Parkvorgänge, Archiv, Logbuch |

Pico 2 spannt das Test-WLAN als Access Point auf. Pico 1 verbindet sich damit und meldet sich alle 5 Sekunden bei Pico 2. So kennt Pico 2 die Adresse der Kasse, und die Uhren der beiden Picos werden abgeglichen.

**Ablauf**

1. **Einfahrt:** In der Kamera-Simulation wird das Kennzeichen eingetippt. Pico 2 prüft es, speichert Kennzeichen und Einfahrtszeit, öffnet die Einfahrtsschranke (Servo) und meldet die Einfahrt an Pico 1.
2. **Kasse:** Am Kassenautomaten (Pico 1) gibt der Gast sein Kennzeichen ein. Der Betrag wird berechnet (CHF 1.50 pro angebrochene 15 Minuten). Nach der Zahlung gilt das Kennzeichen 15 Minuten als «bezahlt» (Karenzzeit). Danach kann eine Quittung angezeigt werden.
3. **Ausfahrt:** In der Kamera-Simulation wird das Kennzeichen an der Ausfahrt eingetippt. Pico 2 fragt bei Pico 1 den Bezahlstatus ab. Nur bei «bezahlt» innerhalb der Karenzzeit öffnet die Ausfahrtsschranke (Pico 2 schickt Pico 1 den Befehl, dessen Servo zu öffnen), und der Parkvorgang wird archiviert. Sonst bleibt sie zu und das Display zeigt «Parkgebühr nicht bezahlt. Bitte zum Automaten.»
4. Die Schranken schliessen nach 5 Sekunden automatisch. Während eine Schranke offen ist, leuchtet die LED auf Pico 2.

**Uhrzeit:** Der Pico hat keine Echtzeituhr und im Test-WLAN gibt es kein Internet (kein NTP). Beim ersten Aufruf einer Weboberfläche übernimmt der Pico deshalb die Uhrzeit des Browsers. Pico 2 ist die Referenzuhr, Pico 1 übernimmt die Zeit von Pico 2. Nach einem Neustart von Pico 2 holt sich Pico 2 die Zeit von Pico 1 zurück.

**Speicherung:** Offene Parkvorgänge, Zahlungen, Archiv und Logbuch werden im Flash (LittleFS) gespeichert und überstehen einen Neustart.

### Festgelegte Werte (aus Testkonzept, Kapitel 2.5)

| Wert | Festlegung |
|---|---|
| Tarif | CHF 1.50 pro angebrochene 15 Minuten |
| Karenzzeit | 15:00 Minuten ab Bezahlung, bis und mit 15:00 |
| Kapazität | 5 Parkplätze |
| Admin-Konto | `betreiber1` / `Park2026!` (nur im Test-WLAN) |
| Meldung unlesbares Kennzeichen | «Kennzeichen nicht erkannt. Bitte Hilfeknopf drücken.» |
| Meldung nicht bezahlt | «Parkgebühr nicht bezahlt. Bitte zum Automaten.» |
| Anzeige voll | «Besetzt» |

Die Werte stehen als Konstanten oben in den beiden Sketches, in [`parkhaus.cpp`](pico2_schranken/src/logik/parkhaus.cpp) (Meldungen) bzw. in [`tarif.h`](pico1_kasse/src/logik/tarif.h).

## Umgesetzte User Stories / Anforderungen

| User Story | Umsetzung | Status | Testfälle |
|---|---|---|---|
| **US 1** Automatische Einfahrt | Kennzeichen über Kamera-Simulation erfassen, prüfen, mit Datum und Uhrzeit speichern, danach Schranke öffnen. Unlesbares Kennzeichen (leer, «???») → «Kennzeichen nicht erkannt. Bitte Hilfeknopf drücken.», Schranke bleibt zu. Kennzeichen mit Umlauten/Bindestrich (UTF-8) werden korrekt gespeichert. | ✅ umgesetzt | TC-01, TC-02, TC-11 |
| **US 2** Bezahlung am Parkautomaten | Kennzeichen eingeben, Betrag nach Parkdauer berechnen, Zahlung mit Karte / TWINT / Bargeld (simuliert), danach 15 Minuten «bezahlt». Quittung optional («Quittung drucken? Ja/Nein»). Nach Ablauf der Karenzzeit wird eine Nachzahlung verlangt. | ✅ umgesetzt (Zahlung simuliert) | TC-03, TC-10, TC-14, TC-18 |
| **US 3** Kontrollierte Ausfahrt | Bezahlstatus bei Pico 1 abfragen. Bezahlt und innerhalb Karenzzeit → Schranke öffnet, schliesst automatisch, Parkvorgang wird archiviert. Sonst bleibt die Schranke zu. Ist Pico 1 nicht erreichbar, bleibt die Schranke ebenfalls zu. | ✅ umgesetzt | TC-04, TC-05, TC-06, TC-12, TC-13 |
| **US 4** Statusanzeige & Besetzt-Meldung | Freie Plätze werden bei jeder Ein- und Ausfahrt gezählt und auf der Kamera-Simulation sowie unter `/anzeige` angezeigt. Bei 0 freien Plätzen «Besetzt», Einfahrt bleibt zu. | ✅ umgesetzt | TC-08, TC-16 |
| **US 5** Manuelle Notfall-Öffnung | Admin-Panel mit Login, jede Schranke einzeln manuell öffnen (auch bei «Besetzt»), jede Öffnung im Logbuch mit Uhrzeit und Benutzerkonto. Hilfeknopf an Ein- und Ausfahrt. Reset-Funktion für die Tests. | ✅ umgesetzt (über Weboberfläche, kein physischer Schalter) | TC-07, TC-09, TC-15, TC-19 |
| Nicht-funktional: Wiederherstellbarkeit | Offene Parkvorgänge und Zahlungen bleiben nach Stromunterbruch erhalten (LittleFS). | ✅ umgesetzt | TC-17 |
| Minimaler Funktionsumfang (Aufgabe) | Ein- und Ausfahrtsschranke, Berechnung und Bezahlung der Parkgebühr | ✅ umgesetzt | – |

**Nicht umgesetzt (bewusst, siehe Testkonzept 2.3):** echte Kamera / Bilderkennung, echtes Zahlungsterminal und TWINT, physischer Schalter für die Notfall-Öffnung.

## Hardware und Verdrahtung

- 2 × Raspberry Pi Pico W
- 2 × Servo SG90: Einfahrt an **Pico 2**, Ausfahrt an **Pico 1**

Beide Picos sind gleich verdrahtet:

| SG90 | Pico |
|---|---|
| rot (VCC) | VBUS, Pin 40 (5 V) |
| braun (GND) | GND, Pin 8 |
| orange (Signal) | GP8, Pin 11 |

Die Ausfahrtsschranke an Pico 1 öffnet nur auf Befehl von Pico 2 (`/api/schranke`). Alternativ kann der Ausfahrts-Servo auch an Pico 2 (GP9, Pin 12) hängen, Pico 2 steuert beide Varianten an. Ist Pico 1 nicht erreichbar, kann die Ausfahrt dann nur noch über GP9 von Pico 2 geöffnet werden.

Schranke zu = 90°, offen = 0° (`WINKEL_ZU`, `WINKEL_OFFEN` oben in beiden Sketches). Steht der Arm bei «zu» nicht waagrecht, den Arm vom Servo abziehen und waagrecht wieder aufstecken. Dreht er beim Öffnen in die falsche Richtung, `WINKEL_OFFEN` auf 180 setzen.

![Aufbau eines Picos mit Servo](docs/aufbau.jpeg)

## Installation

1. Arduino IDE installieren.
2. Unter *Datei → Einstellungen → Zusätzliche Boardverwalter-URLs* eintragen:
   `https://github.com/earlephilhower/arduino-pico/releases/download/global/package_rp2040_index.json`
3. Im Boardverwalter **«Raspberry Pi Pico/RP2040/RP2350» (Earle F. Philhower)** installieren. Alle verwendeten Bibliotheken (`WiFi`, `WebServer`, `HTTPClient`, `Servo`, `LittleFS`) sind darin enthalten.
4. Board **«Raspberry Pi Pico W»** wählen.
5. Unter *Werkzeuge → Flash Size* eine Variante **mit FS** wählen (z.B. «2MB (Sketch: 1MB, FS: 1MB)»). Sonst funktioniert die Speicherung nicht.
6. `pico2_schranken/pico2_schranken.ino` auf den Pico mit den Servos laden, `pico1_kasse/pico1_kasse.ino` auf den anderen Pico.

**Alternative: VS Code mit PlatformIO.** `parksystem.code-workspace` öffnen (*Datei → Arbeitsbereich aus Datei öffnen*). Jeder Sketch-Ordner hat eine eigene `platformio.ini` mit zwei Umgebungen: `pico` (Standard, Firmware) und `native` (automatische Tests auf dem PC). Mit «Upload» in der PlatformIO-Leiste wird der Sketch des gewählten Ordners auf den Pico geladen.

Die Arduino IDE kompiliert die Dateien in `src/` automatisch mit, der Ordner `test/` wird ignoriert.

## Bedienung

1. Pico 2 zuerst einschalten. Er erstellt das WLAN **`Parksystem-TEST`** (Passwort `parken2026`).
2. Pico 1 einschalten. Er verbindet sich automatisch.
3. Laptop oder Handy mit dem WLAN `Parksystem-TEST` verbinden.

| Seite | Adresse |
|---|---|
| Kamera-Simulation (Einfahrt/Ausfahrt) | http://192.168.42.1/ |
| Anzeige freie Plätze | http://192.168.42.1/anzeige |
| Admin-Panel | http://192.168.42.1/admin |
| Kasse (Pico 1) | http://192.168.42.2/ (feste IP seit Firmware 1.1.0, F-001) oder Link «Kasse (Pico 1)» in der Navigation von Pico 2 |

Der serielle Monitor (115200 Baud) zeigt bei beiden Picos, was passiert (Einfahrt, Zahlung, Schranke offen/zu, Logbuch).

## Schnittstelle Pico 1 ↔ Pico 2

Seit Firmware 1.3.0 antworten beide Seiten mit JSON (`Content-Type: application/json; charset=utf-8`). Jede Anfrage braucht den gemeinsamen Schlüssel `key` als Query-Parameter. Pico 2 schickt bei jeder Anfrage seine Uhrzeit (`t`, `tz`) mit. Die vollständige Spezifikation mit allen Feldern, Fehlercodes und Beispielen steht im Dokument zu A07-01.

| Richtung | Anfrage | Antwort bei Erfolg (200) |
|---|---|---|
| Pico 1 → Pico 2 | `GET /api/hello?t=..&tz=..&ok=..` | `{"ok":true,"uhrGueltig":true,"t":..,"tz":..}` |
| Pico 2 → Pico 1 | `GET /api/status?kz=..` | `{"kennzeichen":"ZH 123456","status":"bezahlt","bezahlt":true,"bezahltUm":..,"rappen":450}` |
| Pico 2 → Pico 1 | `POST /api/einfahrt` mit `{"kennzeichen":..,"einfahrt":..}` | `{"ok":true,"kennzeichen":..}` |
| Pico 2 → Pico 1 | `POST /api/ausfahrt` mit `{"kennzeichen":..}` | `{"ok":true,"kennzeichen":..}` |
| Pico 2 → Pico 1 | `POST /api/reset` | `{"ok":true}` |
| Pico 2 → Pico 1 | `POST /api/schranke` (Ausfahrtsschranke öffnen) | `{"ok":true,"offen":true}` |

Fehler: 400 (Parameter oder JSON ungültig), 403 (Key falsch), 404 (Kennzeichen unbekannt bzw. Pfad unbekannt), 405 (falsche Methode), 413 (Body zu gross), immer als `{"fehler":"..","meldung":".."}`. Die Schranke öffnet nur bei 200 mit `"bezahlt":true`, in allen anderen Fällen bleibt sie zu.

Kann eine Einfahrt nicht sofort an Pico 1 gemeldet werden (z.B. WLAN-Unterbruch), liefert Pico 2 sie automatisch nach. Im Admin-Panel steht pro Parkvorgang, ob er schon übermittelt wurde.

## Projektstruktur

```
parksystem/
├── README.md
├── REVIEW.md                    Findings des Code-Reviews (A04-05)
├── pico1_kasse/
│   ├── pico1_kasse.ino          Weboberfläche Kasse, WLAN, Verdrahtung der Objekte
│   ├── platformio.ini           env:pico (Firmware) und env:native (Tests)
│   ├── src/logik/               Kassenlogik, KassenApi, json.h, tarif.h, kennzeichen.h, Schnittstellen
│   ├── src/adapter/             ServoSchranke, PicoUhr, FlashSpeicher
│   └── test/
│       ├── doubles/             FakeUhr, FakeSpeicher, SchrankeMock, SchrankeDummy
│       ├── test_kasse/          23 Tests
│       └── test_api/            13 Tests der Schnittstelle (Server-Seite)
├── pico2_schranken/
│   ├── pico2_schranken.ino      Kamera-Simulation, Anzeige, Admin-Panel, Verdrahtung der Objekte
│   ├── platformio.ini           env:pico (Firmware) und env:native (Tests)
│   ├── src/logik/               Parkhaus, GesteuerteSchranke, KassenClient, KassenSchranke, json.h, kennzeichen.h, Schnittstellen
│   ├── src/adapter/             ServoSchranke, PicoHttp, PicoUhr, FlashSpeicher, FlashLogbuch
│   └── test/
│       ├── doubles/             SchrankeMock, KasseStub, KasseMock, KasseDummy, HttpStub, HttpMock, FakeUhr, FakeSpeicher, LogbuchMock
│       ├── test_parkhaus/       25 Tests
│       └── test_schnittstelle/  30 Tests der Schnittstelle (Client-Seite)
├── schnittstellentest/          Black-Box-Tests der Kasse über HTTP (pytest + requests, A07-01)
└── docs/
    ├── Testkonzept_Parksystem_v1.1.pdf
    ├── Testprotokoll_Parksystem.pdf   Testlauf, Fehlerberichte, Retest (A01-04)
    └── aufbau.jpeg
```

`kennzeichen.h` und `json.h` gibt es in beiden Sketches, weil die Arduino IDE nur Dateien im eigenen Sketch-Ordner kompiliert. Die Dateien sind jeweils identisch.

## Manuelle Tests

Die manuellen Testfälle TC-01 bis TC-17 stehen im [Testkonzept](docs/Testkonzept_Parksystem_v1.1.pdf). Vor jedem Testfall aus Block A wird im Admin-Panel «System zurücksetzen» ausgeführt.

Beim Testlauf (Auftrag A01-04, [Testprotokoll](docs/Testprotokoll_Parksystem.pdf), Anhang A) sind zwei Testfälle dazugekommen. Sie prüfen die Korrekturen F-002 und F-003:

| Testfall | Vorgehen | Erwartetes Resultat |
|---|---|---|
| TC-18 Tarifwechsel an der 15-Minuten-Grenze | Fahrzeug einfahren lassen, bei ca. 14:40 Min. Parkdauer die Kasse öffnen (Betrag CHF 1.50), erst nach 15:00 Min. auf «Bezahlen» klicken | Meldung «Der Betrag hat sich inzwischen geändert. Bitte neuen Betrag prüfen.», neuer Betrag CHF 3.00, es wird nichts gebucht |
| TC-19 Notfall-Öffnung Ausfahrt bei ausgefallener Kasse | Pico 1 vom Strom trennen, im Admin-Panel «Ausfahrt manuell öffnen» | Meldung «Ausfahrtsschranke NICHT geöffnet …», Logbuch «manuelle Öffnung Ausfahrt fehlgeschlagen (Kasse nicht erreichbar)», keine falsche Erfolgsmeldung |

Welche Teile der manuellen Testfälle jetzt automatisch geprüft werden, steht oben unter «Übersicht der automatisierten Testfälle».
