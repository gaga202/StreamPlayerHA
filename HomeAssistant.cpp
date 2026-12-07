/**
 * Datei        HomeAssistant.cpp
 *
 * Zweck        Aufbau der MQTT-Topics und Anmeldung aller Entitäten bei
 *              Home Assistant per MQTT-Discovery (siehe HomeAssistant.h).
 *
 *              Die Discovery-Nachrichten werden mit ArduinoJson erzeugt
 *              (verkürzte Schlüssel wie "stat_t", "cmd_t" sparen Platz).
 *              PubSubClient braucht dafür einen grösseren Puffer:
 *              client.setBufferSize(MQTT_BUFFER_SIZE) im Sketch.
 *
 *              Alle Funktionen hier werden nur aus loop() aufgerufen und
 *              lesen stations[] daher ohne Mutex.
 */
#include "HomeAssistant.h"
#include "Config.h"
#include <WiFi.h>
#include <ArduinoJson.h>

Topics T;
const char HA_STATUS_TOPIC[] = "homeassistant/status";

static const char FW_VERSION[] = "1.0";


void buildTopics()
{
  auto mk = [](char *dst, const char *suffix)
  {
    snprintf(dst, TOPIC_LEN, "%s/%s", nodeId, suffix);
  };
  mk(T.avail,        "availability");
  mk(T.powerSet,     "power/set");    mk(T.powerState,   "power/state");
  mk(T.volumeSet,    "volume/set");   mk(T.volumeState,  "volume/state");
  mk(T.muteSet,      "mute/set");     mk(T.muteState,    "mute/state");
  mk(T.stationSet,   "station/set");  mk(T.stationState, "station/state");
  mk(T.nextPress,    "next/press");   mk(T.prevPress,    "prev/press");
  mk(T.bellPress,    "bell/press");
  mk(T.title,        "title/state");  mk(T.stream,       "stream/state");
  mk(T.ip,           "ip/state");     mk(T.rssi,         "rssi/state");
  mk(T.resetReason,  "reset/state");
  mk(T.slotPrefix,   "slot/");
}

void slotTopic(char *buf, size_t len, int i, const char *field, bool set)
{
  snprintf(buf, len, "%s%d/%s/%s", T.slotPrefix, i + 1, field, set ? "set" : "state");
}

void haSubscribe(PubSubClient &c)
{
  char t[TOPIC_LEN];
  snprintf(t, sizeof(t), "%s/+/set", nodeId);      c.subscribe(t);   // power, volume, mute, station
  snprintf(t, sizeof(t), "%s/+/press", nodeId);    c.subscribe(t);   // next, prev, bell
  snprintf(t, sizeof(t), "%s+/+/set", T.slotPrefix); c.subscribe(t);  // slot/<n>/<feld>/set
  c.subscribe(HA_STATUS_TOPIC);
}


// --- Labels der Senderauswahl -------------------------------------------------

void stationLabel(int i, char *buf, size_t len)
{
  const char *nm = stations[i].name;
  if (nm[0] == '\0')
  {
    snprintf(buf, len, "Sender %d", i + 1);
    return;
  }
  for (int j = 0; j < i; j++)
  {
    if (stationValid(j) && strcmp(stations[j].name, nm) == 0)
    {
      snprintf(buf, len, "%s (%d)", nm, i + 1);   // doppelter Name
      return;
    }
  }
  copyStr(buf, nm, len);
}

int stationFromLabel(const char *label)
{
  char b[STATION_NAME_LEN + 8];
  for (int i = 0; i < NUM_STATIONS; i++)
  {
    if (!stationValid(i)) continue;
    stationLabel(i, b, sizeof(b));
    if (strcmp(b, label) == 0) return i;
  }
  return -1;
}


// --- Discovery ----------------------------------------------------------------

/**
 * Ergänzt die gemeinsamen Felder (ID, Verfügbarkeit, Gerät) und sendet die
 * Konfiguration einer Entität retained an
 * homeassistant/<component>/<deviceUid>/<object>/config.
 */
static void publishConfig(PubSubClient &c, const char *component, const char *object, JsonDocument &d)
{
  char uid[48];
  snprintf(uid, sizeof(uid), "%s_%s", deviceUid, object);
  d["uniq_id"]         = uid;
  d["has_entity_name"] = true;
  d["avty_t"]          = T.avail;

  JsonObject dev = d["dev"].to<JsonObject>();
  dev["ids"].add(deviceUid);
  dev["name"] = mqttCfg.devName;
  dev["mf"]   = "DIY";
  dev["mdl"]  = "ESP32-C3 SuperMini Internetradio";
  dev["sw"]   = FW_VERSION;
  char cu[40];
  snprintf(cu, sizeof(cu), "http://%s/", WiFi.localIP().toString().c_str());
  dev["cu"]   = cu;                       // Link "Besuchen" -> Konfigurationsseite

  char topic[96];
  snprintf(topic, sizeof(topic), "homeassistant/%s/%s/%s/config", component, deviceUid, object);

  static char buf[1100];
  size_t n = serializeJson(d, buf, sizeof(buf));
  c.publish(topic, (const uint8_t *)buf, n, true);
}

static void configSwitch(PubSubClient &c, const char *object, const char *name,
                         const char *cmdT, const char *statT, const char *icon)
{
  JsonDocument d;
  d["name"]   = name;
  d["cmd_t"]  = cmdT;
  d["stat_t"] = statT;
  d["ic"]     = icon;
  publishConfig(c, "switch", object, d);
}

static void configButton(PubSubClient &c, const char *object, const char *name,
                         const char *cmdT, const char *icon)
{
  JsonDocument d;
  d["name"]  = name;
  d["cmd_t"] = cmdT;
  d["ic"]    = icon;
  publishConfig(c, "button", object, d);
}

static void configSensor(PubSubClient &c, const char *object, const char *name,
                         const char *statT, const char *icon, bool diagnostic)
{
  JsonDocument d;
  d["name"]   = name;
  d["stat_t"] = statT;
  if (icon) d["ic"] = icon;
  if (diagnostic) d["ent_cat"] = "diagnostic";
  publishConfig(c, "sensor", object, d);
}

void haPublishStationSelect(PubSubClient &c)
{
  JsonDocument d;
  d["name"]   = "Sender";
  d["cmd_t"]  = T.stationSet;
  d["stat_t"] = T.stationState;
  d["ic"]     = "mdi:radio";
  JsonArray ops = d["ops"].to<JsonArray>();
  char label[STATION_NAME_LEN + 8];
  for (int i = 0; i < NUM_STATIONS; i++)
  {
    if (!stationValid(i)) continue;
    stationLabel(i, label, sizeof(label));
    ops.add(label);                      // ArduinoJson kopiert den String
  }
  if (ops.size() == 0) ops.add("-");     // HA verlangt mindestens einen Eintrag
  publishConfig(c, "select", "station", d);
}

void haPublishDiscovery(PubSubClient &c)
{
  // Bedienung
  configSwitch(c, "power", "Ein/Aus", T.powerSet, T.powerState, "mdi:power");
  configSwitch(c, "mute",  "Stumm",   T.muteSet,  T.muteState,  "mdi:volume-off");
  {
    JsonDocument d;
    d["name"]         = "Lautstärke";
    d["cmd_t"]        = T.volumeSet;
    d["stat_t"]       = T.volumeState;
    d["min"]          = 0;
    d["max"]          = 100;
    d["step"]         = 1;
    d["mode"]         = "slider";
    d["unit_of_meas"] = "%";
    d["ic"]           = "mdi:volume-high";
    publishConfig(c, "number", "volume", d);
  }
  haPublishStationSelect(c);
  configButton(c, "next", "Nächster Sender",   T.nextPress, "mdi:skip-next");
  configButton(c, "prev", "Vorheriger Sender", T.prevPress, "mdi:skip-previous");
  configButton(c, "bell", "Türklingel",        T.bellPress, "mdi:bell-ring");

  // Anzeige
  configSensor(c, "title",  "Titel",      T.title,  "mdi:music-note",  false);
  configSensor(c, "stream", "Stream",     T.stream, "mdi:radio-tower", false);
  configSensor(c, "ip",     "IP-Adresse", T.ip,     "mdi:ip-network",  true);
  configSensor(c, "reset",  "Letzter Neustart", T.resetReason, "mdi:restart", true);
  {
    JsonDocument d;
    d["name"]         = "WLAN-Signal";
    d["stat_t"]       = T.rssi;
    d["dev_cla"]      = "signal_strength";
    d["unit_of_meas"] = "dBm";
    d["stat_cla"]     = "measurement";
    d["ent_cat"]      = "diagnostic";
    publishConfig(c, "sensor", "rssi", d);
  }

  // Senderspeicher bearbeiten (Bereich "Konfiguration" der Geräteseite)
  char name[32], obj[16], cmdT[TOPIC_LEN], statT[TOPIC_LEN];
  for (int i = 0; i < NUM_STATIONS; i++)
  {
    for (int f = 0; f < 2; f++)
    {
      const char *field = f == 0 ? "name" : "url";
      JsonDocument d;
      snprintf(name, sizeof(name), "Speicher %d %s", i + 1, f == 0 ? "Name" : "URL");
      snprintf(obj,  sizeof(obj),  "slot%d_%s", i + 1, field);
      slotTopic(cmdT,  sizeof(cmdT),  i, field, true);
      slotTopic(statT, sizeof(statT), i, field, false);
      d["name"]    = name;
      d["cmd_t"]   = cmdT;
      d["stat_t"]  = statT;
      d["min"]     = 0;
      d["max"]     = f == 0 ? STATION_NAME_LEN : STATION_URL_LEN;
      d["ent_cat"] = "config";
      d["ic"]      = f == 0 ? "mdi:rename-box" : "mdi:link";
      publishConfig(c, "text", obj, d);
    }
  }
}
