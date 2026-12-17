/** @file
  PelicanBike software graphics engine (anti-aliased vector rasterizer).

  All drawing is done into 32-bit 0xAARRGGBB buffers. Scene buffers are
  opaque (alpha = 0xFF); tile buffers use straight alpha so they can be
  composited over the scene. Coordinates passed to GfxDrawList are in
  scene units and transformed by per-slot affine matrices (already in
  pixel space) before rasterization.
**/
#ifndef PELICAN_GFX_H
#define PELICAN_GFX_H

#include <Uefi.h>
#include "ArtData.h"

#define GFX_MAX_W       1920
#define GFX_MAX_H       1200
#define GFX_MAX_EDGES   8192
#define GFX_SUBROWS     4

typedef struct {
  float a, b, c, d, e, f;   /* x' = a*x + c*y + e ; y' = b*x + d*y + f */
} GFX_XF;

typedef struct {
  UINT32 *Pix;              /* 0xAARRGGBB */
  UINT32  W;
  UINT32  H;
  BOOLEAN HasAlphaDst;      /* TRUE: tile/ARGB canvas; FALSE: opaque scene */
} GFX_CANVAS;

typedef struct {
  UINT8  Type;              /* 0 solid, 1 linear, 2 radial (pixel space) */
  UINT8  Stops;
  UINT32 Color;
  float  X0, Y0, X1, Y1;    /* linear p0,p1 or radial cx,cy,rx,ry */
  UINT32 StopCol[4];
  float  StopPos[4];
} GFX_PAINT;

/* ---- math helpers (no libm in freestanding EDK2) ---- */
float GfxSin (float Rad);
float GfxCos (float Rad);
float GfxSqrt (float X);
float GfxAtan2 (float Y, float X);
float GfxFloor (float X);
float GfxFmod (float X, float M);
float GfxAbs (float X);
float GfxClamp (float X, float Lo, float Hi);

/* ---- affine helpers ---- */
VOID  GfxIdentity (GFX_XF *X);
VOID  GfxMul (GFX_XF *Out, const GFX_XF *A, const GFX_XF *B);
VOID  GfxSetTranslate (GFX_XF *X, float Tx, float Ty);
VOID  GfxSetScale (GFX_XF *X, float Sx, float Sy);
VOID  GfxSetRotate (GFX_XF *X, float Deg);
VOID  GfxSetRotateAbout (GFX_XF *X, float Cx, float Cy, float Deg);
VOID  GfxSetScaleAbout (GFX_XF *X, float Cx, float Cy, float S);
VOID  GfxXfPoint (const GFX_XF *X, float x, float y, float *Ox, float *Oy);

/* ---- canvas primitives (pixel coordinates) ---- */
VOID  GfxClear (GFX_CANVAS *C, UINT32 Color);
VOID  GfxFillRect (GFX_CANVAS *C, float X, float Y, float W, float H, UINT32 Color);
VOID  GfxFillCircle (GFX_CANVAS *C, float Cx, float Cy, float R, UINT32 Color);
VOID  GfxFillEllipseRadial (GFX_CANVAS *C, float Cx, float Cy, float Rx, float Ry, const GFX_PAINT *Paint);
VOID  GfxFillRoundRect (GFX_CANVAS *C, float X, float Y, float W, float H, float R, UINT32 Color);
VOID  GfxStrokePolyline (GFX_CANVAS *C, const float *Pts, UINT32 Count, BOOLEAN Closed, float Width, UINT32 Color);

/* ---- display list execution (Xfs are scene-unit -> canvas-pixel) ---- */
VOID  GfxDrawList (GFX_CANVAS *C, UINT16 CmdStart, UINT16 CmdCount, const GFX_XF *Xfs);

/* ---- blitting ---- */
VOID  GfxBlitTile (GFX_CANVAS *Dst, const GFX_CANVAS *Tile, INT32 Dx, INT32 Dy);
VOID  GfxBlitOpaque (GFX_CANVAS *Dst, const GFX_CANVAS *Src, INT32 Dx, INT32 Dy);

/* ---- 8x8 ASCII text ---- */
UINT32 GfxTextWidth (const CHAR8 *Str, UINT8 Scale);
VOID   GfxDrawText (GFX_CANVAS *C, INT32 X, INT32 Y, const CHAR8 *Str, UINT32 Color, UINT8 Scale);

#endif
