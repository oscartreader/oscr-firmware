//******************************************
// TIGER GAME.COM MODULE
//******************************************
#include "config.h"

#if HAS_GAMECOM
# include "cores/include.h"
# include "cores/GameCom.h"

namespace OSCR::Cores::GameCom
{
  // Tiger game.com
  // Needs the passive "game.com -> OSCR" adapter in the SNES slot (5V).
  // Reads original cartridges and programs the open-source flash cart
  // by zwenergy (https://github.com/zwenergy/game.flash).
  //
  // Cartridge connector: 40 pins, 1.27mm pitch.
  // Pins 1-20 are on the chip side of the cartridge.
  //
  //    1  n/c          40 A19
  //    2  A20          39 A18
  //    3  /WE          38 A17
  //    4  n/c          37 A16
  //    5  +5V          36 A15
  //    6  n/c          35 A14
  //    7  n/c          34 A13
  //    8  n/c          33 A12
  //    9  n/c          32 A11
  //   10  GND          31 A10
  //   11  CE           30 A9
  //   12  /OE          29 A8
  //   13  D7           28 A7
  //   14  D6           27 A6
  //   15  D5           26 A5
  //   16  D4           25 A4
  //   17  D3           24 A3
  //   18  D2           23 A2
  //   19  D1           22 A1
  //   20  D0           21 A0
  //
  // Adapter wiring (SNES slot -> ATmega2560):
  //   A0-A7  = PORTF   A8-A15 = PORTK   A16-A20 = PORTL0-PORTL4
  //   D0-D7  = PORTC
  //   CE     = PH0 (SNES /RESET), active high on the flash cart (inverted by a transistor)
  //   /WE    = PH5 (SNES /WR)
  //   /OE    = PH6 (SNES /RD)
  //
  // Flash: M29F160 in byte mode (BYTE# tied to GND) -> command addresses 0xAAA / 0x555.

  //******************************************
  // DEFINES
  //******************************************
  constexpr uint32_t const kFlashSize = 0x200000UL; // 2MB
  constexpr uint8_t const kPinCE = 0;               // PH0
  constexpr uint8_t const kPinWE = 5;               // PH5
  constexpr uint8_t const kPinOE = 6;               // PH6
  constexpr uint16_t const kMaxWriteErrors = 32;    // Abort writing after this many failed bytes

  //******************************************
  // VARIABLES
  //******************************************
  // Flash cart (and carts with the inverting transistor): CE active high
  __constinit bool ceActiveHigh = true;

  // ROM sizes for the size menu, 0 = auto detect
  constexpr uint32_t const PROGMEM romSizes[] = {
    0,
    0x8000UL,
    0x40000UL,
    0x80000UL,
    0x100000UL,
    0x200000UL,
  };

  //******************************************
  // MENU
  //******************************************
  constexpr char const PROGMEM menuItemWrite[] = "Write flash cart";
  constexpr char const PROGMEM menuItemVerify[] = "Verify vs file";
  constexpr char const PROGMEM menuItemID[] = "Flash ID";
  constexpr char const PROGMEM menuItemErase[] = "Erase flash cart";
  constexpr char const PROGMEM menuItemCE[] = "Toggle CE polarity";
  constexpr char const PROGMEM menuItemPinTest[] = "Pin test";

  constexpr char const * const PROGMEM menuOptions[] = {
    OSCR::Strings::MenuOptions::ReadROM,
    menuItemWrite,
    menuItemVerify,
    menuItemID,
    menuItemErase,
    menuItemCE,
    menuItemPinTest,
    OSCR::Strings::MenuOptions::Back,
  };

  constexpr char const PROGMEM sizeItemAuto[] = "Auto detect";
  constexpr char const PROGMEM sizeItem32K[] = "32 KB";
  constexpr char const PROGMEM sizeItem256K[] = "256 KB";
  constexpr char const PROGMEM sizeItem512K[] = "512 KB";
  constexpr char const PROGMEM sizeItem1M[] = "1 MB";
  constexpr char const PROGMEM sizeItem2M[] = "2 MB";

  constexpr char const * const PROGMEM sizeOptions[] = {
    sizeItemAuto,
    sizeItem32K,
    sizeItem256K,
    sizeItem512K,
    sizeItem1M,
    sizeItem2M,
  };

  void menu()
  {
    do
    {
      switch (OSCR::UI::menu(FS(OSCR::Strings::Cores::GameCom), menuOptions, sizeofarray(menuOptions)))
      {
      case 0: // Read ROM
        readROM();
        break;

      case 1: // Write flash cart
        writeFlash();
        break;

      case 2: // Verify against a file
        verifyFlash();
        break;

      case 3: // Flash ID
        printHeader();
        cartOn();
        idFlash(true);
        cartOff();
        break;

      case 4: // Erase
        eraseFlash();
        break;

      case 5: // Toggle CE polarity (some original carts may not have the inverting transistor)
        ceActiveHigh = !ceActiveHigh;
        printHeader();
        OSCR::UI::printLine(ceActiveHigh ? F("CE: active high") : F("CE: active low"));
        OSCR::UI::printLine(ceActiveHigh ? F("(flash cart)") : F("(try for some ROMs)"));
        break;

      case 6: // Pin test for multimeter checks
        pinTest();
        break;

      case 7: // Back
        resetGlobals();
        return;
      }

      OSCR::UI::waitButton();
    }
    while (true);
  }

  void printHeader()
  {
    OSCR::UI::printHeader(FS(OSCR::Strings::Cores::GameCom));
  }

  //******************************************
  // SETUP
  //******************************************
  void cartOn()
  {
    // Request 5V
    OSCR::Power::setVoltage(OSCR::Voltage::k5V);
    OSCR::Power::enableCartridge();

    // Address A0-A20 [OUTPUT, LOW]
    DDRF = 0xFF;
    DDRK = 0xFF;
    DDRL = 0xFF;
    PORTF = 0x00;
    PORTK = 0x00;
    PORTL = 0x00;

    // Control pins CE(PH0) CLK(PH1) /CS(PH3) /IRQ(PH4) /WE(PH5) /OE(PH6) [OUTPUT]
    DDRH |= (1 << kPinCE) | (1 << 1) | (1 << 3) | (1 << 4) | (1 << kPinWE) | (1 << kPinOE);
    PORTH |= (1 << 1) | (1 << 3) | (1 << 4) | (1 << kPinWE) | (1 << kPinOE);
    ceOff();

    // Data D0-D7 [INPUT, no pull-ups]
    DDRC = 0x00;
    PORTC = 0x00;
  }

  void cartOff()
  {
    ceOff();
    OSCR::Power::disableCartridge();
  }

  //******************************************
  // LOW LEVEL BUS
  //******************************************
  void ceOn()
  {
    if (ceActiveHigh)
    {
      PORTH |= (1 << kPinCE);
    }
    else
    {
      PORTH &= ~(1 << kPinCE);
    }
  }

  void ceOff()
  {
    if (ceActiveHigh)
    {
      PORTH &= ~(1 << kPinCE);
    }
    else
    {
      PORTH |= (1 << kPinCE);
    }
  }

  static inline void setAddress(uint32_t address)
  {
    PORTF = address & 0xFF;
    PORTK = (address >> 8) & 0xFF;
    PORTL = (address >> 16) & 0x1F;
  }

  // CE must be on. /OE controlled read, ~375ns: enough for the flash and slow mask ROMs.
  uint8_t readByte(uint32_t address)
  {
    uint8_t data;

    setAddress(address);
    PORTH &= ~(1 << kPinOE);

    NOP;
    NOP;
    NOP;
    NOP;
    NOP;
    NOP;

    data = PINC;
    PORTH |= (1 << kPinOE);

    return data;
  }

  // Precharge the data bus to `level`, release it and read (with /OE low unless `oeLow` is false).
  // A chip that drives the bus returns the same value whatever the precharge,
  // a floating bus keeps the precharged value.
  static uint8_t readPrecharged(uint32_t address, uint8_t level, bool oeLow = true)
  {
    uint8_t data;

    setAddress(address);
    DDRC = 0xFF;
    PORTC = level;
    NOP;
    NOP;
    DDRC = 0x00;
    PORTC = 0x00;

    if (oeLow) PORTH &= ~(1 << kPinOE);

    NOP;
    NOP;
    NOP;
    NOP;
    NOP;
    NOP;

    data = PINC;
    PORTH |= (1 << kPinOE);

    return data;
  }

  // Returns true if the byte at `address` is really driven by the cartridge (value in `data`)
  static bool readDriven(uint32_t address, uint8_t & data)
  {
    uint8_t const a = readPrecharged(address, 0x00);
    uint8_t const b = readPrecharged(address, 0xFF);
    uint8_t const c = readPrecharged(address, 0x55);

    data = a;

    return (a == b) && (a == c);
  }

  // CE must be on, /OE high. /WE controlled write.
  void writeByte(uint32_t address, uint8_t data)
  {
    setAddress(address);
    DDRC = 0xFF;
    PORTC = data;
    PORTH &= ~(1 << kPinWE);

    NOP;
    NOP;
    NOP;

    PORTH |= (1 << kPinWE);

    NOP;

    DDRC = 0x00;
    PORTC = 0x00;
  }

  static void command(uint8_t cmd)
  {
    writeByte(0xAAA, 0xAA);
    writeByte(0x555, 0x55);
    writeByte(0xAAA, cmd);
  }

  static void resetFlash()
  {
    writeByte(0x000, 0xF0);
    delayMicroseconds(20);
  }

  // Data# polling after a program operation. Returns true when done and the byte is correct.
  static bool waitReady(uint32_t address, uint8_t expected, uint32_t timeoutUs)
  {
    uint32_t const start = micros();

    do
    {
      uint8_t const status = readByte(address);

      // DQ7 matches: done (DQ7 may switch before the other bits, so read again)
      if ((status & 0x80) == (expected & 0x80)) return (readByte(address) == expected);

      // DQ5: internal timeout, check once more
      if (status & 0x20) return (readByte(address) == expected);
    }
    while ((uint32_t)(micros() - start) <= timeoutUs);

    return false;
  }

  //******************************************
  // FLASH ID
  //******************************************
  // Returns true if a flash chip answers the autoselect command. Cart must be on.
  bool idFlash(bool verbose)
  {
    uint8_t manufacturer;
    uint8_t device;
    bool driven;

    ceOn();
    resetFlash();

    uint8_t const normal0 = readByte(0x00);
    uint8_t const normal2 = readByte(0x02);

    command(0x90);
    delayMicroseconds(10);

    // The last value written (0x90) stays on a floating bus, so only accept driven values
    driven = readDriven(0x00, manufacturer);
    driven = readDriven(0x02, device) && driven;

    resetFlash();
    ceOff();

    bool const isFlash = driven
      && !((manufacturer == normal0) && (device == normal2))
      && !((manufacturer == 0xFF) && (device == 0xFF))
      && !((manufacturer == 0x00) && (device == 0x00))
      && (manufacturer != device);

    if (verbose)
    {
      // The display has 8 lines: header + 5 lines + the "Press Button" prompt
      OSCR::UI::print(F("Manufacturer: "));
      OSCR::UI::printHexLine(manufacturer);
      OSCR::UI::print(F("Device:       "));
      OSCR::UI::printHexLine(device);

      if (isFlash)
      {
        OSCR::UI::printLine(F("Flash chip detected"));
      }
      else
      {
        OSCR::UI::printLine(driven ? F("No flash answers") : F("No flash: bus floats"));
        OSCR::UI::printLine(F("ROM cart, bad contact"));
        OSCR::UI::printLine(F("or wrong CE polarity"));
      }
    }

    return isFlash;
  }

  //******************************************
  // READ ROM
  //******************************************
  // Smallest power-of-two size at which the cart mirrors itself. Cart must be on.
  uint32_t detectSize()
  {
    uint32_t found = kFlashSize;

    ceOn();

    for (uint32_t size = 0x8000UL; size < kFlashSize; size <<= 1)
    {
      bool mirror = true;

      // Compare 4 samples of 256 bytes against the same offsets one `size` later
      for (uint8_t sample = 0; (sample < 4) && mirror; sample++)
      {
        uint32_t const base = (size / 4) * sample;

        for (uint16_t i = 0; i < 256; i++)
        {
          if (readByte(base + i) != readByte(base + size + i))
          {
            mirror = false;
            break;
          }
        }
      }

      if (mirror)
      {
        found = size;
        break;
      }
    }

    ceOff();

    return found;
  }

  void readROM()
  {
    uint8_t const selection = OSCR::UI::menu(FS(OSCR::Strings::Headings::SelectCartSize), sizeOptions, sizeofarray(sizeOptions));
    uint32_t size = pgm_read_dword(&romSizes[selection]);

    printHeader();
    cartOn();

    if (size == 0)
    {
      OSCR::UI::printLine(F("Detecting size..."));
      OSCR::UI::update();
      size = detectSize();
    }

    OSCR::UI::printSize(OSCR::Strings::Common::ROM, size);

    useDefaultName();

    OSCR::Storage::Shared::createFile(FS(OSCR::Strings::FileType::GameCom), FS(OSCR::Strings::Directory::ROM), fileName, FS(OSCR::Strings::FileType::Raw));

    OSCR::UI::ProgressBar::init(size);

    ceOn();

    for (uint32_t address = 0; address < size; address += 512)
    {
      for (uint16_t i = 0; i < 512; i++)
      {
        OSCR::Storage::Shared::buffer[i] = readByte(address + i);
      }

      OSCR::Storage::Shared::writeBuffer();
      OSCR::UI::ProgressBar::advance(512);
    }

    ceOff();

    OSCR::UI::ProgressBar::finish();

    cartOff();

    OSCR::Storage::Shared::close();

    OSCR::UI::printLine(FS(OSCR::Strings::Common::DONE));
  }

  //******************************************
  // FILE HELPERS
  //******************************************
  // Close a file opened only for reading. Shared::close() also calculates the CRC32 of the
  // file after closing it, which makes the read fail on a file that was not created by us.
  static void closeInput()
  {
    OSCR::Storage::Shared::sharedFile.close();
  }

  // Ask for a file and check its size. ROM images are multiples of 512 bytes.
  static bool openFile()
  {
    OSCR::selectFile(FS(OSCR::Strings::MenuOptions::SelectFile), O_RDONLY);

    fileSize = OSCR::Storage::Shared::getSize();

    printHeader();

    if ((fileSize == 0) || (fileSize > kFlashSize) || ((fileSize % 512) != 0))
    {
      closeInput();
      OSCR::UI::printSize(OSCR::Strings::Common::ROM, fileSize);
      OSCR::UI::error(F("Need 512B..2MB, x512"));
      return false;
    }

    OSCR::UI::printSize(OSCR::Strings::Common::ROM, fileSize);

    // Images smaller than the flash are repeated (mirrored) to fill it
    if (fileSize < kFlashSize)
    {
      OSCR::UI::print(F("Mirrored x"));
      OSCR::UI::printLine(kFlashSize / fileSize);
    }

    OSCR::UI::update();

    return true;
  }

  // Fill the shared buffer with the next 512 bytes of the file, rewinding at the end (mirroring)
  static void fillBuffer(uint32_t address)
  {
    if ((address % fileSize) == 0)
    {
      OSCR::Storage::Shared::rewind();
    }

    OSCR::Storage::Shared::readBuffer(512);
  }

  // Compare the cart with the open file. Cart must be on.
  static uint32_t compare()
  {
    uint32_t errors = 0;
    uint32_t firstError = 0;

    OSCR::UI::printLine(F("Verifying..."));
    OSCR::UI::ProgressBar::init(kFlashSize);

    ceOn();
    resetFlash();

    for (uint32_t address = 0; address < kFlashSize; address += 512)
    {
      fillBuffer(address);

      for (uint16_t i = 0; i < 512; i++)
      {
        if (readByte(address + i) != OSCR::Storage::Shared::buffer[i])
        {
          if (errors == 0) firstError = address + i;
          errors++;
        }
      }

      OSCR::UI::ProgressBar::advance(512);
    }

    ceOff();

    OSCR::UI::ProgressBar::finish();

    if (errors == 0)
    {
      OSCR::UI::printLine(F("Verified OK"));
    }
    else
    {
      OSCR::UI::print(F("First error 0x"));
      OSCR::UI::printHexLine(firstError);
      OSCR::Lang::printErrorVerifyBytes(errors);
    }

    return errors;
  }

  //******************************************
  // ERASE / WRITE / VERIFY
  //******************************************
  // Chip erase with DQ7 polling (max 120s). Cart must be on.
  static bool chipErase()
  {
    bool ok = false;
    uint32_t const start = millis();

    OSCR::UI::printLine(F("Erasing (~30s)..."));
    OSCR::UI::ProgressBar::init(60);

    ceOn();
    resetFlash();
    command(0x80);
    command(0x10);

    uint32_t shown = 0;

    while ((uint32_t)(millis() - start) < 120000UL)
    {
      uint8_t const status = readByte(0x000);

      // DQ7 reads 0 while erasing and 1 when done; DQ5 set means internal timeout
      if ((status & 0x80) || (status & 0x20))
      {
        ok = (readByte(0x000) == 0xFF);
        break;
      }

      delay(100);

      uint32_t const seconds = (millis() - start) / 1000;

      if ((seconds > shown) && (shown < 59))
      {
        OSCR::UI::ProgressBar::advance(seconds - shown);
        shown = seconds;
      }
    }

    resetFlash();
    ceOff();

    OSCR::UI::ProgressBar::finish();

    if (ok)
    {
      OSCR::UI::print(F("Erased in "));
      OSCR::UI::print((millis() - start) / 1000);
      OSCR::UI::printLine(F("s"));
    }
    else
    {
      OSCR::UI::error(F("Erase failed"));
    }

    return ok;
  }

  void eraseFlash()
  {
    printHeader();
    cartOn();

    if (idFlash(false))
    {
      chipErase();
    }
    else
    {
      OSCR::UI::printLine(F("No flash answers"));
      OSCR::UI::printLine(F("Try Flash ID first"));
    }

    cartOff();
  }

  void writeFlash()
  {
    uint32_t errors = 0;
    uint32_t firstError = 0;

    if (!openFile()) return;

    cartOn();

    if (!idFlash(false))
    {
      cartOff();
      closeInput();
      OSCR::UI::printLine(F("No flash chip found!"));
      OSCR::UI::error(F("Check cart/CE polarity"));
      return;
    }

    if (!chipErase())
    {
      cartOff();
      closeInput();
      return;
    }

    printHeader();
    OSCR::UI::printLine(F("Writing + verify..."));
    OSCR::UI::ProgressBar::init(kFlashSize);

    uint32_t const start = millis();

    ceOn();
    resetFlash();

    // Unlock bypass: 2 bus cycles per byte instead of 4
    command(0x20);

    for (uint32_t address = 0; (address < kFlashSize) && (errors <= kMaxWriteErrors); address += 512)
    {
      fillBuffer(address);

      for (uint16_t i = 0; i < 512; i++)
      {
        uint8_t const data = OSCR::Storage::Shared::buffer[i];

        // 0xFF is the erased state, nothing to program
        if (data == 0xFF) continue;

        writeByte(0x000, 0xA0);
        writeByte(address + i, data);

        if (!waitReady(address + i, data, 2000))
        {
          if (++errors > kMaxWriteErrors) break;
        }
      }

      // Verify the block right away (reads return array data in unlock bypass mode),
      // so the file does not need to be read a second time
      for (uint16_t i = 0; (i < 512) && (errors <= kMaxWriteErrors); i++)
      {
        if (readByte(address + i) != OSCR::Storage::Shared::buffer[i])
        {
          if (errors == 0) firstError = address + i;
          errors++;
        }
      }

      OSCR::UI::ProgressBar::advance(512);
    }

    // Leave unlock bypass mode
    writeByte(0x000, 0x90);
    writeByte(0x000, 0x00);
    resetFlash();
    ceOff();

    OSCR::UI::ProgressBar::finish();

    cartOff();
    closeInput();

    if (errors != 0)
    {
      OSCR::UI::print(F("First error 0x"));
      OSCR::UI::printHexLine(firstError);
      OSCR::UI::print(F("Failed bytes: "));
      OSCR::UI::printLine(errors);
      OSCR::UI::error(F("Write failed"));
      return;
    }

    OSCR::UI::print(F("Written in "));
    OSCR::UI::print((millis() - start) / 1000);
    OSCR::UI::printLine(F("s"));
    OSCR::UI::printLine(F("Verified OK"));
  }

  void verifyFlash()
  {
    if (!openFile()) return;

    cartOn();
    compare();
    cartOff();

    closeInput();
  }

  //******************************************
  // PIN TEST (multimeter + bus probe)
  //******************************************
  static void pinTestStep(__FlashStringHelper const * line1, __FlashStringHelper const * line2, __FlashStringHelper const * line3)
  {
    printHeader();
    OSCR::UI::printLine(line1);
    OSCR::UI::printLine(line2);
    OSCR::UI::printLine(line3);
    OSCR::UI::waitButton();
  }

  void pinTest()
  {
    cartOn();
    setAddress(0);

    // 1-2: CE line (PH0, SNES /RESET, cart pin 11)
    PORTH |= (1 << kPinCE);
    pinTestStep(F("1/4 CE line at 5V"), F("Measure R4 (left)"), F("Expected: ~5V"));

    PORTH &= ~(1 << kPinCE);
    pinTestStep(F("2/4 CE line at 0V"), F("Measure R4 (left)"), F("Expected: ~0V"));

    // 3: /WE line (PH5, SNES /WR, cart pin 3)
    PORTH &= ~(1 << kPinWE);
    pinTestStep(F("3/4 /WE line at 0V"), F("Measure both ends R2"), F("Expected: one ~0V"));
    PORTH |= (1 << kPinWE);

    // 4: bus probe with both CE levels. With an erased flash selected, "on" reads FF.
    printHeader();
    OSCR::UI::printLine(F("4/4 Bus probe"));

    for (uint8_t level = 0; level < 2; level++)
    {
      uint8_t idle;
      uint8_t selected;

      if (level)
      {
        PORTH |= (1 << kPinCE);
      }
      else
      {
        PORTH &= ~(1 << kPinCE);
      }

      delayMicroseconds(50);

      // Precharge to 00 and read with /OE high (idle) and low (selected)
      idle = readPrecharged(0, 0x00, false);
      selected = readPrecharged(0, 0x00, true);

      OSCR::UI::print(level ? F("CE5V idle=") : F("CE0V idle="));
      OSCR::UI::printHex(idle);
      OSCR::UI::print(F(" on="));
      OSCR::UI::printHexLine(selected);
    }

    cartOff();
    OSCR::UI::printLine(F("Write these down"));
  }
} /* namespace OSCR::Cores::GameCom */

#endif /* HAS_GAMECOM */
