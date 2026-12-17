/** @file
  PelicanBike software graphics engine.

  Anti-aliased scanline rasterizer with nonzero winding, round-capped
  strokes, linear/radial gradients and ARGB tile support. No libm.
**/
#include "Gfx.h"
#include "Font8x8.h"
#include <Library/BaseMemoryLib.h>

/* MSVC emits a reference to _fltused whenever floating point is used;
   freestanding EDK2 builds have no CRT, so provide the symbol here. */
int _fltused = 0x9875;

#define GFX_PI       3.14159265358979f
#define GFX_HALF_PI  1.57079632679490f
#define GFX_TWO_PI   6.28318530717959f

typedef struct {
  float X0;
  float Y0;
  float DxDy;
  float YMin;
  float YMax;
  INT32 Dir;
} GFX_EDGE;

static UINT16   mCov[GFX_MAX_W + 4];
static GFX_EDGE mEdges[GFX_MAX_EDGES];
static UINT32   mEdgeCount;
static INT32    mActive[GFX_MAX_EDGES];
static float    mXs[GFX_MAX_EDGES];
static INT32    mDirs[GFX_MAX_EDGES];

/* ------------------------------------------------------------------ */
/* math helpers                                                        */
/* ------------------------------------------------------------------ */
float
GfxAbs (
  float X
  )
{
  return X < 0.0f ? -X : X;
}

float
GfxFloor (
  float X
  )
{
  INT32 I = (INT32)X;
  if ((float)I > X) {
    I--;
  }
  return (float)I;
}

float
GfxClamp (
  float X,
  float Lo,
  float Hi
  )
{
  if (X < Lo) {
    return Lo;
  }
  if (X > Hi) {
    return Hi;
  }
  return X;
}

float
GfxFmod (
  float X,
  float M
  )
{
  if (M <= 0.0f) {
    return 0.0f;
  }
  return X - M * GfxFloor (X / M);
}

float
GfxSqrt (
  float X
  )
{
  float R;
  INT32 I;
  if (X <= 0.0f) {
    return 0.0f;
  }
  R = X > 1.0f ? X : 1.0f;
  for (I = 0; I < 24; I++) {
    R = 0.5f * (R + X / R);
  }
  return R;
}

float
GfxSin (
  float Rad
  )
{
  float X;
  float X2;
  X = GfxFmod (Rad + GFX_PI, GFX_TWO_PI) - GFX_PI;
  if (X > GFX_HALF_PI) {
    X = GFX_PI - X;
  } else if (X < -GFX_HALF_PI) {
    X = -GFX_PI - X;
  }
  X2 = X * X;
  return X * (1.0f + X2 * (-0.16666667f + X2 * (0.0083333310f + X2 * (-0.0001984090f + X2 * 0.0000027526f))));
}

float
GfxCos (
  float Rad
  )
{
  return GfxSin (Rad + GFX_HALF_PI);
}

static float
GfxAtanUnit (
  float X
  )
{
  float X2 = X * X;
  return X * (0.9998660f + X2 * (-0.3302995f + X2 * (0.1801410f + X2 * (-0.0851330f + X2 * 0.0208351f))));
}

float
GfxAtan2 (
  float Y,
  float X
  )
{
  float Ax = GfxAbs (X);
  float Ay = GfxAbs (Y);
  float A;
  if (Ax == 0.0f && Ay == 0.0f) {
    return 0.0f;
  }
  if (Ay <= Ax) {
    A = GfxAtanUnit (Ay / Ax);
  } else {
    A = GFX_HALF_PI - GfxAtanUnit (Ax / Ay);
  }
  if (X < 0.0f) {
    A = GFX_PI - A;
  }
  if (Y < 0.0f) {
    A = -A;
  }
  return A;
}

/* ------------------------------------------------------------------ */
/* affine helpers                                                      */
/* ------------------------------------------------------------------ */
VOID
GfxIdentity (
  GFX_XF *X
  )
{
  X->a = 1.0f; X->b = 0.0f; X->c = 0.0f; X->d = 1.0f; X->e = 0.0f; X->f = 0.0f;
}

VOID
GfxMul (
  GFX_XF       *Out,
  const GFX_XF *A,
  const GFX_XF *B
  )
{
  GFX_XF R;
  R.a = A->a * B->a + A->c * B->b;
  R.b = A->b * B->a + A->d * B->b;
  R.c = A->a * B->c + A->c * B->d;
  R.d = A->b * B->c + A->d * B->d;
  R.e = A->a * B->e + A->c * B->f + A->e;
  R.f = A->b * B->e + A->d * B->f + A->f;
  *Out = R;
}

VOID
GfxSetTranslate (
  GFX_XF *X,
  float  Tx,
  float  Ty
  )
{
  GfxIdentity (X);
  X->e = Tx;
  X->f = Ty;
}

VOID
GfxSetScale (
  GFX_XF *X,
  float  Sx,
  float  Sy
  )
{
  GfxIdentity (X);
  X->a = Sx;
  X->d = Sy;
}

VOID
GfxSetRotate (
  GFX_XF *X,
  float  Deg
  )
{
  float A = Deg * (GFX_PI / 180.0f);
  float C = GfxCos (A);
  float S = GfxSin (A);
  X->a = C;  X->b = S;  X->c = -S; X->d = C; X->e = 0.0f; X->f = 0.0f;
}

VOID
GfxSetRotateAbout (
  GFX_XF *X,
  float  Cx,
  float  Cy,
  float  Deg
  )
{
  GFX_XF T1, R, T2;
  GfxSetTranslate (&T1, Cx, Cy);
  GfxSetRotate (&R, Deg);
  GfxSetTranslate (&T2, -Cx, -Cy);
  GfxMul (&R, &T1, &R);
  GfxMul (X, &R, &T2);
}

VOID
GfxSetScaleAbout (
  GFX_XF *X,
  float  Cx,
  float  Cy,
  float  S
  )
{
  GFX_XF T1, R, T2;
  GfxSetTranslate (&T1, Cx, Cy);
  GfxSetScale (&R, S, S);
  GfxSetTranslate (&T2, -Cx, -Cy);
  GfxMul (&R, &T1, &R);
  GfxMul (X, &R, &T2);
}

VOID
GfxXfPoint (
  const GFX_XF *X,
  float        x,
  float        y,
  float        *Ox,
  float        *Oy
  )
{
  *Ox = X->a * x + X->c * y + X->e;
  *Oy = X->b * x + X->d * y + X->f;
}

/* ------------------------------------------------------------------ */
/* pixel blending                                                      */
/* ------------------------------------------------------------------ */
static VOID
BlendPixel (
  GFX_CANVAS *C,
  UINT32     Idx,
  UINT32     Src,
  UINT32     A
  )
{
  UINT32 D;
  UINT32 Sr, Sg, Sb, Dr, Dg, Db;
  UINT32 Ia;
  float  Sa, Da, Oa, Inv;

  if (A == 0) {
    return;
  }
  if (A > 255) {
    A = 255;
  }
  if (!C->HasAlphaDst) {
    if (A == 255) {
      C->Pix[Idx] = 0xFF000000u | (Src & 0x00FFFFFFu);
      return;
    }
    D = C->Pix[Idx];
    Ia = 255 - A;
    Sr = (Src >> 16) & 0xFF; Sg = (Src >> 8) & 0xFF; Sb = Src & 0xFF;
    Dr = (D >> 16) & 0xFF;   Dg = (D >> 8) & 0xFF;   Db = D & 0xFF;
    Dr = (Sr * A + Dr * Ia + 127) / 255;
    Dg = (Sg * A + Dg * Ia + 127) / 255;
    Db = (Sb * A + Db * Ia + 127) / 255;
    C->Pix[Idx] = 0xFF000000u | (Dr << 16) | (Dg << 8) | Db;
    return;
  }

  /* straight-alpha destination (tile canvases) */
  Sa = (float)A / 255.0f;
  D = C->Pix[Idx];
  Da = (float)(D >> 24) / 255.0f;
  Oa = Sa + Da * (1.0f - Sa);
  if (Oa <= 0.0001f) {
    C->Pix[Idx] = 0;
    return;
  }
  Inv = Da * (1.0f - Sa);
  Sr = (Src >> 16) & 0xFF; Sg = (Src >> 8) & 0xFF; Sb = Src & 0xFF;
  Dr = (D >> 16) & 0xFF;   Dg = (D >> 8) & 0xFF;   Db = D & 0xFF;
  Dr = (UINT32)(((float)Sr * Sa + (float)Dr * Inv) / Oa + 0.5f);
  Dg = (UINT32)(((float)Sg * Sa + (float)Dg * Inv) / Oa + 0.5f);
  Db = (UINT32)(((float)Sb * Sa + (float)Db * Inv) / Oa + 0.5f);
  C->Pix[Idx] = ((UINT32)(Oa * 255.0f + 0.5f) << 24) | (Dr << 16) | (Dg << 8) | Db;
}

/* ------------------------------------------------------------------ */
/* gradient evaluation                                                 */
/* ------------------------------------------------------------------ */
static UINT32
LerpColor (
  UINT32 C0,
  UINT32 C1,
  float  T
  )
{
  UINT32 A, R, G, B;
  A = (UINT32)((float)((C0 >> 24) & 0xFF) + ((float)((C1 >> 24) & 0xFF) - (float)((C0 >> 24) & 0xFF)) * T + 0.5f);
  R = (UINT32)((float)((C0 >> 16) & 0xFF) + ((float)((C1 >> 16) & 0xFF) - (float)((C0 >> 16) & 0xFF)) * T + 0.5f);
  G = (UINT32)((float)((C0 >> 8) & 0xFF) + ((float)((C1 >> 8) & 0xFF) - (float)((C0 >> 8) & 0xFF)) * T + 0.5f);
  B = (UINT32)((float)(C0 & 0xFF) + ((float)(C1 & 0xFF) - (float)(C0 & 0xFF)) * T + 0.5f);
  return (A << 24) | (R << 16) | (G << 8) | B;
}

static UINT32
EvalPaint (
  const GFX_PAINT *P,
  float           X,
  float           Y
  )
{
  float  T;
  UINT32 I;

  if (P->Type == 0) {
    return P->Color;
  }
  if (P->Type == 1) {
    float Dx = P->X1 - P->X0;
    float Dy = P->Y1 - P->Y0;
    float L2 = Dx * Dx + Dy * Dy;
    if (L2 < 1e-9f) {
      T = 0.0f;
    } else {
      T = ((X - P->X0) * Dx + (Y - P->Y0) * Dy) / L2;
    }
  } else {
    float Nx;
    float Ny;
    if (P->X1 < 1e-6f || P->Y1 < 1e-6f) {
      return P->StopCol[0];
    }
    Nx = (X - P->X0) / P->X1;
    Ny = (Y - P->Y0) / P->Y1;
    T = GfxSqrt (Nx * Nx + Ny * Ny);
  }
  T = GfxClamp (T, 0.0f, 1.0f);
  if (P->Stops <= 1) {
    return P->StopCol[0];
  }
  if (T <= P->StopPos[0]) {
    return P->StopCol[0];
  }
  for (I = 0; I + 1 < P->Stops; I++) {
    if (T <= P->StopPos[I + 1]) {
      float Span = P->StopPos[I + 1] - P->StopPos[I];
      float F = Span > 1e-6f ? (T - P->StopPos[I]) / Span : 0.0f;
      return LerpColor (P->StopCol[I], P->StopCol[I + 1], F);
    }
  }
  return P->StopCol[P->Stops - 1];
}

static VOID
TransformPaint (
  const GFX_PAINT *In,
  const GFX_XF    *Xf,
  GFX_PAINT       *Out
  )
{
  UINT32 I;
  float  X0, Y0, X1, Y1, Det, Sc;
  *Out = *In;
  if (In->Type == 0) {
    return;
  }
  for (I = 0; I < 4; I++) {
    Out->StopCol[I] = In->StopCol[I];
    Out->StopPos[I] = In->StopPos[I];
  }
  if (In->Type == 1) {
    GfxXfPoint (Xf, In->X0, In->Y0, &X0, &Y0);
    GfxXfPoint (Xf, In->X1, In->Y1, &X1, &Y1);
    Out->X0 = X0; Out->Y0 = Y0; Out->X1 = X1; Out->Y1 = Y1;
  } else {
    GfxXfPoint (Xf, In->X0, In->Y0, &X0, &Y0);
    Det = GfxAbs (Xf->a * Xf->d - Xf->b * Xf->c);
    Sc = GfxSqrt (Det);
    Out->X0 = X0; Out->Y0 = Y0;
    Out->X1 = In->X1 * Sc;
    Out->Y1 = In->Y1 * Sc;
  }
}

/* ------------------------------------------------------------------ */
/* edge building                                                       */
/* ------------------------------------------------------------------ */
static VOID
AddEdge (
  float X0,
  float Y0,
  float X1,
  float Y1,
  INT32 Dir
  )
{
  GFX_EDGE *E;
  float    Dy;
  if (Y0 == Y1) {
    return;
  }
  if (mEdgeCount >= GFX_MAX_EDGES) {
    return;
  }
  E = &mEdges[mEdgeCount++];
  if (Y0 < Y1) {
    E->X0 = X0; E->Y0 = Y0; E->YMin = Y0; E->YMax = Y1; E->Dir = Dir;
    Dy = Y1 - Y0;
    E->DxDy = (X1 - X0) / Dy;
  } else {
    E->X0 = X1; E->Y0 = Y1; E->YMin = Y1; E->YMax = Y0; E->Dir = -Dir;
    Dy = Y0 - Y1;
    E->DxDy = (X0 - X1) / Dy;
  }
}

/* Add polygon edges, normalized to positive signed area so overlapping
   pieces of a compound stroke accumulate (nonzero winding) instead of
   cancelling. P is pixel coordinates (x,y pairs). */
static VOID
AddPolyEdges (
  const float *P,
  UINT32      N
  )
{
  float  Area = 0.0f;
  UINT32 I, J;
  if (N < 3) {
    return;
  }
  for (I = 0; I < N; I++) {
    J = (I + 1 == N) ? 0 : I + 1;
    Area += P[2 * I] * P[2 * J + 1] - P[2 * J] * P[2 * I + 1];
  }
  if (Area >= 0.0f) {
    for (I = 0; I < N; I++) {
      J = (I + 1 == N) ? 0 : I + 1;
      AddEdge (P[2 * I], P[2 * I + 1], P[2 * J], P[2 * J + 1], 1);
    }
  } else {
    for (I = N; I > 0; I--) {
      UINT32 A = I - 1;
      UINT32 B = (A == 0) ? N - 1 : A - 1;
      AddEdge (P[2 * A], P[2 * A + 1], P[2 * B], P[2 * B + 1], 1);
    }
  }
}

static VOID
AddCircleEdges (
  float Cx,
  float Cy,
  float R
  )
{
  float  Tmp[2 * 20];
  UINT32 Sides, I;
  if (R <= 0.0f) {
    return;
  }
  Sides = R < 3.0f ? 8 : (R < 6.0f ? 12 : 16);
  for (I = 0; I < Sides; I++) {
    float A = GFX_TWO_PI * (float)I / (float)Sides;
    Tmp[2 * I] = Cx + R * GfxCos (A);
    Tmp[2 * I + 1] = Cy + R * GfxSin (A);
  }
  AddPolyEdges (Tmp, Sides);
}

static VOID
StrokeAddEdges (
  const float *P,
  UINT32      N,
  BOOLEAN     Closed,
  float       WidthPx
  )
{
  float  R = WidthPx * 0.5f;
  float  Q[8];
  UINT32 Segs, I, A, B;
  float  Dx, Dy, Len, Nx, Ny;

  if (N < 2 || R <= 0.0f) {
    return;
  }
  Segs = Closed ? N : N - 1;
  for (I = 0; I < Segs; I++) {
    A = I;
    B = (I + 1 == N) ? 0 : I + 1;
    Dx = P[2 * B] - P[2 * A];
    Dy = P[2 * B + 1] - P[2 * A + 1];
    Len = GfxSqrt (Dx * Dx + Dy * Dy);
    if (Len < 1e-4f) {
      continue;
    }
    Nx = -Dy / Len * R;
    Ny = Dx / Len * R;
    Q[0] = P[2 * A] + Nx;     Q[1] = P[2 * A + 1] + Ny;
    Q[2] = P[2 * B] + Nx;     Q[3] = P[2 * B + 1] + Ny;
    Q[4] = P[2 * B] - Nx;     Q[5] = P[2 * B + 1] - Ny;
    Q[6] = P[2 * A] - Nx;     Q[7] = P[2 * A + 1] - Ny;
    AddPolyEdges (Q, 4);
  }

  if (!Closed) {
    AddCircleEdges (P[0], P[1], R);
    AddCircleEdges (P[2 * (N - 1)], P[2 * (N - 1) + 1], R);
  }
  /* Round joins only where the turn is sharp enough to leave a visible
     notch; smooth flattened curves skip the join discs entirely. */
  for (I = 0; I < N; I++) {
    UINT32 Prev, Next;
    float  InX, InY, OutX, OutY, InL, OutL, Dot;
    if (!Closed && (I == 0 || I + 1 == N)) {
      continue;
    }
    Prev = (I == 0) ? N - 1 : I - 1;
    Next = (I + 1 == N) ? 0 : I + 1;
    InX = P[2 * I] - P[2 * Prev];
    InY = P[2 * I + 1] - P[2 * Prev + 1];
    OutX = P[2 * Next] - P[2 * I];
    OutY = P[2 * Next + 1] - P[2 * I + 1];
    InL = GfxSqrt (InX * InX + InY * InY);
    OutL = GfxSqrt (OutX * OutX + OutY * OutY);
    if (InL < 1e-4f || OutL < 1e-4f) {
      continue;
    }
    Dot = (InX * OutX + InY * OutY) / (InL * OutL);
    if (Dot < 0.9063f) {
      AddCircleEdges (P[2 * I], P[2 * I + 1], R);
    }
  }
}

/* ------------------------------------------------------------------ */
/* scanline rasterizer                                                 */
/* ------------------------------------------------------------------ */
static VOID
SortEdgesByYMin (
  VOID
  )
{
  UINT32 Gap, I, J;
  GFX_EDGE Tmp;
  Gap = mEdgeCount / 2;
  while (Gap > 0) {
    for (I = Gap; I < mEdgeCount; I++) {
      Tmp = mEdges[I];
      J = I;
      while (J >= Gap && mEdges[J - Gap].YMin > Tmp.YMin) {
        mEdges[J] = mEdges[J - Gap];
        J -= Gap;
      }
      mEdges[J] = Tmp;
    }
    Gap /= 2;
  }
}

static VOID
AddSpan (
  float  Xa,
  float  Xb,
  INT32  W,
  INT32  *RowMin,
  INT32  *RowMax
  )
{
  INT32 Ix0, Ix1, K;
  if (Xb <= 0.0f || Xa >= (float)W || Xb <= Xa) {
    return;
  }
  if (Xa < 0.0f) {
    Xa = 0.0f;
  }
  if (Xb > (float)W) {
    Xb = (float)W;
  }
  Ix0 = (INT32)Xa;
  Ix1 = (INT32)Xb;
  if (Ix1 >= W) {
    Ix1 = W - 1;
    Xb = (float)W;
  }
  if (Ix0 >= W) {
    return;
  }
  if (Ix0 == Ix1) {
    mCov[Ix0] = (UINT16)(mCov[Ix0] + (UINT32)((Xb - Xa) * 256.0f + 0.5f));
  } else {
    mCov[Ix0] = (UINT16)(mCov[Ix0] + (UINT32)(((float)(Ix0 + 1) - Xa) * 256.0f + 0.5f));
    for (K = Ix0 + 1; K < Ix1; K++) {
      mCov[K] = (UINT16)(mCov[K] + 256);
    }
    mCov[Ix1] = (UINT16)(mCov[Ix1] + (UINT32)((Xb - (float)Ix1) * 256.0f + 0.5f));
  }
  if (Ix0 < *RowMin) {
    *RowMin = Ix0;
  }
  if (Ix1 > *RowMax) {
    *RowMax = Ix1;
  }
}

static VOID
RasterEdges (
  GFX_CANVAS      *C,
  const GFX_PAINT *Paint
  )
{
  INT32  YStart, YEnd, Y, Sub, W, H;
  INT32  RowMin, RowMax, X;
  UINT32 AddIdx, NAct, I, J, Cov, Alpha, Src, Sa, A;
  float  YMinAll, YMaxAll, Ys, Xv;
  INT32  Dirv;

  if (mEdgeCount == 0) {
    return;
  }
  YMinAll = mEdges[0].YMin;
  YMaxAll = mEdges[0].YMax;
  for (I = 1; I < mEdgeCount; I++) {
    if (mEdges[I].YMin < YMinAll) {
      YMinAll = mEdges[I].YMin;
    }
    if (mEdges[I].YMax > YMaxAll) {
      YMaxAll = mEdges[I].YMax;
    }
  }
  W = (INT32)C->W;
  H = (INT32)C->H;
  YStart = (INT32)GfxFloor (YMinAll);
  YEnd = (INT32)GfxFloor (YMaxAll) + 1;
  if (YStart < 0) {
    YStart = 0;
  }
  if (YEnd > H) {
    YEnd = H;
  }
  if (YStart >= YEnd) {
    mEdgeCount = 0;
    return;
  }

  SortEdgesByYMin ();
  AddIdx = 0;
  NAct = 0;
  for (Y = YStart; Y < YEnd; Y++) {
    RowMin = W;
    RowMax = -1;
    for (Sub = 0; Sub < GFX_SUBROWS; Sub++) {
      Ys = (float)Y + ((float)Sub + 0.5f) / (float)GFX_SUBROWS;

      /* drop expired active edges */
      J = 0;
      for (I = 0; I < NAct; I++) {
        if (mEdges[mActive[I]].YMax > Ys) {
          mActive[J++] = mActive[I];
        }
      }
      NAct = J;
      /* add newly active edges */
      while (AddIdx < mEdgeCount && mEdges[AddIdx].YMin <= Ys) {
        if (mEdges[AddIdx].YMax > Ys) {
          mActive[NAct++] = (INT32)AddIdx;
        }
        AddIdx++;
      }
      if (NAct < 2) {
        continue;
      }
      for (I = 0; I < NAct; I++) {
        GFX_EDGE *E = &mEdges[mActive[I]];
        Xv = E->X0 + (Ys - E->Y0) * E->DxDy;
        Dirv = E->Dir;
        J = I;
        while (J > 0 && mXs[J - 1] > Xv) {
          mXs[J] = mXs[J - 1];
          mDirs[J] = mDirs[J - 1];
          J--;
        }
        mXs[J] = Xv;
        mDirs[J] = Dirv;
      }
      {
        INT32 Wind = 0;
        for (I = 0; I + 1 < NAct; I++) {
          Wind += mDirs[I];
          if (Wind != 0) {
            AddSpan (mXs[I], mXs[I + 1], W, &RowMin, &RowMax);
          }
        }
      }
    }

    if (RowMax >= RowMin) {
      for (X = RowMin; X <= RowMax; X++) {
        Cov = mCov[X];
        mCov[X] = 0;
        if (Cov == 0) {
          continue;
        }
        Alpha = Cov / GFX_SUBROWS;
        if (Alpha > 255) {
          Alpha = 255;
        }
        if (Paint->Type == 0) {
          Src = Paint->Color;
          Sa = (Src >> 24) & 0xFF;
          if (Sa == 0) {
            continue;
          }
          A = (Sa * Alpha + 127) / 255;
          BlendPixel (C, (UINT32)(Y * W + X), Src, A);
        } else {
          Src = EvalPaint (Paint, (float)X + 0.5f, (float)Y + 0.5f);
          Sa = (Src >> 24) & 0xFF;
          if (Sa == 0) {
            continue;
          }
          A = (Sa * Alpha + 127) / 255;
          BlendPixel (C, (UINT32)(Y * W + X), Src, A);
        }
      }
    }
  }
  mEdgeCount = 0;
}

/* ------------------------------------------------------------------ */
/* canvas primitives                                                   */
/* ------------------------------------------------------------------ */
VOID
GfxClear (
  GFX_CANVAS *C,
  UINT32     Color
  )
{
  UINT32 I, N = C->W * C->H;
  for (I = 0; I < N; I++) {
    C->Pix[I] = Color;
  }
}

VOID
GfxFillRect (
  GFX_CANVAS *C,
  float      X,
  float      Y,
  float      Wd,
  float      Ht,
  UINT32     Color
  )
{
  INT32 X0 = (INT32)GfxFloor (X);
  INT32 Y0 = (INT32)GfxFloor (Y);
  INT32 X1 = (INT32)GfxFloor (X + Wd);
  INT32 Y1 = (INT32)GfxFloor (Y + Ht);
  INT32 I, J;
  UINT32 Sa = (Color >> 24) & 0xFF;
  if (X0 < 0) { X0 = 0; }
  if (Y0 < 0) { Y0 = 0; }
  if (X1 > (INT32)C->W) { X1 = (INT32)C->W; }
  if (Y1 > (INT32)C->H) { Y1 = (INT32)C->H; }
  for (J = Y0; J < Y1; J++) {
    for (I = X0; I < X1; I++) {
      BlendPixel (C, (UINT32)(J * (INT32)C->W + I), Color, Sa);
    }
  }
}

static VOID
FillPolyPixel (
  GFX_CANVAS      *C,
  const float     *P,
  UINT32          N,
  const GFX_PAINT *Paint
  )
{
  mEdgeCount = 0;
  AddPolyEdges (P, N);
  RasterEdges (C, Paint);
}

VOID
GfxFillCircle (
  GFX_CANVAS *C,
  float      Cx,
  float      Cy,
  float      R,
  UINT32     Color
  )
{
  float     Pts[2 * 40];
  UINT32    N = 36, I;
  GFX_PAINT Paint;
  if (R <= 0.0f) {
    return;
  }
  for (I = 0; I < N; I++) {
    float A = GFX_TWO_PI * (float)I / (float)N;
    Pts[2 * I] = Cx + R * GfxCos (A);
    Pts[2 * I + 1] = Cy + R * GfxSin (A);
  }
  Paint.Type = 0;
  Paint.Stops = 0;
  Paint.Color = Color;
  FillPolyPixel (C, Pts, N, &Paint);
}

VOID
GfxFillEllipseRadial (
  GFX_CANVAS      *C,
  float           Cx,
  float           Cy,
  float           Rx,
  float           Ry,
  const GFX_PAINT *Paint
  )
{
  float  Pts[2 * 48];
  UINT32 N = 44, I;
  for (I = 0; I < N; I++) {
    float A = GFX_TWO_PI * (float)I / (float)N;
    Pts[2 * I] = Cx + Rx * GfxCos (A);
    Pts[2 * I + 1] = Cy + Ry * GfxSin (A);
  }
  FillPolyPixel (C, Pts, N, Paint);
}

VOID
GfxFillRoundRect (
  GFX_CANVAS *C,
  float      X,
  float      Y,
  float      Wd,
  float      Ht,
  float      R,
  UINT32     Color
  )
{
  float     Pts[2 * 28];
  UINT32    N = 0, I, Corner;
  float     Cxs[4], Cys[4], A0[4];
  GFX_PAINT Paint;
  if (R > Wd * 0.5f) { R = Wd * 0.5f; }
  if (R > Ht * 0.5f) { R = Ht * 0.5f; }
  Cxs[0] = X + Wd - R; Cys[0] = Y + R;     A0[0] = -90.0f;
  Cxs[1] = X + Wd - R; Cys[1] = Y + Ht - R; A0[1] = 0.0f;
  Cxs[2] = X + R;      Cys[2] = Y + Ht - R; A0[2] = 90.0f;
  Cxs[3] = X + R;      Cys[3] = Y + R;      A0[3] = 180.0f;
  for (Corner = 0; Corner < 4; Corner++) {
    for (I = 0; I < 6; I++) {
      float A = (A0[Corner] + 18.0f * (float)I) * (GFX_PI / 180.0f);
      Pts[2 * N] = Cxs[Corner] + R * GfxCos (A);
      Pts[2 * N + 1] = Cys[Corner] + R * GfxSin (A);
      N++;
    }
  }
  Paint.Type = 0;
  Paint.Stops = 0;
  Paint.Color = Color;
  FillPolyPixel (C, Pts, N, &Paint);
}

VOID
GfxStrokePolyline (
  GFX_CANVAS *C,
  const float *Pts,
  UINT32     Count,
  BOOLEAN    Closed,
  float      Width,
  UINT32     Color
  )
{
  GFX_PAINT Paint;
  Paint.Type = 0;
  Paint.Stops = 0;
  Paint.Color = Color;
  mEdgeCount = 0;
  StrokeAddEdges (Pts, Count, Closed, Width);
  RasterEdges (C, &Paint);
}

VOID
GfxDrawList (
  GFX_CANVAS   *C,
  UINT16       CmdStart,
  UINT16       CmdCount,
  const GFX_XF *Xfs
  )
{
  UINT32 I, K;
  float  Px[2 * 128];
  GFX_PAINT PixPaint;
  for (I = 0; I < CmdCount; I++) {
    const ART_CMD *Cmd = &gArtCmds[CmdStart + I];
    const GFX_XF  *Xf = &Xfs[Cmd->Xf];
    const float   *Src = &gArtPts[Cmd->Pts];
    float         Sc;
    if (Cmd->Count > 128) {
      continue;
    }
    for (K = 0; K < Cmd->Count; K++) {
      GfxXfPoint (Xf, Src[2 * K], Src[2 * K + 1], &Px[2 * K], &Px[2 * K + 1]);
    }
    TransformPaint ((const GFX_PAINT *)&gArtPaints[Cmd->Paint], Xf, &PixPaint);
    if (Cmd->Op == ART_OP_FILL) {
      mEdgeCount = 0;
      AddPolyEdges (Px, Cmd->Count);
      RasterEdges (C, &PixPaint);
    } else {
      Sc = GfxSqrt (GfxAbs (Xf->a * Xf->d - Xf->b * Xf->c));
      mEdgeCount = 0;
      StrokeAddEdges (Px, Cmd->Count, Cmd->Closed ? TRUE : FALSE, Cmd->Width * Sc);
      RasterEdges (C, &PixPaint);
    }
  }
}

/* ------------------------------------------------------------------ */
/* blitting                                                            */
/* ------------------------------------------------------------------ */
VOID
GfxBlitTile (
  GFX_CANVAS       *Dst,
  const GFX_CANVAS *Tile,
  INT32            Dx,
  INT32            Dy
  )
{
  INT32 X0, X1, Y0, Y1, X, Y;
  UINT32 *Drow, *Srow;
  X0 = Dx < 0 ? -Dx : 0;
  Y0 = Dy < 0 ? -Dy : 0;
  X1 = (INT32)Tile->W;
  if (Dx + X1 > (INT32)Dst->W) {
    X1 = (INT32)Dst->W - Dx;
  }
  Y1 = (INT32)Tile->H;
  if (Dy + Y1 > (INT32)Dst->H) {
    Y1 = (INT32)Dst->H - Dy;
  }
  if (X0 >= X1 || Y0 >= Y1) {
    return;
  }
  for (Y = Y0; Y < Y1; Y++) {
    Srow = Tile->Pix + (UINT32)Y * Tile->W;
    Drow = Dst->Pix + (UINT32)(Dy + Y) * Dst->W + (Dx);
    for (X = X0; X < X1; X++) {
      UINT32 S = Srow[X];
      UINT32 A = S >> 24;
      if (A == 0) {
        continue;
      }
      if (A == 255) {
        Drow[X] = 0xFF000000u | (S & 0x00FFFFFFu);
      } else {
        BlendPixel (Dst, (UINT32)((Dy + Y) * (INT32)Dst->W + (Dx + X)), S, A);
      }
    }
  }
}

VOID
GfxBlitOpaque (
  GFX_CANVAS       *Dst,
  const GFX_CANVAS *Src,
  INT32            Dx,
  INT32            Dy
  )
{
  INT32 X0, X1, Y0, Y1, Y;
  UINT32 *Drow, *Srow;
  X0 = Dx < 0 ? -Dx : 0;
  Y0 = Dy < 0 ? -Dy : 0;
  X1 = (INT32)Src->W;
  if (Dx + X1 > (INT32)Dst->W) {
    X1 = (INT32)Dst->W - Dx;
  }
  Y1 = (INT32)Src->H;
  if (Dy + Y1 > (INT32)Dst->H) {
    Y1 = (INT32)Dst->H - Dy;
  }
  if (X0 >= X1 || Y0 >= Y1) {
    return;
  }
  for (Y = Y0; Y < Y1; Y++) {
    Srow = Src->Pix + (UINT32)Y * Src->W + X0;
    Drow = Dst->Pix + (UINT32)(Dy + Y) * Dst->W + (Dx + X0);
    CopyMem (Drow, Srow, (UINTN)(X1 - X0) * sizeof (UINT32));
  }
}

/* ------------------------------------------------------------------ */
/* 8x8 ASCII text                                                      */
/* ------------------------------------------------------------------ */
UINT32
GfxTextWidth (
  const CHAR8 *Str,
  UINT8       Scale
  )
{
  UINT32 N = 0;
  while (Str[N] != '\0') {
    N++;
  }
  return N * 8u * (UINT32)Scale;
}

VOID
GfxDrawText (
  GFX_CANVAS  *C,
  INT32       X,
  INT32       Y,
  const CHAR8 *Str,
  UINT32      Color,
  UINT8       Scale
  )
{
  UINT32 Sa = (Color >> 24) & 0xFF;
  INT32  Cx = X;
  INT32  R, B;
  while (*Str != '\0') {
    UINT8 Ch = (UINT8)*Str++;
    if (Ch < 0x20 || Ch > 0x7E) {
      Ch = '?';
    }
    for (R = 0; R < 8; R++) {
      UINT8 Row = gFont8x8[Ch - 0x20][R]; /* bit 0 is the leftmost pixel */
      for (B = 0; B < 8; B++) {
        if (Row & (1u << B)) {
          INT32 Px = Cx + B * (INT32)Scale;
          INT32 Py = Y + R * (INT32)Scale;
          INT32 Sx, Sy;
          for (Sy = 0; Sy < (INT32)Scale; Sy++) {
            for (Sx = 0; Sx < (INT32)Scale; Sx++) {
              INT32 Tx = Px + Sx;
              INT32 Ty = Py + Sy;
              if (Tx >= 0 && Ty >= 0 && Tx < (INT32)C->W && Ty < (INT32)C->H) {
                BlendPixel (C, (UINT32)(Ty * (INT32)C->W + Tx), Color, Sa);
              }
            }
          }
        }
      }
    }
    Cx += 8 * (INT32)Scale;
  }
}
