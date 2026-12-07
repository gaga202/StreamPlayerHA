/**
 * Programm     StreamPlayerHA.ino
 *
 * Herkunft     Minimalversion des Internetradios "Radio Lala"
 *              (CYD_InternetRadio, https://github.com/gaga202/Home-Assistant-Internetradio-mit-CYD),
 *              das auf dem CYD-Internetradio von Charles Geiser
 *              (https://www.dodeka.ch) aufbaut.
 *              2026-12  Portierung auf den ESP32-C3 SuperMini: ohne Display
 *                       und Touch, Ton mono über einen MAX98357A.
 *
 * Zweck        Internetradio ohne Display. Der MP3-Stream wird aus dem Netz
 *              geladen, dekodiert, zu Mono gemischt und per I2S an einen
 *              MAX98357A (Verstärker mit eingebautem DA-Wandler) ausgegeben.
 *              Bedient wird über
 *              - die Webseite http://<IP>/ (Wiedergabe, Senderspeicher, MQTT, WLAN)
 *              - Home Assistant per MQTT mit Autodiscovery
 *              - die Taste BOOT auf dem SuperMini (Ein/Aus)
 *
 *              Ersteinrichtung: Ohne WLAN-Zugangsdaten startet das offene WLAN
 *              "StreamPlayer-Setup". Auf http://192.168.4.1 werden WLAN,
 *              Gerätename und MQTT-Zugang eingegeben und im Flash gespeichert.
 *
 * Board        ESP32-C3 SuperMini (ESP32-C3FH4, 4 MB Flash, kein PSRAM,
 *              USB direkt am Chip).
 *
 * Arduino IDE  Boardverwalter: "esp32" von Espressif, Version 3.x
 *              (getestet mit 3.3.12).
 *              Werkzeuge -> Board:            "ESP32C3 Dev Module"
 *              Werkzeuge -> USB CDC On Boot:  "Enabled" (sonst keine Ausgaben
 *                                             im seriellen Monitor)
 *              Werkzeuge -> Partition Scheme: "Huge APP (3MB No OTA/1MB SPIFFS)"
 *
 * Bibliotheken (dieselben wie bei Radio Lala, ohne LovyanGFX)
 *              - audio-tools 0.9.6     https://github.com/pschatzmann/arduino-audio-tools
 *              - libhelix 0.1          https://github.com/pschatzmann/arduino-libhelix
 *              - ESP Async WebServer 3.12.0 und Async TCP 3.5.0 (ESP32Async)
 *              - PubSubClient 2.8      MQTT
 *              - ArduinoJson 7.x       Home-Assistant-Discovery
 *
 * Dateien      StreamPlayerHA.ino      Hauptprogramm: Audio, Bedienung, MQTT,
 *                                      setup()/loop()
 *              MonoOutput.h            Stereo -> Mono für den MAX98357A
 *              Config.h/.cpp           Senderspeicher und MQTT-Zugang im Flash
 *              WebConfig.h/.cpp        Webseite http://<IP>/
 *              HomeAssistant.h/.cpp    MQTT-Topics und HA-Autodiscovery
 *              ESP32AutoConnect.h/.cpp WLAN-Verbindung bzw. Einrichtungsportal
 *              query.h                 HTML-Seite des Einrichtungsportals
 *
 * Gespeichert im Flash (Preferences, bleiben beim Hochladen erhalten)
 *              "credentials"  WLAN-SSID und -Passwort
 *              "stations"     10 Senderspeicher
 *              "mqtt"         Broker, Port, Benutzer, Passwort, Gerätename
 *              "SETTINGS"     Sender und Lautstärke beim Einschalten
 *              Erst "Erase All Flash Before Sketch Upload" in der IDE löscht sie.
 *
 * Verdrahtung  ESP32-C3 SuperMini -> MAX98357A
 *
 *                      SuperMini             MAX98357A
 *                      GPIO 5  ----------->  LRC
 *                      GPIO 6  ----------->  BCLK
 *                      GPIO 7  ----------->  DIN
 *                      5V      ----------->  Vin
 *                      GND     ----------->  GND
 *                                            GAIN  offen (9 dB)
 *                                            SD    offen
 *                                            + / - Lautsprecher (4..8 Ohm)
 *
 *              Weil MonoOutput links und rechts dasselbe Signal sendet, ist
 *              egal, welchen Kanal der MAX98357A über SD auswählt. SD darf nur
 *              nicht auf GND liegen (= abgeschaltet).
 *              Die Lautsprecherausgänge nie mit GND verbinden (Brückenschaltung).
 *
 *              Ein/Aus: Taste BOOT (GPIO 9) auf dem SuperMini. Ein externer
 *              Taster kann parallel dazu zwischen GPIO 9 und GND. Beim
 *              Einschalten darf er nicht gedrückt sein, sonst startet der C3
 *              im Download-Modus.
 *              Die blaue LED (GPIO 8) leuchtet, solange das Radio an ist.
 */

#include <WiFi.h>

// I2S-DMA-Puffer vergrößern (Erkenntnis aus Radio Lala)
// AudioTools 0.9.6 ignoriert mit dem I2S-Treiber von ESP-IDF 5 (Core 3.x) die
// Einstellungen buffer_count/buffer_size und nimmt fest I2S_CHANNEL_DEFAULT_CONFIG:
// 6 x 240 Frames = ca. 33 ms Audio. Jede längere Pause in loop() (Webseite,
// MQTT) wird dann als Stottern hörbar. Da AudioTools nur aus Headern besteht,
// wird das Makro hier vor dem Include ersetzt; die Bibliothek bleibt
// unverändert. 12 x 480 Frames = 5760 Frames = ca. 130 ms bei 44,1 kHz
// (ca. 23 KB RAM). auto_clear: bei einem Unterlauf Stille statt Wiederholung
// des letzten Puffers ausgeben.
#include "driver/i2s_common.h"
#undef  I2S_CHANNEL_DEFAULT_CONFIG
#define I2S_CHANNEL_DEFAULT_CONFIG(i2s_num, i2s_role) { \
    .id = i2s_num,                  \
    .role = i2s_role,               \
    .dma_desc_num = 12,             \
    .dma_frame_num = 480,           \
    .auto_clear_after_cb = true,    \
    .auto_clear_before_cb = false,  \
    .allow_pd = false,              \
    .intr_priority = 0,             \
}

// Zeitlimit für Verbindungsaufbau und Lesen des Streams verkürzen
// (Erkenntnis aus Radio Lala). AudioTools wartet standardmäßig bis zu 60 s
// (URL_CLIENT_TIMEOUT). Hängt ein Sender, steht loop() so lange still und der
// Watchdog löst aus, bevor die Stream-Überwachung eingreifen kann. Das Makro
// lässt sich nicht vorab setzen; deshalb wird AudioConfig.h zuerst eingebunden
// und das Makro danach ersetzt. Die Bibliothek bleibt unverändert.
#include "AudioConfig.h"
#undef  URL_CLIENT_TIMEOUT
#define URL_CLIENT_TIMEOUT 4000     // ms je Schritt (Verbinden, Antwort, Daten)

#include "AudioTools.h"
#include "AudioCodecs/CodecMP3Helix.h"
#include "MonoOutput.h"
#include "ESP32AutoConnect.h"
#include "Config.h"
#include "WebConfig.h"
#include "HomeAssistant.h"
#include "esp_system.h"
#include "esp_task_wdt.h"


// ============================================================================
//  Konfiguration
// ============================================================================

bool debug = false;      // true = Debug-Ausgaben auf Serial (siehe log_it)

// --- Pins (ESP32-C3 SuperMini) ----------------------------------------------
const int I2S_WSEL   = 5;   // --> LRC des MAX98357A
const int I2S_BCKL   = 6;   // --> BCLK
const int I2S_DOUT   = 7;   // --> DIN
const int BUTTON_PIN = 9;   // Taste BOOT: gedrückt = LOW (Pull-up auf der Platine)
const int LED_PIN    = 8;   // blaue LED: LOW = an

// --- Watchdog ---------------------------------------------------------------
// Task-Watchdog von ESP-IDF: Kommt loop() länger als WDT_TIMEOUT_MS nicht bei
// esp_task_wdt_reset() vorbei, startet das Gerät neu. Muss deutlich länger
// sein als ein Senderwechsel (DNS + Verbinden + Antwort + erste Daten, je bis
// URL_CLIENT_TIMEOUT).
const uint32_t WDT_TIMEOUT_MS = 30000;

// Stream-Überwachung: Kommen bei eingeschaltetem Radio STREAM_STALL_MS lang
// keine Daten, wird der Stream neu gestartet; nach STREAM_MAX_RETRIES
// erfolglosen Versuchen gibt das Radio auf, bis ein Sender gewählt wird.
const unsigned long STREAM_STALL_MS    = 10000;
const int           STREAM_MAX_RETRIES = 3;

// --- MQTT -------------------------------------------------------------------
const unsigned long MQTT_RETRY_INTERVAL = 10000;  // ms zwischen Reconnect-Versuchen
const unsigned long MQTT_IGNORE_TIME    = 3000;   // ms nach dem Verbinden, in denen
                                                  // Befehle ignoriert werden (retained)
const uint16_t      MQTT_BUFFER_SIZE    = 1280;   // Bytes, reicht für die Discovery-Nachrichten
const unsigned long DIAG_INTERVAL       = 60000;  // ms zwischen IP/RSSI-Meldungen

const unsigned long BUTTON_DEBOUNCE_MS  = 50;     // Entprellzeit der Taste


// ============================================================================
//  Globale Objekte und Zustand
// ============================================================================

int   currentStation = 0;          // Index des Senderspeichers (0..9)
float currentVolume  = 0.33;       // Lautstärke 0.0 .. 1.0
bool  mute           = false;
bool  power          = false;      // nach dem Einschalten aus (nach Absturz: siehe restoreRuntimeState)

unsigned long mqttIgnoreUntil    = 0;      // bis hierhin MQTT-Befehle ignorieren
bool          haDiscoveryPending = false;  // Discovery + Status in loop() senden
unsigned long restartAt          = 0;      // != 0: zu diesem Zeitpunkt neu starten

bool          audioRunning   = false;  // Audio-Kette gestartet (begin() ohne end())
unsigned long streamLastData = 0;      // Zeitpunkt der letzten Audiodaten
int           streamRetries  = 0;      // Neustarts seit den letzten Daten
bool          streamFailed   = false;  // aufgegeben, bis der Sender neu gewählt wird

// --- Korrigierter MP3-Decoder (Erkenntnis aus Radio Lala) --------------------
// Fehler in libhelix 0.1 (MP3DecoderHelix::findSynchWord): Bei einer Suche ab
// offset wird die Fundstelle mit "result - offset" statt "result + offset"
// zurückgegeben. Nach einem beschädigten MP3-Frame sucht der Decoder ab Byte 4
// das nächste Synchronwort; liegt es genau 4 Bytes dahinter (Byte 8), ergibt
// das 0. Der Decoder entfernt dann 0 Bytes und dekodiert denselben kaputten
// Frame endlos -> loop() hängt, nach WDT_TIMEOUT_MS startet der Watchdog neu.
// Abhilfe ohne Änderung der Bibliothek: findSynchWord() ist virtuell und wird
// hier korrigiert; FixedMP3DecoderHelix setzt den korrigierten Decoder in den
// AudioTools-Wrapper ein (dessen Member mp3 und filter sind protected).
class FixedHelixMP3 : public libhelix::MP3DecoderHelix
{
  protected:
    int findSynchWord(int offset = 0) override
    {
      if (offset > frame_buffer.available()) return -1;
      int result = MP3FindSyncWord(frame_buffer.data() + offset,
                                   frame_buffer.available() - offset);
      if (result < 0) return result;
      return result + offset;                 // Position ab Pufferanfang
    }
};

class FixedMP3DecoderHelix : public MP3DecoderHelix
{
  public:
    FixedMP3DecoderHelix()
    {
      delete mp3;                             // vom Basiskonstruktor angelegt
      mp3 = new FixedHelixMP3();
      filter.setDecoder(mp3);
    }
};

// --- Audio-Kette: url -> copier -> dec (MP3) -> volume -> mono -> i2s -------
I2SConfig          config;
ICYStream          url(1024);      // HTTP-Stream mit ICY-Metadaten (Titel)
I2SStream          i2s;            // Ausgabe an den MAX98357A
MonoOutput         mono(i2s);      // links = rechts = (L+R)/2
VolumeStream       volume(mono);   // Lautstärkeregelung
EncodedAudioStream dec(&volume, new FixedMP3DecoderHelix());  // MP3-Decoder (korrigiert, s.o.)
StreamCopy         copier(dec, url);                         // Stream -> Decoder

// --- Netzwerk ---------------------------------------------------------------
AsyncWebServer server(80);         // WLAN-Portal bzw. Webseite
WiFiClient     espClient;
PubSubClient   client(espClient);  // MQTT-Client
Preferences    prefs;              // WLAN-Daten und Startwerte im Flash

// --- Vorwärtsdeklarationen --------------------------------------------------
void stopPlaying();
void startPlaying(int station, float loudness);


// ============================================================================
//  Hilfsfunktionen
// ============================================================================

/**
 * Debug-Ausgabe im printf-Stil, z.B. log_it("Vol: %d", v);
 * Die Argumente werden nur formatiert, wenn debug == true ist.
 */
#define log_it(fmt, ...) do { if (debug) Serial.printf(fmt "\n", ##__VA_ARGS__); } while (0)

/** Startet den Task-Watchdog für loop(). */
static void initWatchdog()
{
  esp_task_wdt_config_t cfg = {
    .timeout_ms     = WDT_TIMEOUT_MS,
    .idle_core_mask = 0,          // nur loop() überwachen, nicht den Idle-Task
    .trigger_panic  = true,       // Panic -> Backtrace + Neustart
  };
  if (esp_task_wdt_reconfigure(&cfg) != ESP_OK)   // ist der TWDT noch nicht aktiv:
  {
    esp_task_wdt_init(&cfg);
  }
  esp_task_wdt_add(NULL);         // aktuellen Task (loop) überwachen
}

/** Blaue LED passend zu power (LOW = an). */
static void showPowerLed() { digitalWrite(LED_PIN, power ? LOW : HIGH); }

// --- Absturzdiagnose (Erkenntnis aus Radio Lala) -------------------------------
// loop() merkt sich im RTC-RAM (übersteht einen Neustart) den gerade
// bearbeiteten Abschnitt. Löst der Watchdog aus, steht nach dem Neustart fest,
// wo loop() hing; das erscheint im Sensor "Letzter Neustart".
enum LoopStage : uint32_t
{
  ST_NONE, ST_BUTTON, ST_STREAM_READ, ST_STREAM_START, ST_STREAM_STOP,
  ST_MQTT_CONNECT, ST_MQTT_LOOP, ST_DISCOVERY, ST_WEB,
  ST_COUNT
};
static const char *const STAGE_NAMES[ST_COUNT] =
{
  "unbekannt", "Taste", "Stream lesen", "Stream starten", "Stream stoppen",
  "MQTT verbinden", "MQTT empfangen", "HA-Discovery", "Webseite",
};
static const uint32_t STAGE_MAGIC = 0x5A17C0DE;   // RTC-Inhalt gültig?
RTC_NOINIT_ATTR static uint32_t rtcStage;         // aktueller Abschnitt von loop()
RTC_NOINIT_ATTR static uint32_t rtcStageMagic;
static uint32_t lastStage = ST_NONE;              // Abschnitt beim letzten Absturz

// Parameter bewusst uint32_t statt LoopStage: Die Arduino-IDE setzt automatisch
// erzeugte Funktionsprototypen an den Dateianfang, vor die enum-Definition.
static inline void setStage(uint32_t s) { rtcStage = s; }

/** Übernimmt beim Start den Abschnitt, in dem das Programm zuletzt stand. */
static void captureLastStage()
{
  if (rtcStageMagic == STAGE_MAGIC && rtcStage < ST_COUNT) lastStage = rtcStage;
  rtcStageMagic = STAGE_MAGIC;
  rtcStage      = ST_NONE;
}

// --- Zustand über einen Neustart retten (Erkenntnis aus Radio Lala) ------------
// Nach dem Einschalten startet das Radio aus. Startet es wegen eines Absturzes
// oder per Software neu (z.B. nach Änderung der MQTT-Einstellungen), läuft es
// so weiter wie vorher. Stürzt es mehr als MAX_CRASH_RESTORES Mal in Folge ab,
// ohne STABLE_RUN_MS lang zu laufen, bleibt es nach dem Neustart aus.
const int           MAX_CRASH_RESTORES = 3;
const unsigned long STABLE_RUN_MS      = 120000;

struct RuntimeState
{
  uint32_t magic;          // STAGE_MAGIC = Inhalt gültig
  uint8_t  power;
  uint8_t  mute;
  int16_t  station;
  float    volume;
  uint8_t  crashes;        // Abstürze in Folge ohne stabile Laufzeit
};
RTC_NOINIT_ATTR static RuntimeState rtcState;

/** Merkt sich den aktuellen Zustand (aus loop(), kostet praktisch nichts). */
static void saveRuntimeState()
{
  rtcState.magic   = STAGE_MAGIC;
  rtcState.power   = power;
  rtcState.mute    = mute;
  rtcState.station = currentStation;
  rtcState.volume  = currentVolume;
  if (rtcState.crashes && millis() > STABLE_RUN_MS) rtcState.crashes = 0;
}

/** Stellt nach einem Absturz oder Software-Neustart den Zustand wieder her. */
static void restoreRuntimeState()
{
  esp_reset_reason_t r = esp_reset_reason();
  bool crash   = r == ESP_RST_PANIC || r == ESP_RST_INT_WDT ||
                 r == ESP_RST_TASK_WDT || r == ESP_RST_WDT;
  bool restart = crash || r == ESP_RST_SW;
  if (!restart || rtcState.magic != STAGE_MAGIC)
  {
    rtcState.magic   = STAGE_MAGIC;
    rtcState.crashes = 0;
    return;
  }
  if (crash) rtcState.crashes++;
  else       rtcState.crashes = 0;

  if (stationValid(rtcState.station)) currentStation = rtcState.station;
  if (rtcState.volume >= 0.0f && rtcState.volume <= 1.0f) currentVolume = rtcState.volume;
  mute  = rtcState.mute != 0;
  power = rtcState.power != 0 && rtcState.crashes <= MAX_CRASH_RESTORES;
  Serial.printf("Zustand nach Neustart wiederhergestellt: %s, Speicher %d, Lautstärke %.2f%s\n",
                power ? "ein" : "aus", currentStation + 1, currentVolume, mute ? ", stumm" : "");
}

/** Grund des letzten Neustarts, bei einem Absturz mit dem Abschnitt von loop(). */
static const char *resetReasonText()
{
  const char *r;
  bool crash = false;
  switch (esp_reset_reason())
  {
    case ESP_RST_POWERON:  r = "Einschalten";        break;
    case ESP_RST_SW:       r = "Software-Neustart";  break;
    case ESP_RST_PANIC:    r = "Absturz (Panic)";    crash = true; break;
    case ESP_RST_INT_WDT:  r = "Interrupt-Watchdog"; crash = true; break;
    case ESP_RST_TASK_WDT: r = "Task-Watchdog";      crash = true; break;
    case ESP_RST_WDT:      r = "Watchdog";           crash = true; break;
    case ESP_RST_BROWNOUT: r = "Unterspannung";      break;
    case ESP_RST_USB:      r = "USB";                break;
    default:               r = "anderer Grund";      break;
  }
  if (!crash || lastStage == ST_NONE) return r;
  static char buf[64];
  snprintf(buf, sizeof(buf), "%s (%s)", r, STAGE_NAMES[lastStage]);
  return buf;
}

/** Startsender und -lautstärke aus dem Flash ("SETTINGS"). */
static void loadStartSettings()
{
  prefs.begin("SETTINGS", true);
  currentStation = prefs.getInt("STATION", 0);
  currentVolume  = prefs.getFloat("VOLUME", 0.33f);
  prefs.end();
  if (currentVolume < 0.0f || currentVolume > 1.0f) currentVolume = 0.33f;
}

/**
 * Merkt sich Sender und Lautstärke als Startwerte. Wird beim Ausschalten
 * aufgerufen (statt der Taste "store" des CYD) und schreibt nur bei Änderung,
 * um den Flash zu schonen.
 */
static void saveStartSettings()
{
  prefs.begin("SETTINGS");
  if (prefs.getInt("STATION", -1) != currentStation) prefs.putInt("STATION", currentStation);
  if (prefs.getFloat("VOLUME", -1.0f) != currentVolume) prefs.putFloat("VOLUME", currentVolume);
  prefs.end();
}

/** Titel für die Webseite merken (andere Task liest ihn, daher mit Mutex). */
static void setWebTitle(const char *s)
{
  xSemaphoreTake(stationMutex, portMAX_DELAY);
  copyStr(webStatus.title, s, sizeof(webStatus.title));
  xSemaphoreGive(stationMutex);
}


// ============================================================================
//  MQTT: Verbindung und Statusmeldungen
// ============================================================================

/** Veröffentlicht, sofern verbunden (Status standardmäßig retained). */
static void mqttPub(const char *topic, const char *payload, bool retain = true)
{
  if (client.connected()) client.publish(topic, payload, retain);
}

static void pubPower()  { mqttPub(T.powerState, power ? "ON" : "OFF"); }
static void pubMute()   { mqttPub(T.muteState,  mute  ? "ON" : "OFF"); }

/** Lautstärke 0.0 .. 1.0 als "0" .. "100". */
static void pubVolume(float v)
{
  char buf[8];
  snprintf(buf, sizeof(buf), "%d", (int)lroundf(v * 100));
  mqttPub(T.volumeState, buf);
}

/** Aktueller Sender als Eintrag der Auswahlliste. */
static void pubStation()
{
  char label[STATION_NAME_LEN + 8];
  if (stationValid(currentStation)) stationLabel(currentStation, label, sizeof(label));
  else                              copyStr(label, "-", sizeof(label));
  mqttPub(T.stationState, label);
}

/** Name und URL eines Senderspeichers (für die HA-Textfelder). */
static void pubSlot(int i)
{
  char t[TOPIC_LEN];
  slotTopic(t, sizeof(t), i, "name", false); mqttPub(t, stations[i].name);
  slotTopic(t, sizeof(t), i, "url",  false); mqttPub(t, stations[i].url);
}

static void pubDiagnostics()
{
  char buf[16];
  mqttPub(T.ip, WiFi.localIP().toString().c_str());
  snprintf(buf, sizeof(buf), "%d", WiFi.RSSI());
  mqttPub(T.rssi, buf);
}

static void publishAllStates()
{
  pubPower();
  pubMute();
  pubVolume(currentVolume);
  pubStation();
  for (int i = 0; i < NUM_STATIONS; i++) pubSlot(i);
  pubDiagnostics();
  mqttPub(T.resetReason, resetReasonText());
}

/**
 * Ein Verbindungsversuch zum MQTT-Broker (Client-ID = deviceUid, Last Will
 * "offline"). Bei Erfolg werden die Befehls-Topics abonniert; Discovery und
 * Status sendet danach loop().
 */
static bool tryMqttConnect()
{
  if (mqttCfg.host[0] == '\0') return false;   // MQTT nicht eingerichtet

  log_it("MQTT verbinden mit %s:%u als %s ...", mqttCfg.host, mqttCfg.port, deviceUid);
  bool ok = client.connect(deviceUid,
                           mqttCfg.user[0] ? mqttCfg.user : nullptr,
                           mqttCfg.pass[0] ? mqttCfg.pass : nullptr,
                           T.avail, 0, true, "offline");
  if (!ok)
  {
    log_it("MQTT-Verbindung fehlgeschlagen, Status %d", client.state());
    return false;
  }

  log_it("MQTT verbunden, Basis-Topic %s", nodeId);
  client.publish(T.avail, "online", true);
  haSubscribe(client);
  haDiscoveryPending = true;
  // Nach dem Abonnieren liefert der Broker "retained" Nachrichten noch einmal.
  // Befehle darunter sollen das Radio nicht umschalten.
  mqttIgnoreUntil = millis() + MQTT_IGNORE_TIME;
  return true;
}

/** Stellt eine abgerissene MQTT-Verbindung wieder her (max. alle 10 s ein Versuch). */
static void mqttReconnectIfNeeded()
{
  static unsigned long lastAttempt = 0;

  if (mqttCfg.host[0] == '\0' || client.connected()) return;

  unsigned long now = millis();
  if (lastAttempt != 0 && now - lastAttempt < MQTT_RETRY_INTERVAL) return;
  lastAttempt = now;
  tryMqttConnect();
}


// ============================================================================
//  Wiedergabe und Senderwahl
// ============================================================================

/**
 * Startet die Audio-Kette und spielt den Senderspeicher station mit der
 * angegebenen Lautstärke ab. Leere Speicher werden nicht gestartet.
 */
void startPlaying(int station, float loudness)
{
  pubVolume(loudness);
  pubMute();

  if (!stationValid(station))
  {
    log_it("Speicher %d ist leer", station + 1);
    return;
  }

  if (audioRunning) stopPlaying();   // nie zweimal begin() ohne end()
  setStage(ST_STREAM_START);
  setWebTitle("");
  i2s.begin(config);
  mono.begin();
  dec.begin();
  volume.begin(config);
  volume.setVolume(mute ? 0 : loudness);
  url.begin(stations[station].url, "audio/mp3");
  audioRunning   = true;
  streamLastData = millis();         // Stream-Überwachung ab jetzt
}

/**
 * Stoppt Stream, Decoder und I2S-Ausgabe.
 * Nur wenn die Kette läuft: AudioTools 0.9.6 setzt den I2S-Kanal in end()
 * nicht auf NULL; ein zweites end() gibt ihn noch einmal frei -> Absturz.
 */
void stopPlaying()
{
  if (!audioRunning) return;
  audioRunning = false;
  setStage(ST_STREAM_STOP);
  url.end();
  volume.end();
  dec.end();
  mono.end();
  i2s.end();
}

/** Übernimmt currentStation: neuen Stream starten (falls an) und melden. */
static void switchToCurrentStation()
{
  streamRetries = 0;
  streamFailed  = false;
  if (power)
  {
    stopPlaying();
    startPlaying(currentStation, currentVolume);
  }
  log_it("Sender: %d %s", currentStation + 1, stations[currentStation].name);
  pubStation();
}

/** Setzt currentStation auf s (falls gültig) und schaltet um. */
static void selectStation(int s)
{
  if (s < 0) return;
  currentStation = s;
  switchToCurrentStation();
}

static void nextStation() { selectStation(stepStation(currentStation, +1)); }
static void prevStation() { selectStation(stepStation(currentStation, -1)); }

/** Ein- oder Ausschalten (Taste, Webseite und MQTT). */
static void setPower(bool on)
{
  if (on == power) { pubPower(); return; }
  power = on;
  if (on)
  {
    streamRetries = 0;
    streamFailed  = false;
    startPlaying(currentStation, currentVolume);
  }
  else
  {
    stopPlaying();
    saveStartSettings();             // beim nächsten Einschalten so weiter
    setWebTitle("");
    mqttPub(T.title,  "");
    mqttPub(T.stream, "");
  }
  showPowerLed();
  pubPower();
}

/** Stummschalten bzw. Stummschaltung aufheben (Lautstärke bleibt gespeichert). */
static void setMute(bool on)
{
  mute = on;
  volume.setVolume(on ? 0 : currentVolume);
  pubMute();
}

/** Neue Lautstärke 0.0 .. 1.0; hebt eine Stummschaltung auf. */
static void setVolumeLevel(float vol)
{
  if (vol < 0) vol = 0;
  if (vol > 1) vol = 1;
  currentVolume = vol;               // bleibt beim Senderwechsel erhalten
  volume.setVolume(vol);
  if (mute)
  {
    mute = false;
    pubMute();
  }
  pubVolume(vol);
}

/**
 * Nach einer Änderung der Senderspeicher: sichern, an HA melden und die
 * Wiedergabe anpassen.
 * @param changed     Bitmaske der geänderten Speicher (Name oder URL)
 * @param urlChanged  Bitmaske der Speicher mit geänderter URL
 */
static void stationsUpdated(uint16_t changed, uint16_t urlChanged)
{
  if (!changed) return;

  for (int i = 0; i < NUM_STATIONS; i++)
  {
    if (!(changed & (1 << i))) continue;
    saveStation(i);
    pubSlot(i);
  }
  if (client.connected()) haPublishStationSelect(client);   // neue Auswahlliste

  if (!stationValid(currentStation))
  {
    int s = firstValidStation();     // aktueller Speicher wurde geleert
    if (s >= 0) currentStation = s;
    switchToCurrentStation();
  }
  else if (urlChanged & (1 << currentStation))
  {
    switchToCurrentStation();        // neuer Stream für den laufenden Speicher
  }
  else
  {
    pubStation();                    // nur der Name hat sich geändert
  }
}

/** Ändert Name oder URL eines Speichers (aus Home Assistant). */
static void updateSlot(int i, const char *field, const char *value)
{
  bool isName = strcmp(field, "name") == 0;
  bool isUrl  = strcmp(field, "url")  == 0;
  if (!isName && !isUrl) return;

  xSemaphoreTake(stationMutex, portMAX_DELAY);
  if (isName) copyStr(stations[i].name, value, sizeof(stations[i].name));
  else        copyStr(stations[i].url,  value, sizeof(stations[i].url));
  xSemaphoreGive(stationMutex);

  stationsUpdated(1 << i, isUrl ? (1 << i) : 0);
}

/**
 * Kopiert Audiodaten und überwacht dabei den Stream. Bleiben die Daten
 * STREAM_STALL_MS lang aus (Server weg, WLAN-Aussetzer), wird der Stream neu
 * aufgebaut. Nach STREAM_MAX_RETRIES Fehlversuchen gibt das Radio auf, bis
 * ein Sender gewählt oder aus- und eingeschaltet wird.
 */
static void copyAndWatchStream()
{
  if (!power || streamFailed || !stationValid(currentStation)) return;

  if (copier.copy() > 0)
  {
    streamLastData = millis();
    streamRetries  = 0;
    return;
  }

  if (millis() - streamLastData < STREAM_STALL_MS) return;

  if (streamRetries < STREAM_MAX_RETRIES)
  {
    streamRetries++;
    log_it("Stream: seit %lu ms keine Daten, Neustart %d/%d",
           STREAM_STALL_MS, streamRetries, STREAM_MAX_RETRIES);
    stopPlaying();
    startPlaying(currentStation, currentVolume);   // setzt streamLastData
  }
  else
  {
    Serial.println("Stream: Sender nicht erreichbar, aufgegeben");
    streamFailed = true;
    stopPlaying();
    setWebTitle("Sender nicht erreichbar");
    mqttPub(T.title, "Sender nicht erreichbar");
  }
}


// ============================================================================
//  Callbacks
// ============================================================================

/**
 * Wird vom MQTT-Client für jede empfangene Nachricht aufgerufen (aus loop()).
 * Topic und Payload werden zuerst kopiert: PubSubClient benutzt denselben
 * Puffer auch zum Senden, ein publish() würde sie sonst überschreiben.
 */
void receivedCallback(char *topic, byte *payload, unsigned int length)
{
  char t[TOPIC_LEN + 16];
  char msg[STATION_URL_LEN + 1];
  copyStr(t, topic, sizeof(t));
  unsigned int n = (length < sizeof(msg) - 1) ? length : sizeof(msg) - 1;
  memcpy(msg, payload, n);
  msg[n] = '\0';

  auto is = [&t](const char *other) { return strcmp(t, other) == 0; };

  log_it("MQTT <- %s = %s", t, msg);

  // Home Assistant wurde (neu) gestartet -> alles neu anmelden
  if (is(HA_STATUS_TOPIC))
  {
    if (strcmp(msg, "online") == 0) haDiscoveryPending = true;
    return;
  }

  // Kurz nach dem Verbinden: retained Befehle verwerfen
  if ((long)(millis() - mqttIgnoreUntil) < 0)
  {
    log_it("         *** ignoriert ***");
    return;
  }

  if (is(T.powerSet))
  {
    if (strcmp(msg, "ON")  == 0) setPower(true);
    if (strcmp(msg, "OFF") == 0) setPower(false);
  }
  else if (is(T.muteSet))
  {
    if (strcmp(msg, "ON")  == 0) setMute(true);
    if (strcmp(msg, "OFF") == 0) setMute(false);
  }
  else if (is(T.volumeSet))
  {
    setVolumeLevel(atof(msg) / 100.0f);
  }
  else if (is(T.stationSet))
  {
    int s = stationFromLabel(msg);
    if (s >= 0) selectStation(s);
    else        pubStation();         // unbekannt: HA auf den echten Wert zurücksetzen
  }
  else if (is(T.nextPress))
  {
    nextStation();
  }
  else if (is(T.prevPress))
  {
    prevStation();
  }
  else
  {
    // <base>/slot/<nr>/<feld>/set
    size_t pl = strlen(T.slotPrefix);
    int    nr;
    char   field[8];
    if (strncmp(t, T.slotPrefix, pl) == 0 &&
        sscanf(t + pl, "%d/%7[^/]/set", &nr, field) == 2 &&
        nr >= 1 && nr <= NUM_STATIONS)
    {
      updateSlot(nr - 1, field, msg);
    }
  }
}

/**
 * Wird von ICYStream aufgerufen, wenn neue Metadaten im Stream ankommen.
 * Titel ("Interpret - Titel") und Stream-Name gehen an MQTT und die Webseite.
 */
void cbMetaData(MetaDataType info, const char *str, int len)
{
  switch (info)
  {
    case MetaDataType::Title:
    {
      String data(str);
      data.trim();
      log_it("Titel: %s", data.c_str());
      setWebTitle(data.c_str());
      mqttPub(T.title, data.c_str());
      break;
    }
    case MetaDataType::Name:
      log_it("Stream: %s", str);
      mqttPub(T.stream, str);
      break;

    default:
      break;
  }
}


// ============================================================================
//  Eingaben der Webseite übernehmen
// ============================================================================

/**
 * Übernimmt in loop() die Eingaben der Webseite (WebConfig.cpp), deren
 * Handler in einem anderen Task laufen.
 */
static void processWebRequests()
{
  // Bedienung
  int c = webReq.cmdPower;
  if (c >= 0) { webReq.cmdPower = -1; setPower(c == 2 ? !power : c == 1); }
  c = webReq.cmdMute;
  if (c >= 0) { webReq.cmdMute = -1; setMute(c == 2 ? !mute : c == 1); }
  c = webReq.cmdStep;
  if (c != 0) { webReq.cmdStep = 0; if (c > 0) nextStation(); else prevStation(); }
  c = webReq.cmdVolume;
  if (c >= 0) { webReq.cmdVolume = -1; setVolumeLevel(c / 100.0f); }

  // Senderspeicher
  if (webReq.stationsChanged)
  {
    uint16_t changed = 0, urlChanged = 0;
    xSemaphoreTake(stationMutex, portMAX_DELAY);
    webReq.stationsChanged = false;
    for (int i = 0; i < NUM_STATIONS; i++)
    {
      const Station &p = webReq.pendingStations[i];
      if (strcmp(p.name, stations[i].name) != 0) changed |= 1 << i;
      if (strcmp(p.url,  stations[i].url)  != 0) { changed |= 1 << i; urlChanged |= 1 << i; }
      stations[i] = p;
    }
    xSemaphoreGive(stationMutex);
    stationsUpdated(changed, urlChanged);
  }

  // Speicher abspielen (schaltet bei Bedarf ein)
  int s = webReq.playSlot;
  if (s >= 0)
  {
    webReq.playSlot = -1;
    if (stationValid(s))
    {
      currentStation = s;
      if (power) switchToCurrentStation();
      else       { pubStation(); setPower(true); }
    }
  }

  // MQTT-Zugang / Gerätename: speichern und neu starten
  if (webReq.mqttChanged)
  {
    webReq.mqttChanged = false;
    mqttCfg = webReq.pendingMqtt;
    saveMqttConfig();
    restartAt = millis() + 1500;
  }

  // WLAN-Daten löschen und neu starten (-> StreamPlayer-Setup)
  if (webReq.wifiReset)
  {
    webReq.wifiReset = false;
    prefs.begin("credentials");
    prefs.clear();
    prefs.end();
    restartAt = millis() + 1500;
  }

  if (restartAt && (long)(millis() - restartAt) >= 0)
  {
    if (client.connected())
    {
      client.publish(T.avail, "offline", true);
      client.disconnect();
    }
    ESP.restart();
  }

  // Anzeige auf der Webseite
  webStatus.mqttConnected  = client.connected();
  webStatus.power          = power;
  webStatus.mute           = mute;
  webStatus.currentStation = currentStation;
  webStatus.volume         = (int)lroundf(currentVolume * 100);
}

/**
 * Taste BOOT: schaltet beim Loslassen um (entprellt, ohne loop() anzuhalten).
 */
static void handleButton()
{
  static bool          lastRaw    = HIGH;
  static bool          stable     = HIGH;
  static unsigned long lastChange = 0;

  bool raw = digitalRead(BUTTON_PIN);
  if (raw != lastRaw) { lastRaw = raw; lastChange = millis(); }
  if (millis() - lastChange < BUTTON_DEBOUNCE_MS || raw == stable) return;

  stable = raw;
  if (stable == HIGH)                // losgelassen
  {
    log_it("Taste");
    setPower(!power);
  }
}


// ============================================================================
//  setup() und loop()
// ============================================================================

void setup()
{
  captureLastStage();               // vor allem anderen: wo hing loop() vor dem Neustart?
  pinMode(BUTTON_PIN, INPUT_PULLUP);
  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, HIGH);      // LED aus
  Serial.begin(115200);
  delay(500);                       // USB-CDC kurz Zeit geben

  loadConfig();                     // Senderspeicher, MQTT, Gerätename
  buildTopics();
  loadStartSettings();              // Sender und Lautstärke beim Einschalten
  if (!stationValid(currentStation))
  {
    int s = firstValidStation();
    currentStation = s >= 0 ? s : 0;
  }
  restoreRuntimeState();            // nach Absturz/Neustart: vorherigen Zustand übernehmen

  ESP32AutoConnect ac(server, prefs, hostName);
  ac.autoConnect();                 // WLAN verbinden (ggf. Portal, wartet)
  WiFi.setSleep(false);             // kein Modem-Sleep: gleichmäßiger Datenfluss beim Streamen
  initWebConfig(server);            // Webseite http://<IP>/
  Serial.printf("Webseite: http://%s/  MQTT-Basis: %s  Letzter Neustart: %s\n",
                WiFi.localIP().toString().c_str(), nodeId, resetReasonText());

  // MQTT: ein Verbindungsversuch, danach übernimmt loop() das Wiederverbinden
  client.setServer(mqttCfg.host, mqttCfg.port);
  client.setBufferSize(MQTT_BUFFER_SIZE);
  client.setSocketTimeout(5);       // max. 5 s warten (Standard 15 s)
  client.setCallback(receivedCallback);
  tryMqttConnect();

  // Audio vorbereiten. Nach dem Einschalten ist power == false (aus);
  // nach einem Absturz/Neustart ggf. true, dann spielt der Sender sofort.
  AudioLogger::instance().begin(Serial, AudioLogger::Error);
  url.setMetadataCallback(cbMetaData);
  config = i2s.defaultConfig(TX_MODE);
  config.pin_bck         = I2S_BCKL;
  config.pin_ws          = I2S_WSEL;
  config.pin_data        = I2S_DOUT;
  config.channels        = 2;       // MonoOutput liefert immer 2 gleiche Kanäle
  config.bits_per_sample = 16;
  if (power) startPlaying(currentStation, currentVolume);
  showPowerLed();

  mqttIgnoreUntil = millis() + MQTT_IGNORE_TIME;   // retained Befehle beim Start verwerfen

  // Watchdog erst jetzt: WLAN-Portal und Verbindungsaufbau dürfen dauern
  initWatchdog();
}


void loop()
{
  unsigned long now = millis();

  setStage(ST_BUTTON);
  handleButton();

  // Jede Minute: IP und WLAN-Signal an HA
  static unsigned long lastDiag = 0;
  if (now - lastDiag >= DIAG_INTERVAL)
  {
    lastDiag = now;
    pubDiagnostics();
    log_it("Heap frei %u, größter Block %u, minimal %u",
           ESP.getFreeHeap(), ESP.getMaxAllocHeap(), ESP.getMinFreeHeap());
  }

  // Audiodaten vom Stream zum Decoder kopieren
  setStage(ST_STREAM_READ);
  copyAndWatchStream();

  // MQTT: Verbindung halten und eingehende Nachrichten verarbeiten
  setStage(ST_MQTT_CONNECT);
  mqttReconnectIfNeeded();
  setStage(ST_MQTT_LOOP);
  client.loop();
  if (haDiscoveryPending && client.connected())
  {
    setStage(ST_DISCOVERY);
    haDiscoveryPending = false;
    haPublishDiscovery(client);
    publishAllStates();
  }

  // Eingaben der Webseite
  setStage(ST_WEB);
  processWebRequests();

  // Watchdog zurücksetzen
  saveRuntimeState();
  esp_task_wdt_reset();
}
