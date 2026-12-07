/**
 * Datei        ESP32AutoConnect.cpp
 *
 * Autor        2024-09-18 Charles Geiser (https://www.dodeka.ch)
 *              2026-12    Erweitert für CYD_InternetRadio (Radio Lala) und
 *                         für StreamPlayerHA ohne Display angepasst
 *
 * Zweck        WLAN verbinden. Fehlen die Zugangsdaten oder klappt die
 *              Verbindung nicht, startet ein offener Access Point
 *              "StreamPlayer-Setup". Auf http://192.168.4.1 werden WLAN,
 *              Gerätename und MQTT-Zugang eingegeben und im Flash gespeichert,
 *              danach startet das Gerät neu.
 *
 * Ablauf       - Mit gespeicherten WLAN-Daten bis zu 3 Verbindungsversuche à
 *                20 s, bevor das Portal startet. Ein einzelner Aussetzer
 *                (Router startet neu) schickt das Gerät so nicht ins Portal.
 *              - Das Portal gibt nach 5 Minuten ohne Eingabe auf und startet
 *                neu, damit das Gerät nach einem WLAN-Ausfall nicht für immer
 *                im Portal hängen bleibt. Ohne gespeicherte Daten wartet es.
 *              - Leeres MQTT-Passwort bzw. leerer Gerätename im Portal =
 *                bisherigen Wert behalten.
 *              - Ohne Display gehen alle Hinweise an Serial (115200 Baud).
 *
 * Vorbilder    https://github.com/alanswx/ESPAsyncWiFiManager
 *              https://randomnerdtutorials.com/esp32-wi-fi-manager-asyncwebserver
 *              https://github.com/aliffathoni/ESPAutoWifi
 */
#include "ESP32AutoConnect.h"
#include "query.h"
#include "Config.h"   // MQTT-Einstellungen, die im Portal mit abgefragt werden

const bool RW_MODE = false;
const bool RO_MODE = true;

const int           WLAN_CONNECT_ATTEMPTS   = 3;        // Versuche vor dem Portal
const unsigned long WLAN_CONNECT_TIMEOUT_MS = 20000;    // je Versuch
const unsigned long PORTAL_TIMEOUT_MS       = 300000;   // Portal max. 5 min, dann Neustart


/** Liest die gespeicherten WLAN-Daten. true, wenn SSID und Passwort da sind. */
bool ESP32AutoConnect::credentialsAreAvailable()
{
  _prefs.begin("credentials", RO_MODE);
  _ssid     = _prefs.getString("ssid", "");
  _password = _prefs.getString("password", "");
  _prefs.end();
  return _ssid != "" && _password != "";
}

/** Löscht die gespeicherten WLAN-Daten. */
void ESP32AutoConnect::clearCredentials()
{
  _prefs.begin("credentials", RW_MODE);
  _prefs.clear();
  _prefs.end();
}

/** Ein Verbindungsversuch. true, wenn das WLAN steht. */
bool ESP32AutoConnect::weAreConnectedToWLAN(String ssid, String password)
{
  WiFi.setHostname(_hostname.c_str());   // Hostname vor dem Verbinden setzen
  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid, password);
  return WiFi.waitForConnectResult(WLAN_CONNECT_TIMEOUT_MS) == WL_CONNECTED;
}

/** Sucht WLANs und baut daraus die Auswahlliste der Portalseite. */
String ESP32AutoConnect::composeNetworkList()
{
  String networks = "";
  int n = WiFi.scanNetworks();
  for (int i = 0; i < n; i++)
  {
    // Der Name wird HTML-sicher eingesetzt (z.B. "&" im WLAN-Namen)
    String s = WiFi.SSID(i);
    s.replace("&", "&amp;"); s.replace("<", "&lt;"); s.replace(">", "&gt;");
    networks += "<option value=\"" + String(i) + "\">" + s + "</option>";
  }
  return networks;
}

/**
 * Startet den Access Point und die Portalseite. Nach dem Absenden werden
 * WLAN- und MQTT-Daten gespeichert und das Gerät startet neu.
 */
void ESP32AutoConnect::requestCredentialsAndRestart()
{
  Preferences &pr = _prefs;
  String      &hn = _hostname;
  WiFi.disconnect();
  WiFi.mode(WIFI_AP_STA);                 // AP + Station, damit die WLAN-Suche geht
  WiFi.softAP(_apSSID.c_str(), NULL);
  Serial.printf("Einrichtung: mit dem WLAN %s verbinden und http://%s aufrufen\n",
                _apSSID.c_str(), WiFi.softAPIP().toString().c_str());

  String query = query0;
  query.replace("{n}", composeNetworkList());

  // Gespeicherte MQTT-Einstellungen vorbelegen (HTML-sicher)
  auto esc = [](const char *s)
  {
    String v(s);
    v.replace("&", "&amp;"); v.replace("\"", "&quot;"); v.replace("<", "&lt;"); v.replace(">", "&gt;");
    return v;
  };
  query.replace("{dn}", esc(mqttCfg.devName));
  query.replace("{mh}", esc(mqttCfg.host));
  query.replace("{mp}", String(mqttCfg.port));
  query.replace("{mu}", esc(mqttCfg.user));

  _server.on("/", HTTP_GET, [query](AsyncWebServerRequest *request)
  {
    request->send(200, "text/html; charset=utf-8", query);
  });

  _server.on("/get", HTTP_GET, [&pr, hn](AsyncWebServerRequest *request)
  {
    String ssid, password;
    if (request->hasParam("ssid"))
    {
      int index = request->getParam("ssid")->value().toInt();
      ssid = WiFi.SSID(index);
    }
    if (request->hasParam("password"))
    {
      password = request->getParam("password")->value();
    }

    pr.begin("credentials", RW_MODE);
    pr.putString("ssid", ssid);
    pr.putString("password", password);
    pr.end();

    // MQTT-Einstellungen (leeres Passwort / leerer Name = unverändert)
    auto take = [request](const char *name, char *dst, size_t len, bool keepIfEmpty)
    {
      if (!request->hasParam(name)) return;
      String v = request->getParam(name)->value();
      v.trim();
      if (keepIfEmpty && v.length() == 0) return;
      copyStr(dst, v.c_str(), len);
    };
    take("devname",   mqttCfg.devName, sizeof(mqttCfg.devName), true);
    take("mqtt_host", mqttCfg.host,    sizeof(mqttCfg.host),    false);
    take("mqtt_user", mqttCfg.user,    sizeof(mqttCfg.user),    false);
    take("mqtt_pass", mqttCfg.pass,    sizeof(mqttCfg.pass),    true);
    if (request->hasParam("mqtt_port"))
    {
      long p = request->getParam("mqtt_port")->value().toInt();
      mqttCfg.port = (p > 0 && p < 65536) ? (uint16_t)p : 1883;
    }
    saveMqttConfig();

    String ssidHtml = ssid;
    ssidHtml.replace("&", "&amp;"); ssidHtml.replace("<", "&lt;");
    request->send(200, "text/html; charset=utf-8",
                  "<meta charset=\"UTF-8\">Gespeichert. Das Gerät startet neu und verbindet sich mit dem WLAN "
                  + ssidHtml + ".<br>Danach ist es unter http://" + hn + "/ bzw. seiner IP-Adresse erreichbar.");
    delay(3000);
    ESP.restart();
  });

  _server.begin();
}

/**
 * Verbindet mit dem gespeicherten WLAN oder startet das Portal. Kehrt erst
 * zurück, wenn das WLAN steht (oder startet nach dem Portal-Timeout neu).
 */
void ESP32AutoConnect::autoConnect()
{
  bool notConnected    = true;
  bool haveCredentials = credentialsAreAvailable();

  if (haveCredentials)
  {
    for (int attempt = 1; attempt <= WLAN_CONNECT_ATTEMPTS && notConnected; attempt++)
    {
      if (weAreConnectedToWLAN(_ssid, _password))
      {
        Serial.printf("WLAN %s verbunden, Hostname %s, IP %s\n", WiFi.SSID().c_str(),
                      WiFi.getHostname(), WiFi.localIP().toString().c_str());
        notConnected = false;
      }
      else
      {
        Serial.printf("WLAN %s: keine Verbindung (Versuch %d/%d)\n", _ssid.c_str(), attempt, WLAN_CONNECT_ATTEMPTS);
        WiFi.disconnect();
        delay(2000);
      }
    }
    if (notConnected)
    {
      Serial.printf("Keine Verbindung mit dem gespeicherten WLAN %s\n", _ssid.c_str());
      requestCredentialsAndRestart();
    }
  }
  else
  {
    Serial.println("Keine WLAN-Zugangsdaten gespeichert");
    requestCredentialsAndRestart();
  }
  if (notConnected) Serial.println("WLAN-Einrichtungsportal StreamPlayer-Setup aktiv (http://192.168.4.1)");

  // Warten, bis im Portal gespeichert wird (das startet neu). Mit gespeicherten
  // WLAN-Daten höchstens PORTAL_TIMEOUT_MS, dann Neustart und neuer Versuch.
  unsigned long portalStart = millis();
  while (notConnected)
  {
    delay(100);
    if (haveCredentials && millis() - portalStart > PORTAL_TIMEOUT_MS)
    {
      Serial.println("Portal ohne Eingabe: Neustart, neuer Verbindungsversuch");
      ESP.restart();
    }
  }
}
