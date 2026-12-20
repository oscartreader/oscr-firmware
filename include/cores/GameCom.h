#pragma once
#if !defined(OSCR_CORE_GAMECOM_H_)
# define OSCR_CORE_GAMECOM_H_

# include "config.h"

# if HAS_GAMECOM
#   include "syslibinc.h"
#   include "common/Types.h"

/**
 * @brief System core for the Tiger game.com
 *
 * Uses the passive "game.com -> OSCR" adapter in the SNES slot (5V).
 * Reads original cartridges and programs the open-source flash cart
 * by zwenergy (M29F160 in byte mode, 2MB).
 */
namespace OSCR::Cores::GameCom
{
  void menu();

  void printHeader();

  void cartOn();
  void cartOff();

  void ceOn();
  void ceOff();

  uint8_t readByte(uint32_t address);
  void writeByte(uint32_t address, uint8_t data);

  bool idFlash(bool verbose);
  uint32_t detectSize();

  void readROM();
  void writeFlash();
  void verifyFlash();
  void eraseFlash();
  void pinTest();
} /* namespace OSCR::Cores::GameCom */

# endif /* HAS_GAMECOM */
#endif /* OSCR_CORE_GAMECOM_H_ */
