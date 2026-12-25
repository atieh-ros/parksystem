"""Black-Box-Tests der Kasse (Pico 1) über HTTP, A07-01 Server-Seite.

Jeder Test gehört zu einem Testfall S-xx im Dokument «Schnittstellen testen Parksystem»
(Kapitel 3) und bezieht sich auf die Spezifikation (Kapitel 2). Die erste Zeile des Docstrings
ist der Titel im Testprotokoll, der Rest das erwartete Ergebnis.

Start (Notebook im WLAN Parksystem-TEST, beide Picos laufen):
    py -m pytest --tester "Vorname Nachname"
"""
import threading
import time

import requests

JSON_TYP = "application/json; charset=utf-8"
KZ = "ZH 123456"


def body(r):
    assert r.headers.get("Content-Type") == JSON_TYP, f"Content-Type ist {r.headers.get('Content-Type')!r}"
    return r.json()


def pruefe_fehler(r, code, fehler, feld=None):
    assert r.status_code == code, f"Statuscode {r.status_code} statt {code}"
    b = body(r)
    assert b.get("fehler") == fehler, f"fehler={b.get('fehler')!r} statt {fehler!r}"
    assert type(b.get("meldung")) is str and b["meldung"], "Feld meldung fehlt"
    if feld:
        assert b.get("feld") == feld, f"feld={b.get('feld')!r} statt {feld!r}"
    return b


# ---------------------------------------------------------------- Positivtests

def test_S01_einfahrt_melden(api):
    """Einfahrt melden (POST /api/einfahrt)
    Erwartet: 200, {"ok": true, "kennzeichen": "ZH 123456"}"""
    r = api.einfahrt(KZ)
    assert r.status_code == 200
    assert body(r) == {"ok": True, "kennzeichen": KZ}


def test_S02_status_eingefahren_nicht_bezahlt(api):
    """Status: eingefahren, aber nicht bezahlt
    Erwartet: 200, status "offen", bezahlt false, bezahltUm 0, rappen 0"""
    api.einfahrt(KZ)
    r = api.status(KZ)
    assert r.status_code == 200
    assert body(r) == {"kennzeichen": KZ, "status": "offen", "bezahlt": False, "bezahltUm": 0, "rappen": 0}


def test_S03_status_bezahlt(api):
    """Status: bezahlt (Zahlung über die Weboberfläche der Kasse)
    Erwartet: 200, status "bezahlt", bezahlt true, bezahltUm > 0, rappen = bezahlter Betrag (150 bei 10 Min.)"""
    api.einfahrt(KZ, einfahrt=int(time.time()) - 600)
    betrag = api.bezahlen(KZ)
    b = body(api.status(KZ))
    assert b["status"] == "bezahlt" and b["bezahlt"] is True
    assert b["bezahltUm"] > 0
    assert b["rappen"] == betrag == 150


def test_S04_ausfahrt_melden(api):
    """Ausfahrt melden (POST /api/ausfahrt)
    Erwartet: 200 {"ok": true, ...}, danach kennt die Kasse das Fahrzeug nicht mehr (404)"""
    api.einfahrt(KZ)
    r = api.ausfahrt(KZ)
    assert r.status_code == 200 and body(r)["ok"] is True
    assert api.status(KZ).status_code == 404


def test_S05_reset(api):
    """Reset (POST /api/reset)
    Erwartet: 200 {"ok": true}, danach sind alle Parkvorgänge gelöscht (404)"""
    api.einfahrt(KZ)
    api.einfahrt("GR 1")
    r = api.reset()
    assert r.status_code == 200 and body(r) == {"ok": True}
    assert api.status(KZ).status_code == 404
    assert api.status("GR 1").status_code == 404


def test_S06_schranke_oeffnen(api):
    """Ausfahrtsschranke öffnen (POST /api/schranke)
    Erwartet: 200 {"ok": true, "offen": true}, Servo an Pico 1 öffnet und schliesst nach 5 s"""
    r = api.schranke()
    assert r.status_code == 200
    assert body(r) == {"ok": True, "offen": True}


# ---------------------------------------------------------------- Negativtests

def test_S07_unbekanntes_kennzeichen(api):
    """Status für ein unbekanntes Kennzeichen
    Erwartet: 404, fehler "kennzeichen_unbekannt", kennzeichen "ZH 999999\""""
    b = pruefe_fehler(api.status("ZH 999999"), 404, "kennzeichen_unbekannt")
    assert b["kennzeichen"] == "ZH 999999"


def test_S08_parameter_kz_fehlt(api):
    """Status ohne Parameter kz
    Erwartet: 400, fehler "parameter", feld "kz\""""
    pruefe_fehler(api.status(None), 400, "parameter", "kz")


def test_S09_parameter_kz_leer(api):
    """Status mit leerem kz bzw. nur Leerzeichen
    Erwartet: 400, fehler "parameter", feld "kz\""""
    pruefe_fehler(api.status(""), 400, "parameter", "kz")
    pruefe_fehler(api.status("   "), 400, "parameter", "kz")


def test_S10_key_falsch_oder_fehlt(api):
    """Anfrage mit falschem bzw. ohne API-Key
    Erwartet: 403, fehler "key", die Kasse ändert nichts (Einfahrt wird nicht gespeichert)"""
    pruefe_fehler(api.status(KZ, key="falsch"), 403, "key")
    pruefe_fehler(api.status(KZ, key=None), 403, "key")
    pruefe_fehler(api.einfahrt(KZ, key="falsch"), 403, "key")
    assert api.status(KZ).status_code == 404


def test_S11_falsche_http_methode(api):
    """Falsche HTTP-Methode (POST auf /api/status, GET auf /api/einfahrt, DELETE auf /api/reset)
    Erwartet: 405, fehler "methode", Header Allow mit der erlaubten Methode"""
    r = api.anfrage("POST", "/api/status", params=api.params(kz=KZ), json_body={})
    pruefe_fehler(r, 405, "methode")
    assert r.headers.get("Allow") == "GET"
    r = api.anfrage("GET", "/api/einfahrt", params=api.params())
    pruefe_fehler(r, 405, "methode")
    assert r.headers.get("Allow") == "POST"
    pruefe_fehler(api.anfrage("DELETE", "/api/reset", params=api.params()), 405, "methode")


def test_S12_unbekannte_url(api):
    """Unbekannte URL unter /api/
    Erwartet: 404, fehler "nicht_gefunden" (auch als JSON)"""
    pruefe_fehler(api.anfrage("GET", "/api/bezahlt", params=api.params(kz=KZ)), 404, "nicht_gefunden")


def test_S13_ungueltiges_json(api):
    """Einfahrt mit ungültigem JSON, ohne Body oder als Formular statt JSON
    Erwartet: 400, fehler "json", nichts wird gespeichert"""
    p = api.params()
    kaputt = api.anfrage("POST", "/api/einfahrt", params=p, daten='{"kennzeichen":"ZH 123456",',
                         headers={"Content-Type": "application/json"})
    pruefe_fehler(kaputt, 400, "json")
    pruefe_fehler(api.anfrage("POST", "/api/einfahrt", params=p), 400, "json")
    formular = api.anfrage("POST", "/api/einfahrt", params=p, daten={"kennzeichen": KZ, "einfahrt": "1794200000"})
    pruefe_fehler(formular, 400, "json")
    assert api.status(KZ).status_code == 404


def test_S14_feld_fehlt_oder_falscher_typ(api):
    """Einfahrt mit fehlendem Feld oder falschem Datentyp
    Erwartet: 400, fehler "parameter", feld nennt das betroffene Feld"""
    p = api.params()
    jetzt = int(time.time())
    faelle = [({"einfahrt": jetzt}, "kennzeichen"),
              ({"kennzeichen": KZ}, "einfahrt"),
              ({"kennzeichen": KZ, "einfahrt": str(jetzt)}, "einfahrt"),
              ({"kennzeichen": 123456, "einfahrt": jetzt}, "kennzeichen"),
              ({"kennzeichen": KZ, "einfahrt": jetzt + 0.5}, None)]
    for daten, feld in faelle:
        r = api.anfrage("POST", "/api/einfahrt", params=p, json_body=daten)
        if feld:
            pruefe_fehler(r, 400, "parameter", feld)
        else:  # Kommazahl ist laut Spezifikation kein gültiges JSON für die Schnittstelle
            assert r.status_code == 400
    assert api.status(KZ).status_code == 404


# ---------------------------------------------------------------- Grenzwerte

def test_S15_laenge_kennzeichen(api):
    """Länge des Kennzeichens: 2 und 16 Zeichen gültig, 1 und 17 Zeichen ungültig
    Erwartet: 200 bei 2 und 16 Zeichen, 400 feld "kennzeichen" bei 1 und 17 Zeichen"""
    assert api.einfahrt("A1").status_code == 200
    assert api.einfahrt("ZH 1234567890123").status_code == 200  # 16 Zeichen
    pruefe_fehler(api.einfahrt("1"), 400, "parameter", "kennzeichen")
    pruefe_fehler(api.einfahrt("ZH 12345678901234"), 400, "parameter", "kennzeichen")  # 17 Zeichen
    pruefe_fehler(api.status("ZH 12345678901234"), 400, "parameter", "kz")


def test_S16_sonderzeichen_und_umlaute(api):
    """Umlaute und Sonderzeichen im Kennzeichen
    Erwartet: "SG-ÄÖ 42" wird gespeichert und unverändert zurückgegeben, "ZH<1>", "ZH_1", "ZH\\"1" -> 400"""
    assert api.einfahrt("SG-ÄÖ 42").status_code == 200
    b = body(api.status("SG-ÄÖ 42"))
    assert b["kennzeichen"] == "SG-ÄÖ 42"
    for falsch in ["ZH<1>", "ZH_1", 'ZH"1', "ZH 1;DROP"]:
        pruefe_fehler(api.einfahrt(falsch), 400, "parameter", "kennzeichen")


def test_S17_gross_kleinschreibung_und_leerzeichen(api):
    """Gross-/Kleinschreibung und Leerzeichen
    Erwartet: "  zh   123456 " wird als "ZH 123456" gespeichert und unter jeder Schreibweise gefunden"""
    r = api.einfahrt("  zh   123456 ")
    assert body(r)["kennzeichen"] == KZ
    for schreibweise in [KZ, "zh 123456", " ZH  123456  "]:
        r = api.status(schreibweise)
        assert r.status_code == 200 and body(r)["kennzeichen"] == KZ


def test_S18_karenzzeit_grenze(api):
    """Karenzzeit: 15:00 Minuten nach der Zahlung bezahlt, 15:01 abgelaufen (Uhrzeit über t gesetzt)
    Erwartet: t = bezahltUm + 900 -> "bezahlt"; t = bezahltUm + 901 -> "abgelaufen", bezahlt false"""
    api.einfahrt(KZ, einfahrt=int(time.time()) - 600)
    api.bezahlen(KZ)
    bezahlt_um = body(api.status(KZ))["bezahltUm"]
    b = body(api.status(KZ, t=bezahlt_um + 900))
    assert b["status"] == "bezahlt" and b["bezahlt"] is True
    b = body(api.status(KZ, t=bezahlt_um + 901))
    assert b["status"] == "abgelaufen" and b["bezahlt"] is False


def test_S19_einfahrtszeit_grenzen(api):
    """Grenzen der Einfahrtszeit (Unix-Zeit)
    Erwartet: 1700000000 und 4294967295 -> 200; 1699999999, 0, -1 und 4294967296 -> 400 feld "einfahrt\""""
    assert api.einfahrt(KZ, einfahrt=1700000000).status_code == 200
    assert api.einfahrt("GR 1", einfahrt=4294967295).status_code == 200
    for zeit in [1699999999, 0, -1, 4294967296]:
        pruefe_fehler(api.einfahrt("BE 1", einfahrt=zeit), 400, "parameter", "einfahrt")


def test_S20_sehr_langer_body(api):
    """Sehr langer Request-Body (Kennzeichen mit 1000 Zeichen)
    Erwartet: 413, fehler "zu_gross", die Kasse bleibt erreichbar"""
    pruefe_fehler(api.einfahrt("A" * 1000), 413, "zu_gross")
    assert api.status(KZ).status_code == 404


# ---------------------------------------------------------------- Format

def test_S21_content_type_bei_allen_antworten(api):
    """Content-Type bei Erfolg und bei Fehlern
    Erwartet: jede Antwort unter /api/ hat Content-Type "application/json; charset=utf-8" und gültiges JSON"""
    api.einfahrt(KZ)
    antworten = [api.status(KZ), api.status("ZH 999999"), api.status(None), api.status(KZ, key="x"),
                 api.anfrage("PUT", "/api/status", params=api.params()), api.anfrage("GET", "/api/x"),
                 api.schranke()]
    for r in antworten:
        body(r)
    api.ist = f"{len(antworten)} Antworten (200, 404, 400, 403, 405, 404, 200) alle mit {JSON_TYP}"


def test_S22_felder_und_datentypen(api):
    """Alle Felder vorhanden, Datentypen stimmen (true statt "true", Zahl statt Text)
    Erwartet: kennzeichen/status Text, bezahlt Wahrheitswert, bezahltUm/rappen ganze Zahlen, keine weiteren Felder"""
    api.einfahrt(KZ, einfahrt=int(time.time()) - 600)
    for schritt in ("offen", "bezahlt"):
        if schritt == "bezahlt":
            api.bezahlen(KZ)
        b = body(api.status(KZ))
        assert set(b) == {"kennzeichen", "status", "bezahlt", "bezahltUm", "rappen"}
        assert type(b["kennzeichen"]) is str and type(b["status"]) is str
        assert type(b["bezahlt"]) is bool
        assert type(b["bezahltUm"]) is int and type(b["rappen"]) is int


def test_S23_fehlerantworten_einheitlich(api):
    """Aufbau aller Fehlerantworten
    Erwartet: Felder fehler (Text) und meldung (Text), bei Parameterfehlern zusätzlich feld"""
    for r in [api.status("ZH 999999"), api.status(None), api.status(KZ, key="x"),
              api.anfrage("POST", "/api/status", params=api.params()), api.einfahrt("ZH<1>")]:
        b = body(r)
        assert type(b.get("fehler")) is str and type(b.get("meldung")) is str
        if b["fehler"] == "parameter":
            assert type(b.get("feld")) is str


def test_S24_erneute_einfahrt_ueberschreibt(api):
    """Dieselbe Einfahrt zweimal melden (z.B. Nachlieferung von Pico 2)
    Erwartet: beide Male 200, danach genau ein Parkvorgang mit der neuen Einfahrtszeit, Status "offen\""""
    api.einfahrt(KZ, einfahrt=int(time.time()) - 600)
    api.bezahlen(KZ)
    assert api.einfahrt(KZ).status_code == 200
    b = body(api.status(KZ))
    assert b["status"] == "offen" and b["bezahltUm"] == 0


# ---------------------------------------------------------------- Robustheit

def test_S25_viele_anfragen_nacheinander(api):
    """50 Statusanfragen direkt nacheinander
    Erwartet: alle 50 mit 200 und korrektem Inhalt beantwortet, keine Antwort langsamer als 2 s"""
    api.einfahrt(KZ)
    zeiten = []
    for _ in range(50):
        start = time.monotonic()
        r = api.anfrage("GET", "/api/status", params=api.params(kz=KZ), notieren=False)
        zeiten.append(time.monotonic() - start)
        assert r.status_code == 200 and r.json()["status"] == "offen"
    assert max(zeiten) < 2.0
    api.ist = f"50/50 mit 200 beantwortet, Antwortzeit Ø {sum(zeiten) / 50 * 1000:.0f} ms, max {max(zeiten) * 1000:.0f} ms"


def test_S26_gleichzeitige_anfragen(api):
    """4 Clients schicken gleichzeitig je 10 Statusanfragen
    Erwartet: alle 40 Anfragen werden mit 200 beantwortet (evtl. langsamer), keine geht verloren"""
    api.einfahrt(KZ)
    ergebnisse, fehler = [], []

    def client():
        s = requests.Session()
        for _ in range(10):
            try:
                r = s.get(api.url + "/api/status", params=api.params(kz=KZ), timeout=5)
                ergebnisse.append(r.status_code)
            except requests.RequestException as e:
                fehler.append(e.__class__.__name__)

    threads = [threading.Thread(target=client) for _ in range(4)]
    start = time.monotonic()
    for t in threads:
        t.start()
    for t in threads:
        t.join()
    dauer = time.monotonic() - start
    ok = ergebnisse.count(200)
    api.ist = f"{ok}/40 mit 200, {len(fehler)} ohne Antwort {sorted(set(fehler))}, Dauer {dauer:.1f} s"
    assert ok == 40, api.ist


def test_S27_anfrage_waehrend_bezahlung(api):
    """Statusanfragen laufen weiter, während an der Kasse bezahlt wird
    Erwartet: jede Antwort ist 200 mit "offen" oder "bezahlt", nach der Zahlung nur noch "bezahlt", am Ende "bezahlt\""""
    api.einfahrt(KZ, einfahrt=int(time.time()) - 600)
    verlauf, fehler = [], []
    stopp = threading.Event()

    def abfragen():
        s = requests.Session()
        while not stopp.is_set():
            try:
                r = s.get(api.url + "/api/status", params=api.params(kz=KZ), timeout=5)
                verlauf.append((r.status_code, r.json().get("status") if r.status_code == 200 else None))
            except (requests.RequestException, ValueError) as e:
                fehler.append(e.__class__.__name__)

    t = threading.Thread(target=abfragen)
    t.start()
    time.sleep(0.5)
    api.bezahlen(KZ)
    time.sleep(0.5)
    stopp.set()
    t.join()
    stati = [s for _, s in verlauf]
    api.ist = (f"{len(verlauf)} Antworten während der Zahlung: {stati.count('offen')}x offen, "
               f"{stati.count('bezahlt')}x bezahlt, {len(fehler)} Fehler")
    assert not fehler and all(code == 200 for code, _ in verlauf), api.ist
    assert set(stati) <= {"offen", "bezahlt"}
    # nach dem ersten «bezahlt» darf nie mehr «offen» kommen
    if "bezahlt" in stati:
        assert "offen" not in stati[stati.index("bezahlt"):], api.ist
    assert body(api.status(KZ))["status"] == "bezahlt"
