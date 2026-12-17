/** @file
  PelicanBike - cartoon pelican riding a bicycle, UEFI Shell application.

  A native C port of the HTML/SVG/CSS scene: GOP graphics with double
  buffering, anti-aliased vector rasterizer, pre-rendered parallax tiles and
  per-frame animated rider (IK legs, pedals, wheels, body bob, inertia).

  Controls: ESC/Q quit, SPACE pause, +/- speed, R reset, H toggle help.
  Serial banner: APP_VERSION=<string> (checked by tools/Check-Version.ps1).
**/
#include <Uefi.h>
#include <Library/UefiApplicationEntryPoint.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Library/DebugLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Protocol/GraphicsOutput.h>
#include <Protocol/ShellParameters.h>
#include "Gfx.h"
#include "Anim.h"
#include "Pelican.h"
#include "Version.h"

#define TARGET_FPS      30
#define MAX_PREF_MODES  8

typedef struct {
  UINT32 W;
  UINT32 H;
} MODE_PREF;

static const MODE_PREF gPrefModes[MAX_PREF_MODES] = {
  { 1280, 720 }, { 1024, 600 }, { 960, 640 }, { 800, 480 },
  { 1024, 768 }, { 800, 600 },  { 640, 480 }, { 1280, 800 }
};

typedef struct {
  EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop;
  UINT32       OrigMode;
  UINT32       Mode;
  UINT32       GopW;
  UINT32       GopH;
  UINT32       SceneW;
  UINT32       SceneH;
  UINT32       SceneX;
  UINT32       SceneY;
  UINT32       PixelFormat;
  UINT32       MaskShift[3];   /* R, G, B */
  UINT32       Mask[3];
  UINT32       *PresentBuf;
  PELICAN_CTX  Scene;
  BOOLEAN      HasScene;
  BOOLEAN      Paused;
  BOOLEAN      ShowHelp;
  float        Speed;
  double       AnimTime;
  UINT64       TscPerSec;
  UINT64       LastTsc;
  UINT32       FrameCount;
  UINT32       FpsFrames;
  double       FpsAccum;
} APP_STATE;

static UINT32
PackColor (
  const APP_STATE *App,
  UINT32          Rgb
  )
{
  UINT32 R = (Rgb >> 16) & 0xFF;
  UINT32 G = (Rgb >> 8) & 0xFF;
  UINT32 B = Rgb & 0xFF;
  switch (App->PixelFormat) {
    case PixelRedGreenBlueReserved8BitPerColor:
      return (R << 24) | (G << 16) | (B << 8);
    case PixelBlueGreenRedReserved8BitPerColor:
      return (R << 16) | (G << 8) | B;
    case PixelBitMask:
      return ((R << App->MaskShift[0]) & App->Mask[0]) |
             ((G << App->MaskShift[1]) & App->Mask[1]) |
             ((B << App->MaskShift[2]) & App->Mask[2]);
    default:
      return 0;
  }
}

static UINT32
MaskShiftOf (
  UINT32 Mask
  )
{
  UINT32 S = 0;
  while (Mask != 0 && (Mask & 1) == 0) {
    Mask >>= 1;
    S++;
  }
  return S;
}

static UINT64
CalibrateTsc (
  VOID
  )
{
  UINT64 T0, T1, D;
  T0 = AsmReadTsc ();
  gBS->Stall (100000); /* 100 ms */
  T1 = AsmReadTsc ();
  D = T1 - T0;
  if (D < 10000) {
    return 1000000000ULL; /* fallback: 1 GHz */
  }
  return D * 10ULL;
}

static BOOLEAN
ParseModeArg (
  IN     EFI_SHELL_PARAMETERS_PROTOCOL *Shell,
  OUT    UINT32                        *WantedW,
  OUT    UINT32                        *WantedH
  )
{
  UINTN  I;
  UINT32 W = 0, H = 0;
  if (Shell == NULL || Shell->Argc < 3) {
    return FALSE;
  }
  for (I = 1; I + 1 < (UINTN)Shell->Argc; I++) {
    if (StrCmp (Shell->Argv[I], L"-m") == 0) {
      CHAR16 *S = Shell->Argv[I + 1];
      UINTN  J = 0;
      while (S[J] >= L'0' && S[J] <= L'9') {
        W = W * 10 + (UINT32)(S[J] - L'0');
        J++;
      }
      if (S[J] == L'x' || S[J] == L'X') {
        J++;
        while (S[J] >= L'0' && S[J] <= L'9') {
          H = H * 10 + (UINT32)(S[J] - L'0');
          J++;
        }
      }
      if (W >= 640 && H >= 360) {
        *WantedW = W;
        *WantedH = H;
        return TRUE;
      }
    }
  }
  return FALSE;
}

static BOOLEAN
SelectMode (
  APP_STATE *App,
  BOOLEAN   ForceMode,
  UINT32    ForceW,
  UINT32    ForceH
  )
{
  EFI_STATUS Status;
  UINT32     M, MaxMode, Best = 0xFFFFFFFFu;
  UINT32     I;
  BOOLEAN    Found = FALSE;

  MaxMode = App->Gop->Mode->MaxMode;
  for (M = 0; M < MaxMode && M < 64; M++) {
    UINTN Size = 0;
    EFI_GRAPHICS_OUTPUT_MODE_INFORMATION *Info = NULL;
    if (EFI_ERROR (App->Gop->QueryMode (App->Gop, M, &Size, &Info)) || Info == NULL) {
      continue;
    }
    DEBUG ((DEBUG_INFO, "[Pelican] mode %02u: %ux%u fmt=%u\n",
            M, Info->HorizontalResolution, Info->VerticalResolution, Info->PixelFormat));
  }

  if (ForceMode) {
    for (M = 0; M < MaxMode && M < 64; M++) {
      UINTN Size = 0;
      EFI_GRAPHICS_OUTPUT_MODE_INFORMATION *Info = NULL;
      if (EFI_ERROR (App->Gop->QueryMode (App->Gop, M, &Size, &Info)) || Info == NULL) {
        continue;
      }
      if (Info->HorizontalResolution == ForceW && Info->VerticalResolution == ForceH) {
        Best = M;
        Found = TRUE;
        break;
      }
    }
  } else {
    for (I = 0; I < MAX_PREF_MODES && !Found; I++) {
      for (M = 0; M < MaxMode && M < 64; M++) {
        UINTN Size = 0;
        EFI_GRAPHICS_OUTPUT_MODE_INFORMATION *Info = NULL;
        if (EFI_ERROR (App->Gop->QueryMode (App->Gop, M, &Size, &Info)) || Info == NULL) {
          continue;
        }
        if (Info->HorizontalResolution == gPrefModes[I].W && Info->VerticalResolution == gPrefModes[I].H) {
          Best = M;
          Found = TRUE;
          break;
        }
      }
    }
  }

  if (!Found) {
    DEBUG ((DEBUG_WARN, "[Pelican] requested mode not found, keeping current mode %u\n", App->Gop->Mode->Mode));
    Best = App->Gop->Mode->Mode;
  }
  if (Best != App->Gop->Mode->Mode) {
    Status = App->Gop->SetMode (App->Gop, Best);
    if (EFI_ERROR (Status)) {
      DEBUG ((DEBUG_ERROR, "[Pelican] ERROR: SetMode(%u) failed: %r\n", Best, Status));
      return FALSE;
    }
  }
  App->Mode = App->Gop->Mode->Mode;
  return TRUE;
}

static BOOLEAN
SetupPresent (
  APP_STATE *App
  )
{
  UINTN Bytes;
  UINT32 Bar;
  UINT32 *P;
  UINTN I, Total;

  App->GopW = App->Gop->Mode->Info->HorizontalResolution;
  App->GopH = App->Gop->Mode->Info->VerticalResolution;
  App->PixelFormat = App->Gop->Mode->Info->PixelFormat;
  App->Mask[0] = App->Gop->Mode->Info->PixelInformation.RedMask;
  App->Mask[1] = App->Gop->Mode->Info->PixelInformation.GreenMask;
  App->Mask[2] = App->Gop->Mode->Info->PixelInformation.BlueMask;
  App->MaskShift[0] = MaskShiftOf (App->Mask[0]);
  App->MaskShift[1] = MaskShiftOf (App->Mask[1]);
  App->MaskShift[2] = MaskShiftOf (App->Mask[2]);

  if (App->PixelFormat == PixelBltOnly) {
    DEBUG ((DEBUG_ERROR, "[Pelican] ERROR: GOP is PixelBltOnly (no framebuffer)\n"));
    return FALSE;
  }
  if (App->GopW > GFX_MAX_W || App->GopH > GFX_MAX_H) {
    DEBUG ((DEBUG_ERROR, "[Pelican] ERROR: GOP %ux%u exceeds renderer limit %ux%u\n",
            App->GopW, App->GopH, GFX_MAX_W, GFX_MAX_H));
    return FALSE;
  }

  /* largest 16:9 scene rectangle inside the GOP mode */
  if (App->GopW * 9u <= App->GopH * 16u) {
    App->SceneW = App->GopW & ~1u;
    App->SceneH = (UINT32)(((UINT64)App->SceneW * 9ULL) / 16ULL);
  } else {
    App->SceneH = App->GopH & ~1u;
    App->SceneW = (UINT32)(((UINT64)App->SceneH * 16ULL) / 9ULL) & ~1u;
  }
  App->SceneX = (App->GopW - App->SceneW) / 2;
  App->SceneY = (App->GopH - App->SceneH) / 2;

  Bytes = (UINTN)App->GopW * (UINTN)App->GopH * sizeof (UINT32);
  App->PresentBuf = AllocateZeroPool (Bytes);
  if (App->PresentBuf == NULL) {
    return FALSE;
  }
  /* fill the letterbox bars once; scene rows are overwritten every frame */
  Bar = PackColor (App, 0x00102033u);
  Total = (UINTN)App->GopW * (UINTN)App->GopH;
  for (P = App->PresentBuf, I = 0; I < Total; I++) {
    P[I] = Bar;
  }
  return TRUE;
}

static VOID
PresentFrame (
  APP_STATE *App
  )
{
  EFI_STATUS Status;
  UINT32     Y, X;
  UINT32     *SrcRow;
  UINT32     *DstRow;

  if (App->PixelFormat == PixelBlueGreenRedReserved8BitPerColor) {
    /* canonical 0x00RRGGBB == little-endian [B][G][R][X] on disk */
    for (Y = 0; Y < App->SceneH; Y++) {
      SrcRow = App->Scene.FrameBuf + (UINTN)Y * App->SceneW;
      DstRow = App->PresentBuf + (UINTN)(App->SceneY + Y) * App->GopW + App->SceneX;
      CopyMem (DstRow, SrcRow, (UINTN)App->SceneW * sizeof (UINT32));
    }
  } else if (App->PixelFormat == PixelRedGreenBlueReserved8BitPerColor) {
    for (Y = 0; Y < App->SceneH; Y++) {
      SrcRow = App->Scene.FrameBuf + (UINTN)Y * App->SceneW;
      DstRow = App->PresentBuf + (UINTN)(App->SceneY + Y) * App->GopW + App->SceneX;
      for (X = 0; X < App->SceneW; X++) {
        DstRow[X] = (SrcRow[X] & 0x00FFFFFFu) << 8;
      }
    }
  } else {
    for (Y = 0; Y < App->SceneH; Y++) {
      SrcRow = App->Scene.FrameBuf + (UINTN)Y * App->SceneW;
      DstRow = App->PresentBuf + (UINTN)(App->SceneY + Y) * App->GopW + App->SceneX;
      for (X = 0; X < App->SceneW; X++) {
        DstRow[X] = PackColor (App, SrcRow[X]);
      }
    }
  }

  Status = App->Gop->Blt (
                         App->Gop,
                         (EFI_GRAPHICS_OUTPUT_BLT_PIXEL *)App->PresentBuf,
                         EfiBltBufferToVideo,
                         0, 0, 0, 0,
                         App->GopW, App->GopH,
                         (UINTN)App->GopW * sizeof (EFI_GRAPHICS_OUTPUT_BLT_PIXEL)
                         );
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "[Pelican] ERROR: Blt failed: %r\n", Status));
  }
}

static BOOLEAN
HandleKeys (
  APP_STATE *App
  )
{
  EFI_INPUT_KEY Key;
  BOOLEAN       Quit = FALSE;

  if (gST->ConIn == NULL) {
    return FALSE;
  }
  while (gST->ConIn->ReadKeyStroke (gST->ConIn, &Key) == EFI_SUCCESS) {
    if (Key.ScanCode == 0x17 || Key.UnicodeChar == 0x1B ||
        Key.UnicodeChar == L'q' || Key.UnicodeChar == L'Q') {
      DEBUG ((DEBUG_INFO, "[Pelican] key quit scan=0x%x uni=0x%x\n", Key.ScanCode, Key.UnicodeChar));
      Quit = TRUE;
    } else if (Key.UnicodeChar == L' ') {
      App->Paused = !App->Paused;
      DEBUG ((DEBUG_INFO, "[Pelican] key space paused=%u\n", App->Paused ? 1u : 0u));
    } else if (Key.UnicodeChar == L'+' || Key.UnicodeChar == L'=') {
      App->Speed += 0.25f;
      if (App->Speed > 2.0f) { App->Speed = 2.0f; }
      DEBUG ((DEBUG_INFO, "[Pelican] key plus speed=%u\n", (UINT32)(App->Speed * 100.0f + 0.5f)));
    } else if (Key.UnicodeChar == L'-' || Key.UnicodeChar == L'_') {
      App->Speed -= 0.25f;
      if (App->Speed < 0.25f) { App->Speed = 0.25f; }
      DEBUG ((DEBUG_INFO, "[Pelican] key minus speed=%u\n", (UINT32)(App->Speed * 100.0f + 0.5f)));
    } else if (Key.UnicodeChar == L'r' || Key.UnicodeChar == L'R') {
      App->AnimTime = 0.0;
      App->Speed = 1.0f;
      App->Paused = FALSE;
      DEBUG ((DEBUG_INFO, "[Pelican] key reset anim=0 speed=100\n"));
    } else if (Key.UnicodeChar == L'h' || Key.UnicodeChar == L'H') {
      App->ShowHelp = !App->ShowHelp;
      DEBUG ((DEBUG_INFO, "[Pelican] key help show=%u\n", App->ShowHelp ? 1u : 0u));
    } else {
      DEBUG ((DEBUG_INFO, "[Pelican] key ignored scan=0x%x uni=0x%x\n", Key.ScanCode, Key.UnicodeChar));
    }
  }
  return Quit;
}

static VOID
RestoreGop (
  APP_STATE *App
  )
{
  if (App->Gop != NULL && App->Mode != App->OrigMode) {
    App->Gop->SetMode (App->Gop, App->OrigMode);
    DEBUG ((DEBUG_INFO, "[Pelican] GOP mode restored to %u\n", App->OrigMode));
  }
}

EFI_STATUS
EFIAPI
UefiMain (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  APP_STATE       App;
  EFI_STATUS      Status;
  EFI_SHELL_PARAMETERS_PROTOCOL *Shell = NULL;
  BOOLEAN         ForceMode = FALSE;
  UINT32          ForceW = 0, ForceH = 0;
  UINT64          FrameStart, FrameEnd, StallUs;
  double          Dt, FrameSec;
  BOOLEAN         Quit = FALSE;
  CHAR8           VerText[96];

  DEBUG ((DEBUG_INFO, "APP_VERSION=%a\n", APP_VERSION_ASCII));
  DEBUG ((DEBUG_INFO, "[Pelican] PelicanBike UEFI App build %s\n", APP_BUILD_TIMESTAMP));

  ZeroMem (&App, sizeof (App));
  App.Speed = 1.0f;
  App.ShowHelp = TRUE;
  App.OrigMode = 0xFFFFFFFFu;

  Status = gBS->LocateProtocol (&gEfiGraphicsOutputProtocolGuid, NULL, (VOID **)&App.Gop);
  if (EFI_ERROR (Status) || App.Gop == NULL || App.Gop->Mode == NULL || App.Gop->Mode->Info == NULL) {
    DEBUG ((DEBUG_ERROR, "[Pelican] ERROR: GOP not available: %r\n", Status));
    return EFI_DEVICE_ERROR;
  }
  App.OrigMode = App.Gop->Mode->Mode;
  DEBUG ((DEBUG_INFO, "[Pelican] GOP current: %ux%u stride=%u fmt=%u mode=%u max=%u\n",
          App.Gop->Mode->Info->HorizontalResolution, App.Gop->Mode->Info->VerticalResolution,
          App.Gop->Mode->Info->PixelsPerScanLine, App.Gop->Mode->Info->PixelFormat,
          App.Gop->Mode->Mode, App.Gop->Mode->MaxMode));

  Status = gBS->OpenProtocol (
                  ImageHandle,
                  &gEfiShellParametersProtocolGuid,
                  (VOID **)&Shell,
                  ImageHandle,
                  NULL,
                  EFI_OPEN_PROTOCOL_GET_PROTOCOL
                  );
  if (!EFI_ERROR (Status) && Shell != NULL) {
    ForceMode = ParseModeArg (Shell, &ForceW, &ForceH);
    if (ForceMode) {
      DEBUG ((DEBUG_INFO, "[Pelican] requested mode %ux%u\n", ForceW, ForceH));
    }
  }

  if (!SelectMode (&App, ForceMode, ForceW, ForceH)) {
    RestoreGop (&App);
    return EFI_DEVICE_ERROR;
  }
  DEBUG ((DEBUG_INFO, "[Pelican] GOP active: %ux%u stride=%u fmt=%u mode=%u\n",
          App.Gop->Mode->Info->HorizontalResolution, App.Gop->Mode->Info->VerticalResolution,
          App.Gop->Mode->Info->PixelsPerScanLine, App.Gop->Mode->Info->PixelFormat,
          App.Gop->Mode->Mode));

  if (!SetupPresent (&App)) {
    RestoreGop (&App);
    return EFI_DEVICE_ERROR;
  }
  if (!PelicanInit (&App.Scene, App.SceneW, App.SceneH)) {
    DEBUG ((DEBUG_ERROR, "[Pelican] ERROR: PelicanInit failed (OOM)\n"));
    if (App.PresentBuf != NULL) { FreePool (App.PresentBuf); }
    RestoreGop (&App);
    return EFI_OUT_OF_RESOURCES;
  }
  App.HasScene = TRUE;
  DEBUG ((DEBUG_INFO, "[Pelican] scene=%ux%u at (%u,%u) scale=%u/1000\n",
          App.SceneW, App.SceneH, App.SceneX, App.SceneY,
          (UINT32)((float)App.SceneW / 1200.0f * 1000.0f + 0.5f)));

  App.TscPerSec = CalibrateTsc ();
  DEBUG ((DEBUG_INFO, "[Pelican] TSC per second=%lu\n", App.TscPerSec));

  /* HUD version text: exact APP_VERSION string appears on screen */
  {
    UINTN I = 0;
    const CHAR8 *V = APP_VERSION_ASCII;
    while (V[I] != '\0' && I + 1 < sizeof (VerText)) {
      VerText[I] = V[I];
      I++;
    }
    VerText[I] = '\0';
  }
  DEBUG ((DEBUG_INFO, "[Pelican] PELICANREADY version=%a scene=%ux%u gop=%ux%u\n",
          APP_VERSION_ASCII, App.SceneW, App.SceneH, App.GopW, App.GopH));

  App.LastTsc = AsmReadTsc ();
  FrameStart = App.LastTsc;
  App.FrameCount = 0;

  while (!Quit) {
    FrameStart = AsmReadTsc ();

    Quit = HandleKeys (&App);
    if (Quit) {
      break;
    }

    /* dt from invariant TSC (clamped so stalls never jump the animation) */
    Dt = (double)(FrameStart - App.LastTsc) / (double)App.TscPerSec;
    App.LastTsc = FrameStart;
    if (Dt < 0.0) { Dt = 0.0; }
    if (Dt > 0.25) { Dt = 0.25; }
    if (!App.Paused) {
      App.AnimTime += Dt * (double)App.Speed;
    }

    PelicanRender (&App.Scene, (float)App.AnimTime, VerText, App.ShowHelp, App.Paused, App.Speed);
    PresentFrame (&App);
    App.FrameCount++;
    App.FpsFrames++;
    App.FpsAccum += Dt;

    if (App.FpsAccum >= 1.0) {
      DEBUG ((DEBUG_INFO, "[Pelican] stats frames=%u fps=%u anim_ms=%u speed=%u paused=%u\n",
              App.FrameCount, App.FpsFrames, (UINT32)(App.AnimTime * 1000.0), (UINT32)(App.Speed * 100.0f + 0.5f), App.Paused ? 1u : 0u));
      App.FpsFrames = 0;
      App.FpsAccum = 0.0;
    }

    /* cap at TARGET_FPS */
    FrameEnd = AsmReadTsc ();
    FrameSec = (double)(FrameEnd - FrameStart) / (double)App.TscPerSec;
    if (FrameSec < 1.0 / (double)TARGET_FPS) {
      StallUs = (UINT64)((1.0 / (double)TARGET_FPS - FrameSec) * 1000000.0);
      if (StallUs > 1000) {
        gBS->Stall ((UINTN)StallUs);
      }
    }
  }

  DEBUG ((DEBUG_INFO, "[Pelican] PELICAN_EXIT frames=%u anim_ms=%u\n",
          App.FrameCount, (UINT32)(App.AnimTime * 1000.0)));
  PelicanFree (&App.Scene);
  if (App.PresentBuf != NULL) {
    FreePool (App.PresentBuf);
  }
  RestoreGop (&App);
  return EFI_SUCCESS;
}
