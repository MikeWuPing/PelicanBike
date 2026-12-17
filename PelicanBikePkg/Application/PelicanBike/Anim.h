/** @file
  PelicanBike animation state (same timings and formulas as the HTML scene).
**/
#ifndef PELICAN_ANIM_H
#define PELICAN_ANIM_H

#include <Uefi.h>

typedef struct {
  float Theta;          /* pedal angle, radians */
  float ThetaDeg;
  float WheelDeg;       /* wheel rotation, degrees (clockwise) */
  float Bob;            /* body vertical offset, scene units (<= 0) */
  float HeadDeg;
  float WingNearDeg;
  float WingFarDeg;
  float ScarfADeg;
  float ScarfBDeg;
  float ThighNearDeg;
  float ShinNearDeg;
  float ThighFarDeg;
  float ShinFarDeg;
  float KneeNearX, KneeNearY;
  float KneeFarX, KneeFarY;
  float PedalNearX, PedalNearY;
  float PedalFarX, PedalFarY;
  float SunRayDeg;
  float SunPulse;
  float ShadowScaleX;
  float ShadowAlpha;
  float ChainPhase;     /* scene units, 0..16 */
  float Dust[3];        /* 0..1 progress, < 0 = not started yet */
} PELICAN_ANIM;

VOID
PelicanAnimCompute (
  float         TimeSec,
  PELICAN_ANIM  *A
  );

#endif
