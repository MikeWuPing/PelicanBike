/** @file
  PelicanBike scene compositor.

  Background tiles (clouds, hills, trees, grass, road marks, foreground) are
  rasterized once at startup into ARGB tiles and blitted at layer speeds.
  The rider, sun, shadow, dust and chain are drawn per frame from the C
  display lists (ArtData.c) with animation transforms.
**/
#include "Pelican.h"
#include "Gfx.h"
#include "Anim.h"
#include <Library/MemoryAllocationLib.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>

#define SCENE_PI       3.14159265358979f
#define SCENE_RH       392.0f
#define SCENE_FH       810.0f
#define SCENE_BB       558.0f
#define SCENE_HUB_Y    516.0f

/* ------------------------------------------------------------------ */
/* helpers                                                             */
/* ------------------------------------------------------------------ */
static VOID
StrCopy (
  CHAR8       *Dst,
  UINTN       DstSize,
  const CHAR8 *Src
  )
{
  UINTN I = 0;
  if (DstSize == 0) {
    return;
  }
  while (Src[I] != '\0' && I + 1 < DstSize) {
    Dst[I] = Src[I];
    I++;
  }
  Dst[I] = '\0';
}

static float
EaseOutBezier (
  float X
  )
{
  float T = X;
  UINT32 I;
  for (I = 0; I < 6; I++) {
    float F = 1.74f * T * T - 0.74f * T * T * T - X;
    float D = 3.48f * T - 2.22f * T * T;
    if (GfxAbs (D) < 1e-5f) {
      break;
    }
    T = GfxClamp (T - F / D, 0.0f, 1.0f);
  }
  return 3.0f * T * T - 2.0f * T * T * T;
}

static VOID
SetSlot (
  GFX_XF       *Xfs,
  UINT32       Slot,
  const GFX_XF *Base,
  const GFX_XF *Local
  )
{
  GfxMul (&Xfs[Slot], Base, Local);
}

static VOID
DrawList (
  PELICAN_CTX  *C,
  UINT32       ListId,
  const GFX_XF *Xfs
  )
{
  GfxDrawList (&C->Frame, gArtListStart[ListId], gArtListCount[ListId], Xfs);
}

/* ------------------------------------------------------------------ */
/* tile cache                                                          */
/* ------------------------------------------------------------------ */
static BOOLEAN
InitTile (
  PELICAN_CTX *C,
  UINT32      Idx
  )
{
  const ART_TILE_META *M = &gArtTiles[Idx];
  INT32  Wpx, Hpx;
  UINTN  Bytes;
  GFX_XF Xfs[XF_COUNT];
  UINT32 I;

  Wpx = (INT32)(M->W * C->Scale + 0.5f);
  Hpx = (INT32)((M->Y1 - M->Y0) * C->Scale + 0.5f);
  if (Wpx < 1) { Wpx = 1; }
  if (Hpx < 1) { Hpx = 1; }
  Bytes = (UINTN)Wpx * (UINTN)Hpx * sizeof (UINT32);
  C->TileBuf[Idx] = AllocateZeroPool (Bytes);
  if (C->TileBuf[Idx] == NULL) {
    return FALSE;
  }
  C->Tile[Idx].Pix = C->TileBuf[Idx];
  C->Tile[Idx].W = (UINT32)Wpx;
  C->Tile[Idx].H = (UINT32)Hpx;
  C->Tile[Idx].HasAlphaDst = TRUE;
  C->TileY[Idx] = (INT32)(M->Y0 * C->Scale + 0.5f);
  C->TilePixW[Idx] = Wpx;

  for (I = 0; I < XF_COUNT; I++) {
    GfxIdentity (&Xfs[I]);
  }
  Xfs[0].a = (float)Wpx / M->W;
  Xfs[0].d = C->Scale;
  Xfs[0].f = -M->Y0 * C->Scale;
  GfxDrawList (&C->Tile[Idx], M->CmdStart, M->CmdCount, Xfs);
  return TRUE;
}

static VOID
BlitLayer (
  PELICAN_CTX *C,
  UINT32      Idx,
  float       TimeSec
  )
{
  const ART_TILE_META *M = &gArtTiles[Idx];
  float  Off;
  INT32  OffPx, X;
  Off = GfxFmod (M->Speed * TimeSec, M->W);
  OffPx = (INT32)(Off * (float)C->TilePixW[Idx] / M->W + 0.5f);
  for (X = -OffPx; X < (INT32)C->SceneW; X += C->TilePixW[Idx]) {
    GfxBlitTile (&C->Frame, &C->Tile[Idx], X, C->TileY[Idx]);
  }
}

/* ------------------------------------------------------------------ */
/* chain                                                               */
/* ------------------------------------------------------------------ */
static VOID
ChainAdd (
  float  *Pts,
  UINT32 *N,
  float  X,
  float  Y
  )
{
  Pts[2 * (*N)] = X;
  Pts[2 * (*N) + 1] = Y;
  (*N)++;
}

static VOID
BuildChain (
  PELICAN_CTX *C
  )
{
  float  Scene[2 * 32];
  UINT32 N = 0, I;
  float  Ang, Dx, Dy, Len;
  float  S = C->Scale;

  ChainAdd (Scene, &N, 392.0f, 498.0f);
  ChainAdd (Scene, &N, 558.0f, 489.0f);
  for (I = 1; I <= 12; I++) {
    Ang = (-90.0f + 15.0f * (float)I) * (SCENE_PI / 180.0f);
    ChainAdd (Scene, &N, 558.0f + 27.0f * GfxCos (Ang), 516.0f + 27.0f * GfxSin (Ang));
  }
  ChainAdd (Scene, &N, 392.0f, 534.0f);
  for (I = 1; I <= 8; I++) {
    Ang = (90.0f + 22.5f * (float)I) * (SCENE_PI / 180.0f);
    ChainAdd (Scene, &N, 392.0f + 18.0f * GfxCos (Ang), 516.0f + 18.0f * GfxSin (Ang));
  }
  C->ChainN = N;
  for (I = 0; I < N; I++) {
    C->ChainPx[2 * I] = Scene[2 * I] * S;
    C->ChainPx[2 * I + 1] = Scene[2 * I + 1] * S;
  }
  C->ChainLen[0] = 0.0f;
  for (I = 1; I < N; I++) {
    Dx = C->ChainPx[2 * I] - C->ChainPx[2 * (I - 1)];
    Dy = C->ChainPx[2 * I + 1] - C->ChainPx[2 * (I - 1) + 1];
    Len = GfxSqrt (Dx * Dx + Dy * Dy);
    C->ChainLen[I] = C->ChainLen[I - 1] + Len;
  }
  C->ChainTotalPx = C->ChainLen[N - 1];
}

static VOID
ChainPointAt (
  const PELICAN_CTX *C,
  float             L,
  float             *X,
  float             *Y
  )
{
  UINT32 I;
  if (L <= 0.0f) {
    *X = C->ChainPx[0];
    *Y = C->ChainPx[1];
    return;
  }
  if (L >= C->ChainTotalPx) {
    *X = C->ChainPx[2 * (C->ChainN - 1)];
    *Y = C->ChainPx[2 * (C->ChainN - 1) + 1];
    return;
  }
  for (I = 0; I + 1 < C->ChainN; I++) {
    if (L <= C->ChainLen[I + 1]) {
      float Span = C->ChainLen[I + 1] - C->ChainLen[I];
      float F = Span > 1e-6f ? (L - C->ChainLen[I]) / Span : 0.0f;
      *X = C->ChainPx[2 * I] + F * (C->ChainPx[2 * (I + 1)] - C->ChainPx[2 * I]);
      *Y = C->ChainPx[2 * I + 1] + F * (C->ChainPx[2 * (I + 1) + 1] - C->ChainPx[2 * I + 1]);
      return;
    }
  }
  *X = C->ChainPx[2 * (C->ChainN - 1)];
  *Y = C->ChainPx[2 * (C->ChainN - 1) + 1];
}

static VOID
DrawChainDash (
  PELICAN_CTX *C,
  float       S0,
  float       S1,
  float       Width
  )
{
  float  Pts[2 * 24];
  UINT32 N = 0, I;
  float  X, Y;
  if (S1 - S0 < 0.2f) {
    return;
  }
  ChainPointAt (C, S0, &X, &Y);
  Pts[2 * N] = X; Pts[2 * N + 1] = Y; N++;
  for (I = 1; I + 1 < C->ChainN; I++) {
    if (C->ChainLen[I] > S0 && C->ChainLen[I] < S1) {
      Pts[2 * N] = C->ChainPx[2 * I];
      Pts[2 * N + 1] = C->ChainPx[2 * I + 1];
      N++;
    }
  }
  ChainPointAt (C, S1, &X, &Y);
  Pts[2 * N] = X; Pts[2 * N + 1] = Y; N++;
  GfxStrokePolyline (&C->Frame, Pts, N, FALSE, Width, 0xFFDCE5EFu);
}

static VOID
DrawChain (
  PELICAN_CTX *C,
  const PELICAN_ANIM *A
  )
{
  float  S = C->Scale;
  float  Period = 16.0f * S;
  float  Dash = 9.0f * S;
  float  Phase = A->ChainPhase * S;
  float  Total = C->ChainTotalPx;
  float  Start, End;
  UINT32 K;

  GfxStrokePolyline (&C->Frame, C->ChainPx, C->ChainN, FALSE, 9.0f * S, 0xFF1B2D41u);
  if (Period <= 0.01f) {
    return;
  }
  for (K = 0; K < 64; K++) {
    Start = (float)K * Period + Phase;
    if (Start >= Total) {
      break;
    }
    End = Start + Dash;
    if (End <= Total) {
      DrawChainDash (C, Start, End, 4.4f * S);
    } else {
      DrawChainDash (C, Start, Total, 4.4f * S);
      DrawChainDash (C, 0.0f, End - Total, 4.4f * S);
    }
  }
}

/* ------------------------------------------------------------------ */
/* init / free                                                         */
/* ------------------------------------------------------------------ */
BOOLEAN
PelicanInit (
  PELICAN_CTX *C,
  UINT32      SceneW,
  UINT32      SceneH
  )
{
  UINT32 I, Idx;
  GFX_XF Xfs[XF_COUNT];
  UINTN  Bytes;
  INT32  RoadH;
  float  D;

  ZeroMem (C, sizeof (*C));
  C->SceneW = SceneW;
  C->SceneH = SceneH;
  C->Scale = (float)SceneW / 1200.0f;
  Bytes = (UINTN)SceneW * (UINTN)SceneH * sizeof (UINT32);

  C->FrameBuf = AllocateZeroPool (Bytes);
  C->BaseBuf = AllocateZeroPool (Bytes);
  if (C->FrameBuf == NULL || C->BaseBuf == NULL) {
    PelicanFree (C);
    return FALSE;
  }
  C->Frame.Pix = C->FrameBuf;
  C->Frame.W = SceneW;
  C->Frame.H = SceneH;
  C->Frame.HasAlphaDst = FALSE;
  C->Base.Pix = C->BaseBuf;
  C->Base.W = SceneW;
  C->Base.H = SceneH;
  C->Base.HasAlphaDst = FALSE;

  for (I = 0; I < XF_COUNT; I++) {
    GfxIdentity (&Xfs[I]);
  }
  Xfs[0].a = C->Scale;
  Xfs[0].d = C->Scale;
  GfxDrawList (&C->Base, gArtListStart[LIST_BASE], gArtListCount[LIST_BASE], Xfs);

  /* road base strip (curb + asphalt) */
  C->RoadY = (INT32)(534.0f * C->Scale + 0.5f);
  RoadH = (INT32)SceneH - C->RoadY;
  if (RoadH < 1) {
    PelicanFree (C);
    return FALSE;
  }
  C->RoadBuf = AllocateZeroPool ((UINTN)SceneW * (UINTN)RoadH * sizeof (UINT32));
  if (C->RoadBuf == NULL) {
    PelicanFree (C);
    return FALSE;
  }
  C->Road.Pix = C->RoadBuf;
  C->Road.W = SceneW;
  C->Road.H = (UINT32)RoadH;
  C->Road.HasAlphaDst = FALSE;
  for (I = 0; I < XF_COUNT; I++) {
    GfxIdentity (&Xfs[I]);
  }
  D = (float)RoadH / 141.0f;
  Xfs[0].a = C->Scale;
  Xfs[0].d = D;
  Xfs[0].f = -534.0f * D;
  GfxDrawList (&C->Road, gArtListStart[LIST_ROAD_BASE], gArtListCount[LIST_ROAD_BASE], Xfs);

  for (Idx = 0; Idx < ART_TILE_COUNT; Idx++) {
    if (!InitTile (C, Idx)) {
      PelicanFree (C);
      return FALSE;
    }
  }
  BuildChain (C);
  return TRUE;
}

VOID
PelicanFree (
  PELICAN_CTX *C
  )
{
  UINT32 I;
  if (C->FrameBuf != NULL) { FreePool (C->FrameBuf); C->FrameBuf = NULL; }
  if (C->BaseBuf != NULL) { FreePool (C->BaseBuf); C->BaseBuf = NULL; }
  if (C->RoadBuf != NULL) { FreePool (C->RoadBuf); C->RoadBuf = NULL; }
  for (I = 0; I < ART_TILE_COUNT; I++) {
    if (C->TileBuf[I] != NULL) {
      FreePool (C->TileBuf[I]);
      C->TileBuf[I] = NULL;
    }
  }
}

/* ------------------------------------------------------------------ */
/* HUD                                                                 */
/* ------------------------------------------------------------------ */
static VOID
DrawPill (
  PELICAN_CTX *C,
  INT32       X,
  INT32       Y,
  UINT32      W,
  UINT32      H,
  UINT32      Bg
  )
{
  GfxFillRoundRect (&C->Frame, (float)X, (float)Y, (float)W, (float)H, (float)H * 0.5f, Bg);
}

static VOID
DrawHud (
  PELICAN_CTX *C,
  const CHAR8 *VersionStr,
  BOOLEAN     ShowHelp,
  BOOLEAN     Paused,
  float       Speed
  )
{
  CHAR8  Buf[128];
  UINT32 W, X, Y;
  INT32  Fw = (INT32)C->SceneW;
  INT32  Fh = (INT32)C->SceneH;
  CHAR8  Num[16];
  UINT32 Pct, I;
  UINTN  N;

  /* version badge, always visible (top-left) */
  StrCopy (Buf, sizeof (Buf), "PELICAN BIKE  ");
  if (VersionStr != NULL) {
    UINTN L = AsciiStrLen (Buf);
    StrCopy (Buf + L, sizeof (Buf) - L, VersionStr);
  }
  W = GfxTextWidth (Buf, 1) + 14;
  DrawPill (C, 10, 8, W, 18, 0xB8FFFFFFu);
  GfxDrawText (&C->Frame, 17, 13, Buf, 0xE61B3148u, 1);

  /* controls hint (bottom-left) */
  if (ShowHelp) {
    StrCopy (Buf, sizeof (Buf), "ESC/Q QUIT  SPACE PAUSE  +/- SPEED  R RESET  H HELP");
    W = GfxTextWidth (Buf, 1) + 14;
    DrawPill (C, 10, Fh - 26, W, 18, 0x99152233u);
    GfxDrawText (&C->Frame, 17, Fh - 21, Buf, 0xE6FFFFFFu, 1);
  }

  /* speed badge (top-right) whenever speed differs from 100% */
  if (!Paused && (Speed > 1.001f || Speed < 0.999f)) {
    Pct = (UINT32)(Speed * 100.0f + 0.5f);
    N = 0;
    StrCopy (Num, sizeof (Num), "SPEED ");
    N = AsciiStrLen (Num);
    if (Pct >= 100) {
      Num[N++] = (CHAR8)('0' + (Pct / 100) % 10);
    }
    Num[N++] = (CHAR8)('0' + (Pct / 10) % 10);
    Num[N++] = (CHAR8)('0' + (Pct % 10));
    Num[N++] = '%';
    Num[N] = '\0';
    W = GfxTextWidth (Num, 1) + 14;
    X = ((UINT32)Fw > W + 10) ? ((UINT32)Fw - W - 10) : 0;
    DrawPill (C, (INT32)X, 8, W, 18, 0xCC152233u);
    GfxDrawText (&C->Frame, (INT32)X + 7, 13, Num, 0xFFFFD45Cu, 1);
  }

  /* paused banner + speed readout */
  if (Paused) {
    Pct = (UINT32)(Speed * 100.0f + 0.5f);
    N = 0;
    /* integer percent without PrintLib float support */
    if (Pct >= 100) {
      Num[N++] = (CHAR8)('0' + (Pct / 100) % 10);
    }
    Num[N++] = (CHAR8)('0' + (Pct / 10) % 10);
    Num[N++] = (CHAR8)('0' + (Pct % 10));
    Num[N++] = '%';
    Num[N] = '\0';
    StrCopy (Buf, sizeof (Buf), "PAUSED  SPEED ");
    for (I = 0; Num[I] != '\0'; I++) {
      UINTN L = AsciiStrLen (Buf);
      if (L + 1 < sizeof (Buf)) {
        Buf[L] = Num[I];
        Buf[L + 1] = '\0';
      }
    }
    {
      UINTN L = AsciiStrLen (Buf);
      StrCopy (Buf + L, sizeof (Buf) - L, "  -  SPACE TO RESUME");
    }
    W = GfxTextWidth (Buf, 2) + 26;
    X = ((UINT32)Fw > W) ? ((UINT32)Fw - W) / 2 : 0;
    Y = 26;
    DrawPill (C, (INT32)X, (INT32)Y, W, 34, 0xCC152233u);
    GfxDrawText (&C->Frame, (INT32)X + 13, (INT32)Y + 9, Buf, 0xFFFFD45Cu, 2);
  }
}

/* ------------------------------------------------------------------ */
/* per-frame render                                                    */
/* ------------------------------------------------------------------ */
VOID
PelicanRender (
  PELICAN_CTX *C,
  float       TimeSec,
  const CHAR8 *VersionStr,
  BOOLEAN     ShowHelp,
  BOOLEAN     Paused,
  float       Speed
  )
{
  PELICAN_ANIM A;
  GFX_XF Base, L[XF_COUNT], Xfs[XF_COUNT], T1, T2, T3;
  UINT32 I;
  float  S = C->Scale;
  GFX_PAINT Paint;
  float  Cx, Cy, Rx, Ry, U, Op, Alpha;
  static const float DustX[3] = { 322.0f, 310.0f, 334.0f };
  static const float DustY[3] = { 600.0f, 606.0f, 608.0f };
  static const float DustR[3] = { 13.0f, 10.0f, 8.0f };

  PelicanAnimCompute (TimeSec, &A);
  CopyMem (C->FrameBuf, C->BaseBuf, (UINTN)C->SceneW * (UINTN)C->SceneH * sizeof (UINT32));

  /* ---------- transforms (scene units) ---------- */
  GfxSetScale (&Base, S, S);
  for (I = 0; I < XF_COUNT; I++) {
    GfxIdentity (&L[I]);
  }
  GfxSetTranslate (&L[XF_BODY], 0.0f, A.Bob);

  /* far wing: T(560,240+bob) R(deg) S(0.95) */
  GfxSetTranslate (&T1, 560.0f, 240.0f + A.Bob);
  GfxSetRotate (&T2, A.WingFarDeg);
  GfxSetScale (&T3, 0.95f, 0.95f);
  GfxMul (&T2, &T2, &T3);
  GfxMul (&L[XF_FAR_WING], &T1, &T2);

  /* legs */
  GfxSetTranslate (&T1, 518.0f, 329.0f + A.Bob);
  GfxSetRotate (&T2, A.ThighFarDeg);
  GfxMul (&L[XF_THIGH_FAR], &T1, &T2);
  GfxSetTranslate (&T1, A.KneeFarX, A.KneeFarY);
  GfxSetRotate (&T2, A.ShinFarDeg);
  GfxMul (&L[XF_SHIN_FAR], &T1, &T2);

  GfxSetTranslate (&T1, 500.0f, 332.0f + A.Bob);
  GfxSetRotate (&T2, A.ThighNearDeg);
  GfxMul (&L[XF_THIGH_NEAR], &T1, &T2);
  GfxSetTranslate (&T1, A.KneeNearX, A.KneeNearY);
  GfxSetRotate (&T2, A.ShinNearDeg);
  GfxMul (&L[XF_SHIN_NEAR], &T1, &T2);

  /* cranks / pedals */
  GfxSetRotateAbout (&L[XF_CRANK_FAR], SCENE_BB, SCENE_HUB_Y, A.ThetaDeg);
  GfxSetRotateAbout (&L[XF_CRANK_NEAR], SCENE_BB, SCENE_HUB_Y, A.ThetaDeg);
  GfxSetTranslate (&L[XF_PEDAL_FAR], A.PedalFarX, A.PedalFarY);
  GfxSetTranslate (&L[XF_PEDAL_NEAR], A.PedalNearX, A.PedalNearY);

  /* wheels / sprocket / chainring */
  GfxSetTranslate (&T1, SCENE_RH, SCENE_HUB_Y);
  GfxSetRotate (&T2, A.WheelDeg);
  GfxMul (&L[XF_WHEEL_REAR], &T1, &T2);
  GfxSetTranslate (&T1, SCENE_FH, SCENE_HUB_Y);
  GfxSetRotate (&T2, A.WheelDeg);
  GfxMul (&L[XF_WHEEL_FRONT], &T1, &T2);
  GfxSetRotateAbout (&L[XF_SPROCKET], SCENE_RH, SCENE_HUB_Y, A.WheelDeg);
  GfxSetRotateAbout (&L[XF_CHAINRING], SCENE_BB, SCENE_HUB_Y, A.ThetaDeg);

  /* scarf */
  GfxSetTranslate (&T1, 550.0f, 208.0f + A.Bob);
  GfxSetRotate (&T2, A.ScarfBDeg);
  GfxMul (&L[XF_SCARF_B], &T1, &T2);
  GfxSetRotate (&T2, A.ScarfADeg);
  GfxMul (&L[XF_SCARF_A], &T1, &T2);

  /* near wing / head */
  GfxSetTranslate (&T1, 534.0f, 250.0f + A.Bob);
  GfxSetRotate (&T2, A.WingNearDeg);
  GfxMul (&L[XF_WING_NEAR], &T1, &T2);
  GfxSetTranslate (&T1, 584.0f, 202.0f + A.Bob);
  GfxSetRotate (&T2, A.HeadDeg);
  GfxMul (&L[XF_HEAD], &T1, &T2);

  /* sun */
  GfxSetRotateAbout (&L[XF_SUN_RAYS], 1035.0f, 105.0f, A.SunRayDeg);
  GfxSetScaleAbout (&L[XF_SUN_CORE], 1035.0f, 105.0f, A.SunPulse);

  for (I = 0; I < XF_COUNT; I++) {
    SetSlot (Xfs, I, &Base, &L[I]);
  }

  /* ---------- background ---------- */
  DrawList (C, LIST_SUN_RAYS, Xfs);
  DrawList (C, LIST_SUN_CORE, Xfs);

  BlitLayer (C, ART_TILE_CLOUDS, TimeSec);
  BlitLayer (C, ART_TILE_HILLS_FAR, TimeSec);
  BlitLayer (C, ART_TILE_HILLS_NEAR, TimeSec);
  BlitLayer (C, ART_TILE_MID, TimeSec);
  BlitLayer (C, ART_TILE_NEAR, TimeSec);

  GfxBlitOpaque (&C->Frame, &C->Road, 0, C->RoadY);
  BlitLayer (C, ART_TILE_ROAD, TimeSec);

  /* soft ground shadow */
  Cx = 600.0f * S;
  Cy = 608.0f * S;
  Rx = 272.0f * S * A.ShadowScaleX;
  Ry = 27.0f * S;
  Alpha = A.ShadowAlpha;
  Paint.Type = 2;
  Paint.Stops = 3;
  Paint.Color = 0;
  Paint.X0 = Cx; Paint.Y0 = Cy; Paint.X1 = Rx; Paint.Y1 = Ry;
  Paint.StopCol[0] = ((UINT32)(Alpha * 255.0f + 0.5f) << 24) | 0x0018222Fu;
  Paint.StopCol[1] = Paint.StopCol[0];
  Paint.StopCol[2] = 0x0018222Fu;
  Paint.StopPos[0] = 0.0f;
  Paint.StopPos[1] = 0.55f;
  Paint.StopPos[2] = 1.0f;
  GfxFillEllipseRadial (&C->Frame, Cx, Cy, Rx, Ry, &Paint);

  /* dust puffs behind the rear wheel */
  for (I = 0; I < 3; I++) {
    if (A.Dust[I] < 0.0f) {
      continue;
    }
    U = EaseOutBezier (A.Dust[I]);
    if (U < 0.18f) {
      Op = 0.55f * (U / 0.18f);
    } else {
      Op = 0.55f * (1.0f - (U - 0.18f) / 0.82f);
    }
    if (Op <= 0.002f) {
      continue;
    }
    Cx = (DustX[I] - 105.0f * U) * S;
    Cy = (DustY[I] - 30.0f * U) * S;
    Rx = DustR[I] * (0.35f + 1.10f * U) * S;
    Alpha = Op * 255.0f + 0.5f;
    if (Alpha > 255.0f) { Alpha = 255.0f; }
    GfxFillCircle (&C->Frame, Cx, Cy, Rx, ((UINT32)Alpha << 24) | 0x00EFE3CCu);
  }

  /* ---------- rider ---------- */
  DrawList (C, LIST_R_FAR_WING, Xfs);
  DrawList (C, LIST_R_FAR_LEG, Xfs);
  DrawList (C, LIST_R_FAR_CRANK, Xfs);
  DrawList (C, LIST_R_FAR_PEDAL, Xfs);

  /* wheel art list uses XF_WHEEL_REAR; reuse it for the front wheel */
  DrawList (C, LIST_WHEEL, Xfs);
  Xfs[XF_WHEEL_REAR] = Xfs[XF_WHEEL_FRONT];
  DrawList (C, LIST_WHEEL, Xfs);

  DrawList (C, LIST_R_BIKE, Xfs);
  DrawChain (C, &A);
  DrawList (C, LIST_R_CHAINRING, Xfs);

  DrawList (C, LIST_R_NEAR_LEG, Xfs);
  DrawList (C, LIST_R_NEAR_CRANK, Xfs);
  DrawList (C, LIST_R_NEAR_PEDAL, Xfs);

  DrawList (C, LIST_R_BODY, Xfs);
  DrawList (C, LIST_R_SCARF, Xfs);
  DrawList (C, LIST_R_NEAR_WING, Xfs);
  DrawList (C, LIST_R_HEAD, Xfs);

  /* ---------- foreground ---------- */
  BlitLayer (C, ART_TILE_FG, TimeSec);

  /* ---------- HUD ---------- */
  DrawHud (C, VersionStr, ShowHelp, Paused, Speed);
}
