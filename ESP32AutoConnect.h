/**
 * Header       ESP32AutoConnect.h
 *
 * Autor        2024-09-18 Charles Geiser (https://www.dodeka.ch)
 *              2026-12    Für StreamPlayerHA angepasst (ohne Display)
 *
 * Zweck        WLAN verbinden bzw. Einrichtungsportal starten
 *              (Beschreibung siehe ESP32AutoConnect.cpp)
 */
#pragma once
#include "Arduino.h"
#include <WiFi.h>
#include <ESPAsyncWebServer.h>
#include <Preferences.h>

class ESP32AutoConnect
{
    public:
        ESP32AutoConnect(AsyncWebServer& server, Preferences& prefs, String hostname="esp-websrv") :
            _server(server), _prefs(prefs), _hostname(hostname)
        {
        }

        void autoConnect();
        void clearCredentials();

    private:
        bool credentialsAreAvailable();
        bool weAreConnectedToWLAN(String ssid, String password);
        void requestCredentialsAndRestart();
        String composeNetworkList();
        String _apSSID = "StreamPlayer-Setup";   // offenes WLAN des Einrichtungsportals
        String _ssid;
        String _password;
        String _hostname;
        Preferences& _prefs;
        AsyncWebServer& _server;
};
