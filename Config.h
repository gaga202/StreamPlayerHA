/**
 * Datei        Config.h
 *
 * Zweck        Dauerhaft gespeicherte Einstellungen des Radios:
 *              - 10 Senderspeicher (Name und Stream-URL)
 *              - MQTT-Zugang und Gerätename
 *              Alles liegt im Flash (Preferences) und wird beim Start mit
 *              loadConfig() geladen.
 *
 *              Zugriff aus mehreren Tasks: Die Webseite läuft im Task des
 *              AsyncWebServers. Wer stations[] ausserhalb von loop() liest
 *              oder schreibt, muss stationMutex nehmen. loop() selbst ist der
 *              einzige Schreiber und darf ohne Mutex lesen.
 */
#pragma once
#include <Arduino.h>

constexpr int NUM_STATIONS     = 10;    // Anzahl Senderspeicher
constexpr int STATION_NAME_LEN = 32;    // max. Zeichen (Bytes) im Sendernamen
constexpr int STATION_URL_LEN  = 200;   // max. Zeichen (Bytes) in der Stream-URL

struct Station
{
  char name[STATION_NAME_LEN + 1];
  char url[STATION_URL_LEN + 1];
};

struct MqttConfig
{
  char     host[65];      // leer = MQTT aus
  uint16_t port;
  char     user[33];
  char     pass[65];
  char     devName[33];   // Gerätename, z.B. "StreamPlayer"
};

extern Station           stations[NUM_STATIONS];
extern MqttConfig        mqttCfg;
extern char              nodeId[33];      // aus devName: "streamplayer", Basis aller MQTT-Topics
extern char              hostName[33];    // aus devName: "StreamPlayer", WLAN-Hostname
extern char              deviceUid[24];   // aus der MAC: "streamplayer_a1b2c3", eindeutige ID für HA
extern SemaphoreHandle_t stationMutex;

void loadConfig();                 // alles aus dem Flash laden (Standardwerte beim 1. Start)
void saveStation(int i);           // einen Senderspeicher sichern
void saveMqttConfig();             // MQTT-Zugang und Gerätename sichern
void deriveNames();                // nodeId und hostName aus devName ableiten

bool stationValid(int i);          // true, wenn Speicher i eine URL enthält
int  firstValidStation();          // erster belegter Speicher, -1 wenn keiner
int  lastValidStation();           // letzter belegter Speicher, -1 wenn keiner
int  stepStation(int from, int dir);   // nächster belegter Speicher in Richtung dir (+1/-1)

void copyStr(char *dst, const char *src, size_t dstSize);   // sicheres Kopieren mit '\0'
