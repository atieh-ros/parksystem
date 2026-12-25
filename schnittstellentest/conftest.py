"""Gemeinsame Hilfen für die Black-Box-Tests der Kasse (A07-01, Server-Seite).

- Option --url     Adresse der Kasse (Standard http://192.168.42.2, feste IP von Pico 1)
- Option --tester  Name für das Testprotokoll
- Fixture api      schickt die Anfragen und merkt sich jede Anfrage mit Antwort (für das Protokoll)
- vor jedem Test   POST /api/reset, damit jeder Test vom gleichen Zustand startet (leere Kasse)
- nach dem Lauf    Testprotokoll als CSV und Markdown im Ordner ergebnisse/
"""
import csv
import datetime
import re
import time
from pathlib import Path

import pytest
import requests

API_KEY = "m450-parksystem"
TIMEOUT_S = 5

_ergebnisse = []
_info = {}


def pytest_addoption(parser):
    parser.addoption("--url", default="http://192.168.42.2", help="Adresse der Kasse (Pico 1)")
    parser.addoption("--tester", default="", help="Name der testenden Person für das Protokoll")


def zeitzone_minuten():
    offset = datetime.datetime.now().astimezone().utcoffset()
    return int(offset.total_seconds() // 60)


class KassenApi:
    """Kleiner HTTP-Client für die Kasse. Jede Anfrage wird für das Testprotokoll notiert."""

    def __init__(self, url):
        self.url = url.rstrip("/")
        self.log = []
        self.ist = None  # vom Test gesetzt, wenn das Ergebnis nicht eine einzelne Antwort ist

    # Parameter, die Pico 2 bei jeder Anfrage mitschickt: key, t, tz (Spezifikation 2.2)
    def params(self, key=API_KEY, t=None, **weitere):
        p = {}
        if key is not None:
            p["key"] = key
        p["t"] = str(int(time.time()) if t is None else t)
        p["tz"] = str(zeitzone_minuten())
        p.update(weitere)
        return p

    def anfrage(self, methode, pfad, params=None, json_body=None, daten=None, headers=None, notieren=True):
        r = requests.request(methode, self.url + pfad, params=params, json=json_body, data=daten,
                             headers=headers, timeout=TIMEOUT_S, allow_redirects=False)
        if notieren:
            anzeige = pfad
            if params and "kz" in params:
                anzeige += f"?kz={params['kz']}"
            body = r.text.strip().replace("\n", " ")
            if len(body) > 110:
                body = body[:107] + "..."
            self.log.append(f"{methode} {anzeige} -> {r.status_code} {body}")
        return r

    # --- Endpunkte laut Spezifikation ---
    def status(self, kz, **kw):
        params = self.params(**{k: v for k, v in kw.items() if k in ("key", "t")})
        if kz is not None:
            params["kz"] = kz
        return self.anfrage("GET", "/api/status", params=params)

    def einfahrt(self, kz, einfahrt=None, **kw):
        body = {"kennzeichen": kz, "einfahrt": int(time.time()) - 600 if einfahrt is None else einfahrt}
        return self.anfrage("POST", "/api/einfahrt", params=self.params(**kw), json_body=body)

    def ausfahrt(self, kz, **kw):
        return self.anfrage("POST", "/api/ausfahrt", params=self.params(**kw), json_body={"kennzeichen": kz})

    def reset(self, notieren=True):
        return self.anfrage("POST", "/api/reset", params=self.params(), json_body={}, notieren=notieren)

    def schranke(self):
        return self.anfrage("POST", "/api/schranke", params=self.params(), json_body={})

    # --- Bezahlen wie ein Gast über die Weboberfläche der Kasse (Black Box, kein Hintertürchen) ---
    def bezahlen(self, kz, zahlart="Karte (simuliert)"):
        self.status(kz)  # stellt die Uhr der Kasse auf die Zeit des Notebooks
        seite = requests.get(self.url + "/betrag", params={"kz": kz}, timeout=TIMEOUT_S)
        treffer = re.search(r"name='betrag' value='(\d+)'", seite.text)
        assert treffer, "Betrag auf der Kassenseite nicht gefunden"
        r = requests.post(self.url + "/bezahlen", data={"kz": kz, "betrag": treffer.group(1), "zahlart": zahlart},
                          timeout=TIMEOUT_S, allow_redirects=False)
        self.log.append(f"Zahlung über Weboberfläche {kz}: CHF {int(treffer.group(1)) / 100:.2f} -> {r.status_code}")
        assert r.status_code == 303 and "/bezahlt" in r.headers.get("Location", ""), "Zahlung nicht bestätigt"
        return int(treffer.group(1))


@pytest.fixture(scope="session")
def kassen_url(request):
    url = request.config.getoption("--url")
    try:
        seite = requests.get(url + "/", timeout=TIMEOUT_S)
    except requests.RequestException as e:
        pytest.exit(f"Kasse unter {url} nicht erreichbar ({e.__class__.__name__}). "
                    "Ist das Notebook im WLAN Parksystem-TEST und laufen beide Picos?", returncode=3)
    version = re.search(r"Firmware ([0-9.]+)", seite.text)
    _info["firmware"] = version.group(1) if version else "unbekannt"
    return url


@pytest.fixture
def api(kassen_url):
    k = KassenApi(kassen_url)
    r = k.reset(notieren=False)  # bekannter Startzustand: keine Parkvorgänge
    assert r.status_code == 200, f"Reset vor dem Test fehlgeschlagen: {r.status_code} {r.text}"
    yield k
    k.anfrage("GET", "/api/status", params=k.params(kz="ZH 1"), notieren=False)  # Uhr wieder auf jetzt


def _beschreibung(item):
    doc = (item.function.__doc__ or "").strip().splitlines()
    titel = doc[0].strip() if doc else item.name
    erwartet = " ".join(z.strip() for z in doc[1:] if z.strip()).replace("Erwartet:", "").strip()
    return titel, erwartet


@pytest.hookimpl(hookwrapper=True)
def pytest_runtest_makereport(item, call):
    ausgang = yield
    bericht = ausgang.get_result()
    if bericht.when != "call" and not (bericht.when == "setup" and bericht.failed):
        return
    titel, erwartet = _beschreibung(item)
    tid = re.search(r"test_(S\d+)", item.name)
    k = item.funcargs.get("api")
    if bericht.passed:
        ist = (k.ist if k and k.ist else " | ".join(k.log[-3:]) if k else "") or "wie erwartet"
        status = "bestanden"
    else:
        meldung = str(call.excinfo.value).strip().splitlines()[0] if call.excinfo else "Fehler"
        ist = meldung[:200]
        if k and k.log:
            ist += " | letzte Antwort: " + k.log[-1]
        status = "nicht bestanden"
    _ergebnisse.append({
        "ID": tid.group(1).replace("S", "S-") if tid else item.name,
        "Testfall": titel,
        "Erwartet": erwartet,
        "Tatsächlich": ist,
        "Status": status,
        "Dauer (s)": f"{bericht.duration:.2f}",
    })


def pytest_sessionfinish(session, exitstatus):
    if not _ergebnisse:
        return
    ordner = Path(__file__).parent / "ergebnisse"
    ordner.mkdir(exist_ok=True)
    jetzt = datetime.datetime.now()
    name = jetzt.strftime("testprotokoll_server_%Y-%m-%d_%H%M")
    felder = list(_ergebnisse[0].keys())
    with open(ordner / f"{name}.csv", "w", newline="", encoding="utf-8-sig") as f:
        w = csv.DictWriter(f, fieldnames=felder, delimiter=";")
        w.writeheader()
        w.writerows(_ergebnisse)
    bestanden = sum(1 for e in _ergebnisse if e["Status"] == "bestanden")
    tester = session.config.getoption("--tester") or "(nicht angegeben)"
    with open(ordner / f"{name}.md", "w", encoding="utf-8") as f:
        f.write("# Testprotokoll Schnittstellentests Server-Seite (Kasse)\n\n")
        f.write(f"- Datum: {jetzt:%d.%m.%Y %H:%M}\n- Getestete Firmware Pico 1: {_info.get('firmware', '?')}\n")
        f.write(f"- Kasse: {session.config.getoption('--url')}\n- Tester: {tester}\n")
        f.write(f"- Ergebnis: {bestanden} von {len(_ergebnisse)} bestanden\n\n")
        f.write("| " + " | ".join(felder) + " |\n|" + "---|" * len(felder) + "\n")
        for e in _ergebnisse:
            f.write("| " + " | ".join(str(e[k]).replace("|", "/") for k in felder) + " |\n")
    print(f"\nTestprotokoll gespeichert: {ordner / name}.md  ({bestanden}/{len(_ergebnisse)} bestanden)")
