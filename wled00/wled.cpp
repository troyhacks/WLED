#define WLED_DEFINE_GLOBAL_VARS //only in one source file, wled.cpp!
static const char *TAG = "WLED";
#include "wled.h"
#include "wled_ethernet.h"
#include <Arduino.h>
#if defined(WLED_BUILD_IDF) && defined(CONFIG_ETH_USE_ESP32_EMAC) && defined(CONFIG_IDF_TARGET_ESP32P4)
  // The IP101 PHY driver left ESP-IDF in 6.0 - it is the registry component
  // espressif/ip101 now, and this is the header that declares it.  The
  // Arduino build still has the driver inside the IDF, so it does not need
  // this.  The PHY on the P4's board is an IP101.
  #include "esp_eth_phy_ip101.h"
#endif
#if defined(WLED_BUILD_IDF) && defined(CONFIG_ETH_USE_ESP32_EMAC) && defined(CONFIG_IDF_TARGET_ESP32S31)
  // Same story for the S31's board: its PHY is a YT8531DC, and its driver
  // is the registry component espressif/yt8531.
  #include "esp_eth_phy_yt8531.h"
#endif
#if !defined(CONFIG_SLAVE_SOC_WIFI_HE_SUPPORT)
  #define CONFIG_SLAVE_SOC_WIFI_HE_SUPPORT 0
#endif
#if defined(CONFIG_IDF_TARGET_ESP32P4)
  #include "esp_ldo_regulator.h" // ESP32-P4 for higher GPIOS.
  esp_ldo_channel_handle_t ldo2 = NULL;
  esp_ldo_channel_handle_t ldo3 = NULL;
  // ESP32-P4 Board Log
  // ESP-ROM:esp32p4-eco2-20240710 // WaveShare Nano
  // ESP-ROM:esp32p4-eco2-20240710 // WaveShare P4 Module Dev Kit (4 USB-A ports, custom module)
  // ESP-ROM:esp32p4-eco2-20240710 // WaveShare Big Round Display Thingy
  // ESP-ROM:esp32p4-eco2-20240710 // WaveShare ESP32-P4-86-Panel-ETH-PRO
  // ESP-ROM:esp32p4-eco1-20240205 // Espressif EV
  // ESP-ROM:esp32p4-eco2-20240710 // Wireless Tag Fancy C5 board that's weird.
  // 
#endif
// The USB host.
//
// The block is the P4's for now, and the ESP32-S31 is left out of it: the
// mass storage part of the host (the SD card over USB) is a component of
// its own - espressif/usb_host_msc - and that component does not list the
// S31 among the chips it supports, so the headers here (usb/msc_host_vfs.h
// and the handle type in the message header) do not exist for it.
//
// The USB host stack itself does know the S31 (espressif/usb lists it), so
// the control surfaces - the MIDI and the HID usermods - can be brought
// back for it as soon as the mass storage part is separated out.
#if defined(SOC_USB_OTG_SUPPORTED) && !defined(CONFIG_IDF_TARGET_ESP32S31)
  #ifndef CONFIG_USB_HOST_HW_BUFFER_BIAS_BALANCED
    #error "USB Hardware Buffer Bias must be set to 'Balanced' via USB-OTG or CONFIG_USB_HOST_HW_BUFFER_BIAS_BALANCED=y."
    // This is likely to be fixed later.
    // You could also comment out the #error and try (untested):
    #undef CONFIG_USB_HOST_HW_BUFFER_BIAS_IN
    #undef CONFIG_USB_HOST_HW_BUFFER_BIAS_PERIODIC_OUT
    #define CONFIG_USB_HOST_HW_BUFFER_BIAS_BALANCED 1
  #endif
  #include <dirent.h>
  #include "usb/usb_host.h"
  #include "usb/msc_host_vfs.h"
  #include "hal/usb_dwc_ll.h"
  #include "esp_private/usb_phy.h"
  #include "ImageCacheManager.h"
  #include "wled_hdmi.h"

  #ifdef USERMOD_MIDI_USB
    #include "../usermods/usermod_v3_midi/midi_usb_host.h"
    // Pull in the full MidiUsermod class definition so background_loop_nonblocking
    // can call handleIncomingMidi() / setConnected() through midiUsermodPtr.
    // (wled.h only forward-declares it to keep the include light.)
    #include "../usermods/usermod_v3_midi/usermod_v3_midi.h"
    // midi_usb_host.cpp provides the USB Host client implementation. The
    // WLED build_src_filter only scans wled00/, so this .cpp is pulled in
    // here (gated by USERMOD_MIDI_USB so it never ships on non-MIDI builds).
    // All definitions are `static` so there's no ODR risk.
    #include "../usermods/usermod_v3_midi/midi_usb_host.cpp"
  #endif

  #ifdef USERMOD_HIDCTL_USB
    // Same arrangement again: the generic HID control-surface client claims
    // the HID interface (USB class 3) of a device one of the loaded
    // profiles wants, and posts the raw reports to the app queue.
    #include "../usermods/usermod_v3_hidctl/usermod_v3_hidctl.h"
    #include "../usermods/usermod_v3_hidctl/hid_usb_host.cpp"
  #endif

  #define MNT_PATH "/usb"     // Base mount path prefix, devices will be mounted as /usb0, /usb1, /usb2...
  #define MAX_MSC_DEVICES  CONFIG_FATFS_VOLUME_COUNT 

  #include "esp_vfs_fat.h"
  #include "sdmmc_cmd.h"
  #include "driver/sdmmc_host.h"
  #include "driver/gpio.h"
  #include "esp_log.h"
  #include <sys/stat.h>
  // SOC_SDMMC_HOST_SUPPORTED needs to be checked for SDMMC cards support.
  
  #define MOUNT_POINT "/sdcard"
  #define SD_POWER_PIN GPIO_NUM_45

  static sdmmc_card_t* card = NULL;
  #if defined(CONFIG_IDF_TARGET_ESP32P4)
  // The SD card's P-FET source is the P4's internal LDO4 (VO4).  LDO4 has to
  // be held before the P-FET is switched, or the card gets no power at all and
  // the mount fails with "sdmmc_init_ocr ... 0x107".
  //
  // Who holds LDO4 depends on the board: on the plain build wled.cpp takes it
  // (channels 3 and 4 at 3.3 V), while on the HDMI build the DSI PHY takes
  // channel 3 and channel 4 is left to nobody.  So take it only when it is
  // free, and give it back only when it was ours.
  static esp_ldo_channel_handle_t sd_ldo = NULL;
  static bool sd_ldo_ours = false;
  #endif

  // The bus the card is tried with, in the order it is tried.
  //
  // The fast one comes first: four data lines at 40 MHz.  That is what the
  // card does on the older chip, and it is what it will do here when it can.
  //
  // The rev 3's silicon is pickier.  There the card powers up, identifies
  // itself as an SD card, and answers over one data line - and then the
  // first transfer over four lines fails with a data error:
  //
  //   sdmmc_sd: sdmmc_init_sd_ssr: sdmmc_send_cmd returned 0xffffffff
  //
  // which is the 512-byte status read, the first bulk transfer in the card's
  // bring-up.  So there are slower ways to try, and the card is mounted with
  // the first one that works.  The console says which one that was.
  //
  // On that silicon the one-line way comes first, because a bus that
  // *fails* is not free.  The SDMMC controller is shared with the hosted
  // coprocessor's SDIO transport, and a failed transfer is not a quiet
  // thing: the driver resets the controller's FIFO and stops its DMA, and
  // the two slots share that FIFO and those descriptors.  Three failed
  // four-line attempts is three rounds of that - with the coprocessor's
  // link live on the other slot.  The one-line way is the one that works
  // here anyway, so it is tried first and the four-line ways stay as the
  // fallback for a card that does not answer over one line.
  //
  // And the clock is the transport's clock - 40 MHz - on both.  The P4's
  // SDMMC has one host clock divider for the whole controller (the slots
  // have their own card dividers and their own clock gates, but the host
  // divider is one register), and the driver re-applies a slot's clock
  // before every transaction when the running clock is not the one that
  // slot asked for.  So a card at 20 MHz and a transport at 40 MHz take
  // the controller's clock from each other, thousands of times over a
  // preload - and the clock that moves is the coprocessor's SDIO clock
  // too, switched under it while it is sending frames.  The same clock
  // for both leaves the divider alone.
  struct sd_bus_t {
    uint8_t width;        // data lines
    uint32_t freq_khz;    // the clock
    const char* what;
  };
  #if defined(CONFIG_ESP32P4_SELECTS_REV_LESS_V3) && CONFIG_ESP32P4_SELECTS_REV_LESS_V3
    // The older silicon: the card does four lines, so the fast one is first.
    static const sd_bus_t sd_buses[] = {
      {4, SDMMC_FREQ_HIGHSPEED, "4-bit at 40 MHz"},
      {4, SDMMC_FREQ_DEFAULT,   "4-bit at 20 MHz"},
      {4, 10000,                "4-bit at 10 MHz"},
      {1, SDMMC_FREQ_HIGHSPEED, "1-bit at 40 MHz"},
      {1, SDMMC_FREQ_DEFAULT,   "1-bit at 20 MHz"},
      {1, SDMMC_FREQ_PROBING,   "1-bit at 400 kHz"},
    };
  #else
    // The rev 3: one line, at the transport's clock.
    static const sd_bus_t sd_buses[] = {
      {1, SDMMC_FREQ_HIGHSPEED, "1-bit at 40 MHz"},
      {1, SDMMC_FREQ_DEFAULT,   "1-bit at 20 MHz"},
      {4, SDMMC_FREQ_HIGHSPEED, "4-bit at 40 MHz"},
      {4, SDMMC_FREQ_DEFAULT,   "4-bit at 20 MHz"},
      {4, 10000,                "4-bit at 10 MHz"},
      {1, SDMMC_FREQ_PROBING,   "1-bit at 400 kHz"},
    };
  #endif

  static void sdcard_power_on(void) {
    #if defined(CONFIG_IDF_TARGET_ESP32P4)
    if (!sd_ldo) {
      esp_ldo_channel_config_t ldo_cfg = {
        .chan_id = 4,
        .voltage_mv = 3300,
        .flags = { .adjustable = 1, .owned_by_hw = 0, .bypass = 0 }
      };
      if (esp_ldo_acquire_channel(&ldo_cfg, &sd_ldo) == ESP_OK && sd_ldo) {
        sd_ldo_ours = true;   // the rail was free - we hold it now
      } else {
        sd_ldo = NULL;         // somebody else holds it: the rail is up, fine
      }
    }
    #endif
    gpio_config_t io_conf = {
        .pin_bit_mask = (1ULL << SD_POWER_PIN),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
    };
    gpio_config(&io_conf);
    gpio_set_level(SD_POWER_PIN, 0);  // P-FET: low = on
    vTaskDelay(pdMS_TO_TICKS(50));    // let power stabilize
  }

  static void sdcard_power_off(void) {
    gpio_set_level(SD_POWER_PIN, 1);  // P-FET: high = off
    #if defined(CONFIG_IDF_TARGET_ESP32P4)
    if (sd_ldo_ours && sd_ldo) {
      esp_ldo_release_channel(sd_ldo);
      sd_ldo = NULL;
      sd_ldo_ours = false;
    }
    #endif
  }

  // The bus the card is tried with, in the order it is tried: see sd_buses
  // above.
  esp_err_t mount_sdcard(void) {
    esp_vfs_fat_sdmmc_mount_config_t mount_config = {
        .format_if_mount_failed = false,
        .max_files = 5,
        .allocation_unit_size = 16 * 1024
    };

    // The SDMMC driver says what went wrong at DEBUG level - the status
    // register with the exact error bits in it - and that is the only place
    // that has them.  The strings have to be in the binary for that
    // (CONFIG_LOG_MAXIMUM_LEVEL_DEBUG), so the levels are set here rather
    // than globally.
    static const char* const sd_log_tags[] = {"sdmmc_host", "sdmmc_sd", "sdmmc", "vfs_fat_sdmmc"};
    for (const char* tag : sd_log_tags) {
      esp_log_level_set(tag, ESP_LOG_DEBUG);
    }

    esp_err_t ret = ESP_FAIL;

    // Which slot the hosted coprocessor's SDIO transport took.  The card
    // and the coprocessor must not share the slot.
    //
    // The symbol that says which slot esp-hosted took is
    // CONFIG_ESP_HOSTED_HOST_SDIO_SLOT.  The old name
    // (CONFIG_ESP_HOSTED_SDIO_SLOT) does not exist any more - and a name
    // that is not defined counts as 0 in a #if, which is what put the card
    // on esp-hosted's slot.
    //
    // The card is on slot 0: the P4's fixed IOMUX pins 39 to 44, which is
    // where the card is wired.  esp-hosted takes slot 1, whose pins are
    // configurable (14 to 19 on this board).  This is the arrangement the
    // ESP-Hosted "host and SD card on one controller" example uses.
    #if defined(CONFIG_ESP_HOSTED_HOST_SDIO_SLOT) && (CONFIG_ESP_HOSTED_HOST_SDIO_SLOT == 0)
      const int card_slot = SDMMC_HOST_SLOT_1;
    #else
      const int card_slot = SDMMC_HOST_SLOT_0;
    #endif
    #if defined(CONFIG_ESP_HOSTED_HOST_SDIO_SLOT)
      const int cp_sdio_slot = CONFIG_ESP_HOSTED_HOST_SDIO_SLOT;
    #else
      const int cp_sdio_slot = -1;   // no coprocessor on this build
    #endif
    USER_PRINTF("SDMMC: the card takes slot %d, the hosted coprocessor slot %d\n",
                card_slot, cp_sdio_slot);

    for (size_t i = 0; i < sizeof(sd_buses)/sizeof(sd_buses[0]); i++) {
      const sd_bus_t& bus = sd_buses[i];
      card = NULL;
      sdcard_power_on();

      sdmmc_host_t host = SDMMC_HOST_DEFAULT();
      host.max_freq_khz = bus.freq_khz;

      // The card and the hosted coprocessor's SDIO transport share the P4's
      // one SDMMC controller, and they must not share its slot either: the
      // slot is what carries the pins and the bus width.  A card on
      // esp-hosted's slot takes that slot away from it (the failed mount
      // deinitializes the slot it was given, and that is esp-hosted's
      // slot), and from then on the coprocessor's traffic goes out of the
      // card's pins - where nobody answers it.
      host.slot = card_slot;

      sdmmc_slot_config_t slot_config = {
          .clk = GPIO_NUM_43,
          .cmd = GPIO_NUM_44,
          .d0 = GPIO_NUM_39,
          .d1 = GPIO_NUM_40,
          .d2 = GPIO_NUM_41,
          .d3 = GPIO_NUM_42,
          .cd = SDMMC_SLOT_NO_CD,
          .wp = SDMMC_SLOT_NO_WP,
          .width = bus.width,
          .flags = SDMMC_SLOT_FLAG_INTERNAL_PULLUP,
      };

      ret = esp_vfs_fat_sdmmc_mount(MOUNT_POINT, &host, &slot_config, &mount_config, &card);

      if (ret == ESP_OK) {
        sdmmc_card_print_info(stdout, card);
        USER_PRINTF("SD: the card is on %s\n", bus.what);
        USER_PRINTF("Mounted at %s\n", MOUNT_POINT);
        return ESP_OK;
      }

      // The card is power-cycled between the tries: one that has failed a
      // transfer is not always ready for the next one.
      USER_PRINTF("SD: %s failed (%s)\n", bus.what, esp_err_to_name(ret));
      sdcard_power_off();
      card = NULL;
      vTaskDelay(pdMS_TO_TICKS(200));
    }

    USER_PRINTF("Mount failed : %s\n", esp_err_to_name(ret));
    return ret;
  }

  esp_err_t unmount_sdcard(void) {
    if (card == NULL) {
      return ESP_ERR_INVALID_STATE;
    }

    esp_err_t ret = esp_vfs_fat_sdcard_unmount(MOUNT_POINT, card);
    if (ret == ESP_OK) {
      card = NULL;
      sdcard_power_off();
      USER_PRINTLN("Unmounted");
    }
    return ret;
  }

  bool is_sdcard_mounted(void) {
    return card != NULL;
  }

  typedef struct {
    uint8_t usb_addr;                     /*!< USB device address */
    msc_host_device_handle_t msc_device;  /*!< Handle of the MSC device */
    msc_host_vfs_handle_t vfs_handle;     /*!< VFS handle assigned to the MSC device */
  } msc_dev_entry_t;

  static msc_dev_entry_t *msc_devices[MAX_MSC_DEVICES] = {0};

  // Definition of app_queue (declared extern in wled.h). wled_serial.cpp and
  // ws.cpp also touch this for legacy "USB disk arrived" notifications — they
  // get the extern declaration through wled.h.
  QueueHandle_t app_queue;

  // app_message_t (incl. MIDI event IDs) lives in usb_host_messages.h so that
  // midi_usb_host.cpp can build & submit them with the same layout.
  #include "../usermods/usermod_v3_midi/usb_host_messages.h"

  static inline int find_free_slot(void)
  {
    for (int i = 0; i < MAX_MSC_DEVICES; i++) {
      if (msc_devices[i] == NULL) {
        return i;
      }
    }
    return -1;
  }

  static esp_err_t allocate_new_msc_device(const app_message_t *msg, int *out_slot)
  {
      int slot = find_free_slot();
      if (slot < 0) {
          ESP_LOGE(TAG, "No free slots for new MSC device (max %d)", MAX_MSC_DEVICES);
          return ESP_ERR_NOT_FOUND;
      }

      msc_devices[slot] = (msc_dev_entry_t *)calloc(1, sizeof(msc_dev_entry_t));

      if (!msc_devices[slot]) {
          ESP_LOGE(TAG, "Failed to allocate memory for new MSC device entry");
          return ESP_ERR_NO_MEM;
      }
      esp_err_t err = msc_host_install_device(msg->data.new_dev_address, &msc_devices[slot]->msc_device);
      if (err != ESP_OK) {
          ESP_LOGE(TAG, "msc_host_install_device failed: %s", esp_err_to_name(err));
          free(msc_devices[slot]);
          msc_devices[slot] = NULL;
          return err;
      }

      msc_devices[slot]->usb_addr = msg->data.new_dev_address;

      const esp_vfs_fat_mount_config_t mount_config = {
          .format_if_mount_failed = false,
          .max_files = 3,
          .allocation_unit_size = 8192,
      };

      char mount_path[16];
      snprintf(mount_path, sizeof(mount_path), MNT_PATH "%d", slot);

      err = msc_host_vfs_register(msc_devices[slot]->msc_device, mount_path, &mount_config, &msc_devices[slot]->vfs_handle);
      if (err != ESP_OK) {
        ESP_LOGE(TAG, "msc_host_vfs_register failed: %s", esp_err_to_name(err));
        // Just call the uninstall function. Don't check the error in a way that aborts.
        // You can log its return value if you want, but the program must continue.
        esp_err_t uninstall_err = msc_host_uninstall_device(msc_devices[slot]->msc_device);
        if (uninstall_err != ESP_OK) {
          ESP_LOGW(TAG, "msc_host_uninstall_device failed during cleanup: %s", esp_err_to_name(uninstall_err));
        }
        free(msc_devices[slot]);
        msc_devices[slot] = NULL;
        // Return the original error that started this cleanup process
        return err;
      }

      *out_slot = slot;
      return ESP_OK;
  }

  static int find_slot_by_handle(msc_host_device_handle_t handle)
  {
      for (int i = 0; i < MAX_MSC_DEVICES; i++) {
          if (msc_devices[i] && msc_devices[i]->msc_device == handle) {
              return i;
          }
      }
      return -1;
  }

  static void free_msc_device(int slot)
  {
      if (slot < 0 || slot >= MAX_MSC_DEVICES || !msc_devices[slot]) {
          ESP_LOGE(TAG, "Invalid slot index for MSC device deallocation");
          return;
      }

      if (msc_devices[slot]->vfs_handle) {
          ESP_ERROR_CHECK(msc_host_vfs_unregister(msc_devices[slot]->vfs_handle));
      }
      if (msc_devices[slot]->msc_device) {
          ESP_ERROR_CHECK(msc_host_uninstall_device(msc_devices[slot]->msc_device));
      }

      free(msc_devices[slot]);
      msc_devices[slot] = NULL;
  }

  static void free_all_msc_devices(void)
  {
      for (int i = 0; i < MAX_MSC_DEVICES; i++) {
          if (msc_devices[i]) {
              free_msc_device(i);
          }
      }
  }

  static void gpio_cb(void *arg)
  {
      BaseType_t xTaskWoken = pdFALSE;
      app_message_t message = {
          .id = app_message_t::APP_QUIT,
      };

      if (app_queue) {
          xQueueSendFromISR(app_queue, &message, &xTaskWoken);
      }

      if (xTaskWoken == pdTRUE) {
          portYIELD_FROM_ISR();
      }
  }

  static inline int8_t find_usb_addr_by_handle(msc_host_device_handle_t handle)
  {
      for (int8_t i = 0; i < MAX_MSC_DEVICES; i++) {
          if (msc_devices[i] && msc_devices[i]->msc_device == handle) {
              return msc_devices[i]->usb_addr;
          }
      }
      return -1;
  }

  static void msc_event_cb(const msc_host_event_t *event, void *arg)
  {
      if (event->event == event->MSC_DEVICE_CONNECTED) {
          DEBUG_PRINTF("MSC device connected (usb_addr=%d)\n", event->device.address);
          app_message_t message = {};
          message.id = app_message_t::APP_DEVICE_CONNECTED;
          message.data.new_dev_address = event->device.address;

          xQueueSend(app_queue, &message, portMAX_DELAY);
      } else if (event->event == event->MSC_DEVICE_DISCONNECTED) {
          int usb_addr = find_usb_addr_by_handle(event->device.handle);
          if (usb_addr >= 0) {
              DEBUG_PRINTF("MSC device disconnected (usb_addr=%d)\n", usb_addr);
          } else {
              DEBUG_PRINTLN("MSC device disconnected, but failed to retrieve USB address");
          }
          app_message_t message = {};
          message.id = app_message_t::APP_DEVICE_DISCONNECTED;
          message.data.device_handle = event->device.handle;
          xQueueSend(app_queue, &message, portMAX_DELAY);
      }
  }

  static void print_device_info(msc_host_device_info_t *info)
  {
      const size_t megabyte = 1024 * 1024;
      uint64_t capacity = ((uint64_t)info->sector_size * info->sector_count) / megabyte;
      USER_PRINTF("USB Disk Capacity: %llu MB\n", capacity);
      // ESP_LOGE(TAG, "\t Sector size: %" PRIu32, info->sector_size);
      // ESP_LOGE(TAG, "\t Sector count: %" PRIu32, info->sector_count);
      // ESP_LOGE(TAG, "\t PID: 0x%04X", info->idProduct);
      // ESP_LOGE(TAG, "\t VID: 0x%04X", info->idVendor);
  }

  static void usb_task(void *args)
  {
      usb_host_config_t host_config = {};
      host_config.intr_flags = ESP_INTR_FLAG_LEVEL1;
      host_config.peripheral_map = BIT(0); // <--- this may be a bug of the current IDFv5.5 with USB High-Speed devices.
      host_config.skip_phy_setup = true;   // we set up the PHY ourselves
      // CONFIG_SOC_USB_UTMI_PHY_NUM == 1 on ESP32-P4
      
      {
        const usb_phy_config_t phy_config = {
            .controller = USB_PHY_CTRL_OTG,
            .target = USB_PHY_TARGET_UTMI,
            .otg_mode = USB_OTG_MODE_HOST,
            // HIGH, and the device decides the speed: the deck is a
            // high-speed device and it enumerates as one even when the
            // PHY is configured for full speed.
            .otg_speed = USB_PHY_SPEED_HIGH, // <-- the fix
            .ext_io_conf = nullptr,
            .otg_io_conf = nullptr,
        };
        usb_phy_handle_t phy_h = nullptr;
        ESP_ERROR_CHECK(usb_new_phy(&phy_config, &phy_h));
        USER_PRINTF("USB: PHY init in HS mode (skip_phy_setup workaround)\n");
      }

      // The deck's interrupt OUT endpoint has MPS 1024, and the DWC HCD refuses
      // to open any pipe whose MPS exceeds what the matching FIFO can hold. The
      // stock sdkconfig here is built with
      // CONFIG_USB_HOST_HW_BUFFER_BIAS_BALANCED, which sizes the FIFOs as
      //
      //   nptx = D/4 = 256, ptx = D/8 = 128, rx = 896 - 256 - 128 = 512
      //
      // and an interrupt OUT pipe is bounded by the *periodic TX* FIFO:
      //
      //   periodic OUT limit = ptx * 4 = 512 B
      //
      // which the deck's 1024 B OUT endpoint cannot fit through:
      //
      //   E (3860) USBH: EP MPS (1024) exceeds supported limit (512)
      //
      // so override the FIFO split explicitly. Total is 896 lines (D = 1024 for
      // the HS PHY), and the HCD requires rx + nptx + ptx <= 896.
      //
      //   nptx 256 -> 1024 B non-periodic OUT (bulk/control, what MSC uses)
      //   ptx  320 -> 1280 B periodic OUT, over the deck's 1024 B OUT pipe
      //   rx   320 -> 1268 B IN, over the deck's 512 B IN pipe
      //
      // Measured on hardware: the deck is IN=0x82/512 and OUT=0x03/1024, so it
      // was the OUT side that was short all along — the IN pipe was never the
      // problem. Requirements: rx >= 512/4 + 3 = 131 lines for the IN pipe, and
      // ptx >= 1024/4 = 256 lines for the OUT pipe. 320 clears both with margin.
      host_config.fifo_settings_custom.nptx_fifo_lines = 256;
      host_config.fifo_settings_custom.ptx_fifo_lines  = 320;
      host_config.fifo_settings_custom.rx_fifo_lines   = 320;

      // Previously tried, kept for the record:
      //
      // IN-biased (64/128/704) gives huge IN headroom but drops nptx to 256 B,
      // too small for MSC bulk, and leaves ptx at 128 — so it fails the deck's
      // OUT pipe exactly like balanced does.
      //   nptx = 64; ptx = 128; rx = 704;
      //
      // 256/256/384 also works: periodic OUT lands exactly on 1024 with no
      // margin, which is why ptx went to 320 instead.
      //   in_mps = 1524, periodic OUT = 1024
      //
      // If you need to know your on-SOC FIFO numbers this is the code - just for checking the register on the P4.
      // (The answer is 896, at least on all the current P4 devices I have.)
      //
      // periph_module_enable(PERIPH_UHCI_MODULE);
      // uint16_t fifo_depth_value = USB_DWC_HS.ghwcfg3_reg.dfifodepth;
      // USER_PRINTF("*** Extracted dfifodepth (fifo_size_lines): %u\n", fifo_depth_value);
      // periph_module_disable(PERIPH_UHCI_MODULE);

      ESP_ERROR_CHECK(usb_host_install(&host_config));

      const msc_host_driver_config_t msc_config = {
          .create_backround_task = true,
          .task_priority = 1, // xtaskcreate TroyHacks for finding later.
          .stack_size = 4096,
          .core_id = 1,
          .callback = msc_event_cb,
      };
      ESP_ERROR_CHECK(msc_host_install(&msc_config));

      #ifdef USERMOD_MIDI_USB
      midi_usb_init();
      #endif

      #ifdef USERMOD_HIDCTL_USB
      hid_usb_init();
      #endif

      bool has_clients = true;
      while (true) {
          uint32_t event_flags;
          usb_host_lib_handle_events(10, &event_flags);

          #ifdef USERMOD_MIDI_USB
          midi_usb_poll();
          #endif

          #ifdef USERMOD_HIDCTL_USB
          hid_usb_poll();
          #endif

          // Release devices once all clients has deregistered
          if (event_flags & USB_HOST_LIB_EVENT_FLAGS_NO_CLIENTS) {
              has_clients = false;
              if (usb_host_device_free_all() == ESP_OK) {
                  break;
              };
          }
          if (event_flags & USB_HOST_LIB_EVENT_FLAGS_ALL_FREE && !has_clients) {
              break;
          }
      }

      vTaskDelay(10); // Give clients some time to uninstall
      USER_PRINTLN("Deinitializing USB (This shouldn't happen)");
      ESP_ERROR_CHECK(usb_host_uninstall());
      vTaskDelete(NULL);
  }

  // static inline void show_list_files_all_devices(void) {
  //   // USER_PRINTF("ls command output for all connected devices:\n");
  //   for (int i = 0; i < MAX_MSC_DEVICES; i++) {
  //     if (msc_devices[i]) {
  //       char mount_path[16];
  //       snprintf(mount_path, sizeof(mount_path), MNT_PATH "%d", i);

  //       USER_PRINTF("Listing contents of %s:\n", mount_path);
  //       struct dirent* d;
  //       DIR* dh = opendir(mount_path);
  //       if (!dh) {
  //         USER_PRINTF("Failed to open directory: %s", mount_path);
  //         continue;
  //       }

  //       while ((d = readdir(dh)) != NULL) {
  //         USER_PRINTF("%s/%s\n", mount_path, d->d_name);
  //       }
  //       closedir(dh);
  //     }
  //   }
  // }

  #define APP_QUEUE_SIZE 5

#endif // SOC_USB_OTG_SUPPORTED

// The SD card.
//
// The card is the P4's: its pins (39 to 44) and its power line (45) are the
// P4's, and the code that mounts it is in the P4's block above.  The rest of
// the firmware asks whether there is a card - the web interface reports it,
// the image cache looks for its sequences there - so the question has to be
// answered on every board, and on the others the answer is "no".
//
// The condition is the opposite of the block above's, so that exactly one of
// the two is compiled.
#if !(defined(SOC_USB_OTG_SUPPORTED) && !defined(CONFIG_IDF_TARGET_ESP32S31))
bool is_sdcard_mounted(void) {
  return false;
}
#endif

#ifdef ARDUINO_ARCH_ESP32
  #include "esp_ota_ops.h"
#endif
#warning WLED-MM is licensed under the EUPL-1.2. By installing WLED MM you implicitly accept the terms!

#if defined(ARDUINO_ARCH_ESP32) && defined(WLED_DISABLE_BROWNOUT_DET)
#include "soc/soc.h"
#include "soc/rtc_cntl_reg.h"
#endif

#if defined(WLED_DEBUG) && defined(ARDUINO_ARCH_ESP32) // && !defined(CONFIG_IDF_TARGET_ESP32C6) && !defined(CONFIG_IDF_TARGET_ESP32P4)
#include "../tools/ESP32-Chip_info.hpp"
#endif

// #if defined(CONFIG_IDF_TARGET_ESP32P4)
// #include <WiFiGeneric.h>
// #endif

// WLEDMM some buildenv sanity checks

#ifdef ARDUINO_ARCH_ESP32 // ESP32
  #if !defined(ESP32)
    #error please fix your build environment. ESP32 is not defined.
  #endif
  #if defined(ESP8266) || defined(ARDUINO_ARCH_ESP8266)
    #error please fix your build environment. ESP32 and ESP8266 are both defined.
  #endif
  // only one of ARDUINO_ARCH_ESP32S2, ARDUINO_ARCH_ESP32S3, ARDUINO_ARCH_ESP32C3 allowed
  #if defined(ARDUINO_ARCH_ESP32S3) && ( defined(ARDUINO_ARCH_ESP32S2) || defined(ARDUINO_ARCH_ESP32C3) )
    #error please fix your build environment. only one of ARDUINO_ARCH_ESP32S3, ARDUINO_ARCH_ESP32S2, ARDUINO_ARCH_ESP32C3 may be defined
  #endif
  #if defined(ARDUINO_ARCH_ESP32S2) && ( defined(ARDUINO_ARCH_ESP32S3) || defined(ARDUINO_ARCH_ESP32C3) )
    #error please fix your build environment. only one of ARDUINO_ARCH_ESP32S3, ARDUINO_ARCH_ESP32S2, ARDUINO_ARCH_ESP32C3 may be defined
  #endif
  #if defined(CONFIG_IDF_TARGET_ESP32) && ( defined(CONFIG_IDF_TARGET_ESP32S3) || defined(CONFIG_IDF_TARGET_ESP32S2) || defined(CONFIG_IDF_TARGET_ESP32C3))
    #error please fix your build environment. only one CONFIG_IDF_TARGET may be defined
  #endif
  // make sure we have a supported CONFIG_IDF_TARGET_
  #if !defined(CONFIG_IDF_TARGET_ESP32) && !defined(CONFIG_IDF_TARGET_ESP32S3) && !defined(CONFIG_IDF_TARGET_ESP32S2) && !defined(CONFIG_IDF_TARGET_ESP32C3)  && !defined(CONFIG_IDF_TARGET_ESP32C6) && !defined(CONFIG_IDF_TARGET_ESP32P4) && !defined(CONFIG_IDF_TARGET_ESP32C5) && !defined(CONFIG_IDF_TARGET_ESP32S31)
    #error please fix your build environment. No supported CONFIG_IDF_TARGET was defined
  #endif
  #if CONFIG_IDF_TARGET_ESP32_SOLO || CONFIG_IDF_TARGET_ESP32SOLO
    #warning ESP32 SOLO (single core) is not supported.
  #endif
  // only one of CONFIG_IDF_TARGET_ESP32, CONFIG_IDF_TARGET_ESP32S2, CONFIG_IDF_TARGET_ESP32S3, CONFIG_IDF_TARGET_ESP32C3 is allowed
  #if defined(CONFIG_IDF_TARGET_ESP32) && ( defined(CONFIG_IDF_TARGET_ESP32S3) || defined(CONFIG_IDF_TARGET_ESP32S2) || defined(CONFIG_IDF_TARGET_ESP32C3))
    #error please fix your build environment. only one CONFIG_IDF_TARGET may be defined
  #endif
  #if defined(CONFIG_IDF_TARGET_ESP32S3) && ( defined(CONFIG_IDF_TARGET_ESP32) || defined(CONFIG_IDF_TARGET_ESP32S2) || defined(CONFIG_IDF_TARGET_ESP32C3))
    #error please fix your build environment. only one CONFIG_IDF_TARGET may be defined
  #endif
  #if defined(CONFIG_IDF_TARGET_ESP32C3) && ( defined(CONFIG_IDF_TARGET_ESP32) || defined(CONFIG_IDF_TARGET_ESP32S3) || defined(CONFIG_IDF_TARGET_ESP32S2))
    #error please fix your build environment. only one CONFIG_IDF_TARGET may be defined
  #endif

#else // 8266
  #if !defined(ARDUINO_ARCH_ESP8266) && !defined(ARDUINO_ARCH_ESP8265)
    #error please fix your build environment. Neither ARDUINO_ARCH_ESP8266 nor ARDUINO_ARCH_ESP32 are defined
  #else
    #if !defined(ESP8266) && !defined(ESP8265)
      #error please fix your build environment. ESP8266 is not defined.
    #endif
  #endif
#endif
// WLEDMM end


#if INCLUDE_xTaskGetHandle && defined(ARDUINO_ARCH_ESP32) && (defined(WLED_DEBUG) || defined(WLED_DEBUG_HEAP))
// WLEDMM stack debug tool - find async_tcp task, and queries it's free stack
static int wledmm_get_tcp_stacksize(void) {
  static TaskHandle_t tcp_taskHandle = NULL;                   // to store the task handle for later calls
  char * tcp_taskname = pcTaskGetTaskName(tcp_taskHandle);     // ask for name of the known task (to make sure we are still looking at the right one)

  if ((tcp_taskHandle == NULL) || (tcp_taskname == NULL) || (strncmp(tcp_taskname, "async_tcp", 9) != 0)) {
    tcp_taskHandle = xTaskGetHandle("async_tcp");              // need to look for the task by name. FreeRTOS docs say this is very slow, so we store the result for next time
    //DEBUG_PRINT(F("async_tcp task ")); DEBUG_PRINTLN( (tcp_taskHandle != NULL) ? F("found") : F("not found"));
  }

  if (tcp_taskHandle != NULL) return uxTaskGetStackHighWaterMark(tcp_taskHandle); // got it !!
  else return -1;
}
#endif

/*
 * Main WLED class implementation. Mostly initialization and connection logic
 */

WLED::WLED()
{
}

// turns all LEDs off and restarts ESP
void WLED::reset()
{
  briT = 0;
  #ifdef WLED_ENABLE_WEBSOCKETS
  ws.closeAll(1012);
#endif
  long dly = millis();
  while (millis() - dly < 450) {
    yield();        // enough time to send response to client
  }
  applyBri();
  USER_PRINTLN(F("\nWLED RESTART\n"));
  USER_FLUSH();   // WLEDMM: wait until Serial has completed sending buffered data
  ESP.restart();
}

#if defined(ARDUINO_ARCH_ESP32) && defined(WLEDMM_FASTPATH)
#define yield() {}  // WLEDMM yield() is completely unnecessary on esp32. See https://github.com/espressif/arduino-esp32/issues/1385
#endif

void background_loop_blocking(void* pvParameters) {
  for (;;) {


    if (doCloseFile) {
      if (xSemaphoreTake(busMutex, portMAX_DELAY)) {
        closeFile();
        xSemaphoreGive(busMutex);
      }
    }

    if (doSerializeConfig) {
      if (xSemaphoreTake(busMutex, portMAX_DELAY)) {
        serializeConfig();
        xSemaphoreGive(busMutex);
      }
    }

    //LED settings have been saved, re-init busses
    //This code block causes severe FPS drop on ESP32 with the original "if (busConfigs[0] != nullptr)" conditional. Investigate!
    if (doInitBusses) {
      if (xSemaphoreTake(busMutex, portMAX_DELAY)) {
        unsigned long waitStart = millis();                                             // WLEDMM: to avoid crash,
        // while (strip.isUpdating() && (millis() - waitStart < 250)) { yield(); delay(5); } // wait a bit until busses are idle (max 250ms)
        doInitBusses = false;
        DEBUG_PRINTLN(F("Re-init busses."));
        bool aligned = strip.checkSegmentAlignment(); //see if old segments match old bus(ses)
        busses.removeAll();
        uint32_t mem = 0;
        for (uint8_t i = 0; i < WLED_MAX_BUSSES + WLED_MIN_VIRTUAL_BUSSES; i++) {
          if (busConfigs[i] == nullptr) break;
          mem += BusManager::memUsage(*busConfigs[i]);
          if (mem <= MAX_LED_MEMORY) {
            busses.add(*busConfigs[i]);
          }
          delete busConfigs[i]; busConfigs[i] = nullptr;
        }
        strip.finalizeInit();
        busses.setBrightness(bri); // fix re-initialised bus' brightness
        loadLedmap = true;
        if (aligned) strip.makeAutoSegments();
        else strip.fixInvalidSegments();
        serializeConfig();
        xSemaphoreGive(busMutex);
      }
      if (e131Port == ARTNET_DEFAULT_PORT) {
        artnet.stop();
        artnet.begin(e131Universe, ARTNET_PRIORITY);
      }
    }

    if (loadLedmap) {
      if (strip.isMatrix && !strip.deserializeMap(loadedLedmap)) strip.setUpMatrix();
      // WLEDMM the HUB75 panel's size belongs to the bus, and the LED map's
      // file carries a size of its own: if the two disagree the matrix comes
      // out the wrong size, the segment's length goes to zero and the panel
      // lights nothing.  So the panel's size is taken from the bus that
      // drives it, after the map has been loaded.
      if (strip.isMatrix) {
        for (uint8_t b = 0; b < busses.getNumBusses(); b++) {
          Bus* bus = busses.getBus(b);
          if (!bus || bus->getType() != TYPE_HUB75 || !bus->isOk()) continue;
          const uint16_t w = bus->getHubWidth();
          const uint32_t len = bus->getLength();
          if (!w || len < w || (len % w)) continue;   // the bus's own check says so
          if (strip.panel.empty()) {
            WS2812FX::Panel p;
            strip.panel.push_back(p);
            strip.panels = 1;
          }
          strip.panel[0].width  = w;
          strip.panel[0].height = len / w;
          strip.setUpMatrix();
          break;
        }
      }
      // strip.enumerateLedmaps(); //WLEDMM TroyHacks: Removed in favor of cache maps.
      loadLedmap = false;
    }

    if (!realtimeMode || realtimeOverride || (realtimeMode && useMainSegmentOnly)) {

      if (xSemaphoreTake(busMutex, portMAX_DELAY)) {
        handlePlaylist();
        handlePresets();
        // usermods.loop2(); // nothing does this.
        xSemaphoreGive(busMutex);
      }

    }

    vTaskDelay(1);

  }
}

void background_loop_nonblocking(void* pvParameters) {
  for (;;) {
    #ifdef WLED_DEBUG
    // esp_log_level_set("*",ESP_LOG_VERBOSE);
    static unsigned long maxUsermodMillis = 0;
    static uint16_t avgUsermodMillis = 0;
    static unsigned long maxStripMillis = 0;
    static uint16_t avgStripMillis = 0;
    #endif

    static const UBaseType_t MY_BASE_PRIORITY = uxTaskPriorityGet(wled_main_task);
    static const UBaseType_t MY_MAX_PRIORITY = 3;
    static unsigned long stuckSince = 0;
    static uint8_t ws_reset_times = 0;
    
    if (uxTaskPriorityGet(wled_main_task) > MY_MAX_PRIORITY && eTaskGetState(wled_main_task) == eBlocked && (strip.getFps() > 0 && strip.getFps() < 8)) {
      
      if (stuckSince == 0) stuckSince = millis();

      if (millis() - stuckSince > 5000) {  // Stuck for 5+ seconds

        USER_PRINTF("wled_main_task priority = %d and strip.getFps() = %d\n", uxTaskPriorityGet(wled_main_task), strip.getFps());

        vTaskPrioritySet(wled_main_task, MY_BASE_PRIORITY);

        if (ws.count() > 0 && ws_reset_times < 3) {
          USER_PRINTF("Detected stuck state, resetting WebSockets... %d ws clients\n", ws.count());
          ws.closeAll();
          ws.cleanupClients();
          vTaskDelay(pdMS_TO_TICKS(100));
          ws.onEvent(wsEvent);
          stuckSince = 0;
          ws_reset_times++;
        } else {
          USER_PRINTF("Detected stuck state, re-initing interfaces. %d ws clients\n", ws.count());
          WLED::instance().initInterfaces();
          stuckSince = 0;
          ws_reset_times = 0;
        }
      }
    }
    
    handleTime();
    WLED::instance().handleConnection();
    #ifndef WLED_DISABLE_ESPNOW
    handleRemote();
    #endif
    handleSerial();
    #ifndef WLED_DISABLE_IMPROV_WIFISCAN
    handleImprovWifiScan();
    #endif

    handleNotifications();
    handleTransitions();

    #ifdef WLED_ENABLE_DMX
    handleDMXOutput();
    #endif
    #ifdef WLED_ENABLE_DMX_INPUT
    dmxInput.update();
    #endif
    // userLoop(); // this is 
    usermods.loop();
    #ifdef WLED_DEBUG
    unsigned long usermodMillis = millis();
    #endif

    #ifdef WLED_DEBUG
    usermodMillis = millis() - usermodMillis;
    avgUsermodMillis += usermodMillis;
    if (usermodMillis > maxUsermodMillis) maxUsermodMillis = usermodMillis;
    #endif

    handleIO();

    if (doReboot && !doInitBusses) { // if busses have to be inited & saved, wait until next iteration
      WLED::reset();
    }

    if (apActive) dnsServer.processNextRequest();
    
    if (!realtimeMode || realtimeOverride || (realtimeMode && useMainSegmentOnly)) {

      #ifndef WLED_DISABLE_OTA
      if (WLED_CONNECTED && aOtaEnabled && !otaLock && correctPIN) ArduinoOTA.handle();
      #endif

      handleNightlight();

    }

    if (lastMqttReconnectAttempt > millis()) { //millis() rolls over every 50 days
      rolloverMillis++;
      lastMqttReconnectAttempt = 0;
      ntpLastSyncTime = NTP_NEVER;  // force new NTP query
      strip.restartRuntime();
    }

    if (millis() - lastMqttReconnectAttempt > 30000 || lastMqttReconnectAttempt == 0) { // lastMqttReconnectAttempt==0 forces immediate broadcast
      lastMqttReconnectAttempt = millis();
      refreshNodeList(); // refresh WLED nodes list
      if (nodeBroadcastEnabled) sendSysInfoUDP();
    }

    // 15min PIN time-out
    if (strlen(settingsPIN) > 0 && millis() - lastEditTime > 900000) {
      correctPIN = false;
      createEditHandler(false);
    }

    // handleWs();

    #ifdef STATUSLED
    WLED::handleStatusLED();
    #endif

    // The USB host's messages: the mass storage devices and the control
    // surfaces (the MIDI and the HID usermods).  The host is the P4's for
    // now (see the note at the top of the file), so the pump is too.
    #if defined(SOC_USB_OTG_SUPPORTED) && defined(CONFIG_IDF_TARGET_ESP32P4)
    app_message_t msg;
    // Poll for messages without blocking. More than one is taken when
    // there is more than one: a control surface reports fifty times a
    // second and the queue is five deep, so one message per pass is not
    // enough to keep up - and the queue overflowing loses the reports.
    for (uint8_t msg_no = 0; msg_no < 8; msg_no++) {
      if (!xQueueReceive(app_queue, &msg, 0)) break;
      switch (msg.id) {
      case 1: {
        int slot;
        if (allocate_new_msc_device(&msg, &slot) == ESP_OK) {
          // USER_PRINTLN("USB Disk Connected");
          msc_host_device_info_t info;
          ESP_ERROR_CHECK_WITHOUT_ABORT(msc_host_get_device_info(msc_devices[slot]->msc_device, &info));
          print_device_info(&info);
          // show_list_files_all_devices();
          USER_PRINTLN("ImageCache started");
          ImageCacheManager::getInstance().startPreload("/usb0");
        } else {
          USER_PRINTLN("USB operation failed. Try replugging?");
        }
        break;
      }

      case 2: {
        USER_PRINTLN("USB Device Disconnected");

        int slot = find_slot_by_handle(msg.data.device_handle);
        if (slot >= 0) {
          free_msc_device(slot);
        }
        break;
      }

      #ifdef USERMOD_MIDI_USB
      case app_message_t::APP_MIDI_PACKET: {
        if (midiUsermodPtr) {
          midiUsermodPtr->handleIncomingMidi(
              msg.data.midi.status,
              msg.data.midi.data1,
              msg.data.midi.data2);
        }
        break;
      }

      case app_message_t::APP_MIDI_DEVICE_CONNECTED: {
        USER_PRINTLN("USB MIDI Device Connected");
        // WLEDMM v3: the v2 setConnected(true) callback is gone.
        // The MIDI usermod's onEvent(UsbDeviceChanged) handler
        // sets the local midi_connected state from the event payload.
        // WLEDMM v3: publish UsbDeviceChanged so the MIDI usermod's
        // onEvent() can update its own state from the event payload
        // (and the setConnected/setDeviceInfo callbacks can be
        // eventually removed).
        {
          wled::Event ev = {};
          ev.type = wled::EventType::UsbDeviceChanged;
          ev.timestamp_ms = millis();
          ev.source_id = 0;  // WLED core
          ev.payload.usbDevice.connected = true;
          ev.payload.usbDevice.vid = msg.data.midi_device_info.vid;
          ev.payload.usbDevice.pid = msg.data.midi_device_info.pid;
          strncpy(ev.payload.usbDevice.name, msg.data.midi_device_info.name,
                  sizeof(ev.payload.usbDevice.name) - 1);
          ev.payload.usbDevice.name[sizeof(ev.payload.usbDevice.name) - 1] = '\0';
          wled::EventBus::publish(ev);
        }
        break;
      }

      case app_message_t::APP_MIDI_DEVICE_DISCONNECTED: {
        USER_PRINTLN("USB MIDI Device Disconnected");
        // WLEDMM v3: the v2 setConnected(false) callback is gone.
        // The MIDI usermod's onEvent(UsbDeviceChanged) handler
        // sets the local midi_connected state from the event payload.
        // WLEDMM v3: publish UsbDeviceChanged (disconnect).
        {
          wled::Event ev = {};
          ev.type = wled::EventType::UsbDeviceChanged;
          ev.timestamp_ms = millis();
          ev.source_id = 0;  // WLED core
          ev.payload.usbDevice.connected = false;
          ev.payload.usbDevice.vid = 0;
          ev.payload.usbDevice.pid = 0;
          ev.payload.usbDevice.name[0] = '\0';
          wled::EventBus::publish(ev);
        }
        break;
      }
      #endif

      #ifdef USERMOD_HIDCTL_USB
      case app_message_t::APP_HIDCTL_PACKET: {
        if (hidctlUsermodPtr) {
          hidctlUsermodPtr->handleIncomingReport(msg.data.hidctl.device,
                                                 msg.data.hidctl.data,
                                                 msg.data.hidctl.len);
        }
        break;
      }
      #endif

      #ifdef USERMOD_HIDCTL_USB
      case app_message_t::APP_HIDCTL_DEVICE_CONNECTED: {
        if (hidctlUsermodPtr) {
          hidctlUsermodPtr->onDeviceConnected(msg.data.hidctl_device_info.device,
                                              msg.data.hidctl_device_info.vid,
                                              msg.data.hidctl_device_info.pid);
        }
        break;
      }
      case app_message_t::APP_HIDCTL_DEVICE_DISCONNECTED: {
        if (hidctlUsermodPtr) {
          hidctlUsermodPtr->onDeviceDisconnected(msg.data.hidctl_device_info.device);
        }
        break;
      }
      #endif

      default:
        USER_PRINTF("Unknown USB Error message ID: %d\n", msg.id);
        break;
      }
    }
    #endif // SOC_USB_OTG_SUPPORTED && CONFIG_IDF_TARGET_ESP32P4

    toki.resetTick();

    vTaskDelay(1);

  }
}

// The time a part of the main loop took, said when it is long.
//
// The main loop decides the strip's frame rate, and it does the LED
// rendering and the display's blit.  MEASURED (2026-11-25): the strip was
// at 5 fps and the main loop was "Blocked", and the task list could not
// say which of the two was the reason.
static void wled_report_slow(const char* what, uint64_t us) {
  if (us < 50000) return;   // 50 ms - nothing here should take that long
  static uint32_t lastReport = 0;
  if (millis() - lastReport < 30000) return;
  lastReport = millis();
  USER_PRINTF("[main] %s took %llu ms\n", what, (unsigned long long)(us / 1000));
}

void WLED::loop() { // loopTask
  #ifdef WLED_DEBUG
  // esp_log_level_set("*",ESP_LOG_VERBOSE);
  static unsigned long maxUsermodMillis = 0;
  static uint16_t avgUsermodMillis = 0;
  static unsigned long maxStripMillis = 0;
  static uint16_t avgStripMillis = 0;
  #endif

  if (!interfacesInited || strip.getBrightness() == 0) {
    taskYIELD();  // Just yield, don't sleep
  }
  
  if (!realtimeMode || realtimeOverride || (realtimeMode && useMainSegmentOnly)) {

    #ifdef WLED_DEBUG
    unsigned long stripMillis = millis();
    #endif

    if (!offMode || strip.isOffRefreshRequired()) {
      if (xSemaphoreTake(busMutex, 0)) {
        const uint64_t tRender = esp_timer_get_time();
        strip.service();
        wled_report_slow("the LED rendering", esp_timer_get_time() - tRender);
        xSemaphoreGive(busMutex);
      }
    } else {
      vTaskDelay(pdMS_TO_TICKS(10));
    }
    
    #ifdef WLED_DEBUG
    stripMillis = millis() - stripMillis;
    avgStripMillis += stripMillis;
    if (stripMillis > maxStripMillis) maxStripMillis = stripMillis;
    #endif
  }

  if (e131Port == ARTNET_DEFAULT_PORT) {
    artnet.processNewFrame();

    if (realtimeMode == REALTIME_MODE_ARTNET && newArtNetData) {
      if (!offMode || strip.isOffRefreshRequired()) {
        if (xSemaphoreTake(busMutex, 0)) {
          strip.show();
          xSemaphoreGive(busMutex);
        }
      }
      newArtNetData = false;
    }
  }

#if defined(CONFIG_IDF_TARGET_ESP32P4) && defined(WLEDMM_DISPLAY_MODE) && defined(CONFIG_SOC_PPA_SUPPORTED)
  const uint64_t tBlit = esp_timer_get_time();
  hdmi_blit();
  wled_report_slow("the display blit", esp_timer_get_time() - tBlit);
#endif // CONFIG_IDF_TARGET_ESP32P4 && WLEDMM_DISPLAY_MODE && CONFIG_SOC_PPA_SUPPORTED

  #if defined(WLED_DEBUG) && !defined(WLED_DEBUG_HEAP) // DEBUG serial logging (every 30s)
  if (millis() - debugTime > 29999) {
    DEBUG_PRINTLN(F("---DEBUG INFO---"));
    DEBUG_PRINT(F("Name: "));       DEBUG_PRINTLN(serverDescription);
    DEBUG_PRINT(F("Runtime: "));       DEBUG_PRINTLN(millis());
    DEBUG_PRINT(F("Unix time: "));     toki.printTime(toki.getTime());
    DEBUG_PRINT(F("Free heap : "));     DEBUG_PRINTLN(ESP.getFreeHeap());
    DEBUG_PRINT(F("Free heap: "));     DEBUG_PRINTLN(ESP.getFreeHeap());
    //WLEDMM
    #ifdef ARDUINO_ARCH_ESP32
    DEBUG_PRINT(F("Avail heap: "));     DEBUG_PRINTLN(ESP.getMaxAllocHeap());
    DEBUG_PRINTF("%s min free stack %d\n", pcTaskGetTaskName(NULL), uxTaskGetStackHighWaterMark(NULL)); //WLEDMM
    #endif
    #if defined(ARDUINO_ARCH_ESP32) && defined(BOARD_HAS_PSRAM) && !defined(CONFIG_IDF_TARGET_ESP32P4)
    if (psramFound()) {  // OK use
      //DEBUG_PRINT(F("Total PSRAM: "));    DEBUG_PRINT(ESP.getPsramSize()/1024); DEBUG_PRINTLN("kB");
      DEBUG_PRINT(F("Free PSRAM : "));     DEBUG_PRINT(ESP.getFreePsram() / 1024); DEBUG_PRINTLN("kB");
      DEBUG_PRINT(F("Avail PSRAM: "));     DEBUG_PRINT(ESP.getMaxAllocPsram() / 1024); DEBUG_PRINTLN("kB");
      DEBUG_PRINT(F("PSRAM in use:")); DEBUG_PRINT(int(ESP.getPsramSize() - ESP.getFreePsram())); DEBUG_PRINTLN(F(" Bytes"));
    } else {
      //DEBUG_PRINTLN(F("No PSRAM"));
    }
    #endif
    // DEBUG_PRINT(F("Wifi state: "));      DEBUG_PRINTLN(WiFi.status());

    // if (WiFi.status() != lastWifiState) {
    //   wifiStateChangedTime = millis();
    // }
    // lastWifiState = WiFi.status();
    DEBUG_PRINT(F("State time: "));      DEBUG_PRINTLN(wifiStateChangedTime);
    DEBUG_PRINT(F("NTP last sync: "));   DEBUG_PRINTLN(ntpLastSyncTime);
    DEBUG_PRINT(F("Client IP: "));       DEBUG_PRINTLN(Network.localIP());
    if (loops > 0) { // avoid division by zero
      DEBUG_PRINT(F("Loops/sec: "));       DEBUG_PRINTLN(loops / 30);
      DEBUG_PRINT(F("UM time[ms]: "));     DEBUG_PRINT(avgUsermodMillis / loops); DEBUG_PRINT("/");DEBUG_PRINTLN(maxUsermodMillis);
      DEBUG_PRINT(F("Strip time[ms]: "));  DEBUG_PRINT(avgStripMillis / loops); DEBUG_PRINT("/"); DEBUG_PRINTLN(maxStripMillis);
    }
    strip.printSize();
    loops = 0;
    maxUsermodMillis = 0;
    maxStripMillis = 0;
    avgUsermodMillis = 0;
    avgStripMillis = 0;
    debugTime = millis();
    DEBUG_PRINTLN(F("---END OF DEBUG INFO---"));
  }
  loops++;
  #endif
  #ifdef WLED_DEBUG_HEAP
  if (millis() - debugTime > 4999) { // WLEDMM: Special case for debugging heap faster
    DEBUG_PRINT(F("*** Free heap: "));     DEBUG_PRINT(heap_caps_get_free_size(0x1800));
    DEBUG_PRINT(F("\tLargest free block: "));     DEBUG_PRINT(heap_caps_get_largest_free_block(0x1800));
    DEBUG_PRINT(F(" *** \t\tArduino min free stack: ")); DEBUG_PRINT(uxTaskGetStackHighWaterMark(NULL));
    #if INCLUDE_xTaskGetHandle
    DEBUG_PRINT(F("   TCP min free stack: ")); DEBUG_PRINT(wledmm_get_tcp_stacksize());
    #endif
    DEBUG_PRINTLN(F(" ***"));
  }
  #endif        // WLED_DEBUG_HEAP

  if (xSemaphoreTake(busMutex, 0)) {
    handleWs();
    xSemaphoreGive(busMutex);
  }

  #if WLED_WATCHDOG_TIMEOUT > 0
  esp_task_wdt_reset();
  #endif

  // vTaskDelay(1);

} // end main loop
  
#if defined(ARDUINO_ARCH_ESP32) && defined(WLEDMM_FASTPATH)
#undef yield  // WLEDMM restore yield()
#endif

void WLED::enableWatchdog() {
#if WLED_WATCHDOG_TIMEOUT > 0
  #if ESP_IDF_VERSION_MAJOR >= 5
  esp_task_wdt_config_t wdtConfig;
  wdtConfig.timeout_ms = WLED_WATCHDOG_TIMEOUT * 1000;  // convert to milliseconds
  wdtConfig.idle_core_mask = (1 << CONFIG_FREERTOS_NUMBER_OF_CORES) - 1;
  wdtConfig.trigger_panic = false; // TroyHacks P4: Stop panics temporarily until we sort the WDT out.
  esp_err_t watchdog = esp_task_wdt_reconfigure(&wdtConfig);
  #else
  esp_err_t watchdog = esp_task_wdt_init(WLED_WATCHDOG_TIMEOUT, true);
  #endif
  DEBUG_PRINT(F("Watchdog enabled: "));
  if (watchdog == ESP_OK) {
    DEBUG_PRINTLN(F("OK"));
  } else {
    DEBUG_PRINTLN(watchdog);
    return;
  }
  esp_task_wdt_add(NULL);
#endif
}

void WLED::disableWatchdog() {
  #if WLED_WATCHDOG_TIMEOUT > 0
  DEBUG_PRINTLN(F("Watchdog: disabled"));
  esp_task_wdt_delete(NULL);
  #endif
}

int retry_num=0;

static void wifi_event_handler(void* event_handler_arg, esp_event_base_t event_base, int32_t event_id, void* event_data) {

  if (event_base == WIFI_EVENT) {

    if (event_id == WIFI_EVENT_STA_START) {
      USER_PRINTLN("Event: WiFi Started");
      ESP_ERROR_CHECK_WITHOUT_ABORT(esp_wifi_connect());
      if (!interfacesInited) interfacesInited = false;
      wifi_is_connected = false;
    } else if (event_id == WIFI_EVENT_STA_CONNECTED) {
      USER_PRINTLN("Event: WiFi Connected");
      if (!interfacesInited) interfacesInited = false;
      wifi_is_connected = false;
    } else if (event_id == WIFI_EVENT_STA_DISCONNECTED) {
      wifi_event_sta_disconnected_t* event = (wifi_event_sta_disconnected_t*)event_data;
      USER_PRINTF("Disconnected from %s, reason: %d\n", event->ssid, event->reason);
      USER_PRINTLN("Event: WiFi Lost Connection");
      interfacesInited = false;
      wifi_is_connected = false;
      if (s_retry_num < 5) {
        ESP_ERROR_CHECK_WITHOUT_ABORT(esp_wifi_connect());
        s_retry_num++;
        USER_PRINTF("Event Action: Retry to connect to the AP %d\n", s_retry_num);
      }
      if (apBehavior == AP_BEHAVIOR_NO_CONN && !apActive) {
        USER_PRINTLN("Connection lost, restarting AP");
        WLED::initAP(false);
      }
    } else if (event_id == WIFI_EVENT_HOME_CHANNEL_CHANGE) {
      // USER_PRINTLN("Event: WiFi HOME CHANNEL CHANGED");
    } else if (event_id == WIFI_EVENT_STA_STOP) {
      USER_PRINTLN("Event: WiFi Stopped");
      interfacesInited = false;
      wifi_is_connected = false;
    } else if (event_id == WIFI_EVENT_AP_START) {
      USER_PRINTLN("Event: SoftAP Started");
      ESP_ERROR_CHECK_WITHOUT_ABORT(esp_wifi_connect());
      interfacesInited = false;
      wifi_is_connected = false;
      g_ap_client_count = 0; // Reset count when AP starts
    } else if (event_id == WIFI_EVENT_AP_STOP) {
      USER_PRINTLN("Event: SoftAP Stopped");
      interfacesInited = false;
      wifi_is_connected = false;
      g_ap_client_count = 0; // Reset count when AP stops
    } else if (event_id == WIFI_EVENT_AP_STACONNECTED) {
      USER_PRINTLN("Event: AP Client Connected");
      portENTER_CRITICAL(&g_ap_client_mux);
      g_ap_client_count++;
      portEXIT_CRITICAL(&g_ap_client_mux);
    } else if (event_id == WIFI_EVENT_AP_STADISCONNECTED) {
      USER_PRINTLN("Event: AP Client Disconnected");
      portENTER_CRITICAL(&g_ap_client_mux);
      g_ap_client_count--;
      portEXIT_CRITICAL(&g_ap_client_mux);
    } else {
      USER_PRINTF("Event: WiFi threw unidentified code %d\n", event_id);
    }

  } else if (event_base == IP_EVENT) {

    if (event_id == IP_EVENT_STA_GOT_IP) {
      USER_PRINTLN("Event: WiFi Got IP");
      interfacesInited = false;
      wifi_is_connected = true;
      showWelcomePage = false;
      ip_event_got_ip_t* event = (ip_event_got_ip_t*)event_data;
      s_retry_num = 0;

      // Always stop DNS hijacking once we have internet
      dnsServer.stop();
      if (apActive) USER_PRINTLN("Stopped captive portal DNS");

      // Handle AP based on behavior setting
      switch (apBehavior) {
      case AP_BEHAVIOR_BOOT_NO_CONN:
      case AP_BEHAVIOR_NO_CONN:
        // Shut down AP since we now have a connection
        esp_wifi_set_mode(WIFI_MODE_STA);
        apActive = false;
        if (apActive) USER_PRINTLN("Disabled AP (connection established)");
        break;

      case AP_BEHAVIOR_ALWAYS:
        // Keep AP running, but captive portal DNS is already stopped
        USER_PRINTLN("Keeping AP active (ALWAYS mode)");
        break;

      case AP_BEHAVIOR_BUTTON_ONLY:
        // Shouldn't normally get here with AP active, but handle it
        if (apActive) {
          esp_wifi_set_mode(WIFI_MODE_STA);
          apActive = false;
        }
        break;
      }
    }
  }
}

#ifdef WLED_USE_ETHERNET

static void eth_event_handler(void* arg, esp_event_base_t event_base, int32_t event_id, void* event_data) {
  if (event_id == ETHERNET_EVENT_CONNECTED) {
    USER_PRINTLN("Event: Ethernet Link Up");
    // The speed the PHY negotiated - 1000, 100 or 10 Mbps.
    {
      eth_speed_t speed = ETH_SPEED_10M;
      if (esp_eth_ioctl(eth_handle, ETH_CMD_G_SPEED, &speed) == ESP_OK) {
        USER_PRINTF("Event: Ethernet Link Speed: %d Mbps\n",
                    speed == ETH_SPEED_1000M ? 1000 : speed == ETH_SPEED_100M ? 100 : 10);
      }
    }
    eth_link_up = true;  // Physical link is up (Layer 2)
    eth_is_connected = false;
  } else if (event_id == ETHERNET_EVENT_DISCONNECTED) {
    esp_netif_t* eth_netif = esp_netif_get_handle_from_ifkey("ETH_DEF");
    // The cable is out: the Ethernet has NO route. The priority is a
    // ranking where the HIGHER number wins, so "no route at all" is the
    // lowest number there is - the Wi-Fi (100) takes the route.
    esp_netif_set_route_prio(eth_netif, WLED_ROUTE_PRIO_NONE);
    USER_PRINTLN("Event: Ethernet Link Down");
    eth_link_up = false;  // Physical link is down
    eth_is_connected = false;
    USER_PRINT("IP Address is now http://");
    USER_PRINTLN(Network.localIP());
    MDNS.end();
    escapedMac = Network.getEscapedMac();
    sprintf_P(cmDNS, PSTR("wled-%*s"), 6, escapedMac.c_str() + 6);
    MDNS.begin(cmDNS);
    USER_PRINTF("mDNS started: http://%s.local\n", cmDNS); // WLEDMM
    MDNS.addService("http", "tcp", 80);
    MDNS.addService("wled", "tcp", 80);
    MDNS.addServiceTxt("wled", "tcp", "mac", escapedMac.c_str());
  } else if (event_id == ETHERNET_EVENT_START) {
    eth_link_up = false;  // Link not up yet
    eth_is_connected = false;
    char hostname[25];
    prepareHostname(hostname);
    Network.setHostname(hostname);
    // USER_PRINTLN("Event: Ethernet Started");
  } else {
    USER_PRINTF("Event: Ethernet Undeclared Event %d\n", event_id);
  }
}

static void got_ip_event_handler(void *arg, esp_event_base_t event_base, int32_t event_id, void *event_data) {
  esp_netif_t* eth_netif = esp_netif_get_handle_from_ifkey("ETH_DEF");
  // The cable is in: the Ethernet takes the better route - the lower
  // metric - so the board's traffic goes by it while the Wi-Fi is up as
  // well. It used to be 200, a worse route than the Wi-Fi's 100, which
  // is what the numbers said while the board did the opposite.
  esp_netif_set_route_prio(eth_netif, WLED_ROUTE_PRIO_ETH);
  eth_is_connected = true;
  interfacesInited = false;
}
#endif

void print_wifi_protocols(const char* prefix, uint16_t protocols) {
  USER_PRINTF("%s: ", prefix);

  bool first = true;

  if (protocols & WIFI_PROTOCOL_11B) {
    USER_PRINTF("802.11b");
    first = false;
  }
  if (protocols & WIFI_PROTOCOL_11G) {
    if (!first) USER_PRINTF(" | ");
    USER_PRINTF("802.11g");
    first = false;
  }
  if (protocols & WIFI_PROTOCOL_11N) {
    if (!first) USER_PRINTF(" | ");
    USER_PRINTF("802.11n");
    first = false;
  }
  if (protocols & WIFI_PROTOCOL_11A) {
    if (!first) USER_PRINTF(" | ");
    USER_PRINTF("802.11a");
    first = false;
  }
  if (protocols & WIFI_PROTOCOL_11AC) {
    if (!first) USER_PRINTF(" | ");
    USER_PRINTF("802.11ac");
    first = false;
  }
  if (protocols & WIFI_PROTOCOL_11AX) {
    if (!first) USER_PRINTF(" | ");
    USER_PRINTF("802.11ax");
    first = false;
  }
  if (protocols & WIFI_PROTOCOL_LR) {
    if (!first) USER_PRINTF(" | ");
    USER_PRINTF("LR");
    first = false;
  }

  if (first) {
    USER_PRINTF("None");
  }

  USER_PRINTF(" (0x%02x)\n", protocols);
}

const char* wifi_band_mode_to_string(wifi_band_mode_t mode) {
  switch (mode) {
  case WIFI_BAND_MODE_2G_ONLY:   return "2.4GHz Only";
  case WIFI_BAND_MODE_5G_ONLY:   return "5GHz Only";
  case WIFI_BAND_MODE_AUTO:      return "Auto (2.4GHz/5GHz)";
  default:                        return "Unknown";
  }
}

#ifdef ENABLE_VL53L8CX
void IRAM_ATTR tofISR() {
  vl53l8cx_NewDataReady = true;
}

void sensorTask(void* parameter) {
  for (;;) {
    // Check if data is ready (polling or interrupt)
    if (vl53l8cx_NewDataReady) {

      // Read data into a LOCAL buffer first (slow, blocking part)
      VL53L8CX_ResultsData tempResults;
      sensor_vl53l8cx_top.get_ranging_data(&tempResults);

      // Quickly copy to global variable (protected)
      xSemaphoreTake(vl53l8cxMutex, portMAX_DELAY);
      memcpy(&vl53l8cx_Results, &tempResults, sizeof(VL53L8CX_ResultsData));
      vl53l8cx_data_available = true;
      xSemaphoreGive(vl53l8cxMutex);
    }

    // Prevent watchdog starvation
    vTaskDelay(5 / portTICK_PERIOD_MS);
  }
}
#endif

void WLED::setup() {

  #ifdef WLED_DEBUG
  // esp_log_level_set("*",ESP_LOG_VERBOSE);
  #endif 

  #if defined(ARDUINO_ARCH_ESP32) && defined(WLED_DISABLE_BROWNOUT_DET)
  WRITE_PERI_REG(RTC_CNTL_BROWN_OUT_REG, 0); //disable brownout detection
  #endif

  pinMode(hardwareRX, INPUT_PULLDOWN); delay(1);        // suppress noise in case RX pin is floating (at low noise energy) - see issue #3128

  #ifdef WLED_BOOTUPDELAY
  delay(WLED_BOOTUPDELAY); // delay to let voltage stabilize, helps with boot issues on some setups
  #endif
  // ── The console ─────────────────────────────────────────────────────────
  // One firmware, every board.  Which console a board has is a property of
  // the board, not of the build: the built-in USB (USB-Serial-JTAG) or UART0
  // on GPIO37/38.  WledConsole holds both and writes to whichever is there,
  // so the same image serves a board with USB, a board with a plain serial
  // header, and a board with neither - where nothing waits for a reader that
  // is not there.
  //
  // The IDF's own USB-Serial-JTAG driver (its secondary console) is handed
  // over first: the Arduino core's HWCDC installs a *second* interrupt
  // handler on the same peripheral when Serial.begin() runs. Two owners of
  // one peripheral means the two handlers fight over the same FIFOs: the
  // console turns into a stream of "invalid header: 0x..." and, on the P4,
  // the interrupt watchdog eventually fires and resets the chip in a loop.
  // The price is that the IDF's own log (ESP_LOG) stops reaching the USB
  // port - it still goes to UART0, which is the primary console.
  Serial.begin(115200);

#if !defined(WLEDMM_NO_SERIAL_WAIT) || defined(WLED_DEBUG)
  if (!Serial) delay(1000); // WLEDMM make sure that Serial has initalized
#else
  if (!Serial) delay(300);  // just a tiny wait to avoid problems later when acessing serial
#endif
  Serial.flush();
#ifdef ARDUINO_ARCH_ESP32
  #if defined(WLED_DEBUG) && (defined(CONFIG_IDF_TARGET_ESP32S2) || defined(CONFIG_IDF_TARGET_ESP32C3) || ARDUINO_USB_CDC_ON_BOOT)
  if (!Serial) delay(2500);  // WLEDMM allow CDC USB serial to initialise (WLED_DEBUG only)
  #endif
  #if ARDUINO_USB_CDC_ON_BOOT || ARDUINO_USB_MODE
    #if ARDUINO_USB_CDC_ON_BOOT && (defined(CONFIG_IDF_TARGET_ESP32S3) || defined(CONFIG_IDF_TARGET_ESP32C3) || defined(CONFIG_IDF_TARGET_ESP32C6) || defined(CONFIG_IDF_TARGET_ESP32P4))
    //  WLEDMM avoid "hung devices" when USB_CDC is enabled; see https://github.com/espressif/arduino-esp32/issues/9043
    Serial.setTxTimeoutMs(0);    // potential side-effect: incomplete debug output, with missing characters whenever TX buffer is full.
    #endif
#if !defined(WLEDMM_NO_SERIAL_WAIT) || defined(WLED_DEBUG)
    // WLEDMM: the USB CDC needs a host to enumerate, and only a host can be
    // waited for - a board without USB (or with the monitor closed) must not
    // sit here for seconds.  What was written before the host shows up stays
    // in the CDC's TX buffer and comes out when it does.
    if (Serial.usbConnected()) {
      if (!Serial) delay(2500);  // WLEDMM: always allow CDC USB serial to initialise
      if (Serial) Serial.println("wait 1");  // waiting a bit longer ensures that a  debug messages are shown in serial monitor
      if (!Serial) delay(2500);
      if (Serial) Serial.println("wait 2");
      if (!Serial) delay(2500);

      if (Serial) Serial.flush(); // WLEDMM
    }
#endif

  //Serial.setTimeout(350); // WLEDMM: don't change timeout, as it causes crashes later
  // WLEDMM: redirect debug output to HWCDC
  #if ARDUINO_USB_CDC_ON_BOOT && (defined(WLED_DEBUG) || defined(SR_DEBUG))
  Serial.setDebugOutput(true);   // WLEDMM: the kernel output follows the console
  #endif
  // WLEDMM don't touch serial timeout when we use CDC USB or tinyUSB
  #else // "standard" serial-to-USB chip
  if (Serial) Serial.setTimeout(50);  // WLEDMM - only when serial is initialized
  #endif
  #else  // 8266
  if (Serial) Serial.setTimeout(50);  // WLEDMM - only when serial is initialized
  #endif
  
  init_math();  // WLEDMM: pre-calculate some lookup tables

  bool fsinit = false;
  USER_PRINTLN(F("Mounting FS ..."));
  #ifdef ARDUINO_ARCH_ESP32
  fsinit = WLED_FS.begin(true);
  #else
  fsinit = WLED_FS.begin();
  #endif
  if (!fsinit) {
    USER_PRINTLN(F("Mount FS failed!"));  // WLEDMM
    errorFlag = ERR_FS_BEGIN;
  } else {
    USER_PRINTLN(F("Mount FS succeeded.")); // WLEDMM
  }
  DEBUG_PRINTLN(F("Reading host name"));
  char hostname[33] = "wled-xxxx";
  getHostnameFromConfig(hostname, sizeof(hostname));
  DEBUG_PRINTF("hostname == %s\n", hostname);
  esp_log_level_set("i2c", ESP_LOG_NONE);

  #if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5,0,0)
    #if !defined(WLED_USE_ETHERNET_ONLY)
      esp_err_t ret = nvs_flash_init();
      if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        // NVS is corrupt or full. This is unrecoverable.
        USER_PRINTLN("NVS partition corrupt! Erasing and restarting...");
        ESP_ERROR_CHECK_WITHOUT_ABORT(nvs_flash_erase());
        esp_restart();
      }
      ESP_ERROR_CHECK_WITHOUT_ABORT(ret); // Check for other errors
      USER_PRINTLN("NVS flash initialized.");
      ESP_ERROR_CHECK(esp_event_loop_create_default());
      #if defined(CONFIG_IDF_TARGET_ESP32P4)
        ESP_ERROR_CHECK(esp_hosted_init());
        ESP_ERROR_CHECK(esp_hosted_connect_to_slave());
        ESP_ERROR_CHECK_WITHOUT_ABORT(esp_wifi_restore());
        esp_hosted_coprocessor_fwver_t c6_fw_version = {};
        esp_err_t fwver_ret = esp_hosted_get_coprocessor_fwversion(&c6_fw_version);
        if (fwver_ret == ESP_OK) {
          USER_PRINTF("ESP-Hosted C6 Firmware is version %d.%d.%d\n", c6_fw_version.major1, c6_fw_version.minor1, c6_fw_version.patch1);
          if (c6_fw_version.major1 < 2) {
            USER_PRINTF("ESP-Hosted C6 Firmware is older than verion 2.15.12\n");
          }
        } else {
          // No answer is not the same thing as "too old": an old
          // coprocessor still answers, with an old version.  A coprocessor
          // that does not answer does not speak the protocol this host
          // library speaks (RPC V2), and the OTA below needs a coprocessor
          // that answers - so it has to be flashed directly.
          USER_PRINTF("ESP-Hosted C6 Firmware version unknown (%s) - the coprocessor does not answer the version request\n", esp_err_to_name(fwver_ret));
        }
        esp_err_t check = ota_littlefs_perform(true);
        if (check == ESP_HOSTED_SLAVE_OTA_COMPLETED) {
          esp_err_t ret = esp_hosted_slave_ota_activate();
          if (ret == ESP_OK) {
            USER_PRINTLN("Slave will reboot with new firmware");
            USER_PRINTLN("********* Restarting host to avoid sync issues *********");
            vTaskDelay(pdMS_TO_TICKS(2000));
            esp_restart();
          } else {
            USER_PRINTF("Failed to activate OTA: %s\n", esp_err_to_name(ret));
          }
        } else if (check == ESP_HOSTED_SLAVE_OTA_NOT_REQUIRED) {
          USER_PRINTLN("WiFi CoProcessor doesn't need upgrading!");
        }
      #else
        ESP_ERROR_CHECK_WITHOUT_ABORT(esp_wifi_restore());
      #endif
        esp_netif_init();
        sta_netif = esp_netif_create_default_wifi_sta();
        ap_netif = esp_netif_create_default_wifi_ap();
        wifi_init_config_t wifi_initiation = WIFI_INIT_CONFIG_DEFAULT();
        esp_wifi_init(&wifi_initiation);

        esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, wifi_event_handler, NULL);
        esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, wifi_event_handler, NULL);

        wifi_country_t country = {
          .cc = "US",
          .schan = 1,
          .nchan = 14,
          .max_tx_power = 20,
          .policy = WIFI_COUNTRY_POLICY_MANUAL
        };
        esp_wifi_set_country(&country);

        esp_wifi_set_mode(WIFI_MODE_STA);
        // ESP_ERROR_CHECK_WITHOUT_ABORT(esp_wifi_start());

        // // Wait for WiFi to be fully ready
        vTaskDelay(pdMS_TO_TICKS(1000));

        // // Stop any auto-connection attempt
        // esp_wifi_disconnect();
        vTaskDelay(pdMS_TO_TICKS(100));
        USER_PRINTLN("Checking WiFi Stuff");

        wifi_band_mode_t band_mode;
        esp_wifi_get_band_mode(&band_mode);
        USER_PRINTF("Band mode: %s\n", wifi_band_mode_to_string(band_mode));

        wifi_protocols_t protocols;
        esp_wifi_get_protocols(WIFI_IF_STA, &protocols);
        print_wifi_protocols("2.4GHz protocols before set:", protocols.ghz_2g);
        if (band_mode != WIFI_BAND_MODE_2G_ONLY) print_wifi_protocols("5GHz protocols before set:", protocols.ghz_5g);

        wifi_country_t country_check;
        esp_wifi_get_country(&country_check);
        USER_PRINTF("Country: %.2s, channels %d-%d\n", country_check.cc, country_check.schan, country_check.schan + country_check.nchan - 1);

        wifi_protocols_t xprotocols;
        wifi_bandwidths_t bw_config;

        if (band_mode != WIFI_BAND_MODE_2G_ONLY) {
          xprotocols = {
            .ghz_2g = WIFI_PROTOCOL_11B | WIFI_PROTOCOL_11G | WIFI_PROTOCOL_11N,
            .ghz_5g = WIFI_PROTOCOL_11A | WIFI_PROTOCOL_11N
          };
          ESP_ERROR_CHECK_WITHOUT_ABORT(esp_wifi_set_protocols(WIFI_IF_STA, &xprotocols));
          bw_config = {
            .ghz_2g = WIFI_BW40,
            .ghz_5g = WIFI_BW40,
          };
          esp_err_t err = esp_wifi_set_bandwidths(WIFI_IF_STA, &bw_config);
          USER_PRINTF("Set bandwidths result: %d (%s)\n", err, esp_err_to_name(err));
        } else {
          ESP_ERROR_CHECK_WITHOUT_ABORT(esp_wifi_set_protocol(WIFI_IF_STA, WIFI_PROTOCOL_11B | WIFI_PROTOCOL_11G | WIFI_PROTOCOL_11N));
          esp_err_t err = esp_wifi_set_bandwidth(WIFI_IF_STA, WIFI_BW40);
          USER_PRINTF("Set bandwidth result: %d (%s)\n", err, esp_err_to_name(err));
        }

        esp_wifi_get_protocols(WIFI_IF_STA, &xprotocols);

        print_wifi_protocols("2.4GHz protocols after set:", xprotocols.ghz_2g);
        if (band_mode != WIFI_BAND_MODE_2G_ONLY) print_wifi_protocols("5GHz protocols after set:", xprotocols.ghz_5g);

        #ifdef WLEDMM_SHOW_WIFI_SCAN
        // Scan to see what networks are visible
        wifi_scan_config_t scan_config = {
          .ssid = NULL,
          .bssid = NULL,
          .channel = 0,
          .show_hidden = true,
          .scan_type = WIFI_SCAN_TYPE_ACTIVE,
          .scan_time = {
            .active = {.min = 100, .max = 300 },
          }
        };
        
        USER_PRINTLN("Starting scan...");
        esp_err_t scan_err = esp_wifi_scan_start(&scan_config, true);
        USER_PRINTF("Scan returned: %d\n", scan_err);

        uint16_t ap_count = 0;
        esp_wifi_scan_get_ap_num(&ap_count);

        USER_PRINTF("Found %d APs:\n", ap_count);
        if (ap_count > 0) {
          wifi_ap_record_t* ap_list = (wifi_ap_record_t*)malloc(ap_count * sizeof(wifi_ap_record_t));
          esp_wifi_scan_get_ap_records(&ap_count, ap_list);

          for (int i = 0; i < ap_count; i++) {
            USER_PRINTF("  %-24s CH:%3d RSSI:%d %s\n",
              ap_list[i].ssid,
              ap_list[i].primary,
              ap_list[i].rssi,
              ap_list[i].primary >= 36 ? "(5GHz)" : "(2.4GHz)");
          }
          free(ap_list);
        }
        #endif
        #endif



    #ifdef WLED_USE_ETHERNET
      // Initialize TCP/IP network interface

      #if defined(WLED_USE_ETHERNET_ONLY)
      // With coexistence you don't need these again (can crash!)
      ESP_ERROR_CHECK(esp_netif_init());
      ESP_ERROR_CHECK(esp_event_loop_create_default());
      #endif

      #if defined(WLED_BUILD_IDF)
      // The Arduino core ran the network events through its own event system
      // and called WLED's WiFiEvent().  The compatibility layer does that
      // now: it listens for the Ethernet and IP events and hands them over
      // in the Arduino's own spelling.
      wledNetworkEventsBegin();
      #endif

      // Create default Ethernet interface
      // esp_netif_inherent_config_t my_eth_base = _g_esp_netif_inherent_eth_config;
      // my_eth_base.route_prio = 200;
      // esp_netif_config_t cfg = {
      //   .base = &my_eth_base,
      //   .driver = NULL,
      //   .stack = ESP_NETIF_NETSTACK_DEFAULT_ETH,
      // };
      esp_netif_inherent_config_t base_cfg = ESP_NETIF_INHERENT_DEFAULT_ETH();
      // base_cfg.route_prio = 200;

      esp_netif_config_t cfg = {
          .base = &base_cfg,
          .driver = NULL,
          .stack = ESP_NETIF_NETSTACK_DEFAULT_ETH,
      };

      eth_netif = esp_netif_new(&cfg);
      assert(eth_netif);

      #ifdef CONFIG_ETH_USE_ESP32_EMAC
        // Initialize Ethernet driver
        #if defined(WLED_BUILD_IDF)
        // IDF 5.5's ETH_ESP32_EMAC_DEFAULT_CONFIG() cannot be used here: it
        // names its fields out of order, and C++ does not allow that.  The
        // fields are set out instead, in the order the struct declares them,
        // with the same values.
        #if defined(CONFIG_IDF_TARGET_ESP32S31)
        // The S31's board: a gigabit PHY (a YT8531DC) on the chip's RGMII
        // interface.  The pins are the board's own:
        //   SMI    MDC 5, MDIO 6
        //   RGMII  TXD0-3 8-11, TX_CTL 12, TX_CLK 13
        //         RX_CLK 14, RX_CTL 15, RXD3-0 16-19
        // The PHY drives the RX and the TX clock, and it is the source of
        // the 50 MHz reference clock (the chip's own reference clock pin is
        // not used), so clock_phy_ref_gpio is -1.
        eth_esp32_emac_config_t esp32_emac_config = {
            .smi_gpio = {
                .mdc_num = 5,
                .mdio_num = 6,
            },
            .interface = EMAC_DATA_INTERFACE_RGMII,
            .clock_config = {
                .rgmii = {
                    .clock_rx_gpio = 14,
                    .clock_tx_gpio = 13,
                    .clock_phy_ref_gpio = -1,
                },
            },
            .dma_burst_len = ETH_DMA_BURST_LEN_16,
            .intr_priority = 0,
            .emac_dataif_gpio = {
                .rgmii = {
                    .tx_ctl_num = 12,
                    .txd0_num = 8,
                    .txd1_num = 9,
                    .txd2_num = 10,
                    .txd3_num = 11,
                    .rx_ctl_num = 15,
                    .rxd0_num = 19,
                    .rxd1_num = 18,
                    .rxd2_num = 17,
                    .rxd3_num = 16,
                },
            },
            .clock_config_out_in = {
                .rgmii = {
                    .clock_rx_gpio = -1,
                    .clock_tx_gpio = -1,
                    .clock_phy_ref_gpio = -1,
                },
            },
            .mdc_freq_hz = 0,
        };
        #else
        eth_esp32_emac_config_t esp32_emac_config = {
            .smi_gpio = {
                .mdc_num = 31,
                .mdio_num = 52,
            },
            .interface = EMAC_DATA_INTERFACE_RMII,
            .clock_config = {
                .rmii = {
                    .clock_mode = EMAC_CLK_EXT_IN,
                    .clock_gpio = 50,
                },
            },
            .dma_burst_len = ETH_DMA_BURST_LEN_32,
            .intr_priority = 0,
            .emac_dataif_gpio = {
                .rmii = {
                    .tx_en_num = 49,
                    .txd0_num = 34,
                    .txd1_num = 35,
                    .crs_dv_num = 28,
                    .rxd0_num = 29,
                    .rxd1_num = 30,
                },
            },
            .clock_config_out_in = {
                .rmii = {
                    .clock_mode = EMAC_CLK_EXT_IN,
                    .clock_gpio = -1,
                },
            },
            .mdc_freq_hz = 0,
        };
        #endif
        #else
        eth_esp32_emac_config_t esp32_emac_config = ETH_ESP32_EMAC_DEFAULT_CONFIG();
        #endif
        eth_mac_config_t mac_config = ETH_MAC_DEFAULT_CONFIG();
        eth_phy_config_t phy_config = ETH_PHY_DEFAULT_CONFIG();
        esp_eth_mac_t *mac = esp_eth_mac_new_esp32(&esp32_emac_config, &mac_config);
        esp_eth_phy_t *phy = nullptr;
        #if defined(CONFIG_IDF_TARGET_ESP32S31)
        // The S31's board has a YT8531DC on it.  Its address is strapped
        // on the board and the driver finds it, and GPIO 7 is the PHY's
        // power line - the driver pulses it to bring the PHY up.
        phy_config.phy_addr = ESP_ETH_PHY_ADDR_AUTO;
        phy_config.reset_gpio_num = 7;
        phy = esp_eth_phy_new_yt8531(&phy_config);
        #else
        esp32_emac_config.smi_gpio.mdc_num = 31;
        esp32_emac_config.smi_gpio.mdio_num = 52;
        phy_config.phy_addr = 1; // Set PHY address
        phy_config.reset_gpio_num = 51; // Set PHY reset GPIO number
        phy = esp_eth_phy_new_ip101(&phy_config);
        #endif

        esp_eth_config_t config = ETH_DEFAULT_CONFIG(mac, phy);

        ESP_ERROR_CHECK(esp_eth_driver_install(&config, &eth_handle));

        #if defined(CONFIG_IDF_TARGET_ESP32S31)
        // RGMII needs the clock delays set on the PHY: about 2 ns on the RX
        // clock (the coarse stage) and about 2 ns on the TX clock (13 steps
        // of 150 ps).  The Arduino core sets the same delays on this board.
        {
          yt8531_rgmii_clk_delay_config_t delays = {
              .rxc_dly_en = true,
              .rx_delay_sel = 0,
              .tx_delay_sel = 13,
              .tx_delay_sel_fe = 13,
          };
          ESP_ERROR_CHECK(esp_eth_ioctl(eth_handle, static_cast<esp_eth_io_cmd_t>(YT8531_ETH_CMD_S_RGMII_CLK_DELAY), &delays));
        }
        #endif

#ifdef WLED_ENABLE_COLORLIGHT
        // ColorLight mode: Skip IP stack attachment for raw Layer 2 operation
        USER_PRINTLN(F("[Ethernet] ColorLight mode: Skipping IP stack (raw Ethernet only)"));
#else
        ESP_ERROR_CHECK(esp_netif_attach(eth_netif, esp_eth_new_netif_glue(eth_handle)));
        Network.setHostname(hostname);
#endif

        // Register event handler for Ethernet events.
        // The handler is registered BEFORE the driver is started: the link
        // can come up in the same tick as the start, and the event would
        // then be missed.
        ESP_ERROR_CHECK(esp_event_handler_register(ETH_EVENT, ESP_EVENT_ANY_ID, &eth_event_handler, NULL));

#ifndef WLED_ENABLE_COLORLIGHT
        // Only register IP events if not using ColorLight
        ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_ETH_GOT_IP, &got_ip_event_handler, NULL));
#endif

        // Start Ethernet driver
        ESP_ERROR_CHECK(esp_eth_start(eth_handle));

      #elif defined(CONFIG_ETH_USE_SPI_ETHERNET) && defined(CONFIG_ETH_SPI_ETHERNET_W5500)
        USER_PRINTLN("Setup W5500 for ESP32-C5 (IDF v5)...");

        // --- PIN DEFINITIONS (Native IO MUX for SPI2 on C5) ---
        gpio_num_t w5500_miso = GPIO_NUM_2;
        gpio_num_t w5500_mosi = GPIO_NUM_7;
        gpio_num_t w5500_sclk = GPIO_NUM_6;
        gpio_num_t w5500_csss = GPIO_NUM_10;
        gpio_num_t w5500_rset = GPIO_NUM_24;
        // Note: We are using Polling Mode, so Interrupt Pin is not used here.

        // Define Host
        #define W5500_HOST_ID SPI2_HOST

        // 1. SPI Bus Config
        // Note: Strict order is required for C++ compilers
        spi_bus_config_t buscfg = {
            .mosi_io_num = w5500_mosi,
            .miso_io_num = w5500_miso,
            .sclk_io_num = w5500_sclk,
            .quadwp_io_num = -1,
            .quadhd_io_num = -1,
            .data4_io_num = -1,
            .data5_io_num = -1,
            .data6_io_num = -1,
            .data7_io_num = -1,
            .max_transfer_sz = 4092,
        };

        ESP_ERROR_CHECK(spi_bus_initialize(W5500_HOST_ID, &buscfg, SPI_DMA_CH_AUTO));

        // 2. SPI Device Config
        spi_device_interface_config_t spi_devcfg = {
            .mode = 0,
            .clock_speed_hz = 12 * 1000 * 1000, // Reduced to 12MHz for stability
            .spics_io_num = w5500_csss,
            .queue_size = 1
        };

        // 3. W5500 Config (Polling Mode)
        eth_w5500_config_t w5500_config = ETH_W5500_DEFAULT_CONFIG(W5500_HOST_ID, &spi_devcfg);
        w5500_config.int_gpio_num = -1;  // Disable Interrupts (Polling Mode)
        w5500_config.poll_period_ms = 10; // Poll every 10ms

        eth_mac_config_t mac_config = ETH_MAC_DEFAULT_CONFIG();
        mac_config.sw_reset_timeout_ms = 1000;

        eth_phy_config_t phy_config = ETH_PHY_DEFAULT_CONFIG();
        phy_config.reset_gpio_num = w5500_rset;
        phy_config.phy_addr = -1;

        // 4. Create Driver Instances
        esp_eth_mac_t* mac = esp_eth_mac_new_w5500(&w5500_config, &mac_config);
        esp_eth_phy_t* phy = esp_eth_phy_new_w5500(&phy_config);

        esp_eth_config_t config = ETH_DEFAULT_CONFIG(mac, phy);

        // 5. Install Driver
        ESP_ERROR_CHECK(esp_eth_driver_install(&config, &eth_handle));

#ifdef WLED_ENABLE_COLORLIGHT
        // ColorLight mode: Skip IP stack attachment for raw Layer 2 operation
        USER_PRINTLN(F("[Ethernet] ColorLight mode: Skipping IP stack (raw Ethernet only)"));
#else
        // 6. Attach to Netif (This AUTOMATICALLY registers the default handlers in v5)
        ESP_ERROR_CHECK(esp_netif_attach(eth_netif, esp_eth_new_netif_glue(eth_handle)));
#endif

        // 7. Start Driver
        ESP_ERROR_CHECK(esp_eth_start(eth_handle));

        // 8. VERIFY MAC ADDRESS (Debugging Step)
        // If this prints 00:00:00..., your SPI MISO line is likely broken.
        uint8_t mac_addr[6] = { 0 };
        esp_eth_ioctl(eth_handle, ETH_CMD_G_MAC_ADDR, mac_addr);
        USER_PRINTF("W5500 MAC: %02x:%02x:%02x:%02x:%02x:%02x\n",
          mac_addr[0], mac_addr[1], mac_addr[2], mac_addr[3], mac_addr[4], mac_addr[5]);

        // 9. Register Application Events
        ESP_ERROR_CHECK(esp_event_handler_register(ETH_EVENT, ESP_EVENT_ANY_ID, &eth_event_handler, NULL));
#ifndef WLED_ENABLE_COLORLIGHT
        // Only register IP events if not using ColorLight
        ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_ETH_GOT_IP, &got_ip_event_handler, NULL));
#endif
      #endif
    #endif
  #endif

  //Serial0.setDebugOutput(false);
  #if CORE_DEBUG_LEVEL || defined(WLED_DEBUG_HEAP) || defined(WLED_DEBUG)
  Serial.setDebugOutput(true);  // enables kernel debug messages on Serial
  #endif
  USER_FLUSH(); delay(100);
  USER_PRINTLN();
  USER_PRINT(F("---WLED "));
  #ifdef WLEDMM_FASTPATH
  USER_PRINT("=FASTPATH= ");
  #endif
  USER_PRINT(versionString);
  USER_PRINT(" ");
  USER_PRINT(VERSION);
  USER_PRINTLN(F(" INIT---"));
  #ifdef WLED_RELEASE_NAME
  USER_PRINTF(" WLEDMM_%s %s, build %s.\n", versionString, releaseString, TOSTRING(VERSION)); // WLEDMM specific
  #endif

  const esp_partition_t *running_partition = esp_ota_get_running_partition();
  USER_PRINTF("Running from: %s which is %u bytes and type %u subtype %u at address %x\n",running_partition->label,running_partition->size,running_partition->type,running_partition->subtype,running_partition->address);

  DEBUG_PRINT(F("esp32 "));
  DEBUG_PRINTLN(ESP.getSdkVersion());
  #if defined(ESP_ARDUINO_VERSION)
    //DEBUG_PRINTF(F("arduino-esp32  0x%06x\n"), ESP_ARDUINO_VERSION);
    DEBUG_PRINTF("arduino-esp32 v%d.%d.%d\n", int(ESP_ARDUINO_VERSION_MAJOR), int(ESP_ARDUINO_VERSION_MINOR), int(ESP_ARDUINO_VERSION_PATCH));  // availeable since v2.0.0
  #else
    DEBUG_PRINTLN(F("arduino-esp32 v1.0.x\n"));  // we can't say in more detail.
  #endif

  USER_PRINT(F("CPU:   ")); USER_PRINT(ESP.getChipModel());
  #if !defined (CONFIG_IDF_TARGET_ESP32C5)
  USER_PRINT(F(" rev.")); USER_PRINT(ESP.getChipRevision());
  #endif
  USER_PRINT(F(", ")); USER_PRINT(ESP.getChipCores()); USER_PRINT(F(" core(s)"));
  USER_PRINT(F(", ")); USER_PRINT(ESP.getCpuFreqMHz()/1000/1000); USER_PRINTLN(F("MHz."));

  // WLEDMM begin
  delay(20); USER_FLUSH(); // drain serial output buffers
  USER_PRINT(F("CPU    "));
  esp_reset_reason_t resetReason = getRestartReason();
  USER_PRINT(restartCode2InfoLong(resetReason));
  USER_PRINT(F(" (code "));
  USER_PRINT((int)resetReason);
  USER_PRINT(F("). "));
  int core0code = getCoreResetReason(0);
  int core1code = getCoreResetReason(1);
  USER_PRINTF("Core#0 %s (%d)", resetCode2Info(core0code).c_str(), core0code);
  if (core1code > 0) {USER_PRINTF("; Core#1 %s (%d)", resetCode2Info(core1code).c_str(), core1code);}
  USER_PRINTLN(F("."));
  if ((core0code > 1) && (core0code <= 20) && (core0code != 3) && (core0code != 12) && (core0code != 14)) errorFlag = ERR_SYS_REBOOT; // abnormal reboot
  if ((resetReason >= 4) && (resetReason < 10)) errorFlag = ERR_SYS_REBOOT; // abnormal reboot (crash, brownout, watchdog, etc)
  if ((resetReason == ESP_RST_BROWNOUT) || (core0code == 15)) errorFlag = ERR_SYS_BROWNOUT; // brownout detected
  // WLEDMM end

  USER_PRINT(F("FLASH: ")); USER_PRINT((ESP.getFlashChipSize()/1024)/1024);
  // USER_PRINT(F("MB, Mode ")); USER_PRINT(ESP.getFlashChipMode());
  #ifdef WLED_DEBUG
  // switch (ESP.getFlashChipMode()) {
  //   // missing: Octal modes
  //   case FM_QIO:  DEBUG_PRINT(F(" (QIO)")); break;
  //   case FM_QOUT: DEBUG_PRINT(F(" (QOUT)"));break;
  //   case FM_DIO:  DEBUG_PRINT(F(" (DIO)")); break;
  //   case FM_DOUT: DEBUG_PRINT(F(" (DOUT)"));break;
  //   #if defined(CONFIG_IDF_TARGET_ESP32S3) && CONFIG_ESPTOOLPY_FLASHMODE_OPI
  //     case FM_FAST_READ: DEBUG_PRINT(F(" (OPI)"));break;
  //   #else
  //     case FM_FAST_READ: DEBUG_PRINT(F(" (fast_read)"));break;
  //   #endif
  //   case FM_SLOW_READ: DEBUG_PRINT(F(" (slow_read)"));break;
  //   default: break;
  // }
  #endif
  USER_PRINT(F(", speed ")); USER_PRINT(ESP.getFlashChipSpeed()/1000000);USER_PRINTLN(F("MHz."));
  
  #if defined(WLED_DEBUG) && defined(ARDUINO_ARCH_ESP32) && !defined(CONFIG_IDF_TARGET_ESP32C6) && !defined(CONFIG_IDF_TARGET_ESP32P4)
  showRealSpeed();
  #endif

  DEBUG_PRINT(F("heap ")); DEBUG_PRINTLN(ESP.getFreeHeap());

  #if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(4, 4, 0)  // unfortunately not available in older framework versions
  DEBUG_PRINT(F("\nArduino  max stack  ")); DEBUG_PRINTLN(getArduinoLoopTaskStackSize());
  #endif
  DEBUG_PRINTF("%s min free stack %d\n", pcTaskGetTaskName(NULL), uxTaskGetStackHighWaterMark(NULL)); //WLEDMM

#if defined(BOARD_HAS_PSRAM) || defined(CONFIG_ESPTOOLPY_FLASHMODE_OPI)
  //psramInit(); //WLEDMM?? softhack007: not sure if explicit init is really needed ... lets disable it here and see if that works
  #if defined(CONFIG_IDF_TARGET_ESP32S3)
    #if CONFIG_ESPTOOLPY_FLASHMODE_OPI || (CONFIG_SPIRAM_MODE_OCT && defined(BOARD_HAS_PSRAM))
      // S3: reserve GPIO 33-37 for "octal" PSRAM
      managed_pin_type pins[] = { {33, true}, {34, true}, {35, true}, {36, true}, {37, true} };
      pinManager.allocateMultiplePins(pins, sizeof(pins)/sizeof(managed_pin_type), PinOwner::SPI_RAM);
    #endif
  #elif defined(CONFIG_IDF_TARGET_ESP32S2)
  // S2: reserve GPIO 26-32 for PSRAM (may fail due to isPinOk() but that will also prevent other allocation)
  //managed_pin_type pins[] = { {26, true}, {27, true}, {28, true}, {29, true}, {30, true}, {31, true}, {32, true} };
  //pinManager.allocateMultiplePins(pins, sizeof(pins)/sizeof(managed_pin_type), PinOwner::SPI_RAM);
  #elif defined(CONFIG_IDF_TARGET_ESP32C3)
  // C3: reserve GPIO 12-17 for PSRAM (may fail due to isPinOk() but that will also prevent other allocation)
  //managed_pin_type pins[] = { {12, true}, {13, true}, {14, true}, {15, true}, {16, true}, {17, true} };
  //pinManager.allocateMultiplePins(pins, sizeof(pins)/sizeof(managed_pin_type), PinOwner::SPI_RAM);
  #elif defined(CONFIG_IDF_TARGET_ESP32P4)
  // ESP32-P4 peripherals are hidden from GPIO map, including PSRAM - so we don't need to further hide them.
  // GPIO > 36 are not powered/configured for Arduino-ESP32 by default.
  // fix from https://esp32.com/viewtopic.php?t=45334 thanks to microfoundry

  // WLEDMM: the HDMI bridge is optional hardware - some boards have one, some
  // get one through the MIPI-DSI connector, some have neither.  Ask the bus
  // once, here, because it decides who owns LDO channel 3: the bridge's
  // display stack needs it at 2.5V for the MIPI DSI PHY, while a board
  // without a bridge wants the 3.3V rail for the high GPIOs.
  #if defined(WLEDMM_DISPLAY_MODE)
  const bool hdmiChip = hdmi_bridge_present();
  if (!hdmiChip) USER_PRINTLN("HDMI: no LT8912B bridge on the I2C bus - HDMI disabled");
  #else
  const bool hdmiChip = false;
  #endif

  esp_ldo_channel_config_t config2 = {
    .chan_id = 3,  // discovered by trial and error
    .voltage_mv = 3300,
    .flags = {
      .adjustable = 1,
      .owned_by_hw = 0,
      .bypass = 0
    }
  };

  // Create configuration for LDO index 3
  esp_ldo_channel_config_t config3 = {
    .chan_id = 4,  // discovered by trial and error
    .voltage_mv = 3300,
    .flags = {
      .adjustable = 1,
      .owned_by_hw = 0,
      .bypass = 0
    }
  };

  // Try to acquire both channels
  // WLEDMM: skip the chan_id=3 acquire when a bridge is there — hdmi_setup()
  // takes ownership of chan_id=3 at 2.5V for the MIPI DSI PHY, and the IDF
  // blocks re-acquiring an adjustable channel that's already held.
  if (!hdmiChip) {
    if (esp_ldo_acquire_channel(&config2, &ldo2) == ESP_OK) {
      DEBUG_PRINTLN("LDO index 2 acquired");
    } else {
      USER_PRINTLN("Failed to acquire LDO index 2");
    }


    if (esp_ldo_acquire_channel(&config3, &ldo3) == ESP_OK) {
      DEBUG_PRINTLN("LDO index 3 acquired");
    } else {
      USER_PRINTLN("Failed to acquire LDO index 3 - higher GPOIOs may be unavailable.");
    }
  }
  #elif defined(CONFIG_IDF_TARGET_ESP32C5)
  // The C5's PSRAM is in the package, not on pins: there is nothing to
  // reserve, and reserving GPIO16/17 only takes two usable pins away.
  #else
  // GPIO16/GPIO17 reserved for SPI RAM
  managed_pin_type pins[] = { {16, true}, {17, true} };
  pinManager.allocateMultiplePins(pins, sizeof(pins)/sizeof(managed_pin_type), PinOwner::SPI_RAM);
  #endif
  
  #ifdef SOC_RX0
  pinManager.allocatePin(SOC_RX0, false, PinOwner::DebugOut);
  #endif
  #ifdef SOC_TX0
  pinManager.allocatePin(SOC_TX0, true, PinOwner::DebugOut);
  #endif

  #if defined(BOARD_HAS_PSRAM) && (defined(WLED_USE_PSRAM) || defined(WLED_USE_PSRAM_JSON))       // WLEDMM
  if (psramFound()) {  // OK use
    DEBUG_PRINT(F("Total PSRAM: ")); DEBUG_PRINT(ESP.getPsramSize()/1024); DEBUG_PRINTLN("kB");
    DEBUG_PRINT(F("Free PSRAM : ")); DEBUG_PRINT(ESP.getFreePsram()/1024); DEBUG_PRINTLN("kB");
  }
  #else
    DEBUG_PRINTLN(F("PSRAM not used."));
  #endif
#endif
#ifdef CONFIG_SOC_PPA_SUPPORTED
  ESP_ERROR_CHECK(ppa_register_client(&ppa_blend_config, &ppa_blend_handle));
  ESP_ERROR_CHECK(ppa_register_client(&ppa_fill_config, &ppa_fill_handle));
  ESP_ERROR_CHECK(ppa_register_client(&ppa_srm_config, &ppa_srm_handle));
  ESP_ERROR_CHECK(ppa_register_client(&ppa_srm_config, &preview_ppa_srm_handle));
  ESP_ERROR_CHECK(jpeg_new_decoder_engine(&decode_eng_cfg, &jpgd_handle));
#endif
// #if defined(CONFIG_IDF_TARGET_ESP32P4) && defined(SOC_USB_OTG_SUPPORTED)
//   DEBUG_PRINTLN("Initializing USB Host...");
//   app_queue = xQueueCreate(APP_QUEUE_SIZE, sizeof(app_message_t));
//   if (!app_queue) {
//     DEBUG_PRINTLN( "Failed to create USB Host app_queue");
//     return;
//   }
//   xTaskCreatePinnedToCore(usb_task, "usb_task", 8192, NULL, 2, NULL, 0);
//   DEBUG_PRINTLN("Setup complete. Waiting for USB Host events.");
// #endif

  if ((strncmp("ESP32-PICO", ESP.getChipModel(), 10) == 0) || (strncmp("ESP32-U4WDH", ESP.getChipModel(), 11) == 0))
  { // WLEDMM detect pico board and esp32-mini1 board at runtime
    // special handling for PICO-D4: gpio16+17 are in use for onboard SPI FLASH (not PSRAM)
    managed_pin_type pins[] = { {16, true}, {17, true} };
    pinManager.allocateMultiplePins(pins, sizeof(pins)/sizeof(managed_pin_type), PinOwner::SPI_RAM);
  }

  //DEBUG_PRINT(F("LEDs inited. heap usage ~"));
  //DEBUG_PRINTLN(heapPreAlloc - ESP.getFreeHeap());
  USER_FLUSH();  // WLEDMM flush buffer now, before anything time-critical is started.

  pinManager.manageDebugTXPin();

#ifdef WLED_ENABLE_DMX //reserve GPIO2 as hardcoded DMX pin
  pinManager.allocatePin(2, true, PinOwner::DMX);
#endif

#if defined(BOARD_HAS_PSRAM)
  if (psramFound()) {  // OK use
    DEBUG_PRINT(F("\nfree heap ")); DEBUG_PRINTLN(ESP.getFreeHeap());
    USER_PRINTLN(F("JSON gabage collection (initial)."));
    // doc.garbageCollect();   // WLEDMM experimental - this seems to move the complete doc[] into PSRAM TroyHacks FIXME this is just to make IDF 5.5 work
	  USER_PRINT(F("PSRAM in use:")); USER_PRINT(int(ESP.getPsramSize() - ESP.getFreePsram())); USER_PRINTLN(F(" Bytes."));
    DEBUG_PRINT(F("free heap ")); DEBUG_PRINTLN(ESP.getFreeHeap());
  }
#endif

// WLEDMM experimental: support for single neoPixel on Adafruit boards
#if 0
  //#ifdef PIN_NEOPIXEL
  //pinManager.allocatePin(PIN_NEOPIXEL, true, PinOwner::BusDigital);
  //#endif
  #ifdef NEOPIXEL_POWER
    pinManager.allocatePin(NEOPIXEL_POWER, true, PinOwner::Relay);  // just to ensure this GPIO will not get used for other purposes
    pinMode(NEOPIXEL_POWER, OUTPUT);
    digitalWrite(NEOPIXEL_POWER, HIGH);
  #endif
  #ifdef NEOPIXEL_I2C_POWER
    pinManager.allocatePin(NEOPIXEL_I2C_POWER, true, PinOwner::Relay);  // just to ensure this GPIO will not get used for other purposes
    pinMode(NEOPIXEL_I2C_POWER, OUTPUT);
    digitalWrite(NEOPIXEL_I2C_POWER, HIGH);
  #endif
#endif

  USER_PRINTLN();
  DEBUG_PRINTLN(F("Registering usermods ..."));
  registerUsermods();

  DEBUG_PRINT(F("heap ")); DEBUG_PRINTLN(ESP.getFreeHeap());
  #ifdef ARDUINO_ARCH_ESP32
    DEBUG_PRINTF("%s min free stack %d\n", pcTaskGetTaskName(NULL), uxTaskGetStackHighWaterMark(NULL)); //WLEDMM
  #endif

  for (uint8_t i=1; i<WLED_MAX_BUTTONS; i++) btnPin[i] = -1;

#ifdef WLED_ADD_EEPROM_SUPPORT
  else deEEP();
#else
  initPresetsFile();
  buildPresetCache();
#endif
  updateFSInfo();

  USER_PRINT(F("done Mounting FS; "));
  USER_PRINT(((fsBytesTotal-fsBytesUsed)/1024)); USER_PRINTLN(F(" kB free.\n"));

  escapedMac = Network.getEscapedMac();

  WLED_SET_AP_SSID(); // otherwise it is empty on first boot until config is saved

  DEBUG_PRINTLN(F("Reading config"));
  deserializeConfigFromFS();
  onload_loadedLedmap = loadedLedmap;

  // The SD card.  The card's pins (39 to 44) and its power line (45) are
  // the P4's, and the code that mounts it is inside the P4's block above,
  // so it is the P4's here too.  The S31 has an SDMMC slot of its own, but
  // its pins are not known here yet.
  #if defined(CONFIG_IDF_TARGET_ESP32P4) && defined(SOC_SDMMC_HOST_SUPPORTED)
  err_t sdcarderr = mount_sdcard();
  if (sdcarderr == ESP_OK) {
    USER_PRINT("Backup of LittleFS to SD Card... ");
    backupLittleFStoSD();
    USER_PRINTLN("Done!");
    USER_PRINT("Starting SD card preload... ");
    ImageCacheManager::getInstance().startPreload("/sdcard");
    // ImageCacheManager::getInstance().waitUntilIdle(); // TroyHacks: TODO/Investigate/FIXME
    USER_PRINTLN("Done!");
  }
  #endif 

  #if defined(CONFIG_IDF_TARGET_ESP32P4) && defined(SOC_USB_OTG_SUPPORTED)
  DEBUG_PRINTLN("Initializing USB Host...");
  app_queue = xQueueCreate(APP_QUEUE_SIZE, sizeof(app_message_t));
  if (!app_queue) {
    DEBUG_PRINTLN("Failed to create USB Host app_queue");
    return;
  }
  // The USB host task is started further down, after the usermods' setup -
  // see the note there.
  #endif

#if defined(STATUSLED) && STATUSLED>=0
  if (!pinManager.isPinAllocated(STATUSLED)) {
    // NOTE: Special case: The status LED should *NOT* be allocated.
    //       See comments in handleStatusLed().
    pinMode(STATUSLED, OUTPUT);
  }
#endif
  #if defined(CONFIG_IDF_TARGET_ESP32P4)
  esp_ldo_dump(stdout);
  #endif
  DEBUG_PRINTLN(F("Initializing strip"));
  beginStrip();
  DEBUG_PRINT(F("heap ")); DEBUG_PRINTLN(ESP.getFreeHeap());

  USER_PRINTLN(F("\nUsermods setup ..."));
  userSetup();
  usermods.setup();
  DEBUG_PRINT(F("heap ")); DEBUG_PRINTLN(ESP.getFreeHeap());

  #if defined(CONFIG_IDF_TARGET_ESP32P4) && defined(SOC_USB_OTG_SUPPORTED)
  // The USB host task.
  //
  // It lives on core 1, not core 0. On core 0 it was one notch above the
  // task that runs the usermods' loop ("Background", priority 1), so
  // every USB event preempted the very task that paints the F1's pads
  // and pushes the deck's pictures - and the pads froze while the
  // buttons kept working.
  //
  // Its priority is 5, just under the AudioReactive's 6: the analysis and
  // the beat detection must not be delayed by USB traffic, and the USB
  // must not be delayed by the LED rendering.
  //
  // It is started HERE, after the usermods' setup, and not before it: a
  // device that is plugged in when the board comes up enumerates in the
  // first milliseconds, and it has to find the HID control surface's
  // profiles already loaded.  Behind a hub it never shows up - the hub
  // enumerates first and the device behind it comes later - but plugged
  // straight into the board it does, and the control surface was then
  // matched against an empty list of profiles and let go.
  // Its stack is 16384 and not 8192: when the USB stack goes into its error
  // path - every URB refused with ESP_ERR_INVALID_STATE - the calls get
  // deeper, and 8192 was not enough.  The stack is in internal RAM.
  xTaskCreatePinnedToCore(usb_task, "usb_task", 16384, NULL, 5, NULL, 1);
  DEBUG_PRINTLN("Setup complete. Waiting for USB Host events.");
  #endif

  if (strcmp(clientSSID, DEFAULT_CLIENT_SSID) == 0) {
    #ifndef WLED_USE_ETHERNET_ONLY
    showWelcomePage = true;
    #endif
  }

  // fill in unique mdns default
  sprintf_P(cmDNS, PSTR("wled-%*s"), 6, escapedMac.c_str() + 6);

#ifndef WLED_DISABLE_OTA
  if (aOtaEnabled) {
    ArduinoOTA.onStart([]() {
      WLED::instance().disableWatchdog();
      DEBUG_PRINTLN(F("Start ArduinoOTA"));
    });
    ArduinoOTA.onError([](ota_error_t error) {
      // reenable watchdog on failed update
      WLED::instance().enableWatchdog();
    });
    if (strlen(cmDNS) > 0)
      ArduinoOTA.setHostname(cmDNS);
  }
#endif
#ifdef WLED_ENABLE_DMX
  initDMXOutput();
#endif
#ifdef WLED_ENABLE_DMX_INPUT
  dmxInput.init(dmxInputReceivePin, dmxInputTransmitPin, dmxInputEnablePin, dmxInputPort);
#endif

  // HTTP server page init
  DEBUG_PRINTLN(F("initServer"));
  initServer();
  DEBUG_PRINT(F("heap ")); DEBUG_PRINTLN(ESP.getFreeHeap());
  #ifdef ARDUINO_ARCH_ESP32
  DEBUG_PRINT(pcTaskGetTaskName(NULL)); DEBUG_PRINT(F(" free stack ")); DEBUG_PRINTLN(uxTaskGetStackHighWaterMark(NULL));
  #endif

  // Seed FastLED random functions with an esp random value, which already works properly at this point.
  uint32_t seed32 = esp_random();
  seed32 ^= random(0, INT32_MAX);  // WLEDMM some extra entropy (for older frameworks where esp_ramdom alone might be too predictable after startup)

  random16_set_seed((uint16_t)((seed32 & 0xFFFF) ^ (seed32 >> 16)));

  #if WLED_WATCHDOG_TIMEOUT > 0
  enableWatchdog();
  #endif

  #if defined(WLED_DISABLE_BROWNOUT_DET)
  WRITE_PERI_REG(RTC_CNTL_BROWN_OUT_REG, 1); //enable brownout detector
  #endif
  
  #ifdef ARDUINO_RUNNING_CORE
    DEBUG_PRINTF("Arduino core=%d (loop is now on core #%d)\n", int(ARDUINO_RUNNING_CORE), int(xPortGetCoreID()));
  #endif
    #ifdef ARDUINO_EVENT_RUNNING_CORE
    DEBUG_PRINTF("Arduino Event core=%d\n", int(ARDUINO_EVENT_RUNNING_CORE));
    #endif

    // WLEDMM : dump GPIO infos (experimental, UI integration pending)
    //#ifdef WLED_DEBUG
    USER_PRINTLN(F("\nGPIO\t| Assigned to\t\t| Info"));
    USER_PRINTLN(F("--------|-----------------------|------------"));
    for (int pinNr = 0; pinNr < WLED_NUM_PINS; pinNr++) { // 49 = highest PIN on ESP32-S3
      #if defined(CONFIG_IDF_TARGET_ESP32S3)
      if ((pinManager.isPinOk(pinNr, false)) || (pinNr > 18 && pinNr < 21)) {  // softhack007: list USB pins
        #else
      if (pinManager.isPinOk(pinNr, false)) {
        #endif
        //if ((!pinManager.isPinAllocated(pinNr)) && (pinManager.getPinSpecialText(pinNr).length() == 0)) continue;      // un-comment to hide no-name,unused GPIO pins
        bool is_inOut = pinManager.isPinOk(pinNr, true);
        #if 0 // for testing
        USER_PRINT(pinManager.isPinAnalog(pinNr) ? "A" : " ");
        USER_PRINT(pinManager.isPinADC1(pinNr) ? "1" : " ");
        USER_PRINT(pinManager.isPinADC2(pinNr) ? "2" : " ");
        USER_PRINT(pinManager.isPinTouch(pinNr) ? "T" : " ");
        USER_PRINT(pinManager.isPinPWM(pinNr) ? " P" : "  ");
        USER_PRINT(pinManager.isPinINT(pinNr) ? "I " : "  ");
        #endif
        USER_PRINTF("%s  %2d\t  %-17s %s\t  %s\n",
          (is_inOut ? "i/o" : "in "),
          pinNr,
          pinManager.getPinOwnerText(pinNr).c_str(),
          pinManager.getPinConflicts(pinNr).c_str(),
          pinManager.getPinSpecialText(pinNr).c_str()
        );
        USER_FLUSH();  // avoid lost lines (Serial buffer overflow)
      }
    }

    #if !defined(CONFIG_IDF_TARGET_ESP32C5)
    scanI2C();
    #endif

    strip.createLedmapBinaryCache();

#if defined(CONFIG_IDF_TARGET_ESP32P4) && defined(WLEDMM_DISPLAY_MODE)
    hdmi_setup();
#endif // CONFIG_IDF_TARGET_ESP32P4 && WLEDMM_DISPLAY_MODE

    xSemaphoreGive(busMutex);

    xTaskCreatePinnedToCore(
    background_loop_blocking,  // Task function
    "BG_Blocking",    // Name
    6244,             // Stack size in words (was 24000)
    NULL,             // Parameters
    1,                // Priority
    NULL,             // Task handle (optional)
    0                 // Core ID (0 or 1)
    );

    xTaskCreatePinnedToCore(
    background_loop_nonblocking,  // Task function
    "Background",     // Name
    10000,             // Stack size in words (was 24000)
    NULL,             // Parameters
    1,                // Priority
    NULL,             // Task handle (optional)
    0                 // Core ID (0 or 1)
    );

    #if defined(ENABLE_VL53L8CX)
    pinMode(TOF_INT_PIN, INPUT_PULLUP);
    sensor_vl53l8cx_top.begin();
    sensor_vl53l8cx_top.init();
    sensor_vl53l8cx_top.set_resolution(vl53l8cx_res);
    sensor_vl53l8cx_top.set_detection_thresholds_enable(0);
    sensor_vl53l8cx_top.set_ranging_mode(VL53L8CX_RANGING_MODE_AUTONOMOUS);
    sensor_vl53l8cx_top.set_external_sync_pin_enable(1);
    sensor_vl53l8cx_top.calibrate_xtalk(3, 1, 1000); // this "fails" but does something important anyway. 
    sensor_vl53l8cx_top.set_ranging_frequency_hz(30);
    sensor_vl53l8cx_top.start_ranging();
    attachInterrupt(digitalPinToInterrupt(TOF_INT_PIN), tofISR, FALLING);

    vl53l8cxMutex = xSemaphoreCreateMutex();
    xTaskCreatePinnedToCore(
      sensorTask,     // Function
      "VL53l8CXTask", // Name
      8000,           // Stack size
      NULL,           // Params
      1,              // Priority (Low)
      NULL,           // Handle
      0               // Core 0 (App Core) or 1
    );
    #endif

    USER_PRINT(F("Free heap ")); USER_PRINTLN(ESP.getFreeHeap());USER_PRINTLN();
    USER_PRINTLN(F("WLED initialization done.\n"));

    serial_drain();
    Serial.flush();
    delay(50);
    
    // WLEDMM end
} // endsetup

void WLED::beginStrip() {
  // Initialize NeoPixel Strip and button
  strip.fill(BLACK);    // WLEDMM avoids random colors at power-on
  strip.finalizeInit(); // busses created during deserializeConfig()
  strip.makeAutoSegments();
  strip.setBrightness(0, true); // WLEDMM directly apply BLACK (no transition time)
  strip.setShowCallback(handleOverlayDraw);

  if (turnOnAtBoot) {
    if (briS > 0) bri = briS;
    else if (bri == 0) bri = 128;
  } else {
    // fix for #3196
    briLast = briS; bri = 0;
    strip.fill(BLACK);
    strip.show();
  }
  if (bootPreset > 0) {
    applyPreset(bootPreset, CALL_MODE_INIT);
  }
  colorUpdated(CALL_MODE_INIT);

  // init relay pin
  if (rlyPin>=0) {
    // if (strip.isUpdating()) delay(FRAMETIME_FIXED); // WLEDMM ensure that no background led communication is happening while powering on the strip
    digitalWrite(rlyPin, (rlyMde ? bri : !bri));
    delay(75); // wait for relay to switch and power to stabilize
    strip.show(); // update LEDs
    delay(5);
  }
}

void WLED::initAP(bool resetAP) {
  
  #if defined(WLED_USE_ETHERNET_ONLY)
  return; // we can't start the AP in Ethernet-only mode as there's no WIFi
  #endif

  if (apBehavior == AP_BEHAVIOR_BUTTON_ONLY && !resetAP)
    return;

  if (resetAP) {
    WLED_SET_AP_SSID();
    strcpy_P(apPass, PSTR(WLED_AP_PASS));
  }
  USER_PRINT(F("Opening access point "));
  USER_PRINTLN(apSSID);

  ESP_ERROR_CHECK_WITHOUT_ABORT(esp_wifi_stop());

  // Check if we have valid STA credentials
  bool hasValidSTA = strlen(clientSSID) > 0 &&
    strcmp(clientSSID, "Your_Network") != 0 &&
    strcmp(clientSSID, DEFAULT_CLIENT_SSID) != 0;

  if (hasValidSTA) {
    // APSTA mode - run both AP and try to connect to configured network
    ESP_ERROR_CHECK_WITHOUT_ABORT(esp_wifi_set_mode(WIFI_MODE_APSTA));
    vTaskDelay(pdMS_TO_TICKS(100));
    USER_PRINTLN("Checking WiFi Stuff");

    wifi_band_mode_t band_mode;
    esp_wifi_get_band_mode(&band_mode);
    USER_PRINTF("Band mode: %s\n", wifi_band_mode_to_string(band_mode));

    wifi_protocols_t protocols;
    esp_wifi_get_protocols(WIFI_IF_STA, &protocols);
    print_wifi_protocols("2.4GHz protocols before set:", protocols.ghz_2g);
    if (band_mode != WIFI_BAND_MODE_2G_ONLY) print_wifi_protocols("5GHz protocols before set:", protocols.ghz_5g);

    wifi_country_t country_check;
    esp_wifi_get_country(&country_check);
    USER_PRINTF("Country: %.2s, channels %d-%d\n", country_check.cc, country_check.schan, country_check.schan + country_check.nchan - 1);

    wifi_protocols_t xprotocols;
    wifi_bandwidths_t bw_config;

    if (band_mode != WIFI_BAND_MODE_2G_ONLY) {
      xprotocols = {
        .ghz_2g = WIFI_PROTOCOL_11B | WIFI_PROTOCOL_11G | WIFI_PROTOCOL_11N,
        .ghz_5g = WIFI_PROTOCOL_11A | WIFI_PROTOCOL_11N
      };
      ESP_ERROR_CHECK_WITHOUT_ABORT(esp_wifi_set_protocols(WIFI_IF_STA, &xprotocols));
      bw_config = {
        .ghz_2g = WIFI_BW40,
        .ghz_5g = WIFI_BW40,
      };
      esp_err_t err = esp_wifi_set_bandwidths(WIFI_IF_STA, &bw_config);
      USER_PRINTF("Set bandwidths result: %d (%s)\n", err, esp_err_to_name(err));
    } else {
      ESP_ERROR_CHECK_WITHOUT_ABORT(esp_wifi_set_protocol(WIFI_IF_STA, WIFI_PROTOCOL_11B | WIFI_PROTOCOL_11G | WIFI_PROTOCOL_11N));
      esp_err_t err = esp_wifi_set_bandwidth(WIFI_IF_STA, WIFI_BW40);
      USER_PRINTF("Set bandwidth result: %d (%s)\n", err, esp_err_to_name(err));
    }

    esp_wifi_get_protocols(WIFI_IF_STA, &xprotocols);

    print_wifi_protocols("2.4GHz protocols after set:", xprotocols.ghz_2g);
    if (band_mode != WIFI_BAND_MODE_2G_ONLY) print_wifi_protocols("5GHz protocols after set:", xprotocols.ghz_5g);

    wifi_config_t wifi_sta_config = {};
    strncpy(reinterpret_cast<char*>(wifi_sta_config.sta.ssid), clientSSID, sizeof(wifi_sta_config.sta.ssid));
    strncpy(reinterpret_cast<char*>(wifi_sta_config.sta.password), clientPass, sizeof(wifi_sta_config.sta.password));
    wifi_sta_config.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;
    wifi_sta_config.sta.failure_retry_cnt = 5;
    wifi_sta_config.sta.threshold.authmode = WIFI_AUTH_WPA_PSK;
    #ifdef WLED_REQUIRE_WIFI_WPA3
    wifi_sta_config.sta.pmf_cfg.capable = true;
    wifi_sta_config.sta.pmf_cfg.required = true;
    wifi_sta_config.sta.sae_pwe_h2e = WPA3_SAE_PWE_BOTH;
    #endif
    ESP_ERROR_CHECK_WITHOUT_ABORT(esp_wifi_set_config(WIFI_IF_STA, &wifi_sta_config));
  } else {
    // AP-only mode - no valid STA credentials
    ESP_ERROR_CHECK_WITHOUT_ABORT(esp_wifi_set_mode(WIFI_MODE_AP));
    USER_PRINTLN(F("No valid STA credentials, AP-only mode"));
  }

  wifi_config_t wifi_ap_config = {};
  strncpy(reinterpret_cast<char*>(wifi_ap_config.ap.ssid), apSSID, sizeof(wifi_ap_config.ap.ssid));
  strncpy(reinterpret_cast<char*>(wifi_ap_config.ap.password), apPass, sizeof(wifi_ap_config.ap.password));
  wifi_ap_config.ap.ssid_len = strlen(apSSID);
  wifi_ap_config.ap.channel = apChannel;
  wifi_ap_config.ap.max_connection = 100;
  wifi_ap_config.ap.authmode = WIFI_AUTH_WPA_PSK;
  wifi_ap_config.ap.pmf_cfg.required = false;

  ESP_ERROR_CHECK_WITHOUT_ABORT(esp_wifi_set_config(WIFI_IF_AP, &wifi_ap_config));

  ESP_ERROR_CHECK_WITHOUT_ABORT(esp_wifi_start());

  if (!apActive) // start captive portal if AP active
  {
    DEBUG_PRINTLN(F("Init AP interfaces"));
    server.begin();
    if (udpPort > 0 && udpPort != ntpLocalPort) {
      udpConnected = notifierUdp.begin(udpPort);
    }
    if (udpPort2 > 0 && udpPort2 != ntpLocalPort && udpPort2 != udpPort && udpPort2 != udpRgbPort) {
      udp2Connected = notifier2Udp.begin(udpPort2);
    }
    if (e131Port == ARTNET_DEFAULT_PORT) {
      artnet.stop();
      artnet.begin(e131Universe, ARTNET_PRIORITY);
    } else {
      artnet.stop();
      e131.begin(false, e131Port, e131Universe, E131_MAX_UNIVERSE_COUNT);
      ddp.begin(false, DDP_DEFAULT_PORT);
      if (udpRgbPort > 0 && udpRgbPort != ntpLocalPort && udpRgbPort != udpPort) {
        udpRgbConnected = rgbUdp.begin(udpRgbPort);
      }
    }
    IPAddress apIP = Network.softAPIP();
    USER_PRINT(F("AP IP: "));
    USER_PRINTLN(apIP);
    dnsServer.setErrorReplyCode(DNSReplyCode::NoError);
    dnsServer.start(53, "*", Network.softAPIP());
  }
  apActive = true;
}

void WLED::initConnection() {
  USER_PRINTLN("initConnection");

  unsigned long t_wait = millis();
  // while(strip.isUpdating() && (millis() - t_wait < 86)) delay(1); // WLEDMM try to catch a moment when strip is idle
  //if (strip.isUpdating()) USER_PRINTLN("WLED::initConnection: strip still updating.");

#ifdef WLED_ENABLE_WEBSOCKETS
  ws.onEvent(wsEvent);
#endif

  if (staticIP[0] != 0 && staticGateway[0] != 0) {
    // WiFi.config(staticIP, staticGateway, staticSubnet, IPAddress(1, 1, 1, 1));
  } else {
    // WiFi.config(IPAddress((uint32_t)0), IPAddress((uint32_t)0), IPAddress((uint32_t)0));
  }

  lastReconnectAttempt = millis();

#ifdef TROYHACKS_FAILSAFE_BUSSES
  busses.removeAll(); // TROYHACKS FAILSAFE IN CASE BUSSES ARE CAUSING CRASHES
#endif

  // convert the "serverDescription" into a valid DNS hostname (alphanumeric)
  char hostname[25];
  prepareHostname(hostname);
  
#ifndef WLED_USE_ETHERNET_ONLY 
  if (!WLED_WIFI_CONFIGURED) {
    USER_PRINTLN(F("No WiFi connection configured."));  // WLEDMM
    if (!apActive) initAP();        // instantly go to ap mode
    showWelcomePage = true;
    return;
  } else if (!apActive) {
    if (apBehavior == AP_BEHAVIOR_ALWAYS) {
      DEBUG_PRINTLN(F("Access point ALWAYS enabled."));
      initAP();
      showWelcomePage = false;
    }
  }
  
#endif

#ifndef WLED_USE_ETHERNET_ONLY
  if (WLED_WIFI_CONFIGURED && apBehavior != AP_BEHAVIOR_ALWAYS) {
    wifi_config_t wifi_sta_config = {};
    strncpy(reinterpret_cast<char*>(wifi_sta_config.sta.ssid), clientSSID, sizeof(wifi_sta_config.sta.ssid));
    strncpy(reinterpret_cast<char*>(wifi_sta_config.sta.password), clientPass, sizeof(wifi_sta_config.sta.password));
    wifi_sta_config.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;
    wifi_sta_config.sta.failure_retry_cnt = 5;
    wifi_sta_config.sta.threshold.authmode = WIFI_AUTH_WPA_PSK;
    #ifdef WLED_REQUIRE_WIFI_WPA3
    wifi_sta_config.sta.pmf_cfg.capable = true;
    wifi_sta_config.sta.pmf_cfg.required = true;
    wifi_sta_config.sta.sae_pwe_h2e = WPA3_SAE_PWE_BOTH;
    #endif
    ESP_ERROR_CHECK_WITHOUT_ABORT(esp_wifi_set_config(WIFI_IF_STA, &wifi_sta_config));
    ESP_ERROR_CHECK_WITHOUT_ABORT(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK_WITHOUT_ABORT(esp_wifi_start());
    ESP_ERROR_CHECK_WITHOUT_ABORT(esp_wifi_connect());
    USER_PRINTF("Connecting to WiFi Station: \"%s\" with password \"%s\"\n", wifi_sta_config.sta.ssid, "********");
  }

#endif

#ifdef WLED_USE_ETHERNET
  USER_PRINTLN(F("Connecting to Ethernet"));
  USER_PRINTF("Network.isConnected = %d\n", Network.isConnected());
  USER_PRINTF("Network.isEthernet = %d\n", Network.isEthernet());
#endif

  // esp_wifi_set_max_tx_power(84);

  Network.setHostname(hostname);
  USER_PRINTLN("end initConnection");
}

void WLED::initInterfaces()
{
  DEBUG_PRINTLN(F("Init STA interfaces"));

// aOtaEnabled=false; strcpy(cmDNS, ""); // WLEDMM use this to disable OTA and mDNS

#ifndef WLED_DISABLE_OTA
  if (aOtaEnabled)
    ArduinoOTA.begin();
#endif

  #ifndef WLED_DISABLE_OTA   // WLEDMM
  if (aOtaEnabled) {
    USER_PRINT(F("           ArduinoOTA: "));
    USER_PRINTLN(ArduinoOTA.getHostname());
  }
  #endif                     // WLEDMM end

  // Set up mDNS responder:
  if (strlen(cmDNS) > 0) {
    // "end" must be called before "begin" is called a 2nd time
    // see https://github.com/esp8266/Arduino/issues/7213
    MDNS.end();
    escapedMac = Network.getEscapedMac();
    sprintf_P(cmDNS, PSTR("wled-%*s"), 6, escapedMac.c_str() + 6);
    MDNS.begin(cmDNS);
    USER_PRINTF("mDNS started: http://%s.local\n", cmDNS); // WLEDMM
    MDNS.addService("http", "tcp", 80);
    MDNS.addService("wled", "tcp", 80);
    MDNS.addServiceTxt("wled", "tcp", "mac", escapedMac.c_str());
  }
  server.begin();

  if (udpPort > 0 && udpPort != ntpLocalPort) {
    udpConnected = false;
    udpConnected = notifierUdp.begin(udpPort);
    if (udpConnected && udpPort2 != udpPort && udpPort2 != udpRgbPort) udp2Connected = notifier2Udp.begin(udpPort2);
  }
  if (ntpEnabled) {
    ntpConnected = ntpUdp.begin(ntpLocalPort);
  }
  if (e131Port == ARTNET_DEFAULT_PORT) {
    artnet.stop();
    artnet_listening = artnet.begin(e131Universe, ARTNET_PRIORITY);
  } else {
    artnet.stop();
    e131_listening = e131.begin(false, e131Port, e131Universe, E131_MAX_UNIVERSE_COUNT);
    ddp_listening = ddp.begin(false, DDP_DEFAULT_PORT);
    if (udpConnected && udpRgbPort != udpPort) {
      udpRgbConnected = rgbUdp.begin(udpRgbPort);
    }
  }
  vTaskDelay(pdMS_TO_TICKS(500));
  interfacesInited = true;
  wasConnected = true;
}

void WLED::handleConnection() {
  static byte stacO = 0;
  static uint32_t lastHeap = UINT32_MAX;
  static unsigned long heapTime = 0;
  static bool wifiStartAttempted = false;      // NEW: Track if we've tried to start WiFi
  static unsigned long lastWifiRetry = 0;       // NEW: For periodic WiFi retry
  unsigned long now = millis();

  if (now < 2000 && (!WLED_WIFI_CONFIGURED || apBehavior == AP_BEHAVIOR_ALWAYS))
    return;

  // === NEW: Ensure WiFi is started regardless of Ethernet state ===
  #if !defined(WLED_USE_ETHERNET_ONLY)
  if (!wifiStartAttempted && WLED_WIFI_CONFIGURED && apBehavior != AP_BEHAVIOR_ALWAYS) {
    USER_PRINTLN(F("Starting WiFi STA mode..."));

    wifi_config_t wifi_sta_config = {};
    strncpy(reinterpret_cast<char*>(wifi_sta_config.sta.ssid), clientSSID, sizeof(wifi_sta_config.sta.ssid));
    strncpy(reinterpret_cast<char*>(wifi_sta_config.sta.password), clientPass, sizeof(wifi_sta_config.sta.password));
    wifi_sta_config.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;
    wifi_sta_config.sta.failure_retry_cnt = 5;
    wifi_sta_config.sta.threshold.authmode = WIFI_AUTH_WPA_PSK;
    #ifdef WLED_REQUIRE_WIFI_WPA3
    wifi_sta_config.sta.pmf_cfg.capable = true;
    wifi_sta_config.sta.pmf_cfg.required = true;
    wifi_sta_config.sta.sae_pwe_h2e = WPA3_SAE_PWE_BOTH;
    #endif

    ESP_ERROR_CHECK_WITHOUT_ABORT(esp_wifi_set_config(WIFI_IF_STA, &wifi_sta_config));

    // Only set mode if not already in APSTA mode
    wifi_mode_t currentMode;
    esp_wifi_get_mode(&currentMode);
    if (currentMode != WIFI_MODE_APSTA) {
      ESP_ERROR_CHECK_WITHOUT_ABORT(esp_wifi_set_mode(WIFI_MODE_STA));
    }

    ESP_ERROR_CHECK_WITHOUT_ABORT(esp_wifi_start());
    ESP_ERROR_CHECK_WITHOUT_ABORT(esp_wifi_connect());

    wifiStartAttempted = true;
    lastWifiRetry = now;
    lastReconnectAttempt = now;
    USER_PRINTF("WiFi connecting to: \"%s\"\n", clientSSID);
  }
  #endif
  // === END NEW SECTION ===

  if (lastReconnectAttempt == 0) {
    DEBUG_PRINTLN(F("lastReconnectAttempt == 0"));
    initConnection();
    wifiStartAttempted = true;  // initConnection also starts WiFi
    return;
  }

  // AP client count handling (unchanged)
  byte stac = g_ap_client_count;

  if (stac != stacO) {
    stacO = stac;
    USER_PRINT(F("Connected AP clients: "));
    USER_PRINTLN(stac);
    if (!WLED_CONNECTED && WLED_WIFI_CONFIGURED) {
      if (stac) {
        // WiFi.disconnect();
      } else {
        initConnection();
        wifiStartAttempted = true;
        return;
      }
    }
  }

  if (forceReconnect) {
    USER_PRINTLN(F("Forcing reconnect."));
    initConnection();
    interfacesInited = false;
    forceReconnect = false;
    wasConnected = false;
    wifiStartAttempted = true;
    return;
  }

  // === NEW: Retry WiFi connection periodically if Ethernet is up but WiFi isn't ===
  #if defined(WLED_USE_ETHERNET) && !defined(WLED_USE_ETHERNET_ONLY)
  if (eth_is_connected && !wifi_is_connected && wifiStartAttempted && WLED_WIFI_CONFIGURED) {
    if (now - lastWifiRetry > 30000) {  // Retry every 30 seconds
      USER_PRINTLN(F("Ethernet connected, retrying WiFi..."));
      ESP_ERROR_CHECK_WITHOUT_ABORT(esp_wifi_connect());
      lastWifiRetry = now;
    }
  }
  #endif
  // === END NEW SECTION ===

  // Check if ANY network is disconnected that we care about
  // Modified logic: Only consider "disconnected" if ALL networks are down
  bool anyNetworkConnected = eth_is_connected || wifi_is_connected;

  if (!anyNetworkConnected) {
    if (interfacesInited) {
      USER_PRINTLN(F("Disconnected!"));
      interfacesInited = false;
      initConnection();
      wifiStartAttempted = true;
      return;
    }
    // send improv failed 6 seconds after second init attempt (24 sec. after provisioning)
    if (improvActive > 2 && now - lastReconnectAttempt > 6000) {
      sendImprovStateResponse(0x03, true);
      improvActive = 2;
    }
    if (now - lastReconnectAttempt > ((stac) ? 300000 : 18000) && WLED_WIFI_CONFIGURED) {
      if (improvActive == 2) improvActive = 3;
      USER_PRINTLN(F("Last reconnect too old."));
      initConnection();
      wifiStartAttempted = true;
      return;
    }
    #if !defined(WLED_USE_ETHERNET_ONLY)
    uint16_t connect_timeout = 12000;
    #ifdef CONFIG_IDF_TARGET_ESP32C5
    connect_timeout *= 3; // 5ghz can take longer to spin up.
    #endif
    if (!apActive && now - lastReconnectAttempt > connect_timeout && (!wasConnected || apBehavior == AP_BEHAVIOR_NO_CONN)) {
      USER_PRINTLN(F("Not connected, starting AP."));
      initAP();
    }
    #endif
  }

  // Initialize interfaces when we have ANY connection
  if (anyNetworkConnected && !interfacesInited) {
    USER_PRINTLN();
    USER_PRINT(F("Connected!\nIP address: http://"));
    USER_PRINT(Network.localIP());
    IPAddress backup;
    if (Network.isEthernet() && !Network.isWiFi()) {
      USER_PRINT(F(" via Ethernet (Primary Route)\n"));
      backup = Network.getWiFiIP();
      if (backup != IPAddress(INADDR_NONE) && backup != IPAddress(IPADDR_BROADCAST)) {
        USER_PRINT(F("IP address: http://"));
        USER_PRINT(backup);
        USER_PRINT(F(" via WiFi (Backup Route)\n"));
      }
    } else if (Network.isWiFi() && !Network.isEthernet()) {
      USER_PRINT(F(" via WiFi (Primary Route)\n"));
      backup = Network.getEthernetIP();
      if (backup != IPAddress(INADDR_NONE) && backup != IPAddress(IPADDR_BROADCAST)) {
        USER_PRINT(F("IP address: http://"));
        USER_PRINT(backup);
        USER_PRINT(F(" via Ethernet (Backup Route)\n"));
      }
    } else {
      USER_PRINT(F(" via Unknown (This shouldn't happen!)"));
    }
    USER_PRINTLN();

    if (improvActive) {
      if (improvError == 3) sendImprovStateResponse(0x00, true);
      sendImprovStateResponse(0x04);
      if (improvActive > 1) sendImprovIPRPCResult(ImprovRPCType::Command_Wifi);
    }
    initInterfaces();
    userConnected();
    usermods.connected();
    lastMqttReconnectAttempt = 0;
    ws.onEvent(wsEvent);
  }

  // === NEW: Log when WiFi comes up after Ethernet ===
  #if defined(WLED_USE_ETHERNET)
  static bool wifiWasConnected = false;
  if (wifi_is_connected && !wifiWasConnected) {
    wifiWasConnected = true;
  } else if (!wifi_is_connected && wifiWasConnected) {
    wifiWasConnected = false;
  }
  #endif
  // === END NEW SECTION ===
}

// If status LED pin is allocated for other uses, does nothing
// else blink at 1Hz when WLED_CONNECTED is false (no WiFi, ?? no Ethernet ??)
// else blink at 2Hz when MQTT is enabled but not connected
// else turn the status LED off
void WLED::handleStatusLED()
{
  #if defined(STATUSLED)
  uint32_t c = 0;

  #if STATUSLED>=0
  if (pinManager.isPinAllocated(STATUSLED)) {
    return; //lower priority if something else uses the same pin
  }
  #endif

  if (WLED_CONNECTED) {
    c = RGBW32(0,255,0,0);
    ledStatusType = 2;
  } else if (WLED_MQTT_CONNECTED) {
    c = RGBW32(0,128,0,0);
    ledStatusType = 4;
  } else if (apActive) {
    c = RGBW32(0,0,255,0);
    ledStatusType = 1;
  }
  if (ledStatusType) {
    if (millis() - ledStatusLastMillis >= (1000/ledStatusType)) {
      ledStatusLastMillis = millis();
#if 0
      // WLEDMM un-comment this to stop the blinking
      if ((ledStatusType != 2) && (ledStatusType != 4))
        ledStatusState = !ledStatusState;
      else
        ledStatusState = HIGH;
#else
        ledStatusState = !ledStatusState;
#endif
      #if STATUSLED>=0
      digitalWrite(STATUSLED, ledStatusState);
      #else
      busses.setStatusPixel(ledStatusState ? c : 0);
      #endif
    }
  } else {
    #if STATUSLED>=0
      #ifdef STATUSLEDINVERTED
      digitalWrite(STATUSLED, HIGH);
      #else
      digitalWrite(STATUSLED, LOW);
      #endif
    #else
      busses.setStatusPixel(0);
    #endif
  }
  #endif
}
