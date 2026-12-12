/*
miniThrottle, A WiThrottle/DCC-Ex Throttle for model train control

MIT License

Copyright (c) [2021-2024] [Enfield Cat]

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
*/


/*
 * Connection manager
 * 
 * Manage network connections
 * * Network connectivity
 * * estabilish controller connection
 * 
 * WiFi networks should not use hidden SSIDs, will connect to strongest signal
 * Cycle through controller list, connect to the first possible controller
 * 
 */
#ifdef USEWIFI


void onWiFiDisconnected(WiFiEvent_t event, WiFiEventInfo_t info) {
  // It can make a lot of colsole noise if this next line is uncommented
  // Serial.printf ("%s [WiFi] STA disconnected from AP\r\n", getTimeStamp());
  #ifdef WIFISTATUS_LED
  digitalWrite(WIFISTATUS_LED, LOW);
  #endif

  // Set a flag or directly trigger the search logic
  // (Note: To avoid blocking inside event handlers, setting a flag checked in loop() is best practice)
  wifiNeedsReconnect = true; 
  // Assume wifi break, breaks working of other services
  #ifndef SERIALCTRL
  wiCliConnected     = false;
  #endif
  #ifdef WEBLIFETIME
  if (!APrunning) {
    webIsRunning     = false;
    startWeb         = true;
  }
  #endif
  #ifdef RELAYPORT
  if (!APrunning) {
    relayIsRunning   = false;
    startRelay       = true;
  }
  #endif
}


void staBackgroundStart(void *pvParameters)
// This is the keypad monitor task.
// Read a keypad char, and place it in a keyboard queue
{
  (void)  pvParameters;
  bool checkSTA = (bool)(intptr_t)pvParameters;
  int32_t myThread = 0;

  myThread = registerThread (pcTaskGetName(NULL));
  if (xSemaphoreTake(staBgStartSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    if (debuglevel>2 && xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
      Serial.printf ("%s staBackgroundStart(NULL)\r\n", getTimeStamp());
      xSemaphoreGive(consoleSem);
    }
    while (true) {
      if (checkSTA && wifiNeedsReconnect) connectStationMode();
      #ifndef SERIALCTRL
      if (!wiCliConnected) connectServices();
      #endif
      #ifdef RELAYPORT
      if (startRelay)      connectServices();
      #endif
      #ifdef WEBLIFETIME
      if (startWeb)        connectServices();
      #endif
      hwmThread(myThread);
      delay (5000);  // polling interval - gives time for BG services to start or fail
    }
    xSemaphoreGive(staBgStartSem);
  }
  deregisterThread (myThread);
  vTaskDelete( NULL );
}


void loadNetworksFromNVS() {
  for (int i = 0; i < WIFINETS; i++) {
    char ssidParam[20], passParam[20], hiddenParam[20];
    // snprintf(hiddenParam, sizeof(hiddenParam), "wifihidden_%d", i);
    snprintf(ssidParam, sizeof(ssidParam), "wifissid_%d", i);
    snprintf(passParam, sizeof(passParam), "wifipass_%d", i);

    // NVS flag to check if this network is hidden (0 = visible, 1 = hidden)
    // bool isHidden = preferences.getBool(hiddenParam, false);

    nvs_get_string (ssidParam, nvsNetworks[i].ssid, "none", sizeof(nvsNetworks[i].ssid));
    nvs_get_string (passParam, nvsNetworks[i].pass, "none", sizeof(nvsNetworks[i].pass));
    // nvsNetworks[i].isHidden = isHidden;
  }
}


/**
 * Starts the Access Point using credentials retrieved from NVS.
 */
bool startAccessPoint() {
  char apssid[32];
  char appass[64];

  if (debuglevel>2 && xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    Serial.printf ("%s startAccessPoint()\r\n", getTimeStamp());
    xSemaphoreGive(consoleSem);
  }

  // Retrieve AP credentials from NVS (with defaults if keys are missing)
  nvs_get_string ("APname", apssid, tname,  sizeof(apssid));
  nvs_get_string ("APpass", appass, "none", sizeof(appass));

  // Open network if password is set to "none" or left empty
  bool success = false;
  bool startServices = false;
  if (strlen(appass) < 8) {  //require 8 or more chars as a password
    success = WiFi.softAP(apssid, NULL,   nvs_get_int ("apChannel", APCHANNEL), 0, nvs_get_int("apClients", DEFAPCLIENTS));
  } else {
    success = WiFi.softAP(apssid, appass, nvs_get_int ("apChannel", APCHANNEL), 0, nvs_get_int("apClients", DEFAPCLIENTS));
  }

  if (success) {
    APrunning = true;
    if (debuglevel>0 && xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
      Serial.printf("%s [WIFI] AP IP Address: %s\n\r", getTimeStamp(), WiFi.softAPIP().toString().c_str());
      xSemaphoreGive(consoleSem);
    }
    MDNS.begin(tname);
    //startNTPsync();
  } else {
    APrunning = false;
    if (debuglevel>0 && xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
      Serial.printf("%s [WIFI] Failed to start Access Point.\n\r", getTimeStamp());
      xSemaphoreGive(consoleSem);
    }
  }
  #ifdef WEBLIFETIME
  if (success) {
    startWeb      = true;
    startServices = true;
  }
  #endif
  #ifdef RELAYPORT
  if (success) {
    startRelay    = true;
    startServices = true;
  }
  #endif
  return success;
}


void startNTPsync()
{
  if (debuglevel>2 && xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    Serial.printf ("%s startNTPsync()\r\n", getTimeStamp());
    xSemaphoreGive(consoleSem);
  }
  if (WiFi.status() == WL_CONNECTED) {
    char ntpserver[64];
    int utcOffset = 0;
    struct tm timeinfo;

    nvs_get_string ("ntpserver", ntpserver, "pool.ntp.org", sizeof("ntpserver"));
    utcOffset = nvs_get_int ("utcoffset", 0) * 60;  // convert mintes to seconds
    configTime(utcOffset, 0, ntpserver);
    delay (500); // allow some initial sync time
    if(getLocalTime(&timeinfo)){
      useUTCtimestamp = true;
      if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
        Serial.printf ("%s [WiFi] ", getTimeStamp());
        Serial.println(&timeinfo, "Time: %A, %B %d %Y %H:%M:%S");
        xSemaphoreGive(consoleSem);
      }
    }
  }
}

/*
 * Finalise Wifi Client
 */
void finaliseConnectStationMode()
{
  if (xSemaphoreTake(sharedVarSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    wifiNeedsReconnect = false;
    wiCliConnected     = false;  // Assume connectivity broken if we have just reconnected
    xSemaphoreGive(sharedVarSem);
  }
  if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    Serial.printf ("%s [WiFi] STA IP Address: ", getTimeStamp());
    Serial.println(WiFi.localIP());
    xSemaphoreGive(consoleSem);
  }
  #ifdef WIFISTATUS_LED
  digitalWrite(WIFISTATUS_LED, HIGH);
  #endif

  if ((!APrunning) && WiFi.status() == WL_CONNECTED && xSemaphoreTake(tcpipSem, pdMS_TO_TICKS(TIMEOUT*10)) == pdTRUE) {
    MDNS.end();
    MDNS.begin(tname);
    xSemaphoreGive(tcpipSem);
  }
  startNTPsync();
}


/**
 * Connects to STA Wi-Fi based on strategy and handles hidden SSIDs.
 */
void connectStationMode()
{
  int secureConnect = nvs_get_int("minencrypt", 0);
  int strategy      = nvs_get_int("staConnect", 0);

  if (debuglevel>2 && xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    Serial.printf ("%s connectStationMode()\r\n", getTimeStamp());
    xSemaphoreGive(consoleSem);
  }

  // Unexpected to invoke this, but if it is, indicate WiFi up
  if (WiFi.status() == WL_CONNECTED) {
    if (xSemaphoreTake(sharedVarSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
      wifiNeedsReconnect = false;
      xSemaphoreGive(sharedVarSem);
    }
    #ifdef WIFISTATUS_LED
    digitalWrite(WIFISTATUS_LED, HIGH);
    #endif
    return;
  }
  loadNetworksFromNVS();
  wiCliConnected = false;
  
  // Scan networks (show_hidden = true allows receiving beacon responses from hidden APs)
  if (debuglevel>0 && xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    Serial.printf("%s [WIFI] Scanning for Wi-Fi networks...\n\r", getTimeStamp());
    xSemaphoreGive(consoleSem);
  }
  int scanCount;
  int chosenNvsIndex = -1;
  int bestRSSI = -1000;

  //while (true) {
    scanCount = WiFi.scanNetworks();
    chosenNvsIndex = -1;
    bestRSSI = -1000;
    switch (secureConnect) {
      case 0: WiFi.setMinSecurity(WIFI_AUTH_OPEN);              // No encryption
              break;
      case 1: WiFi.setMinSecurity(WIFI_AUTH_WEP);               // WEP encryption (insecure)
              break;
      case 2: WiFi.setMinSecurity(WIFI_AUTH_WPA_PSK);           // WPA-PSK (TKIP)
              break;
      case 3: WiFi.setMinSecurity(WIFI_AUTH_WPA2_PSK);          // WPA2-PSK (AES)
             break;
      case 4: WiFi.setMinSecurity(WIFI_AUTH_WPA_WPA2_PSK);      // Mixed WPA/WPA2
             break;
      case 5: WiFi.setMinSecurity(WIFI_AUTH_WPA3_PSK);          // WPA3-PSK
             break;
      case 6: WiFi.setMinSecurity(WIFI_AUTH_WPA2_WPA3_PSK);     // Mixed WPA2/WPA3
             break;
      default: WiFi.setMinSecurity(WIFI_AUTH_OPEN);             // No encryption
             break;
      }


    // -------------------------------------------------------------
    // PHASE 1: Process Visible Networks via Scan Results
    // -------------------------------------------------------------
    if (scanCount > 0) {
      if (strategy == SELECT_SEQUENTIAL) {
        // Prioritize by NVS index 0..WIFINETS-1
        for (int i = 0; i < WIFINETS; i++) {
          if (strcmp(nvsNetworks[i].ssid, "none") == 0) continue;

          for (int s = 0; s < scanCount; s++) {
            if (WiFi.SSID(s) == String(nvsNetworks[i].ssid)) {
              // place holder in case in future we want to restrict open networks
              // bool isOpen = (WiFi.encryptionType(s) == WIFI_AUTH_OPEN);
              // if (isOpen) continue;
              chosenNvsIndex = i;
              break; // Found highest priority matching network
            }
          }
          if (chosenNvsIndex != -1) break;
        }
      } 
      else {
        // Evaluate all scanned networks against NVS pool (First or Strongest)
        for (int s = 0; s < scanCount; s++) {
          String scannedSSID = WiFi.SSID(s);
          int currentRSSI = WiFi.RSSI(s);
          bool isOpen = (WiFi.encryptionType(s) == WIFI_AUTH_OPEN);
          // place holder in case in future we want to restrict open networks
          // if (isOpen && !allowUnsecured) continue;

          for (int i = 0; i < WIFINETS; i++) {
            if (strcmp(nvsNetworks[i].ssid, "none") == 0) continue;

            if (scannedSSID == String(nvsNetworks[i].ssid)) {
              if (strategy == SELECT_FIRST) {
                chosenNvsIndex = i;
                break; // Stop at first match
              } 
              else if (strategy == SELECT_STRONGEST) {
                if (currentRSSI > bestRSSI) {
                  bestRSSI = currentRSSI;
                  chosenNvsIndex = i;
                }
              }
            }
          }
          if (strategy == SELECT_FIRST && chosenNvsIndex != -1) break;
        }
      }
    }

    // -------------------------------------------------------------
    // PHASE 2: Connection Attempt & Hidden Network Direct Probing
    // -------------------------------------------------------------
    if (chosenNvsIndex != -1) {
      if (debuglevel>0 && xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
        Serial.printf("%s [WIFI] Connecting to network: %s\n\r", getTimeStamp(), nvsNetworks[chosenNvsIndex].ssid);
        xSemaphoreGive(consoleSem);
      }
      if (strlen(nvsNetworks[chosenNvsIndex].pass) < 8) {  //require 8 or more chars as a password
        WiFi.begin(nvsNetworks[chosenNvsIndex].ssid, NULL);
      }
      else {
        WiFi.begin(nvsNetworks[chosenNvsIndex].ssid, nvsNetworks[chosenNvsIndex].pass);
      }
    
      if (waitForConnect(10000)) {
        strcpy (ssid, nvsNetworks[chosenNvsIndex].ssid);
        finaliseConnectStationMode();      // return true;
        return;
      }
    }

    // Fallback: Probe configured hidden networks if no visible connection succeeded
    if (debuglevel>0 && xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
      Serial.printf("%s [WIFI] Probing for hidden networks...\n\r", getTimeStamp());
      xSemaphoreGive(consoleSem);
    }

    for (int i = 0; i < WIFINETS; i++) {
      if (strcmp(nvsNetworks[i].ssid, "none") == 0) continue;

      // Check if network is flagged as hidden or try probing unlisted SSIDs directly
      if (nvsNetworks[i].isHidden || scanCount == 0) {
        if (debuglevel>0 && xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
          Serial.printf("%s [WIFI] Probing for hidden SSID: %s\n\r", getTimeStamp(), nvsNetworks[i].ssid);
          xSemaphoreGive(consoleSem);
        }
        
        WiFi.begin(nvsNetworks[i].ssid, nvsNetworks[i].pass);
        if (waitForConnect(10000)) {
          if (debuglevel>0 && xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
            Serial.printf("%s [WIFI] Successfully connected to hidden network: %s\n\r", getTimeStamp(), nvsNetworks[i].ssid);
            xSemaphoreGive(consoleSem);
          }
          strcpy (ssid, nvsNetworks[chosenNvsIndex].ssid);
          finaliseConnectStationMode();
          return;
        }
      }
    }

    if (debuglevel>0 && xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
      Serial.printf("%s [WIFI] Failed to establish Wi-Fi connection.\n\r", getTimeStamp());
      xSemaphoreGive(consoleSem);
    }

    // Should not need to do this, but ensure wifi down is indicated
    #ifdef WIFISTATUS_LED
    digitalWrite(WIFISTATUS_LED, LOW);
    #endif
    // delay before releasing flags to permit rescan
    displayWiFiStatus();
    //delay (5000);
  //}

  // failsafe termination
  if (xSemaphoreTake(sharedVarSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    wifiNeedsReconnect = true;
    xSemaphoreGive(sharedVarSem);
  }
  return;
}

/**
 * Helper blocking delay to await WL_CONNECTED state.
 */
bool waitForConnect(unsigned long timeoutMs)
{
  unsigned long start = millis();
  while (millis() - start < timeoutMs) {
    if (WiFi.status() == WL_CONNECTED) {
      return true;
    }
    delay(250);
  }
  return false;
}



/***
 * Show WiFi Status
 */
void displayWiFiStatus()
{
  if (debuglevel>2 && xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    Serial.printf ("%s displayWiFiStatus()\r\n", getTimeStamp());
    xSemaphoreGive(consoleSem);
  }
  if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    Serial.printf ("%s [WiFi] Network Status = ", getTimeStamp());
      switch (WiFi.status()) {
        case WL_IDLE_STATUS:     Serial.printf ("WL_IDLE_STATUS");     break;
        case WL_NO_SSID_AVAIL:   Serial.printf ("WL_NO_SSID_AVAIL");   break;
        case WL_SCAN_COMPLETED:  Serial.printf ("WL_SCAN_COMPLETED");  break;
        case WL_CONNECTED:       Serial.printf ("WL_CONNECTED");       break;
        case WL_CONNECT_FAILED:  Serial.printf ("WL_CONNECT_FAILED");  break;
        case WL_CONNECTION_LOST: Serial.printf ("WL_CONNECTION_LOST"); break;
        case WL_DISCONNECTED:    Serial.printf ("WL_DISCONNECTED");    break;
        default: Serial.printf ("Unknown"); break;
      }
      Serial.printf ("\r\n");
      xSemaphoreGive (consoleSem);
    }
 }


/**
 * Reads NVS key-value pairs and sets up Station (STA), Access Point (AP), or AP+STA mode.
 */
void setupWiFimode()
{
  int mywifimode    = 0;
  if (debuglevel>2 && xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    Serial.printf ("%s setupWiFimode()\r\n", getTimeStamp());
    xSemaphoreGive(consoleSem);
  }
  // Read bitmask mode (Default to 3: AP+STA if key does not exist)
  mywifimode = nvs_get_int("WiFiMode", defaultWifiMode);
  APrunning = false;


  // Determine correct ESP32 WiFi Mode based on Bitmask
  if ((mywifimode & MODE_STA) && (mywifimode & MODE_AP)) {
    WiFi.mode(WIFI_AP_STA);
    if (debuglevel>0 && xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
      Serial.printf("%s [WiFi] Mode set to Dual (AP + STA)\n\r", getTimeStamp());
      xSemaphoreGive(consoleSem);
    }
  } else if (mywifimode & MODE_STA) {
    WiFi.mode(WIFI_STA);
    if (debuglevel>0 && xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
      Serial.printf("%s [WiFi] Mode set to Station (STA) only\n\r", getTimeStamp());
      xSemaphoreGive(consoleSem);
    }
  } else if (mywifimode & MODE_AP) {
    WiFi.mode(WIFI_AP);
    if (debuglevel>0 && xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
      Serial.printf("%s [WiFi] Mode set to Access Point (AP) only\n\r", getTimeStamp());
      xSemaphoreGive(consoleSem);
    }
  } else {
    WiFi.mode(WIFI_OFF);
    if (debuglevel>0 && xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
      Serial.printf("%s [WiFi] Wi-Fi disabled by config.\n\r");
      xSemaphoreGive(consoleSem);
    }
    return;
  }

  // Configure Access Point mode if Bit 1 is active (mywifimode & 2) > 0
  if ((mywifimode & MODE_AP) > 0) {
    if (xSemaphoreTake(tcpipSem, pdMS_TO_TICKS(TIMEOUT*10)) == pdTRUE) {
      startAccessPoint();
      xSemaphoreGive(tcpipSem);
    }
  }

  // Configure Station mode if Bit 0 is active (mywifimode & 1) > 0
  // Could connect here - but defer to main loop
}


void connectServices()
{
  int index = 0;
  char paramName[20];
  bool check = false;

  if (debuglevel>2 && xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    Serial.printf ("%s connectServices()\r\n", getTimeStamp());
    xSemaphoreGive(consoleSem);
  }

  // Does the web server need (re)starting?
  #ifdef WEBLIFETIME
  if (xSemaphoreTake(sharedVarSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    check = startWeb && (APrunning || WiFi.status() == WL_CONNECTED);
    xSemaphoreGive(sharedVarSem);
  }
  if (check) {
    static int8_t num = 0;
    static char label[16];
    startWeb = false;
    sprintf (label, "webServer%d", num++);
    xTaskCreate(webListener, label, 3072, NULL, 4, NULL);
  }
  #endif
  // Does the relay need to be restarted?
  #ifdef RELAYPORT
  check = false;
  if (xSemaphoreTake(sharedVarSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    check = startRelay && (APrunning || WiFi.status() == WL_CONNECTED);
    xSemaphoreGive(sharedVarSem);
  }
  if (check) {
    if (relayMode != NORELAY) {
      static int8_t num = 0;
      static char label[16];
      sprintf (label, "relayServer%d", num++);
      xTaskCreate(relayListener, label, 6144, NULL, 4, NULL);
      wiCliConnected = true;
    }
    else {
      if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
        Serial.printf ("%s Skipping relay startup, mode is No-Relay\r\n", getTimeStamp());
        xSemaphoreGive (consoleSem);
      }
    }
    startRelay = false;
  }
  #endif
  // Does the connection to the Control System need to be estabilished?
  #ifndef SERIALCTRL
  // if Wifi connected but server not connected
  // if ((APrunning || WiFi.status() == WL_CONNECTED) && !client.connected()) {
  check = false;
  if (xSemaphoreTake(sharedVarSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    check = (APrunning || WiFi.status() == WL_CONNECTED) && !wiCliConnected;
    xSemaphoreGive(sharedVarSem);
  }
  if (check) {
    char server[65];
    int  port;

    if ((!APrunning) && trackPower) {
      trackPower = false;
      #ifdef TRACKPWR
      digitalWrite(TRACKPWR, LOW);
      #endif
      #ifdef TRACKPWRINV
      digitalWrite(TRACKPWRINV, HIGH);
      #endif
    }
    // Use mdns to look up service
    if (!wiCliConnected) {
      // Try mdns look up as a first option
      if (nvs_get_int ("mdns", 1) == 1) {
        server[0] = '\0';
        port = mdnsLookup ("_withrottle", server);
        if (port != 0 && strlen(server) > 0) {
          if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
            Serial.printf ("%s MDNS look up service found: %s:%d\r\n", getTimeStamp(), server, port);
            xSemaphoreGive (consoleSem);
          }
          connect2server (server, port);
          for (uint8_t n=0; n<8 && !client.connected(); n++) delay (TIMEOUT);
          if (client.connected()) wiCliConnected = true;
        }
        else if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
          Serial.printf ("%s MDNS look up: no services found.\r\n", getTimeStamp());
          xSemaphoreGive (consoleSem);
        }
      }
      // if not connected through mdns...
      // now work through server list until we connect or just give up
      if (!wiCliConnected) for (index = 0; index <WIFINETS && !wiCliConnected; index++) {
        sprintf (paramName, "server_%d", index);
        nvs_get_string (paramName, server, "none", sizeof(server));
        if (strcmp (server, "none") != 0) {
          sprintf (paramName, "port_%d", index);
          port = nvs_get_int (paramName, PORT);
          if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
            Serial.printf ("%s Attempting connection to: %s:%d\r\n", getTimeStamp(), server, port);
            xSemaphoreGive (consoleSem);
          }
          connect2server (server, port);
          for (uint8_t n=0; n<8 && !client.connected(); n++) delay (TIMEOUT);
          if (client.connected()) wiCliConnected = true;
        }
      }
    }
  }
  #endif // NOT SERIALCTRL
}



char* wifi_EncryptionType(wifi_auth_mode_t encryptionType)
{
  switch (encryptionType) {
    case (WIFI_AUTH_OPEN):
      return (char*) "Open";
      break;
    case (WIFI_AUTH_WEP):
      return (char*) "WEP";
      break;
    case (WIFI_AUTH_WPA_PSK):
      return (char*) "WPA_PSK";
      break;
    case (WIFI_AUTH_WPA2_PSK):
      return (char*) "WPA2_PSK";
      break;
    case (WIFI_AUTH_WPA_WPA2_PSK):
      return (char*) "Mixed WPA_WPA2_PSK";
      break;
    case (WIFI_AUTH_WPA2_ENTERPRISE):
      return (char*) "WPA2_ENTERPRISE";
      break;
    case (WIFI_AUTH_WPA3_PSK):          // WPA3-PSK
      return (char*) "WPA3_PSK";
      break;
    case (WIFI_AUTH_WPA2_WPA3_PSK):
      return (char*) "Mixed WPA2_WPA3_PSK";
      break;
  }
}

void wifi_scanNetworks()
{
if (debuglevel>1) wifi_scanNetworks (true);
else wifi_scanNetworks (false);
}


void wifi_scanNetworks(bool echo)
{
  static bool firstRun = true;

  if (WiFi.status() != WL_CONNECTED && xSemaphoreTake(rescanSem, pdMS_TO_TICKS(TIMEOUT/10)) == pdTRUE) {   // one at a time
    WiFi.disconnect();
    if (firstRun) firstRun = false;
    else WiFi.scanDelete();
    numberOfNetworks = WiFi.scanNetworks();
    if (numberOfNetworks > 65500) numberOfNetworks = 0;
    if (echo && xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
      if (numberOfNetworks == 0) Serial.printf ("No networks found.\r\n");
      else {
        Serial.printf("Number of networks found: %d\r\n", numberOfNetworks);
        Serial.printf("%-16s %8s %-17s Channel Type\r\n", "Name", "Strength", "Address");
        for (int i = 0; i < numberOfNetworks; i++) {
          Serial.printf ("%-16s %8d %-17s %7d %s\r\n", WiFi.SSID(i).c_str(), WiFi.RSSI(i), WiFi.BSSIDstr(i).c_str(), WiFi.channel(i), wifi_EncryptionType(WiFi.encryptionType(i)));
        }
      }
      xSemaphoreGive(consoleSem);
    }
    delay (TIMEOUT/10); // avoid back 2 back scans
    xSemaphoreGive(rescanSem);
  }
}


#ifndef SERIALCTRL
void connect2server (char *server, int port)
{
  uint32_t clientTimeout;
  if (debuglevel>2 && xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    Serial.printf ("%s connect2server(%s, %d)\r\n", getTimeStamp(), server, port);
    xSemaphoreGive(consoleSem);
  }

  clientTimeout = nvs_get_int ("clientTimeout", TIMEOUT/4);
  if (strcmp (server, "none") == 0) return;
  if (client.connect(server, port, clientTimeout)) {
    client.setNoDelay (true);
    initialDataSent = false;
    cmdProtocol = nvs_get_int ("defaultProto", WITHROT);  // Go straight to default protocol
    if (strlen(server) < sizeof(remServerNode)-1) strcpy (remServerNode, server);
    else {
      strncpy (remServerNode, server, sizeof(remServerNode)-1);
      remServerNode[sizeof(remServerNode)-1] = '\0';
    }
    // Once connected, we can listen for returning packets
    if (diagIsRunning && xSemaphoreTake(diagPortSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
      diagEnqueue ('e', (char*) "### connecting to Server ", false);
      diagEnqueue ('e', (char*) server, false);
      diagEnqueue ('e', (char*) "-------------------------------------------", true);
      xSemaphoreGive(diagPortSem);
    }
    xTaskCreate(receiveNetData, "receiveNetData", 6144, NULL, 4, NULL);
    // Print diagnostic
    if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
      Serial.printf  ("\r\n%s Connected to server: %s:%d\r\n", getTimeStamp(), server, port);
      xSemaphoreGive(consoleSem);
    }
    if (cmdProtocol==DCCEX) {
      strcpy (remServerType, "DCC-Ex");
      initDccEx();
    }
  }
}
#endif // NOT SERIALCTRL



// https://docs.espressif.com/projects/esp-idf/en/latest/esp32/api-reference/protocols/mdns.html
// Use this pattern to return service list
void mdnsLookup (const char *service)
{
  const static char * if_str[] = {"STA", "AP", "ETH", "MAX"};
  const static char * ip_protocol_str[] = {"V4", "V6", "MAX"};
  mdns_result_t *results = NULL;
  mdns_result_t *r;
  mdns_ip_addr_t * a = NULL;
  int i = 1, t;

  if (debuglevel>2 && xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    Serial.printf ("%s mdnsLookup(%s)\r\n", getTimeStamp(), service);
    xSemaphoreGive(consoleSem);
  }

  // esp_err_t mdns_query_ptr(const char *service_type, const char *proto, uint32_t timeout, size_t max_results, mdns_result_t **results)
  esp_err_t err = mdns_query_ptr(service, "_tcp", 3000, 20,  &results);

  if ((!err) && results != NULL && xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    r = results;
    while (r){
      #ifdef ESP_ARDUINO_VERSION_MAJOR
      #if ESP_ARDUINO_VERSION >= ESP_ARDUINO_VERSION_VAL(3, 0, 0)
      Serial.printf("%d: IP Protocol: %s\r\n", i++, ip_protocol_str[r->ip_protocol]);
      #else
      Serial.printf("%d: Interface: %s, Type: %s\r\n", i++, if_str[r->tcpip_if], ip_protocol_str[r->ip_protocol]);
      #endif
      #else
      Serial.printf("%d: Interface: %s, Type: %s\r\n", i++, if_str[r->tcpip_if], ip_protocol_str[r->ip_protocol]);
      #endif
      if (r->instance_name){
        Serial.printf("  PTR : %s\r\n", r->instance_name);
      }
      if (r->hostname){
         Serial.printf("  SRV : %s.local:%u\r\n", r->hostname, r->port);
      }
      if (r->txt_count){
        Serial.printf("  TXT : [%u] ", r->txt_count);
        for(t=0; t<r->txt_count; t++){
          Serial.printf("%s=%s; ", r->txt[t].key, r->txt[t].value);
        }
        Serial.printf("\r\n");
      }
      a = r->addr;
      while (a){
        if(a->addr.type == IPADDR_TYPE_V6){
          Serial.printf("  AAAA: " IPV6STR "\r\n", IPV62STR(a->addr.u_addr.ip6));
        } else {
          Serial.printf("  A   : " IPSTR "\r\n", IP2STR(&(a->addr.u_addr.ip4)));
        }
        a = a->next;
      }
      r = r->next;
    }
    xSemaphoreGive(consoleSem);
  }

  if (results!=NULL) {
    mdns_query_results_free (results);
  }
}


void mdnsScanService ()
{
  char* mdnsServiceList[] = {"withrottle", "http", "arduino", "workstation", "smb", "afpovertcp", "ftp", "ipp", "ipps", "printer", "scanner", "airplay", "googlecast", "sonos", "dlna", "spotify-connect", "ssh", "sftp-ssh", "ftp", "snmp"};
  int i = sizeof(mdnsServiceList) / sizeof(char*);

  for (int n=0; n<i; n++) mdnsBrowseService (mdnsServiceList[n], "tcp");
}

// Query a specific service
void mdnsBrowseService(const char *service, const char *proto) {
  int n = MDNS.queryService(service, proto);
  if (n > 0) {
    Serial.print(n);
    Serial.println(" service(s) found");
    for (int i = 0; i < n; ++i) {
      // Print details for each service found
      if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
        Serial.print("  ");
        Serial.print(i + 1);
        Serial.print(": ");
        Serial.printf("_%s._%s.local: ", service, proto);
        //Serial.print(MDNS.instanceName(i));
        //Serial.print(" - ");
        Serial.print(MDNS.hostname(i));
        //Serial.print(" (");
        //Serial.print(MDNS.address(i));
        Serial.print(":");
        Serial.print(MDNS.port(i));
        Serial.println("");
        xSemaphoreGive(consoleSem);
      }
    }
  }
  Serial.println();
}


// mdns lookup of service, returns port number and writes the IP address to the buffer pointed to by *addr
int mdnsLookup (const char *service, char *addr)
{
  int retVal = 0;

  if (debuglevel>2 && xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    Serial.printf ("%s mdnsLookup(%s, %x)\r\n", getTimeStamp(), service, addr);
    xSemaphoreGive(consoleSem);
  }

  mdns_result_t *results = NULL;
  mdns_result_t *r;
  mdns_ip_addr_t * a = NULL;

  addr[0] = '\0';
  esp_err_t err = mdns_query_ptr(service, "_tcp", 3000, 20,  &results);
  if ((!err) && results != NULL) {
    r = results;
    while (r && addr[0]=='\0'){
      retVal = r->port;
      a = r->addr;
      while (a){
        if(a->addr.type == IPADDR_TYPE_V6){
          sprintf(addr, IPV6STR, IPV62STR(a->addr.u_addr.ip6));
        } else {
          sprintf(addr, IPSTR,   IP2STR(&(a->addr.u_addr.ip4)));
        }
        a = a->next;
      }
      r = r->next;
    }
  }

  if (results!=NULL) {
    mdns_query_results_free (results);
  }
  return (retVal);
}


#ifndef SERIALCTRL
// Transmit a packet
void txPacket (const char *header, const char *pktData)
{
  if (!wiCliConnected) return;
  if (pktData == NULL) return;
  if (debuglevel>2 && xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    if (header==NULL) Serial.printf ("%s txPacket(NULL, %s)\r\n", getTimeStamp(), pktData);
    else Serial.printf ("%s txPacket(%s, %s)\r\n", getTimeStamp(), header, pktData);
    xSemaphoreGive(consoleSem);
  }

  if (xSemaphoreTake(tcpipSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    if (header != NULL) {
      if (client.write ((const uint8_t*) header, strlen(header)) < 0) wiCliConnected = false;
    }
    if (wiCliConnected && client.write ((const uint8_t*) pktData, strlen(pktData)) < 0) wiCliConnected = false;
    if (wiCliConnected && client.write ((const uint8_t*) "\r\n", 2) < 0) wiCliConnected = false;
    client.flush();
    xSemaphoreGive(tcpipSem);
    resetKeepAlive();
    if (diagIsRunning && xSemaphoreTake(diagPortSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
      if (!wiCliConnected) diagEnqueue ('p', (char*) "connection failed on: ", false);
      diagEnqueue ('p', (char *) "--> ", false);
      if (header != NULL) {
        diagEnqueue ('p', (char*) header, false);
      }
      diagEnqueue ('p', (char*) pktData, true);
      xSemaphoreGive(diagPortSem);
    }
    if (showPackets) {
      if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
        Serial.print ("--> ");
        if (header != NULL) Serial.print (header);
        Serial.println (pktData);
        xSemaphoreGive(consoleSem);
      }
    }
  }
  else {
    if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
      Serial.printf ("%s ERROR: Could not get semaphore to transmit data\r\n", getTimeStamp());
      xSemaphoreGive(consoleSem);
    }
  }
}
#endif // NOT SERIALCTRL
#endif // USEWIFI


#ifdef SERIALCTRL
//void connectionManager()
// Run as a separate thread in case there are start up delays in running population or connection routines
void serialConnectionManager(void *pvParameters)
{
  uint32_t myThread = 0;

  //myThread = registerThread("SerialConnection");
  myThread = registerThread (pcTaskGetName(NULL));
  if (debuglevel>2 && xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    Serial.printf ("%s serialConnectionManager(NULL)\r\n", getTimeStamp());
    xSemaphoreGive(consoleSem);
  }

  // Connect to DCC-Ex over serial connection
  if (xSemaphoreTake(serialSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    serial_dev.begin (DCCSPEED, SERIAL_8N1, DCCRX, DCCTX);
    cmdProtocol = DCCEX;
    xSemaphoreGive(serialSem);
    delay (1500);
    // Once connected, we can listen for returning packets
    xTaskCreate(receiveNetData, "receiveNetData", 6144, NULL, 4, NULL);
  }
  else semFailed ("serialSem", __FILE__, __LINE__);
  delay (1500);
  initDccEx();
  deregisterThread(myThread);
  vTaskDelete( NULL );
}

// Transmit a packet
void txPacket (const char *header, const char *pktData)
{
  if (pktData == NULL) return;
  if (debuglevel>2 && xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    if (header==NULL) Serial.printf ("%s txPacket(NULL, %s)\r\n", getTimeStamp(), pktData);
    else Serial.printf ("%s txPacket(%s, %s)", getTimeStamp(), header, pktData);
    xSemaphoreGive(consoleSem);
  }
  if (xSemaphoreTake(serialSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    if (header!=NULL) {
      serial_dev.write ((const uint8_t*)header, strlen(header));
    }
    serial_dev.write ((const uint8_t*)pktData, strlen(pktData));
    serial_dev.write ((const uint8_t*)"\r\n", 2);
    xSemaphoreGive(serialSem);
    #ifdef USEWIFI
    if (diagIsRunning && xSemaphoreTake(diagPortSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
      diagEnqueue ('p', (char *) "--> ", false);
      if (header!=NULL) {
        diagEnqueue ('p', (char*) header, false);
      }
      diagEnqueue ('p', (char*) pktData, true);
      xSemaphoreGive(diagPortSem);
    }
    #endif
    if (showPackets) {
      if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
        Serial.print ("--> ");
        if (header != NULL) Serial.print (header);
        Serial.println (pktData);
        xSemaphoreGive(consoleSem);
      }
    }
    #ifdef RELAYPORT
    if (xSemaphoreTake(relaySvrSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
      localoutPkts ++;
      xSemaphoreGive(relaySvrSem);
    }
    else semFailed ("relaySvrSem", __FILE__, __LINE__);
    #endif
  }
  else semFailed ("serialSem", __FILE__, __LINE__);
}
#endif // SERIALCTRL


void initDccEx()
{
  // Send initial data
  setInitialData();
  // Load stored data from Non-Volatile Storage (NVS)
  dccPopulateLoco();
  if (nvs_get_int("sortData", SORTDATA) == 1) sortLoco();
  dccPopulateTurnout();
  if (nvs_get_int("sortData", SORTDATA) == 1) sortTurnout();
  dccPopulateRoutes();
  if (nvs_get_int("sortData", SORTDATA) == 1) sortRoute();
}


void txPacket (const char *pktData)
{
  txPacket (NULL, pktData);
}
