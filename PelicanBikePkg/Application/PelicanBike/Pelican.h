/** @file
  PelicanBike scene compositor: pre-rendered parallax tiles + vector rider.
**/
#ifndef PELICAN_SCENE_H
#define PELICAN_SCENE_H

#include <Uefi.h>
#include "Gfx.h"
#include "Anim.h"

typedef struct {
  UINT32     SceneW;
  UINT32     SceneH;
  float      Scale;

  UINT32     *FrameBuf;
  GFX_CANVAS Frame;

  UINT32     *BaseBuf;
  GFX_CANVAS Base;

  UINT32     *RoadBuf;
  GFX_CANVAS Road;
  INT32      RoadY;

  UINT32     *TileBuf[ART_TILE_COUNT];
  GFX_CANVAS Tile[ART_TILE_COUNT];
  INT32      TileY[ART_TILE_COUNT];
  INT32      TilePixW[ART_TILE_COUNT];

  float      ChainPx[2 * 32];
  float      ChainLen[32];
  UINT32     ChainN;
  float      ChainTotalPx;
} PELICAN_CTX;

BOOLEAN
PelicanInit (
  PELICAN_CTX *Ctx,
  UINT32      SceneW,
  UINT32      SceneH
  );

VOID
PelicanFree (
  PELICAN_CTX *Ctx
  );

VOID
PelicanRender (
  PELICAN_CTX *Ctx,
  float       TimeSec,
  const CHAR8 *VersionStr,
  BOOLEAN     ShowHelp,
  BOOLEAN     Paused,
  float       Speed
  );

#endif
