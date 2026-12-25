"""Black-Box-Tests der Kasse (Pico 1) über HTTP, A07-01 Server-Seite.

Jeder Test gehört zu einem Testfall S-xx im Dokument «Schnittstellen testen Parksystem»
(Kapitel 3). Der Docstring ist die Beschreibung im Dokument und im Testprotokoll:
erste Zeile = Titel, dann Bezug (Spezifikation / User Story), Vorbedingung, Testdaten, Erwartet.
Vor jedem Test setzt die Fixture api die Kasse mit POST /api/reset zurück (leere Kasse).

Start (Notebook im WLAN Parksystem-TEST, beide Picos laufen):
    py -m pytest --tester "Vorname Nachname"
"""
import threading
import time

import requests

from conftest import API_KEY, KassenApi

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
    """Einfahrt melden
    Bezug: 2.4 POST /api/einfahrt, US 1
    Vorbedingung: Kasse leer
    Testdaten: {"kennzeichen":"ZH 123456","einfahrt":<jetzt - 600>}
    Erwartet: 200, {"ok":true,"kennzeichen":"ZH 123456"}"""
    r = api.einfahrt(KZ)
    assert r.status_code == 200
    assert body(r) == {"ok": True, "kennzeichen": KZ}


def test_S02_status_eingefahren_nicht_bezahlt(api):
    """Status: eingefahren, aber nicht bezahlt
    Bezug: 2.4 GET /api/status, US 3
    Vorbedingung: ZH 123456 eingefahren
    Testdaten: kz=ZH 123456
    Erwartet: 200, status "offen", bezahlt false, bezahltUm 0, rappen 0"""
    api.einfahrt(KZ)
    r = api.status(KZ)
    assert r.status_code == 200
    assert body(r) == {"kennzeichen": KZ, "status": "offen", "bezahlt": False, "bezahltUm": 0, "rappen": 0}


def test_S03_status_bezahlt(api):
    """Status: bezahlt
    Bezug: 2.4 GET /api/status, US 2, US 3
    Vorbedingung: ZH 123456 vor 10 Min. eingefahren, an der Kassenseite bezahlt
    Testdaten: kz=ZH 123456
    Erwartet: 200, status "bezahlt", bezahlt true, bezahltUm > 0, rappen 150"""
    api.einfahrt(KZ, einfahrt=int(time.time()) - 600)
    betrag = api.bezahlen(KZ)
    b = body(api.status(KZ))
    assert b["status"] == "bezahlt" and b["bezahlt"] is True
    assert b["bezahltUm"] > 0
    assert b["rappen"] == betrag == 150


def test_S04_ausfahrt_melden(api):
    """Ausfahrt melden
    Bezug: 2.4 POST /api/ausfahrt, US 3
    Vorbedingung: ZH 123456 eingefahren
    Testdaten: {"kennzeichen":"ZH 123456"}
    Erwartet: 200 ok=true, danach Status 404 kennzeichen_unbekannt"""
    api.einfahrt(KZ)
    r = api.ausfahrt(KZ)
    assert r.status_code == 200 and body(r)["ok"] is True
    pruefe_fehler(api.status(KZ), 404, "kennzeichen_unbekannt")


def test_S05_reset(api):
    """Reset
    Bezug: 2.4 POST /api/reset, US 5
    Vorbedingung: ZH 123456 und GR 1 eingefahren
    Testdaten: Body {}
    Erwartet: 200 {"ok":true}, danach beide Kennzeichen 404"""
    api.einfahrt(KZ)
    api.einfahrt("GR 1")
    r = api.reset()
    assert r.status_code == 200 and body(r) == {"ok": True}
    assert api.status(KZ).status_code == 404
    assert api.status("GR 1").status_code == 404


def test_S06_schranke_oeffnen(api):
    """Ausfahrtsschranke öffnen
    Bezug: 2.4 POST /api/schranke, US 3
    Vorbedingung: Servo an Pico 1 angeschlossen
    Testdaten: Body {}
    Erwartet: 200 {"ok":true,"offen":true}; Servo öffnet und schliesst nach 5 s (von Auge, siehe Protokoll 5.4)"""
    r = api.schranke()
    assert r.status_code == 200
    assert body(r) == {"ok": True, "offen": True}


# ---------------------------------------------------------------- Negativtests

def test_S07_unbekanntes_kennzeichen(api):
    """Status für ein unbekanntes Kennzeichen
    Bezug: 2.3, 2.4 GET /api/status
    Vorbedingung: Kasse leer
    Testdaten: kz=ZH 999999
    Erwartet: 404, fehler "kennzeichen_unbekannt", kennzeichen "ZH 999999\""""
    b = pruefe_fehler(api.status("ZH 999999"), 404, "kennzeichen_unbekannt")
    assert b["kennzeichen"] == "ZH 999999"


def test_S08_parameter_kz_fehlt(api):
    """Status ohne Parameter kz
    Bezug: 2.3, 2.4 GET /api/status
    Vorbedingung: Kasse leer
    Testdaten: nur key, t, tz (kein kz)
    Erwartet: 400, fehler "parameter", feld "kz\""""
    pruefe_fehler(api.status(None), 400, "parameter", "kz")


def test_S09_parameter_kz_leer(api):
    """Status mit leerem kz bzw. nur Leerzeichen
    Bezug: 2.3, 2.4 GET /api/status
    Vorbedingung: Kasse leer
    Testdaten: kz= und kz=3 Leerzeichen
    Erwartet: beide 400, fehler "parameter", feld "kz\""""
    pruefe_fehler(api.status(""), 400, "parameter", "kz")
    pruefe_fehler(api.status("   "), 400, "parameter", "kz")


def test_S10_key_falsch_oder_fehlt(api):
    """Status und Einfahrt mit falschem bzw. ohne API-Key
    Bezug: 2.2, 2.3
    Vorbedingung: Kasse leer
    Testdaten: key=falsch, key fehlt, Einfahrt ZH 123456 mit key=falsch
    Erwartet: alle drei 403 fehler "key", Einfahrt wurde nicht gespeichert (danach 404)"""
    pruefe_fehler(api.status(KZ, key="falsch"), 403, "key")
    pruefe_fehler(api.status(KZ, key=None), 403, "key")
    pruefe_fehler(api.einfahrt(KZ, key="falsch"), 403, "key")
    assert api.status(KZ).status_code == 404


def test_S11_falsche_http_methode(api):
    """Falsche HTTP-Methode
    Bezug: 2.3
    Vorbedingung: Kasse leer
    Testdaten: POST /api/status, GET /api/einfahrt, DELETE /api/reset
    Erwartet: alle 405 fehler "methode", Header Allow: GET bzw. POST bzw. POST"""
    for methode, pfad, erlaubt in [("POST", "/api/status", "GET"), ("GET", "/api/einfahrt", "POST"),
                                   ("DELETE", "/api/reset", "POST")]:
        r = api.anfrage(methode, pfad, params=api.params(kz=KZ), json_body={} if methode == "POST" else None)
        pruefe_fehler(r, 405, "methode")
        assert r.headers.get("Allow") == erlaubt, f"{methode} {pfad}: Allow={r.headers.get('Allow')!r}"


def test_S12_unbekannte_url(api):
    """Unbekannte URL unter /api/
    Bezug: 2.3
    Vorbedingung: –
    Testdaten: GET /api/bezahlt?kz=ZH 123456
    Erwartet: 404, fehler "nicht_gefunden" als JSON"""
    pruefe_fehler(api.anfrage("GET", "/api/bezahlt", params=api.params(kz=KZ)), 404, "nicht_gefunden")


def test_S13_ungueltiges_json(api):
    """Einfahrt mit ungültigem JSON, ohne Body und als Formular
    Bezug: 2.2, 2.3
    Vorbedingung: Kasse leer
    Testdaten: '{"kennzeichen":"ZH 123456",' / kein Body / kennzeichen=ZH 123456&einfahrt=... (Formular)
    Erwartet: alle drei 400 fehler "json", nichts gespeichert"""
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
    Bezug: 2.2, 2.4 POST /api/einfahrt
    Vorbedingung: Kasse leer
    Testdaten: ohne kennzeichen / ohne einfahrt / einfahrt als Text / kennzeichen als Zahl / einfahrt als Kommazahl
    Erwartet: die ersten vier 400 fehler "parameter" mit feld; Kommazahl 400 fehler "json" (2.2: keine Kommazahlen)"""
    p = api.params()
    jetzt = int(time.time())
    faelle = [({"einfahrt": jetzt}, "parameter", "kennzeichen"),
              ({"kennzeichen": KZ}, "parameter", "einfahrt"),
              ({"kennzeichen": KZ, "einfahrt": str(jetzt)}, "parameter", "einfahrt"),
              ({"kennzeichen": 123456, "einfahrt": jetzt}, "parameter", "kennzeichen"),
              ({"kennzeichen": KZ, "einfahrt": jetzt + 0.5}, "json", None)]
    for daten, fehler, feld in faelle:
        pruefe_fehler(api.anfrage("POST", "/api/einfahrt", params=p, json_body=daten), 400, fehler, feld)
    assert api.status(KZ).status_code == 404


# ---------------------------------------------------------------- Grenzwerte

def test_S15_laenge_kennzeichen(api):
    """Länge des Kennzeichens in Zeichen (ein Umlaut = ein Zeichen)
    Bezug: 2.2 Kennzeichen, US 1
    Vorbedingung: Kasse leer
    Testdaten: "A1" (2), "ZH 1234567890123" (16), "ZH-ÄÖÜ 123456789" (16 Zeichen, 19 Bytes), "1" (1), "ZH 12345678901234" (17), "ZH-ÄÖÜ 1234567890" (17)
    Erwartet: 2 und 16 Zeichen 200 (auch mit Umlauten), 1 und 17 Zeichen 400 feld "kennzeichen\""""
    for gueltig in ["A1", "ZH 1234567890123", "ZH-ÄÖÜ 123456789"]:
        r = api.einfahrt(gueltig)
        assert r.status_code == 200, f"{gueltig!r} ({len(gueltig)} Zeichen): {r.status_code}"
    for ungueltig in ["1", "ZH 12345678901234", "ZH-ÄÖÜ 1234567890"]:
        pruefe_fehler(api.einfahrt(ungueltig), 400, "parameter", "kennzeichen")
    pruefe_fehler(api.status("ZH 12345678901234"), 400, "parameter", "kz")


def test_S16_sonderzeichen_und_umlaute(api):
    """Umlaute und Sonderzeichen im Kennzeichen
    Bezug: 2.2 Kennzeichen (nur A–Z, 0–9, Leerzeichen, Bindestrich, Ä, Ö, Ü)
    Vorbedingung: Kasse leer
    Testdaten: gültig "SG-ÄÖ 42"; ungültig "ZH<1>", "ZH_1", 'ZH"1', "ZH 1;DROP", "ZH 1€", "ZH 1😀", "ZH é1", "ZH ß1"
    Erwartet: SG-ÄÖ 42 200 und unverändert zurückgegeben; alle ungültigen 400 feld "kennzeichen\""""
    assert api.einfahrt("SG-ÄÖ 42").status_code == 200
    assert body(api.status("SG-ÄÖ 42"))["kennzeichen"] == "SG-ÄÖ 42"
    fehler = []
    for falsch in ["ZH<1>", "ZH_1", 'ZH"1', "ZH 1;DROP", "ZH 1€", "ZH 1😀", "ZH é1", "ZH ß1"]:
        r = api.einfahrt(falsch)
        if r.status_code != 400:
            fehler.append(f"{falsch!r} -> {r.status_code}")
        else:
            b = body(r)
            if b.get("fehler") != "parameter" or b.get("feld") != "kennzeichen":
                fehler.append(f"{falsch!r} -> 400 aber fehler={b.get('fehler')!r}, feld={b.get('feld')!r}")
    assert not fehler, "angenommen statt 400: " + ", ".join(fehler)


def test_S17_gross_kleinschreibung_und_leerzeichen(api):
    """Gross-/Kleinschreibung (auch Umlaute) und Leerzeichen
    Bezug: 2.2 Kennzeichen
    Vorbedingung: Kasse leer
    Testdaten: Einfahrt "  zh   123456 " und "sg-ü 1"; Status mit "ZH 123456", "zh 123456", " ZH  123456  ", "SG-Ü 1"
    Erwartet: gespeichert als "ZH 123456" und "SG-Ü 1", unter jeder Schreibweise gefunden (200)"""
    assert body(api.einfahrt("  zh   123456 "))["kennzeichen"] == KZ
    for schreibweise in [KZ, "zh 123456", " ZH  123456  "]:
        r = api.status(schreibweise)
        assert r.status_code == 200 and body(r)["kennzeichen"] == KZ
    r = api.einfahrt("sg-ü 1")
    assert r.status_code == 200 and body(r)["kennzeichen"] == "SG-Ü 1", f"sg-ü 1 gespeichert als {r.text}"
    r = api.status("SG-Ü 1")
    assert r.status_code == 200, f"SG-Ü 1 nicht gefunden: {r.status_code}"


def test_S18_karenzzeit_grenze(api):
    """Karenzzeit: 15:00 nach der Zahlung bezahlt, 15:01 abgelaufen
    Bezug: 2.4 GET /api/status, US 3 (Karenzzeit 15 Min.)
    Vorbedingung: ZH 123456 vor 10 Min. eingefahren und bezahlt
    Testdaten: Status mit t = bezahltUm + 900 und t = bezahltUm + 901
    Erwartet: +900 status "bezahlt", bezahlt true; +901 status "abgelaufen", bezahlt false"""
    api.einfahrt(KZ, einfahrt=int(time.time()) - 600)
    api.bezahlen(KZ)
    bezahlt_um = body(api.status(KZ))["bezahltUm"]
    b = body(api.status(KZ, t=bezahlt_um + 900))
    assert b["status"] == "bezahlt" and b["bezahlt"] is True
    b = body(api.status(KZ, t=bezahlt_um + 901))
    assert b["status"] == "abgelaufen" and b["bezahlt"] is False


def test_S19_einfahrtszeit_grenzen(api):
    """Grenzen der Einfahrtszeit (Unix-Zeit)
    Bezug: 2.4 POST /api/einfahrt (1700000000 bis 4294967295)
    Vorbedingung: Kasse leer
    Testdaten: 1700000000 (ZH 123456), 4294967295 (GR 1), 1699999999 / 0 / -1 / 4294967296 (BE 1)
    Erwartet: die zwei Grenzen 200 und gespeichert; die vier anderen 400 feld "einfahrt\""""
    assert api.einfahrt(KZ, einfahrt=1700000000).status_code == 200
    assert api.einfahrt("GR 1", einfahrt=4294967295).status_code == 200
    assert api.status(KZ).status_code == 200 and api.status("GR 1").status_code == 200
    for zeit in [1699999999, 0, -1, 4294967296]:
        pruefe_fehler(api.einfahrt("BE 1", einfahrt=zeit), 400, "parameter", "einfahrt")


def test_S20_grenze_body_laenge(api):
    """Grenze der Body-Länge: 512 Bytes erlaubt, 513 Bytes zu gross
    Bezug: 2.2 (Request-Body höchstens 512 Bytes), 2.3
    Vorbedingung: Kasse leer
    Testdaten: gültige Einfahrt, mit Leerzeichen auf genau 512 bzw. 513 Bytes aufgefüllt; Kennzeichen mit 1000 Zeichen
    Erwartet: 512 Bytes 200; 513 Bytes und 1000 Zeichen 413 fehler "zu_gross"; Kasse antwortet danach normal"""
    roh = '{"kennzeichen":"ZH 123456","einfahrt":%d' % (int(time.time()) - 600)
    p = api.params()
    k = {"Content-Type": "application/json"}
    r512 = api.anfrage("POST", "/api/einfahrt", params=p, daten=(roh + " " * (511 - len(roh)) + "}").encode(), headers=k)
    r513 = api.anfrage("POST", "/api/einfahrt", params=p, daten=(roh + " " * (512 - len(roh)) + "}").encode(), headers=k)
    assert r512.status_code == 200, f"512 Bytes: {r512.status_code}"
    pruefe_fehler(r513, 413, "zu_gross")
    pruefe_fehler(api.einfahrt("A" * 1000), 413, "zu_gross")
    assert api.status(KZ).status_code == 200


# ---------------------------------------------------------------- Format

def test_S21_content_type_bei_allen_antworten(api):
    """Content-Type bei Erfolg und bei Fehlern
    Bezug: 2.2
    Vorbedingung: ZH 123456 eingefahren
    Testdaten: Antworten 200, 404, 400, 403, 405 (PUT), 404 (unbekannte URL), 200 (schranke)
    Erwartet: jede Antwort Content-Type "application/json; charset=utf-8" und gültiges JSON"""
    api.einfahrt(KZ)
    antworten = [api.status(KZ), api.status("ZH 999999"), api.status(None), api.status(KZ, key="x"),
                 api.anfrage("PUT", "/api/status", params=api.params()), api.anfrage("GET", "/api/x"),
                 api.schranke()]
    for r in antworten:
        body(r)


def test_S22_felder_und_datentypen(api):
    """Alle Felder vorhanden, Datentypen stimmen
    Bezug: 2.4 GET /api/status
    Vorbedingung: ZH 123456 vor 10 Min. eingefahren; Status vor und nach der Zahlung
    Testdaten: kz=ZH 123456
    Erwartet: genau kennzeichen, status (Text), bezahlt (true/false, nicht "true"), bezahltUm, rappen (ganze Zahlen)"""
    api.einfahrt(KZ, einfahrt=int(time.time()) - 600)
    for schritt in ("offen", "bezahlt"):
        if schritt == "bezahlt":
            api.bezahlen(KZ)
        b = body(api.status(KZ))
        assert set(b) == {"kennzeichen", "status", "bezahlt", "bezahltUm", "rappen"}
        assert type(b["kennzeichen"]) is str and type(b["status"]) is str
        assert type(b["bezahlt"]) is bool
        assert type(b["bezahltUm"]) is int and type(b["rappen"]) is int


def test_S23_alle_fehlerarten_einheitlich(api):
    """Aufbau aller Fehlerarten aus 2.3
    Bezug: 2.3
    Vorbedingung: Kasse leer
    Testdaten: je eine Anfrage für kennzeichen_unbekannt, parameter, key, methode, nicht_gefunden, json, zu_gross
    Erwartet: alle 7 Fehlerarten mit richtigem Statuscode, Feldern fehler und meldung (Text), feld bei parameter"""
    faelle = [(api.status("ZH 999999"), 404, "kennzeichen_unbekannt"),
              (api.status(None), 400, "parameter"),
              (api.status(KZ, key="x"), 403, "key"),
              (api.anfrage("POST", "/api/status", params=api.params(), json_body={}), 405, "methode"),
              (api.anfrage("GET", "/api/x", params=api.params()), 404, "nicht_gefunden"),
              (api.anfrage("POST", "/api/einfahrt", params=api.params(), daten="{x",
                           headers={"Content-Type": "application/json"}), 400, "json"),
              (api.einfahrt("A" * 600), 413, "zu_gross")]
    for r, code, fehler in faelle:
        b = pruefe_fehler(r, code, fehler)
        if fehler == "parameter":
            assert type(b.get("feld")) is str


def test_S24_erneute_einfahrt_ueberschreibt(api):
    """Neue Einfahrt (gleiches Kennzeichen, andere Einfahrtszeit) nach der Zahlung
    Bezug: 2.4 POST /api/einfahrt (bekanntes Kennzeichen mit anderer Einfahrtszeit = neuer Parkvorgang)
    Vorbedingung: ZH 123456 vor 10 Min. eingefahren und bezahlt (CHF 1.50)
    Testdaten: Einfahrt ZH 123456 mit Einfahrtszeit vor 50 Min.
    Erwartet: 200; status "offen", Zahlung gelöscht (bezahltUm 0, rappen 0), Kassenseite verlangt CHF 6.00 (neue Einfahrtszeit = neuer Parkvorgang)"""
    api.einfahrt(KZ, einfahrt=int(time.time()) - 600)
    api.bezahlen(KZ)
    assert api.einfahrt(KZ, einfahrt=int(time.time()) - 3000).status_code == 200
    b = body(api.status(KZ))
    assert b["status"] == "offen" and b["bezahltUm"] == 0 and b["rappen"] == 0
    assert api.betrag(KZ) == 600


def test_S25_ausfahrt_fehlerfaelle(api):
    """Ausfahrt melden: Fehlerfälle
    Bezug: 2.3, 2.4 POST /api/ausfahrt
    Vorbedingung: ZH 123456 eingefahren
    Testdaten: unbekanntes ZH 999999; Body ohne kennzeichen; ZH 123456 mit key=falsch
    Erwartet: 404 kennzeichen_unbekannt; 400 parameter feld "kennzeichen"; 403 key; ZH 123456 ist danach noch da"""
    api.einfahrt(KZ)
    pruefe_fehler(api.ausfahrt("ZH 999999"), 404, "kennzeichen_unbekannt")
    pruefe_fehler(api.anfrage("POST", "/api/ausfahrt", params=api.params(), json_body={}), 400, "parameter",
                  "kennzeichen")
    pruefe_fehler(api.ausfahrt(KZ, key="falsch"), 403, "key")
    assert api.status(KZ).status_code == 200


def test_S26_reset_und_schranke_ohne_key(api):
    """Reset und Schranke ohne bzw. mit falschem Key
    Bezug: 2.2, 2.3, 2.4 POST /api/reset und /api/schranke, US 5
    Vorbedingung: ZH 123456 eingefahren
    Testdaten: POST /api/reset und /api/schranke je ohne key und mit key=falsch
    Erwartet: alle vier 403 key; ZH 123456 nicht gelöscht; Servo bewegt sich nicht"""
    api.einfahrt(KZ)
    for pfad in ("/api/reset", "/api/schranke"):
        for key in (None, "falsch"):
            pruefe_fehler(api.anfrage("POST", pfad, params=api.params(key=key), json_body={}), 403, "key")
    assert api.status(KZ).status_code == 200


def test_S27_hello_an_pico2(api, pico2_url):
    """Pico 1 meldet sich bei Pico 2
    Bezug: 2.5 GET /api/hello
    Vorbedingung: Pico 2 läuft (192.168.42.1), Uhr von Pico 2 gestellt. Nebenwirkung: Pico 2 hält danach das Notebook bis zum nächsten hello von Pico 1 (höchstens 5 s) für die Kasse
    Testdaten: GET mit richtigem key; GET mit key=falsch; POST mit richtigem key
    Erwartet: 200 mit ok true, uhrGueltig (true/false), t und tz (ganze Zahlen); 403 key; 405 methode (Allow: GET)"""
    pico2 = KassenApi(pico2_url)
    try:
        r = pico2.anfrage("GET", "/api/hello", params=pico2.params(ok="1"))
        b = body(r)
        assert r.status_code == 200 and b["ok"] is True and type(b["uhrGueltig"]) is bool
        assert type(b["t"]) is int and type(b["tz"]) is int
        pruefe_fehler(pico2.anfrage("GET", "/api/hello", params=pico2.params(key="falsch", ok="1")), 403, "key")
        r = pico2.anfrage("POST", "/api/hello", params=pico2.params(ok="1"), json_body={})
        pruefe_fehler(r, 405, "methode")
        assert r.headers.get("Allow") == "GET"
    finally:
        api.log += pico2.log
        api.roh += pico2.roh


def test_S28_ungueltige_uhrzeit_wird_ignoriert(api):
    """Ungültige Uhrzeit t/tz wird ignoriert
    Bezug: 2.2 (t ab 1700000000, tz -840 bis 840)
    Vorbedingung: ZH 123456 bezahlt (Uhr der Kasse = Zeit des Notebooks)
    Testdaten: Status mit t="abc"; t=1600000000; t=bezahltUm+901 mit tz=9999
    Erwartet: alle drei 200 status "bezahlt" (Uhr der Kasse unverändert); mit gültigem t=bezahltUm+901 "abgelaufen\""""
    api.einfahrt(KZ, einfahrt=int(time.time()) - 600)
    api.bezahlen(KZ)
    bezahlt_um = body(api.status(KZ))["bezahltUm"]
    for t, tz in [("abc", "60"), ("1600000000", "60"), (str(bezahlt_um + 901), "9999")]:
        params = api.params(kz=KZ)
        params["t"], params["tz"] = t, tz
        b = body(api.anfrage("GET", "/api/status", params=params))
        assert b["status"] == "bezahlt", f"t={t} tz={tz}: {b['status']}"
    assert body(api.status(KZ, t=bezahlt_um + 901))["status"] == "abgelaufen"


def test_S29_hoechstens_30_parkvorgaenge(api):
    """Höchstens 30 Parkvorgänge in der Kasse
    Bezug: 2.4 POST /api/einfahrt (bei mehr als 30 fällt der älteste weg)
    Vorbedingung: Kasse leer
    Testdaten: Einfahrten ZH 1 bis ZH 31
    Erwartet: alle 31 Einfahrten 200; danach ZH 1 404, ZH 2 und ZH 31 200"""
    codes = [api.einfahrt(f"ZH {i}").status_code for i in range(1, 32)]
    assert codes == [200] * 31
    assert api.status("ZH 1").status_code == 404
    assert api.status("ZH 2").status_code == 200 and api.status("ZH 31").status_code == 200
    api.ist = "31 × POST /api/einfahrt → 200\n" + "\n".join(api.log[-3:])


# ---------------------------------------------------------------- Robustheit

def test_S30_viele_anfragen_nacheinander(api):
    """50 Statusanfragen direkt nacheinander
    Bezug: 2.4 GET /api/status, US 3 (Antwort bei der Ausfahrt ohne Wartezeit)
    Vorbedingung: ZH 123456 eingefahren
    Testdaten: 50 × kz=ZH 123456
    Erwartet: alle 50 mit 200 und status "offen", keine Antwort langsamer als 2 s (Timeout von Pico 2)"""
    api.einfahrt(KZ)
    zeiten = []
    for _ in range(50):
        start = time.monotonic()
        r = api.anfrage("GET", "/api/status", params=api.params(kz=KZ), notieren=False)
        zeiten.append(time.monotonic() - start)
        assert r.status_code == 200 and r.json()["status"] == "offen"
    assert max(zeiten) < 2.0
    api.ist = f"50/50 mit 200 beantwortet, Antwortzeit Ø {sum(zeiten) / 50 * 1000:.0f} ms, max {max(zeiten) * 1000:.0f} ms"


def test_S31_gleichzeitige_anfragen(api):
    """4 Clients schicken gleichzeitig je 10 Statusanfragen
    Bezug: 2.4 GET /api/status, US 3
    Vorbedingung: ZH 123456 eingefahren
    Testdaten: 4 Threads × 10 × kz=ZH 123456
    Erwartet: alle 40 Anfragen mit 200 beantwortet, keine langsamer als 2 s (Timeout von Pico 2), keine geht verloren"""
    api.einfahrt(KZ)
    ergebnisse, fehler = [], []

    zeiten = []

    def client():
        s = requests.Session()
        for _ in range(10):
            try:
                start = time.monotonic()
                r = s.get(api.url + "/api/status", params=api.params(kz=KZ), timeout=5)
                zeiten.append(time.monotonic() - start)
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
    ohne = f"{len(fehler)} ohne Antwort ({', '.join(sorted(set(fehler)))})" if fehler else "alle beantwortet"
    langsamste = max(zeiten) if zeiten else 0
    api.ist = f"{ok}/40 mit 200, {ohne}, langsamste Antwort {langsamste * 1000:.0f} ms, Dauer gesamt {dauer:.1f} s"
    assert ok == 40, api.ist
    assert langsamste < 2.0, api.ist


def test_S32_anfrage_waehrend_bezahlung(api):
    """Statusanfragen laufen weiter, während an der Kasse bezahlt wird
    Bezug: 2.4 GET /api/status, US 2, US 3
    Vorbedingung: ZH 123456 vor 10 Min. eingefahren
    Testdaten: Thread fragt laufend kz=ZH 123456 ab, gleichzeitig Zahlung über die Kassenseite
    Erwartet: jede Antwort 200 mit "offen" oder "bezahlt", nach dem ersten "bezahlt" nie mehr "offen", am Ende "bezahlt\""""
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
    api.ist = (f"{len(verlauf)} Antworten während der Zahlung: {stati.count('offen')}× offen, "
               f"danach {stati.count('bezahlt')}× bezahlt, {len(fehler)} Fehler")
    assert not fehler and all(code == 200 for code, _ in verlauf), api.ist
    assert set(stati) <= {"offen", "bezahlt"}
    if "bezahlt" in stati:
        assert "offen" not in stati[stati.index("bezahlt"):], api.ist
    assert body(api.status(KZ))["status"] == "bezahlt"


# ---------------------------------------------------------------- Ergänzung (Gegenlesen 2. Fassung)

def test_S33_ausfahrt_methode_json_groesse(api):
    """Ausfahrt melden: falsche Methode, ungültiges JSON, zu grosser Body
    Bezug: 2.2, 2.3, 2.4 POST /api/ausfahrt
    Vorbedingung: ZH 123456 eingefahren
    Testdaten: GET /api/ausfahrt; Body '{"kennzeichen":"ZH 123456"' (ohne Klammer zu); Body mit 600 Bytes
    Erwartet: 405 methode mit Allow: POST; 400 json; 413 zu_gross; ZH 123456 ist danach noch da"""
    api.einfahrt(KZ)
    r = api.anfrage("GET", "/api/ausfahrt", params=api.params(kz=KZ))
    pruefe_fehler(r, 405, "methode")
    assert r.headers.get("Allow") == "POST", f"Allow={r.headers.get('Allow')!r}"
    k = {"Content-Type": "application/json"}
    pruefe_fehler(api.anfrage("POST", "/api/ausfahrt", params=api.params(), daten='{"kennzeichen":"ZH 123456"',
                              headers=k), 400, "json")
    gross = '{"kennzeichen":"ZH 123456"' + " " * 573 + "}"
    pruefe_fehler(api.anfrage("POST", "/api/ausfahrt", params=api.params(), daten=gross.encode(), headers=k),
                  413, "zu_gross")
    assert api.status(KZ).status_code == 200


def test_S34_schranke_falsche_methode(api):
    """Ausfahrtsschranke mit falscher Methode
    Bezug: 2.3, 2.4 POST /api/schranke
    Vorbedingung: Servo an Pico 1 angeschlossen
    Testdaten: GET /api/schranke und DELETE /api/schranke (mit richtigem key)
    Erwartet: beide 405 methode mit Allow: POST; Servo bewegt sich nicht (von Auge, siehe Protokoll 5.4)"""
    for methode in ("GET", "DELETE"):
        r = api.anfrage(methode, "/api/schranke", params=api.params())
        pruefe_fehler(r, 405, "methode")
        assert r.headers.get("Allow") == "POST", f"{methode}: Allow={r.headers.get('Allow')!r}"


def test_S35_gleiche_einfahrt_nach_zahlung(api):
    """Dieselbe Einfahrt (gleiches Kennzeichen, gleiche Einfahrtszeit) nach der Zahlung noch einmal
    Bezug: 2.4 POST /api/einfahrt, US 1, US 2 (F-006)
    Vorbedingung: ZH 123456 vor 10 Min. eingefahren und bezahlt (CHF 1.50)
    Testdaten: Einfahrt ZH 123456 mit derselben Einfahrtszeit wie beim ersten Mal (Nachlieferung von Pico 2)
    Erwartet: 200; Zahlung bleibt: status "bezahlt", rappen 150"""
    einfahrt = int(time.time()) - 600
    api.einfahrt(KZ, einfahrt=einfahrt)
    api.bezahlen(KZ)
    assert api.einfahrt(KZ, einfahrt=einfahrt).status_code == 200
    b = body(api.status(KZ))
    assert b["status"] == "bezahlt" and b["rappen"] == 150, f"status={b['status']}, rappen={b['rappen']}"
