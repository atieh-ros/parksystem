"""Gemeinsame Hilfen für die Black-Box-Tests der Kasse (A07-01, Server-Seite).

- Option --url     Adresse der Kasse (Standard http://192.168.42.2, feste IP von Pico 1)
- Option --pico2   Adresse von Pico 2 (Standard http://192.168.42.1, nur für /api/hello)
- Option --tester  Name für das Testprotokoll
- Fixture api      schickt die Anfragen und merkt sich jede Anfrage mit Antwort (für das Protokoll)
- vor jedem Test   POST /api/reset, damit jeder Test vom gleichen Zustand startet (leere Kasse)
- nach dem Lauf    Testprotokoll als CSV und Markdown im Ordner ergebnisse/, dazu alle Anfragen
                   und Antworten vollständig in ..._rohdaten.txt
"""
import csv
import datetime
import re
import subprocess
import time
from pathlib import Path

import pytest
import requests

API_KEY = "m450-parksystem"
TIMEOUT_S = 5

_ergebnisse = []
_roh = []
_info = {}


def pytest_addoption(parser):
    parser.addoption("--url", default="http://192.168.42.2", help="Adresse der Kasse (Pico 1)")
    parser.addoption("--pico2", default="http://192.168.42.1", help="Adresse von Pico 2 (Schranken)")
    parser.addoption("--tester", default="", help="Name der testenden Person für das Protokoll")


def zeitzone_minuten():
    offset = datetime.datetime.now().astimezone().utcoffset()
    return int(offset.total_seconds() // 60)


def wert_text(felder, formular=False):
    """Body für das Protokoll, mit sichtbarem Datentyp: Text in Anführungszeichen, Zahlen ohne."""
    teile = []
    for k, v in felder.items():
        if isinstance(v, str):
            t = v if len(v) <= 20 else v[:20] + f"… ({len(v)} Zeichen)"
            teile.append(t if k == "kennzeichen" and not formular else f'{k}="{t}"')
        elif isinstance(v, float):
            teile.append(f"{k}={v} (Kommazahl)")
        else:
            teile.append(f"{k}={v} (Zahl)" if k == "kennzeichen" else f"{k}={v}")
    return ("Formular: " if formular else "") + ", ".join(teile)


class KassenApi:
    """Kleiner HTTP-Client für die Kasse. Jede Anfrage wird für das Testprotokoll notiert."""

    def __init__(self, url):
        self.url = url.rstrip("/")
        self.log = []   # kurz, für das Protokoll
        self.roh = []   # vollständig, für ..._rohdaten.txt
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
            self.notieren(methode, pfad, params, json_body if json_body is not None else daten, r,
                          formular=json_body is None and isinstance(daten, dict))
        return r

    def notieren(self, methode, pfad, params, gesendet, r, formular=False):
        anzeige = pfad
        if params and "kz" in params:
            anzeige += f"?kz={params['kz']}"
        if params and "t" in params:
            try:
                abweichung = abs(int(params["t"]) - int(time.time()))
            except ValueError:
                abweichung = None
            if abweichung is None or abweichung > 5 or params.get("tz") != str(zeitzone_minuten()):
                anzeige += f" (t={params['t']}, tz={params.get('tz')})"
        if params and params.get("key") != API_KEY:
            anzeige += " (key " + ("fehlt" if "key" not in params else f"={params['key']!r}") + ")"
        kurz = ""
        try:
            b = r.json()
            for feld in ("fehler", "status"):
                if feld in b:
                    kurz = f" {feld}={b[feld]}"
                    break
            else:
                if b.get("ok") is True:
                    kurz = " ok=true"
        except ValueError:
            kurz = " (kein JSON)"
        eingabe = ""
        if isinstance(gesendet, dict) and gesendet:
            eingabe = " [" + wert_text(gesendet, formular) + "]"
        elif methode == "POST" and not gesendet:
            eingabe = " [kein Body]"
        elif isinstance(gesendet, (bytes, str)) and gesendet:
            eingabe = f" [Body {len(gesendet)} Bytes]" if len(gesendet) > 60 else f" [Body {gesendet!r}]"
        self.log.append(f"{methode} {anzeige}{eingabe} → {r.status_code}{kurz}")
        gesendet_text = "" if gesendet is None else str(gesendet)
        if len(gesendet_text) > 300:
            gesendet_text = gesendet_text[:300] + f"... ({len(gesendet_text)} Zeichen)"
        self.roh.append(f"> {methode} {r.request.url}\n> Body: {gesendet_text}\n< {r.status_code} "
                        f"Content-Type: {r.headers.get('Content-Type')} Allow: {r.headers.get('Allow')}\n< {r.text.strip()}")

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
    def betrag(self, kz):
        """Offener Betrag in Rappen, wie ihn die Kassenseite anzeigt (Black Box)."""
        self.status(kz)
        seite = requests.get(self.url + "/betrag", params={"kz": kz}, timeout=TIMEOUT_S)
        treffer = re.search(r"name='betrag' value='(\d+)'", seite.text)
        assert treffer, "Betrag auf der Kassenseite nicht gefunden"
        self.log.append(f"Kassenseite {kz}: zu bezahlen CHF {int(treffer.group(1)) / 100:.2f}")
        return int(treffer.group(1))

    def bezahlen(self, kz, zahlart="Karte (simuliert)"):
        self.status(kz)  # stellt die Uhr der Kasse auf die Zeit des Notebooks
        seite = requests.get(self.url + "/betrag", params={"kz": kz}, timeout=TIMEOUT_S)
        treffer = re.search(r"name='betrag' value='(\d+)'", seite.text)
        assert treffer, "Betrag auf der Kassenseite nicht gefunden"
        r = requests.post(self.url + "/bezahlen", data={"kz": kz, "betrag": treffer.group(1), "zahlart": zahlart},
                          timeout=TIMEOUT_S, allow_redirects=False)
        self.log.append(f"Zahlung über Weboberfläche {kz}: CHF {int(treffer.group(1)) / 100:.2f} → {r.status_code}")
        self.roh.append(f"> POST {self.url}/bezahlen kz={kz} betrag={treffer.group(1)}\n< {r.status_code} Location: {r.headers.get('Location')}")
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


@pytest.fixture(scope="session")
def pico2_url(request):
    url = request.config.getoption("--pico2")
    try:
        seite = requests.get(url + "/", timeout=TIMEOUT_S)
        version = re.search(r"Firmware ([0-9.]+)", seite.text)
        _info["firmware2"] = version.group(1) if version else "unbekannt"
    except requests.RequestException:
        _info["firmware2"] = "nicht erreichbar"
    return url


@pytest.fixture
def api(kassen_url):
    k = KassenApi(kassen_url)
    r = k.reset(notieren=False)  # bekannter Startzustand: keine Parkvorgänge
    assert r.status_code == 200, f"Reset vor dem Test fehlgeschlagen: {r.status_code} {r.text}"
    yield k
    k.anfrage("GET", "/api/status", params=k.params(kz="ZH 1"), notieren=False)  # Uhr wieder auf jetzt


FELDER = ("Bezug", "Vorbedingung", "Testdaten", "Erwartet")


def beschreibung(doc, name=""):
    """Titel und Felder aus dem Docstring eines Tests (auch für das Dokument verwendet)."""
    zeilen = [z.strip() for z in (doc or "").strip().splitlines()]
    info = {"Testfall": zeilen[0] if zeilen else name}
    aktuell = None
    for z in zeilen[1:]:
        if not z:
            continue
        for f in FELDER:
            if z.startswith(f + ":"):
                aktuell = f
                info[f] = z[len(f) + 1:].strip()
                break
        else:
            if aktuell:
                info[aktuell] += " " + z
    return info


@pytest.hookimpl(hookwrapper=True)
def pytest_runtest_makereport(item, call):
    ausgang = yield
    bericht = ausgang.get_result()
    if bericht.when != "call" and not (bericht.when == "setup" and bericht.failed):
        return
    info = beschreibung(item.function.__doc__, item.name)
    tid = re.search(r"test_(S\d+)", item.name)
    k = item.funcargs.get("api")
    log = k.log if k else []
    if bericht.passed:
        ist = k.ist if k and k.ist else "\n".join(log) or "wie erwartet"
        status = "bestanden"
    else:
        meldung = str(call.excinfo.value).strip().splitlines()[0] if call.excinfo else "Fehler"
        ist = "FEHLER: " + meldung[:200] + ("\n" + "\n".join(log) if log else "")
        status = "nicht bestanden"
    _ergebnisse.append({
        "ID": tid.group(1).replace("S", "S-") if tid else item.name,
        "Testfall": info["Testfall"],
        "Erwartet": info.get("Erwartet", ""),
        "Tatsächlich": ist,
        "Status": status,
        "Dauer (s)": f"{bericht.duration:.2f}",
    })
    _roh.append((tid.group(1) if tid else item.name, status, k.roh if k else []))


def _git_stand():
    try:
        r = subprocess.run(["git", "rev-parse", "--short", "HEAD"], capture_output=True, text=True,
                           cwd=Path(__file__).parent, timeout=5)
        stand = r.stdout.strip()
        r = subprocess.run(["git", "status", "--porcelain", "--untracked-files=no"], capture_output=True,
                           text=True, cwd=Path(__file__).parent, timeout=5)
        return stand + (" (mit lokalen Änderungen)" if r.stdout.strip() else "") if stand else "unbekannt"
    except (OSError, subprocess.SubprocessError):
        return "unbekannt"


def pytest_sessionfinish(session, exitstatus):
    if not _ergebnisse:
        return
    ordner = Path(__file__).parent / "ergebnisse"
    ordner.mkdir(exist_ok=True)
    jetzt = datetime.datetime.now()
    name = jetzt.strftime("testprotokoll_server_%Y-%m-%d_%H%M%S")
    felder = list(_ergebnisse[0].keys())
    with open(ordner / f"{name}.csv", "w", newline="", encoding="utf-8-sig") as f:
        w = csv.DictWriter(f, fieldnames=felder, delimiter=";")
        w.writeheader()
        w.writerows(_ergebnisse)
    bestanden = sum(1 for e in _ergebnisse if e["Status"] == "bestanden")
    tester = session.config.getoption("--tester") or "(nicht angegeben)"
    with open(ordner / f"{name}.md", "w", encoding="utf-8") as f:
        f.write("# Testprotokoll Schnittstellentests Server-Seite (Kasse)\n\n")
        _info["git"] = _git_stand()
        f.write(f"- Datum: {jetzt:%d.%m.%Y %H:%M}\n- Getestete Firmware Pico 1: {_info.get('firmware', '?')}"
                f", Pico 2: {_info.get('firmware2', 'nicht geprüft')}\n- Stand im Repository (Commit): {_info['git']}\n")
        f.write(f"- Kasse: {session.config.getoption('--url')}\n- Tester: {tester}\n")
        f.write(f"- Ergebnis: {bestanden} von {len(_ergebnisse)} bestanden\n\n")
        f.write("| " + " | ".join(felder) + " |\n|" + "---|" * len(felder) + "\n")
        for e in _ergebnisse:
            f.write("| " + " | ".join(str(e[k]).replace("|", "/").replace("\n", "<br>") for k in felder) + " |\n")
    with open(ordner / f"{name}_rohdaten.txt", "w", encoding="utf-8") as f:
        f.write(f"Rohdaten Testlauf {jetzt:%d.%m.%Y %H:%M}, Kasse {session.config.getoption('--url')}, Commit {_info.get('git')}\n")
        for tid, status, eintraege in _roh:
            f.write(f"\n===== {tid}: {status} =====\n")
            f.write("\n".join(eintraege) + "\n")
    print(f"\nTestprotokoll gespeichert: {ordner / name}.md  ({bestanden}/{len(_ergebnisse)} bestanden)")
