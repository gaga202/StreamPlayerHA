/**
 * Datei        WebConfig.h
 *
 * Zweck        Webseite des StreamPlayers im Heimnetz (http://<IP>/):
 *              - Wiedergabe: Ein/Aus, Lautstärke, Stumm, Sender vor/zurück,
 *                laufender Titel (die Seite fragt alle 2 s /status ab)
 *              - 10 Senderspeicher bearbeiten und direkt abspielen
 *              - MQTT-Zugang und Gerätename ändern (danach Neustart)
 *              - WLAN-Zugangsdaten löschen (Neustart ins Einrichtungsportal
 *                StreamPlayer-Setup)
 *
 *              Die Handler laufen im Task des AsyncWebServers. Sie ändern
 *              selbst nichts an der Wiedergabe, sondern legen die Eingaben in
 *              webReq ab; loop() übernimmt sie (processWebRequests() im Sketch).
 */
#pragma once
#include <ESPAsyncWebServer.h>
#include "Config.h"

constexpr int WEB_TITLE_LEN = 128;   // max. Bytes des angezeigten Titels

struct WebRequests
{
  volatile bool stationsChanged = false;   // neue Werte in pendingStations
  volatile bool mqttChanged     = false;   // neue Werte in pendingMqtt -> Neustart
  volatile bool wifiReset       = false;   // WLAN-Daten löschen -> Neustart
  volatile int  playSlot        = -1;      // diesen Speicher abspielen
  volatile int  cmdPower        = -1;      // 0 = aus, 1 = ein, 2 = umschalten
  volatile int  cmdMute         = -1;      // 0 = aus, 1 = ein, 2 = umschalten
  volatile int  cmdStep         = 0;       // +1 nächster, -1 vorheriger Sender
  volatile int  cmdVolume       = -1;      // 0..100, -1 = keine Änderung
  volatile int  cmdBell         = -1;      // Türgong: 0 = Standardlautstärke, 1..100 = %
  Station    pendingStations[NUM_STATIONS];   // geschützt durch stationMutex
  MqttConfig pendingMqtt;
};

// Zustand für die Anzeige auf der Seite, wird von loop() gesetzt
struct WebStatus
{
  volatile bool mqttConnected  = false;
  volatile bool power          = false;
  volatile bool mute           = false;
  volatile int  currentStation = 0;
  volatile int  volume         = 0;          // 0..100
  char          title[WEB_TITLE_LEN] = "";   // geschützt durch stationMutex
};

extern WebRequests webReq;
extern WebStatus   webStatus;

void initWebConfig(AsyncWebServer &server);   // Routen anmelden und Server starten
