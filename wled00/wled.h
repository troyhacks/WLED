#ifndef WLED_H
#define WLED_H
/*
   Main sketch, global variable declarations
   @title WLED project sketch
   @version 14.5.0-beta
 */

// version code in format yymmddb (b = daily build)
#ifndef VERSION
#define VERSION 2501170
#endif

// WLEDMM  - you can check for this define in usermods, to only enabled WLEDMM specific code in the "right" fork. Its not defined in AC WLED.
#define _MoonModules_WLED_

// a few hacks
#if !defined(ARDUINO_ARCH_ESP32)
#undef ESP_IDF_VERSION
#if !defined(ESP_IDF_VERSION_VAL)
#define ESP_IDF_VERSION_VAL(a,b,c) 99999999 // dummy
#endif
#endif

//WLEDMM + Moustachauve/Wled-Native 
// You can define custom product info from build flags.
// This is useful to allow API consumer to identify what type of WLED version
// they are interacting with. Be aware that changing this might cause some third
// party API consumers to consider this as a non-WLED device since the values
// returned by the API and by MQTT will no longer be default. However, most
// third party only uses mDNS to validate, so this is generally fine to change.
// For example, Home Assistant will still work fine even with this value changed.
// Use like this:
// -D WLED_BRAND="\"Custom Brand\""
// -D WLED_PRODUCT_NAME="\"Custom Product\""
#ifndef WLED_BRAND
  #define WLED_BRAND "WLED"
#endif
#ifndef WLED_PRODUCT_NAME
  #define WLED_PRODUCT_NAME "MoonModules"
#endif

//uncomment this if you have a "my_config.h" file you'd like to use
//#define WLED_USE_MY_CONFIG

// ESP8266-01 (blue) got too little storage space to work with WLED. 0.10.2 is the last release supporting this unit.

// ESP8266-01 (black) has 1MB flash and can thus fit the whole program, although OTA update is not possible. Use 1M(128K SPIFFS).
// 2-step OTA may still be possible: https://github.com/Aircoookie/WLED/issues/2040#issuecomment-981111096
// Uncomment some of the following lines to disable features:
// Alternatively, with platformio pass your chosen flags to your custom build target in platformio_override.ini

// You are required to disable over-the-air updates:
//#define WLED_DISABLE_OTA         // saves 14kb

// You can choose some of these features to disable:
//#define WLED_ENABLE_DMX          // uses 3.5kb (use LEDPIN other than 2)
//#define WLED_ENABLE_DMX_INPUT      // Listen for DMX over Serial
//#define WLED_ENABLE_JSONLIVE     // peek LED output via /json/live (WS binary peek is always enabled)
#ifndef WLED_DISABLE_LOXONE
  #define WLED_ENABLE_LOXONE       // uses 1.2kb
#endif
#ifndef WLED_DISABLE_WEBSOCKETS
  #define WLED_ENABLE_WEBSOCKETS
#endif

//#define WLED_DISABLE_ESPNOW      // Removes dependence on esp now 

#define WLED_ENABLE_FS_EDITOR      // enable /edit page for editing FS content. Will also be disabled with OTA lock

// to toggle usb serial debug (un)comment the following line
//#define WLED_DEBUG

// filesystem specific debugging
//#define WLED_DEBUG_FS

#ifndef WLED_WATCHDOG_TIMEOUT
  // 3 seconds should be enough to detect a lockup
  // define WLED_WATCHDOG_TIMEOUT=0 to disable watchdog, default
  #define WLED_WATCHDOG_TIMEOUT 0
#endif

//optionally disable brownout detector on ESP32.
//This is generally a terrible idea, but improves boot success on boards with a 3.3v regulator + cap setup that can't provide 400mA peaks
//#define WLED_DISABLE_BROWNOUT_DET

// WLEDMM MANDATORY flags
#undef WLEDMM_PROTECT_SERVICE // prevents crashes when effects are drawing while asyncWebServer tries to modify segments at the same time

// Library inclusions.
//
// The platform layer first: the clock, the IP address class, the filesystem
// and the portable String/Print/Stream.  Arduino.h re-exports them for the
// third-party libraries, but WLED's own code names them where they live.
#if defined(WLED_BUILD_IDF)
  #include <arduino_clock.h>   // the IDF build's own clock header
#endif
#include <IPAddress.h>
#include <FS.h>
#include <Arduino.h>
#ifdef ESP8266
  #include <ESP8266WiFi.h>
  #include <ESP8266mDNS.h>
  #include <ESPAsyncTCP.h>
  #include <LittleFS.h>
  extern "C"
  {
  #include <user_interface.h>
  }
  #ifndef WLED_DISABLE_ESPNOW
    #include <espnow.h>
  #endif
#else // ESP32
  #include <HardwareSerial.h>  // ensure we have the correct "Serial" on new MCUs (depends on ARDUINO_USB_MODE and ARDUINO_USB_CDC_ON_BOOT)
  #include "wled_console.h"    // WLEDMM: takes the name "Serial" over - one console for USB-Serial-JTAG and UART0
  #if defined(ESP_IDF_VERSION) && ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 0, 0)
    #if defined(WLED_USE_ETHERNET_ONLY) && !defined(WLED_USE_ETHERNET)
      #define WLED_USE_ETHERNET
    #endif
    #ifdef WLED_USE_ETHERNET
      #include <esp_eth.h>
    #endif
    #include "nvs_flash.h"
    #ifdef CONFIG_IDF_TARGET_ESP32P4
      #include <esp_hosted.h>
      #include "esp_hosted_ota.h"
      #include "esp_hosted_api_types.h"
      #include "ota_littlefs.h"
    #else
      #include <esp_wifi.h>
    #endif
    #ifdef CONFIG_IDF_TARGET_ESP32P4
      #define I2S_SDPIN 11
      #define I2S_WSPIN 10
      #define I2S_CKPIN 12
      #define MCLK_PIN  13
      #define HW_PIN_SDA 7
      #define HW_PIN_SCL 8
    #endif
  #else
    #include "WiFi.h"
  #endif
  #include <ETH.h>
  #include <ESPmDNS.h>
  #include <AsyncTCP.h>
  #if LOROL_LITTLEFS
    #ifndef CONFIG_LITTLEFS_FOR_IDF_3_2
      #define CONFIG_LITTLEFS_FOR_IDF_3_2
    #endif
    #include <LITTLEFS.h>
  #else
    #include <LittleFS.h>
  #endif
  #include "esp_task_wdt.h"

  #ifndef WLED_DISABLE_ESPNOW
    #include <esp_now.h>
  #endif
#endif
#include <Wire.h>
#include <SPI.h>

// The IDF v5 I2C master driver. Everything on the board's SDA/SCL pins - the
// audio codec, the HDMI bridge, the touch controller - talks through it.
#if defined(ARDUINO_ARCH_ESP32) && __has_include(<driver/i2c_master.h>)
  #include "driver/i2c_master.h"
  #define WLED_SHARED_I2C 1
#endif

#ifndef SPM_IRAM_ATTR
#define SPM_IRAM_ATTR
#endif

#ifndef FORCE_SPM_IRAM_ATTR
#define FORCE_SPM_IRAM_ATTR
#endif

#ifndef TCM_DRAM_ATTR
#define TCM_DRAM_ATTR
#endif

#include "src/dependencies/network/Network.h"
#if defined(ESP_IDF_VERSION) && ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 0, 0)
  #define Network WL_Network
#endif

#ifdef WLED_USE_MY_CONFIG
  #include "my_config.h"
#endif

#include <ESPAsyncWebServer.h>
#ifdef WLED_ADD_EEPROM_SUPPORT
  #include <EEPROM.h>
#endif
#include <WiFiUdp.h>
#include <DNSServer.h>
#ifndef WLED_DISABLE_OTA
  #define NO_OTA_PORT
  #include <ArduinoOTA.h>
#endif
#include <SPIFFSEditor.h>
#include "src/dependencies/time/TimeLib.h"
#include "src/dependencies/timezone/Timezone.h"
#include "src/dependencies/toki/Toki.h"

#ifdef WLED_ENABLE_DMX
 #ifdef ESP8266
  #include "src/dependencies/dmx/ESPDMX.h"
 #else //ESP32
  #include "src/dependencies/dmx/SparkFunDMX.h"
 #endif
#endif

#ifdef WLED_ENABLE_DMX_INPUT
  #include "dmx_input.h"
#endif

#include "src/dependencies/e131/ESPAsyncE131.h"
#include "ArtNetReceiver.h"

#define ARDUINOJSON_DECODE_UNICODE 0
#include "src/dependencies/json/AsyncJson-v6.h"
#include "src/dependencies/json/ArduinoJson-v6.h"

// ESP32-WROVER features SPI RAM (aka PSRAM) which can be allocated using ps_malloc()
// we can create custom PSRAMDynamicJsonDocument to use such feature (replacing DynamicJsonDocument)
// The following is a construct to enable code to compile without it.
// There is a code that will still not use PSRAM though:
//    AsyncJsonResponse is a derived class that implements DynamicJsonDocument (AsyncJson-v6.h)
#if defined(ARDUINO_ARCH_ESP32) && defined(BOARD_HAS_PSRAM) && (defined(WLED_USE_PSRAM) || defined(WLED_USE_PSRAM_JSON)) && 0 // TroyHacks: P4 FIXME: JSON in PSRAM is borked for some reason on v5.5
// WLEDMM the JSON_TO_PSRAM feature works, so use it by default
#undef  WLED_USE_PSRAM_JSON
#define WLED_USE_PSRAM_JSON
#undef  ALL_JSON_TO_PSRAM
#define ALL_JSON_TO_PSRAM

template <typename T>
struct PSRAM_Allocator {
  using value_type = T;

  PSRAM_Allocator() = default;

  template <typename U>
  PSRAM_Allocator(const PSRAM_Allocator<U>&) { }

  T* allocate(std::size_t n) {
    return static_cast<T*>(heap_caps_malloc_prefer(n * sizeof(T), 2, MALLOC_CAP_SPIRAM, MALLOC_CAP_INTERNAL));
  }

  void deallocate(T* p, std::size_t) {
    heap_caps_free(p);
  }

  bool operator==(const PSRAM_Allocator&) const { return true; }
  bool operator!=(const PSRAM_Allocator&) const { return false; }
};


using PSRAMDynamicJsonDocument = BasicJsonDocument<PSRAM_Allocator<char>>;

//#define DynamicJsonDocument PSRAMDynamicJsonDocument  // WLEDMM experiment
#else
#define PSRAMDynamicJsonDocument DynamicJsonDocument
#endif

#include "const.h"
#include "fcn_declare.h"
#include "NodeStruct.h"
#include "pin_manager.h"
#include "bus_manager.h"
#include "FX.h"

#ifndef CLIENT_SSID
  #define CLIENT_SSID DEFAULT_CLIENT_SSID
#endif

#ifndef CLIENT_PASS
  #define CLIENT_PASS ""
#endif

#ifndef MDNS_NAME
  #define MDNS_NAME DEFAULT_MDNS_NAME
#endif

#if defined(WLED_AP_PASS) && !defined(WLED_AP_SSID)
  #error WLED_AP_PASS is defined but WLED_AP_SSID is still the default. \
         Please change WLED_AP_SSID to something unique.
#endif

#ifndef WLED_AP_SSID
  #define WLED_AP_SSID DEFAULT_AP_SSID
#endif

#ifndef WLED_AP_PASS
  #define WLED_AP_PASS DEFAULT_AP_PASS
#endif

#ifndef SPIFFS_EDITOR_AIRCOOOKIE
  #error You are not using the Aircoookie fork of the ESPAsyncWebserver library.\
  Using upstream puts your WiFi password at risk of being served by the filesystem.\
  Comment out this error message to build regardless.
#endif

//Filesystem to use for preset and config files. SPIFFS or LittleFS on ESP8266, SPIFFS only on ESP32 (now using LITTLEFS port by lorol)
#ifdef ESP8266
  #define WLED_FS LittleFS
#else
  #if LOROL_LITTLEFS
    #define WLED_FS LITTLEFS
  #else
    #define WLED_FS LittleFS
  #endif
#endif

// GLOBAL VARIABLES
// both declared and defined in header (solution from http://www.keil.com/support/docs/1868.htm)
//
//e.g. byte test = 2 becomes WLED_GLOBAL byte test _INIT(2);
//     int arr[]{0,1,2} becomes WLED_GLOBAL int arr[] _INIT_N(({0,1,2}));

#ifndef WLED_DEFINE_GLOBAL_VARS
  #define WLED_GLOBAL extern
  #define _INIT(x)
  #define _INIT_N(x)
  #define _INIT_PROGMEM(x)
#else
  #define WLED_GLOBAL
  #define _INIT(x) = x
  //needed to ignore commas in array definitions
  #define UNPACK( ... ) __VA_ARGS__
  #define _INIT_N(x) UNPACK x
  #define _INIT_PROGMEM(x) PROGMEM = x
#endif

#define STRINGIFY(X) #X
#define TOSTRING(X) STRINGIFY(X)

#if defined(WLED_SHARED_I2C)
// The board's I2C bus.
//
// Every I2C device on the board's SDA/SCL pins - the audio codec, the HDMI
// bridge, the touch controller - sits behind one pair of pins, and the IDF's
// new I2C master driver allows only ONE controller per port and ONE owner per
// pin pair. Two buses on the same pins fight: the second one to be installed
// takes the GPIO routing away from the first one, and the first one's
// transactions then NACK forever (the line is driven by the other controller,
// so it never sees an ACK).
//
// So: one bus per pin pair, installed on demand, and everybody who needs
// those pins adds their devices to it. globalI2cBusEnsure() hands out that
// bus - it is the only way to get an I2C bus in this firmware.
WLED_GLOBAL i2c_master_bus_handle_t global_i2c_bus_handle _INIT(NULL); // the primary bus
WLED_GLOBAL int8_t global_i2c_sda _INIT(-1);                           // its pins
WLED_GLOBAL int8_t global_i2c_scl _INIT(-1);
WLED_GLOBAL i2c_port_t global_i2c_port _INIT(I2C_NUM_0);              // its controller

// Returns the board's bus on the given pins, installing it if it is not there
// yet. Returns NULL if it could not be installed (no free controller, or the
// pins are unusable). The bus is never deleted - it belongs to the board.
i2c_master_bus_handle_t globalI2cBusEnsure(int8_t sda, int8_t scl);

// The controller a bus of ours runs on (for logging and for the codec
// libraries, which want a port number next to the handle).
i2c_port_t globalI2cBusPort(i2c_master_bus_handle_t bus);
#endif // WLED_SHARED_I2C

#ifndef WLED_VERSION
  #define WLED_VERSION "dev"
#endif

// The route priorities.
//
// The HIGHER number wins. That is ESP-IDF's convention (esp_netif_types.h:
// "a higher value of route_prio indicates a higher priority"), and it is
// what esp_netif_update_default_netif does: the previous default keeps the
// route while its priority is HIGHER than the newcomer's, so the interface
// with the higher number takes the route.
//
// The Ethernet's is 200 while the cable is in, and the Wi-Fi's is 100 (the
// IDF's own number for the STA), so with both up the board's traffic goes
// by the ETHERNET - which is what WLED has always wanted, and what the
// code that picks the primary interface (Network.cpp) and the numbers on
// the info page both say.
//
// And 0 is "no route at all": it is the lowest number there is, so a board
// whose cable is out gives the route to the Wi-Fi instead of keeping it on
// an interface that is not there.
#define WLED_ROUTE_PRIO_ETH   200     // the cable is in
#define WLED_ROUTE_PRIO_NONE    0     // no route at all: the cable is out

#ifndef WLED_RELEASE_NAME
  #define WLED_RELEASE_NAME mdev_release
#endif

#if defined(ENABLE_VL53L8CX)
#include <vl53l8cx.h>
#endif

#ifdef CONFIG_SOC_PPA_SUPPORTED
#include "esp_heap_caps.h"
#include "driver/ppa.h"
#include "driver/jpeg_decode.h"
#include "ImageCacheManager.h"
#include "esp_lcd_panel_ops.h"
#include "driver/i2c_master.h"
WLED_GLOBAL ppa_client_handle_t ppa_blend_handle _INIT(NULL);
WLED_GLOBAL ppa_client_config_t ppa_blend_config _INIT_N(({ .oper_type = PPA_OPERATION_BLEND, .max_pending_trans_num = 1, .data_burst_length = PPA_DATA_BURST_LENGTH_128 }));
WLED_GLOBAL ppa_client_handle_t ppa_fill_handle _INIT(NULL);
WLED_GLOBAL ppa_client_config_t ppa_fill_config _INIT_N((({ .oper_type = PPA_OPERATION_FILL, .max_pending_trans_num = 1, .data_burst_length = PPA_DATA_BURST_LENGTH_128 })));
WLED_GLOBAL ppa_client_handle_t ppa_srm_handle _INIT(NULL);
WLED_GLOBAL ppa_client_handle_t preview_ppa_srm_handle _INIT(NULL);
WLED_GLOBAL ppa_client_config_t ppa_srm_config _INIT_N((({ .oper_type = PPA_OPERATION_SRM, .max_pending_trans_num = 1, .data_burst_length = PPA_DATA_BURST_LENGTH_128 })));
WLED_GLOBAL jpeg_decoder_handle_t jpgd_handle _INIT(NULL);
WLED_GLOBAL jpeg_decode_engine_cfg_t decode_eng_cfg _INIT_N((({ .timeout_ms = 40, })));
WLED_GLOBAL uint16_t touchscreen_x[1];
WLED_GLOBAL uint16_t touchscreen_y[1];
WLED_GLOBAL uint16_t touchscreen_strength[1];
WLED_GLOBAL uint8_t touchscreen_cnt _INIT(0);
WLED_GLOBAL bool touchpad_pressed _INIT(false);
WLED_GLOBAL bool update_screen _INIT(true);
WLED_GLOBAL bool update_screen_background _INIT(true);
// WLED_GLOBAL i2c_master_dev_handle_t audio_handle _INIT(NULL);
// WLED_GLOBAL i2c_master_dev_handle_t touch_handle _INIT(NULL);
// WLED_GLOBAL i2c_master_dev_handle_t panel_i2c_handle _INIT(NULL);
#endif

// The display: the HDMI bridge (an LT8912B), the MIPI-DSI panels behind it
// and the framebuffers the PPA writes into.
//
// This is the P4's path, and the pieces it needs - the DSI bus type and the
// H.264 decoder - come with the P4's display drivers.  The S31 has a PPA
// too, but no display path.
#if defined(CONFIG_IDF_TARGET_ESP32P4) && defined(CONFIG_SOC_PPA_SUPPORTED)
#include "esp_lcd_mipi_dsi.h"
// The H.264 decoder is the P4's HDMI path: it comes with the display
// drivers, and the S31 has neither.
#include "esp_h264_dec_sw.h"
WLED_GLOBAL esp_lcd_panel_handle_t    panel_handle     _INIT(NULL);
WLED_GLOBAL esp_lcd_panel_io_handle_t lt8912b_io_main  _INIT(NULL);  // kept alive for register-level diagnostics
WLED_GLOBAL esp_lcd_panel_io_handle_t lt8912b_io_cec   _INIT(NULL);
WLED_GLOBAL esp_lcd_panel_io_handle_t lt8912b_io_avi   _INIT(NULL);
WLED_GLOBAL esp_lcd_dsi_bus_handle_t  lt8912b_dsi_bus  _INIT(NULL);
WLED_GLOBAL int                       hdmi_current_mode _INIT(0);
// WLED_GLOBAL esp_lcd_touch_handle_t tp _INIT(NULL);       // no touch on HDMI board
// WLED_GLOBAL esp_lcd_panel_io_handle_t touch_io_handle _INIT(NULL);
WLED_GLOBAL uint8_t* display_framebuffer _INIT(NULL);       // back buffer — PPA writes here; flipped to front on each blit
WLED_GLOBAL uint8_t* display_front_framebuffer _INIT(NULL); // front buffer — DPI hardware is displaying this one
#endif

#if defined(USERMOD_PIONEER_PROLINK) || defined(USERMOD_PIONEER_PROLINK_V3)
WLED_GLOBAL int   prolink_presetOffset  _INIT(0);
WLED_GLOBAL bool  prolink_presetMover   _INIT(false);
#endif

WLED_GLOBAL bool ES7210_present _INIT(false); // we'll check for this during boot I2C scan.
WLED_GLOBAL bool busNetworkDummyMode _INIT(false); // Skip network transmit; keep pixel buffer for HDMI blit

// Global Variable definitions
WLED_GLOBAL char versionString[] _INIT(TOSTRING(WLED_VERSION));
WLED_GLOBAL char releaseString[] _INIT_PROGMEM(TOSTRING(WLED_RELEASE_NAME)); //WLEDMM: to show on update page // somehow this will not work if using "const char releaseString[]
#define WLED_CODENAME "Hoshi"

WLED_GLOBAL SemaphoreHandle_t busMutex _INIT(xSemaphoreCreateMutex());

// AP and OTA default passwords (for maximum security change them!)
WLED_GLOBAL char apPass[65]  _INIT(WLED_AP_PASS);
WLED_GLOBAL char otaPass[33] _INIT(DEFAULT_OTA_PASS);

// Hardware and pin config
#ifndef BTNPIN
WLED_GLOBAL int8_t btnPin[WLED_MAX_BUTTONS] _INIT({0});
#else
WLED_GLOBAL int8_t btnPin[WLED_MAX_BUTTONS] _INIT({BTNPIN});
#endif
#ifndef RLYPIN
WLED_GLOBAL int8_t rlyPin _INIT(-1);
#else
WLED_GLOBAL int8_t rlyPin _INIT(RLYPIN);
#endif
//Relay mode (1 = active high, 0 = active low, flipped in cfg.json)
#ifndef RLYMDE
WLED_GLOBAL bool rlyMde _INIT(true);
#else
WLED_GLOBAL bool rlyMde _INIT(RLYMDE);
#endif
#ifndef IRPIN
WLED_GLOBAL int8_t irPin _INIT(-1);
#else
WLED_GLOBAL int8_t irPin _INIT(IRPIN);
#endif

#if defined(CONFIG_IDF_TARGET_ESP32S3) || defined(CONFIG_IDF_TARGET_ESP32C3) ||  defined(CONFIG_IDF_TARGET_ESP32C6) ||  defined(CONFIG_IDF_TARGET_ESP32P4) ||defined(CONFIG_IDF_TARGET_ESP32S2) || defined(CONFIG_IDF_TARGET_ESP32S31) || (defined(RX) && defined(TX))
  // use RX/TX as set by the framework - these boards do _not_ have RX=3 and TX=1
  constexpr uint8_t hardwareRX = RX;
  constexpr uint8_t hardwareTX = TX;
#else
  // use defaults for RX/TX
  constexpr uint8_t hardwareRX = 3;
  constexpr uint8_t hardwareTX = 1;
#endif

//WLED_GLOBAL byte presetToApply _INIT(0);

WLED_GLOBAL char ntpServerName[33] _INIT("0.wled.pool.ntp.org");   // NTP server to use

// WiFi CONFIG (all these can be changed via web UI, no need to set them here)
WLED_GLOBAL char clientSSID[33] _INIT(CLIENT_SSID);
WLED_GLOBAL char clientPass[65] _INIT(CLIENT_PASS);
WLED_GLOBAL char cmDNS[33] _INIT(MDNS_NAME);                       // mDNS address (*.local, replaced by wledXXXXXX if default is used)
WLED_GLOBAL char apSSID[33] _INIT("");                             // AP off by default (unless setup)
WLED_GLOBAL byte apChannel _INIT(1);                               // 2.4GHz WiFi AP channel (1-13)
WLED_GLOBAL byte apHide    _INIT(0);                               // hidden AP SSID
WLED_GLOBAL byte apBehavior _INIT(AP_BEHAVIOR_BOOT_NO_CONN);       // access point opens when no connection after boot by default
WLED_GLOBAL IPAddress staticIP      _INIT_N(((  0,   0,  0,  0))); // static IP of ESP
WLED_GLOBAL IPAddress staticGateway _INIT_N(((  0,   0,  0,  0))); // gateway (router) IP
WLED_GLOBAL IPAddress staticSubnet  _INIT_N(((255, 255, 255, 0))); // most common subnet in home networks
#if defined(ARDUINO_ARCH_ESP32) && !defined(ARDUINO_ESP32_PICO) && !defined(WLEDMM_WIFI_POWERON_HACK)
WLED_GLOBAL bool noWifiSleep _INIT(true);                          // disabling modem sleep modes will increase heat output and power usage, but may help with connection issues
#else
WLED_GLOBAL bool noWifiSleep _INIT(false);
#endif
WLED_GLOBAL bool force802_3g _INIT(false);
WLED_GLOBAL bool hosted_needs_update _INIT(false);
WLED_GLOBAL esp_netif_t* sta_netif _INIT(NULL);
WLED_GLOBAL esp_netif_t* ap_netif _INIT(NULL);
WLED_GLOBAL esp_netif_t* eth_netif _INIT(NULL);
WLED_GLOBAL unsigned long staDisconnectTime _INIT(0);
WLED_GLOBAL EventGroupHandle_t s_wifi_event_group;
#define WIFI_CONNECTED_BIT BIT0
#define WIFI_FAIL_BIT      BIT1
WLED_GLOBAL int s_retry_num _INIT(0);

#ifdef WLED_USE_ETHERNET
  #ifdef WLED_ETH_DEFAULT                                          // default ethernet board type if specified
    WLED_GLOBAL int ethernetType _INIT(WLED_ETH_DEFAULT);          // ethernet board type
  #else
    WLED_GLOBAL int ethernetType _INIT(WLED_ETH_NONE);             // use none for ethernet board type if default not defined
    WLED_GLOBAL bool ethernetOnly _INIT(false);             // use none for ethernet board type if default not defined
  #endif
#endif
WLED_GLOBAL esp_eth_handle_t eth_handle;
WLED_GLOBAL bool eth_is_connected _INIT(false);
WLED_GLOBAL bool eth_link_up _INIT(false);  // Physical link status (Layer 2)
WLED_GLOBAL bool wifi_is_connected _INIT(false);
WLED_GLOBAL tcpip_adapter_if_t send_interface;
WLED_GLOBAL netif* sender_netif _INIT(NULL);

// LED CONFIG
WLED_GLOBAL bool turnOnAtBoot _INIT(true);                // turn on LEDs at power-up
WLED_GLOBAL byte bootPreset   _INIT(0);                   // save preset to load after power-up

//if true, a segment per bus will be created on boot and LED settings save
//if false, only one segment spanning the total LEDs is created,
//but not on LED settings save if there is more than one segment currently
WLED_GLOBAL bool bakeMap         _INIT(false); // global to trigger baking (saving) our panel-based LED map.
WLED_GLOBAL bool autoSegments    _INIT(false);
WLED_GLOBAL bool correctWB       _INIT(false); // CCT color correction of RGB color
WLED_GLOBAL bool cctFromRgb      _INIT(false); // CCT is calculated from RGB instead of using seg.cct
WLED_GLOBAL bool gammaCorrectCol _INIT(true ); // use gamma correction on colors // WLEDMM that's what you would think, but the code tells a different story.
WLED_GLOBAL bool gammaCorrectPreview _INIT(true); // WLEDMM: revert gamma correction for LiveLeds (screens have their own gamma correction)
WLED_GLOBAL bool gammaCorrectBri _INIT(false); // use gamma correction on brightness
WLED_GLOBAL float gammaCorrectVal _INIT(2.8f); // gamma correction value

WLED_GLOBAL byte col[]    _INIT_N(({ 255, 160, 0, 0 }));  // current RGB(W) primary color. col[] should be updated if you want to change the color.
WLED_GLOBAL byte colSec[] _INIT_N(({ 0, 0, 0, 0 }));      // current RGB(W) secondary color
#if defined(ABL_MILLIAMPS_DEFAULT) && ABL_MILLIAMPS_DEFAULT < 600
WLED_GLOBAL byte briS     _INIT(64);                      // WLEDMM reduce default brightness for low-power devices
#else
WLED_GLOBAL byte briS     _INIT(128);                     // default brightness
#endif

WLED_GLOBAL byte nightlightTargetBri _INIT(0);      // brightness after nightlight is over
WLED_GLOBAL byte nightlightDelayMins _INIT(60);
WLED_GLOBAL byte nightlightMode      _INIT(NL_MODE_FADE); // See const.h for available modes. Was nightlightFade
WLED_GLOBAL bool fadeTransition      _INIT(true);   // enable crossfading color transition // WLEDMM only do color x-fade -- effect x-fade has bugs that will be solved in upstream beta4
WLED_GLOBAL uint16_t transitionDelay _INIT(750);    // default crossfade duration in ms

WLED_GLOBAL uint_fast16_t briMultiplier _INIT(100);          // % of brightness to set (to limit power, if you set it to 50 and set bri to 255, actual brightness will be 127)

// WLED-MM/TroyHacks: the dB display trim for the AudioReactive bars.
// Live-adjustable over serial with 'd' (down, bars shrink) and 'D' (up, bars
// grow). It is RUNTIME-ONLY: it starts at 0 dB on every boot and is not
// saved.
//
// It is a TRIM, in dB, applied to the band levels after the auto-range has
// normalised them: 0 means "as the auto-range left it". It used to be a linear
// gain coefficient (1/0 dB magnitude), which could only ever be turned in one
// useful direction and read as a negative number; a dB offset is the same
// adjustment in the units the display is actually built in, and both ends of
// its travel are usable.
WLED_GLOBAL float TROYHACKS_DBREF _INIT(0.0f);
// The value the board BOOTS with - which, the trim not being a saved setting,
// is always 0 dB.
//
// The serial 'd'/'D' adjustment is runtime-only: it changes the live global
// and is not written back to the configuration, so it does not survive a
// reboot. This copy remembers where the display started, so the serial 'A'
// command can put it back to exactly the state it booted in - the auto-range
// in sole control, with no manual adjustment on top of it.
WLED_GLOBAL float TROYHACKS_DBREF_BOOT _INIT(0.0f);
// The window's SPAN - how many dB the bar covers below the reference - IS a
// setting: "frequency.rtaRange" in the saved config, adjustable live with
// 's'/'S'. Its default is AR_WINDOW_DBSPAN in the AudioReactive usermod, and
// the 16 bars and the 31 RTA bars share it: one window, one span.
//
// The old "dBspan" key was a per-install number, and that is how the 16 bars
// ended up in a 24 dB window against a spectrum that spans 25 to 46 dB - six
// to ten of the sixteen bars on the floor at all times. The window has to be
// wide enough to hold the material's own dynamic range, which is what an
// analyser's is.
// WLED-MM/TroyHacks: the AudioReactive usermod's serial entry points.
// Implemented in the AudioReactive usermod; declared here because
// wled_serial.cpp has no visibility into usermods/audioreactive/.
//
//   't' - run the input chain's self-test (synthetic signals only)
//   'g' - plot the 31-band RTA view
//   'A' - reset the display's auto-ranges to their on-boot state
//
// The RTA window's own commands ('b'/'B' floor, 'u'/'U' top, 's'/'S' the
// auto window's span, 'o'/'O' the reference offset, 'n'/'p' the band to
// trim, 'y'/'Y' that band's trim, 'k'/'K' the filter bank's detector time
// constant) are handled inside the usermod, by audioReactiveRtaCommand().
//
// Two more belong to the AudioReactive bars but are handled in
// wled_serial.cpp itself, next to the other WLED-MM keys: 'd'/'D' walk the
// dB display trim, and 'G' plots the sixteen display bands.
//
// The display bank's A/B switch ('w'/'W') is gone with the bank: the sixteen
// display bands are sixteen of the thirty-one RTA bands, so there is no
// second measurement to choose between.
//
// The chain A/B switches that used to live here ('b' DC blocker, 'w' input
// LPF, 'e' print the chain model) are gone: the chain is fixed and
// calibrated, and a runtime switch would leave the calibration describing a
// filter that is no longer in the signal path.
#ifdef USERMOD_AUDIOREACTIVE
void audioReactiveSelfTest();
void audioReactiveRtaPlot();
void audioReactiveResetAutoRange();
void audioReactiveRtaCommand(char c);
void audioReactiveTempoCommand(char c);
// The tempo's verbs, for the other usermods: take the estimate, shift the
// bar's numbering a beat, and hint that the rate is wrong.
void audioReactiveTempoEstimate(bool withBpm, bool withGrid);
void audioReactiveTempoShift(int8_t dir);
void audioReactiveTempoHint(int8_t dir, float minBpm);
#endif

// User Interface CONFIG
#ifndef SERVERNAME
WLED_GLOBAL char serverDescription[33] _INIT("WLED");  // Name of module - use default
#else
WLED_GLOBAL char serverDescription[33] _INIT(SERVERNAME);  // use predefined name
#endif
WLED_GLOBAL bool syncToggleReceive     _INIT(false);   // UIs which only have a single button for sync should toggle send+receive if this is true, only send otherwise
WLED_GLOBAL bool simplifiedUI          _INIT(false);   // enable simplified UI
WLED_GLOBAL byte cacheInvalidate       _INIT(0);       // used to invalidate browser cache when switching from regular to simplified UI

// Sync CONFIG
WLED_GLOBAL NodesMap Nodes;
WLED_GLOBAL bool nodeListEnabled _INIT(true);
WLED_GLOBAL bool nodeBroadcastEnabled _INIT(true);

WLED_GLOBAL byte buttonType[WLED_MAX_BUTTONS]  _INIT({BTN_TYPE_PUSH});
#if defined(IRTYPE) && defined(IRPIN)
WLED_GLOBAL byte irEnabled      _INIT(IRTYPE); // Infrared receiver
#else
WLED_GLOBAL byte irEnabled      _INIT(0);     // Infrared receiver disabled
#endif
WLED_GLOBAL bool irApplyToAllSelected _INIT(true); //apply IR to all selected segments

WLED_GLOBAL uint16_t udpPort    _INIT(21324); // WLED notifier default port
WLED_GLOBAL uint16_t udpPort2   _INIT(65506); // WLED notifier supplemental port
WLED_GLOBAL uint16_t udpRgbPort _INIT(19446); // Hyperion port

WLED_GLOBAL uint8_t syncGroups    _INIT(0x01);                    // sync groups this instance syncs (bit mapped)
WLED_GLOBAL uint8_t receiveGroups _INIT(0x01);                    // sync receive groups this instance belongs to (bit mapped)
WLED_GLOBAL bool receiveNotificationBrightness _INIT(true);       // apply brightness from incoming notifications
WLED_GLOBAL bool receiveNotificationColor      _INIT(true);       // apply color
WLED_GLOBAL bool receiveNotificationEffects    _INIT(true);       // apply effects setup
WLED_GLOBAL bool receiveSegmentOptions         _INIT(false);      // apply segment options
WLED_GLOBAL bool receiveSegmentBounds          _INIT(false);      // apply segment bounds (start, stop, offset)
WLED_GLOBAL bool notifyDirect _INIT(false);                       // send notification if change via UI or HTTP API
WLED_GLOBAL bool notifyButton _INIT(false);                       // send if updated by button or infrared remote
WLED_GLOBAL bool notifyAlexa  _INIT(false);                       // send notification if updated via Alexa
WLED_GLOBAL bool notifyMacro  _INIT(false);                       // send notification for macro
WLED_GLOBAL bool notifyHue    _INIT(true);                        // send notification if Hue light changes
WLED_GLOBAL uint8_t udpNumRetries _INIT(0);                       // Number of times a UDP sync message is retransmitted. Increase to increase reliability

WLED_GLOBAL bool alexaEnabled _INIT(false);                       // enable device discovery by Amazon Echo
WLED_GLOBAL char alexaInvocationName[33] _INIT("Light");          // speech control name of device. Choose something voice-to-text can understand
WLED_GLOBAL byte alexaNumPresets _INIT(0);                        // number of presets to expose to Alexa, starting from preset 1, up to 9

WLED_GLOBAL uint16_t realtimeTimeoutMs _INIT(2500);               // ms timeout of realtime mode before returning to normal mode
WLED_GLOBAL int arlsOffset _INIT(0);                              // realtime LED offset
WLED_GLOBAL bool receiveDirect _INIT(true);                       // receive UDP realtime
WLED_GLOBAL bool arlsDisableGammaCorrection _INIT(true);          // activate if gamma correction is handled by the source
WLED_GLOBAL bool arlsForceMaxBri _INIT(false);                    // enable to force max brightness if source has very dark colors that would be black

#ifdef WLED_ENABLE_DMX
 #ifdef ESP8266
  WLED_GLOBAL DMXESPSerial dmx;
 #else //ESP32
  WLED_GLOBAL SparkFunDMX dmx;
 #endif
WLED_GLOBAL uint16_t e131ProxyUniverse _INIT(0);                  // output this E1.31 (sACN) / ArtNet universe via MAX485 (0 = disabled)
#endif
#ifdef WLED_ENABLE_DMX_INPUT
  WLED_GLOBAL int dmxInputTransmitPin _INIT(0);
  WLED_GLOBAL int dmxInputReceivePin _INIT(0);
  WLED_GLOBAL int dmxInputEnablePin _INIT(0);
  WLED_GLOBAL int dmxInputPort _INIT(2);
  WLED_GLOBAL DMXInput dmxInput;
#endif

WLED_GLOBAL TaskHandle_t wled_main_task _INIT(NULL);
WLED_GLOBAL uint16_t e131Universe _INIT(1);                       // settings for E1.31 (sACN) protocol (only DMX_MODE_MULTIPLE_* can span over consecutive universes)
WLED_GLOBAL uint16_t e131Port _INIT(5568);                        // DMX in port. E1.31 default is 5568, Art-Net is 6454
WLED_GLOBAL byte e131Priority _INIT(0);                           // E1.31 port priority (if != 0 priority handling is active)
WLED_GLOBAL E131Priority highPriority _INIT(3);                   // E1.31 highest priority tracking, init = timeout in seconds
WLED_GLOBAL byte DMXMode _INIT(DMX_MODE_MULTIPLE_RGB);            // DMX mode (s.a.)
WLED_GLOBAL uint16_t DMXAddress _INIT(1);                         // DMX start address of fixture, a.k.a. first Channel [for E1.31 (sACN) protocol]
WLED_GLOBAL uint16_t DMXSegmentSpacing _INIT(0);                  // Number of void/unused channels between each segments DMX channels
//WLED_GLOBAL byte e131LastSequenceNumber[E131_MAX_UNIVERSE_COUNT]; // to detect packet loss // WLEDMM move into e131.cpp - array is not used anywhere else
WLED_GLOBAL bool e131Multicast _INIT(false);                      // multicast or unicast
WLED_GLOBAL bool e131SkipOutOfSequence _INIT(false);              // freeze instead of flickering
WLED_GLOBAL uint16_t pollReplyCount _INIT(0);                     // count number of replies for ArtPoll node report
WLED_GLOBAL ArtNetReceiver artnet;
WLED_GLOBAL BusManager artnetbusManager;
// mqtt
WLED_GLOBAL unsigned long lastMqttReconnectAttempt _INIT(0);  // used for other periodic tasks too

WLED_GLOBAL uint16_t serialBaud _INIT(1152); // serial baud rate, multiply by 100

#ifndef WLED_DISABLE_ESPNOW
WLED_GLOBAL bool enable_espnow_remote _INIT(false);
WLED_GLOBAL char linked_remote[13]   _INIT("");
WLED_GLOBAL char last_signal_src[13]   _INIT("");
#endif

// Time CONFIG
WLED_GLOBAL bool ntpEnabled _INIT(false);    // get internet time. Only required if you use clock overlays or time-activated macros
WLED_GLOBAL bool useAMPM _INIT(false);       // 12h/24h clock format
WLED_GLOBAL byte currentTimezone _INIT(0);   // Timezone ID. Refer to timezones array in wled10_ntp.ino
WLED_GLOBAL int utcOffsetSecs _INIT(0);      // Seconds to offset from UTC before timzone calculation

WLED_GLOBAL byte overlayCurrent _INIT(0);    // 0: no overlay 1: analog clock 2: was single-digit clock 3: was cronixie
WLED_GLOBAL byte overlayMin _INIT(0), overlayMax _INIT(DEFAULT_LED_COUNT - 1);   // boundaries of overlay mode

WLED_GLOBAL byte analogClock12pixel _INIT(0);               // The pixel in your strip where "midnight" would be
WLED_GLOBAL bool analogClockSecondsTrail _INIT(false);      // Display seconds as trail of LEDs instead of a single pixel
WLED_GLOBAL bool analogClock5MinuteMarks _INIT(false);      // Light pixels at every 5-minute position

WLED_GLOBAL bool countdownMode _INIT(false);                         // Clock will count down towards date
WLED_GLOBAL byte countdownYear _INIT(20), countdownMonth _INIT(1);   // Countdown target date, year is last two digits
WLED_GLOBAL byte countdownDay  _INIT(1) , countdownHour  _INIT(0);
WLED_GLOBAL byte countdownMin  _INIT(0) , countdownSec   _INIT(0);

WLED_GLOBAL byte macroNl   _INIT(0);        // after nightlight delay over
WLED_GLOBAL byte macroCountdown _INIT(0);
WLED_GLOBAL byte macroAlexaOn _INIT(0), macroAlexaOff _INIT(0);
// The button macros.
//
// A macro is normally a preset number, so a byte was enough - but a macro
// at or above WLED_BTN_ACTION_BASE (300) is an ACTION, and 300 does not
// fit in a byte.  The value was truncated on the way in, so an action was
// read as a preset (304 became 48) and the action never happened.
//
// runButtonMacro() has taken a uint16_t all along; these are what it is
// given, so they are 16 bits wide.
WLED_GLOBAL uint16_t macroButton[WLED_MAX_BUTTONS]        _INIT({0});
WLED_GLOBAL uint16_t macroLongPress[WLED_MAX_BUTTONS]     _INIT({0});
WLED_GLOBAL uint16_t macroDoublePress[WLED_MAX_BUTTONS]   _INIT({0});

// Security CONFIG
WLED_GLOBAL bool otaLock     _INIT(false);  // prevents OTA firmware updates without password. ALWAYS enable if system exposed to any public networks
WLED_GLOBAL bool wifiLock    _INIT(false);  // prevents access to WiFi settings when OTA lock is enabled
#ifdef ARDUINO_ARCH_ESP32
// WLEDMM disabled as default - arduinoOTA is a relic, only useful when using ArduinoIDE
WLED_GLOBAL bool aOtaEnabled _INIT(false);   // ArduinoOTA allows easy updates directly from the IDE. Careful, it does not auto-disable when OTA lock is on
#else
WLED_GLOBAL bool aOtaEnabled _INIT(false);   // WLEDMM: start with OTA disabled, as it seems to be unstable on 8266
#endif
WLED_GLOBAL char settingsPIN[5] _INIT("");  // PIN for settings pages
WLED_GLOBAL bool correctPIN     _INIT(true);
WLED_GLOBAL unsigned long lastEditTime _INIT(0);

WLED_GLOBAL uint16_t userVar0 _INIT(0), userVar1 _INIT(0); //available for use in usermod

#ifdef WLED_ENABLE_DMX
  // dmx CONFIG
  WLED_GLOBAL byte DMXChannels _INIT(7);        // number of channels per fixture
  WLED_GLOBAL byte DMXFixtureMap[15] _INIT_N(({ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }));
  // assigns the different channels to different functions. See wled21_dmx.ino for more information.
  WLED_GLOBAL uint16_t DMXGap _INIT(10);          // gap between the fixtures. makes addressing easier because you don't have to memorize odd numbers when climbing up onto a rig.
  WLED_GLOBAL uint16_t DMXStart _INIT(10);        // start address of the first fixture
  WLED_GLOBAL uint16_t DMXStartLED _INIT(0);      // LED from which DMX fixtures start
#endif

// internal global variable declarations
// wifi
WLED_GLOBAL bool apActive _INIT(false);
WLED_GLOBAL bool forceReconnect _INIT(false);
WLED_GLOBAL unsigned long lastReconnectAttempt _INIT(0);
WLED_GLOBAL bool interfacesInited _INIT(false);
WLED_GLOBAL bool wasConnected _INIT(false);

// color
WLED_GLOBAL byte lastRandomIndex _INIT(0);        // used to save last random color so the new one is not the same

// transitions
WLED_GLOBAL bool          transitionActive        _INIT(false);
WLED_GLOBAL uint16_t      transitionDelayDefault  _INIT(transitionDelay); // default transition time (stored in cfg.json)
WLED_GLOBAL uint16_t      transitionDelayTemp     _INIT(transitionDelay); // actual transition duration (overrides transitionDelay in certain cases)
WLED_GLOBAL unsigned long transitionStartTime;
WLED_GLOBAL float         tperLast                _INIT(0.0f);            // crossfade transition progress, 0.0f - 1.0f
WLED_GLOBAL bool          jsonTransitionOnce      _INIT(false);           // flag to override transitionDelay (playlist, JSON API: "live" & "seg":{"i"} & "tt")
WLED_GLOBAL uint8_t       randomPaletteChangeTime _INIT(5);               // amount of time [s] between random palette changes (min: 1s, max: 255s)

// nightlight
WLED_GLOBAL bool nightlightActive _INIT(false);
WLED_GLOBAL bool nightlightActiveOld _INIT(false);
WLED_GLOBAL uint32_t nightlightDelayMs _INIT(10);
WLED_GLOBAL byte nightlightDelayMinsDefault _INIT(nightlightDelayMins);
WLED_GLOBAL unsigned long nightlightStartTime;
WLED_GLOBAL byte briNlT _INIT(0);                     // current nightlight brightness
WLED_GLOBAL byte colNlT[] _INIT_N(({ 0, 0, 0, 0 }));        // current nightlight color

// brightness
WLED_GLOBAL unsigned long lastOnTime _INIT(0);
WLED_GLOBAL bool offMode             _INIT(!turnOnAtBoot);
WLED_GLOBAL byte bri                 _INIT(briS);          // global brightness (set)
WLED_GLOBAL byte briOld              _INIT(0);             // global brightness while in transition loop (previous iteration)
WLED_GLOBAL byte briT                _INIT(0);             // global brightness during transition
WLED_GLOBAL byte briLast             _INIT(128);           // brightness before turned off. Used for toggle function
WLED_GLOBAL byte whiteLast           _INIT(128);           // white channel before turned off. Used for toggle function

// button
WLED_GLOBAL bool buttonPublishMqtt                            _INIT(false);
WLED_GLOBAL bool buttonPressedBefore[WLED_MAX_BUTTONS]        _INIT({false});
WLED_GLOBAL bool buttonLongPressed[WLED_MAX_BUTTONS]          _INIT({false});
WLED_GLOBAL unsigned long buttonPressedTime[WLED_MAX_BUTTONS] _INIT({0});
WLED_GLOBAL unsigned long buttonWaitTime[WLED_MAX_BUTTONS]    _INIT({0});
WLED_GLOBAL bool disablePullUp                                _INIT(false);
WLED_GLOBAL byte touchThreshold                               _INIT(TOUCH_THRESHOLD);

// notifications
WLED_GLOBAL bool notifyDirectDefault _INIT(notifyDirect);
WLED_GLOBAL bool receiveNotifications _INIT(true);
WLED_GLOBAL unsigned long notificationSentTime _INIT(0);
WLED_GLOBAL byte notificationSentCallMode _INIT(CALL_MODE_INIT);
WLED_GLOBAL uint8_t notificationCount _INIT(0);

// effects
WLED_GLOBAL byte effectCurrent _INIT(0);
WLED_GLOBAL byte effectSpeed _INIT(128);
WLED_GLOBAL byte effectIntensity _INIT(128);
WLED_GLOBAL byte effectPalette _INIT(0);
WLED_GLOBAL bool stateChanged _INIT(false);

// network
WLED_GLOBAL bool udpConnected _INIT(false), udp2Connected _INIT(false), udpRgbConnected _INIT(false);

// ui style
WLED_GLOBAL bool showWelcomePage _INIT(false);

// hue
WLED_GLOBAL byte hueError _INIT(HUE_ERROR_INACTIVE);
// WLED_GLOBAL uint16_t hueFailCount _INIT(0);
WLED_GLOBAL float hueXLast _INIT(0), hueYLast _INIT(0);
WLED_GLOBAL uint16_t hueHueLast _INIT(0), hueCtLast _INIT(0);
WLED_GLOBAL byte hueSatLast _INIT(0), hueBriLast _INIT(0);
WLED_GLOBAL unsigned long hueLastRequestSent _INIT(0);
WLED_GLOBAL bool hueAuthRequired _INIT(false);
WLED_GLOBAL bool hueReceived _INIT(false);
WLED_GLOBAL bool hueStoreAllowed _INIT(false), hueNewKey _INIT(false);

// countdown
WLED_GLOBAL unsigned long countdownTime _INIT(1514764800L);
WLED_GLOBAL bool countdownOverTriggered _INIT(true);

//timer
WLED_GLOBAL byte lastTimerMinute  _INIT(0);
WLED_GLOBAL byte timerHours[]     _INIT_N(({ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }));
WLED_GLOBAL int8_t timerMinutes[] _INIT_N(({ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }));
WLED_GLOBAL byte timerMacro[]     _INIT_N(({ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }));
//weekdays to activate on, bit pattern of arr elem: 0b11111111: sun,sat,fri,thu,wed,tue,mon,validity
WLED_GLOBAL byte timerWeekday[]   _INIT_N(({ 255, 255, 255, 255, 255, 255, 255, 255, 255, 255 }));
//upper 4 bits start, lower 4 bits end month (default 28: start month 1 and end month 12)
WLED_GLOBAL byte timerMonth[]     _INIT_N(({28,28,28,28,28,28,28,28}));
WLED_GLOBAL byte timerDay[]       _INIT_N(({1,1,1,1,1,1,1,1}));
WLED_GLOBAL byte timerDayEnd[]		_INIT_N(({31,31,31,31,31,31,31,31}));
WLED_GLOBAL bool doAdvancePlaylist _INIT(false);

//improv
WLED_GLOBAL byte improvActive _INIT(0); //0: no improv packet received, 1: improv active, 2: provisioning
WLED_GLOBAL byte improvError _INIT(0);

//playlists
WLED_GLOBAL int16_t currentPlaylist _INIT(-1);
//still used for "PL=~" HTTP API command
WLED_GLOBAL byte presetCycCurr _INIT(0);
WLED_GLOBAL byte presetCycMin _INIT(1);
WLED_GLOBAL byte presetCycMax _INIT(5);

// realtime
WLED_GLOBAL byte realtimeMode _INIT(REALTIME_MODE_INACTIVE);
WLED_GLOBAL byte realtimeOverride _INIT(REALTIME_OVERRIDE_NONE);
WLED_GLOBAL IPAddress realtimeIP _INIT_N(((0, 0, 0, 0)));
WLED_GLOBAL unsigned long realtimeTimeout _INIT(0);
WLED_GLOBAL uint8_t tpmPacketCount _INIT(0);
WLED_GLOBAL uint16_t tpmPayloadFrameSize _INIT(0);
WLED_GLOBAL bool useMainSegmentOnly _INIT(false);

WLED_GLOBAL unsigned long lastInterfaceUpdate _INIT(0);
WLED_GLOBAL byte interfaceUpdateCallMode _INIT(CALL_MODE_INIT);

// alexa udp
WLED_GLOBAL String escapedMac;

// dns server
WLED_GLOBAL DNSServer dnsServer;

// network time
#define NTP_NEVER 999000000L
WLED_GLOBAL bool ntpConnected _INIT(false);
WLED_GLOBAL time_t localTime _INIT(0);
WLED_GLOBAL unsigned long ntpLastSyncTime _INIT(NTP_NEVER);
WLED_GLOBAL unsigned long ntpPacketSentTime _INIT(NTP_NEVER);
WLED_GLOBAL IPAddress ntpServerIP;
WLED_GLOBAL uint16_t ntpLocalPort _INIT(2390);
WLED_GLOBAL uint16_t rolloverMillis _INIT(0);
WLED_GLOBAL float longitude _INIT(0.0);
WLED_GLOBAL float latitude _INIT(0.0);
WLED_GLOBAL time_t sunrise _INIT(0);
WLED_GLOBAL time_t sunset _INIT(0);
WLED_GLOBAL Toki toki _INIT(Toki());

WLED_GLOBAL uint8_t g_ap_client_count _INIT(0);
WLED_GLOBAL portMUX_TYPE g_ap_client_mux _INIT(portMUX_INITIALIZER_UNLOCKED);

// Temp buffer
WLED_GLOBAL char* obuf;
WLED_GLOBAL uint16_t olen _INIT(0);

// General filesystem
WLED_GLOBAL size_t fsBytesUsed _INIT(0);
WLED_GLOBAL size_t fsBytesTotal _INIT(0);
WLED_GLOBAL unsigned long presetsModifiedTime _INIT(0L);
WLED_GLOBAL JsonDocument* fileDoc;
WLED_GLOBAL bool doCloseFile _INIT(false);

#ifdef ARTNET_SKIP_FRAME
WLED_GLOBAL bool ArtNetSkipFrame _INIT(true);
WLED_GLOBAL bool RealtimeSkipFrame _INIT(true);
#else 
WLED_GLOBAL bool ArtNetSkipFrame _INIT(false);
WLED_GLOBAL bool RealtimeSkipFrame _INIT(false);
#endif

#ifndef ARTNET_PRIORITY
  #define ARTNET_PRIORITY 20
#else
  #if (ARTNET_PRIORITY > (configMAX_PRIORITIES - 2))
    #undef ARTNET_PRIORITY
    #define ARTNET_PRIORITY (configMAX_PRIORITIES - 2)
  #elif (ARTNET_PRIORITY < 1)
    #undef ARTNET_PRIORITY
    #define ARTNET_PRIORITY 1
  #endif
#endif

// presets
WLED_GLOBAL byte currentPreset _INIT(0);

WLED_GLOBAL byte errorFlag _INIT(0);

WLED_GLOBAL String messageHead, messageSub;
WLED_GLOBAL byte optionType;

WLED_GLOBAL bool doSerializeConfig _INIT(false);        // flag to initiate saving of config
WLED_GLOBAL bool doReboot          _INIT(false);        // flag to initiate reboot from async handlers
WLED_GLOBAL bool doPublishMqtt     _INIT(false);

// status led
#if defined(STATUSLED)
WLED_GLOBAL unsigned long ledStatusLastMillis _INIT(0);
WLED_GLOBAL uint8_t ledStatusType _INIT(0); // current status type - corresponds to number of blinks per second
WLED_GLOBAL bool ledStatusState _INIT(false); // the current LED state
#endif

// server library objects
WLED_GLOBAL AsyncWebServer server _INIT_N(((80)));
#ifdef WLED_ENABLE_WEBSOCKETS
WLED_GLOBAL AsyncWebSocket ws _INIT_N((("/ws")));

// The WEBSOCKET'S CLIENTS, and the lock that keeps them alive long
// enough to use.
//
// A client can be DELETED at any moment: it is deleted on the async task,
// when its TCP connection drops.  The delete happens INSIDE the library's
// removal of the client from its list - so the client is ALREADY GONE by
// the time our own disconnect handler runs, and a lock in that handler
// cannot help.
//
// MEASURED (2026-11-25): a load access fault in
// AsyncWebSocketClient::queueLength(), called from wsSendTempo().
//
// So every fetch-and-use of a websocket client has to be done under the
// SAME lock the library takes when it changes its list.  The library's
// lock is the patched one (see pio-scripts/patch_asyncws_client_lock.py):
// the application's own lock and the library's removal have to be the
// same lock, or the client can still be deleted between the fetch and
// the use.
//
// Without the patch - an unpatched library - the application's own mutex
// is used instead.  It keeps the application consistent with itself, but
// it cannot stop the library's delete: the crash is still possible.
#ifdef WLED_ASYNCWS_CLIENT_LOCK
class WsClientGuard {
  public:
    WsClientGuard()  { ws.lockClients(); }
    ~WsClientGuard() { ws.unlockClients(); }
};
#else
WLED_GLOBAL SemaphoreHandle_t wsClientMutex _INIT(xSemaphoreCreateMutex());

// The lock, taken for a scope - so an early return cannot leave it held.
class WsClientGuard {
  public:
    WsClientGuard()  { if (wsClientMutex) xSemaphoreTake(wsClientMutex, portMAX_DELAY); }
    ~WsClientGuard() { if (wsClientMutex) xSemaphoreGive(wsClientMutex); }
};
#endif
#endif
WLED_GLOBAL AsyncClient     *hueClient _INIT(NULL);
WLED_GLOBAL AsyncWebHandler *editHandler _INIT(nullptr);
#if defined(SOC_SDMMC_HOST_SUPPORTED)
WLED_GLOBAL AsyncWebHandler *sdEditHandler _INIT(nullptr);
#endif

// udp interface objects
WLED_GLOBAL WiFiUDP notifierUdp, rgbUdp, notifier2Udp;
WLED_GLOBAL WiFiUDP ntpUdp;
WLED_GLOBAL ESPAsyncE131 e131 _INIT_N(((handleE131Packet)));
WLED_GLOBAL ESPAsyncE131 ddp  _INIT_N(((handleE131Packet)));
WLED_GLOBAL bool e131NewData _INIT(false);
WLED_GLOBAL bool newArtNetData _INIT(false);
WLED_GLOBAL bool artnet_listening _INIT(false);
WLED_GLOBAL bool ddp_listening _INIT(false);
WLED_GLOBAL bool e131_listening _INIT(false);

// led fx library object
WLED_GLOBAL BusManager busses _INIT(BusManager());
WLED_GLOBAL WS2812FX strip _INIT(WS2812FX());
WLED_GLOBAL BusConfig* busConfigs[WLED_MAX_BUSSES+WLED_MIN_VIRTUAL_BUSSES] _INIT({nullptr}); //temporary, to remember values from network callback until after
// WLEDMM a few "poor man's" mutual exclusion (mutex) flags, because there are not mutex objects on 8266.
WLED_GLOBAL volatile bool doInitBusses _INIT(false);        // WLEDMM "volatile" added - needed as we want to sync parallel tasks
WLED_GLOBAL volatile bool loadLedmap _INIT(false);          // WLEDMM use as bool and use loadedLedmap for Nr
WLED_GLOBAL volatile uint8_t loadedLedmap _INIT(0);         // WLEDMM default 0
WLED_GLOBAL volatile uint8_t onload_loadedLedmap _INIT(0);         // WLEDMM default 0
WLED_GLOBAL volatile bool onload_map_loaded _INIT(false);         // WLEDMM default 0
WLED_GLOBAL volatile bool loadedLedmap_lock _INIT(false);         // WLEDMM default 0
WLED_GLOBAL volatile bool suspendStripService _INIT(false); // WLEDMM temporarily prevent running strip.service, when strip or segments are "under update" and inconsistent
WLED_GLOBAL volatile bool OTAisRunning _INIT(false);        // WLEDMM temporarily stop led updates during OTA
#ifndef ESP8266
WLED_GLOBAL char *ledmapNames[WLED_MAX_LEDMAPS-1] _INIT_N(({nullptr}));
WLED_GLOBAL char loadedLedmapName[33] _INIT_N(({ 0 }));
#endif
WLED_GLOBAL uint32_t ledmapMaxSize _INIT(0); //WLEDMM TroyHacks
#if WLED_MAX_LEDMAPS>16
WLED_GLOBAL uint32_t ledMaps _INIT(0); // bitfield representation of available ledmaps
#else
WLED_GLOBAL uint16_t ledMaps _INIT(0); // bitfield representation of available ledmaps
#endif

#if defined(ENABLE_VL53L8CX)
#define TOF_INT_PIN 5
#define LPN_PIN 23
WLED_GLOBAL VL53L8CX sensor_vl53l8cx_top _INIT_N(((&Wire, LPN_PIN)));
WLED_GLOBAL uint8_t vl53l8cx_res _INIT(VL53L8CX_RESOLUTION_8X8);
WLED_GLOBAL uint8_t vl53l8cx_NewDataReady _INIT(0);
WLED_GLOBAL VL53L8CX_ResultsData vl53l8cx_Results;
WLED_GLOBAL bool vl53l8cx_data_available _INIT(false);
WLED_GLOBAL SemaphoreHandle_t vl53l8cxMutex;
#endif

// Usermod manager
WLED_GLOBAL UsermodManager usermods _INIT(UsermodManager());

// global I2C SDA pin (used for usermods)
#ifndef HW_PIN_SDA //WLEDMM not I2CSDAPIN
WLED_GLOBAL int8_t i2c_sda  _INIT(-1);
#else
WLED_GLOBAL int8_t i2c_sda  _INIT(HW_PIN_SDA);
#endif
// global I2C SCL pin (used for usermods)
#ifndef HW_PIN_SCL //WLEDMM not I2CSCLPIN
WLED_GLOBAL int8_t i2c_scl  _INIT(-1);
#else
WLED_GLOBAL int8_t i2c_scl  _INIT(HW_PIN_SCL);
#endif

// global SPI DATA/MOSI pin (used for usermods)
#ifndef HW_PIN_MOSISPI // WLEDMM not SPIMOSIPIN
WLED_GLOBAL int8_t spi_mosi  _INIT(-1);
#else
WLED_GLOBAL int8_t spi_mosi  _INIT(HW_PIN_MOSISPI);
#endif
// global SPI DATA/MISO pin (used for usermods)
#ifndef HW_PIN_MISOSPI //WLEDMM not SPIMISOPIN
WLED_GLOBAL int8_t spi_miso  _INIT(-1);
#else
WLED_GLOBAL int8_t spi_miso  _INIT(HW_PIN_MISOSPI);
#endif
// global SPI CLOCK/SCLK pin (used for usermods)
#ifndef HW_PIN_CLOCKSPI //WLEDMM not SPISCLKPIN
WLED_GLOBAL int8_t spi_sclk  _INIT(-1);
#else
WLED_GLOBAL int8_t spi_sclk  _INIT(HW_PIN_CLOCKSPI);
#endif

// global ArduinoJson buffer
#if defined(ALL_JSON_TO_PSRAM) && (defined(WLED_USE_PSRAM_JSON) || defined(WLED_USE_PSRAM))
// WLEDMM experimental : always use dynamic JSON
  #ifndef WLED_DEFINE_GLOBAL_VARS
  WLED_GLOBAL PSRAMDynamicJsonDocument doc;
  #else
  #if defined(CONFIG_IDF_TARGET_ESP32) || defined(CONFIG_IDF_TARGET_ESP32S2) || !defined(BOARD_HAS_PSRAM)
    WLED_GLOBAL PSRAMDynamicJsonDocument doc(JSON_BUFFER_SIZE);       // S2 has very small RAM - lets not push our luck too far
  #else
    WLED_GLOBAL PSRAMDynamicJsonDocument doc(JSON_BUFFER_SIZE * 2 );  // initially "doc" is allocated in RAM, and later pushed into PSRAM when the drivers is ready
  #endif
  //#warning trying to always use dynamic JSON in PSRAM
  #endif
#else
WLED_GLOBAL StaticJsonDocument<JSON_BUFFER_SIZE> doc;
#endif // WLEDMM end
WLED_GLOBAL volatile uint8_t jsonBufferLock _INIT(0);

// enable additional debug output
//WLEDMM: switch between netdebug and serial
// cannot do this on -S2, due to buggy USBCDC serial driver: canUseSerial
#if defined(WLED_DEBUG_HOST)
  #include "net_debug.h"
  // On the host side, use netcat to receive the log statements: nc -l 7868 -u
  // use -D WLED_DEBUG_HOST='"192.168.xxx.xxx"' or FQDN within quotes
  WLED_GLOBAL bool netDebugEnabled _INIT(false);
  WLED_GLOBAL int netDebugPrintPort _INIT(0);
  WLED_GLOBAL IPAddress netDebugPrintIP _INIT_N(((0, 0, 0, 0))); // IP address of the bridge
  #define DEBUGOUT(x) (netDebugEnabled || !canUseSerial())?NetDebug.print(x):Serial.print(x)
  #define DEBUGOUTLN(x) (netDebugEnabled || !canUseSerial())?NetDebug.println(x):Serial.println(x)
  #define DEBUGOUTF(x...) (netDebugEnabled || !canUseSerial())?NetDebug.printf(x):Serial.printf(x)
  #define DEBUGOUTFP(x...) (netDebugEnabled || !canUseSerial())?NetDebug.printf_P(x):Serial.printf_P(x)
  #define DEBUGOUTFlush() (netDebugEnabled || !canUseSerial())?NetDebug.flush():Serial.flush()
#else
  #define DEBUGOUT(x) {if (canUseSerial()) Serial.print(x);}
  #define DEBUGOUTLN(x) {if (canUseSerial()) Serial.println(x);}
  #define DEBUGOUTF(x...) {if (canUseSerial()) Serial.printf(x);}
  #define DEBUGOUTFP(x...) {if (canUseSerial()) Serial.printf_P(x);}
  #define DEBUGOUTFlush() {if (canUseSerial()) Serial.flush();}
#endif

#ifdef WLED_DEBUG
  #ifndef ESP8266
  #include <rom/rtc.h>
  #endif
  #define DEBUG_PRINT(x) DEBUGOUT(x)
  #define DEBUG_PRINTLN(x) DEBUGOUTLN(x)
  #define DEBUG_PRINTF(x...) DEBUGOUTF(x)
  #define DEBUG_PRINTF_P(x...) DEBUGOUTFP(x)
#else
  #define DEBUG_PRINT(x)
  #define DEBUG_PRINTLN(x)
  #define DEBUG_PRINTF(x...)
  #define DEBUG_PRINTF_P(x...)
#endif

#define USER_PRINT(x)      DEBUGOUT(x)
#define USER_PRINTLN(x)    DEBUGOUTLN(x)
#define USER_PRINTF(x...)  DEBUGOUTF(x)
#define USER_FLUSH()       DEBUGOUTFlush()
// WLEDMM end

#ifdef WLED_DISABLE_LOGGING
  // First, undefine the existing macros to avoid redefinition warnings
#undef USER_PRINT
#undef USER_PRINTLN
#undef USER_PRINTF
#undef USER_FLUSH

// Now, redefine them as completely empty
#define USER_PRINT(x)
#define USER_PRINTLN(x)
#define USER_PRINTF(x...)
#define USER_FLUSH()
#endif

#ifdef WLED_DEBUG_FS
  #define DEBUGFS_PRINT(x) DEBUGOUT(x)
  #define DEBUGFS_PRINTLN(x) DEBUGOUTLN(x)
  #define DEBUGFS_PRINTF(x...) DEBUGOUTF(x)
#else
  #define DEBUGFS_PRINT(x)
  #define DEBUGFS_PRINTLN(x)
  #define DEBUGFS_PRINTF(x...)
#endif

// debug macro variable definitions
#ifdef WLED_DEBUG
  WLED_GLOBAL unsigned long debugTime _INIT(0);
  WLED_GLOBAL int lastWifiState _INIT(3);
  WLED_GLOBAL unsigned long wifiStateChangedTime _INIT(0);
  WLED_GLOBAL unsigned long loops _INIT(0);
#endif

#define WLED_CONNECTED (Network.isConnected())
#define WLED_WIFI_CONFIGURED (strlen(clientSSID) >= 1 && strcmp(clientSSID, DEFAULT_CLIENT_SSID) != 0)

#ifndef WLED_AP_SSID_UNIQUE
  #define WLED_SET_AP_SSID() do { \
    strcpy_P(apSSID, PSTR(WLED_AP_SSID)); \
  } while(0)
#else
  #define WLED_SET_AP_SSID() do { \
    strcpy_P(apSSID, PSTR(WLED_AP_SSID)); \
    snprintf_P(\
      apSSID+strlen(WLED_AP_SSID), \
      sizeof(apSSID)-strlen(WLED_AP_SSID), \
      PSTR("-%*s"), \
      6, \
      escapedMac.c_str() + 6\
    ); \
  } while(0)
#endif

//macro to convert F to const
#define SET_F(x)  (const char*)F(x)

//color mangling macros
#define RGBW32(r,g,b,w) (uint32_t((byte(w) << 24) | (byte(r) << 16) | (byte(g) << 8) | (byte(b))))
#define R(c) (byte((c) >> 16))
#define G(c) (byte((c) >> 8))
#define B(c) (byte(c))
#define W(c) (byte((c) >> 24))

class WLED {
public:
  WLED();
  static WLED& instance()
  {
    static WLED instance;
    return instance;
  }
  enum WiFiConnectionState {
    WIFI_STATE_BOOTING,
    WIFI_STATE_STA_CONNECTING,  // Trying to connect to configured WiFi
    WIFI_STATE_STA_CONNECTED,   // Successfully connected to WiFi
    WIFI_STATE_AP_FALLBACK,     // Failed STA, running as AP
    WIFI_STATE_AP_ALWAYS_ON,    // Running in STA+AP hybrid mode
    WIFI_STATE_ETHERNET         // Ethernet is connected
  };
  // boot starts here
  void setup() __attribute__((used));

  void loop()  __attribute__((used));
  static void reset();

  void beginStrip();
  void handleConnection();
  // static bool initEthernet(); // result is informational
  static void initAP(bool resetAP = false);
  static void initConnection();
  static void initInterfaces();
  static void handleStatusLED();
  void enableWatchdog();
  void disableWatchdog();
  WiFiConnectionState wifiState = WIFI_STATE_BOOTING;
  uint8_t staRetryCount = 0;
  unsigned long lastStateTransitionTime = 0;

  // This new function will replace initConnection() and initAP()
  void setWiFiMode(WiFiConnectionState newState);
};

// USB Host (P4) — extern symbols shared between wled.cpp and midi_usb_host.cpp.
// Defined in wled.cpp; consumed by midi_usb_host.cpp via include of wled.h.
extern QueueHandle_t app_queue;  // only used on P4 builds where usb_task is compiled
#ifdef USERMOD_MIDI_USB
class MidiUsermod;
extern MidiUsermod* midiUsermodPtr;  // defined in usermods_list.cpp
#endif
#endif        // WLED_H
