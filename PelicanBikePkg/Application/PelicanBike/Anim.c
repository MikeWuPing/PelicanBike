/** @file
  PelicanBike animation state.

  Mirrors the CSS keyframes / IK baked into the reference HTML:
    wheel 1.0 s/rev, pedals 1.5 s/rev, body bob 0.75 s (max 4 units),
    head/wing/scarf inertia at 1.5 s, chain 113.097 units/s, dust 1.05 s.
**/
#include "Anim.h"
#include "Gfx.h"

#define ANIM_PI        3.14159265358979f
#define ANIM_TWO_PI    6.28318530717959f
#define ANIM_DEG       (180.0f / ANIM_PI)
#define ANIM_BB_X      558.0f
#define ANIM_BB_Y      516.0f
#define ANIM_CRANK_R   36.0f
#define ANIM_L1        112.0f
#define ANIM_L2        118.0f
#define ANIM_ANKLE_Y   (-20.0f)
#define ANIM_BOB_A     2.0f
#define ANIM_WHEEL_T   1.0f
#define ANIM_PEDAL_T   1.5f
#define ANIM_CHAIN_V   113.0973355f
#define ANIM_CHAIN_P   16.0f
#define ANIM_DUST_T    1.05f

static VOID
SolveLeg (
  float  HipX,
  float  HipY,
  float  Sign,
  float  Theta,
  float  Bob,
  float  *ThighDeg,
  float  *ShinDeg,
  float  *KneeX,
  float  *KneeY,
  float  *PedalX,
  float  *PedalY
  )
{
  float Hx, Hy, Px, Py, Ax, Ay, Dx, Dy, D, A, H, Ux, Uy, Qx, Qy, Kx, Ky;

  Hx = HipX;
  Hy = HipY + Bob;
  Px = ANIM_BB_X + Sign * ANIM_CRANK_R * GfxCos (Theta);
  Py = ANIM_BB_Y + Sign * ANIM_CRANK_R * GfxSin (Theta);
  Ax = Px;
  Ay = Py + ANIM_ANKLE_Y;

  Dx = Ax - Hx;
  Dy = Ay - Hy;
  D = GfxSqrt (Dx * Dx + Dy * Dy);
  A = (ANIM_L1 * ANIM_L1 - ANIM_L2 * ANIM_L2 + D * D) / (2.0f * D);
  H = GfxSqrt (ANIM_L1 * ANIM_L1 - A * A);
  Ux = Dx / D;
  Uy = Dy / D;
  Qx = Uy;
  Qy = -Ux;
  Kx = Hx + A * Ux + H * Qx;
  Ky = Hy + A * Uy + H * Qy;

  *KneeX = Kx;
  *KneeY = Ky;
  *PedalX = Px;
  *PedalY = Py;
  *ThighDeg = GfxAtan2 (Ky - Hy, Kx - Hx) * ANIM_DEG;
  *ShinDeg = GfxAtan2 (Ay - Ky, Ax - Kx) * ANIM_DEG;
}

VOID
PelicanAnimCompute (
  float        TimeSec,
  PELICAN_ANIM *A
  )
{
  float Th, TwoTh, Ph, Tri;
  UINT32 K;
  static const float Delays[3] = { 0.0f, 0.35f, 0.70f };

  Th = ANIM_TWO_PI * TimeSec / ANIM_PEDAL_T;
  TwoTh = 2.0f * Th;

  A->Theta = Th;
  A->ThetaDeg = GfxFmod (Th * ANIM_DEG, 360.0f);
  A->WheelDeg = GfxFmod (360.0f * TimeSec / ANIM_WHEEL_T, 360.0f);
  A->Bob = -ANIM_BOB_A * (1.0f - GfxCos (TwoTh));

  A->HeadDeg = 2.0f * GfxSin (TwoTh - 0.85f) + 0.5f * GfxSin (Th - 0.3f);
  A->WingNearDeg = 1.5f * GfxSin (TwoTh - 0.65f) + 0.35f * GfxSin (Th - 0.2f);
  A->WingFarDeg = 1.1f * GfxSin (TwoTh - 0.45f) + 0.25f * GfxSin (Th);
  A->ScarfADeg = -4.0f + 8.0f * GfxSin (TwoTh + 0.5f) + 2.0f * GfxSin (Th);
  A->ScarfBDeg = 4.0f + 9.0f * GfxSin (TwoTh + 1.2f) + 2.5f * GfxSin (Th + 0.4f);

  SolveLeg (500.0f, 332.0f, 1.0f, Th, A->Bob,
            &A->ThighNearDeg, &A->ShinNearDeg, &A->KneeNearX, &A->KneeNearY,
            &A->PedalNearX, &A->PedalNearY);
  SolveLeg (518.0f, 329.0f, -1.0f, Th, A->Bob,
            &A->ThighFarDeg, &A->ShinFarDeg, &A->KneeFarX, &A->KneeFarY,
            &A->PedalFarX, &A->PedalFarY);

  A->SunRayDeg = GfxFmod (360.0f * TimeSec / 55.0f, 360.0f);
  Ph = GfxFmod (TimeSec, 4.8f) / 4.8f;
  A->SunPulse = 1.0f + 0.045f * (0.5f - 0.5f * GfxCos (ANIM_TWO_PI * Ph));

  Ph = GfxFmod (TimeSec, 0.75f) / 0.75f;
  Tri = 1.0f - GfxAbs (2.0f * Ph - 1.0f);
  A->ShadowScaleX = 1.0f + 0.035f * Tri;
  A->ShadowAlpha = 0.30f - 0.04f * Tri;

  A->ChainPhase = GfxFmod (ANIM_CHAIN_V * TimeSec, ANIM_CHAIN_P);

  for (K = 0; K < 3; K++) {
    float Local = TimeSec - Delays[K];
    if (Local < 0.0f) {
      A->Dust[K] = -1.0f;
    } else {
      A->Dust[K] = GfxFmod (Local, ANIM_DUST_T) / ANIM_DUST_T;
    }
  }
}
