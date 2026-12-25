# Schnittstellentests Server-Seite (Kasse)

Black-Box-Tests der Kasse (Pico 1) über HTTP, Auftrag A07-01. Die Testfälle S-01 bis S-35 stehen mit
Bezug zur Spezifikation im Dokument «Schnittstellen testen Parksystem», Kapitel 3.

Werkzeug: **Python mit pytest und requests**. Gewählt, weil die Tests damit wiederholbar sind
(`POST /api/reset` vor jedem Test), weil sich JSON-Felder und Datentypen direkt prüfen lassen
und weil sich auch gleichzeitige Anfragen (Robustheit) einfach mit Threads schreiben lassen.

## Vorbereitung (einmal)

```powershell
py -m pip install -r requirements.txt
```

## Testlauf

1. Beide Picos mit **Firmware 1.3.2** einschalten. Pico 2 spannt das WLAN auf und wird für S-27 (`/api/hello`) gebraucht.
2. Notebook mit dem WLAN `Parksystem-TEST` verbinden (Passwort `parken2026`).
3. `http://192.168.42.1/` im Browser öffnen (Pico 2 übernimmt die Uhrzeit) und im Admin-Panel
   «System zurücksetzen» ausführen, damit Pico 2 keine Einfahrten nachliefert.
4. Kontrolle: `http://192.168.42.2/` zeigt die Kasse mit «Firmware 1.3.2» unten.
5. Tests starten:

```powershell
cd schnittstellentest
py -m pytest --tester "Vorname Nachname"
```

Der Lauf dauert unter einer Minute. Bei S-06 öffnet sich die Ausfahrtsschranke an Pico 1 kurz (von Auge prüfen und notieren), bei S-26 und S-34 darf sie sich nicht bewegen.

## Ergebnis

Nach dem Lauf liegt das Testprotokoll im Ordner `ergebnisse/`:

- `testprotokoll_server_<Datum>.md` mit Datum, Firmware, Tester, erwartetem und tatsächlichem Ergebnis pro Testfall
- `testprotokoll_server_<Datum>.csv` dasselbe für Excel
- `testprotokoll_server_<Datum>_rohdaten.txt` jede Anfrage und Antwort vollständig (URL, Body, Statuscode, Header)

Andere Adresse der Kasse: `py -m pytest --url http://192.168.42.2`. Einzelner Testfall: `py -m pytest -k S18`.

## Bekannter Startzustand

Vor jedem Test schickt die Fixture `api` (in `conftest.py`) `POST /api/reset`. Jeder Test legt seine
Testdaten selbst an (Einfahrt melden, über die Weboberfläche der Kasse bezahlen). Die Uhrzeit der
Kasse wird bei jeder Anfrage über den Parameter `t` auf die Zeit des Notebooks gestellt, wie es
auch Pico 2 macht. So ist die Karenzzeit-Grenze (S-18) sekundengenau prüfbar, ohne 15 Minuten zu warten.
