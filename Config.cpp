/**
 * Datei        Config.cpp
 *
 * Zweck        Laden und Speichern der Senderspeicher und der MQTT-
 *              Einstellungen im Flash (siehe Config.h).
 *
 *              Preferences-Namensräume:
 *                "stations"  n0..n9 = Name, u0..u9 = URL
 *                "mqtt"      host, port, user, pass, name
 */
#include "Config.h"
#include <Preferences.h>
#include <esp_mac.h>

Station           stations[NUM_STATIONS];
MqttConfig        mqttCfg;
char              nodeId[33];
char              hostName[33];
char              deviceUid[24];
SemaphoreHandle_t stationMutex = nullptr;

// --- Standardwerte beim allerersten Start ------------------------------------
// Vorbelegung der Senderspeicher; leere Einträge bleiben frei.
static const Station DEFAULT_STATIONS[NUM_STATIONS] =
{
  { "NDR1 Niedersachsen", "http://icecast.ndr.de/ndr/ndr1niedersachsen/hannover/mp3/128/stream.mp3" },
  { "NDR2 Niedersachsen", "http://icecast.ndr.de/ndr/ndr2/niedersachsen/mp3/128/stream.mp3" },
  { "ffn",                "http://player.ffn.de/ffn.mp3" },
  { "N-JOY",              "http://icecast.ndr.de/ndr/njoy/live/mp3/128/stream.mp3" },
  { "Radio BOB",          "http://streams.radiobob.de/live-nrw-mitte/mp3-128/streams.radiobob.de/" },
  { "1LIVE",              "http://wdr-1live-live.icecast.wdr.de/wdr/1live/live/mp3/128/stream.mp3" },
  { "WDR2",               "http://wdr-wdr2-bergischesland.icecast.wdr.de/wdr/wdr2/bergischesland/mp3/128/stream.mp3" },
  { "", "" },
  { "", "" },
  { "", "" },
};

// MQTT-Zugang bis zur ersten Eingabe im WLAN-Portal bzw. auf der Webseite.
//
// Die Werte unten sind PLATZHALTER. Normalerweise musst du hier nichts
// eintragen: Broker, Benutzer und Passwort werden beim ersten Start im
// WLAN-Portal (StreamPlayer-Setup) oder später auf der Webseite des Radios
// eingegeben und im Flash gespeichert. Diese Standardwerte gelten nur, solange
// im Flash noch keine MQTT-Einstellungen stehen.
//
// Wer die Daten fest einkompilieren möchte, trägt sie hier ein, z.B.
//   DEFAULT_MQTT_HOST = "192.168.1.10", DEFAULT_MQTT_USER = "mqtt_benutzer",
//   DEFAULT_MQTT_PASS = "geheim"
// (Zugangsdaten dann nicht veröffentlichen!).
//
// Ein leerer Broker bedeutet "ohne MQTT": Das Radio läuft dann ganz normal,
// versucht aber keine MQTT-Verbindung und meldet sich nicht bei Home Assistant.
static const char     DEFAULT_MQTT_HOST[] = "";            // Platzhalter: IP oder Name des Brokers
static const uint16_t DEFAULT_MQTT_PORT   = 1883;          // Standardport für MQTT ohne TLS
static const char     DEFAULT_MQTT_USER[] = "";            // Platzhalter: MQTT-Benutzer (leer = anonym)
static const char     DEFAULT_MQTT_PASS[] = "";            // Platzhalter: MQTT-Passwort
static const char     DEFAULT_DEV_NAME[]  = "StreamPlayer";   // Gerätename in HA, Basis für Topics und Hostname


void copyStr(char *dst, const char *src, size_t dstSize)
{
  if (dstSize == 0) return;
  strncpy(dst, src ? src : "", dstSize - 1);
  dst[dstSize - 1] = '\0';
}

/**
 * Leitet aus dem Gerätenamen ab:
 *   nodeId   nur a-z, 0-9 und '_'  (MQTT-Topics, HA-Objekt-IDs)
 *   hostName nur A-Z, a-z, 0-9 und '-' (WLAN-Hostname)
 */
void deriveNames()
{
  size_t n = 0, h = 0;
  for (const char *p = mqttCfg.devName; *p && n < sizeof(nodeId) - 1; p++)
  {
    char c = *p;
    if (isalnum((unsigned char)c))
    {
      nodeId[n++]   = tolower(c);
      hostName[h++] = c;
    }
    else if (n > 0 && nodeId[n - 1] != '_')
    {
      nodeId[n++]   = '_';
      hostName[h++] = '-';
    }
  }
  while (n > 0 && nodeId[n - 1] == '_') { n--; h--; }   // kein Trenner am Ende
  nodeId[n]   = '\0';
  hostName[h] = '\0';
  if (n == 0)
  {
    copyStr(nodeId,   "streamplayer", sizeof(nodeId));
    copyStr(hostName, "StreamPlayer", sizeof(hostName));
  }
}

void loadConfig()
{
  if (!stationMutex) stationMutex = xSemaphoreCreateMutex();

  // Eindeutige Geräte-ID aus der WLAN-MAC (letzte 3 Bytes)
  uint8_t mac[6];
  esp_read_mac(mac, ESP_MAC_WIFI_STA);
  snprintf(deviceUid, sizeof(deviceUid), "streamplayer_%02x%02x%02x", mac[3], mac[4], mac[5]);

  Preferences p;
  char key[4];

  // Senderspeicher; beim ersten Start mit den Standardwerten anlegen
  p.begin("stations");
  bool firstStart = !p.isKey("n0");
  for (int i = 0; i < NUM_STATIONS; i++)
  {
    if (firstStart)
    {
      stations[i] = DEFAULT_STATIONS[i];
      snprintf(key, sizeof(key), "n%d", i); p.putString(key, stations[i].name);
      snprintf(key, sizeof(key), "u%d", i); p.putString(key, stations[i].url);
    }
    else
    {
      snprintf(key, sizeof(key), "n%d", i); copyStr(stations[i].name, p.getString(key, "").c_str(), sizeof(stations[i].name));
      snprintf(key, sizeof(key), "u%d", i); copyStr(stations[i].url,  p.getString(key, "").c_str(), sizeof(stations[i].url));
    }
  }
  p.end();

  // MQTT
  p.begin("mqtt", true);
  copyStr(mqttCfg.host,    p.getString("host", DEFAULT_MQTT_HOST).c_str(), sizeof(mqttCfg.host));
  mqttCfg.port = p.getUShort("port", DEFAULT_MQTT_PORT);
  copyStr(mqttCfg.user,    p.getString("user", DEFAULT_MQTT_USER).c_str(), sizeof(mqttCfg.user));
  copyStr(mqttCfg.pass,    p.getString("pass", DEFAULT_MQTT_PASS).c_str(), sizeof(mqttCfg.pass));
  copyStr(mqttCfg.devName, p.getString("name", DEFAULT_DEV_NAME).c_str(),  sizeof(mqttCfg.devName));
  p.end();

  deriveNames();
}

void saveStation(int i)
{
  if (i < 0 || i >= NUM_STATIONS) return;
  Preferences p;
  char key[4];
  p.begin("stations");
  snprintf(key, sizeof(key), "n%d", i); p.putString(key, stations[i].name);
  snprintf(key, sizeof(key), "u%d", i); p.putString(key, stations[i].url);
  p.end();
}

void saveMqttConfig()
{
  Preferences p;
  p.begin("mqtt");
  p.putString("host", mqttCfg.host);
  p.putUShort("port", mqttCfg.port);
  p.putString("user", mqttCfg.user);
  p.putString("pass", mqttCfg.pass);
  p.putString("name", mqttCfg.devName);
  p.end();
  deriveNames();
}

bool stationValid(int i)
{
  return i >= 0 && i < NUM_STATIONS && stations[i].url[0] != '\0';
}

int firstValidStation()
{
  for (int i = 0; i < NUM_STATIONS; i++) if (stationValid(i)) return i;
  return -1;
}

int lastValidStation()
{
  for (int i = NUM_STATIONS - 1; i >= 0; i--) if (stationValid(i)) return i;
  return -1;
}

int stepStation(int from, int dir)
{
  // Ringförmig weitersuchen, leere Speicher überspringen
  for (int k = 1; k <= NUM_STATIONS; k++)
  {
    int i = ((from + dir * k) % NUM_STATIONS + NUM_STATIONS) % NUM_STATIONS;
    if (stationValid(i)) return i;
  }
  return stationValid(from) ? from : -1;
}
