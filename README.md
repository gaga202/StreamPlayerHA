# StreamPlayerHA – Internetradio mit ESP32-C3 und Home Assistant

Ein kleines Internetradio ohne Display: Ein **ESP32-C3 SuperMini** holt einen MP3-Stream aus dem Netz, dekodiert ihn und gibt ihn über einen **MAX98357A** in Mono auf einem Lautsprecher aus. Bedient wird es über eine **Webseite** im Heimnetz, über **Home Assistant** (MQTT mit Autodiscovery) und über die Taste **BOOT** auf dem SuperMini.

StreamPlayerHA ist die Minimalversion meines Internetradios [Radio Lala](https://github.com/gaga202/Home-Assistant-Internetradio-mit-CYD) ([Projektseite](https://www.gluth.mobi/index.php/projekte/14-radio-lala)). Display, Touch und Stereo fallen weg, Webseite und Home-Assistant-Anbindung bleiben. Auch die Erkenntnisse aus Radio Lala sind übernommen, vor allem die Korrektur des MP3-Decoders und die Absicherungen gegen Hänger.

Passend dazu: Der [CYD Stream-Server](https://github.com/gaga202/CYD-Stream-Server) sendet Musik von einer SD-Karte als eigenen Radiosender ins Heimnetz.

---

## Inhalt

- [Funktionen](#funktionen)
- [Teileliste](#teileliste)
- [Verdrahtung](#verdrahtung)
- [Software einrichten](#software-einrichten)
- [Erste Inbetriebnahme](#erste-inbetriebnahme)
- [Bedienung](#bedienung)
- [Webseite](#webseite)
- [Home Assistant](#home-assistant)
- [MQTT-Topics](#mqtt-topics)
- [Sender finden und eintragen](#sender-finden-und-eintragen)
- [Anpassungen im Quelltext](#anpassungen-im-quelltext)
- [Fehlersuche](#fehlersuche)
- [Unterschiede zu Radio Lala](#unterschiede-zu-radio-lala)
- [Danksagung und Quellen](#danksagung-und-quellen)
- [Lizenz](#lizenz)

---

## Funktionen

- **10 Senderspeicher**, auf der Webseite oder in Home Assistant bearbeitbar
- **Webseite** `http://<IP>/`: Ein/Aus, Lautstärke, Stumm, Sender vor/zurück, laufender Titel, Senderspeicher, MQTT- und WLAN-Einstellungen
- **Home Assistant**: Gerät mit Ein/Aus, Lautstärke, Stumm, Senderauswahl, Titel und Diagnose meldet sich automatisch an
- **Taste BOOT** auf dem SuperMini schaltet ein und aus, die **blaue LED** zeigt „an“
- **WLAN-Einrichtung** ohne Programmieren über das offene WLAN `StreamPlayer-Setup`
- **Startwerte**: Beim Ausschalten merkt sich das Radio Sender und Lautstärke für das nächste Einschalten
- **Türklingel**: Auf Befehl aus Home Assistant spielt das Radio einen Gong mit 80 % Lautstärke, auch wenn es aus oder stumm ist. Ein laufender Sender wird danach fortgesetzt
- **Absicherungen**: Watchdog, Neuaufbau bei Stream-Aussetzern, Wiederherstellen des Zustands nach einem Neustart, Grund des letzten Neustarts als Sensor in HA

---

## Teileliste

| Anzahl | Teil | Hinweis |
|---|---|---|
| 1 | ESP32-C3 SuperMini | 4 MB Flash, USB-C |
| 1 | MAX98357A-Modul | I2S-Verstärker mit eingebautem DA-Wandler, 3 W |
| 1 | Lautsprecher 4–8 Ω, ca. 3 W | |
| 1 | USB-Netzteil 5 V, mind. 1 A | versorgt über USB-C den SuperMini und über dessen 5-V-Pin den Verstärker. Alternative: [HLK-5M05](#stromversorgung-mit-hlk-5m05-230-v) |
| 1 | Elko 470–1000 µF / 10 V | an Vin und GND des MAX98357A, fängt Stromspitzen ab |
| – | Kabel / Steckbrett | |

---

## Verdrahtung

| SuperMini | MAX98357A |
|---|---|
| GPIO 5 | LRC |
| GPIO 6 | BCLK |
| GPIO 7 | DIN |
| 5V | Vin |
| GND | GND |
| – | GAIN offen (9 dB) |
| – | SD offen |

Der Lautsprecher kommt an **+** und **−** des MAX98357A.

- **Mono:** Die Firmware schickt auf dem linken und rechten Kanal dasselbe Signal (Mittelwert aus links und rechts). Deshalb ist egal, welchen Kanal der MAX98357A über seinen Pin SD wählt. SD darf nur nicht mit GND verbunden sein, das schaltet den Verstärker ab.
- **Lautsprecherausgänge nie mit GND verbinden!** Beide Ausgänge führen Signal (Brückenschaltung).
- **Lauter oder leiser:** GAIN offen = 9 dB. GAIN an GND = 12 dB, an Vin = 6 dB (laut Datenblatt des MAX98357A).
- **Ein/Aus:** Die Taste **BOOT** (GPIO 9) auf dem SuperMini. Ein externer Taster kann parallel dazu zwischen GPIO 9 und GND. Beim Einstecken darf er nicht gedrückt sein, sonst startet der C3 im Download-Modus.
- **LED:** Die blaue LED auf dem SuperMini (GPIO 8) leuchtet, solange das Radio an ist.
- **Elko:** 470–1000 µF direkt an Vin und GND des MAX98357A (Plus an Vin). Er fängt die Stromspitzen des Verstärkers ab und verhindert Knacken und Neustarts bei hoher Lautstärke.
- **Externe Antenne (empfohlen):** Es gibt den SuperMini auch mit IPEX-/U.FL-Anschluss für eine externe 2,4-GHz-Antenne. Bei meinem Gerät stieg das WLAN-Signal damit von −62 bis −76 dBm (eingebaute Chipantenne) auf −36 dBm. Bei manchen Boards muss dafür ein kleiner Widerstand oder Lötjumper von der Chipantenne auf den Anschluss umgesetzt werden. Die Antenne nicht direkt am HLK-5M05 oder an Netzleitungen entlangführen.

### Netzteil: wie viel Strom?

| Verbraucher | Strom bei 5 V |
|---|---|
| ESP32-C3 mit WLAN | im Mittel ca. 80–100 mA, kurze Spitzen bis ca. 350 mA |
| MAX98357A, normale Lautstärke | meist 100–300 mA |
| MAX98357A, volle Leistung an 8 Ω (ca. 1,8 W) | Spitzen um 0,7 A |
| MAX98357A, volle Leistung an 4 Ω (ca. 3,2 W) | Spitzen deutlich über 1 A |

Ein Netzteil mit 1 A reicht für einen 8-Ω-Lautsprecher oder normale Lautstärke. Wer einen 4-Ω-Lautsprecher weit aufdreht, nimmt besser 2 A. Bricht die Spannung ein, verzerrt der Ton oder der C3 startet neu („Letzter Neustart“ in HA zeigt dann Unterspannung).

### Stromversorgung mit HLK-5M05 (230 V)

Statt eines USB-Netzteils kann ein eingebautes Netzteilmodul HLK-5M05 (5 V, 1 A) das Radio versorgen.

> **Achtung, Netzspannung!** Arbeiten an 230 V nur, wenn du weißt, was du tust. Nie am offenen Gerät unter Spannung arbeiten.

| HLK-5M05 | Anschluss |
|---|---|
| AC (2 Pins) | 230 V über Sicherung (und Varistor, Werte laut Datenblatt des HLK-5M05) |
| +Vo | 5V-Pin des SuperMini und Vin des MAX98357A |
| −Vo | GND |

- **Nie gleichzeitig mit USB versorgen.** Bei vielen SuperMinis hängt der 5V-Pin ohne Diode direkt an der USB-Buchse. Ist zum Flashen das USB-Kabel gesteckt, während der HLK Strom liefert, arbeiten zwei Netzteile gegeneinander, und Strom kann in den USB-Anschluss des PCs fließen. Deshalb vor dem Flashen die 230 V abziehen, oder eine Schottky-Diode (z. B. 1N5819 oder SS34) zwischen +Vo und den 5V-Pin setzen. Danach liegen etwa 4,7 V an, das reicht für C3 und MAX98357A.
- **Elko** am MAX98357A (siehe oben) nicht vergessen. Er glättet zusätzlich die Restwelligkeit des Schaltnetzteils, die sonst als leises Rauschen hörbar sein kann.
- **Getrennt verdrahten:** Netzseite und 5-V-Seite mit Abstand aufbauen, am besten durch einen Steg im Gehäuse getrennt. Netzleitung mit Zugentlastung, Gehäuse aus Kunststoff und geschlossen.
- **Wärme:** Das Modul wird bei Dauerlast warm, etwas Luft drumherum lassen.

---

## Software einrichten

### 1. Arduino IDE und ESP32-Boardpaket

Im Boardverwalter **esp32** von Espressif installieren, Version 3.x (getestet mit **3.3.12**).

### 2. Bibliotheken

| Bibliothek | getestete Version | Bezugsquelle |
|---|---|---|
| **audio-tools** (Phil Schatzmann) | 0.9.6 | [GitHub](https://github.com/pschatzmann/arduino-audio-tools), als ZIP installieren |
| **libhelix** (Phil Schatzmann) | 0.1 | [GitHub](https://github.com/pschatzmann/arduino-libhelix), als ZIP installieren |
| **ESP Async WebServer** (ESP32Async) | 3.12.0 | Bibliotheksverwalter |
| **Async TCP** (ESP32Async) | 3.5.0 | Bibliotheksverwalter |
| **PubSubClient** (Nick O'Leary) | 2.8 | Bibliotheksverwalter |
| **ArduinoJson** (Benoit Blanchon) | 7.x | Bibliotheksverwalter |

Wer Radio Lala gebaut hat, hat alle schon. LovyanGFX wird hier nicht gebraucht.

### 3. Board-Einstellungen (Menü *Werkzeuge*)

| Einstellung | Wert |
|---|---|
| Board | **ESP32C3 Dev Module** |
| USB CDC On Boot | **Enabled** (sonst keine Ausgaben im seriellen Monitor) |
| Partition Scheme | **Huge APP (3MB No OTA/1MB SPIFFS)** |
| Upload Speed | 921600 |

Der Sketch-Ordner muss `StreamPlayerHA` heißen, wie die `.ino`-Datei.

### arduino-cli

```powershell
arduino-cli compile --fqbn esp32:esp32:esp32c3:CDCOnBoot=cdc,PartitionScheme=huge_app StreamPlayerHA
```

```powershell
arduino-cli upload --fqbn esp32:esp32:esp32c3:CDCOnBoot=cdc,PartitionScheme=huge_app -p COM5 StreamPlayerHA
```

Den COM-Port anpassen. Klappt das Hochladen nicht: **BOOT** gedrückt halten, kurz **RESET** drücken, BOOT loslassen und erneut hochladen.

---

## Erste Inbetriebnahme

1. SuperMini per USB-C einstecken. Ohne gespeichertes WLAN öffnet er das offene WLAN **StreamPlayer-Setup**.
2. Mit dem Handy oder Laptop dieses WLAN verbinden und im Browser `http://192.168.4.1` öffnen.
3. Eigenes WLAN wählen (nur 2,4 GHz), Passwort eingeben. Wer Home Assistant nutzt, trägt gleich Gerätename, MQTT-Broker, Port, Benutzer und Passwort ein. Ohne Broker läuft das Radio ohne MQTT.
4. **Speichern und verbinden**. Der SuperMini startet neu und verbindet sich.
5. IP-Adresse herausfinden: im Router (Hostname wie der Gerätename, z. B. `StreamPlayer`) oder im seriellen Monitor (115200 Baud).
6. `http://<IP>/` öffnen und mit **⏻** einschalten. Sieben Sender sind beim ersten Start vorbelegt.

Kommt der SuperMini später nicht ins gespeicherte WLAN, versucht er es dreimal und öffnet dann wieder `StreamPlayer-Setup`. Nach 5 Minuten ohne Eingabe startet er neu und versucht es erneut.

---

## Bedienung

| Was | Webseite | Home Assistant | Taste BOOT |
|---|---|---|---|
| Ein/Aus | ⏻ | Schalter *Ein/Aus* | kurz drücken |
| Lautstärke | Schieberegler | Zahl *Lautstärke* | – |
| Stumm | 🔇 | Schalter *Stumm* | – |
| Sender wechseln | ⏮ ⏭ oder ▶ beim Speicher | Auswahl *Sender*, Tasten vor/zurück | – |
| Türgong | 🔔 (zum Testen) | Taste *Türklingel* | – |

Das Radio startet nach dem Einstecken **ausgeschaltet**. Beim Ausschalten speichert es Sender und Lautstärke, beim nächsten Einschalten geht es dort weiter. Nach einem Absturz oder einem Neustart durch die Software läuft es so weiter wie vorher.

---

## Webseite

`http://<IP>/` zeigt:

- **Wiedergabe**: Sender, laufender Titel und die Bedientasten, dazu 🔔 zum Testen des Türgongs. Die Anzeige aktualisiert sich alle 2 Sekunden.
- **Senderspeicher**: 10 Speicher mit Name und Stream-URL. **Sender speichern** übernimmt alle Änderungen, **▶** spielt einen Speicher sofort. Bei `https://` erscheint ein Warnhinweis.
- **MQTT / Home Assistant**: Status, Gerätename und Broker-Zugang. Speichern startet neu.
- **WLAN**: verbundenes WLAN, Signal und **WLAN neu einrichten**.

---

## Home Assistant

### Voraussetzungen

- ein MQTT-Broker, z. B. das Add-on **Mosquitto broker**
- die Integration **MQTT** mit aktivierter Discovery (Standard)
- Broker, Benutzer und Passwort im StreamPlayer eingetragen (Portal oder Webseite)

Nach dem Verbinden meldet sich das Gerät **automatisch** an, unter *Einstellungen → Geräte & Dienste → MQTT*. YAML-Einträge sind nicht nötig. Startet Home Assistant neu, meldet sich das Gerät von selbst erneut an.

### Entitäten

| Entität | Typ | Funktion |
|---|---|---|
| Ein/Aus | Schalter | ein- und ausschalten |
| Stumm | Schalter | stummschalten |
| Lautstärke | Zahl 0–100 % | Lautstärke |
| Sender | Auswahl | Liste der belegten Senderspeicher |
| Nächster / Vorheriger Sender | Taste | Senderwechsel |
| Türklingel | Taste | Türgong abspielen (siehe unten) |
| Titel | Sensor | „Interpret - Titel“ aus dem Stream |
| Stream | Sensor | Sendername laut Stream |
| IP-Adresse, WLAN-Signal, Letzter Neustart | Sensoren (Diagnose) | Zustand des Geräts |
| Speicher 1–10 Name / URL | Text (Konfiguration) | Senderspeicher in HA bearbeiten |

Ist das Gerät stromlos oder nicht verbunden, zeigt HA alle Entitäten als *nicht verfügbar* (MQTT Last Will).

### Dashboard-Beispiel

Die Entitäts-IDs hängen vom Gerätenamen ab. Im Beispiel heißt das Gerät „StreamPlayer“. Bitte unter *Einstellungen → Geräte* prüfen und anpassen.

```yaml
type: vertical-stack
cards:
  - type: tile
    entity: switch.streamplayer_ein_aus
    name: Radio
    icon: mdi:radio
    tap_action:
      action: toggle
  - type: markdown
    content: |
      ### {{ states('select.streamplayer_sender') }}
      {{ states('sensor.streamplayer_titel') }}
    visibility:
      - condition: state
        entity: switch.streamplayer_ein_aus
        state: "on"
  - type: tile
    entity: select.streamplayer_sender
    hide_state: true
    features:
      - type: select-options
  - type: tile
    entity: number.streamplayer_lautstarke
    features:
      - type: numeric-input
        style: slider
```

### Türklingel durchleiten

Die Taste *Türklingel* spielt einen Gong (Ding-Dong, ca. 2,4 s) mit 80 % Lautstärke:

- Das Radio ist **aus**: Der Gong klingt, das Radio bleibt danach aus.
- Das Radio **spielt**: Der Sender wird angehalten und nach dem Gong mit derselben Lautstärke fortgesetzt.
- Das Radio ist **stumm**: Der Gong klingt trotzdem, danach bleibt es stumm.
- In Home Assistant ändert sich am Zustand nichts.

Beispiel für eine Automation. `binary_sensor.turklingel` durch die eigene Klingel ersetzen, die Entitäts-ID der Taste unter *Einstellungen → Geräte* prüfen:

```yaml
alias: Türklingel auf dem StreamPlayer
triggers:
  - trigger: state
    entity_id: binary_sensor.turklingel
    to: "on"
actions:
  - action: button.press
    target:
      entity_id: button.streamplayer_turklingel
```

Eine andere Lautstärke für den Gong geht per MQTT, z. B. `mqtt.publish` mit Topic `streamplayer/bell/press` und Inhalt `60`.

---

## MQTT-Topics

Basis ist der aus dem Gerätenamen abgeleitete Name (`<basis>`, z. B. `streamplayer`).

| Topic | Richtung | Inhalt |
|---|---|---|
| `<basis>/availability` | → | `online` / `offline` (retained, Last Will) |
| `<basis>/power/set`, `/state` | ← / → | `ON` / `OFF` |
| `<basis>/volume/set`, `/state` | ← / → | `0` … `100` |
| `<basis>/mute/set`, `/state` | ← / → | `ON` / `OFF` |
| `<basis>/station/set`, `/state` | ← / → | Sendername wie in der Auswahlliste |
| `<basis>/next/press`, `<basis>/prev/press` | ← | beliebiger Inhalt = nächster/vorheriger Sender |
| `<basis>/bell/press` | ← | Türgong. Inhalt 1 … 100 = Lautstärke in %, sonst 80 % |
| `<basis>/title/state` | → | „Interpret - Titel“ |
| `<basis>/stream/state` | → | Sendername laut Stream |
| `<basis>/ip/state`, `/rssi/state`, `/reset/state` | → | Diagnose |
| `<basis>/slot/<1..10>/name/set`, `/state` | ← / → | Name eines Senderspeichers |
| `<basis>/slot/<1..10>/url/set`, `/state` | ← / → | URL eines Senderspeichers (leer = löschen) |

Beispiel:

```powershell
mosquitto_pub -h 192.168.1.10 -u benutzer -P passwort -t streamplayer/power/set -m ON
```

Befehle in den ersten 3 Sekunden nach dem Verbinden werden ignoriert, damit alte *retained* Nachrichten das Radio nicht umschalten. Befehle deshalb **ohne** Retain senden.

---

## Sender finden und eintragen

- Gespielt werden **MP3-Streams über HTTP**. AAC und HLS (`.m3u8`) gehen nicht.
- **Kein HTTPS.** Die Verschlüsselung überlastet den ESP32-C3 (ein Kern, kein PSRAM) noch stärker als den ESP32 im CYD. Fast alle Sender liefern denselben Stream auch über `http://`.
- Playlist-Dateien (`.m3u`, `.pls`) mit einem Texteditor öffnen und die darin stehende URL eintragen.
- Gute Quelle: <https://www.radio-browser.info> (nach „MP3“ filtern).
- Den [CYD Stream-Server](https://github.com/gaga202/CYD-Stream-Server) trägt man mit seiner Adresse ein, z. B. `http://192.168.178.60:8000/stream.mp3`.

---

## Anpassungen im Quelltext

| Was | Wo |
|---|---|
| I2S-Pins, Taste, LED | `I2S_WSEL`, `I2S_BCKL`, `I2S_DOUT`, `BUTTON_PIN`, `LED_PIN` in `StreamPlayerHA.ino` |
| Vorbelegte Sender beim ersten Start | `DEFAULT_STATIONS` in `Config.cpp` |
| Gerätename und MQTT-Standardwerte (Platzhalter) | `DEFAULT_*` in `Config.cpp` |
| Debug-Ausgaben auf Serial | `debug = true` in `StreamPlayerHA.ino` |
| Name des Einrichtungs-WLANs | `_apSSID` in `ESP32AutoConnect.h` |

Vorbelegte Sender und MQTT-Standardwerte gelten nur, solange im Flash noch nichts gespeichert ist.

---

## Fehlersuche

| Problem | Ursache / Lösung |
|---|---|
| Serieller Monitor bleibt leer | *USB CDC On Boot: Enabled* einstellen und neu hochladen |
| Hochladen klappt nicht | BOOT halten, RESET drücken, BOOT loslassen, erneut hochladen |
| „Sketch too big“ | Partition Scheme **Huge APP** wählen |
| Kein Ton | Verdrahtung prüfen (LRC 5, BCLK 6, DIN 7, 5V, GND). SD am MAX98357A nicht auf GND. Radio eingeschaltet (LED an)? |
| Leiser Ton, Knacken oder Neustart bei hoher Lautstärke | Netzteil zu schwach oder dünne Kabel. Elko am MAX98357A, mindestens 1 A, kurze Leitungen zum Verstärker. „Letzter Neustart: Unterspannung“ in HA bestätigt das |
| Kurze Aussetzer | WLAN-Signal prüfen (*WLAN-Signal* in HA, besser als −70 dBm). HTTPS vermeiden. Die Chipantenne des SuperMini ist klein, das Gerät nicht in ein Metallgehäuse bauen. Eine externe Antenne am IPEX-Anschluss hilft deutlich (siehe [Verdrahtung](#verdrahtung)). Sender mit hoher Bitrate (z. B. ffn mit 192 kbit/s) reagieren empfindlicher auf ein schwaches Signal |
| Längere Pausen (einige Sekunden), danach geht es weiter | Der Server des Senders liefert zu langsam oder gar nicht mehr. Das Radio erkennt das nach spätestens 5 s und verbindet neu. Sender mit Lastverteiler (z. B. ffn) landen dabei meist auf einem anderen Server. Tritt das oft auf, zuerst das WLAN-Signal prüfen |
| „Sender nicht erreichbar“ | URL im Browser oder VLC testen |
| Keine Titelanzeige | Der Sender schickt keine ICY-Metadaten, oder die URL ist `https://` |
| Gerät erscheint nicht in HA | Status auf der Webseite prüfen („verbunden“?), MQTT-Integration und Discovery in HA prüfen |
| Startet im Download-Modus | Beim Einstecken war BOOT bzw. der externe Taster gedrückt |
| Alles zurücksetzen | In der IDE *Erase All Flash Before Sketch Upload: Enabled* und hochladen, danach wieder *Disabled* |
| Unerwartete Neustarts | Sensor *Letzter Neustart* in HA. *Task-Watchdog (Stream lesen)* heißt: `loop()` hing länger als 30 s beim Lesen des Streams. Das Gerät startet neu und läuft weiter. Nach mehr als drei Abstürzen in Folge bleibt es aus |

---

## Unterschiede zu Radio Lala

| | Radio Lala | StreamPlayerHA |
|---|---|---|
| Board | ESP32-2432S028R (CYD) | ESP32-C3 SuperMini |
| Display / Touch | ja | nein |
| Ton | Stereo, 2 × MAX98357A | Mono, 1 × MAX98357A |
| Bedienung am Gerät | Touch, Ein/Aus-Taster | Taste BOOT (Ein/Aus) |
| Webseite | Senderspeicher, MQTT, WLAN | zusätzlich Wiedergabe-Steuerung |
| Türklingel | nein | Gong auf Befehl aus HA |
| Startwerte | Taste „store“ | automatisch beim Ausschalten |
| Uhrzeit (NTP) | ja | nein |

Übernommen aus Radio Lala:

- **korrigierter MP3-Decoder**: Ein Fehler in libhelix 0.1 ließ den Decoder nach einem beschädigten Datenblock endlos an derselben Stelle hängen. Die Korrektur steckt als eigene Klasse im Sketch, die Bibliothek bleibt unverändert.
- **zweiter Fehler in libhelix 0.1**, beim Bau des StreamPlayerHA gefunden: Der Decoder meldete eine neue Samplerate nie an die Ausgabe weiter. Die I2S-Ausgabe blieb dadurch auf 44,1 kHz, und Sender mit 48 kHz (z. B. alle NDR-Programme) liefen etwa 8 % zu langsam und zu tief. Auch diese Korrektur steckt im Sketch (`FixedMP3DecoderHelix`).
- **größere I2S-Puffer** (ca. 130 ms) gegen Stottern, Stille statt Wiederholung bei einem Unterlauf
- **kürzere Zeitlimits** beim Verbindungsaufbau (4 s statt 60 s), damit ein hängender Sender nicht den Watchdog auslöst
- **Task-Watchdog** mit Absturzdiagnose und Wiederherstellen des Zustands
- **Stream-Überwachung**: Neuaufbau nach 10 s ohne Daten. Neu im StreamPlayerHA: Kennt das Radio die Bitrate des Senders, prüft es alle 5 s, ob mindestens 60 % der nötigen Daten angekommen sind, und verbindet sonst sofort neu. Aufgeben nach fünf Versuchen ohne gute Daten dazwischen.
- **MQTT**: Zeitlimit 5 s, retained Befehle nach dem Verbinden verwerfen, Puffer für die Discovery
- **kein WLAN-Stromsparmodus** beim Streamen
- **WLAN-Portal** mit drei Verbindungsversuchen und Neustart nach 5 Minuten

---

## Danksagung und Quellen

- **Charles Geiser**, <https://www.dodeka.ch>: ursprüngliches CYD-Internetradio und ESP32AutoConnect, auf denen Radio Lala und damit auch dieses Projekt aufbauen
- **Phil Schatzmann**: [arduino-audio-tools](https://github.com/pschatzmann/arduino-audio-tools) und [arduino-libhelix](https://github.com/pschatzmann/arduino-libhelix)
- **ESP32Async**: [ESPAsyncWebServer](https://github.com/ESP32Async/ESPAsyncWebServer) und [AsyncTCP](https://github.com/ESP32Async/AsyncTCP)
- **Nick O'Leary**: [PubSubClient](https://github.com/knolleary/pubsubclient)
- **Benoit Blanchon**: [ArduinoJson](https://arduinojson.org)
- **Espressif**: [Arduino-ESP32](https://github.com/espressif/arduino-esp32)
- Anregungen für das WLAN-Portal: [ESPAsyncWiFiManager](https://github.com/alanswx/ESPAsyncWiFiManager), [Random Nerd Tutorials](https://randomnerdtutorials.com/esp32-wi-fi-manager-asyncwebserver), [ESPAutoWifi](https://github.com/aliffathoni/ESPAutoWifi)
- [MAX98357A-Datenblatt](https://www.analog.com/media/en/technical-documentation/data-sheets/MAX98357A-MAX98357B.pdf)
- [Home Assistant MQTT Discovery](https://www.home-assistant.io/integrations/mqtt/#mqtt-discovery)
- **Claude** (KI-Assistent von Anthropic): Portierung auf den ESP32-C3, Mono-Ausgabe, Wiedergabe-Steuerung auf der Webseite, Türgong, Fehlersuche am Gerät und diese Anleitung

Für die verwendeten Bibliotheken gelten deren jeweilige Lizenzen.

## Lizenz

Frei für private, nicht kommerzielle Nutzung, Anpassung und kostenlose Weitergabe mit Lizenzhinweis. Kommerzielle Nutzung, Einbau in verkaufte Produkte, Verkauf und Download-Portale nur mit Zustimmung. Ohne Gewähr. Siehe [LIZENZ.txt](LIZENZ.txt).

CROFT-Works · Dennis Gluth · <https://www.gluth.mobi>
