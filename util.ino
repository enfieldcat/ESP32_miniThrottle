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


int util_str2int(char *string)
{
  char *tptr;
  long result;

  if (string==NULL || strlen(string)==0) return(0);
  result = strtol (string, &tptr, 10);

  return ((int) result);
}


/*
 * Routine to check if a string contains an integer.
 */
bool util_str_isa_int (char *inString)
{
  bool retval = true;
  int  howlong = strlen(inString);
  if (inString==NULL || strlen(inString)==0) return(false);
  for (int n=0; n<howlong; n++) {
    if ((inString[n]>='0' && inString[n]<='9') || (n==0 && (inString[n]=='+' || inString[n]=='-'))) {
      // it looks integer!
    }
    else retval = false;
  }
  return (retval);
}


float util_str2float (char *string)
{
  return ((float)(strtod (string, NULL)));
}


/*
 * Homespun float to string function with dp decimal points
 */
char* util_ftos (float value, int dp)
{
  static char retval[32];
  //float mult;
  //int ws;
  //int64_t intPart;
  char format[15];

  if (dp<=0) sprintf(format, "%%1.0lf");
  else sprintf (format, "%%%d.%dlf", (dp+2), dp);
  sprintf (retval, format, value);
  return (retval);
}

/*
 * Return a string value of uint8_t
 */
char* util_bin2str (uint8_t inVal)
{
  static char retVal[10];

  retVal[0] = '\0';
  for (uint8_t mask=128; mask>0; mask = mask >> 1) {
    if ((inVal & mask) > 0) strcat (retVal, "1");
    else strcat (retVal, "0");
    if (mask == 16) strcat (retVal, "-");
  }
  return (retVal);
}

/*
 * Return a printable time stamp
 */
char* getTimeStamp()
{
  static char retVal[9];
  uint8_t secs;
  uint32_t mins;
  uint hours;
  bool usinglocal = true;
  if (useUTCtimestamp) {
    struct tm timeinfo;
    if (getLocalTime(&timeinfo)){
      usinglocal = false;
      hours = timeinfo.tm_hour;
      mins  = timeinfo.tm_min;
      secs  = timeinfo.tm_sec; 
    } else
      mins = esp_timer_get_time() / uS_TO_S_FACTOR;
  } else {
    mins = esp_timer_get_time() / uS_TO_S_FACTOR;
  }
  if (usinglocal) {
    secs  = mins % 60;
    mins  = mins / 60;
    hours = (mins / 60) % 100;
    mins  = mins % 60;
  }
  sprintf (retVal, "%02d:%02d:%02d", hours, mins, secs);
  return (retVal);
}

/*
 * return Fastclock time as a string
 */
void timeFormat (char *tString, uint32_t tint)
{
  const char *indicator[2] = {"am", "pm"};
  uint8_t formatType = nvs_get_int("clockFormat", 0);
  uint8_t indexer = 0;
  uint32_t time = (tint / 60) % 1440;  // seconds => minutes conversion
  if (time > 720 && formatType == 2) { // am/pm
    time = time - 720;
    indexer = 1;
  }
  switch (formatType) {
    case 0 : sprintf (tString, "%02d:%02d", time/60, time%60);
             break;
    case 1 : sprintf (tString, "%02dh%02d", time/60, time%60);
             break;
    case 3 : if (time<60) time+=720; 
             sprintf (tString, "%2d:%02d %s", time/60, time%60, indicator[indexer]);
             break;
    default : if (time<60) time+=720; 
             sprintf (tString, "%2d:%02d", time/60, time%60);
             break;
  }
}

/*
 * Print semaphore failure
 */
void semFailed (const char *semName, const char *fileName, const int line)
{
  if (debuglevel>1 && xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    Serial.printf ("%s Failed to acquire %s at %s %d\r\n", getTimeStamp(), semName, fileName, line);
    xSemaphoreGive(consoleSem);
  }
}

/*
 * Simple swap routine for sorting
 */
void swapRecord (void *lowRec, void *hiRec, int recSize)
{
  uint8_t recBuffer[recSize];

  memcpy (recBuffer, (uint8_t*) lowRec, recSize);
  memcpy ((uint8_t*) lowRec, (uint8_t*) hiRec, recSize);
  memcpy ((uint8_t*) hiRec, recBuffer, recSize);
}

/*
 * Simple bubble sort for locos, not most efficient sort but simple to debug
 */
void sortLoco()
{
  bool hasSwapped = true;
  uint8_t limit = locomotiveCount - 1;


  if (debuglevel>2 && xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    Serial.printf ("%s sortLoco()\r\n", getTimeStamp());
    xSemaphoreGive(consoleSem);
  }

  if (locomotiveCount > 1) {
    while (hasSwapped) {
      hasSwapped = false;
      for (uint8_t n=0; n<limit; n++) {
        if (strcasecmp (locoRoster[n].name, locoRoster[n+1].name) > 0) {
          hasSwapped = true;
          swapRecord (&locoRoster[n], &locoRoster[n+1], sizeof(struct locomotive_s));
        }
      }
    }
  }
}


/*
 * Simple bubble sort for turnouts, not most efficient sort but simple to debug
 */
// Generic sort
void sortTurnout()
{
  if (debuglevel>2 && xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    Serial.printf ("%s sortTurnout()\r\n", getTimeStamp());
    xSemaphoreGive(consoleSem);
  }
  sortTurnout (turnoutList, turnoutCount);
}

// allow sort in temporary structures too
void sortTurnout(struct turnout_s *turnoutList, uint8_t turnoutCount)
{
  bool hasSwapped = true;
  uint8_t limit = turnoutCount - 1;

  if (turnoutList == NULL) return;
  if (debuglevel>2 && xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    Serial.printf ("%s sortTurnout(%x, %d)\r\n", getTimeStamp(), turnoutList, turnoutCount);
    xSemaphoreGive(consoleSem);
  }

  if (turnoutCount > 1) {
    while (hasSwapped) {
      hasSwapped = false;
      for (uint8_t n=0; n<limit; n++) {
        if (strcasecmp (turnoutList[n].userName, turnoutList[n+1].userName) > 0) {
          hasSwapped = true;
          swapRecord (&turnoutList[n], &turnoutList[n+1], sizeof(struct turnout_s));
        }
      }
    }
  }
}


/*
 * Simple bubble sort for turnouts, not most efficient sort but simple to debug
 */
void sortRoute()
{

  if (debuglevel>2 && xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    Serial.printf ("%s sortRoute()\r\n", getTimeStamp());
    xSemaphoreGive(consoleSem);
  }

  if (routeCount > 1) {
    bool hasSwapped = true;
    uint8_t limit = routeCount - 1;
    
    while (hasSwapped) {
      hasSwapped = false;
      for (uint8_t n=0; n<limit; n++) {
        if (strcasecmp (routeList[n].userName, routeList[n+1].userName) > 0) {
          hasSwapped = true;
          swapRecord (&routeList[n], &routeList[n+1], sizeof(struct route_s));
        }
      }
    }
  }
}

// Convert degrees C to F
float util_ctof (float celcius)
{
  return ((celcius * (9.00/5.00)) + 32);
}

// Convert degrees F to C
float util_ftoc (float fahrenheit)
{
  return ((fahrenheit - 32) / 1.8);
}

// Convert radians to degrees
float util_rtod (float radian)
{
  return (radian * 57.295779513);
}

// Convert degrees to radians
float util_dtor (float degree)
{
  return (degree * 0.01745329252);
}

char util_menuKeySwap(char inChar)
{
  char retval=inChar;
  bool isMenu = false;

  if (xSemaphoreTake(shmSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    if (menuMode) isMenu = true;
    xSemaphoreGive(shmSem);
  }
  if (isMenu) {   // when driving menus, use numbers as arrows
    switch (inChar) {
      case 'U': retval = 'D' ; break;  // transpose meaning of up and down
      case 'D': retval = 'U' ; break;
      case '2': retval = 'D' ; break;  // 2 acts as down
      case '8': retval = 'U' ; break;  // 8 acts as up
      case '4': retval = 'L' ; break;  // 4 as left
      case '5': retval = 'S' ; break;  // 5 as select
      case '6': retval = 'R' ; break;  // 6 as right
      case '0': retval = 'E' ; break;  // 0 as escape
      case '#': retval = 'S' ; break;  // # as select
    }
  }
  return(retval);
}


#ifdef FILESUPPORT
// directory listing of SPiffs filesystem
// cf: https://github.com/espressif/arduino-esp32/blob/master/libraries/SPIFFS/examples/SPIFFS_Test/SPIFFS_Test.ino
void util_listDir(fs::FS &fs, const char * dirname, uint8_t levels){
  char msgBuffer[80];
  if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    Serial.printf("Listing directory: %s\r\n", dirname);
    xSemaphoreGive(consoleSem);
  }

  File root = fs.open(dirname);
  if(!root){
    if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
      Serial.println ("- failed to open directory");
      xSemaphoreGive(consoleSem);
    }
    return;
  }
  if(!root.isDirectory()){
    if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
      Serial.println(" - not a directory");
      xSemaphoreGive(consoleSem);
    }
    return;
  }

  File file = root.openNextFile();
  while(file){
    if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
      for (uint8_t space=0; space<levels; space++) Serial.print ("  ");
      xSemaphoreGive(consoleSem);
    }
    if(file.isDirectory()){
      if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
        Serial.print  ("  DIR : ");
        Serial.println((char*)file.name());
        xSemaphoreGive(consoleSem);
      }
      util_listDir(fs, file.name(), levels +1);
    } 
    else {
      if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
        Serial.print  ("  FILE: ");
        Serial.print  ((char*)file.name());
        sprintf (msgBuffer, "%d", (uint)file.size());
        Serial.print  ("\tSIZE: ");
        Serial.println(msgBuffer);
        xSemaphoreGive(consoleSem);
      }
    }
    file = root.openNextFile();
  }
  if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    Serial.printf  ("%d bytes used of %d available (%s%% used)\r\n", SPIFFS.usedBytes(), SPIFFS.totalBytes(), util_ftos((float)(SPIFFS.usedBytes()*100)/(float)SPIFFS.totalBytes(), 2));
    xSemaphoreGive(consoleSem);
  }
}

void util_deleteFile(fs::FS &fs, const char * path){
  if (!fs.exists(path)) {
    if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
      Serial.println ("  - File does not exist");
      xSemaphoreGive(consoleSem);
    }
    return;
  }
  if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    Serial.print   ("Deleting file: ");
    Serial.println ((char*) path);
    if(fs.remove(path)){
      Serial.println("  - file deleted");
    } else {
      Serial.println("  - delete failed");
    }
    xSemaphoreGive(consoleSem);
  }
}

char* util_loadFile(fs::FS &fs, const char* path)
{
  return util_loadFile (fs, path, NULL);
}

// read a file into memory
// return value is memory location of loaded file
// return size of file in sizeOfFile if not NULL
char* util_loadFile(fs::FS &fs, const char* path, int* sizeOfFile)
{
  char *retval = NULL;
  int fileSize = 0;
  int ptr = 0;

  if (sizeOfFile!=NULL) *sizeOfFile = 0;
  else if (path[0] != '/') {
    if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
      Serial.printf ("  - File name does not start with /\r\n");
      xSemaphoreGive(consoleSem);
    }
  }
  if (!fs.exists(path)) {
    if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
      Serial.printf ("  %s - File does not exist\r\n", path);
      xSemaphoreGive(consoleSem);
    }
    return (retval);
  }
  File file = fs.open(path);
  if(!file){
    if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
      Serial.printf ("  %s - failed to open file for reading\r\n", path);
      xSemaphoreGive(consoleSem);
    }
    return (retval);
  }
  if(file.isDirectory()){
    if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
      Serial.printf ("  %s - Cannot open directory for reading\r\n", path);
      xSemaphoreGive(consoleSem);
      file.close();
    }
    return (retval);
  }
  fileSize = file.size() + 1;
  if (usePSRAM) retval = (char*) ps_malloc (fileSize);
  else retval = (char*) malloc (fileSize);
  if (retval != NULL) {
    while(file.available() && ptr<fileSize){
      retval[ptr++] = file.read();
    }
    file.close();
    retval[fileSize-1] = '\0';  // Ensure data ends with a null terminator character
  }
  else {
    if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
      Serial.printf ("  - Cannot allocate %d bytes to load %s\r\n", fileSize, path);
      xSemaphoreGive(consoleSem);
    }
  }
  if (retval!=NULL && sizeOfFile!=NULL) *sizeOfFile = fileSize;

  return (retval);
}


void util_readFile(fs::FS &fs, const char * path, bool replay) {
  uint8_t inChar;
  uint8_t bufPtr = 0;
  uint8_t cmdBuffer[BUFFSIZE];
  
  if (path == NULL) {
    if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
      Serial.println ("Missing file name");
      xSemaphoreGive(consoleSem);
    }
    return;
  }
  if (path[0] != '/') {
    if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
      Serial.println ("WARNING: Name does not start with /");
      xSemaphoreGive(consoleSem);
    }
  }
  if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    Serial.print   ("Reading file: ");
    Serial.println ((char*) path);
    xSemaphoreGive(consoleSem);
  }

  if (!fs.exists(path)) {
    if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
      Serial.printf ("  %s - File does not exist\r\n", path);
      xSemaphoreGive(consoleSem);
    }
    return;
  }
  File file = fs.open(path);
  if(!file){
    if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
      Serial.printf("  %s - failed to open file for reading\r\n", path);
      xSemaphoreGive(consoleSem);
    }
    return;
  }
  if(file.isDirectory()){
    if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
      Serial.printf("  %s - Cannot open directory for reading\r\n", path);
      xSemaphoreGive(consoleSem);
    }
    return;
  }

  if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {  
    Serial.println ("--- read from file -----------------------");
    Serial.println ("");
    while(file.available()){
      inChar = (uint8_t) file.read();
      if (inChar == '\n') {
        Serial.print('\r');
        if (replay || bufPtr == BUFFSIZE){
          cmdBuffer[bufPtr] = '\0';
          if (cmdBuffer[0] != '#') processSerialCmd((char*) cmdBuffer); // if 1st char in line is a '#' it is a comment
          bufPtr = 0;
        }
      }
      else if (replay) {
        cmdBuffer[bufPtr++] = inChar;
        if (bufPtr == BUFFSIZE) bufPtr = 0; // overflow, line too long so truncate
      }
      Serial.print((char) inChar);
    }
    file.close();
    Serial.println ("");
    Serial.println ("--- end of file --------------------------");
    xSemaphoreGive(consoleSem);
  }
}

void util_writeFile (fs::FS &fs, const char * path)
{
  if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    Serial.print   ("Writing file: ");
    Serial.print   ((char*) path);
    Serial.println ("  -  Use \".\" on a line of its own to stop writing.");
    xSemaphoreGive(consoleSem);
  }

  if (fs.exists(path)) fs.remove(path);
  writeFile = fs.open(path, FILE_WRITE);
  if(!writeFile){
    if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
      Serial.println("  - failed to open file for writing");
      xSemaphoreGive(consoleSem);
    }
  }
  else writingFile = true;
}

void util_closeWriteFile()
{
  writeFile.close();
  writingFile = false;
}

void util_appendWriteFile (char* content)
{
  writeFile.println(content);
}

void util_format_spiffs()
{
  SPIFFS.format();
}

#ifdef USEWIFI
#ifndef NOHTTPCLIENT
void getHttp2File (fs::FS &fs, char *url, char *fileName)
{
  HTTPClient *httpClient = NULL;
  char http_certFile[42];
  uint8_t *inBuffer = NULL;
  int16_t inLength = 100;

  if (url == NULL || fileName == NULL) return;
  if (strncmp (url, "http://", 7) != 0 && strncmp (url, "https://", 8) != 0) {
    if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
      Serial.println ("URL should start with \"http://\" or \"https://\"");
      xSemaphoreGive(consoleSem);
    }
  }
  if (fileName[0] != '/') {
    if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
      Serial.println ("Filename should start with \"/\"");
      xSemaphoreGive(consoleSem);
    }
  }
  nvs_get_string ((char*) "web_certFile", http_certFile, CERTFILE, sizeof(http_certFile));
  if (http_certFile[0]!='\0') rootCACertificate = util_loadFile(SPIFFS, http_certFile);
  else rootCACertificate = NULL;
  WiFiClient *inStream = getHttpStream(url, rootCACertificate, httpClient);
  if (inStream != NULL) {
    if (fs.exists(fileName)) fs.remove(fileName);
    writeFile = fs.open(fileName, FILE_WRITE);
    if(!writeFile){
      if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
        Serial.print  (fileName);
        Serial.println(" - failed to open file for writing");
        xSemaphoreGive(consoleSem);
      }
    }
    else {
      if (usePSRAM) inBuffer = (uint8_t*) ps_malloc (WEB_BUFFER_SIZE);
      else inBuffer = (uint8_t*) malloc (WEB_BUFFER_SIZE);
      if (inBuffer!=NULL) {
        while (inLength>0) {
          inLength = inStream->read(inBuffer, WEB_BUFFER_SIZE);
          if (inLength>0) writeFile.write (inBuffer, inLength);
        }
        free (inBuffer);
      }
      writeFile.close();
    }
  }
  else if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    Serial.print   ("Failed to open URL: ");
    Serial.println (url);
    xSemaphoreGive(consoleSem);
  }
  if (httpClient != NULL) closeHttpStream (httpClient);
}
#endif


/*
 * Open a stream to read http/s data
 */
#ifndef NOHTTPCLIENT
WiFiClient* getHttpStream (char *url, const char *cert, HTTPClient *http)
{
  WiFiClient *retVal = NULL;
  int httpCode;

  http = new HTTPClient;
  if (strncmp (url, "https://", 8) == 0 && cert != NULL) {
    http->begin (url, cert);
  }
  else {
    http->begin (url);
  }
  httpCode = http->GET();
  if (httpCode == HTTP_CODE_OK) {
    retVal = http->getStreamPtr();
  }
  else if (httpCode<0) {
    if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
      Serial.printf ("Error connecting to web server: %d on %s", httpCode, url);
      xSemaphoreGive(consoleSem);
    }
  }
return (retVal);
}
#endif

/*
 * Close http stream once done
 */
#ifndef NOHTTPCLIENT
void closeHttpStream(HTTPClient *http)
{
  if (http!= NULL) {
    http->end();
    http->~HTTPClient();
    http = NULL;
  }
}
#endif
#endif  //  USEWIFI

void defaultCertExists(fs::FS &fs)
{
  #ifdef USEWIFI
  if(!fs.exists(CERTFILE)){
    if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
      Serial.print ("Missing default certificate file, creating ");
      Serial.println (CERTFILE);
      xSemaphoreGive(consoleSem);
    }
    File defCertFile = fs.open( CERTFILE, FILE_WRITE);
    if(!defCertFile){
      if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
        Serial.println("  - failed to open file for writing");
        xSemaphoreGive(consoleSem);
      }
    }
    else {
      defCertFile.print (defaultCertificate);
      defCertFile.close();
    }
  }
  #endif  // USEWIFI
}

void sampleConfigExists(fs::FS &fs)
{
  if(!fs.exists(DEFAULTCOMMAND)){
    if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
      Serial.print ("Missing sample command file, creating ");
      Serial.println (DEFAULTCOMMAND);
      xSemaphoreGive(consoleSem);
    }
    File defCertFile = fs.open(DEFAULTCOMMAND, FILE_WRITE);
    if(!defCertFile){
      if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
        Serial.println("  - failed to open sample command file for writing");
        xSemaphoreGive(consoleSem);
      }
    }
    else {
      defCertFile.print (sampleCommand);
      defCertFile.close();
    }
  }
  if(!fs.exists(DEFAULTCONF)){
    if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
      Serial.print ("Missing sample configuration file, creating ");
      Serial.println (DEFAULTCONF);
      xSemaphoreGive(consoleSem);
    }
    File defConfFile = fs.open(DEFAULTCONF, FILE_WRITE);
    if(!defConfFile){
      if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
        Serial.println("  - failed to open sample configuration file for writing");
        xSemaphoreGive(consoleSem);
      }
    }
    else {
      defConfFile.print (sampleConfig);
      defConfFile.close();
    }
  }
  if(!fs.exists(DEFAULTAUTO)) {
    if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
      Serial.print ("Missing sample automation file, creating ");
      Serial.println (DEFAULTAUTO);
      xSemaphoreGive(consoleSem);
    }
    File defAutoFile = fs.open(DEFAULTAUTO, FILE_WRITE);
    if(!defAutoFile){
      if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
        Serial.println("  - failed to open sample automation file for writing");
        xSemaphoreGive(consoleSem);
      }
    }
    else {
      defAutoFile.print (sampleAuto);
      defAutoFile.close();
    }
  }
}
#endif    // FILESUPPORT

#if ( defined WEBLIFETIME ) && ( defined FILESUPPORT )
void defaultCssFileExists(fs::FS &fs)
{
  if(!fs.exists(CSSFILE)){
    if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
      Serial.print   ("Missing default css file, creating ");
      Serial.println (CSSFILE);
      xSemaphoreGive (consoleSem);
    }
    // file.close();
    File defCssFile = fs.open( CSSFILE, FILE_WRITE);
    if(!defCssFile){
      if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
        Serial.print   ("Failed to open file for writing: ");
        Serial.println (CSSFILE);
        xSemaphoreGive (consoleSem);
      }
    }
    else {
      defCssFile.print (cssTemplate);
      defCssFile.close ();
    }
  }
  if(!fs.exists(FAVICON)){
    if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
      Serial.print   ("Missing default icon file, creating ");
      Serial.println (FAVICON);
      xSemaphoreGive (consoleSem);
    }
    // file.close();
    File defCssFile = fs.open( FAVICON, FILE_WRITE);
    if(!defCssFile){
      if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
        Serial.print   ("Failed to open icon file for writing: ");
        Serial.println (FAVICON);
        xSemaphoreGive (consoleSem);
      }
    }
    else {
      defCssFile.write (favIcon, sizeof(favIcon));
      defCssFile.close ();
    }
  }
}
#endif  //  WEBLIFETIME


// Thread info control
uint32_t registerThread (char *name)
{
  bool searching = true;
  uint32_t retVal = 999999;

  if (xSemaphoreTake(sharedVarSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    for (uint8_t n=0; n<MAXSYSPROCS && searching; n++) {
      if (sysProcTable[n].status == PROCFREE) {
        searching = false;
        retVal    = nextSysProcID++;
        sysProcTable[n].id         = retVal;
        sysProcTable[n].status     = PROCRUN;
        sysProcTable[n].memoryHWM  = uxTaskGetStackHighWaterMark(NULL);
        sysProcTable[n].memoryInit = sysProcTable[n].memoryHWM;
        strcpy (sysProcTable[n].start, getTimeStamp());
        if (strlen(name)>16) {
          strncpy (sysProcTable[n].name, name, 16);
          sysProcTable[n].name[16] = '\0';
        }
        strcpy (sysProcTable[n].name, name);
      }
    }
    xSemaphoreGive(sharedVarSem);
  }
  return (retVal);
}

void deregisterThread (uint32_t threadID)
{
  bool searching = true;

  for (uint8_t n=0; n<MAXSYSPROCS && searching; n++) {
    if (sysProcTable[n].id == threadID) {
      searching = false;
      sysProcTable[n].status = PROCFREE;
    }
  }
}

void hwmThread(int32_t threadID)
{
  bool searching = true;

  for (uint8_t n=0; n<MAXSYSPROCS && searching; n++) {
    if (sysProcTable[n].id == threadID) {
      searching = false;
      sysProcTable[n].memoryHWM = uxTaskGetStackHighWaterMark(NULL);
    }
  }
}

void printSysProcTable()
{
  char message[64];
  if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    sprintf (message, "%6s %-16s %-10s %-7s %-7s", "Thread", "Name", "Start", "MemFree", "MemUsed");
    Serial.printf ("%s\r\n", message);
    #ifdef USEWIFI
    if (diagIsRunning && xSemaphoreTake(diagPortSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
      diagEnqueue ('s', (char*) message, true);
      xSemaphoreGive(diagPortSem);
    }
    #endif
    for (uint8_t n=0; n<MAXSYSPROCS; n++) {
      if (sysProcTable[n].status == PROCRUN) {
        sprintf (message, "%6d %-16s %-10s %7d %7d", sysProcTable[n].id, sysProcTable[n].name, sysProcTable[n].start, sysProcTable[n].memoryHWM, (sysProcTable[n].memoryInit - sysProcTable[n].memoryHWM));
        Serial.printf ("%s\r\n", message);
        #ifdef USEWIFI
        if (diagIsRunning && xSemaphoreTake(diagPortSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
          diagEnqueue ('s', (char*) message, true);
          xSemaphoreGive(diagPortSem);
        }
        #endif
      }
    }
  xSemaphoreGive(consoleSem);
  }
}
