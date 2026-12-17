/** @file
  8x8 bitmap font interface.
**/
#ifndef PELICAN_FONT8X8_H
#define PELICAN_FONT8X8_H

#include <Uefi.h>

#define FONT8X8_COUNT   95
#define FONT8X8_HEIGHT  8

extern CONST UINT8 gFont8x8[FONT8X8_COUNT][FONT8X8_HEIGHT];

#endif
