# WLED-MM-P4: moving to a pure ESP-IDF build

This is the plan for taking the ESP32-P4 firmware off the Arduino framework and
onto ESP-IDF, with no Arduino core in the firmware at all.

It started as a question - *can this be done, and how?* - and turned into an
implementation.  This document is the reasoning behind the implementation: what
was already IDF, what had to change, and what MoonLight taught us.

## The short version

The WLED-MM-P4 firmware is already mostly ESP-IDF.  The Ethernet, the PPA and
HDMI output, the USB host, the audio capture and the C6 coprocessor link all
use IDF drivers directly.  What was left of Arduino was:

1. **the Arduino core** - the `String` class, `Print`/`Stream`, `millis()`,
   GPIO and LEDC and ADC, `Serial`, `Wire`, `SPI`, the filesystem, mDNS; and
2. **the Arduino web server** - `ESPAsyncWebServer` and `AsyncTCP`; and
3. **the build system** - PlatformIO's `framework = arduino`, with a forked
   Arduino core underneath it.

The port replaces all three.

## What MoonLight is, and is not

MoonLight (`C:\Users\troys\GitHub\MoonLight`) is the closest relative: the
same domain, the same hardware, the same author.  It is **not** a pure
ESP-IDF build - its `platformio.ini` says so in as many words:

```ini
[env]
framework = arduino ;espidf will not work as libs rely on arduino (e.g. PhysicHTTP, ...)
```

So MoonLight cannot be used as a template for the build.  What it *is* good
for:

| From MoonLight | What we took |
| --- | --- |
| `firmware/*.ini` - one ini per board, composed with `extra_configs` | `platformio/idf/esp32p4.ini` - the IDF envs live in their own file, so the Arduino envs stay untouched |
| `lib/PsychicHttp` - IDF's `esp_http_server` behind an Arduino-shaped API | the shape to remember for a future replacement of `ESPAsyncWebServer`: IDF-native core, familiar surface |
| `pal.h` / `pal_espidf.cpp` - a platform abstraction layer, with the goal "platform Arduino can be removed in the future" | the same idea, but done the other way round: instead of a new PAL that WLED adopts piecemeal, an Arduino-API layer that IDF backs, so nothing above it changes |

What we did **not** take: `framework = arduino`, the stray `src/idf_component.yml`
(vestigial - it sits in `src/`, where the component manager never reads it),
and the monolithic single ini.

## The build

PlatformIO stays the driver; the framework becomes ESP-IDF.

```
[env:esp32p4_idf]
framework = espidf
src_dir  = ./main
```

PlatformIO's pioarduino builder turns that into a real ESP-IDF project: it
runs CMake over the tree, then compiles the result with SCons.  Two details
matter:

* `is_proper_idf_project()` looks for `<project>/CMakeLists.txt` **and**
  `<src_dir>/CMakeLists.txt`.  We supply both, so ours are used.
* `src_dir` is added to `EXTRA_COMPONENT_DIRS` when it is not `<project>/main`,
  so `main/` is the IDF main component and `wled00/` is the WLED component.

The `pio-scripts/` toolchain keeps working: `build-html.py` regenerates the
UI headers, `output_bins.py` still merges the factory image (the espidf
builder fills `FLASH_EXTRA_IMAGES` with the bootloader, the partition table
and `ota_data_initial.bin` just as the Arduino builder did), and the flash
loop on COM4 is unchanged.

`lib_compat_mode` has to be `off`.  PlatformIO drops a library whose declared
frameworks do not intersect the environment's, in **both** `soft` and `strict`
mode - and `AsyncTCP`, `ESPAsyncWebServer`, `NeoPixelBus` and `LovyanGFX` all
say `"frameworks": "arduino"`.

The layout:

```
CMakeLists.txt              the IDF project root
wled00/                     the WLED application component - and the app
                            component, so app_main() lives here
components/wled_platform/   the platform layer: the clock, the IP address
                            class, the filesystem, and the portable C++ the
                            Arduino API is made of
components/wled_compat/     the Arduino API layer: the hardware names
sdkconfig.defaults          the IDF configuration
partitions.csv              the partition table
wled00/idf_component.yml    the managed components
platformio/idf/esp32p4.ini  the IDF environments
```

`wled00` is the app component because PlatformIO's `src_dir` is a project-wide
option, and it already points at `wled00` for the Arduino build.  The builder
adds `src_dir` to `EXTRA_COMPONENT_DIRS` and expects the app component to be
there; a separate `main/` directory would collide with it.

### The platform layer and the Arduino API layer

The Arduino API is in two components, because half of it is not about hardware
at all:

* **`components/wled_platform`** - the clock, `IPAddress`, the filesystem, and
  the portable C++ classes the Arduino core is made of (`String`, `Print`,
  `Stream`).  They are portable: no HAL, no peripheral, nothing but ESP-IDF
  underneath.  WLED's own code includes them by name.
* **`components/wled_compat`** - the hardware names: `Arduino.h`, the GPIO,
  LEDC, ADC, UART, I2C, SPI, Ethernet and USB-Serial-JTAG drivers, `Wire`,
  `SPI`, `ETH`, `Update`, and the console's `HardwareSerial`/`HWCDC`.  This is
  what the four third-party Arduino libraries need, and it is what will go
  when they are replaced.

The split follows the dependency, not the naming: `fs::File` derives from
`Stream` and `IPAddress` derives from `Printable`, so the filesystem and the IP
class cannot leave the Arduino layer without the portable classes coming with
them.  What cannot cross the other way is anything that touches a peripheral.

`Arduino.h` re-exports the platform's headers, so the libraries that expect
the core's API find it exactly where they expect it - and WLED's own code can
name the platform's headers directly, which is what it does.

The Arduino | IDF table:

| Arduino | IDF |
| --- | --- |
| `String`, `Print`, `Stream`, `IPAddress`, `FS` | the ESP32 Arduino core's own files, vendored (they are portable C++ with no HAL in them) - **the platform layer's** |
| `AsyncUDP` | the Arduino core's own file, vendored (it is already lwIP) |
| `libb64` | the Arduino core's own copy, vendored - the web server's basic auth needs it |
| `esp32-hal.h` | a shim, and it has to stay C - WLED includes it from inside an `extern "C"` block |
| `PROGMEM`, `PSTR`, `pgm_read_byte`, `F()` | identity - on the P4 the flash is memory mapped, exactly as on the Arduino core |
| `millis`, `micros`, `delay` | `esp_timer` and the FreeRTOS tick - **the platform layer's** |
| `pinMode`, `digitalWrite`, `digitalRead` | `driver/gpio.h` |
| `digitalPinToAnalogChannel` and the rest | the P4's own table: ADC1 is GPIO 16..23, ADC2 is GPIO 49..54 |
| `analogWrite` | `driver/ledc.h` |
| `analogRead` | `driver/adc_oneshot.h` with the calibration curve |
| `Serial`, `Serial0` | `driver/uart.h` |
| `HWCDC` | `driver/usb_serial_jtag.h` |
| `Wire` | `driver/i2c_master.h` |
| `SPI` | `driver/spi_master.h` |
| `LittleFS`, `FS`, `File` | `esp_vfs_littlefs` - **the platform layer's** |
| `WiFiUDP` | lwIP sockets |
| `NetworkClient` | lwIP sockets |
| `MDNS` | the `mdns` component |
| `EEPROM` | NVS, in the "eeprom" namespace, where the Arduino core keeps it |
| `xTaskCreateUniversal` | `xTaskCreatePinnedToCore` |
| the network events | IDF's Ethernet and IP events, translated into the Arduino's `arduino_event_id_t` and handed to WLED's `WiFiEvent()` |

Two of these are worth calling out, because the Arduino core does them and
nothing else would:

* **The network events.**  The core called WLED's global `WiFiEvent()` when
  the link came up, and WLED does the board's Ethernet bookkeeping there -
  the static address, the hostname, the reconnect.  Without the core there
  would be nobody to call it, so the compatibility layer does what the core
  did.
* **`ETH.config()`.**  WLED asks for a static address with it, and passes
  `INADDR_NONE` to mean "use DHCP".  The compatibility layer has to
  recognise that and leave the DHCP client alone; setting the address to
  255.255.255.255 and stopping DHCP loses the lease.


Two things are worth calling out:

* **`String` is vendored, not rewritten.**  On ESP32 the core's `F(s)` is not
  the identity - it yields a `const __FlashStringHelper *`, and `String` and
  `Print` have overloads for it.  A hand-rolled `String` would break 2 567
  `F()` call sites and every `ESPAsyncWebServer` call that takes a
  `const String &`.  The core's `WString` is portable C++ with no HAL in it,
  so it is taken as it is (Apache/LGPL, with its headers kept).
* **`Wire` joins the board's bus.**  There is one I2C bus per pin pair on the
  P4, and the display bridge, the I2C scan and the audio codec all sit on it.
  The bus registry moved into `wled_compat` and WLED's `globalI2cBusEnsure()`
  now forwards to it, so `Wire` and the rest of WLED share one bus instead of
  fighting over the pins.

### The web server

Two options:

* keep `ESPAsyncWebServer` and `AsyncTCP`, compiled against the compatibility
  layer;
* replace them with an IDF-native server - `esp_http_server`, wrapped the way
  MoonLight's `PsychicHttp` wraps it.

The first is the lower-risk path: the UI, `/json`, the WebSocket live view and
the XML API keep compiling unchanged, and the Arduino layer that has to exist
anyway (`String`, `Print`, `FS`) is already there for it.

The second removes `AsyncTCP` - a library that speaks raw BSD sockets - from
the build, and it is the one MoonLight's own history points at.  But
`PsychicHttp` is *not* free of the Arduino API either: it includes
`Arduino.h`, `FS.h`, `Print.h` and `MD5Builder.h`.  So switching servers does
not remove the compatibility layer; it adds an API mismatch on top of it, and
it means rewriting the web server, the XML API, the JSON API and the live
view all at once.

So this port keeps `ESPAsyncWebServer` - the "shim the WLED one" half of the
choice - and treats the `esp_http_server` port as the follow-on, once this one
is stable.  When it happens, the shape to follow is MoonLight's: an IDF-native
core behind an Arduino-flavoured API, so that WLED's call sites do not move.

## sdkconfig

The Arduino build passed a lot of IDF options as `-D CONFIG_*` build flags.
Under `framework = espidf` PlatformIO disables its own `custom_sdkconfig`
handling, so all of it moves into `sdkconfig.defaults`, seeded from the
Arduino core's own P4 `sdkconfig` so the silicon settings stay the same.

The Arduino-only options go away: `CONFIG_ARDUINO_RUNNING_CORE`,
`CONFIG_ARDUINO_EVENT_RUNNING_CORE`, `CONFIG_OTA_VERSION_FORCE_SLAVEFW`.
`CONFIG_ASYNC_TCP_RUNNING_CORE` was never an IDF option - it is a plain
`#ifndef` in `AsyncTCP.h` - so it stays a compile definition.

## The things that can go wrong

* **P4 fixes below the Arduino layer.**  The build uses
  `troyhacks/arduino-esp32#feature/esp32p4` and `troyhacks/esp32-arduino-libs`.
  If the P4's Ethernet, SDIO or hosted fixes live in the *IDF* rather than in
  the Arduino layer, a stock IDF will not have them.  This is the first thing
  to check, and the Ethernet link has to be verified before anything is built
  on top of it.
* **The P4's memory layout.**  The silicon changed in rev 3, and the layout
  the bootloader is linked for has to be the one the chip is.  It is the one
  line `CONFIG_ESP32P4_SELECTS_REV_LESS_V3` in `sdkconfig.defaults`, and it
  wants to be flipped when the rev 3 board arrives.  The partition table sits
  between the bootloader and the app, so the bootloader has to fit in the
  gap - which is what `CONFIG_BOOTLOADER_COMPILER_OPTIMIZATION_SIZE`, the
  error-level bootloader log and the skipped deep-sleep validation are for.
  They are the Arduino build's settings, so both builds agree.
* **`-flto`.**  PlatformIO compiles every IDF component with the project's
  flags, and LTO across the whole of IDF is not IDF-clean.  It stays off until
  the port is green.
* **The partition label.**  The filesystem partition is labelled `spiffs`,
  because that is the label the Arduino build mounts by and the label is what
  finds the partition.  Renaming it would orphan the data on every deployed
  board.  The table itself is WLED's own -
  `tools/WLED_ESP32_8MB_1500KB_FS.csv` - and both builds use it, so a board
  can be flashed with either and keep its data.
* **The environment macros.**  `AsyncTCP` only includes `IPAddress.h` under
  `#ifdef ARDUINO`, and `ESPAsyncWebServer` only recognises the ESP32 under
  `#ifdef ESP32`.  The Arduino core is gone, but the macros still decide which
  code path those libraries take, so they are defined explicitly.
* **`esp32-hal.h` has to stay C.**  `wled00/pin_manager.h` includes it from
  inside an `extern "C"` block.  The Arduino core's version is a C header;
  ours has to be too, or the standard library's templates come out with C
  linkage and every `std::list` in the web server goes missing with them.
* **The project directory is on the include line.**  A stray file in the
  repository root can shadow a standard header - an empty file called `list`
  was picked up by `#include <list>` and took the web server's `std::list`
  with it.
* **The partition table comes from the board.**  The ESP-IDF builder reads
  `build.partitions` from the board JSON, not `board_build.partitions` from
  the environment.  The stock P4 board would have used IDF's one-megabyte
  single-app table, so there is a board of our own now.
* **The console.**  The Arduino core and the IDF both want the
  USB-Serial-JTAG peripheral, and two drivers on one peripheral fight over the
  same FIFOs.  WLED's console already handles this by uninstalling the IDF
  driver first; in the pure build the firmware owns the peripheral outright.
* **"No static address" is `INADDR_NONE`.**  WLED asks for a static address
  with `ETH.config()`, and passes `INADDR_NONE` to mean "use DHCP".  The
  compatibility layer has to recognise that and leave the DHCP client alone -
  setting the address to 255.255.255.255 and stopping DHCP loses the lease.
* **The generated linker scripts go stale.**  PlatformIO's rules for the
  memory and sections scripts depend on the *source* script, not on the
  sdkconfig, so a configuration change does not regenerate them.  When the
  P4's layout changes, the generated `memory.ld` has to be deleted (and the
  build cache entry with it) or the old layout is linked in.
* **A component's `CMakeLists.txt` does not trigger a CMake re-run.**  The
  espidf builder re-runs CMake only when the *project's* `CMakeLists.txt`
  files change - a component's is not watched.  So adding a component, or
  changing what one is made of, leaves the codemodel stale and the build goes
  on looking for the sources where they used to be ("Source ... not found,
  needed by target").  `pio-scripts/touch_cmake.py` touches the app
  component's `CMakeLists.txt` when a component's is newer than the CMake
  cache, which is the condition the builder checks for.
* **Adding an environment costs a full rebuild of every environment.**
  Before the build PlatformIO compares a checksum of the project
  configuration with the one in `.pio/build/project.checksum`, and if they
  differ it deletes the whole build tree.  So a new env in `platformio.ini`,
  or one changed `extra_scripts` line, throws away every environment's
  objects.  Do the environment changes in one go, and expect the rebuild.
* **The watchdog watches both cores.**  WLED's `enableWatchdog()`
  reconfigures the task watchdog to watch the idle task on every core.  The
  AudioReactive's analysis task lives on the second core, so the watchdog's
  idle check on that core has to be off - which is how the Arduino build has
  it.  With the check on, the board resets itself every half minute.
* **The USB console's buffer.**  The console's own ring buffer holds the
  USB-Serial-JTAG packets between two reads, and its head has to move.  If it
  does not, the count of the bytes waiting comes out as the whole buffer, the
  console reads stale bytes, and a stray `t` among them runs the
  AudioReactive's self-test over and over.
* **The USB host's hub support.**  The Arduino build has
  `CONFIG_USB_HOST_HUBS_SUPPORTED=y`; the IDF build did not, and the option
  is off by default.  Without it the host does not initialise a hub
  ("External Hubs support disabled, Hub device was not initialized"), so
  everything behind the hub is invisible - the F1 was plugged in, the hub
  enumerated as an unknown device, and the F1 never appeared at all.  The
  FIFO bias is the other way round: the Arduino build uses "Periodic OUT",
  but WLED's own USB host code insists on "Balanced" and says so
  (`wled.cpp`).
* **The USB host's enumeration filter rejects everything.**  With
  `CONFIG_USB_HOST_ENABLE_ENUM_FILTER_CALLBACK=y` and no callback registered,
  the IDF's enumeration driver takes the configuration descriptor only if a
  filter says so - and it defaults to "no":

  ```c
  bool enum_proceed = false;
  if (p_enum_driver->constant.enum_filter_cb) {
      enum_proceed = p_enum_driver->constant.enum_filter_cb(dev_desc, &bConfigurationValue);
  }
  if (!enum_proceed) {
      ESP_LOGW(ENUM_TAG, "[%d:%d] Abort request of enumeration process (%#x:%#x)", ...);
  ```

  Nothing in WLED registers a callback, so **every** device was rejected -
  the HID controller, the deck, the hub - and the log line reads like the
  device giving up when it is the host doing it.  The option is off.
  Turning an option off in the per-env defaults means writing it out as
  `# CONFIG_... is not set`: the defaults are applied *over* the resolved
  sdkconfig, and a value that is simply absent from them keeps whatever the
  resolved file says.
* **`uart_set_pin()` takes the transmit pin first.**  The IDF's order is
  `uart_set_pin(uart, tx, rx, rts, cts)`, and the Arduino core's `begin()`
  takes them the other way round (`rx, tx`).  Passing the compatibility
  layer's arguments straight through swapped them - and on the P4 that is not
  a mistake the UART can absorb.  UART0's pins are fixed by the IOMUX, so the
  swap left GPIO 37 driving the UART's transmit line *and* routing that same
  pad back into its receive line: **the chip read back everything it
  printed.**  The console then executed its own log as commands - every line
  that began with a command letter became one - which is how "RTA trim band
  1 ..." became a reboot and "the display is in the fixed window ..." became
  a window command.  The Arduino core routes the pins itself and never calls
  `uart_set_pin()` at all, so it never had the chance to get this wrong.
* **`dtostrf()`'s width is a field width, not a buffer size.**  The core's
  `dtostrf(value, width, precision, buffer)` pads the result to at least
  `width` characters and the buffer has to hold `width + 1` of them.  The
  platform layer's copy is the core's own code, because the rounding is part
  of the contract as well: `print(2.8, 1)` is "2.8" and not "2.9", since 2.85
  is not exactly representable.  A `snprintf()` with the width as the buffer
  size truncates instead of padding, and that is not a small difference: the
  gamma correction value came out as "2.", the browser refused that as a
  number, and the `required` field on the LED settings page was left empty -
  which stopped the **whole form** from being submitted.
* **The SD card and the hosted coprocessor share the SDMMC controller, and
  they must not share its slot.**  The P4 has one SDMMC controller with two
  slots: slot 0 sits on the fixed IOMUX pins (39 to 44 - the SD card's own
  pins), and slot 1 goes through the GPIO matrix and is where the C6's
  SDIO link lives (pins 14 to 19).  The card was put on slot 1, because the
  test for it read `CONFIG_ESP_HOSTED_SDIO_SLOT` - a name esp-hosted 3.x no
  longer defines (it is `CONFIG_ESP_HOSTED_HOST_SDIO_SLOT` now), and a name
  that is not defined counts as 0 in a `#if`.  So the card's first mount
  attempt found the slot taken ("slot is not available"), and the cleanup of
  that failed attempt deinitialized *that* slot - which was the
  coprocessor's.  From then on the coprocessor's traffic went out of the
  card's pins, where nobody answers it: every SDIO write timed out and the
  transport gave up with an `abort()` ("Unrecoverable host sdio state" ->
  "TRANSPORT_FAILURE: forcing host reset").  The card belongs on slot 0.


## The hosted coprocessor's firmware

The P4 has no radio of its own: its Wi-Fi is on a coprocessor on the board -
the C6 - and the two talk over SDIO.  Both sides of that link are the
ESP-Hosted component, and they have to be the same version of it: the host
speaks RPC v2 over the link, and the coprocessor has to answer in that
dialect.

So the coprocessor's firmware is built here too, out of the component the
P4's own build resolved - `managed_components/espressif__esp_hosted`, the
directory the component manager put there.  The build is in `cp_firmware/`,
a plain ESP-IDF project, and it takes the component with an
`override_path` in its manifest:

```yaml
dependencies:
  espressif/esp_hosted:
    override_path: "../../managed_components/espressif__esp_hosted"
```

An overriding component is not copied and not linked into the managed
components: the component manager builds from the directory itself and
re-reads it every time.  So "whatever version of ESP-Hosted we have in
managed_modules at the time" is not a rule to keep in step - it is what
happens.

**Why not a PlatformIO environment of its own.**  A second environment in
this project would share the project's `dependencies.lock` and
`managed_components` with the P4's build, and the two have different
dependency sets: the coprocessor needs none of the P4's display drivers
and the P4 needs none of the coprocessor's.  Whichever environment ran
last would leave the other one re-resolving its components - which means
downloading them again, and the build stops working offline.  A project of
its own keeps the two apart, and the one thing they share - the component
- is shared by path.

**The build.**  `pio-scripts/build_cp_firmware.py` runs it as a `pre:`
script of the P4's environments, so it is part of the build:

```
cmake -S cp_firmware -B cp_firmware/build -G Ninja -DIDF_TARGET=esp32c6 ...
ninja -C cp_firmware/build network_adapter.elf
```

It is a target of its own as well - `pio run -t build_cp_firmware` - and
that is what PlatformIO's IDE menu lists, under "Custom": *Build
Coprocessor Firmware*.  It is the same build, for when the coprocessor's
firmware is what changed and the P4's is not.

The IDF, the toolchain and the IDF's own Python (the one with Kconfig's
kconfgen and the component manager in it) all come from the PlatformIO
installation, so nothing else has to be installed.  The image is made
afterwards, with PlatformIO's esptool: the IDF makes its images with
esptool too, and its Python environment does not have esptool in it -
PlatformIO keeps esptool in its own.

The image lands in `build_output/firmware/network_adapter_<version>.bin`,
next to the P4's own firmware.  It is deliberately not put into the
filesystem image: the image is built from the same directory for both
builds, the Arduino build has no coprocessor to update, and the
filesystem has no room for it anyway - the P4's filesystem partition is
1.5 MB and the coprocessor's image is 1.16 MB of it.

**How the board gets it.**  The board finds the file in its LittleFS at
boot and pushes it to the coprocessor over the hosted link (see
`wled00/ota_littlefs.cpp`), and deletes it afterwards.  It gets there
through the board's own file manager: the filesystem of a running board
holds the configuration and the presets and little else, so there is
room for it.  (The filesystem *image* cannot carry it - that build fails
with `LFS_ERR_NOSPC`, and it fails without the coprocessor's image too,
because the web interface's files do not fit either.  That is not this
build's problem - the IDF build has the web interface *in the
application* (`html_ui.h`), not in the filesystem - but the filesystem
image is built from the same directory for both builds, so it is worth
knowing.)

The version in the name is the version of the component the image was
built from, and it is also the version the image carries - the P4
compares the version in the image with the version the coprocessor
reports, and the two have to be the same string or the P4 pushes the
image over and over again.

A failure here does not stop the P4's build: the coprocessor's image is
an extra, and a build that stopped would leave no firmware at all.  Put
`build_cp_firmware = strict` in the environment to have it stop the
build instead.



## The ESP32-S3 - the port on an older chip

The S3 is the oldest chip in this tree, and the first one that is not a
P4-class part: a plain Xtensa dual core at 240 MHz, with a radio of its
own, a USB OTG, and an **octal** PSRAM on the same SPI bus as the flash.
It is here to answer a question - does the port work on a chip that was
not designed for it - and it does: `platformio/idf/esp32s3.ini`,
`sdkconfig.esp32s3_idf.defaults` and
`boards/esp32-s3-devkitc-1-idf.json` are all there, and the board comes
up with the web interface, the Wi-Fi and the LED bus.

What the chip needed:

* **A toolchain of its own.**  The P4 and the S31 are RISC-V and use the
  `toolchain-riscv32-esp`; the S3 is Xtensa and uses the unified
  `toolchain-xtensa-esp-elf`.  That package is a 408 MB download, and
  PlatformIO's downloader gave up on it at 10% while reporting success -
  so the toolchain was fetched by hand and unpacked the way PlatformIO
  unpacks it (one directory level stripped).  The `esptoolpy` package
  broke the same way, and it took the bootloader image step with it:
  the IDF's build calls `esptool` from the PlatformIO virtualenv, and
  the module was gone.
* **A PSRAM speed of its own.**  The shared `sdkconfig.defaults` asks for
  200 MHz, which the P4 and the S31 have and the S3 does not - the S3's
  choices are 120, 80 and 40 MHz, and 80 is the right one (the PSRAM
  shares the SPI bus with the flash).  The speed moved out of the shared
  file and into the two chips that have it.
* **A pin count.**  The pin manager's table had the P4's, the S31's and
  the C5's, and nothing for the S3 - so the S3 joined the P4's, which is
  the number it had before the P4 changed it.
* **A bus pin array.**  The widest one is the Parallel IO block's (sixteen
  pins on the P4 and the S31).  The S3 has no Parallel IO block, so the
  array is now sized by a WLED-level macro: the Parallel IO width where
  there is one, and eight where there is not.
* **The Arduino API the compat layer does not have.**  The S3 has a touch
  sensor, and the button code asks for `touchRead()` on the chips that
  are not RISC-V - so the compat layer grew one, over the IDF's own
  touch driver, with the same defaults the IDF's example uses.  The
  flash mode is now read from the IDF too (`esp_flash_is_quad_mode`),
  so `/json/info` reports "QIO" instead of the hardcoded value it had.
* **A NeoPixelBus patch.**  The library's LCD method is guarded by
  "`CONFIG_IDF_TARGET_ESP32S3` and nothing else", so the S3 is the only
  chip that compiles it - and it calls the GDMA driver the way IDF 5.x
  had it, with one argument instead of two.
  `pio-scripts/patch_nexpixelbus_s3.py` adds the argument back.

The **AudioReactive** is compiled in but not enabled: the auto-playlist
usermod reads its numbers, so it has to be there, but the I2S pins are a
property of the board and almost no S3 board has an audio codec on it.
The **Ethernet** of an S3 is SPI - a W5500 module - because the boards
that have one have a W5500 on them, and the chip's own MAC has no PHY
on any of them.  The S3 build has no W5500 fitted.

### The Arduino core is an IDF component

There is a `espressif/arduino-esp32` component in the registry: **the
Arduino core itself**, as an IDF component.  Version 4.0.0 covers every
chip in this tree - the ESP32, the S2, the S3, the C3, the C5, the C6,
the H2, the P4 and the S31 - and it carries the libraries the Arduino
core has, `Ethernet` among them.

That is worth knowing, because it is what the compat layer
(`components/wled_compat`) and the platform layer
(`components/wled_platform`) stand in for.  The shim exists because
there was no Arduino core to link against under IDF; with the core as a
component, the real `ETH` class brings the real PHY drivers (the S31's
YT8531 among them), the real `touchRead`, and the real peripherals -
and a few thousand lines of shim could go.

It is not a small change: the core's own CMake, its variants and its
libraries have their own opinions about the build, and the port's
platform layer does things the core does not (the filesystem, the IP
address class, the console).  But the direction is there, and it is
worth an afternoon of looking at before the shim grows any further.


## The S31's Ethernet

The ESP32-S31-Function-CoreBoard-1 has a **gigabit** PHY on it - a YT8531DC
- and it is wired to the chip's **RGMII** interface, not the RMII one the P4
uses.  So the Ethernet is a different piece of hardware from the P4's, and it
takes a different set of pins:

| signal | GPIO | signal | GPIO |
| --- | --- | --- | --- |
| MDC | 5 | TXD0-3 | 8-11 |
| MDIO | 6 | TX_CTL | 12 |
| PHY power/reset | 7 | TX_CLK | 13 |
| | | RX_CLK | 14 |
| | | RX_CTL | 15 |
| | | RXD3-0 | 16-19 |

The PHY drives the RX and the TX clock, and it is the source of the 50 MHz
reference, so the chip's own reference clock pin is not used.  The PHY's
driver is the registry component `espressif/yt8531` (the IP101, the P4's,
left the IDF in 6.0 the same way).

Two things are worth knowing, because both of them fail in a way that does
not say what is wrong:

* **The RGMII TX clock comes from the APLL, not from the MPLL.**  The TX
  clock has to be a multiple of 125 MHz, and the only clock that can do
  that without the Wi-Fi in the way is the APLL - whose top is 125 MHz,
  exactly the gigabit RGMII clock.  The MPLL is the Wi-Fi's (it runs at
  400 MHz), and the two cannot share it: with the default
  `CONFIG_ETH_EMAC_RGMII_TX_CLK_SRC_AUTO` the driver picks the MPLL, finds
  it occupied, and gives up with

  ```
  E (2784) esp.emac: emac_set_freq_ref_out_clock(267): EMAC out frequency
      cannot be used. It would work at an unusable frequency 133333333 Hz
  ```

  So `CONFIG_ETH_EMAC_RGMII_TX_CLK_SRC_APLL=y` is in the S31's sdkconfig
  file.  The I2S (the AudioReactive) runs off the XTAL, so the APLL is
  free for the MAC.
* **The Ethernet's event handler has to be registered before the driver is
  started.**  The link can come up in the same tick as `esp_eth_start()`,
  and the event is then missed - the link comes up, the DHCP client never
  starts, and there is nothing in the log to say why.

The PHY also needs its RGMII clock delays set: about 2 ns on the RX clock
(the coarse stage) and about 2 ns on the TX clock (13 steps of 150 ps).
The Arduino core sets the same delays on this board, through the driver's
`YT8531_ETH_CMD_S_RGMII_CLK_DELAY` ioctl.

The S31 has a radio of its own, so the Wi-Fi and the Ethernet coexist
without a hosted coprocessor in the way.  `WLED_USE_ETHERNET_ONLY` is still
available as an option, but it is not what this board wants - unlike the P4,
where the SDIO link to the C6 is the price of the Wi-Fi.

The link speed is in the info page, next to the Wi-Fi's details:
`/json/info` carries it under `network.ethernet.speed` (1000, 100 or 10).


## The rev 3 environment

The ESP32-P4 came in two silicon revisions: the "ES pre rev.300" chip and the
rev 3 (the board reports `revision v3.2`).  They are **not** the same silicon
under a different label - the SRAM map changed, and ESP-IDF's support for the
two is mutually exclusive.  `CONFIG_ESP32P4_SELECTS_REV_LESS_V3` is the switch,
and it is off by default.

So the rev 3 needs its own environment, and it differs in three places:

| what | where | why |
| --- | --- | --- |
| `chip_variant` | `boards/esp32-p4-evboard-wled-idf-rev3.json` | the builder picks the **bootloader's** linker script from the board's chip variant, not from Kconfig: `chip_variant: esp32p4` gets `bootloader.rev3.ld`, `esp32p4_es` gets the old `bootloader.ld` |
| the sdkconfig delta | `sdkconfig.esp32p4_idf_rev3.defaults` | `CONFIG_ESP32P4_SELECTS_REV_LESS_V3` off is what puts the **application** on the rev 3 memory map - the IDF's own `memory.ld.in` switches on it, and `pio-scripts/env_sdkconfig.py` puts the file after the shared `sdkconfig.defaults`, so the shared settings still apply |
| the partition table | the board JSON | the same WLED table, so a board can be flashed with either build and keep its data |

The board JSON is a copy of the rev 1 one with `chip_variant` changed.  That one
field is what picks the script the bootloader is linked for; leaving it as
`esp32p4_es` links the rev 3 bootloader with the old script, and the board dies
before the application starts.

One thing the rev 3 does not do by itself, and the application has to do:

* **PSRAM.**  Espressif's own rev 3 defconfig leaves `CONFIG_SPIRAM_BOOT_INIT`
  off, and ESP-IDF only registers the PSRAM with the heap allocator when that
  flag is set.  So the application calls `esp_psram_init()` and
  `esp_psram_extram_add_to_heap_allocator()` itself (see `wled_idf.cpp`).
  Without it the board reports 33.5 MB of PSRAM it cannot allocate from.

### The variants

The firmware has three network variants, and they are two defines:

| variant | `WLED_USE_ETHERNET` | `WLED_USE_ETHERNET_ONLY` |
| --- | --- | --- |
| WiFi | - | - |
| Ethernet only | yes | yes |
| Ethernet and WiFi | yes | - |

The IDF environments share their flags in `esp32p4_idf_flags` in
`platformio/idf/esp32p4.ini`, so a variant is a set of flags over that
section - the same way `esp32p4_idf_hidctl` adds one usermod to it.  The
defines are not in the shared section yet, because the Ethernet-only build is
the one the board wants.

### The bundle

`pio-scripts/make_bundle.py` collects the four images, the factory image, the
flashing script, the notes and the checksums into `build_output/bundle-<env>/`,
and zips it, so the result can be handed to someone else as it is:

```
pio run -e esp32p4_idf_rev3
python pio-scripts/make_bundle.py esp32p4_idf_rev3
```

The script is a `post:` script of the four IDF environments, so the target
exists and the bundle can be made with the build:

```
pio run -e esp32p4_idf_rev3 -t make_bundle
```

It knows the four pure-IDF environments - `esp32p4_idf`, `esp32p4_idf_rev3`,
`esp32s31_idf` and `esp32s3_idf` - and what differs between them:

| environment | chip | bootloader | what is special |
| --- | --- | --- | --- |
| `esp32p4_idf` | ESP32-P4 (the older chip) | 0x2000 | the script refuses the rev 3 board |
| `esp32p4_idf_rev3` | ESP32-P4 rev 3 | 0x2000 | the script refuses the older board |
| `esp32s31_idf` | ESP32-S31 | 0x2000 | the script writes with `--no-stub` |
| `esp32s3_idf` | ESP32-S3 | 0x0 | its ROM looks for the bootloader at 0x0 |

The offsets are not hard-wired: the bootloader comes from the chip's
`CONFIG_BOOTLOADER_OFFSET_IN_FLASH`, the partition table from the
environment's `CONFIG_PARTITION_TABLE_OFFSET`, and the application and the OTA
data from the partition table the environment names.  The S3 is the odd one
out - its ROM looks for the bootloader at 0x0, not at 0x2000.

The flashing script and the notes are written from one template each -
`tools/flash_template.bat` and `tools/README-flash-template.txt` - with the
values of the environment filled in, so there is one text to keep correct and
not four.  A template can hold a block that only some environments get
(`<<REV3>> ... <<END>>`), and that is how the rev 3 check and the S31's
`--no-stub` stay out of the other bundles.

The bundle is self-sufficient on Windows: it carries Espressif's `esptool.exe`
(the official build for Windows, fetched once into `tools/.cache/`), the notes
as plain text (`README.txt` - Windows does not know what to do with a `.md`),
and the script that finds the board, checks that it is the right chip, and
flashes it.  Whoever gets it needs no Python, no installation and no network.

The one command that flashes the whole thing is

```
esptool --chip esp32p4 --port COM4 write_flash 0x0 firmware.factory.bin
```

The P4's ROM looks for its bootloader at **0x2000**, not at 0x0 - so the
bootloader must not be written at 0x0 when the files are flashed one at a time.

The P4 bundles carry the coprocessor's firmware (`network_adapter*.bin`) as
well.  It is **not** flashed by the bundle - the flash script writes the P4's
own image and nothing else - but it travels with it, for the case where the
coprocessor on the board is older than the firmware that goes with it.  The
board pushes it to the coprocessor itself, over the hosted link, at the next
start.

## Verifying

The loop is the established one: build, kill the monitor, flash to COM4, then
read `/json/ar` and the info page.

The monitor must not assert DTR - a DTR falling edge resets the P4, and
Windows drops DTR when the port closes.  A board that stops answering is
wedged and needs a power cycle; DTR will not bring it back.

The parity gate is `/json`: the Arduino build and the IDF build, on the same
board with the same configuration, have to produce the same document.
