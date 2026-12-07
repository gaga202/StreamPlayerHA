/**
 * Datei        HomeAssistant.h
 *
 * Zweck        MQTT-Topics des Radios und Home-Assistant-Autodiscovery.
 *
 * Topics       Basis ist nodeId (aus dem Gerätenamen, z.B. "streamplayer"):
 *
 *   <base>/availability             online / offline (retained, Last Will)
 *   <base>/power/set     | /state   ON / OFF
 *   <base>/volume/set    | /state   0 .. 100
 *   <base>/mute/set      | /state   ON / OFF
 *   <base>/station/set   | /state   Sendername (wie in der Auswahlliste)
 *   <base>/next/press               beliebige Payload = nächster Sender
 *   <base>/prev/press               beliebige Payload = vorheriger Sender
 *   <base>/bell/press               Türgong, Payload 1..100 = Lautstärke, sonst 80 %
 *   <base>/title/state              "Interpret - Titel" aus dem Stream
 *   <base>/stream/state             Sendername aus dem Stream (ICY)
 *   <base>/ip/state, /rssi/state    Diagnose
 *   <base>/reset/state              Grund des letzten Neustarts (z.B. Task-Watchdog)
 *   <base>/slot/<1..10>/name/set | /state   Senderspeicher bearbeiten
 *   <base>/slot/<1..10>/url/set  | /state
 *
 *   Discovery: homeassistant/<komponente>/<deviceUid>/<objekt>/config
 *   HA-Neustart: "online" auf homeassistant/status -> Discovery erneut senden
 */
#pragma once
#include <PubSubClient.h>

constexpr int TOPIC_LEN = 72;

struct Topics
{
  char avail[TOPIC_LEN];
  char powerSet[TOPIC_LEN],   powerState[TOPIC_LEN];
  char volumeSet[TOPIC_LEN],  volumeState[TOPIC_LEN];
  char muteSet[TOPIC_LEN],    muteState[TOPIC_LEN];
  char stationSet[TOPIC_LEN], stationState[TOPIC_LEN];
  char nextPress[TOPIC_LEN],  prevPress[TOPIC_LEN];
  char bellPress[TOPIC_LEN];                // Türgong
  char title[TOPIC_LEN],      stream[TOPIC_LEN];
  char ip[TOPIC_LEN],         rssi[TOPIC_LEN];
  char resetReason[TOPIC_LEN];              // Grund des letzten Neustarts
  char slotPrefix[TOPIC_LEN];               // "<base>/slot/"
};

extern Topics T;
extern const char HA_STATUS_TOPIC[];        // "homeassistant/status"

void buildTopics();                         // nach loadConfig() aufrufen
void haSubscribe(PubSubClient &c);          // Befehls-Topics abonnieren
void haPublishDiscovery(PubSubClient &c);   // alle Entitäten anmelden (retained)
void haPublishStationSelect(PubSubClient &c);   // nur die Senderauswahl (nach Änderung der Speicher)

// Senderspeicher <-> Eintrag der Auswahlliste. Doppelte Namen erhalten
// zur Unterscheidung die Speichernummer, leere Namen heissen "Sender n".
void stationLabel(int i, char *buf, size_t len);
int  stationFromLabel(const char *label);

// "<base>/slot/<i+1>/<field>/state" bzw. "/set"
void slotTopic(char *buf, size_t len, int i, const char *field, bool set);
