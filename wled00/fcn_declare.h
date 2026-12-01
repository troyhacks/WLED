#ifndef WLED_FCN_DECLARE_H
#define WLED_FCN_DECLARE_H

/*
 * All globally accessible functions are declared here
 */

#if !defined(FASTLED_VERSION) // only pull in FastLED if we don't have it yet
  #define FASTLED_INTERNAL
  #include <FastLED.h>
#endif

// The AudioReactive publish path: ONE lock and ONE published RTA frame, and
// the number of RTA channels that goes with it.
#include "ar_publish.h"

//button.cpp
void shortPressAction(uint8_t b=0);
void longPressAction(uint8_t b=0);
void doublePressAction(uint8_t b=0);
bool isButtonPressed(uint8_t b=0);
void handleButton();
void handleIO();

//cfg.cpp
bool deserializeConfig(JsonObject doc, bool fromFS = false);
void deserializeConfigFromFS();
bool deserializeConfigSec();
void serializeConfig();
void serializeConfigSec();
bool getHostnameFromConfig(char* dest, size_t maxLen);

template<typename DestType>
bool getJsonValue(const JsonVariant& element, DestType& destination) {
  if (element.isNull()) {
    return false;
  }

  destination = element.as<DestType>();
  return true;
}

template<typename DestType, typename DefaultType>
bool getJsonValue(const JsonVariant& element, DestType& destination, const DefaultType defaultValue) {
  if(!getJsonValue(element, destination)) {
    destination = defaultValue;
    return false;
  }

  return true;
}


//colors.cpp
#if !defined(ARDUINO_ARCH_ESP32) || !defined(WLEDMM_FASTPATH) || defined(WLEDMM_SAVE_FLASH)  // WLEDMM: color utils moved into colorTools.hpp, so the compiler may inline these functions (faster)
uint32_t __attribute__((const)) color_blend(uint32_t,uint32_t,uint_fast16_t,bool b16=false);  // WLEDMM: added attribute const
uint32_t __attribute__((const)) color_add(uint32_t,uint32_t, bool fast=false);                // WLEDMM: added attribute const
uint32_t __attribute__((const)) color_fade(uint32_t c1, uint8_t amount, bool video=false);
#else
#include "colorTools.hpp"
#endif

inline uint32_t colorFromRgbw(byte* rgbw) { return uint32_t((byte(rgbw[3]) << 24) | (byte(rgbw[0]) << 16) | (byte(rgbw[1]) << 8) | (byte(rgbw[2]))); }
void colorHStoRGB(uint16_t hue, byte sat, byte* rgb); //hue, sat to rgb
void colorKtoRGB(uint16_t kelvin, byte* rgb);
void colorCTtoRGB(uint16_t mired, byte* rgb); //white spectrum to rgb
void colorXYtoRGB(float x, float y, byte* rgb); // only defined if huesync disabled TODO
void colorRGBtoXY(byte* rgb, float* xy); // only defined if huesync disabled TODO
void colorFromDecOrHexString(byte* rgb, char* in);
bool colorFromHexString(byte* rgb, const char* in);
uint32_t colorBalanceFromKelvin(uint16_t kelvin, uint32_t rgb);
uint16_t __attribute__((const)) approximateKelvinFromRGB(uint32_t rgb);                       // WLEDMM: added attribute const
void setRandomColor(byte* rgb);
uint8_t gamma8_cal(uint8_t b, float gamma);
/// The gamma the palettes are authored in - the display's curve, which is why
/// a palette's colours need no correction and a picture's do.
constexpr float kPictureGamma = 2.4f;
void calcGammaTable(float gamma);
uint8_t __attribute__((pure)) gamma8(uint8_t b);                                              // WLEDMM: added attribute pure
uint32_t __attribute__((pure)) gamma32(uint32_t);                                             // WLEDMM: added attribute pure
uint8_t unGamma8(uint8_t value);                                                              // WLEDMM revert gamma correction
uint32_t unGamma24(uint32_t c);                                                               // WLEDMM for 24bit color (white left as-is)

//dmx_output.cpp
void initDMXOutput();
void handleDMXOutput();

//dmx_input.cpp
void initDMXInput();
void handleDMXInput();

//e131.cpp
void handleE131Packet(e131_packet_t* p, IPAddress clientIP, byte protocol);
void handleDMXData(uint16_t uni, uint16_t dmxChannels, uint8_t* e131_data, uint8_t mde, uint16_t previousUniverses);
void handleArtnetPollReply(IPAddress ipAddress);
void prepareArtnetPollReply(ArtPollReply* reply);
void sendArtnetPollReply(ArtPollReply* reply, IPAddress ipAddress, uint16_t portAddress);

//file.cpp
bool handleFileRead(AsyncWebServerRequest*, String path);
bool writeObjectToFileUsingId(const char* file, uint16_t id, JsonDocument* content);
bool writeObjectToFile(const char* file, const char* key, JsonDocument* content);
bool readObjectFromFileUsingId(const char* file, uint16_t id, JsonDocument* dest);
bool readObjectFromFile(const char* file, const char* key, JsonDocument* dest);
bool readObjectFromFileSD(const char* file, const char* key, JsonDocument* dest);
void updateFSInfo();
void closeFile();
void invalidateFileNameCache();   // WLEDMM call when new files were uploaded

//hue.cpp
void handleHue();
void reconnectHue();
void onHueError(void* arg, AsyncClient* client, int8_t error);
void onHueConnect(void* arg, AsyncClient* client);
void sendHuePoll();
void onHueData(void* arg, AsyncClient* client, void *data, size_t len);

//improv.cpp
enum ImprovRPCType {
  Command_Wifi = 0x01,
  Request_State = 0x02,
  Request_Info = 0x03,
  Request_Scan = 0x04
};

void handleImprovPacket();
void sendImprovRPCResult(ImprovRPCType type, uint8_t n_strings = 0, const char **strings = nullptr);
void sendImprovStateResponse(uint8_t state, bool error = false);
void sendImprovInfoResponse();
void startImprovWifiScan();
void handleImprovWifiScan();
void sendImprovIPRPCResult(ImprovRPCType type);

//ir.cpp
void applyRepeatActions();
byte relativeChange(byte property, int8_t amount, byte lowerBoundary = 0, byte higherBoundary = 0xFF);
void decodeIR(uint32_t code);
void decodeIR24(uint32_t code);
void decodeIR24OLD(uint32_t code);
void decodeIR24CT(uint32_t code);
void decodeIR40(uint32_t code);
void decodeIR44(uint32_t code);
void decodeIR21(uint32_t code);
void decodeIR6(uint32_t code);
void decodeIR9(uint32_t code);
void decodeIRJson(uint32_t code);
void decodeIR24MC(uint32_t code); //WLEDMM

void initIR();
void handleIR();

//json.cpp
#include "ESPAsyncWebServer.h"
#include "src/dependencies/json/ArduinoJson-v6.h"
#include "src/dependencies/json/AsyncJson-v6.h"
#include "FX.h"

bool deserializeSegment(JsonObject elem, byte it, byte presetId = 0);
bool deserializeState(JsonObject root, byte callMode = CALL_MODE_DIRECT_CHANGE, byte presetId = 0);
void serializeSegment(JsonObject& root, Segment& seg, byte id, bool forPreset = false, bool segmentBounds = true);
void serializeState(JsonObject root, bool forPreset = false, bool includeBri = true, bool segmentBounds = true, bool selectedSegmentsOnly = false);
void serializeInfo(JsonObject root);
void serializeModeNames(JsonArray arr, const char *qstring);
void serializeModeData(JsonObject root);
void serveJson(AsyncWebServerRequest* request);
#ifdef WLED_ENABLE_JSONLIVE
bool serveLiveLeds(AsyncWebServerRequest* request, uint32_t wsClient = 0);
#endif

#ifdef ARDUINO_ARCH_ESP32
#include <esp_system.h>
int getCoreResetReason(int core);
String resetCode2Info(int reason);
esp_reset_reason_t getRestartReason();
String restartCode2Info(esp_reset_reason_t reason);
String restartCode2InfoLong(esp_reset_reason_t reason);
#endif

//led.cpp
void setValuesFromSegment(uint8_t s);
void setValuesFromMainSeg();
void setValuesFromFirstSelectedSeg();
void resetTimebase();
void toggleOnOff();
void applyBri();
void applyFinalBri();
void applyValuesToSelectedSegs();
void colorUpdated(byte callMode);
void stateUpdated(byte callMode);
void updateInterfaces(uint8_t callMode);
void handleTransitions();
void handleNightlight();

#if !defined(ARDUINO_ARCH_ESP32) || !defined(WLEDMM_FASTPATH) || defined(WLEDMM_SAVE_FLASH)  // WLEDMM: color utils moved into colorTools.hpp, so comiler can inline calls (up to 12% faster)
byte __attribute__((pure)) scaledBri(byte in);                     // WLEDMM: added attribute pure
#endif

//mqtt.cpp
bool initMqtt();
void publishMqtt();

//ntp.cpp
void handleTime();
void handleNetworkTime();
void sendNTPPacket();
bool checkNTPResponse();
void updateLocalTime();
void getTimeString(char* out);
bool checkCountdown();
void setCountdown();
byte weekdayMondayFirst();
void checkTimers();
void calculateSunriseAndSunset();
void setTimeFromAPI(uint32_t timein);

//overlay.cpp
void handleOverlayDraw();
void _overlayAnalogCountdown();
void _overlayAnalogClock();

//playlist.cpp
void suspendPlaylist(); // WLEDMM support function for auto playlist usermod
void shufflePlaylist();
void unloadPlaylist();
int16_t loadPlaylist(JsonObject playlistObject, byte presetId = 0);
void handlePlaylist();
void serializePlaylist(JsonObject obj);

//presets.cpp
bool presetsSavePending(void);    // WLEDMM true if presetToSave, playlistSave or saveLedmap
bool presetsActionPending(void);  // WLEDMM true if presetToApply, presetToSave, playlistSave or saveLedmap
void initPresetsFile();
void handlePresets();
bool applyPreset(byte index, byte callMode = CALL_MODE_DIRECT_CHANGE);
void applyPresetWithFallback(uint8_t presetID, uint8_t callMode, uint8_t effectID = 0, uint8_t paletteID = 0);
inline bool applyTemporaryPreset() {return applyPreset(255);};
void savePreset(byte index, const char* pname = nullptr, JsonObject saveobj = JsonObject());
inline void saveTemporaryPreset() {savePreset(255);};
void deletePreset(byte index);
bool getPresetName(byte index, String& name);
bool getCachedPresetMetadata(byte index, String& name, bool& isPlaylist);
void buildPresetCache();
String strip_unicode(const String& name);
bool getCachedPresetExists(int id);
byte getRandomPresetId();
int getPreviousPreset(int currentId);
int getNextPreset(int currentId);
void initPresetMapping();
#if defined(USERMOD_PIONEER_PROLINK) || defined(USERMOD_PIONEER_PROLINK_V3)
uint16_t getPioneerColorRGB565(uint8_t colorIndex);
uint32_t getPioneerColorRGB(uint8_t colorIndex);
uint32_t getWaveformRawRGB(uint16_t index);
void handleSerialInput(char inpuit);
#endif

struct PresetMetadata {
  bool exists;
  bool isPlaylist;
  uint8_t repeat;     // WLEDMM v3: playlist repeat count (0 = infinite, N>0 = finite N+1)
  char name[33]; // adjust size to match your actual struct
  char ql[9];   // WLEDMM v3: quickload name from preset's "ql" field.
                // Empty string if unset. WLED's web UI uses 2 chars; we
                // size for 8 to allow unicode (matches quickLoad[9]
                // in presets.cpp).
  int8_t ledmap;  // WLEDMM v3: ledmap at save time, or -1 if unset.
                   // Mirrors the saveLedmap in presets.cpp.
};

extern PresetMetadata* presetCache;

// WLEDMM v3: read the playlist repeat value for a saved preset slot.
// Returns 0 if the slot doesn't exist, isn't a playlist, or the cache
// hasn't been built yet. 0 also means "infinite loop" for a valid
// playlist — callers that need to distinguish should check
// getCachedPresetExists(slot) && isPlaylist first.
uint8_t getPresetRepeat(byte slot);

// WLEDMM v3: read the saved quickload name for a preset slot. Returns
// an empty string ("") if unset or the slot doesn't exist. Caller does
// not own the returned pointer; do not free it.
const char* getPresetQL(byte slot);

// WLEDMM v3: read the ledmap associated with a saved preset, or -1 if
// unset. Mirrors saveLedmap in presets.cpp.
int8_t getPresetLedmap(byte slot);

// WLEDMM v3: preset navigation helpers. The MIDI usermod's
// jumpPreset() and similar code in other usermods (e.g., Pioneer
// v3) all need to walk the preset list — these helpers provide
// a single, correct implementation.
//
// All functions return 0 if no valid slot is found (0 is a reserved
// "no preset" value in WLED's currentPreset). Wrap-around: getNextPreset
// at slot 250 returns 1, getPreviousPreset at slot 1 returns 250.
byte getNextPreset(byte slot);
byte getPreviousPreset(byte slot);
byte getFirstPreset();   // lowest existing slot, 0 if none
byte getLastPreset();    // highest existing slot, 0 if none
uint16_t getPresetCount();  // total number of saved presets (all types)

// WLEDMM v3: count of saved PLAYLIST presets specifically. The MIDI
// usermod uses this to decide whether to show a "playlists" group
// indicator on the controller.
uint16_t getPlaylistPresetCount();

// Optionally declare helpers too
std::vector<int> buildPresetPool();
int getPresetForPhrase(int phraseIdx, const std::vector<int>& pool);
int getPresetForPhraseNoRepeat(int phraseIdx, const std::vector<int>& pool);

//remote.cpp
void handleRemote();

//set.cpp
bool isAsterisksOnly(const char* str, byte maxLen);
void handleSettingsSet(AsyncWebServerRequest *request, byte subPage);
bool handleSet(AsyncWebServerRequest *request, const String& req, bool apply=true);

//udp.cpp
void notify(byte callMode, bool followUp=false);
uint8_t realtimeBroadcast(uint8_t type, IPAddress client, uint32_t length, uint8_t* buffer, uint8_t bri = 255, bool isRGBW = false, uint32_t outouts = 1, uint32_t leds_per_output = 1, uint8_t fps_limit = 1, uint8_t color_order = 0, bool e131_multicast = false);
void realtimeLock(uint32_t timeoutMs, byte md = REALTIME_MODE_GENERIC);
void exitRealtime();
void handleNotifications();
void setRealtimePixel(uint16_t i, byte r, byte g, byte b, byte w);
void refreshNodeList();
void sendSysInfoUDP();

// parlio.cpp
uint8_t show_parlio(uint8_t* parallelPins, uint32_t length, uint8_t* buffer_in, uint8_t bri, bool isRGBW, uint8_t outputs, uint16_t leds_per_output, uint8_t color_order, bool reconfigure = false, bool gammacorrect = true);

//network.cpp
int getSignalQuality(int rssi) __attribute__((const));
// The Arduino core's Wi-Fi event type (WiFiEvent_t) does not exist in the
// IDF build - the events come through the Arduino-shaped enumeration in the
// compatibility layer (arduino_event_id_t) instead.  The P4 was already
// excluded from this; the S31 is the same.
#if !defined(WLED_BUILD_IDF)
void WiFiEvent(WiFiEvent_t event);
#endif

void print_wifi_protocols(const char* prefix, uint16_t protocols);
const char* wifi_band_mode_to_string(wifi_band_mode_t mode);

//um_manager.cpp
typedef enum UM_Data_Types {
  UMT_BYTE = 0,
  UMT_UINT16,
  UMT_INT16,
  UMT_UINT32,
  UMT_INT32,
  UMT_FLOAT,
  UMT_DOUBLE,
  UMT_BYTE_ARR,
  UMT_UINT16_ARR,
  UMT_INT16_ARR,
  UMT_UINT32_ARR,
  UMT_INT32_ARR,
  UMT_FLOAT_ARR,
  UMT_DOUBLE_ARR
} um_types_t;
typedef struct UM_Exchange_Data {
  // should just use: size_t arr_size, void **arr_ptr, byte *ptr_type
  size_t       u_size;                 // size of u_data array
  um_types_t  *u_type;                 // array of data types
  void       **u_data;                 // array of pointers to data
  UM_Exchange_Data() {
    u_size = 0;
    u_type = nullptr;
    u_data = nullptr;
  }
  ~UM_Exchange_Data() {
    if (u_type) delete[] u_type;
    if (u_data) delete[] u_data;
  }
} um_data_t;
const unsigned int um_data_size = sizeof(um_data_t);  // 12 bytes

#include "event_bus.h"  // WLEDMM v3: wled::Event, wled::EventBus, wled::EventType

class Usermod {
  protected:
    um_data_t *um_data; // um_data should be allocated using new in (derived) Usermod's setup() or constructor
    bool enabled = false; //WLEDMM
    const char *_name; //WLEDMM
    bool initDone = false; //WLEDMM
    unsigned long lastTime = 0; //WLEDMM
  public:
    Usermod(const char *_name = nullptr, bool enabled=false) { um_data = nullptr; this->_name = _name; this->enabled=enabled;}
    virtual ~Usermod() { if (um_data) delete um_data; }
    virtual void setup() = 0; // pure virtual, has to be overriden
    virtual void loop() = 0;  // pure virtual, has to be overriden
    // The usermod's name, for a log that has to say WHICH one.  The
    // AudioReactive usermod and the control surfaces have names; the rest
    // do not, and say nothing rather than lie.
    const char* getName() const { return _name ? _name : "usermod"; }
    virtual void loop2() {}                                                  // WLEDMM called just before effects will be processed
    virtual void handleOverlayDraw() {}                                      // called after all effects have been processed, just before strip.show()
    virtual bool handleButton(uint8_t b) { return false; }                   // button overrides are possible here
    // WLEDMM: a button that is not on a GPIO of the chip.
    //
    // The core asks the usermods first: a usermod that owns the button
    // answers for it and the core does not read the pin. This is how the
    // IO expander on the C5 remote becomes a set of real WLED buttons - the
    // debounce, the long press, the double press and the macro (a preset, or
    // an action) all stay the core's.
    //
    // Return true when the button is answered for, and write the state.
    virtual bool buttonState(uint8_t index, bool &pressed) { (void)index; (void)pressed; return false; }
    // WLEDMM: a button macro that is an ACTION rather than a preset number.
    //
    // Macro values at or above WLED_BTN_ACTION_BASE are actions; the usermods
    // are asked which of them they own, and the one that owns it does it.
    virtual bool handleButtonAction(uint16_t action) { (void)action; return false; }
    virtual bool getUMData(um_data_t **data) { if (data) *data = nullptr; return false; }; // usermod data exchange [see examples for audio effects]
    virtual void connected() {}                                              // called when WiFi is (re)connected
    virtual void appendConfigData() {}                                       // helper function called from usermod settings page to add metadata for entry fields
    virtual void addToJsonState(JsonObject& obj) {}                          // add JSON objects for WLED state
    virtual void addToJsonInfo(JsonObject& obj) {}                           // add JSON objects for UI Info page
    // WLEDMM: publish the usermod's own statistics to the /json/ar endpoint.
    //
    // The info page is for a person reading a handful of numbers at a glance;
    // the endpoint is the machine-readable twin of it - every number, as a
    // number, with the unit in the key's name. A usermod with nothing to
    // publish leaves the default alone.
    virtual void addToJsonAr(JsonObject& obj) {}                              // add JSON objects for the /json/ar endpoint
    virtual void readFromJsonState(JsonObject& obj) {}                       // process JSON messages received from web server
    virtual void addToConfig(JsonObject& obj) {                              // add JSON entries that go to cfg.json
      JsonObject top = obj.createNestedObject(FPSTR(_name));                 // WLEDMM: set enabled and _name
      top[FPSTR("enabled")] = enabled;
    }
    virtual bool readFromConfig(JsonObject& obj) {                           // Note as of 2021-06 readFromConfig() now needs to return a bool, see usermod_v2_example.h
      JsonObject top = obj[FPSTR(_name)];                                    // WLEDMM: get enabled and _name
      return !top.isNull() && getJsonValue(top[FPSTR("enabled")], enabled);
    }
    virtual void onMqttConnect(bool sessionPresent) {}                       // fired when MQTT connection is established (so usermod can subscribe)
    virtual bool onMqttMessage(char* topic, char* payload) { return false; } // fired upon MQTT message received (wled topic)
    virtual void onUpdateBegin(bool) {}                                      // fired prior to and after unsuccessful firmware update
    virtual void onStateChange(uint8_t mode) {}                              // fired upon WLED state change
    // WLEDMM v3 hooks — see event_bus.h and the onPreStateChange call
    // site in led.cpp. Both default to no-op so existing usermods are
    // unaffected.
    virtual void onPreStateChange(uint8_t mode) {}                           // fired BEFORE stateUpdated wipes currentPreset; latch pre-wipe values here
    virtual void onEvent(const wled::Event& ev) {}                          // fired for every v3 event; see event_bus.h
    virtual uint16_t getId() {return USERMOD_ID_UNSPECIFIED;}
};

class UsermodManager {
  private:
    Usermod* ums[WLED_MAX_USERMODS];
    unsigned numMods = 0;

  public:
    void loop();
    void loop2();   // WLEDMM loop just before drawing effects (presets and everything already handled)
    void handleOverlayDraw();
    bool handleButton(uint8_t b);
    // WLEDMM: ask the usermods whether one of them owns this button.
    bool buttonState(uint8_t index, bool &pressed);
    // WLEDMM: ask the usermods whether one of them owns this button action.
    bool handleButtonAction(uint16_t action);
    bool getUMData(um_data_t **um_data, uint8_t mod_id = USERMOD_ID_RESERVED); // USERMOD_ID_RESERVED will poll all usermods
    void setup();
    void connected();
    // void appendConfigData(); //WLEDMM not used
    void addToJsonState(JsonObject& obj);
    void addToJsonInfo(JsonObject& obj);
    void addToJsonAr(JsonObject& obj);   // WLEDMM: the /json/ar endpoint
    void readFromJsonState(JsonObject& obj);
    void addToConfig(JsonObject& obj);
    bool readFromConfig(JsonObject& obj);
    void onMqttConnect(bool sessionPresent);
    bool onMqttMessage(char* topic, char* payload);
    void onUpdateBegin(bool);
    void onStateChange(uint8_t);
    void onPreStateChange(uint8_t);   // WLEDMM v3: fan-out for pre-state-change latch
    void onEvent(const wled::Event& ev);  // WLEDMM v3: fan-out for the v3 event bus
    bool add(Usermod* um);
    Usermod* lookup(uint16_t mod_id);
    Usermod* lookupName(const char *mod_name); //WLEDMM
    // WLEDMM v3: index-based accessor used by EventBus::publish() to
    // walk all usermods. Returns nullptr if i is out of range.
    Usermod* getMod(unsigned i) { return (i < numMods) ? ums[i] : nullptr; }
    byte getModCount() {return numMods;};
};

//usermods_list.cpp
void registerUsermods();

//usermod.cpp
void userSetup();
void userConnected();
void userLoop();

//util.cpp
bool saveBakedLedMap(const char* name, uint16_t width, uint16_t height, uint32_t* mappingTable, uint32_t tableSize, const char* filename = "/panel_map.json");
bool backupLittleFStoSD();
bool copyDirectory(const char* srcDir, const char* destDir);
bool copyFile(const char* srcPath, const char* destPath);
bool removeDirectory(const char* path);

// in wled.cpp for now
bool is_sdcard_mounted(void);

void scanI2C();
void dumpAllTaskHWMs(void);
#define inoise8 perlin8   // fastled legacy alias
#define inoise16 perlin16 // fastled legacy alias
#define hex2int(a) (((a)>='0' && (a)<='9') ? (a)-'0' : ((a)>='A' && (a)<='F') ? (a)-'A'+10 : ((a)>='a' && (a)<='f') ? (a)-'a'+10 : 0)
int getNumVal(const String* req, uint32_t pos);
void parseNumber(const char* str, byte* val, byte minv = 0, byte maxv = 255);
bool getVal(JsonVariant elem, byte* val, byte minv = 0, byte maxv = 255);
bool updateVal(const char* req, const char* key, byte* val, byte minv = 0, byte maxv = 255);
void oappendUseDeflate(bool OnOff); // enable / disable string squeezing
bool oappend(const char* txt); // append new c string to temp buffer efficiently
bool oappendi(int i);          // append new number to temp buffer efficiently
void sappend(char stype, const char* key, int val);
void sappends(char stype, const char* key, char* val);
void prepareHostname(char* hostname);
bool startsWithWled(const char* s);
bool isAsterisksOnly(const char* str, byte maxLen)  __attribute__((pure));
bool requestJSONBufferLock(uint8_t module=255);
// The same, but WITHOUT waiting: it fails at once if the document is busy.
// For the callers that must not be stalled by it - the main loop's state
// push, which the LED rendering waits behind.
bool tryJSONBufferLock(uint8_t module=255);
void releaseJSONBufferLock();
// The HID control surface's LED demo (the serial console's 'r').
void hidctlToggleLedDemo();
uint8_t extractModeName(uint8_t mode, const char *src, char *dest, uint8_t maxLen);
uint8_t extractModeSlider(uint8_t mode, uint8_t slider, char *dest, uint8_t maxLen, uint8_t *var = nullptr);
int16_t extractModeDefaults(uint8_t mode, const char *segVar);
void checkSettingsPIN(const char *pin);
uint16_t  __attribute__((pure)) crc16(const unsigned char* data_p, size_t length);   // WLEDMM: added attribute pure

uint16_t beatsin88_t(accum88 beats_per_minute_88, uint16_t lowest = 0, uint16_t highest = 65535, uint32_t timebase = 0, uint16_t phase_offset = 0);
uint16_t beatsin16_t(accum88 beats_per_minute, uint16_t lowest = 0, uint16_t highest = 65535, uint32_t timebase = 0, uint16_t phase_offset = 0);
uint8_t beatsin8_t(accum88 beats_per_minute, uint8_t lowest = 0, uint8_t highest = 255, uint32_t timebase = 0, uint8_t phase_offset = 0);

// number of audioreactive frequency channels published in um_data->u_data[2]
#ifndef NUM_GEQ_CHANNELS
#define NUM_GEQ_CHANNELS 16
#endif

// The AudioReactive publish path: ONE lock and ONE published RTA frame, with
// the number of RTA channels in it. The RTA bands are BOARD-LOCAL on purpose:
// the shared um_data structure is carried between WLED instances and
// serialised with its type tags, so growing it - which is what a 13th entry
// did - invalidates the packet on every instance that does not carry this
// code. The UDP sound sync packet and um_data both stay at their original
// sizes; the publish module is the only way the 31 bands get out of the
// usermod and into an effect.

um_data_t* simulateSound(uint8_t simulationId);
// WLEDMM enumerateLedmaps(); moved to FX.h
uint8_t get_random_wheel_index(uint8_t pos);
CRGB getCRGBForBand(int x, uint8_t *fftResult, int pal); //WLEDMM netmindz ar palette
char *cleanUpName(char *in); // to clean up a name that was read from file

uint32_t hashInt(uint32_t s);
int32_t perlin1D_raw(uint32_t x, bool is16bit = false);
int32_t perlin2D_raw(uint32_t x, uint32_t y, bool is16bit = false);
int32_t perlin3D_raw(uint32_t x, uint32_t y, uint32_t z, bool is16bit = false);
uint16_t perlin16(uint32_t x);
uint16_t perlin16(uint32_t x, uint32_t y);
uint16_t perlin16(uint32_t x, uint32_t y, uint32_t z);
uint8_t perlin8(uint16_t x);
uint8_t perlin8(uint16_t x, uint16_t y);
uint8_t perlin8(uint16_t x, uint16_t y, uint16_t z);

// fast (true) random numbers using hardware RNG, all functions return values in the range lowerlimit to upperlimit-1
// note: for true random numbers with high entropy, do not call faster than every 200ns (5MHz)
// tests show it is still highly random reading it quickly in a loop (better than fastled PRNG)
// for 8bit and 16bit random functions: no limit check is done for best speed
// 32bit inputs are used for speed and code size, limits don't work if inverted or out of range
// inlining does save code size except for random(a,b) and 32bit random with limits
#ifdef ESP8266
#define HW_RND_REGISTER RANDOM_REG32
#else // ESP32 family
#include "soc/wdev_reg.h"
#define HW_RND_REGISTER REG_READ(WDEV_RND_REG)
#endif
#define random hw_random // replace arduino random()
inline uint32_t hw_random() { return HW_RND_REGISTER; };
uint32_t hw_random(uint32_t upperlimit); // not inlined for code size
int32_t hw_random(int32_t lowerlimit, int32_t upperlimit);
inline uint16_t hw_random16() { return HW_RND_REGISTER; };
inline uint16_t hw_random16(uint32_t upperlimit) { return (hw_random16() * upperlimit) >> 16; }; // input range 0-65535 (uint16_t)
inline int16_t hw_random16(int32_t lowerlimit, int32_t upperlimit) { int32_t range = upperlimit - lowerlimit; return lowerlimit + hw_random16(range); }; // signed limits, use int16_t ranges
inline uint8_t hw_random8() { return HW_RND_REGISTER; };
inline uint8_t hw_random8(uint32_t upperlimit) { return (hw_random8() * upperlimit) >> 8; }; // input range 0-255
inline uint8_t hw_random8(uint32_t lowerlimit, uint32_t upperlimit) { uint32_t range = upperlimit - lowerlimit; return lowerlimit + hw_random8(range); }; // input range 0-255

// RAII guard class for the JSON Buffer lock
// Modeled after std::lock_guard
class JSONBufferGuard {
  bool holding_lock;
  public:
    inline JSONBufferGuard(uint8_t module=255) : holding_lock(requestJSONBufferLock(module)) {};
    inline ~JSONBufferGuard() { if (holding_lock) releaseJSONBufferLock(); };
    inline JSONBufferGuard(const JSONBufferGuard&) = delete; // Noncopyable
    inline JSONBufferGuard& operator=(const JSONBufferGuard&) = delete;
    inline JSONBufferGuard(JSONBufferGuard&& r) : holding_lock(r.holding_lock) { r.holding_lock = false; };  // but movable
    inline JSONBufferGuard& operator=(JSONBufferGuard&& r) { holding_lock |= r.holding_lock; r.holding_lock = false; return *this; };
    inline bool owns_lock() const { return holding_lock; }
    explicit inline operator bool() const { return owns_lock(); };
    inline void release() { if (holding_lock) releaseJSONBufferLock(); holding_lock = false; }
};

#ifdef WLED_ADD_EEPROM_SUPPORT
//wled_eeprom.cpp
void applyMacro(byte index);
void deEEP();
void deEEPSettings();
void clearEEPROM();
#endif

//wled_math.cpp
void init_math();

// WLEDMM: math functions inlined for speed

// 16-bit, integer based Bhaskara I's sine approximation: 16*x*(pi - x) / (5*pi^2 - 4*x*(pi - x))
// input is 16bit unsigned (0-65535), output is 16bit signed (-32767 to +32767)
// optimized integer implementation by @dedehai
inline int16_t sin16_t(uint16_t theta) {
  int scale = 1;
  if (theta > 0x7FFF) {
    theta = 0xFFFF - theta;
    scale = -1; // second half of the sine function is negative (pi - 2*pi)
  }
  uint32_t precal = theta * (0x7FFF - theta);
  uint64_t numerator = (uint64_t)precal * (4 * 0x7FFF); // 64bit required
  int32_t denominator = 1342095361 - precal; // 1342095361 is 5 * 0x7FFF^2 / 4
  int16_t result = numerator / denominator;
  return result * scale;
}
SPM_IRAM_ATTR inline int16_t cos16_t(uint16_t theta) {
  return sin16_t(theta + 0x4000); //cos(x) = sin(x+pi/2)
}

#if defined(ARDUINO_ARCH_ESP32)
// WLEDMM: use pre-calculated lookup-table for sin8_t
SPM_IRAM_ATTR extern uint8_t sinT[256];    // wled_math.cpp
SPM_IRAM_ATTR inline uint8_t sin8_t(uint8_t theta) { return sinT[theta]; }
#else
// no LUT on 8266, to save 256 bytes of RAM
inline uint8_t sin8_t(uint8_t theta) {
  int32_t sin16 = sin16_t((uint16_t)theta * 257); // 255 * 257 = 0xFFFF
  sin16 += 0x7FFF + 128; //shift result to range 0-0xFFFF, +128 for rounding
  return min(sin16, int32_t(0xFFFF)) >> 8; // min performs saturation, and prevents overflow
}
#endif
SPM_IRAM_ATTR inline uint8_t cos8_t(uint8_t theta) {
  return sin8_t(theta + 64); //cos(x) = sin(x+pi/2)
}

//float cos_t(float phi); // use float math
//float sin_t(float phi);
//float tan_t(float x);

float sin_approx(float theta); // uses integer math (converted to float), accuracy +/-0.0015 (compared to sinf())
float cos_approx(float theta);
float tan_approx(float x);
#if defined(WLED_USE_UNREAL_MATH)
float atan2_t(float y, float x);
float acos_t(float x);
float asin_t(float x);
template <typename T> T atan_t(T x);
float floor_t(float x);
float fmod_t(float num, float denom);
#endif
#define sin_t sin_approx
#define cos_t cos_approx
#define tan_t tan_approx

#if !defined(WLED_USE_UNREAL_MATH)
#include <math.h>  // standard math functions. use a lot of flash
#define atan2_t atan2f
#define asin_t asinf
#define acos_t acosf
#define atan_t atanf
#define fmod_t fmodf
#define floor_t floorf
#endif
/*
#define sin_t sinf
#define cos_t cosf
#define tan_t tanf
*/

#include <math.h>  // standard math functions. use a lot of flash
#define atan2_t atan2f
#define asin_t asinf
#define acos_t acosf
#define atan_t atanf
#define fmod_t fmodf
#define floor_t floorf
/*
#define sin_t sinf
#define cos_t cosf
#define tan_t tanf
*/

//wled_serial.cpp
void handleSerial();
void updateBaudRate(uint32_t rate);
bool canUseSerial(void);   // WLEDMM returns true if Serial can be used for debug output (i.e. not configured for other purpose)
void serial_drain();
void task_list();

//wled_server.cpp
bool isIp(String str);
void createEditHandler(bool enable);
bool captivePortal(AsyncWebServerRequest *request);
void initServer();
void serveIndexOrWelcome(AsyncWebServerRequest *request);
void serveIndex(AsyncWebServerRequest* request);
String msgProcessor(const String& var);
void serveMessage(AsyncWebServerRequest* request, uint16_t code, const String& headl, const String& subl="", byte optionT=255);
String settingsProcessor(const String& var);
String dmxProcessor(const String& var);
void serveSettings(AsyncWebServerRequest* request, bool post = false);
void serveSettingsJS(AsyncWebServerRequest* request);

//ws.cpp
void handleWs();
void wsEvent(AsyncWebSocket * server, AsyncWebSocketClient * client, AwsEventType type, void * arg, uint8_t *data, size_t len);
// The websocket state push.
//
// waitForLock false means it does NOT wait for the shared JSON document:
// the push is skipped if the document is busy.  The main loop's push uses
// that, because the LED rendering waits behind it and must not be stalled
// by a request that holds the document.
void sendDataWs(AsyncWebSocketClient * client = nullptr, bool waitForLock = true);

//xml.cpp
void XML_response(AsyncWebServerRequest *request, char* dest = nullptr);
void URL_response(AsyncWebServerRequest *request);
void getSettingsJS(AsyncWebServerRequest* request, byte subPage, char* dest); //WLEDMM add request

#endif
