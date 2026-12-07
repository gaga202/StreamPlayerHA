/**
 * Datei        query.h
 *
 * Herkunft     Aus dem Originalprojekt von Charles Geiser
 *              (https://www.dodeka.ch), um MQTT-Felder erweitert, deutsch.
 *
 * Zweck        HTML-Seite des WLAN-Einrichtungsportals (Access Point
 *              "StreamPlayer-Setup", http://192.168.4.1). ESP32AutoConnect.cpp ersetzt
 *              vor dem Ausliefern diese Platzhalter:
 *                {n}  Auswahlliste der gefundenen WLANs
 *                {dn} Gerätename   {mh} MQTT-Broker   {mp} Port   {mu} Benutzer
 *              Das Passwortfeld bleibt leer ("unverändert").
 *              Abgeschickt wird an /get (siehe ESP32AutoConnect.cpp).
 */
String query0 = R"rawliteral(
<!DOCTYPE html>
<html lang="de">
<head>
  <meta charset="UTF-8">
  <meta name="viewport" content="width=device-width, initial-scale=1.0">
  <title>StreamPlayer einrichten</title>
  <style>
    * {
      margin: 0;
      padding: 0;
      box-sizing: border-box;
    }

    html, body {
      min-height: 100%;
      font-family: Roboto, sans-serif;
      font-size: 12pt;
      background-color: #171a1c;
    }
    h2 {
      font-size: 1.1rem;
      margin: 1rem 0 .3rem 0;
    }

    body {
      display: grid;
      grid-template-columns: 1fr;
      grid-template-rows: 1fr;
      align-items: center;
      justify-items: center;
    }

    #panel {
      width: 18rem;
      margin: 1rem 0;
      justify-items: center;
      padding: 1rem 0 1rem 0;
      background-color: #29363d;
      border-radius: 1rem;
      box-shadow: 0 8px 16px rgba(0, 0, 0, 0.4), inset 0 2px 4px rgba(159, 202, 223, 0.25);
    }  

    h1 {
      font-size: 1.5rem;
      text-shadow: 0 2px 4px rgba(0, 0, 0, 0.3);
      text-align: center;
    }
    button {
      background-color: #4CAF50;
      width: 100%;
      color: white;
      padding: 15px;
      margin: 10px 0px;
      border: none;
      cursor: pointer;
      border-radius: 7px;
    }
    form {
      display: grid;
      color: #4CAF50;
      margin: 0rem 1rem 0rem 1rem
    }
    input[type=text], input[type=password] {
      width: 100%;
      margin: 8px 0;
      padding: 12px 20px;
      display: inline-block;
      border: 2px solid green;
      box-sizing: border-box;
      border-radius: 7px;
    }
    button:hover {
      opacity: 0.8;
    }

    .display {
      display: grid;
      grid-gap: .25rem;
    }

    .inset {
      color: #668899;
      text-shadow: -1px -1px 0 #000;
    }
    select {
      width: 100%;
      margin: 8px 0;
      padding: 12px 20px;
      display: inline-block;
      border: 2px solid green;
      box-sizing: border-box;
      border-radius: 7px;
    }    
  </style>
</head>
<body>
  <div id="panel">
    <h1 class="inset">StreamPlayer</h1>
    <div class="display">
      <form action="/get">
          <label>WLAN (nur 2,4 GHz) : </label>
          <select id="ssid" name="ssid">
            {n}
          </select>
          <label>WLAN-Passwort : </label>
          <input type="text" placeholder="Passwort" name="password" required>
          <h2 class="inset">MQTT / Home Assistant</h2>
          <label>Gerätename : </label>
          <input type="text" name="devname" maxlength="32" value="{dn}">
          <label>Broker (leer = ohne MQTT) : </label>
          <input type="text" name="mqtt_host" maxlength="64" value="{mh}">
          <label>Port : </label>
          <input type="text" name="mqtt_port" inputmode="numeric" value="{mp}">
          <label>Benutzer : </label>
          <input type="text" name="mqtt_user" maxlength="32" value="{mu}">
          <label>Passwort : </label>
          <input type="password" name="mqtt_pass" maxlength="64" placeholder="unverändert">
          <button type="submit">Speichern und verbinden</button>
      </form>
  </div>
</body>
</html>)rawliteral";