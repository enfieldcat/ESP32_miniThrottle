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


void receiveNetData(void *pvParameters)
// This is the network receiver task.
{
  (void) pvParameters;
  uint64_t statusTime = 0;
  uint32_t myThread = 0;
  uint16_t bumpCount=0;
  char inBuffer[NETWBUFFSIZE];
  char inChar;
  uint16_t bufferPtr = 0;   // must hold up to NETWBUFFSIZE (1400); uint8_t wrapped at 256 and truncated long packets like the WiThrottle roster
  uint8_t checkVar = 0;
  #ifndef SERIALCTRL
  uint8_t connChkCount = 0;
  #endif
  int readState = 1;
  bool quit = false;

  //myThread = registerThread ("ReceiveNetData");
  myThread = registerThread (pcTaskGetName(NULL));
  if (debuglevel>2 && xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    Serial.printf ("%s receiveNetData(NULL)\r\n", getTimeStamp());
    xSemaphoreGive(consoleSem);
  }
  if (xSemaphoreTake(tcpipSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    quit = netReceiveOK;
    netReceiveOK = true;
    xSemaphoreGive(tcpipSem);
    if (quit) {
      if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
        Serial.printf ("%s Network connection closed (duplicate thread)\r\n", getTimeStamp());
        xSemaphoreGive(consoleSem);
      }
      deregisterThread(myThread);
      vTaskDelete( NULL );
      return;
    }
  }
  else semFailed ("tcpipSem", __FILE__, __LINE__);
  #ifdef USEWIFI
  if (diagIsRunning && xSemaphoreTake(diagPortSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    diagEnqueue ('e', (char *) "### Starting network/serial receiver service ------------------------------", true);
    xSemaphoreGive(diagPortSem);
  }
  #endif
  wiCliConnected = true;
  setInitialData();
  #ifdef SERIALCTRL
  while (true) {
    hwmThread(myThread);
    while (serial_dev.available()) {
      if (xSemaphoreTake(serialSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
        inChar = serial_dev.read();
        xSemaphoreGive(serialSem);
      }
      else semFailed ("serialSem", __FILE__, __LINE__);
  #else
  if (xSemaphoreTake(shmSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    // set to no tracking
    uint8_t maxMissedKeepAlive = nvs_get_int ("missedKeepAlive", 3);
    if (cmdProtocol == WITHROT && maxMissedKeepAlive > 0) {
      uint16_t keepAliveInterval = nvs_get_int ("relayKeepAlive", 60);
      if (maxMissedKeepAlive < 1 || maxMissedKeepAlive > 20) maxMissedKeepAlive = 20;
      if (keepAliveInterval  < 1) keepAliveInterval = 1;
      maxKeepAliveTO = ((keepAliveInterval * maxMissedKeepAlive) + 1 ) * uS_TO_S_FACTOR;
    }
    else maxKeepAliveTO = 0;
    xSemaphoreGive(shmSem);
  }
  while (netConnState (1)) {
    hwmThread(myThread);
    if (++connChkCount > 20) {  // Reduce calls to connected check, and cache in wiCliConnected variable
      connChkCount = 0;
      // if using obsessive checks, require 3 connection failures to declare connection dead
      // if (obsessive && (!client.connected()) && (!client.connected()) && (!client.connected()) && wiCliConnected) {
      if (obsessive && wiCliConnected && !client.connected()) {
        wiCliConnected = false;
        if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
          Serial.printf ("%s connection closed to server\r\n", getTimeStamp());
          xSemaphoreGive(consoleSem);
        }
      }
    }
    while (netConnState(2)) {
      hwmThread(myThread);
      checkVar = 0;
      // wait for a character to become available - read sometimes fails if there is none available
      while (checkVar == 0) {
        if (xSemaphoreTake(tcpipSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
          if (client.available()) checkVar = 1;
          xSemaphoreGive(tcpipSem);
        }
        if (checkVar == 0) delay (10);  // relinquish the tcpipSem for 1/100 th second
      }
      // Now we should have something to read attempt to avoid uncaught exception on some reads
      if (xSemaphoreTake(tcpipSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
        readState = client.read((uint8_t*)&inChar, 1);
        xSemaphoreGive(tcpipSem);
      }
      else semFailed ("tcpipSem", __FILE__, __LINE__);
  #endif
      if (readState == 1) {
        if (inChar == '\r' || inChar == '\n' || (cmdProtocol==DCCEX && inChar=='>') || bufferPtr == (NETWBUFFSIZE-1)) {
          if (bufferPtr > 0) {
            #ifndef SERIALCTRL
            if (xSemaphoreTake(shmSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) { // Value can change asynchronous by JMRI server
              if (maxKeepAliveTO != 0 && cmdProtocol==WITHROT) statusTime = esp_timer_get_time();
              xSemaphoreGive(shmSem);
            }
            #endif
            if (cmdProtocol==DCCEX && inChar=='>') inBuffer[bufferPtr++] = '>';
            inBuffer[bufferPtr] = '\0';
            #ifdef USEWIFI
            if (diagIsRunning && xSemaphoreTake(diagPortSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
              diagEnqueue ('p', (char *) "<-- ", false);
              diagEnqueue ('p', inBuffer, true);
              xSemaphoreGive(diagPortSem);
            }
            #endif
            processPacket (inBuffer);
            bufferPtr = 0;
          }
        }
        else inBuffer[bufferPtr++] = inChar;
      }
    }
    delay (debounceTime);
    if (cmdProtocol == DCCEX) { // send out periodic <s> status request - a keep alive of sorts on an approx 10 minute basis
      if (bumpCount++ > 1000) {
        bumpCount = 0;
        if (statusTime+(600*uS_TO_S_FACTOR) < esp_timer_get_time()) {
          statusTime = esp_timer_get_time();
          txPacket ("<s>");
        }
      }
    }
    #ifndef SERIALCTRL
    else if (xSemaphoreTake(shmSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
      if (maxKeepAliveTO != 0 && bumpCount++ > 30) {
        bumpCount = 0;
        if (esp_timer_get_time() - statusTime > maxKeepAliveTO) {
          xSemaphoreGive(shmSem);
          wiCliConnected = false;
          if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
            Serial.printf ("%s Missed keepalive packet - unresponsive connection\r\n", getTimeStamp());
            xSemaphoreGive(consoleSem);
          }
          #ifdef USEWIFI
          if (diagIsRunning && xSemaphoreTake(diagPortSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
            diagEnqueue ('e', (char *) "### Missed keepalive packet - unresponsive connection ---------------------", true);
            xSemaphoreGive(diagPortSem);
          }
          #endif
        }
        else xSemaphoreGive(shmSem);
      }
      else xSemaphoreGive(shmSem);
    }
    #endif
  }
  #ifndef SERIALCTRL
  client.stop();
  #ifdef TRACKPWR
  digitalWrite(TRACKPWR, LOW);
  #endif
  #ifdef TRACKPWRINV
  digitalWrite(TRACKPWRINV, HIGH);
  #endif
  cmdProtocol = UNDEFINED;
  initialDataSent = false;
  #endif
  #ifdef USEWIFI
  if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    if (WiFi.status() != WL_CONNECTED) Serial.printf ("%s WiFi signal lost\r\n", getTimeStamp());
    Serial.printf ("%s Network connection closed (disconnect)\r\n", getTimeStamp());
    xSemaphoreGive(consoleSem);
  }
  #endif
  if (xSemaphoreTake(tcpipSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    netReceiveOK = false;
    xSemaphoreGive(tcpipSem);
  }
  else semFailed ("tcpipSem", __FILE__, __LINE__);
  #ifdef USEWIFI
  if (diagIsRunning && xSemaphoreTake(diagPortSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    diagEnqueue ('e', (char *) "### Stopping network/serial receiver service ------------------------------", true);
    xSemaphoreGive(diagPortSem);
  }
  #endif
  deregisterThread(myThread);
  vTaskDelete( NULL );
}


#ifndef SERIALCTRL
bool netConnState (uint8_t chkmode)
{
  bool retval = false;

  if (xSemaphoreTake(tcpipSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    switch (chkmode) {
    case 1: retval = (APrunning || WiFi.status() == WL_CONNECTED) && wiCliConnected;
            break;
    case 2: retval = (APrunning || WiFi.status() == WL_CONNECTED) && wiCliConnected && client.available()>0;
            break;
    }
    xSemaphoreGive(tcpipSem);
  }
  else {
    semFailed ("tcpipSem", __FILE__, __LINE__);
    if (chkmode == 1) retval = true;   ///need to assume something else is holding the semaphore and all is actually OK
  }
  return (retval);
}
#endif

void processPacket (char *packet)
{
  if (packet == NULL || packet[0]=='\0') return;
  if (debuglevel>2 && xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    Serial.printf ("%s processPacket(%s)\r\n", getTimeStamp(), packet);
    xSemaphoreGive(consoleSem);
  }
  if (showPackets) {
    if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
      Serial.printf ("<-- %s\r\n", packet);
      xSemaphoreGive(consoleSem);
    }
  }
  else {
    bool displayIt = false;
    if (xSemaphoreTake(shmSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
      displayIt = showNextPacket;
      showNextPacket = false;
      xSemaphoreGive(shmSem);
    }
    if (displayIt && xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
      Serial.printf ("<-- %s\r\n", packet);
      xSemaphoreGive(consoleSem);
    }
  }
  #ifdef RELAYPORT
  if (xSemaphoreTake(relaySvrSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    localinPkts++;
    xSemaphoreGive(relaySvrSem);
  }
  // if (packet != NULL && packet[0] == '<') { // Stuff that is worth forwarding
  if (packet != NULL) { // Stuff that is worth forwarding
    if (relayMode == DCCRELAY) { // if relaying DCC-Ex, just forward to any connected connections
      uint16_t packetLength = strlen(packet) + 2;
      char relayPacket[packetLength];
      strcpy (relayPacket, packet);
      strcat (relayPacket, "\r\n");
      // for (uint8_t n=0; n<maxRelay; n++) if (remoteSys != NULL && remoteSys[n].client != NULL && ((!obsessive) || remoteSys[n].client->connected() || remoteSys[n].client->connected() || remoteSys[n].client->connected())) {
      for (uint8_t n=0; n<maxRelay; n++) if (remoteSys != NULL && remoteSys[n].client != NULL && (!obsessive || remoteSys[n].client->connected())) {
        reply2relayNode (&remoteSys[n], relayPacket);
      }
    }
  }
  #endif
  // First handle some simple things
  if (strncmp (packet, "VN", 2) == 0 || strncmp (packet, "PFC", 3) == 0) {  // protocol version
    // Version number
    if (cmdProtocol != WITHROT) { // Looks like WITHROT, but we have defaulted to the wrong thing
      cmdProtocol = WITHROT;
      setInitialData();
    }
    if (strncmp (packet, "VN", 2) == 0 && strcmp (packet, "VN2.0") != 0) {
      if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
        Serial.printf  ("%s Warning: Unexpected WiThrottle protocol version not supported.\r\n", getTimeStamp());
        Serial.print   ("         Expected VN2.0, found ");
        Serial.println (packet);
        xSemaphoreGive(consoleSem);
      }
    }
  }
  else {
    switch (cmdProtocol) {
      case WITHROT:
        processWiThrotPacket (packet);
        break;
      case DCCEX:
        processDccPacket (packet);
        break;
      default:
        if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
          Serial.printf ("%s Warning: Received packet for unknown protocol.\r\n", getTimeStamp());
          xSemaphoreGive(consoleSem);
        }
        break;
    }
  }
}
