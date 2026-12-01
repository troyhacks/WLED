#ifndef BusManager_h
#define BusManager_h

#ifdef WLED_ENABLE_HUB75MATRIX
#include <ESP32-HUB75-MatrixPanel-I2S-DMA.h>
#include <ESP32-VirtualMatrixPanel-I2S-DMA.h>
//extern volatile bool previousBufferFree; // experimental
#endif

/*
 * Class for addressing various light types
 */

#include "const.h"

// WLEDMM the native HUB75 driver: the panel is driven straight from the
// chip's own pins, over LCD_CAM or PARLIO.  The driver itself lives in
// hub75/, ported from MoonLight - see hub75/README.md.
#ifdef WLED_ENABLE_HUB75
#include "hub75/Hub75Bus.h"
#include "hub75/Hub75Encode.h"
#include "hub75/Hub75Panel.h"
#endif

// A HUB75 panel's fourteen lines, in ribbon order: R1, G1, B1, R2, G2, B2,
// A, B, C, D, E, CLK, LAT, OE.
#define HUB75_PIN_COUNT 14

#ifdef WLED_ENABLE_HUB75
// The chip's default HUB75 wiring, in ribbon order: what the panel uses when
// the user leaves the lines unset.  The settings page offers it too.
void getHub75DefaultPins(uint8_t* pins);
#endif

#if !defined(FASTLED_VERSION) // only pull in FastLED if we don't have it yet
  #define FASTLED_INTERNAL
  #include <FastLED.h>
#endif

//color mangling macros
#if !defined(RGBW32)
  #define RGBW32(r,g,b,w) (uint32_t((byte(w) << 24) | (byte(r) << 16) | (byte(g) << 8) | (byte(b))))
  #define R(c) (byte((c) >> 16))
  #define G(c) (byte((c) >> 8))
  #define B(c) (byte(c))
  #define W(c) (byte((c) >> 24))
#endif

// The widest pin array a bus needs.  The Parallel IO block is the widest -
// sixteen pins on the ESP32-P4 and the ESP32-S31 - but the chips without
// one (the ESP32-S3 among them) still need room for the widest bus they
// have: the network buses take four pins, the PWM ones five and a HUB75
// panel fourteen.
#ifdef SOC_PARLIO_TX_UNIT_MAX_DATA_WIDTH
  #define WLED_BUS_MAX_PINS SOC_PARLIO_TX_UNIT_MAX_DATA_WIDTH
#else
  #define WLED_BUS_MAX_PINS 14
#endif

// WLEDMM bitarray utilities
void setBitInArray(uint8_t* byteArray, size_t position, bool value);  // set bit
bool getBitFromArray(const uint8_t* byteArray, size_t position)  __attribute__((pure)); // get bit value
size_t getBitArrayBytes(size_t num_bits) __attribute__((const)); // number of bytes needed for an array with num_bits bits
void setBitArray(uint8_t* byteArray, size_t numBits, bool value);  // set all bits to same value


#define GET_BIT(var,bit)    (((var)>>(bit))&0x01)
#define SET_BIT(var,bit)    ((var)|=(uint16_t)(0x0001<<(bit)))
#define UNSET_BIT(var,bit)  ((var)&=(~(uint16_t)(0x0001<<(bit))))

#define NUM_ICS_WS2812_1CH_3X(len) (((len)+2)/3)   // 1 WS2811 IC controls 3 zones (each zone has 1 LED, W)
#define IC_INDEX_WS2812_1CH_3X(i)  ((i)/3)

#define NUM_ICS_WS2812_2CH_3X(len) (((len)+1)*2/3) // 2 WS2811 ICs control 3 zones (each zone has 2 LEDs, CW and WW)
#define IC_INDEX_WS2812_2CH_3X(i)  ((i)*2/3)
#define WS2812_2CH_3X_SPANS_2_ICS(i) ((i)&0x01)    // every other LED zone is on two different ICs

//temporary struct for passing bus configuration to bus
struct BusConfig {
  uint8_t type;
  uint32_t count;
  uint32_t start;
  uint8_t colorOrder;
  bool reversed;
  uint8_t skipAmount;
  bool refreshReq;
  uint8_t autoWhite;
  uint32_t outputs;
  uint8_t fps_limit;
  uint32_t leds_per_output;

  uint8_t pins[WLED_BUS_MAX_PINS];
  uint16_t frequency;
  // WLEDMM the native HUB75 panel's own settings: the panel's width in
  // pixels, its scan rate (1/8, 1/16 or 1/32), its bit depth (2..6) and the
  // peripheral that clocks it out (0 = LCD_CAM, 1 = PARLIO, 2 = automatic).
  // The height follows from the LED count and the width.
  // hubLead is the address timing: 1 = the address leads the data (the
  // classic timing, right on every panel, at the cost of a longer frame),
  // 0 = it lags the data by a row (MoonLight's timing, cheaper, for a panel
  // with a shared shift register only).
  uint16_t hubWidth;
  uint8_t hubScan;
  uint8_t hubDepth;
  uint8_t hubPeriph;
  uint8_t hubLead;
  // hubBlank is the blanking margin, in words: how long the enable stays off
  // around the latch and around the move of the address.  hubBlend is the
  // transition bit: how many of the low planes get a shorter window.
  uint8_t hubBlank;
  uint8_t hubBlend;
  // hubOffset is the step between the address on the wire and the row it
  // names: -1 for a panel whose rows sit one round from its address (the
  // picture comes out a row out without it), 0 for the usual one.
  int8_t hubOffset;
  BusConfig(uint8_t busType, uint8_t* ppins, uint32_t pstart, uint32_t len = 1, uint8_t pcolorOrder = COL_ORDER_GRB, bool rev = false, uint32_t skip = 0, byte aw=RGBW_MODE_MANUAL_ONLY, uint16_t clock_kHz=0U, uint32_t art_o=1, uint32_t art_l=1, uint8_t art_f=30) {
    refreshReq = (bool) GET_BIT(busType,7);
    type = busType & 0x7F;  // bit 7 may be/is hacked to include refresh info (1=refresh in off state, 0=no refresh)
    count = len; start = pstart; colorOrder = pcolorOrder; reversed = rev; skipAmount = skip; autoWhite = aw; frequency = clock_kHz;
    outputs = art_o; leds_per_output = art_l; fps_limit = art_f;
    hubWidth = 0; hubScan = 0; hubDepth = 0; hubPeriph = 2; hubLead = 1; hubOffset = 0;
    hubBlank = 0; hubBlend = 0;
    uint8_t nPins = 1;                                                                 // default = only one pin (clockless LEDs like WS281x)
    if ((type >= TYPE_NET_ARTNET_RGB) && (type <= TYPE_NET_E131_RGBW)) nPins = 4;     // virtual network bus. 4 "pins" store IP address
    if (type == TYPE_PARLIO_RGB || TYPE_PARLIO_RGBW) nPins = WLED_BUS_MAX_PINS;     // Parallel IO needs the widest array - 16 pins on the ESP32-P4
    else if ((type > 47) && (type < 63)) nPins = 2;                                    // (data + clock / SPI) busses - two pins
    else if (IS_PWM(type)) nPins = NUM_PWM_PINS(type);                                 // PWM needs 1..5 pins
    else if (type >= TYPE_HUB75MATRIX && type <= (TYPE_HUB75MATRIX + 10)) nPins = 1;   // HUB75 does not use LED pins, but we need to preserve the "chain length" parameter
    else if (type == TYPE_HUB75) nPins = HUB75_PIN_COUNT;                             // a HUB75 panel: fourteen lines, in ribbon order
    for (uint8_t i = 0; i < min(unsigned(nPins), sizeof(pins)/sizeof(pins[0])); i++) pins[i] = ppins[i];   //softhack007 fix for potential array out-of-bounds access
  }

  //validates start and length and extends total if needed // WLEDMM this function is not used anywhere
  // bool adjustBounds(uint16_t& total) {
  //   if (!count) count = 1;
  //   if (count > MAX_LEDS_PER_BUS) count = MAX_LEDS_PER_BUS;
  //   if (start >= MAX_LEDS) return false;
  //   //limit length of strip if it would exceed total permissible LEDs
  //   if (start + count > MAX_LEDS) count = MAX_LEDS - start;
  //   //extend total count accordingly
  //   if (start + count > total) total = start + count;
  //   return true;
  // }
};

// Defines an LED Strip and its color ordering.
struct ColorOrderMapEntry {
  uint32_t start;
  uint32_t len;
  uint8_t colorOrder;
};

struct ColorOrderMap {
    void add(uint32_t start, uint32_t len, uint8_t colorOrder);

    uint8_t count() const {
      return _count;
    }

    void reset() {
      _count = 0;
      memset(_mappings, 0, sizeof(_mappings));
    }

    const ColorOrderMapEntry* get(uint8_t n) const {
      if (n > _count) {
        return nullptr;
      }
      return &(_mappings[n]);
    }

    uint8_t getPixelColorOrder(uint32_t pix, uint8_t defaultColorOrder) const;

  private:
    uint8_t _count;
    ColorOrderMapEntry _mappings[WLED_MAX_COLOR_ORDER_MAPPINGS];
};

//parent class of BusDigital, BusPwm, and BusNetwork
class Bus {
  public:
    Bus(uint8_t type, uint32_t start, uint8_t aw)
    : _bri(255)
    , _len(1)
    , _valid(false)
    , _needsRefresh(false)
    {
      _type = type;
      _start = start;
      _autoWhiteMode = Bus::hasWhite(type) ? aw : RGBW_MODE_MANUAL_ONLY;
    };

    virtual ~Bus() {} //throw the bus under the bus

    virtual void     show() = 0;
    virtual bool     canShow() { return true; }
    virtual void     setStatusPixel(uint32_t c) {}
    virtual void     setPixelColor(uint32_t pix, uint32_t c) = 0;
    virtual uint32_t getPixelColor(uint32_t pix) const { return 0; }
    virtual uint32_t getPixelColorRestored(uint32_t pix) const { return restore_Color_Lossy(getPixelColor(pix), _bri); } // override in case your bus has a lossless buffer (HUB75, FastLED, Art-Net)
    virtual void     setBrightness(uint8_t b, bool immediate=false) { _bri = b; }
    virtual void     cleanup() = 0;
    virtual uint8_t  getPins(uint8_t* pinArray) const { return 0; }
    virtual inline uint32_t getLength() const { return _len; }
    virtual void     setColorOrder() {}
    virtual uint8_t  getColorOrder() const { return COL_ORDER_RGB; }
    virtual uint8_t  skippedLeds() const { return 0; }
    virtual uint16_t getFrequency() const { return 0U; }
    virtual uint8_t  get_fps_limit() const { return 0; }
    virtual uint16_t get_outputs() const { return 0; }
    virtual uint32_t get_leds_per_output() const { return 0; }
    // WLEDMM the native HUB75 panel's settings: the width in pixels, the scan
    // rate, the bit depth and the peripheral that clocks the panel out.  Only
    // the HUB75 bus answers these; the rest return zero.
    virtual uint16_t getHubWidth() const { return 0; }
    virtual uint8_t  getHubScan() const { return 0; }
    virtual uint8_t  getHubDepth() const { return 0; }
    virtual uint8_t  getHubPeriph() const { return 0; }
    virtual uint8_t  getHubLead() const { return 0; }
    virtual uint8_t  getHubBlank() const { return 0; }
    virtual uint8_t  getHubBlend() const { return 0; }
    // The step between the address on the wire and the row it names, for a
    // panel whose rows sit one round from its address (Hub75Bus.h).
    virtual int8_t   getHubOffset() const { return 0; }
    // The panel's own readings: the refresh the scan actually reaches, and the
    // line the bus drew its status on.  A HUB75 bus answers both; the rest
    // return zero and nothing.
    virtual uint16_t getHubRefresh() const { return 0; }
    virtual const char* getHubStatus() const { return nullptr; }
    inline  uint32_t getStart() const { return _start; }
    inline  void     setStart(uint32_t start) { _start = start; }
    inline  uint8_t  getType() const { return _type; }
    inline  bool     isOk() const { return _valid; }
    inline  bool     isOffRefreshRequired() const { return _needsRefresh; }
    //inline  bool     containsPixel(uint32_t pix) const { return pix >= _start && pix < _start+_len; } // WLEDMM not used, plus wrong - it does not consider skipped pixels
    virtual uint32_t getMaxPixels() const { return MAX_LEDS_PER_BUS; }
    virtual byte* getPixelData() { return nullptr; } // TroyHacks
    virtual uint32_t getPixelDataSize() { return 0; } // TroyHacks
    // The picture the output driver is given: the bus's picture after the LED
    // map and the colour order, in the order the driver reads it.  A bus that
    // hands the driver the picture it holds has none.
    virtual byte* getPanelPicture() { return nullptr; } // TroyHacks
    // The panel's own output, decoded back into a picture: what the panel is
    // showing, not what the picture said.
    virtual bool decodePanelPicture(uint8_t* rgb, uint16_t w, uint16_t h) { return false; } // TroyHacks
    // The picture the output driver is given, decoded back into a picture:
    // what the driver was handed, before it encoded it.
    virtual bool getPanelPictureRGB(uint8_t* rgb, uint16_t w, uint16_t h) { return false; } // TroyHacks
    // The picture in that buffer changed without going through setPixelColor:
    // a PPA effect draws into it with the accelerator, behind the bus's back.
    virtual void markPixelDataChanged() {} // TroyHacks

    // THE CORRECTION A PIXEL GETS ON ITS WAY OUT.
    //
    // A pixel drawn through setPixelColor is corrected on the way in: the
    // colour source applies the gamma (for a colour that came from the
    // segment's own colours), and this bus applies the colour balance.  An
    // accelerated effect writes the bus's picture itself and so misses them -
    // and its picture is then in a different scale from the pixels beside it.
    //
    // The correction is a per-channel map, so it is composed into one table
    // per channel here, and a whole region of the picture can then be
    // corrected in one pass: the same correction the write path applies, over
    // the effect's whole output instead of one pixel at a time.
    //
    // Which correction a region needs depends on where its colours came from.
    enum Correction : uint8_t {
      CORR_BALANCE = 0,  // the colours are already in the picture's scale (the
                          // palette's): only the bus's colour balance is missing
      CORR_PICTURE  = 1,  // the colours came from a picture, in the display's
                          // scale: the picture's gamma and the balance
      CORR_SOURCE   = 2   // the colours came from the segment's own colours:
                          // the source's gamma and the balance
    };
    void buildCorrectionTable(Correction how);
    void correctPictureRegion(uint32_t startPix, uint32_t len, Correction how);
    static constexpr size_t PPA_CACHE_LINE = 64;
    virtual bool hasRGB() const {
      if ((_type >= TYPE_WS2812_1CH && _type <= TYPE_WS2812_WWA) || _type == TYPE_ANALOG_1CH || _type == TYPE_ANALOG_2CH || _type == TYPE_ONOFF) return false;
      return true;
    }
    virtual bool hasWhite() const { return Bus::hasWhite(_type); }

    // Whether this bus applies the brightness to the colour itself, the way
    // the output stage does: the parallel WS281x driver scales the value it
    // packs, the network bus sends the brightness in the packet.  A bus that
    // does must be given the colour unscaled, or the brightness is applied
    // twice - and on a panel whose brightness is the lit time, twice means
    // the slider cannot dim anything at all.
    virtual bool scalesColour() const { return false; }
    static  bool hasWhite(uint8_t type) {
      if ((type >= TYPE_WS2812_1CH && type <= TYPE_WS2812_WWA) || type == TYPE_SK6812_RGBW || type == TYPE_TM1814 || type == TYPE_UCS8904) return true; // digital types with white channel
      if (type > TYPE_ONOFF && type <= TYPE_ANALOG_5CH && type != TYPE_ANALOG_3CH) return true; // analog types with white channel
      if (type == TYPE_NET_DDP_RGBW || type == TYPE_NET_ARTNET_RGBW || type == TYPE_NET_E131_RGBW) return true; // network types with white channel
      return false;
    }
    virtual bool hasCCT() const {
      if (_type == TYPE_WS2812_2CH_X3 || _type == TYPE_WS2812_WWA ||
          _type == TYPE_ANALOG_2CH    || _type == TYPE_ANALOG_5CH) return true;
      return false;
    }
    static void setCCT(uint16_t cct) {
      _cct = cct;
    }
    static void setCCTBlend(uint8_t b) {
      if (b > 100) b = 100;
      _cctBlend = (b * 127) / 100;
      //compile-time limiter for hardware that can't power both white channels at max
      #ifdef WLED_MAX_CCT_BLEND
        if (_cctBlend > WLED_MAX_CCT_BLEND) _cctBlend = WLED_MAX_CCT_BLEND;
      #endif
    }
    inline        void    setAutoWhiteMode(uint8_t m) { if (m < 5) _autoWhiteMode = m; }
    inline        uint8_t getAutoWhiteMode()          const { return _autoWhiteMode; }
    inline static void    setGlobalAWMode(uint8_t m)  { if (m < 5) _gAWM = m; else _gAWM = AW_GLOBAL_DISABLED; }
    inline static uint8_t getGlobalAWMode()           { return _gAWM; }

    inline static uint32_t restore_Color_Lossy(uint32_t c, uint8_t restoreBri) { // shamelessly grabbed from upstream, who grabbed from NPB, who ..
      if (restoreBri < 255) {
        uint8_t* chan = (uint8_t*) &c;
        for (uint_fast8_t i=0; i<4; i++) {
          uint_fast16_t val = chan[i];
          chan[i] = ((val << 8) + restoreBri) / (restoreBri + 1); //adding _bri slightly improves recovery / stops degradation on re-scale
        }
      }
      return c;
    }

    bool reversed = false;

  protected:
    uint8_t  _type;
    uint8_t  _bri;
    uint32_t _start;
    uint32_t _len;
    bool     _valid;
    bool     _needsRefresh;
    uint8_t  _autoWhiteMode;
    static uint8_t _gAWM;
    static int16_t _cct;
    static uint8_t _cctBlend;
    // The correction table: one entry per value per channel, and the settings
    // it was built from, so it is rebuilt when they change.
    uint8_t  _corrTab[3][256];
    uint32_t _corrSig = 0xFFFFFFFF;

    uint32_t autoWhiteCalc(uint32_t c) const;
};

// Include ColorLight bus after Bus class definition
#ifdef WLED_ENABLE_COLORLIGHT
#include "bus_colorlight.h"
#endif

class BusDigital : public Bus {
  public:
    BusDigital(BusConfig &bc, uint8_t nr, const ColorOrderMap &com);

    inline void show();

    bool canShow() override;
    void setBrightness(uint8_t b, bool immediate);

    void setStatusPixel(uint32_t c);

    void setPixelColor(uint32_t pix, uint32_t c);

    uint32_t getPixelColor(uint32_t pix) const override;

    uint8_t getColorOrder() const {
      return _colorOrder;
    }

    uint32_t getLength() const override {
      return _len - _skip;
    }

    uint8_t getPins(uint8_t* pinArray) const;

    void setColorOrder(uint8_t colorOrder);

    uint8_t skippedLeds() const override {
      return _skip;
    }

    uint16_t getFrequency() const override { return _frequencykHz; }

    void reinit();

    void cleanup();

    ~BusDigital() {
      cleanup();
    }

  private:
    uint8_t _colorOrder = COL_ORDER_GRB;
    uint8_t _pins[2] = {255, 255};
    uint8_t _iType = 0; //I_NONE;
    uint8_t _skip = 0;
    uint16_t _frequencykHz = 0U;
    void * _busPtr = nullptr;
    const ColorOrderMap &_colorOrderMap;
};


class BusPwm : public Bus {
  public:
    BusPwm(BusConfig &bc);

    void setPixelColor(uint32_t pix, uint32_t c);

    //does no index check
    uint32_t getPixelColor(uint32_t pix) const;

    void show();

    uint8_t getPins(uint8_t* pinArray) const;

    uint16_t getFrequency() const override { return _frequency; }

    void cleanup() {
      deallocatePins();
    }

    ~BusPwm() {
      cleanup();
    }

  private:
    uint8_t _pins[5] = {255, 255, 255, 255, 255};
    uint8_t _data[5] = {0};
    #ifdef ARDUINO_ARCH_ESP32
    uint8_t _ledcStart = 255;
    #endif
    uint16_t _frequency = 0U;

    void deallocatePins();
};


class BusOnOff : public Bus {
  public:
    BusOnOff(BusConfig &bc);

    void setPixelColor(uint32_t pix, uint32_t c);

    uint32_t getPixelColor(uint32_t pix) const;
    uint32_t getPixelColorRestored(uint32_t pix) const override { return getPixelColor(pix);}  // WLEDMM BusOnOff ignores brightness
    void show();

    uint8_t getPins(uint8_t* pinArray)  const;

    void cleanup() {
      pinManager.deallocatePin(_pin, PinOwner::BusOnOff);
    }

    ~BusOnOff() {
      cleanup();
    }

  private:
    uint8_t _pin = 255;
    uint8_t _data = 0;
};


class BusNetwork : public Bus {
  public:
    BusNetwork(BusConfig &bc, const ColorOrderMap &com);

    uint32_t getMaxPixels() const override { return MAX_LEDS_PER_BUS; };
    bool hasRGB()  const { return true; }
    bool hasWhite()  const { return _rgbw; }

    void setPixelColor(uint32_t pix, uint32_t c);

    uint32_t __attribute__((pure)) getPixelColor(uint32_t pix) const;  // WLEDMM attribute added
    uint32_t __attribute__((pure)) getPixelColorRestored(uint32_t pix) const override { return getPixelColor(pix);}  // WLEDMM BusNetwork ignores brightness

    byte* getPixelData() override { return _data; }
    
    uint32_t getPixelDataSize() override {
      uint32_t rawSize = _len * (_rgbw ? 4 : 3);
      #if defined(SOC_PPA_SUPPORTED)
      // Always return aligned size on P4
      return (rawSize + PPA_CACHE_LINE - 1) & ~(PPA_CACHE_LINE - 1);
      #else
      return rawSize;
      #endif
    }

    void show();

    bool canShow() override {
      // this should be a return value from UDP routine if it is still sending data out
      return !_broadcastLock;
    }

    uint8_t getPins(uint8_t* pinArray) const override;

    uint32_t getLength() const override {
      return _len;
    }

    uint8_t get_fps_limit() const override {
      return _fps_limit;
    }

    uint16_t get_outputs() const override {
      return _outputs;
    }

    uint32_t get_leds_per_output() const override {
      return _leds_per_output;
    }

    void setColorOrder(uint8_t colorOrder);

    uint8_t getColorOrder() const override {
      return _colorOrder;
    }
    bool ensureCapacity(uint32_t requiredPixels);

    void cleanup();

    ~BusNetwork() {
      cleanup();
    }

  private:
    IPAddress           _client;
    uint8_t             _UDPtype;
    uint8_t             _UDPchannels;
    bool                _rgbw;
    bool                _broadcastLock;
    byte                *_data;
    uint8_t             _colorOrder = COL_ORDER_RGB;
    uint8_t             _fps_limit;
    uint32_t             _outputs;
    uint32_t            _leds_per_output;
    uint32_t            _bufferCapacity = 0;
    const ColorOrderMap &_colorOrderMap;
};

class BusParallelIO : public Bus {
public:
  BusParallelIO(BusConfig& bc, const ColorOrderMap& com);

  uint32_t getMaxPixels() const override { return 65536; };
  bool hasRGB()  const { return true; }
  bool hasWhite()  const { return _rgbw; }

  void setPixelColor(uint32_t pix, uint32_t c);

  uint32_t __attribute__((pure)) getPixelColor(uint32_t pix) const;  // WLEDMM attribute added
  uint32_t __attribute__((pure)) getPixelColorRestored(uint32_t pix) const override { return getPixelColor(pix); }  // WLEDMM BusNetwork ignores brightness

  byte* getPixelData() override { return _data; }

  uint32_t getPixelDataSize() override {
    uint32_t rawSize = _len * (_rgbw ? 4 : 3);
    #if defined(SOC_PPA_SUPPORTED)
    // Always return aligned size on P4
    return (rawSize + PPA_CACHE_LINE - 1) & ~(PPA_CACHE_LINE - 1);
    #else
    return rawSize;
    #endif
  }

  void show();

  bool canShow() override {
    // this should be a return value from UDP routine if it is still sending data out
    return !_broadcastLock;
  }

  uint8_t getPins(uint8_t* pinArray) const override;

  uint32_t getLength() const override {
    return _len;
  }

  uint16_t get_outputs() const {
    return _outputs;
  }

  uint32_t get_leds_per_output() const {
    return _leds_per_output;
  }

  void setColorOrder(uint8_t colorOrder);

  uint8_t getColorOrder() const override {
    return _colorOrder;
}

  void cleanup();

  ~BusParallelIO() {
    cleanup();
  }

private:
  uint8_t             _channels;
  bool                _rgbw;
  bool                _broadcastLock;
  bool                _reconfigure;
  bool                _gammacorrect;
  byte* _data;
  uint8_t             _colorOrder = COL_ORDER_RGB;
  uint8_t             _outputs;
  uint16_t            _leds_per_output;
  uint8_t _pins[WLED_BUS_MAX_PINS] = { 255 };
  const ColorOrderMap& _colorOrderMap;
};

#ifdef WLED_ENABLE_HUB75MATRIX
class BusHub75Matrix : public Bus {
  public:
    BusHub75Matrix(BusConfig &bc);

    uint16_t getMaxPixels() const override { return MAX_LEDS; };

    bool hasRGB() const override { return true; }
    bool hasWhite() const override { return false; }

    void setPixelColor(uint16_t pix, uint32_t c) override;
    uint32_t getPixelColor(uint16_t pix) const override;
    uint32_t getPixelColorRestored(uint16_t pix) const override; // lossless getPixelColor supported

    void show(void) override;

    void setBrightness(uint8_t b, bool immediate) override;

    uint8_t getPins(uint8_t* pinArray) const override {
      pinArray[0] = activeMXconfig.chain_length;
      return 1;
    } // Fake value due to keep finaliseInit happy

    void deallocatePins();

    void cleanup(void) override;

    ~BusHub75Matrix() {
      cleanup();
    }

  private:
    unsigned _panelWidth = 0;
    CRGB *_ledBuffer = nullptr;
    byte *_ledsDirty = nullptr;
    // C++ dirty trick: private static variables are actually _not_ part of the class (however only visibile to class instances).
    // These variables persist when BusHub75Matrix gets deleted.
    static MatrixPanel_I2S_DMA *activeDisplay;         // active display object
    static VirtualMatrixPanel  *activeFourScanPanel;   // active fourScan object
    static HUB75_I2S_CFG activeMXconfig;               // last used mxconfig
    static uint8_t activeType;                         // last used type
    static uint8_t instanceCount;                      // active instances - 0 or 1
    static uint8_t last_bri;                           // last used brightness value (persists on driver delete)
};
#endif

#ifdef WLED_ENABLE_HUB75
/// The native HUB75 bus: a panel driven straight from the chip's own pins.
///
/// The panel is a matrix, so the LED count is the panel's width times its
/// height, and the LEDs fill it row by row.  The bus holds the picture in its
/// own buffer, the way the 2D matrix in WLED's core does, and hands it to the
/// panel's peripheral as bit planes: a panel lights only while it is clocked,
/// so the peripheral scans one buffer forever and the bus writes the next
/// frame into it between scans.
///
/// The driver underneath (hub75/) is ported from MoonLight; see
/// hub75/README.md.
class BusHub75 : public Bus {
  public:
    BusHub75(BusConfig &bc, const ColorOrderMap &com);
    ~BusHub75() { cleanup(); }

    uint32_t getMaxPixels() const override { return MAX_LEDS; }

    bool hasRGB() const override { return true; }
    bool hasWhite() const override { return false; }

    void setPixelColor(uint32_t pix, uint32_t c) override;
    uint32_t getPixelColor(uint32_t pix) const override;
    uint32_t getPixelColorRestored(uint32_t pix) const override; // lossless: the panel's buffer holds the picture as it was drawn

    // The picture the PPA effects draw into: the same buffer the renderer
    // writes, so an accelerated effect reaches the panel.  The size is padded
    // to the cache line, as the accelerator wants the buffer aligned.
    byte* getPixelData() override { return _rgb; }
    // The picture the encoder reads: the bus's picture after the LED map and
    // the colour order, in the encoder's order (the first byte of a pixel is
    // the one the R1 line takes).
    byte* getPanelPicture() override { return _remapped; }
    // The panel's own output, decoded back: what the panel is showing.
    bool decodePanelPicture(uint8_t* rgb, uint16_t w, uint16_t h) override {
      return hub75::decodeFrame(_handle, rgb, w, h);
    }
    // The picture the driver was handed, before it encoded it.
    bool getPanelPictureRGB(uint8_t* rgb, uint16_t w, uint16_t h) override {
      if (!_remapped) return false;
      const uint32_t need = (uint32_t)w * h * 3;
      if (need > getPixelDataSize()) return false;
      memcpy(rgb, _remapped, need);
      return true;
    }
    uint32_t getPixelDataSize() override {
      const uint32_t rawSize = _len * 3;
      #if defined(SOC_PPA_SUPPORTED)
      return (rawSize + PPA_CACHE_LINE - 1) & ~(PPA_CACHE_LINE - 1);
      #else
      return rawSize;
      #endif
    }
    void markPixelDataChanged() override { _dirty = true; }

    void show(void) override;
    void setBrightness(uint8_t b, bool immediate) override;

    uint8_t getColorOrder() const override { return _colorOrder; }
    void setColorOrder(uint8_t colorOrder) { _colorOrder = colorOrder; }

    uint8_t getPins(uint8_t* pinArray) const override;

    void cleanup(void) override;

    // the panel's settings, for the settings page and the config file
    uint16_t getHubWidth() const override { return _panelWidth; }
    uint8_t  getHubScan() const override { return _scanRate; }
    uint8_t  getHubDepth() const override { return _bitDepth; }
    uint8_t  getHubPeriph() const override { return _peripheral; }
    uint8_t  getHubLead() const override { return _lead; }
    uint8_t  getHubBlank() const override { return _blank; }
    uint8_t  getHubBlend() const override { return _blend; }
    // The brightness is the panel's lit time, so the colour must reach the
    // encoder unscaled - the core is told not to scale it.
    bool     scalesColour() const override { return true; }
    int8_t   getHubOffset() const override { return _offset; }

    // the panel's state, for the log and the console
    uint16_t getHubRefresh() const override { return _valid ? hub75::refreshHz(_handle) : 0; }
    const char* getHubStatus() const override { return _status; }

  private:
    void applyDefaults(uint8_t* pins);
    // The geometry the encoder and the panel share: one place, so the frame the
    // panel allocates and the frame the encoder writes are the same one.
    hub75::Hub75Geometry geometry(uint8_t brightness) const;

    uint8_t* _rgb = nullptr;          // the picture: three bytes per LED, in the order the panel's lines take them
    uint8_t* _remapped = nullptr;      // the same picture in the panel's own order, for the remap-at-output path
    uint32_t _rgbLen = 0;              // the picture's length in bytes
    uint16_t _panelWidth = 0;
    uint16_t _panelHeight = 0;
    uint8_t  _scanRate = 16;
    uint8_t  _bitDepth = 6;
    uint8_t  _peripheral = 2;          // 0 = LCD_CAM, 1 = PARLIO, 2 = automatic
    uint8_t  _lead = 1;                // 1 = the address leads the data, 0 = it lags the data by a row
    uint8_t  _blank = 4;               // the blanking margin, in words
    uint8_t  _blend = 0;               // the transition bit: how many low planes get a shorter window
    int8_t   _offset = 0;              // the step between the address and the row it names: -1 for a panel whose rows are one round
    uint8_t  _colorOrder = COL_ORDER_RGB;
    uint8_t  _pins[HUB75_PIN_COUNT] = { 255 };
    bool     _remapAtOutput = false;   // the LED map is applied here, at the output, not in the renderer
    bool     _dirty = true;            // the picture changed since the last encode
    hub75::Hub75Handle _handle = {};
    const ColorOrderMap& _colorOrderMap;
    char _status[96] = { 0 };   // the status line names the panel, its backend, the order and the offset
};
#endif

// ============================================================
// The picture the bus can hold.
//
// The bus holds the LEDs.  The matrix can be bigger than the LED count - a
// board with 84 LEDs in an 84x4 matrix - and then the matrix's picture does
// not fit the bus's buffer.  The PPA refuses a picture that does not fit its
// buffer, and it refuses it once a frame: an error for every frame, forever.
//
// The picture the bus really has is the matrix's width and as many rows as
// the LEDs fill.  An effect draws into that, and into the part of it that the
// segment covers - so the segment's area is clamped to it.
// ============================================================
struct ppa_bus_picture_t {
  uint32_t w;   // the picture's width  (the matrix's width)
  uint32_t h;   // the picture's height (the rows the LEDs fill)
  uint32_t dw;  // the segment's area in it, clamped (0 = nothing to draw)
  uint32_t dh;
};

inline ppa_bus_picture_t ppaBusPicture(Bus* bus, uint32_t matrixWidth, uint32_t segWidth, uint32_t segHeight) {
  ppa_bus_picture_t p = {1, 1, 0, 0};
  if (!bus) return p;
  const uint32_t len  = bus->getLength();
  const uint32_t size = bus->getPixelDataSize();
  uint32_t w = matrixWidth ? matrixWidth : 1;
  uint32_t h = len / w;
  if (!h) h = 1;
  // The buffer has to hold the picture.  Its size is padded to the cache
  // line, so this only bites when the last row is not full.
  while (h > 1 && (uint64_t)w * h * 3 > size) h--;
  p.w = w;
  p.h = h;
  // The segment's area, clamped to the picture.
  p.dw = (segWidth  < w) ? segWidth  : w;
  p.dh = (segHeight < h) ? segHeight : h;
  return p;
}

class BusManager {
  public:
    BusManager() {};

    //utility to get the approx. memory usage of a given BusConfig
    static uint32_t memUsage(BusConfig &bc)  __attribute__((pure));

    int add(BusConfig &bc);

    //do not call this method from system context (network callback)
    void removeAll();

    void show();

    void invalidateCache(bool isRTMode) {
      // WLEDMM clear cached Bus info
      lastBus = nullptr;
      laststart = 0;
      lastend = 0;
      slowMode = isRTMode;
    }

    void setStatusPixel(uint32_t c);

    void        setPixelColor(uint32_t pix, uint32_t c, int16_t cct=-1);
    inline void setPixelColor(uint32_t pix, CRGB c, int16_t cct=-1)         { setPixelColor(pix, RGBW32(c.r,c.g,c.b,0)); }
    inline void setPixelColorXY(int x, int y, int cols, CRGB c)             { setPixelColor((x + y*cols), RGBW32(c.r,c.g,c.b,0)); } // TroyHacks we don't have a sense of a physical input having "dimensions" yet.

    void setBrightness(uint8_t b, bool immediate=false);          // immediate=true is for use in ABL, it applies brightness immediately (warning: inefficient)

    void setSegmentCCT(int16_t cct, bool allowWBCorrection = false);

    uint32_t __attribute__((pure)) getPixelColor(uint_fast32_t pix); // WLEDMM attribute added
    uint32_t __attribute__((pure)) getPixelColorRestored(uint_fast32_t pix);  // WLEDMM

    bool canAllShow() const;

    Bus* getBus(uint8_t busNr) const;

    //semi-duplicate of strip.getLengthTotal() (though that just returns strip._length, calculated in finalizeInit())
    uint32_t getTotalLength() const;

    inline void updateColorOrderMap(const ColorOrderMap &com) {
      memcpy(&colorOrderMap, &com, sizeof(ColorOrderMap));
    }

    inline const ColorOrderMap& getColorOrderMap() const {
      return colorOrderMap;
    }

    inline uint8_t getNumBusses() const {
      return numBusses;
    }

  private:
    uint8_t numBusses = 0;
    Bus* busses[WLED_MAX_BUSSES+WLED_MIN_VIRTUAL_BUSSES] = {nullptr}; // WLEDMM init array
    ColorOrderMap colorOrderMap;
    // WLEDMM cache last used Bus -> 20% to 30% speedup when using many LED pins
    Bus *lastBus = nullptr;
    unsigned laststart = 0;
    unsigned lastend = 0;
    bool slowMode = false; // WLEDMM not sure why we need this. But its necessary.

    inline uint8_t getNumVirtualBusses() const {
      int j = 0;
      for (int i = 0; i < numBusses; i++) {
        uint8_t type = busses[i]->getType();
        if (type >= TYPE_NET_ARTNET_RGB && type <= TYPE_NET_COLORLIGHT_RGBW) j++;
      }
      return j;
    }
};
#endif
