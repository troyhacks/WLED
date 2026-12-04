================================================================================
 WLED-MM - {{CHIP_LABEL}} firmware and flasher
================================================================================

Everything needed to put the WLED-MM firmware on a blank {{CHIP_LABEL}} board,
on Windows.  No build, no Python, nothing to install: unzip the folder and run
{{SCRIPT_NAME}}.

  Firmware   WLED-MM {{CHIP_LABEL}} {{VERSION}} (build {{BUILD_DATE}}, commit {{COMMIT}})
  Chip       {{CHIP_LINE}}
  Flasher    esptool {{ESPTOOL_VERSION}}, the Espressif build for Windows

<<REV3>>
  THIS FIRMWARE IS FOR THE REV 3 CHIP ONLY.  The rev 3 silicon has a
  different memory map from the older "ES pre rev.300" chip, and ESP-IDF's
  support for the two is mutually exclusive.  This firmware will not boot on
  the older chip, and the older firmware will not boot on this one.  The
  flashing script reads the chip revision and refuses to flash if you have
  pointed it at the wrong board.
<<END>>
<<OLD_P4>>
  THIS FIRMWARE IS FOR THE OLDER P4 CHIP ("ES pre rev.300") ONLY.  The rev 3
  silicon has a different memory map, and ESP-IDF's support for the two is
  mutually exclusive.  This firmware will not boot on the rev 3, and the rev 3
  firmware will not boot on this one.  The flashing script reads the chip
  revision and refuses to flash if you have pointed it at the wrong board.
<<END>>
<<S31>>
  This firmware is for the ESP32-S31.  The S31 is a bring-up part in
  ESP-IDF's terms, so the download stub is off by default on it - the
  flashing script writes with --no-stub, which leaves the writing to the
  chip's own ROM loader.
<<END>>


--------------------------------------------------------------------------------
 WHAT IS IN THIS FOLDER
--------------------------------------------------------------------------------

  {{SCRIPT_LIST}}the flasher: double-click it, or run it from a
                          command prompt
  esptool.exe              Espressif's esptool {{ESPTOOL_VERSION}} for Windows -
                          the tool that talks to the chip
  firmware.factory.bin     the whole flash in one image - this is the file you
                          flash
  bootloader.bin           the second-stage bootloader (goes to {{BOOT_OFFSET}})
  partitions.bin           the partition table (goes to {{PART_OFFSET}})
  ota_data_initial.bin     the OTA data partition, empty (goes to {{OTA_OFFSET}})
  firmware.bin             the application (goes to {{APP_OFFSET}})
  SHA256SUMS.txt           the checksum of every file in this folder
  esptool-LICENSE.txt      the licence of the bundled esptool
<<COPROCESSOR>>
  network_adapter*.bin     the firmware of the Wi-Fi coprocessor on the board
                          (it travels with the bundle, but it is not flashed
                          by it - see the notes below)
<<END>>

  The .bin files are there if you want to flash the pieces one at a time.
  If you do not, ignore them: firmware.factory.bin already holds all of them
  at the right offsets.


--------------------------------------------------------------------------------
 HOW TO FLASH
--------------------------------------------------------------------------------

  1. Plug the board in with a USB DATA cable (a charge-only cable carries
     no data) into the USB port that the USB-Serial/JTAG is on.  On Windows
     a "USB Serial Device (COMx)" appears in Device Manager.

  2. Put the board in download mode.  A blank board does not start the
     flasher on its own, so tell it to listen:
         hold BOOT
         press and release RESET
         release BOOT

  3. Run {{SCRIPT_NAME}}.  Double-click it, or from a command prompt:

         {{SCRIPT_NAME}}

     If the machine has more than one Espressif board on it, the script
     lists the ports and asks which one to use.  Run it again with that
     port:

         {{SCRIPT_NAME}} COM14

     The script finds the board, reads its chip id, flashes the image and
     resets the board.  It takes about half a minute.

  4. Wait for the board.  It restarts and joins the network in about 20
     seconds.  The USB console prints the address it took:

         IP address: http://192.168.6.220 via Ethernet (Primary Route)

     and the web interface is at http://that-address/ .

     The board answers to the name wled-xxxxxx - the last three bytes of
     its MAC address - so http://wled-xxxxxx.local/ works too if the
     machine is on the same network.

  The first start formats the settings partition, so the board comes up with
  the factory settings - the ones the web interface saves live from then on.


--------------------------------------------------------------------------------
 IF IT DOES NOT WORK
--------------------------------------------------------------------------------

  "No Espressif board found"
      No USB serial device showed up.
        - a charge-only cable cannot carry data; use a data cable
        - use the USB port that the USB-Serial/JTAG is on; the other USB
          port can be the host one (the one for the F1 controller and the
          deck)
        - if Device Manager shows nothing at all, the USB driver is missing

  "The board on COMx did not answer"
      The chip did not talk back.
        - put it in download mode again: hold BOOT, press RESET, release BOOT
        - close every other program that has the port open (a serial
          monitor, an Arduino IDE, a PlatformIO monitor).  Two programs
          fighting over one serial port is the usual reason this happens.

<<REV3>>
  "The board on COMx is NOT a rev 3 chip"
      The script found the older P4.  Point it at the other port.  The two
      boards look identical from the outside; only the chip revision tells
      them apart.
<<END>>
<<OLD_P4>>
  "The board on COMx is a rev 3 chip"
      The script found the rev 3 P4.  Point it at the other port, or use the
      rev 3 bundle - that is the firmware the rev 3 chip needs.
<<END>>

  The write fails half way through
      {{RETRY_NOTE}}

  The board does not come up after the flash
      Watch the USB console while it resets.  The ROM's boot log says
      whether it found the bootloader and whether the application started.


--------------------------------------------------------------------------------
 NOTES
--------------------------------------------------------------------------------

  Offsets
      The {{CHIP_LABEL}}'s ROM looks for its bootloader at {{BOOT_OFFSET}}{{PAD_NOTE}}

      The merged image firmware.factory.bin has the bootloader at
      {{BOOT_OFFSET}}, the partition table at {{PART_OFFSET}}, the empty OTA
      data partition at {{OTA_OFFSET}} and the application at {{APP_OFFSET}}.{{PAD_SENTENCE}}
      It is written at 0x0 as one blob, which is why there is only one
      command:

          esptool.exe {{NO_STUB_FLAG}}--chip {{CHIP}} --port COM14 write-flash 0x0 firmware.factory.bin

      To flash the pieces one at a time instead:

          esptool.exe {{NO_STUB_FLAG}}--chip {{CHIP}} --port COM14 write-flash {{BOOT_OFFSET}} bootloader.bin {{PART_OFFSET}} partitions.bin {{OTA_OFFSET}} ota_data_initial.bin {{APP_OFFSET}} firmware.bin

<<STUB_REV3>>
  The stub flasher
      Esptool normally uploads a small "stub flasher" into the chip's RAM
      and lets that do the writing.  The stub is built for the OLDER P4
      memory map, and on the rev 3 silicon it starts up noisy ("Invalid
      head of packet (0x50)") and panics the chip the moment esptool asks
      it to change the baud rate:

          Changing baud rate to 921600...
          A fatal error occurred: Guru Meditation Error detected.

      esptool {{ESPTOOL_VERSION}} has a stub that fits the rev 3 chip and runs
      clean, so the bundled esptool.exe does not hit this.  If you use an
      older esptool (the one PlatformIO ships is 5.1.2), add --no-stub to
      the command above: that leaves the flashing to the ROM loader, which
      is part of the silicon and cannot be wrong about the map.  It is
      slower - the whole image takes about 20 s instead of a few - but it
      works.
<<END>>
<<STUB_S31>>
  The stub flasher
      Esptool normally uploads a small "stub flasher" into the chip's RAM
      and lets that do the writing.  The S31 is a bring-up part in ESP-IDF's
      terms and the stub is off by default there, so the script writes with
      --no-stub: that leaves the flashing to the ROM loader, which is part
      of the silicon and cannot be wrong about the memory map.  It is
      slower - the whole image takes about 20 s instead of a few - but it
      works.
<<END>>
<<STUB_PLAIN>>
  The stub flasher
      Esptool normally uploads a small "stub flasher" into the chip's RAM
      and lets that do the writing.  On this chip it works, and it is the
      faster way - the whole image goes down in a few seconds instead of
      about 20.  If the write fails, add --no-stub to the command above:
      that leaves the flashing to the ROM loader, which is part of the
      silicon.
<<END>>

<<COPROCESSOR>>
  The coprocessor's firmware
      The board's Wi-Fi is a coprocessor of its own (a C6), and its
      firmware is the file network_adapter*.bin that travels with this
      bundle.  The bundle does NOT flash it: the flash script writes the
      P4's own image and nothing else.

      It is there for the case where the coprocessor on the board is older
      than the firmware in this bundle.  To use it, put the file on the
      board through the web interface's file manager ("Settings" - "File
      System"), in the root of the filesystem, and the board pushes it to
      the coprocessor over the hosted link at the next start.  The name has
      to stay network_adapter*.bin - that is what the board looks for.
<<END>>

  What the flash does not touch
      The settings, the presets and the palettes live on a partition of
      their own, and none of the files here write to it, so they survive a
      re-flash.  On a blank board that partition is empty, and the first
      start formats it.

  Checking the files
      SHA256SUMS.txt holds the checksum of every file in this folder.  To
      check one:

          certutil -hashfile firmware.factory.bin SHA256

      and compare it with the line for the same file in SHA256SUMS.txt.


--------------------------------------------------------------------------------
 WLED-MM - {{CHIP_LABEL}} - {{VERSION}} - built {{BUILD_DATE}} from {{COMMIT}}
--------------------------------------------------------------------------------
