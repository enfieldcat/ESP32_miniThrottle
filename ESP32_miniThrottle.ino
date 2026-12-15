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
 * Reference Page: https://www.jmri.org/help/en/package/jmri/jmrit/withrottle/Protocol.shtml
 */
#include "miniThrottle.h"
#include "static_defs.h"

extern pinVar_s pinVars[];
// Initialize the OLED display using i2c interface, Adjust according to display device
// DisplaySSD1306_128x64_I2C display(-1); // or (-1,{busId, addr, scl, sda, frequency})
#ifdef SSD1306
DisplaySSD1306_128x64_I2C display (-1,{0, DISPLAYADDR, SCK_DISP_PIN, SDA_DISP_PIN, (uint32_t) -1});
#endif
#ifdef SH1106
DisplaySH1106_128x64_I2C display (-1,{0, DISPLAYADDR, SCK_DISP_PIN, SDA_DISP_PIN, (uint32_t) -1});
#endif
#ifdef SSD1327
DisplaySSD1327_128x128_I2C display (-1,{0, DISPLAYADDR, SCK_DISP_PIN, SDA_DISP_PIN, (uint32_t) -1});
#endif
#ifdef ST7735
// params {reset, {busid, cs, dc, freq, scl, sca}}
// reset may be -1 if not used, otherwise -1 => defaults
DisplayST7735_128x160x16_SPI display(SPI_RESET,{-1, SPI_CS, SPI_DC, 0, SPI_SCL, SPI_MOSI});
#endif
#ifdef ST7789
DisplayST7789_135x240x16_SPI display(SPI_RESET,{-1, SPI_CS, SPI_DC, 0, SPI_SCL, SPI_MOSI});
#endif
#ifdef ILI9341
DisplayILI9341_240x320x16_SPI display(SPI_RESET,{-1, SPI_CS, SPI_DC, 0, SPI_SCL, SPI_MOSI});
#endif

#ifdef USEWIFI
// WiFi Server Definitions
WiFiClient client;                    // client to use for connection to CS
WiFiClient diagServerClient[MAXDIAGCONNECT];
#endif
#ifdef SERIALCTRL
HardwareSerial serial_dev(1);  // serial port to use when connection directly to DCC-Ex
#endif
SemaphoreHandle_t nvsSem       = xSemaphoreCreateMutex();  // only one thread to access nvs at a time
SemaphoreHandle_t serialSem    = xSemaphoreCreateMutex();  // only one thread to access serial to dcc-ex at a time
SemaphoreHandle_t consoleSem   = xSemaphoreCreateMutex();  // only aalow one message to be written console at a time
SemaphoreHandle_t velociSem    = xSemaphoreCreateMutex();  // used for velocity / direction changes table lock of locomotives
SemaphoreHandle_t functionSem  = xSemaphoreCreateMutex();  // used for setting functions - table lock of all functions
SemaphoreHandle_t turnoutSem   = xSemaphoreCreateMutex();  // used for setting turnouts  - table lock of all turnouts
SemaphoreHandle_t routeSem     = xSemaphoreCreateMutex();  // used for setting routes    - table lock of all routes
SemaphoreHandle_t shmSem       = xSemaphoreCreateMutex();  // shared memory for used for moved blocks of data between tasks/threads
SemaphoreHandle_t sharedVarSem = xSemaphoreCreateMutex();  // shared memory user for things such as wifi status check
// Normal TCP/IP operations work OK in single threaded environment, but benefits from semaphore protection in multi-threaded envs
// This does lead to kludges to keep operations such as available() outside if or while logic to maintain runtime stability.
SemaphoreHandle_t tcpipSem     = xSemaphoreCreateMutex();
SemaphoreHandle_t fastClockSem = xSemaphoreCreateMutex();  // for sending/receiving/displaying fc messages
#ifdef USEWIFI
SemaphoreHandle_t diagPortSem  = xSemaphoreCreateMutex();  // try to only enqueue one message at a time
SemaphoreHandle_t rescanSem    = xSemaphoreCreateMutex();  // only one scan of wifi networks at any time
SemaphoreHandle_t staBgStartSem= xSemaphoreCreateMutex();  // only one background start of STA networks at any time
#endif
SemaphoreHandle_t procSem      = xSemaphoreCreateMutex();  // Process control Semaphore
#ifdef WEBLIFETIME
SemaphoreHandle_t webServerSem = xSemaphoreCreateMutex();  // used by different web server threads
#endif
#ifdef BACKLIGHTPIN
SemaphoreHandle_t screenSvrSem = xSemaphoreCreateMutex();  // used to coordinate screen/menu blanking
#endif
#ifdef RELAYPORT
SemaphoreHandle_t relaySvrSem  = xSemaphoreCreateMutex();  // used by various relay threads to coordinate memory/dcc-ex access
#endif
#ifdef OTAUPDATE
#ifndef NOHTTPCLIENT
SemaphoreHandle_t otaSem       = xSemaphoreCreateMutex();  // used to ensure only one ota activity at a time
HTTPClient *otaHttp            = new HTTPClient();         // Client used for update
#endif
#endif
QueueHandle_t cvQueue          = xQueueCreate (2,  sizeof(int16_t));  // Queue for querying CV Values
QueueHandle_t keyboardQueue    = xQueueCreate (3,  sizeof(char));     // Queue for keyboard type of events
QueueHandle_t keyReleaseQueue  = xQueueCreate (3,  sizeof(char));     // Queue for keyboard release type of events
QueueHandle_t locoUpdateQueue  = xQueueCreate (3,  sizeof(char));     // Queue for signaling change required to loco driving display
QueueHandle_t dccAckQueue      = xQueueCreate (10, sizeof(uint8_t));  // Queue for dcc updates, avoid flooding of WiFi
QueueHandle_t dccLocoRefQueue  = xQueueCreate (10, sizeof(uint8_t));  // Queue for dcc locomotive speed and direction changes
QueueHandle_t dccTurnoutQueue  = xQueueCreate (10, sizeof(uint8_t));  // Queue for dcc turnout data
QueueHandle_t dccRouteQueue    = xQueueCreate (10, sizeof(uint8_t));  // Queue for dcc route data
QueueHandle_t dccOffsetQueue   = xQueueCreate (10, sizeof(uint8_t));  // Queue for dcc array offsets for setup of data
#ifdef USEWIFI
QueueHandle_t diagQueue        = xQueueCreate (256, sizeof(char));    // diagnostic data queue.
#endif
struct sysProcTable_s *sysProcTable = (struct sysProcTable_s*) malloc (sizeof(struct sysProcTable_s) * MAXSYSPROCS); // Table of threads
struct locomotive_s   *locoRoster   = (struct locomotive_s*) malloc (sizeof(struct locomotive_s) * MAXCONSISTSIZE);
struct turnoutState_s *turnoutState = NULL;  // table of turnout states
struct turnout_s      *turnoutList  = NULL;  // table of turnouts
struct routeState_s   *routeState   = NULL;  // table of route states
struct route_s        *routeList    = NULL;  // table of routes
char *sharedMemory = NULL;     // inter process communication shared memory buffer
static const char *baseMenu[]  = { "Locomotives", "Turnouts", "Routes", "Track Power", "CV Programming", "Configuration" };
#ifdef BACKLIGHTPIN
#ifdef SCREENSAVER
uint64_t screenActTime  = 0;   // time stamp of last user activity
uint64_t blankingTime   = 0;   // min time prior to blanking
#endif
uint16_t backlightValue = 200; // backlight brightness 0-255
#endif
#ifndef NODISPLAY
int screenWidth      = 0;      // screen geometry in pixels
int screenHeight     = 0;
#endif
int keepAliveTime    = 10;     // WiThrottle keepalive time
#ifdef BRAKEPRESPIN
int brakePres        = 0;      // brake pressure register
#endif
uint32_t fc_time = 36;         // in jmri mode we can receive fast clock, in relay mode we can send it, 36s past midnight => not updated
uint32_t flash_size = 0;
float sharedRegister[REGISTERCOUNT];
uint32_t defaultLatchVal     = 0;  // bit map of which functions latch
uint32_t defaultLeadVal      = 0;  // bit map of which functions are for lead loco only
uint32_t nextSysProcID       = 0;  // Thread ID - sequential
static const uint16_t routeDelay[]        = {0, 500, 1000, 2000, 3000, 4000}; // selectable delay times when setting route in DCCEX mode
uint16_t numberOfNetworks    = 0;  // count of networks detected in scan of networks
uint16_t initialLoco         = 3;  // lead loco register for in-throttle consists
uint16_t *dccExNumList       = NULL;// List of numeric IDs returned by DCC-Ex when querying Ex-Rail
uint8_t dccExNumListSize     = 0;  // size of the above array
uint8_t locomotiveCount      = 0;  // count of defined locomotives
uint8_t turnoutCount         = 0;  // count of defined turnouts
uint8_t turnoutStateCount    = 0;  // count of defined turnout states
uint8_t routeCount           = 0;  // count of defined routes
uint8_t routeStateCount      = 0;  // count of defined route states
uint8_t lastMainMenuOption   = 0;  // track last selected option in main menu
uint8_t lastLocoMenuOption   = 0;  // track last selected option in locomotive menu
uint8_t lastSwitchMenuOption = 0;  // track last selected option in switch/turnout menu
uint8_t lastRouteMenuOption  = 0;  // track last selected option in route menu
uint8_t debuglevel           = DEBUGLEVEL;
uint8_t charsPerLine;              // using selected font the number chars across display
uint8_t linesPerScreen;            // using selected font the number lines on display
uint8_t debounceTime = DEBOUNCEMS; // debounce time to allow on mechanical (electric) switches
uint8_t cmdProtocol  = UNDEFINED;  // protocol to use when running this unit
uint8_t nextThrottle = 'A';        // use as throttle "number" in WiThrottle protocol
uint8_t screenRotate = 0;          // local display orientation
uint8_t dccPowerFunc = DCCPOWER;   // variant of power on to use for DCC power on
uint8_t coreCount    = 2;          // cpu core count, used for some diagnostics
uint8_t inventoryLoco = LOCALINV;  // default to local inventory for locos
uint8_t inventoryTurn = LOCALINV;  // default tp local inventory for turnouts
uint8_t inventoryRout = LOCALINV;  // default to local inventory for routes / automations
#ifdef RELAYPORT
WiFiServer *relayServer;                  // the relay server wifi service
relayConnection_s *remoteSys = NULL;      // table of connected clients and assoc states
uint64_t maxRelayTimeOut = ((KEEPALIVETIMEOUT * 2) + 1 ) * uS_TO_S_FACTOR;
uint32_t localinPkts     = 0;             // packet count over serial connection
uint32_t localoutPkts    = 0;             // packet count over serial connection
uint16_t relayPort       = RELAYPORT;     // tcp/ip relay listening port number
uint8_t maxRelay         = MAXRELAY;      // max number of relay clients
uint8_t relayMode        = WITHROTRELAY;  // protocol to relay
uint8_t relayCount       = 0;
uint8_t relayClientCount = 0;
uint8_t maxRelayCount    = 0;             // high water mark
// When relaying we can also supply fast clock time
float fc_multiplier      = 0.00;          // multiplier of elapsed real time to scale time
bool fc_restart          = false;         // restart fast clock service?
bool startRelay          = true;          // restart relay service?
bool relayIsRunning      = false;         // terminate running relay service
#endif
uint8_t defaultWifiMode  = WIFIBOTH;      // default wifi mode - Optionally change to WIFISTA as non-relay default
#ifndef SERIALCTRL
uint64_t maxKeepAliveTO  = 0;             // by default ignore keep alive replies
#endif
#ifdef WEBLIFETIME
WiFiServer *webServer;                    // the web server wifi service
uint16_t webPort         = WEBPORT;       // tcp/ip web server port
int8_t webServerCount    = 0;             // sever serial number
int8_t webClientCount    = 0;             // count of open connection
int8_t maxWebClientCount = 0;             // high water mark
char webCredential[64] = { "" };          // http basic auth string
bool webIsRunning      = true;            // running state, used to set termination on inactivity
bool startWeb          = true;            // restart web server
#endif
char ssid[SSIDLENGTH];            // SSID connected to in STA mode
char tname[SSIDLENGTH];           // name of this throttle/relay
char remServerType[10] = { "" };  // eg: JMRI
char remServerDesc[64] = { "" };  // eg: JMRI My whizzbang server v 1.0.4
char remServerNode[32] = { "" };  // eg: 192.168.6.1
char lastMessage[40]   = { "" };  // eg: JMRI: address 'L23' not allowed as Long
char dccLCD[4][21];               // DCC-Ex LCD messages
char diagMonitorMode   = ' ';     // mode of diag monitor
bool configHasChanged  = false;
bool showPackets       = false;   // debug setting: [no]showpackets
bool showNextPacket    = false;   // Show next packet - used for sendcmd responses
bool showKeepAlive     = false;   // debug setting: [no]showkeepalive
bool showKeypad        = false;   // debug setting: [no]showkeypad
bool showWebHeaders    = false;   // debug setting: [no]showweb
bool trackPower        = false;   // track power status on/off
bool refreshDisplay    = true;    // display requires refresh in loco driving mode
bool drivingLoco       = false;   // Are we driving anything
bool initialDataSent   = false;   // Has a request been sent to CS for initial data
bool bidirectionalMode = false;   // Are we running in bidirectional mode?
bool menuMode          = false;   // in menu mode - screen savable mode, differrent keypad maps
bool funcChange        = true;    // in locomotive driving mode, have functions changed?
bool speedChange       = false;   // in locomotive driving mode, has speed changed?
bool netReceiveOK      = false;
bool diagReceiveOK     = false;   // flag to ensure only one cpy is running
bool usePSRAM          = false;   // Should we use PSRAM
bool useUTCtimestamp   = false;   // Has UTC time been set successfully
#ifdef USEWIFI
bool wifiNeedsReconnect = true;   // wWiFi disconnect status
bool diagIsRunning     = false;   // run state indicator
bool obsessive         = false;   // obsessive connectivity checks
bool keepaliveRunning  = false;   // Is the keep alive control running
bool APrunning         = false;   // are we running as an access point?
bool wiCliConnected    = false;   // manage our own wifi client connected state
#endif
bool inConfigMenu      = false;   // in config menu flag - config menu can run without server connection
bool resetKeepAliveInd = false;   // is the keep alive timer reset if other oackets are sent?
#ifdef USEWIFI
WiFiServer *diagServer = NULL;    // the diagnostic server wifi service
WiFiEntry nvsNetworks[WIFINETS];  // array of known networks and credentials
#endif
#ifdef POTTHROTPIN
bool enablePot         = true;    // potentiometer enable/disable while driving
#endif
#ifdef SCREENSAVER
 bool inScreenSaver     = false;   // Has backlight been turned off?
#endif
// Automation related
struct procTable_s    procTable[PROCTABLESIZE];
struct dccSensor_s    dccSensorTable[DCCSENSORCNT];	
struct localpin_s     localPinTable[LOCALPINCNT];
int8_t ledChannel     = 0;
#ifdef FILESUPPORT
fs::File writeFile;
bool writingFile       = false;
char* rootCACertificate= NULL;
#ifdef CERTFILE
static const  char* const defaultCertificate = \
"-----BEGIN CERTIFICATE-----\n" \
"MIIFFjCCAv6gAwIBAgIRAJErCErPDBinU/bWLiWnX1owDQYJKoZIhvcNAQELBQAw\n" \
"TzELMAkGA1UEBhMCVVMxKTAnBgNVBAoTIEludGVybmV0IFNlY3VyaXR5IFJlc2Vh\n" \
"cmNoIEdyb3VwMRUwEwYDVQQDEwxJU1JHIFJvb3QgWDEwHhcNMjAwOTA0MDAwMDAw\n" \
"WhcNMjUwOTE1MTYwMDAwWjAyMQswCQYDVQQGEwJVUzEWMBQGA1UEChMNTGV0J3Mg\n" \
"RW5jcnlwdDELMAkGA1UEAxMCUjMwggEiMA0GCSqGSIb3DQEBAQUAA4IBDwAwggEK\n" \
"AoIBAQC7AhUozPaglNMPEuyNVZLD+ILxmaZ6QoinXSaqtSu5xUyxr45r+XXIo9cP\n" \
"R5QUVTVXjJ6oojkZ9YI8QqlObvU7wy7bjcCwXPNZOOftz2nwWgsbvsCUJCWH+jdx\n" \
"sxPnHKzhm+/b5DtFUkWWqcFTzjTIUu61ru2P3mBw4qVUq7ZtDpelQDRrK9O8Zutm\n" \
"NHz6a4uPVymZ+DAXXbpyb/uBxa3Shlg9F8fnCbvxK/eG3MHacV3URuPMrSXBiLxg\n" \
"Z3Vms/EY96Jc5lP/Ooi2R6X/ExjqmAl3P51T+c8B5fWmcBcUr2Ok/5mzk53cU6cG\n" \
"/kiFHaFpriV1uxPMUgP17VGhi9sVAgMBAAGjggEIMIIBBDAOBgNVHQ8BAf8EBAMC\n" \
"AYYwHQYDVR0lBBYwFAYIKwYBBQUHAwIGCCsGAQUFBwMBMBIGA1UdEwEB/wQIMAYB\n" \
"Af8CAQAwHQYDVR0OBBYEFBQusxe3WFbLrlAJQOYfr52LFMLGMB8GA1UdIwQYMBaA\n" \
"FHm0WeZ7tuXkAXOACIjIGlj26ZtuMDIGCCsGAQUFBwEBBCYwJDAiBggrBgEFBQcw\n" \
"AoYWaHR0cDovL3gxLmkubGVuY3Iub3JnLzAnBgNVHR8EIDAeMBygGqAYhhZodHRw\n" \
"Oi8veDEuYy5sZW5jci5vcmcvMCIGA1UdIAQbMBkwCAYGZ4EMAQIBMA0GCysGAQQB\n" \
"gt8TAQEBMA0GCSqGSIb3DQEBCwUAA4ICAQCFyk5HPqP3hUSFvNVneLKYY611TR6W\n" \
"PTNlclQtgaDqw+34IL9fzLdwALduO/ZelN7kIJ+m74uyA+eitRY8kc607TkC53wl\n" \
"ikfmZW4/RvTZ8M6UK+5UzhK8jCdLuMGYL6KvzXGRSgi3yLgjewQtCPkIVz6D2QQz\n" \
"CkcheAmCJ8MqyJu5zlzyZMjAvnnAT45tRAxekrsu94sQ4egdRCnbWSDtY7kh+BIm\n" \
"lJNXoB1lBMEKIq4QDUOXoRgffuDghje1WrG9ML+Hbisq/yFOGwXD9RiX8F6sw6W4\n" \
"avAuvDszue5L3sz85K+EC4Y/wFVDNvZo4TYXao6Z0f+lQKc0t8DQYzk1OXVu8rp2\n" \
"yJMC6alLbBfODALZvYH7n7do1AZls4I9d1P4jnkDrQoxB3UqQ9hVl3LEKQ73xF1O\n" \
"yK5GhDDX8oVfGKF5u+decIsH4YaTw7mP3GFxJSqv3+0lUFJoi5Lc5da149p90Ids\n" \
"hCExroL1+7mryIkXPeFM5TgO9r0rvZaBFOvV2z0gp35Z0+L4WPlbuEjN/lxPFin+\n" \
"HlUjr8gRsI3qfJOQFy/9rKIJR0Y/8Omwt/8oTWgy1mdeHmmjk7j1nYsvC9JSQ6Zv\n" \
"MldlTTKB3zhThV1+XWYp6rjd5JW1zbVWEkLNxE7GJThEUG3szgBVGP7pSWTUTsqX\n" \
"nLRbwHOoq7hHwg==\n" \
"-----END CERTIFICATE-----\n";
#endif  //  CERTFILE
#ifdef WEBLIFETIME
static const unsigned char favIcon[] = {0x00,0x00,0x01,0x00,0x01,0x00,0x10,0x10,0x10,0x00,0x01,0x00,0x04,0x00,0x28,0x01,
                        0x00,0x00,0x16,0x00,0x00,0x00,0x28,0x00,0x00,0x00,0x10,0x00,0x00,0x00,0x20,0x00,
                        0x00,0x00,0x01,0x00,0x04,0x00,0x00,0x00,0x00,0x00,0x80,0x00,0x00,0x00,0x00,0x00,
                        0x00,0x00,0x00,0x00,0x00,0x00,0x10,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x17,0xa6,
                        0x44,0x00,0x51,0x00,0xff,0x00,0x00,0x00,0x00,0x00,0xff,0x84,0x00,0x00,0x00,0x08,
                        0x03,0x00,0xeb,0x1c,0xb7,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
                        0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
                        0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x25,0x55,
                        0x23,0x33,0x21,0x11,0x20,0x00,0x25,0x45,0x23,0x43,0x21,0x41,0x20,0x40,0x25,0x55,
                        0x23,0x33,0x21,0x11,0x20,0x00,0x22,0x52,0x22,0x32,0x22,0x12,0x22,0x02,0x22,0x52,
                        0x22,0x32,0x22,0x12,0x20,0x00,0x22,0x52,0x22,0x32,0x22,0x12,0x20,0x40,0x55,0x52,
                        0x22,0x32,0x22,0x12,0x20,0x00,0x22,0x52,0x22,0x32,0x22,0x12,0x22,0x22,0x22,0x52,
                        0x22,0x32,0x21,0x11,0x22,0x22,0x22,0x52,0x22,0x32,0x21,0x41,0x11,0x11,0x22,0x52,
                        0x22,0x32,0x21,0x11,0x22,0x22,0x22,0x52,0x22,0x32,0x22,0x22,0x22,0x22,0x22,0x52,
                        0x22,0x32,0x22,0x22,0x23,0x33,0x25,0x55,0x22,0x33,0x33,0x33,0x33,0x43,0x25,0x45,
                        0x22,0x22,0x22,0x22,0x23,0x33,0x25,0x55,0x22,0x22,0x22,0x22,0x22,0x22,0x88,0x88,
                        0x00,0x00,0x88,0x88,0x00,0x00,0x88,0x88,0x00,0x00,0xdd,0xdd,0x00,0x00,0xdd,0xd8,
                        0x00,0x00,0xdd,0xd8,0x00,0x00,0x1d,0xd8,0x00,0x00,0xdd,0xdf,0x00,0x00,0xdd,0x8f,
                        0x00,0x00,0xdd,0x80,0x00,0x00,0xdd,0x8f,0x00,0x00,0xdd,0xff,0x00,0x00,0xdd,0xf8,
                        0x00,0x00,0x8c,0x00,0x00,0x00,0x8f,0xf8,0x00,0x00,0x8f,0xff,0x00,0x00};
static const char *cssTemplate = {"* { font-family: system-ui; }\n" \
"html { text-align: left; }\n" \
"body { max-width: 1100px; margin: 5px; background-color: #FFE; color: #000; }\n" \
"hr { border-top: 1px dashed blue; }\n" \
"pre { background-color: #000; color: #8F8; font-family: monospace !important; }\n" \
"table { border: 0; }\n" \
"tr:nth-child(even) { background-color: #DDD; }\n" \
"h1 { color: #00D; }\n" \
"h2, h3, h4 { background-color: #00D; color: #FFF; }\n" \
"th { background-color: #00D; color: #FFF; }\n" \
"textarea { font-family: \"Lucida Console\", \"Courier New\", monospace; }\n" \
"a:link { color: #00D !important; outline: none !important; }\n" \
"a:visited { color: #00D !important; }\n" \
"a:hover { background-color: #00D !important; color: #FFF !important; text-decoration: none; }\n" \
"a:active { color: #00D !important; }\n" \
"p { text-indent: 20px; }\n" \
".Active, .active, .thrown, .Thrown { background-color: #CCFFCC !important; }\n" \
".Inactive, .inactive, .closed, .Closed { background-color: #CCCCFF !important; }\n" \
".unknown, .Unknown .Inconsistent { background-color: #FFCCCC !important; }\n" \
".failed, .Failed { background-color: #CC0000 !important; color: #FFFFFF !important; }\n" \
".speed, .On { background-color: #008800 !important; padding: 0px; border-spacing: 0px; }\n" \
".space { background-color: #FFFFEE !important; padding: 0px; border-spacing: 0px; }\n" \
".Off { background-color: #DD0000 !important; padding: 0px; border-spacing: 0px; }\n" \
".redhead { background-color: #D00 !important; }\n" \
".hover-target { cursor: pointer; display: inline-block; width: 51px; height: 51px; line-height: 0; }\n" \
".popup-bubble { position: absolute; background: #442; color: #fff; padding: 8px 12px; border-radius: 6px; font-size: 14px; pointer-events: none; opacity: 0; transition: opacity 0.2s; z-index: 1000; white-space: nowrap; }\n" \
".popup-bubble::before { content: ""; position: absolute; bottom: 100%; left: 50%; transform: translateX(-50%); border-width: 6px; border-style: solid; border-color: transparent transparent #442 transparent; }\n" \
".popup-bubble.visible { opacity: 1; transform: translateY(0); }\n" \
".toolbar { display: flex; flex-direction: column; gap: 10px; margin-bottom: 15px; padding: 10px 12px; background: #FFF; border: 1px solid #00D; border-radius: 6px; width: fit-content; max-width: 100%; box-sizing: border-box; }\n" \
".toolbar-row { display: flex; flex-wrap: wrap; align-items: center; gap: 15px; }\n" \
".toolbar-row + .toolbar-row { padding-top: 10px; border-top: 1px dashed #00D; }\n" \
".control-group { display: flex; align-items: center; gap: 6px; border-right: 1px solid #CCC; padding-right: 15px; }\n" \
".control-group:last-child { border-right: none; padding-right: 0; }\n" \
"button, select, input[type=\"text\"] { padding: 5px 9px; font-size: 13px; border: 1px solid #888; border-radius: 4px; }\n" \
"button { background-color: #e9ecef; cursor: pointer; font-weight: 500; }\n" \
"button:hover { background-color: #dde2e6; }\n" \
"button.primary, input.primary { background-color: #00D; color: #FFF; border-color: #009; }\n" \
"button.primary:hover, input.primary:hover { background-color: #02B; }\n" \
"button.danger, input.danger { background-color: #D00; color: #FFF; border-color: #A00; }\n" \
"button.danger:hover, input.danger:hover { background-color: #B00; }\n" \
".file-path-preview { font-family: monospace; font-size: 12px; color: #333; background: #f0f0e6; padding: 3px 6px; border-radius: 3px; border: 1px solid #ccc; }\n" \
".matrix-wrapper { overflow: auto; max-width: 100%; border: 1px solid #00D; display: inline-block; background: #000; }\n" \
"table.matrix { border-collapse: collapse; border-spacing: 0; table-layout: fixed; margin: 0; }\n" \
"table.matrix tr, table.matrix tr:nth-child(even) { background-color: #000; }\n" \
"table.matrix th, table.matrix td { padding: 0; margin: 0; box-sizing: border-box; text-align: center; vertical-align: middle; }\n" \
"table.matrix th { background-color: #add8e6 !important; color: #000 !important; font-weight: bold; font-size: 13px; border: 1px solid #7fb3c8; user-select: none; }\n" \
"table.matrix th.corner { width: 40px; height: 30px; }\n" \
"table.matrix th.col-header { width: 51px; min-width: 51px; max-width: 51px; height: 30px; }\n" \
"table.matrix th.row-header { width: 40px; min-width: 40px; height: 51px; min-height: 51px; max-height: 51px; }\n" \
"table.matrix td.tile-cell { width: 51px; min-width: 51px; max-width: 51px; height: 51px; min-height: 51px; max-height: 51px; background-color: #000; cursor: pointer; position: relative; line-height: 0; border: none; }\n" \
"table.matrix td.tile-cell:hover { outline: 2px solid #fc0; outline-offset: -2px; z-index: 2; }\n" \
"table.matrix td.tile-cell img { width: 51px; height: 51px; display: block; border: none !important; border-radius: 0 !important; padding: 0 !important; box-shadow: none !important; }\n" \
".modal-backdrop { display: none; position: fixed; inset: 0; background: rgba(0, 0, 0, 0.5); z-index: 100; align-items: center; justify-content: center; }\n" \
".modal-backdrop.active { display: flex; }\n" \
".modal { background: #FFE; border: 2px solid #00D; padding: 15px; border-radius: 6px; width: 340px; box-shadow: 0 4px 20px rgba(0,0,0,0.4); }\n" \
".modal h3 { margin: -15px -15px 15px -15px; padding: 8px 12px; border-radius: 4px 4px 0 0; font-size: 15px; }\n" \
".form-row { margin-bottom: 12px; display: flex; flex-direction: column; gap: 4px; }\n" \
".form-row label { font-size: 13px; font-weight: 600; }\n" \
".hidden { display: none !important; }\n" \
".modal-actions { display: flex; justify-content: flex-end; gap: 8px; margin-top: 16px; padding-top: 10px; border-top: 1px dashed #00D; }\n",
};
/* static const char *cssTemplate = {"* { font-family: system-ui; }\n" \
"html { text-align: left; }\n" \
"body { max-width: 800px; margin: 5px; background-color: #FFFFEE; }\n" \
"hr { border-top: 1px dashed blue; }\n" \
"pre { background-color: #000000; color: #88FF88; }\n" \
"table { border 0; }\n" \
"tr:nth-child(even) { background-color: #DDDDDD; }\n" \
"h1 { color: #0000DD; }\n" \
"h2, h3, h4, th { background-color: #0000DD; color: #FFFFFF; }\n" \
"textarea { font-family: \"Lucida Console\", \"Courier New\", monospace; }\n" \
"a:link { color: #0000DD !important; outline: none !important; }\n" \
"a:visited { color: #0000DD !important; }\n" \
"a:hover { background-color: #0000DD !important; color: #FFFFFF !important; text-decoration: none; }\n" \
"a:active { color: #0000DD !important; }\n" \
".Active, .active, .thrown, .Thrown { background-color: #CCFFCC !important; }\n" \
".Inactive, .inactive, .closed, .Closed { background-color: #CCCCFF !important; }\n" \
".unknown, .Unknown .Inconsistent { background-color: #FFCCCC !important; }\n" \
".failed, .Failed { background-color: #CC0000 !important; color: #FFFFFF !important; }\n" \
".speed, .On { background-color: #008800 !important; padding: 0px; border-spacing: 0px; }\n" \
".space { background-color: #FFFFEE !important; padding: 0px; border-spacing: 0px; }\n" \
".Off { background-color: #DD0000 !important; padding: 0px; border-spacing: 0px; }\n" \
}; */
#endif  //  WEBLIFETIME
static const char *sampleAuto = {"# Sample automation of power and keypad tasks\n" \
"# use for repetative testing and system set up\n# Rename as /auto.run to run automatically on start.\n#\n" \
"# delete exit line to allow rest of automation to run\nexit\n#\n" \
"# wait for connection and power on\nwaitfor connected\nrem connected proceeding with automation.\ndelay 1000\npower on\nwaitfor trackpower\n#\n" \
"# Now set up initial route\nroute initial\ndelay 5000\n#\n" \
"# Do some keypad setup\nkey L\ndelay 1000\nkey U\ndelay 500\nkey U\ndelay 500\nkey U\n",
};
static const char *sampleConfig = {"# Sample file for adding definitions to miniThrottle\n" \
"#\nTypically this may be used to define a locomotive roster and turnouts for\n" \
"# DCC-Ex or set configuration parameters which can be set at the console.\n\n" \
"# Comment lines start with a \"#\"\n" \
"# Suggestions:\n" \
"#  1. be consistent with names starting with either Capitals or lowercase.\n" \
"#  2. max route length is 20 turnouts per route\n" \
"#\n" \
"# add loco <dcc-address> <description>\n" \
"# add turnout <name> {DCC|SERVO|VPIN} <dcc-definition>\n" \
"# add route <name> {<turnout-name> <state>} {<turnout-name> <state>}...\n" \
"#    Add a locomotive, turnout or route to DCC-Ex roster\n" \
"#    where for turnouts, definitions may be:\n" \
"#       DCC <linear-address>\n" \
"#       DCC <address> <sub-address>\n" \
"#       SERVO <pin> <throw-posn> <closed-posn> <profile>\n" \
"#       VPIN <pin-number>\n" \
"#    Servo profile: 0=immediate, 1=0.5 secs, 2=1 sec, 3=2 secs, 4=bounce\n" \
"#    And where for routes, turn-out state is one of:\n" \
"#       C - Closed\n" \
"#       T - Thrown\n" \
"#\n" \
"# del {loco|turnout|route} <dcc-address|name>\n" \
"#    Delete a locomotive or turnout from DCC-Ex roster\n" \
"#\n" \
"add loco 3 factory default loco\n" \
"add turnout riverRd01 SERVO 101 132 198 2\n" \
"add turnout riverRd02 SERVO 102 132 198 2\n" \
"add route platform-1 riverRd01 T riverRd02 T\n" \
"add route platform-2 riverRd01 C riverRd02 C\n" \
"del loco 7\n" \
"cpuspeed 240\n" \
"name trainCtrl\n" \
"wifi 3 BrocolliSoup PepperCorns123\n" \
"restart\n",
};
static const char *sampleCommand = { "# Sample file showing running of a command to start diag port\n" \
"diag\n\n",
};
#endif  //  FILESUPPORT

static const char prevMenuOption[] = { "Prev. Menu"};
static const char *protoList[]     = { "Undefined", "WiThrottle", "DCC-Ex" };
#ifdef RELAYPORT
static const char *relayTypeList[]  = { "None", "WiThrottle", "DCC-Ex"};
#endif

// selected font sizes being:
uint8_t selFontWidth  = 8;
uint8_t selFontHeight = 16;

static const char txtWarning[] = { "Warning" };


/*
 * Set up steps
 * * Initialise console connection
 * * Load basic config
 * * Start subtasks to handle I/O
 */
void setup()
{
  // esp_chip_info_t chip_info;
  char commandKey = '.';
  bool cpuOK = true;

  for (uint8_t n=0; n<MAXSYSPROCS; n++) sysProcTable[n].status = PROCFREE;
  registerThread ("Init");

  Serial.begin(115200);
  Serial.printf ("Starting %s %s\r\n", PRODUCTNAME, VERSION);
  for (uint8_t n=0; n<MAXCONSISTSIZE; n++) {
    strcpy (locoRoster[n].name, "Void");
    locoRoster[n].owned          = false;
    locoRoster[n].relayIdx       = 255;
    locoRoster[n].reverseConsist = false;
  }

  // load initial settings from Non Volatile Storage (NVS)
  nvs_init();
  nvs_get_string ("tname", tname, NAME, sizeof(tname));
  // Print a diagnostic to the console, Prior to starting tasks no semaphore required
  //esp_chip_info(&chip_info);
  coreCount = ESP.getChipCores();
  #ifdef ESP_ARDUINO_VERSION_MAJOR
  #if ESP_ARDUINO_VERSION >= ESP_ARDUINO_VERSION_VAL(3, 0, 0)
    // Code for version 3.x
    esp_flash_get_size(NULL, &flash_size);
  #else
    // Code for version 2.x
    flash_size = spi_flash_get_chip_size();
  #endif
  #else
    // Code for version 1.x
    flash_size = spi_flash_get_chip_size();
  #endif
  flash_size = flash_size / ( 1024 *1024);

  mt_ruler (NULL);
  Serial.printf  ("Hardware Vers: %d core %s (rev %d) %dMHz, Xtal: %dMHz, %d MB flash\r\n", \
     coreCount, \
     ESP.getChipModel(), \
     ESP.getChipRevision(), \
     ESP.getCpuFreqMHz(), \
     getXtalFrequencyMhz(), \
     flash_size);
  Serial.printf ("    GPIO Pins: %d\r\n", SOC_GPIO_PIN_COUNT);
  Serial.printf ("  Heap Memory: %d bytes\r\n", ESP.getHeapSize());
  #if ESPMODEL == ESP32C3
  printf ("Console Tx and Rx ports switch to I/O pins %d and %d respectively\r\n", TX, RX);
  #endif    // ESP32C3
  Serial.printf  ("Software Vers: %s %s\r\n", PRODUCTNAME, VERSION);
  Serial.printf  (" Compile Time: %s %s\r\n", __DATE__, __TIME__);
  #ifndef NODISPLAY
  Serial.printf  (" Display Type: %s\r\n", DISPLAYNAME);
  #else
  Serial.printf  (" Display Type: No Display\r\n");
  #endif   //  NODISPLAY
  Serial.printf  ("Throttle Name: %s\r\n", tname);
  // Optional define in miniThrottle.h, not critical to check partitions on each reboot
  mt_ruler (NULL);
  for (uint8_t n=0; n<coreCount; n++) print_reset_reason(n, rtc_get_reset_reason(n));
  mt_ruler (NULL);
  #ifdef SHOWPARTITIONS
  displayPartitions();
  #endif    // SHOWPARTITIONS
  if (nvs_get_int ("bidirectional", 0) == 1) bidirectionalMode = true;
  #if ESPMODEL == ESP32
  if (strcmp (ESP.getChipModel(), "ESP32") != 0 && strncmp (ESP.getChipModel(), "ESP32-D", 7) != 0) cpuOK = false;
  #elif ESPMODEL == ESP32S2
  if (strcmp (ESP.getChipModel(), "ESP32-S2") != 0) cpuOK = false;
  #elif ESPMODEL == ESP32S3
  if (strcmp (ESP.getChipModel(), "ESP32-S3") != 0) cpuOK = false;
  #elif ESPMODEL == ESP32C2
  if (strcmp (ESP.getChipModel(), "ESP32-C2") != 0) cpuOK = false;
  #elif ESPMODEL == ESP32C2
  if (strcmp (ESP.getChipModel(), "ESP32-C3") != 0) cpuOK = false;
  #elif ESPMODEL == ESP32C5
  if (strcmp (ESP.getChipModel(), "ESP32-C5") != 0) cpuOK = false;
  #elif ESPMODEL == ESP32C6
  if (strcmp (ESP.getChipModel(), "ESP32-C6") != 0) cpuOK = false;
  #endif
  if (!cpuOK) {
    char* cpuName = (char*) ESP.getChipModel();
    Serial.printf ("CPU type mismatch, requires miniThrottle.h line: #define ESPMODEL ");
    if      (strcmp (cpuName, "ESP32")    == 0 || strncmp (ESP.getChipModel(), "ESP32-D", 7) == 0) Serial.printf ("ESP32");
    else if (strcmp (cpuName, "ESP32-S2") == 0) Serial.printf ("ESP32S2");
    else if (strcmp (cpuName, "ESP32-S3") == 0) Serial.printf ("ESP32S3");
    else if (strcmp (cpuName, "ESP32-C2") == 0) Serial.printf ("ESP32C2");
    else if (strcmp (cpuName, "ESP32-C5") == 0) Serial.printf ("ESP32C5");
    else if (strcmp (cpuName, "ESP32-C6") == 0) Serial.printf ("ESP32C6");
    else if (strcmp (cpuName, "ESP32-C3") == 0) Serial.printf ("ESP32C3");
    else                                        Serial.printf ("ESP32");
    Serial.printf ("\r\n\r\n");
  }
  if (showPinConfig() && cpuOK) Serial.printf ("%s Basic hardware check passed.\r\n", getTimeStamp());
  else {
    Serial.printf ("%s Basic hardware check failed.\r\n", getTimeStamp());
    Serial.printf ("%s Some I/O pins may have more than one assignment.\r\n", getTimeStamp());
    Serial.printf ("%s Reconfigure and recompile required to proceed.\r\n", getTimeStamp());
    Serial.printf ("%s System initialisation halted.\r\n", getTimeStamp());
    while (true) delay (10000);
  }
  #ifdef SHOWPACKETSONSTART
  showPackets = true;
  #endif    //  SHOWPACKETSONSTART
  debounceTime = nvs_get_int ("debounceTime", DEBOUNCEMS);
  screenRotate = nvs_get_int ("screenRotate", 0);
  // Also change CPU speed before starting wireless comms
  #ifndef NOCPUSPEED
  {
    int cpuSpeed = nvs_get_int ("cpuspeed", 0);
    if (cpuSpeed > 0) {
      #ifdef USEWIFI   //  USEWIFI
      if (cpuSpeed < 80) cpuSpeed = 80; 
      #endif
      Serial.printf ("%s Setting CPU speed to %d MHz\r\n", getTimeStamp(), cpuSpeed);
      // delay (1000);
      setCpuFrequencyMhz (cpuSpeed);
      delay (1000);
    }
  }
  #endif
  if (psramInit()) {
    Serial.printf("%s PSRAM initialized: %dMb\r\n", getTimeStamp(), ((int)(ESP.getPsramSize() / (1024*1024))));
    if (nvs_get_int ("usePSRAM", 1) > 0) {
      usePSRAM = true;
    }
  } else {
    Serial.printf("%s PSRAM not available\r\n", getTimeStamp());
  }
  debuglevel      = nvs_get_int ("debuglevel",    DEBUGLEVEL);
  dccPowerFunc    = nvs_get_int ("dccPower",      DCCPOWER);
  defaultLatchVal = nvs_get_int ("FLatchDefault", FUNCTLATCH);
  defaultLeadVal  = nvs_get_int ("FLeadDefault",  FUNCTLEADONLY);
  inventoryLoco   = nvs_get_int ("inventoryLoco", LOCALINV);
  inventoryTurn   = nvs_get_int ("inventoryTurn", LOCALINV);
  inventoryRout   = nvs_get_int ("inventoryRout", LOCALINV);
  for (uint8_t n=0;n<4;n++) dccLCD[n][0] = '\0'; // store empty string in dccLCD array
  // initialise queues
  commandKey = '.'; // initialise queue to start
  xQueueSend (keyboardQueue, &commandKey, 0);
  xQueueSend (keyReleaseQueue, &commandKey, 0);
  // xQueueSend (locoUpdateQueue, &commandKey, 0);
  xQueueSend (dccAckQueue, &commandKey, 0);
  #ifdef RELAYPORT
  relayPort = nvs_get_int ("relayPort", RELAYPORT);
  relayServer = new WiFiServer(relayPort);
  maxRelay = nvs_get_int ("maxRelay", MAXRELAY);
  if (maxRelay>MAXRELAY)  maxRelay = MAXRELAY;  // MAXRELAY is the absolute max number of connections we want to support
  relayMode = nvs_get_int ("relayMode", WITHROTRELAY);
  maxRelayTimeOut =  ((nvs_get_int ("relayKeepAlive", KEEPALIVETIMEOUT) * 2) + 1) * uS_TO_S_FACTOR;
  if (debuglevel>0 && xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    const char *relType[] = { "None", "WiThrottle", "DCC-Ex" };
    Serial.printf ("%s Relay type is: %s, port %d, max clients %d\r\n", getTimeStamp(), relType[relayMode], relayPort, maxRelay);
    xSemaphoreGive(consoleSem);
  }
  #else
  if (debuglevel>0 && xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    Serial.printf ("%s Standard throttle mode\r\n", getTimeStamp());
    xSemaphoreGive(consoleSem);
  }
  #endif    //  RELAYPORT
  // Configure I/O pins
  // Track power indicator
  #ifdef TRACKPWR
  if (debuglevel>0 && xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    Serial.printf ("%s Enable track power indicator\r\n", getTimeStamp());
    xSemaphoreGive(consoleSem);
  }
  pinMode(TRACKPWR, OUTPUT);
  digitalWrite(TRACKPWR, LOW);
  #else
  #ifdef TRACKPWRINV
  if (debuglevel>0 && xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    Serial.printf ("%s Enable track power indicator\r\n", getTimeStamp());
    xSemaphoreGive(consoleSem);
  }
  pinMode(TRACKPWRINV, OUTPUT);
  digitalWrite(TRACKPWRINV, HIGH);
  #endif   //  TRACKPWRINV
  #endif   //  TRACKPWR
  // function key indicators off
  #ifdef F1LED
    if (debuglevel>0 && xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    Serial.printf ("%s Enable F1 LED indicator\r\n", getTimeStamp());
    xSemaphoreGive(consoleSem);
  }
  pinMode(F1LED, OUTPUT);
  digitalWrite(F1LED, LOW);
  #endif   //  F1LED
  #ifdef F2LED
  if (debuglevel>0 && xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    Serial.printf ("%s Enable F2 LED indicator\r\n", getTimeStamp());
    xSemaphoreGive(consoleSem);
  }
  pinMode(F2LED, OUTPUT);
  digitalWrite(F2LED, LOW);
  #endif   //  F2LED
  // trainset mode indicator
  #ifdef TRAINSETLED
  if (debuglevel>0 && xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    Serial.printf ("%s Enable Bi-Directional LED (AKA Trainset mode LED)\r\n", getTimeStamp());
    xSemaphoreGive(consoleSem);
  }
  pinMode(TRAINSETLED, OUTPUT);
  if (bidirectionalMode) digitalWrite(TRAINSETLED, HIGH);
  else digitalWrite(TRAINSETLED, LOW);
  #endif   // TRAINSETLED
  // Read a backlight reference ADC pin and set backlight PWM using this
  #ifdef BACKLIGHTPIN
  if (debuglevel>0 && xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    Serial.printf ("%s Enable screen backlight\r\n", getTimeStamp());
    xSemaphoreGive(consoleSem);
  }
  pinMode(BACKLIGHTPIN, OUTPUT);
  #ifdef BACKLIGHTREF
  if (debuglevel>0 && xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    Serial.printf ("%s Enable Screen backlight reference\r\n", getTimeStamp());
    xSemaphoreGive(consoleSem);
  }
  analogReadResolution(10);
  adcAttachPin(BACKLIGHTREF);
  analogSetPinAttenuation(BACKLIGHTREF, ADC_11db);  // param 2 = attenuation, range 0-3 sets FSD: 0:ADC_0db=800mV, 1:ADC_2_5db=1.1V, 2:ADC_6db=1.35V, 3:ADC_11db=2.6V
  backlightValue = (analogRead(BACKLIGHTREF))>>2;
  #else
  // digitalWrite (BACKLIGHTPIN, 1);
  backlightValue = nvs_get_int ("backlightValue", 200);
  #endif    //  BACKLIGHTREF
  #ifdef ESP_ARDUINO_VERSION_MAJOR
  #if ESP_ARDUINO_VERSION >= ESP_ARDUINO_VERSION_VAL(3, 0, 0)
    // Code for version 3.x
    // Attach the pin, frequency (5000 Hz), and resolution (8 bits) in one call
    ledcAttach(BACKLIGHTPIN, 5000, 8);
    // Write the PWM duty cycle directly using the pin number
    ledcWrite(BACKLIGHTPIN, backlightValue);
  #else
    // Code for version 2.x
    ledcSetup(0, 5000, 8);
    ledcAttachPin(BACKLIGHTPIN, 0);
    ledcWrite(0, backlightValue);
  #endif
  #else
    // Code for version 1.x
    ledcSetup(0, 5000, 8);
    ledcAttachPin(BACKLIGHTPIN, 0);
    ledcWrite(0, backlightValue);
  #endif

  // analogWrite(BACKLIGHTPIN, backlightValue);
  #endif    //  BACKIGHTPIN
  // Set speedometer initial position
  #ifdef SPEEDOPIN
  if (debuglevel>0 && xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    Serial.printf ("%s Enable speedometer output\r\n", getTimeStamp());
    xSemaphoreGive(consoleSem);
  }
  dacWrite (SPEEDOPIN, 0);
  #endif   //  SPEEDOPIN
  // Set brake initial position
  #ifdef BRAKEPRESPIN
  if (debuglevel>0 && xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    Serial.printf ("%s Enable brake pressure output\r\n", getTimeStamp());
    xSemaphoreGive(consoleSem);
  }
  dacWrite (BRAKEPRESPIN, 0);
  #endif   //  BRAKEPRESPIN


  // Check filesystem for config, cert and icon storage
  #ifdef FILESUPPORT
  Serial.printf ("%s Attaching SPIFFS filesystem.\r\n", getTimeStamp());
  if(SPIFFS.begin (false)) {
    Serial.printf ("%s SPIFFS filesystem started OK.\r\n", getTimeStamp());
    }
  else {
    Serial.printf ("%s SPIFFS filesystem formatting - please wait.\r\n", getTimeStamp());
    SPIFFS.begin (true);
    Serial.printf ("%s SPIFFS filesystem formatted OK.\r\n", getTimeStamp());
  }
  delay (250);
  if (debuglevel>0 && xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    Serial.printf ("%s Verify sample files are created\r\n", getTimeStamp());
    xSemaphoreGive(consoleSem);
  }
  sampleConfigExists(SPIFFS);
  #if defined (CERTFILE) && defined (WEBLIFETIME)
  defaultCertExists(SPIFFS);
  #endif   //  CERTFILE
  #ifdef WEBLIFETIME
  webPort = nvs_get_int ("webPort", WEBPORT);
  webServer = new WiFiServer(webPort);
  defaultCssFileExists(SPIFFS);
  #endif   //  WEBLIFETIME
  #endif   //  FILESUPPORT
  // Process management for automations, and shared register initialisation
  for (uint8_t n=0; n<PROCTABLESIZE; n++) {
    procTable[n].id = 0;
    procTable[n].state = 11;
    for (uint8_t j=0; j<PROCNAMELENGTH; j++) procTable[n].filename[j] = '\0';
    }
  for (uint8_t i; i<REGISTERCOUNT; i++) sharedRegister[i] = 0.00;
  for (uint8_t i; i<DCCSENSORCNT;  i++) {
    dccSensorTable[i].id = 65500;
    dccSensorTable[i].value = SENSORUNKNOWN;
  }
  for (uint8_t i; i<LOCALPINCNT;   i++) {
    localPinTable[i].pinNr = 255;
    localPinTable[i].assignment = PWM + 10;
  }


  // Use tasks to process various input and output streams
  // micro controller has enough memory, that stack sizes can be generously allocated to avoid stack overflows
  xTaskCreate(serialConsole, "serialConsole", 4096, NULL, 4, NULL);
  delay (250);
  #ifdef SERIALCTRL
  if (debuglevel>0 && xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    Serial.printf ("%s Set protocol to DCC-Ex\r\n", getTimeStamp());
    xSemaphoreGive(consoleSem);
  }
  cmdProtocol = DCCEX;    // expect it always to be this!
  #else
  cmdProtocol = nvs_get_int ("defaultProto", WITHROT);
  if (cmdProtocol == WITHROT) {
    if (debuglevel>0 && xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
      Serial.printf ("%s Set protocol to WiThrottle\r\n", getTimeStamp());
      xSemaphoreGive(consoleSem);
    }
    resetKeepAliveInd = nvs_get_int("resetKeepAlive", 0) > 0;
  }
  else {
    if (debuglevel>0 && xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
      Serial.printf ("%s Set protocol to DCC-Ex\r\n", getTimeStamp());
      xSemaphoreGive(consoleSem);
    }
  }
  #endif  //  SERIALCTRL


  // Put up a boot message while we wait. Skipped for I2C displays sharing Wire with the
  // instrumentation bus, as starting the display first would take over the Wire pins.
  #if defined(BOOTMESSAGE) && !defined(NODISPLAY) && !(defined(USEI2C) && defined(USE_INSTR))
  showBootScreen();
  #endif

  // If a delayed network start is required, count down to it, but allow for interaction.
  #ifdef DELAYONSTART
  {
    uint16_t delayOnStart = nvs_get_int ("delayOnStart", DELAYONSTART);
    if (delayOnStart>120) delayOnStart = 120;   // 2 minute max wait!
    if (delayOnStart > 0) {
      if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
        Serial.printf ("%s Waiting %d seconds before starting network services.\r\n", getTimeStamp(), delayOnStart);
        Serial.printf ("%s Count down:", getTimeStamp());
        xSemaphoreGive(consoleSem);
      }
      for (uint8_t n=0; n<delayOnStart; n++) {
        if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
          Serial.printf (" #");
          xSemaphoreGive(consoleSem);
        }
        delay (1000);
      }
      if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
        printf (" Starting\r\n");
        xSemaphoreGive(consoleSem);
      }
    }
  }
  #endif   // DELAYONSTART


  // Start intrumentation bus if required
  #ifdef USE_INSTR
  if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    Serial.printf ("%s starting instrumentation bus\r\n", getTimeStamp());
    xSemaphoreGive(consoleSem);
  }
  Wire.begin(SDA_INST_PIN, SCK_INST_PIN);
  delay (1000); // Arbitrary pause for bus to settle
  i2c_scan();
  #endif


  // Start WiFi if required
  #ifdef USEWIFI
  if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    Serial.printf ("%s starting WiFi Connection Services\r\n", getTimeStamp());
    xSemaphoreGive(consoleSem);
  }
  setupWiFimode();
  // If not using serial control to connect to controller, then connect using WiFi
  #ifndef SERIALCTRL
  if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    Serial.printf ("%s Starting Keepalive Manager over WiFi\r\n", getTimeStamp());
    xSemaphoreGive(consoleSem);
  }
  // Only used if connection to control station is over WiFi */
  if (nvs_get_int ("obsessive", 0) == 1) obsessive = true;
  else obsessive = false;
  xTaskCreate(keepAlive, "keepAlive", 4096, NULL, 4, NULL);
  #endif   //  not SERIALCTRL
  #endif   //  USEWIFI


  // Start Serial control if required
  #ifdef SERIALCTRL
  if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    Serial.printf ("%s Starting connection to serially connected DCC-Ex\r\n", getTimeStamp());
    xSemaphoreGive(consoleSem);
  }
  xTaskCreate(serialConnectionManager, "serialCntMgr", 3092, NULL, 4, NULL);
  // If relaying, then a fast clock may run
  #if defined RELAYPORT && defined USEWIFI
  if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    Serial.printf ("%s Starting fast clock server\r\n", getTimeStamp());
    xSemaphoreGive(consoleSem);
  }
  xTaskCreate(fastClock, "fastClock", 2660, NULL, 4, NULL);
  // }
  #endif  //  USEWIFI && RELAYPORT
  #endif  //  SERIALCTRL


  // Start screen control
  #ifndef NODISPLAY
  #ifdef SCREENSAVER
  if (xSemaphoreTake(screenSvrSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    blankingTime  = nvs_get_int ("screenSaver", SCREENSAVER) * 60 * uS_TO_S_FACTOR;
    screenActTime = esp_timer_get_time();
    xSemaphoreGive(screenSvrSem);
    if (debuglevel>1 && xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
      Serial.printf ("SCREEN: Blanking time %d S\r\n", (nvs_get_int ("screenSaver", SCREENSAVER) * 60));
      xSemaphoreGive(consoleSem);
    }
  }
  else semFailed ("screenSvrSem", __FILE__, __LINE__);
  #endif   // SCREENSAVER


  // Start keyboards and switches
  #ifdef keynone
  if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    Serial.printf ("%s No keypad defined\r\n", getTimeStamp());
    xSemaphoreGive(consoleSem);
  }
  #else
  xTaskCreate(keypadMonitor, "keypadMonitor", 2348, NULL, 4, NULL);
  #endif   // keynone
  xTaskCreate(switchMonitor, "switchMonitor", 4096, NULL, 4, NULL);
  #endif   // NODISPLAY


  // Finally check for an auto run
  #ifdef FILESUPPORT
  if(SPIFFS.exists("/auto.run")) {
    runInitialAuto();
  }
  #endif
  hwmThread(0);
}

/*
 * Main loop is used to run display
 * To avoid a corrupted display only update the display from a single thread
 * Try to avoid writing over the edge of the screen.
 */
void loop()
{
  uint32_t myThread = 0;
  #ifndef NODISPLAY
  uint8_t change = 0;
  char commandKey;
  char commandStr[2];
  #endif   // NODISPLAY
  #ifdef USEWIFI
  bool checkSTA = false;
  bool tmpCheck = false;
  #endif

  if (debuglevel>2 && xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    Serial.printf ("%s loop()\r\n", getTimeStamp());
    xSemaphoreGive(consoleSem);
  }
  myThread = registerThread (pcTaskGetName(NULL));
  
  // Check if the STA Wifi connection needs checking
  #ifdef USEWIFI
  // dont regularily check STA status if STA is not required
  checkSTA = (nvs_get_int("WiFiMode", defaultWifiMode) & MODE_STA) > 0;
  // dont regularily check STA status if all known networks are "none"
  loadNetworksFromNVS();
  if (checkSTA) { 
    bool check = false;
    for (int a=0; a<WIFINETS && !check; a++) if (strcmp (nvsNetworks[a].ssid, "none") != 0) check = true;
    checkSTA = check;
    if (checkSTA && xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
      Serial.printf ("%s Will check STA network connectivity\r\n", getTimeStamp());
      xSemaphoreGive(consoleSem);
    }
    // Register event handler for STA disconnect - but only if we are configure to run in STA mode
    if (checkSTA) WiFi.onEvent(onWiFiDisconnected, WiFiEvent_t::ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
  }
  #endif

  delay (250);
  initialiseDisplay(myThread);
  xTaskCreate(staBackgroundStart, "staBackGround", 4096, (void*)(intptr_t)checkSTA, 4, NULL);
  // if (checkSTA) checkWiFiStatus();

  // Normal control
  #ifndef NODISPLAY
  while (true) {
    hwmThread(myThread);
    #ifndef SERIALCTRL
    if (!wiCliConnected) {
      if ((((!APrunning) && WiFi.status() != WL_CONNECTED) || !wiCliConnected) && xQueueReceive(keyboardQueue, &commandKey, pdMS_TO_TICKS(debounceTime)) == pdPASS) {
        mkConfigMenu(myThread);
      }
      if ((( !APrunning) && WiFi.status() != WL_CONNECTED) || !wiCliConnected) {
        displayConnectionStatus();
      }
    }
    else {
      // handling for WiFi Control
      while (wiCliConnected) {
    #else   // SERIALCTRL
    // handling for Serial connection
    if (true) {
      while (true) { // Assume serial => always connected
    #endif  // SERIALCTRL
        #ifdef USEWIFI
        #ifdef SERIALCTRL  // Serially connected - just display menu
        displayMainMenu(myThread);
        #else   // Wifi connected, - only display menu if connected
        if (wiCliConnected) displayMainMenu(myThread);
        #endif
        #else   //  Just display menu if not using WiFi
        displayMainMenu(myThread);
        #endif
        delay (debounceTime);
      }
    } 
  }
  #endif   //  NODISPLAY
  if (debuglevel>2 && xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    Serial.printf ("%s Terminate loop()\r\n", getTimeStamp());
    xSemaphoreGive(consoleSem);
  }   //  stop thread is not required
  deregisterThread (myThread);
  vTaskDelete( NULL );
}



#ifndef NODISPLAY
// Start the display hardware once - may be called early from setup() for the boot screen
void startDisplay()
{
  static bool displayStarted = false;

  if (displayStarted) return;
  displayStarted = true;
  if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    Serial.printf ("%s Start device display (", getTimeStamp());
    #ifdef DISPLAYNAME
    Serial.print (DISPLAYNAME);
    Serial.print (", ");
    #endif
    #ifdef SCREENROTATE
    Serial.print (SCREENROTATE);
    Serial.print (" way rotatable, ");
    #endif
    #ifdef SCALEFONT
    Serial.print ("scalable speed indic, ");
    #endif
    #ifdef COLORDISPLAY
    Serial.println ("color)");
    #else
    Serial.println ("monochrome)");
    #endif
    xSemaphoreGive(consoleSem);
  }
  display.begin();
  #ifdef ILI9341
  // lcdgfx sends SWRESET with no delay, so with no HW reset pin (eg CYD) the
  // init commands are dropped. Wake the panel and set the pixel format here.
  delay(10);
  display.getInterface().start();
  display.getInterface().setDataMode(0);
  display.getInterface().send(0x11);          // SLPOUT
  display.getInterface().stop();
  delay(120);
  display.getInterface().start();
  display.getInterface().setDataMode(0);
  display.getInterface().send(0x3A);          // COLMOD
  display.getInterface().setDataMode(1);
  display.getInterface().send(0x55);          // 16-bit RGB565
  display.getInterface().stop();
  #ifdef CYD_INVERT
  display.getInterface().invertMode();        // INVON - ST7789 panels on CYD boards need inversion
  #endif
  #endif
}


#ifdef BOOTMESSAGE
// Show BOOTMESSAGE (from miniThrottle.h) while setup() waits for DELAYONSTART etc
void showBootScreen()
{
  const char bootMsg[] = BOOTMESSAGE;
  int x, y;

  startDisplay();
  setupFonts();   // font, rotation, colours and clear screen
  x = ((int) screenWidth  - (int) ((sizeof(bootMsg)-1) * selFontWidth)) / 2;
  y = ((int) screenHeight - (int) selFontHeight) / 2;
  if (x < 0) x = 0;
  if (y < 0) y = 0;
  display.printFixed (x, y, bootMsg, STYLE_NORMAL);
}
#endif  // BOOTMESSAGE
#endif  // NODISPLAY


void initialiseDisplay(int32_t myThread)
{
  char commandKey;

  #ifdef NODISPLAY
  if (xSemaphoreTake(consoleSem, pdMS_TO_TICKS(TIMEOUT)) == pdTRUE) {
    Serial.printf ("%s No display device\r\n", getTimeStamp());
    xSemaphoreGive(consoleSem);
  }
  #else  // NODISPLAY
  startDisplay();
  setupFonts();   // calls setRotation() -> MADCTL + DISPON, clears any boot screen

  // No keypad or encoder => not locally controllable, so no menu just show info
  // loop forever - but check for wifi connectivity
  #ifndef ENCODE_UP
  #ifdef keynone
  while (true) {
    hwmThread(myThread);
    displayInfo(myThread);
    delay (20000);     // 20 second timeout
  }
  #endif  // keynone
  #endif  // ENCODE_UP
  // Clear surplus characters in keyboard buffer
  #ifndef keynone
  while (xQueueReceive(keyboardQueue, &commandKey, pdMS_TO_TICKS(debounceTime)) == pdPASS) {} // clear keyboard buffer
  #endif  // keynone
  #endif  // NODISPLAY
}

void displayMainMenu(int32_t myThread)
{
  const char txtNoPower[] = { "Track power off. Turn power on to enable function." };
  bool menuDisplayable = false;
  uint8_t answer;
  uint8_t menuResponse[] = {1,2,3,4,5,6};
  uint8_t menuMask = nvs_get_int("mainMenuMask", 0);

  // Prime the menuResponse as if it will all work
  for (uint8_t n=0; n<sizeof(menuResponse); n++) menuResponse[n] = n+1;
  // Find if any options are disabled due to lack of power
  if (trackPower) {  // We have track power
    if (turnoutCount == 0) menuResponse[1] = 200;
    if (routeCount == 0)   menuResponse[2] = 200;
    if (cmdProtocol == WITHROT) {
      menuResponse[4] = 200;
      if (lastMainMenuOption == 4) lastMainMenuOption = 0;
    }
  }
  else {   // We have no track power
    menuResponse[0] = 200;
    if (nvs_get_int("noPwrTurnouts", 0) == 0) menuResponse[1] = 200;
    if (nvs_get_int("noPwrTurnouts", 0) == 0) menuResponse[2] = 200;
    menuResponse[4] = 200;
    if (lastMainMenuOption != 3 && lastMainMenuOption != 5) lastMainMenuOption = 3;
    }
    // check if any menu options are disabled from configuration
    {
    uint8_t chkMask  = 1;
    menuMask = nvs_get_int("mainMenuMask", 0);
    for (uint8_t n=0; n<6; n++, chkMask <<= 1) {
      if ((menuMask & chkMask) > 0 ) menuResponse[n] = 200; // Kill the option
    }
  }
  // Check if the menu is displayable
  menuDisplayable = false;
  for (uint8_t n=0; n<6 && !menuDisplayable; n++) if (menuResponse[n] != 200) menuDisplayable = true;
  if (menuDisplayable) {   // Menu is displayable
    answer = displayMenu ((const char**)baseMenu, myThread, menuResponse, 6, lastMainMenuOption);
    if (answer > 0) lastMainMenuOption = answer - 1;
    switch (answer) {
      case 1:
        if (trackPower) mkLocoMenu (myThread);
        else displayTempMessage ((char*)txtWarning, (char*)txtNoPower, true);
        break;
      case 2:
        if (trackPower || nvs_get_int("noPwrTurnouts", 0) == 1) mkTurnoutMenu (myThread);
        else displayTempMessage ((char*)txtWarning, (char*)txtNoPower, true);
        break;
      case 3:
        if (trackPower || nvs_get_int("noPwrTurnouts", 0) == 1) mkRouteMenu(myThread);
        else displayTempMessage ((char*)txtWarning, (char*)txtNoPower, true);
        break;
      case 4:
        mkPowerMenu(myThread);
        break;
      case 5:
        if (trackPower) mkCVMenu (myThread);
        else displayTempMessage ((char*)txtWarning, (char*)txtNoPower, true);
        break;
      case 6:
        mkConfigMenu(myThread);
        break;
      }
    }
  else {     // Menu is not displayable - show info instead, 1 second refresh
    displayInfo(myThread);
    delay (10000);
  }
}

#ifndef NODISPLAY    // Only display if a DISPLAY is defined
void displayConnectionStatus()
{
  static bool stateChange   = false;
  static bool wifiConnected = false;
  static bool APConnected   = false;

  if (wifiConnected && WiFi.status() != WL_CONNECTED) {
    wifiConnected = false;
    stateChange   = true;
    }
  else if ((!wifiConnected) && WiFi.status() == WL_CONNECTED) {
    wifiConnected = true;
    stateChange   = true;
    }
  if (APrunning && !APConnected) {    //Access-point just started?
    APConnected = true;
    stateChange = true;
    }
  if (stateChange) {      // Update display if there is something to update
    uint8_t lineNr = 0;
    char outData[SSIDLENGTH + 10];
    stateChange = false;
    display.clear();
    displayScreenLine ("No Connection", lineNr++, true);
    sprintf (outData, "Name: %s", tname);
    displayScreenLine (outData, lineNr++, false);
    if (APrunning || WiFi.status() == WL_CONNECTED) {
      if (APrunning) {
        displayScreenLine ("WiFi: AP Mode", lineNr++, false);
      }
      if (WiFi.status() == WL_CONNECTED && strlen(ssid)>0) {
        IPAddress ip = WiFi.localIP();
        sprintf (outData, "WiFi: %s", ssid);
        displayScreenLine (outData, lineNr++, false);
        if (charsPerLine < 20)
          sprintf (outData, " %u.%u.%u.%u", ip[0], ip[1], ip[2], ip[3]);
        else
          sprintf (outData, "Addr: %u.%u.%u.%u", ip[0], ip[1], ip[2], ip[3]);
        displayScreenLine (outData, lineNr++, false);
      }
      displayScreenLine (" Svr: Connecting", lineNr++, false);
      if (APrunning || WiFi.status() == WL_CONNECTED) connectServices();
    }
    else {
      displayScreenLine ("Wifi: Connecting", lineNr++, false);
    }
  }
}
#endif


// Decode reason for last reset
void print_reset_reason(uint8_t n, RESET_REASON reason)
{
  if (reason>0 && reason<17) {
    Serial.printf ("%s CPU %d reset reason: ", getTimeStamp(), n);
    switch ( reason)
    {
      case 1  : Serial.printf ("Vbat power on reset");break;
      case 3  : Serial.printf ("Software reset digital core");break;
      case 4  : Serial.printf ("Legacy watch dog reset digital core");break;
      case 5  : Serial.printf ("Deep Sleep reset digital core");break;
      case 6  : Serial.printf ("Reset by SLC module, reset digital core");break;
      case 7  : Serial.printf ("Timer Group0 Watch dog reset digital core");break;
      case 8  : Serial.printf ("Timer Group1 Watch dog reset digital core");break;
      case 9  : Serial.printf ("RTC Watch dog Reset digital core");break;
      case 10 : Serial.printf ("Instrusion tested to reset CPU");break;
      case 11 : Serial.printf ("Time Group reset CPU");break;
      case 12 : Serial.printf ("Software reset CPU");break;
      case 13 : Serial.printf ("RTC Watch dog Reset CPU");break;
      case 14 : Serial.printf ("for APP CPU, reset by PRO CPU");break;
      case 15 : Serial.printf ("Reset when the vdd voltage is not stable");break;
      case 16 : Serial.printf ("RTC Watch dog reset digital core and rtc module");break;
      default : Serial.printf ("Unknown - NO_MEAN code");
    }
    Serial.printf ("\r\n");
  }
}
