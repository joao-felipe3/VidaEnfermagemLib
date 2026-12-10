#include "TourniquetStation.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/SkinnedMeshComponent.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "PatientProcedureComponent.h"
#include "Sound/SoundBase.h"
#include "VidaCrashTrail.h"

namespace {
enum class ETourniquetHandSide : uint8 { None, Left, Right };

ETourniquetHandSide CheckCompSide(const USceneComponent *Comp) {
  if (!Comp) {
    return ETourniquetHandSide::None;
  }
  if (Comp->ComponentHasTag(TEXT("LeftHand"))) {
    return ETourniquetHandSide::Left;
  }
  if (Comp->ComponentHasTag(TEXT("RightHand"))) {
    return ETourniquetHandSide::Right;
  }
  const FString NameLower = Comp->GetName().ToLower();
  const bool bLooksLikeHand = NameLower.Contains(TEXT("hand")) ||
                              NameLower.Contains(TEXT("poke")) ||
                              NameLower.Contains(TEXT("finger")) ||
                              NameLower.Contains(TEXT("motioncontroller"));
  if (!bLooksLikeHand) {
    return ETourniquetHandSide::None;
  }
  if (NameLower.Contains(TEXT("left")) || NameLower.EndsWith(TEXT("_l")) ||
      NameLower.Contains(TEXT("_l_"))) {
    return ETourniquetHandSide::Left;
  }
  if (NameLower.Contains(TEXT("right")) || NameLower.EndsWith(TEXT("_r")) ||
      NameLower.Contains(TEXT("_r_"))) {
    return ETourniquetHandSide::Right;
  }
  return ETourniquetHandSide::None;
}

ETourniquetHandSide GetCompHandSide(const USceneComponent *Comp) {
  if (!Comp) {
    return ETourniquetHandSide::None;
  }
  if (const ETourniquetHandSide Direct = CheckCompSide(Comp);
      Direct != ETourniquetHandSide::None) {
    return Direct;
  }
  return CheckCompSide(Comp->GetAttachParent());
}
} // namespace

ATourniquetStation::ATourniquetStation() {
  PrimaryActorTick.bCanEverTick = true;

  USceneComponent *Root =
      CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
  RootComponent = Root;

  InteractionTrigger =
      CreateDefaultSubobject<USphereComponent>(TEXT("InteractionTrigger"));
  InteractionTrigger->SetupAttachment(Root);
  InteractionTrigger->SetSphereRadius(20.0f);
  InteractionTrigger->SetCollisionProfileName(TEXT("OverlapAll"));
  InteractionTrigger->SetGenerateOverlapEvents(true);

  HeldTourniquetPivot =
      CreateDefaultSubobject<USceneComponent>(TEXT("HeldTourniquetPivot"));
  HeldTourniquetPivot->SetupAttachment(Root);

  HeldTourniquetMesh =
      CreateDefaultSubobject<UStaticMeshComponent>(TEXT("HeldTourniquetMesh"));
  HeldTourniquetMesh->SetupAttachment(HeldTourniquetPivot);
  HeldTourniquetMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
  HeldTourniquetMesh->SetCastShadow(true);

  PromptText =
      CreateDefaultSubobject<UTextRenderComponent>(TEXT("PromptText"));
  PromptText->SetupAttachment(Root);
  PromptText->SetHorizontalAlignment(EHTA_Center);
  PromptText->SetVerticalAlignment(EVRTA_TextCenter);
  PromptText->SetWorldSize(2.8f);
  PromptText->SetTextRenderColor(FColor(120, 230, 255));

  TimerText = CreateDefaultSubobject<UTextRenderComponent>(TEXT("TimerText"));
  TimerText->SetupAttachment(Root);
  TimerText->SetHorizontalAlignment(EHTA_Center);
  TimerText->SetVerticalAlignment(EVRTA_TextCenter);
  TimerText->SetWorldSize(2.8f);
  TimerText->SetTextRenderColor(FColor(90, 255, 160));
}

void ATourniquetStation::BeginPlay() {
  Super::BeginPlay();

  if (UStaticMesh *OpenMesh = LoadObject<UStaticMesh>(
          nullptr, TEXT("/Game/RefAssets/VIDAEnfermagem/Pickables/TourniquetBuckle/"
                        "S_TourniquetBuckle_Open.S_TourniquetBuckle_Open"))) {
    HeldTourniquetMesh->SetStaticMesh(OpenMesh);
    ConfigureBuckleMeshMaterials(HeldTourniquetMesh);

    const FBox Box = OpenMesh->GetBoundingBox();
    const FVector Size = Box.GetSize();
    const float MaxDim = FMath::Max3(Size.X, Size.Y, Size.Z);
    const float UniScale =
        (MaxDim > KINDA_SMALL_NUMBER) ? (14.0f / MaxDim) : 1.0f;
    HeldBaseScale = FVector(UniScale);
    HeldCenterOffset = -Box.GetCenter() * UniScale;

    HeldTourniquetMesh->SetRelativeScale3D(HeldBaseScale);
    HeldTourniquetMesh->SetRelativeLocation(HeldCenterOffset);
  }

  SnapSound = LoadObject<USoundBase>(
      nullptr, TEXT("/Game/StarterContent/Audio/Light01.Light01"));
  EnsureVisualHelpers();
  HideAllGuides();

  if (CurrentPhase == ETourniquetStepPhase::Idle) {
    SetActorHiddenInGame(true);
    SetActorEnableCollision(false);
    if (PromptText) {
      PromptText->SetVisibility(false);
    }
    if (TimerText) {
      TimerText->SetVisibility(false);
    }
  }
}

void ATourniquetStation::EndPlay(const EEndPlayReason::Type EndPlayReason) {
  HideAllGuides();
  Super::EndPlay(EndPlayReason);
}

ATourniquetStation *
ATourniquetStation::GetOrSpawnStation(const UObject *WorldContextObject) {
  if (!WorldContextObject) {
    return nullptr;
  }
  UWorld *World = GEngine->GetWorldFromContextObject(
      WorldContextObject, EGetWorldErrorMode::ReturnNull);
  if (!World) {
    return nullptr;
  }
  if (AActor *Existing =
          UGameplayStatics::GetActorOfClass(World, StaticClass())) {
    return Cast<ATourniquetStation>(Existing);
  }

  FActorSpawnParameters Params;
  Params.SpawnCollisionHandlingOverride =
      ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
  return World->SpawnActor<ATourniquetStation>(
      StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, Params);
}

void ATourniquetStation::ConfigureBuckleMeshMaterials(
    UStaticMeshComponent *MeshComp) const {
  if (!MeshComp) {
    return;
  }
  UMaterialInterface *BlueMat = LoadObject<UMaterialInterface>(
      nullptr, TEXT("/Game/RefAssets/VIDAEnfermagem/MaterialLibrary/"
                    "SimpleColors/M_Blue.M_Blue"));
  UMaterialInterface *GrayMat = LoadObject<UMaterialInterface>(
      nullptr, TEXT("/Game/RefAssets/VIDAEnfermagem/MaterialLibrary/"
                    "SimpleColors/M_LightGray.M_LightGray"));
  const TArray<FName> SlotNames = MeshComp->GetMaterialSlotNames();
  for (int32 i = 0; i < SlotNames.Num(); ++i) {
    const FString SlotStr = SlotNames[i].ToString().ToLower();
    const bool bIsGraySlot = SlotStr.Contains(TEXT("gray")) ||
                             SlotStr.Contains(TEXT("003")) ||
                             (SlotNames.Num() >= 2 && i == 1);
    if (bIsGraySlot && GrayMat) {
      MeshComp->SetMaterial(i, GrayMat);
    } else if (BlueMat) {
      MeshComp->SetMaterial(i, BlueMat);
    }
  }
}

void ATourniquetStation::EnsureVisualHelpers() {
  if (GuideRingMeshes.Num() > 0) {
    return;
  }

  UStaticMesh *CubeMesh = LoadObject<UStaticMesh>(
      nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
  UStaticMesh *SphereMesh = LoadObject<UStaticMesh>(
      nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
  UStaticMesh *ConeMesh = LoadObject<UStaticMesh>(
      nullptr, TEXT("/Engine/BasicShapes/Cone.Cone"));
  UMaterialInterface *ShapeMat = LoadObject<UMaterialInterface>(
      nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
  UMaterialInterface *BlueMat = LoadObject<UMaterialInterface>(
      nullptr, TEXT("/Game/RefAssets/VIDAEnfermagem/MaterialLibrary/"
                    "SimpleColors/M_Blue.M_Blue"));

  if (ShapeMat) {
    GuideRingMat = UMaterialInstanceDynamic::Create(ShapeMat, this);
    if (GuideRingMat) {
      GuideRingMat->SetVectorParameterValue(
          TEXT("Color"), FLinearColor(0.20f, 0.85f, 1.0f, 1.0f));
    }
    GuideDotMat = UMaterialInstanceDynamic::Create(ShapeMat, this);
    if (GuideDotMat) {
      GuideDotMat->SetVectorParameterValue(
          TEXT("Color"), FLinearColor(0.25f, 0.90f, 1.0f, 1.0f));
    }
    PullArrowMat = UMaterialInstanceDynamic::Create(ShapeMat, this);
    if (PullArrowMat) {
      PullArrowMat->SetVectorParameterValue(
          TEXT("Color"), FLinearColor(0.18f, 0.95f, 0.55f, 1.0f));
    }
  }

  for (int32 i = 0; i < NumWrapSegments; ++i) {
    const FName RingName(*FString::Printf(TEXT("GuideRing_%02d"), i));
    UStaticMeshComponent *RingSeg = NewObject<UStaticMeshComponent>(this, RingName);
    if (RingSeg) {
      RingSeg->SetupAttachment(RootComponent);
      RingSeg->SetCollisionEnabled(ECollisionEnabled::NoCollision);
      RingSeg->SetCastShadow(false);
      if (CubeMesh) {
        RingSeg->SetStaticMesh(CubeMesh);
      }
      if (GuideRingMat) {
        RingSeg->SetMaterial(0, GuideRingMat);
      }
      RingSeg->RegisterComponent();
      RingSeg->SetVisibility(false);
      GuideRingMeshes.Add(RingSeg);
    }

    const FName WrapName(*FString::Printf(TEXT("WrapArc_%02d"), i));
    UStaticMeshComponent *WrapSeg = NewObject<UStaticMeshComponent>(this, WrapName);
    if (WrapSeg) {
      WrapSeg->SetupAttachment(RootComponent);
      WrapSeg->SetCollisionEnabled(ECollisionEnabled::NoCollision);
      WrapSeg->SetCastShadow(false);
      if (CubeMesh) {
        WrapSeg->SetStaticMesh(CubeMesh);
      }
      if (BlueMat) {
        WrapSeg->SetMaterial(0, BlueMat);
      } else if (GuideRingMat) {
        WrapSeg->SetMaterial(0, GuideRingMat);
      }
      WrapSeg->RegisterComponent();
      WrapSeg->SetVisibility(false);
      WrapArcMeshes.Add(WrapSeg);
    }
  }

  GuideDotMesh = NewObject<UStaticMeshComponent>(this, TEXT("GuideDot"));
  if (GuideDotMesh) {
    GuideDotMesh->SetupAttachment(RootComponent);
    GuideDotMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    GuideDotMesh->SetCastShadow(false);
    if (SphereMesh) {
      GuideDotMesh->SetStaticMesh(SphereMesh);
    }
    if (GuideDotMat) {
      GuideDotMesh->SetMaterial(0, GuideDotMat);
    }
    GuideDotMesh->RegisterComponent();
    GuideDotMesh->SetVisibility(false);
  }

  PullArrowShaftMesh =
      NewObject<UStaticMeshComponent>(this, TEXT("PullArrowShaft"));
  if (PullArrowShaftMesh) {
    PullArrowShaftMesh->SetupAttachment(RootComponent);
    PullArrowShaftMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    PullArrowShaftMesh->SetCastShadow(false);
    if (CubeMesh) {
      PullArrowShaftMesh->SetStaticMesh(CubeMesh);
    }
    if (PullArrowMat) {
      PullArrowShaftMesh->SetMaterial(0, PullArrowMat);
    }
    PullArrowShaftMesh->RegisterComponent();
    PullArrowShaftMesh->SetVisibility(false);
  }

  PullArrowHeadMesh =
      NewObject<UStaticMeshComponent>(this, TEXT("PullArrowHead"));
  if (PullArrowHeadMesh) {
    PullArrowHeadMesh->SetupAttachment(RootComponent);
    PullArrowHeadMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    PullArrowHeadMesh->SetCastShadow(false);
    if (ConeMesh) {
      PullArrowHeadMesh->SetStaticMesh(ConeMesh);
    }
    if (PullArrowMat) {
      PullArrowHeadMesh->SetMaterial(0, PullArrowMat);
    }
    PullArrowHeadMesh->RegisterComponent();
    PullArrowHeadMesh->SetVisibility(false);
  }
}

void ATourniquetStation::HideAllGuides() {
  for (UStaticMeshComponent *Seg : GuideRingMeshes) {
    if (Seg) {
      Seg->SetVisibility(false);
    }
  }
  for (UStaticMeshComponent *Seg : WrapArcMeshes) {
    if (Seg) {
      Seg->SetVisibility(false);
    }
  }
  if (GuideDotMesh) {
    GuideDotMesh->SetVisibility(false);
  }
  if (PullArrowShaftMesh) {
    PullArrowShaftMesh->SetVisibility(false);
  }
  if (PullArrowHeadMesh) {
    PullArrowHeadMesh->SetVisibility(false);
  }
}

void ATourniquetStation::PlayShortSnapSound(const FVector &WorldLoc,
                                              float Volume, float Pitch) const {
  if (SnapSound && !SnapSound->IsLooping()) {
    UGameplayStatics::PlaySoundAtLocation(this, SnapSound, WorldLoc, Volume,
                                          Pitch);
  }
}

void ATourniquetStation::ActivateApplyStep(
    UPatientProcedureComponent *InProcComp) {
  EnsureVisualHelpers();
  HideAllGuides();

  ProcCompPtr = InProcComp;
  CurrentPhase = ETourniquetStepPhase::PickFromTray;
  bApplyStepNotified = false;
  bReleaseStepNotified = false;
  bCarrierIsLeftHand = false;
  bWaitHandClearBeforeAction = true;
  bIsPullingLock = false;
  GraceTimer = 0.55f;
  GrabHoldProgress = 0.0f;
  PlaceHoldProgress = 0.0f;
  WrapProgress = 0.0f;
  WrappedSignedDeg = 0.0f;
  AwayFromArmTime = 0.0f;
  LockPullHoldTime = 0.0f;
  PickupInterpAlpha = 1.0f;
  TooLowCooldown = 0.0f;
  HideTimerAfterRelease = -1.0f;

  if (!ResolveTrayDropLocation(TrayLocation)) {
    FVector BandLoc, ArmAxis, AnteriorDir;
    if (InProcComp &&
        InProcComp->GetTourniquetArmTransform(BandLoc, ArmAxis, AnteriorDir)) {
      TrayLocation = BandLoc + FVector(35.0f, 15.0f, 0.0f);
    }
  }

  SetActorHiddenInGame(false);
  SetActorEnableCollision(true);
  SetActorLocation(TrayLocation);

  if (HeldTourniquetPivot) {
    HeldTourniquetPivot->SetWorldLocation(TrayLocation);
    HeldTourniquetPivot->SetWorldRotation(FRotator::ZeroRotator);
    HeldTourniquetPivot->SetWorldScale3D(FVector::OneVector);
    HeldTourniquetPivot->SetVisibility(true, true);
  }

  if (PromptText) {
    PromptText->SetWorldLocation(TrayLocation + FVector(0.0f, 0.0f, 18.0f));
    PromptText->SetTextRenderColor(FColor(120, 230, 255));
    PromptText->SetText(FText::FromString(
        TEXT("ETAPA 10 [EC]: GARROTE\nPegue o garrote na bandeja (pinca)")));
    PromptText->SetVisibility(true);
  }
  if (TimerText) {
    TimerText->SetVisibility(false);
  }

  UE_LOG(LogTemp, Warning,
         TEXT("TourniquetStation: Etapa 10 iniciada - garrote posicionado na "
              "bandeja em %s."),
         *TrayLocation.ToString());
}

void ATourniquetStation::ActivateReleaseStep(
    UPatientProcedureComponent *InProcComp) {
  EnsureVisualHelpers();
  HideAllGuides();

  ProcCompPtr = InProcComp;
  CurrentPhase = ETourniquetStepPhase::ReleaseOnArm;
  bReleaseStepNotified = false;
  bWaitHandClearBeforeAction = true;
  GraceTimer = 0.65f;
  ReleaseHoldProgress = 0.0f;
  HideTimerAfterRelease = -1.0f;

  FVector TargetLoc = GetActorLocation();
  if (InProcComp) {
    FVector BandLoc, ArmAxis, AnteriorDir;
    if (InProcComp->GetTourniquetArmTransform(BandLoc, ArmAxis, AnteriorDir)) {
      float AntR = 5.55f, LatR = 5.75f;
      InProcComp->GetTourniquetArmRadii(AntR, LatR);
      TargetLoc = BandLoc + AnteriorDir * (AntR + 1.2f);
    }
  }

  SetActorHiddenInGame(false);
  SetActorEnableCollision(true);
  SetActorLocation(TargetLoc);

  if (HeldTourniquetPivot) {
    HeldTourniquetPivot->SetVisibility(false, true);
  }

  if (PromptText) {
    PromptText->SetWorldLocation(TargetLoc + FVector(0.0f, 0.0f, 19.0f));
    PromptText->SetTextRenderColor(FColor(255, 220, 100));
    PromptText->SetText(FText::FromString(
        TEXT("ETAPA 13 [EC]: SOLTAR GARROTE\nToque ou pince a trava para liberar")));
    PromptText->SetVisibility(true);
  }
}

void ATourniquetStation::FinishTightenStep(bool bUpwardTips) {
  UPatientProcedureComponent *Proc = ProcCompPtr.Get();
  if (!Proc) {
    return;
  }

  HideAllGuides();

  if (!bUpwardTips) {
    Proc->LogClinicalError(
        10, EClinicalStepCriticality::EC,
        TEXT("Torniquete com as pontas voltadas para baixo"),
        TEXT("As pontas devem ficar voltadas para cima (direcao do ombro) "
             "para nao contaminar o campo da fossa cubital."));
  }

  VidaCrashTrail::Mark(TEXT("APERTO: inicio"));
  Proc->SetTourniquetVisualPreview(1.0f, bUpwardTips);
  Proc->ApplyTourniquet(true);
  CurrentPhase = ETourniquetStepPhase::TightenedMonitor;
  bIsPullingLock = false;

  VidaCrashTrail::Mark(TEXT("APERTO: som"));
  PlayShortSnapSound(GetActorLocation(), 0.28f, 1.0f);
  VidaCrashTrail::Mark(TEXT("APERTO: texto e aviso ao roteiro"));

  if (PromptText) {
    PromptText->SetTextRenderColor(
        bUpwardTips ? FColor(90, 255, 130) : FColor(255, 170, 70));
    PromptText->SetText(FText::FromString(
        bUpwardTips ? TEXT("GARROTE APERTADO!\nPontas para cima - OK")
                    : TEXT("ERRO [EC]: PONTAS P/ BAIXO!\nMantenha para cima")));
  }
  if (GEngine) {
    GEngine->AddOnScreenDebugMessage(
        920310, 5.0f, bUpwardTips ? FColor::Green : FColor::Orange,
        bUpwardTips
            ? TEXT("[ETAPA 10 CONCLUIDA] Garrote apertado com pontas para "
                   "cima! Cronometro de 60s ativo.")
            : TEXT("[ERRO EC - ETAPA 10] Garrote puxado para baixo! As pontas "
                   "devem apontar para o ombro."));
  }
  if (!bApplyStepNotified) {
    bApplyStepNotified = true;
    OnTourniquetAppliedCompleted.Broadcast();
  }
  VidaCrashTrail::Mark(TEXT("APERTO: passo concluido"));
}

void ATourniquetStation::ForceAdvanceDebug() {
  UPatientProcedureComponent *Proc = ProcCompPtr.Get();
  if (!Proc) {
    return;
  }

  switch (CurrentPhase) {
  case ETourniquetStepPhase::PickFromTray:
    PickupStartLoc = TrayLocation;
    PickupStartRot = FRotator::ZeroRotator;
    PickupInterpAlpha = 0.0f;
    CurrentPhase = ETourniquetStepPhase::CarryToArm;
    bWaitHandClearBeforeAction = false;
    GraceTimer = 0.1f;
    break;

  case ETourniquetStepPhase::CarryToArm:
    CurrentPhase = ETourniquetStepPhase::WrapAroundArm;
    WrapStartAngleRad = 0.0f;
    LastWrapAngleRad = 0.0f;
    WrappedSignedDeg = 0.0f;
    WrapProgress = 0.0f;
    GraceTimer = 0.1f;
    break;

  case ETourniquetStepPhase::WrapAroundArm:
    HideAllGuides();
    CurrentPhase = ETourniquetStepPhase::TightenOnArm;
    Proc->SetTourniquetVisualPreview(0.0f, true);
    Proc->ApplyTourniquet(false);
    bWaitHandClearBeforeAction = false;
    bIsPullingLock = false;
    GraceTimer = 0.1f;
    if (HeldTourniquetPivot) {
      HeldTourniquetPivot->SetVisibility(false, true);
    }
    break;

  case ETourniquetStepPhase::TightenOnArm:
    FinishTightenStep(true);
    break;

  case ETourniquetStepPhase::ReleaseOnArm:
    HideAllGuides();
    Proc->ReleaseTourniquet();
    CurrentPhase = ETourniquetStepPhase::Idle;
    HideTimerAfterRelease = 1.6f;
    if (PromptText) {
      PromptText->SetTextRenderColor(FColor(90, 255, 130));
      PromptText->SetText(FText::FromString(TEXT("GARROTE SOLTO!")));
    }
    if (!bReleaseStepNotified) {
      bReleaseStepNotified = true;
      OnTourniquetReleasedCompleted.Broadcast();
    }
    break;

  default:
    break;
  }
}

void ATourniquetStation::UpdateArmGuideRing(
    const FVector &BandLoc, const FVector &ArmAxis, const FVector &AnteriorDir,
    float AntRadius, float LatRadius, float StartAngleRad, float ProgressAlpha,
    bool bShowWrapArc, bool bTooLowWarning) {
  EnsureVisualHelpers();
  const FVector SideDir =
      FVector::CrossProduct(ArmAxis, AnteriorDir).GetSafeNormal();

  if (GuideRingMat) {
    const FLinearColor RingCol =
        bTooLowWarning
            ? FLinearColor(1.0f, 0.45f, 0.10f, 1.0f)
            : (bShowWrapArc ? FLinearColor(0.15f, 0.85f, 0.65f, 1.0f)
                            : FLinearColor(0.20f, 0.85f, 1.0f, 1.0f));
    GuideRingMat->SetVectorParameterValue(TEXT("Color"), RingCol);
  }

  const float Pulse = 1.0f + 0.05f * FMath::Sin(AnimTime * 4.5f);
  const float GuideAntR = (AntRadius + 1.05f) * Pulse;
  const float GuideLatR = (LatRadius + 1.05f) * Pulse;

  for (int32 i = 0; i < GuideRingMeshes.Num(); ++i) {
    UStaticMeshComponent *Seg = GuideRingMeshes[i];
    if (!Seg) {
      continue;
    }
    const float Theta = (2.0f * PI * i) / NumWrapSegments;
    const FVector RadialDir =
        (AnteriorDir * FMath::Cos(Theta) + SideDir * FMath::Sin(Theta));
    const FVector TangentDir =
        (-AnteriorDir * FMath::Sin(Theta) + SideDir * FMath::Cos(Theta))
            .GetSafeNormal();
    const FVector EllipticalOffset =
        AnteriorDir * (FMath::Cos(Theta) * GuideAntR) +
        SideDir * (FMath::Sin(Theta) * GuideLatR);
    const FRotator SegRot =
        FRotationMatrix::MakeFromXZ(RadialDir.GetSafeNormal(), ArmAxis)
            .Rotator();

    Seg->SetWorldLocationAndRotation(BandLoc + EllipticalOffset, SegRot);
    // Anel tracejado leve indicando o contorno exato do bíceps
    Seg->SetWorldScale3D(FVector(0.0035f, 0.011f, 0.005f));
    Seg->SetVisibility(!bShowWrapArc || i % 2 == 0);
    (void)TangentDir;
  }

  const float WrapDirSign = (WrappedSignedDeg >= 0.0f) ? 1.0f : -1.0f;
  const float ActiveArcFrac = FMath::Clamp(ProgressAlpha, 0.0f, 1.0f);
  const int32 ActiveCount =
      bShowWrapArc
          ? FMath::Clamp(FMath::CeilToInt(ActiveArcFrac * NumWrapSegments), 1,
                         NumWrapSegments)
          : 0;

  for (int32 i = 0; i < WrapArcMeshes.Num(); ++i) {
    UStaticMeshComponent *WrapSeg = WrapArcMeshes[i];
    if (!WrapSeg) {
      continue;
    }
    if (i >= ActiveCount) {
      WrapSeg->SetVisibility(false);
      continue;
    }
    const float Theta =
        StartAngleRad + WrapDirSign * (2.0f * PI * i) / NumWrapSegments;
    const FVector Radial =
        (AnteriorDir * FMath::Cos(Theta) + SideDir * FMath::Sin(Theta))
            .GetSafeNormal();
    const FVector EllipticalOffset =
        AnteriorDir * (FMath::Cos(Theta) * (AntRadius + 0.55f)) +
        SideDir * (FMath::Sin(Theta) * (LatRadius + 0.55f));
    const FRotator SegRot =
        FRotationMatrix::MakeFromXZ(Radial, ArmAxis).Rotator();

    WrapSeg->SetWorldLocationAndRotation(BandLoc + EllipticalOffset, SegRot);
    WrapSeg->SetWorldScale3D(FVector(0.0035f, 0.022f, 0.025f));
    WrapSeg->SetVisibility(true);
  }
}

void ATourniquetStation::UpdatePullArrow(const FVector &BuckleSpot,
                                         const FVector &ArmAxis,
                                         const FVector &AnteriorDir,
                                         bool bVisible) {
  EnsureVisualHelpers();
  if (!PullArrowShaftMesh || !PullArrowHeadMesh) {
    return;
  }
  if (!bVisible) {
    PullArrowShaftMesh->SetVisibility(false);
    PullArrowHeadMesh->SetVisibility(false);
    return;
  }

  const float Bob = FMath::Sin(AnimTime * 5.0f) * 1.4f;
  const FVector UpDir = -ArmAxis; // Para cima rumo ao ombro
  const FVector Base = BuckleSpot + AnteriorDir * 4.5f + UpDir * (2.5f + Bob);
  const FRotator ArrowRot =
      FRotationMatrix::MakeFromZX(UpDir, AnteriorDir).Rotator();

  PullArrowShaftMesh->SetWorldLocationAndRotation(Base + UpDir * 2.5f,
                                                  ArrowRot);
  PullArrowShaftMesh->SetWorldScale3D(FVector(0.007f, 0.007f, 0.045f));
  PullArrowShaftMesh->SetVisibility(true);

  PullArrowHeadMesh->SetWorldLocationAndRotation(Base + UpDir * 6.0f, ArrowRot);
  PullArrowHeadMesh->SetWorldScale3D(FVector(0.024f, 0.024f, 0.026f));
  PullArrowHeadMesh->SetVisibility(true);
}

void ATourniquetStation::Tick(float DeltaTime) {
  Super::Tick(DeltaTime);

  static ETourniquetStepPhase TracedPhase = ETourniquetStepPhase::Idle;
  if (TracedPhase != CurrentPhase) {
    TracedPhase = CurrentPhase;
    VidaCrashTrail::Mark(FString::Printf(TEXT("garrote fase %d"),
                                         static_cast<int32>(CurrentPhase)));
  }

  AnimTime += DeltaTime;
  if (GraceTimer > 0.0f) {
    GraceTimer -= DeltaTime;
  }
  if (TooLowCooldown > 0.0f) {
    TooLowCooldown -= DeltaTime;
  }

  if (HideTimerAfterRelease > 0.0f) {
    HideTimerAfterRelease -= DeltaTime;
    OrientBillboardText(PromptText);
    OrientBillboardText(TimerText);
    if (HideTimerAfterRelease <= 0.0f) {
      HideTimerAfterRelease = -1.0f;
      HideAllGuides();
      if (PromptText) {
        PromptText->SetVisibility(false);
      }
      if (TimerText) {
        TimerText->SetVisibility(false);
      }
      SetActorHiddenInGame(true);
      SetActorEnableCollision(false);
    }
    return;
  }

  if (CurrentPhase == ETourniquetStepPhase::Idle) {
    return;
  }

  UPatientProcedureComponent *Proc = ProcCompPtr.Get();
  if (!Proc) {
    return;
  }

  UpdateTimerVisual(DeltaTime);

  if (APlayerController *PC =
          UGameplayStatics::GetPlayerController(GetWorld(), 0)) {
    if (PC->WasInputKeyJustPressed(EKeys::T)) {
      ForceAdvanceDebug();
      return;
    }
  }

  FVector BandLoc = GetActorLocation();
  FVector ArmAxis = FVector::ForwardVector;
  FVector AnteriorDir = FVector::UpVector;
  const bool bHasArm =
      Proc->GetTourniquetArmTransform(BandLoc, ArmAxis, AnteriorDir);
  float AntRadius = 5.55f, LatRadius = 5.75f;
  Proc->GetTourniquetArmRadii(AntRadius, LatRadius);
  const FVector SideDir =
      FVector::CrossProduct(ArmAxis, AnteriorDir).GetSafeNormal();
  const FVector BuckleSpot =
      bHasArm ? (BandLoc + AnteriorDir * (AntRadius + 1.15f)) : BandLoc;

  if (CurrentPhase == ETourniquetStepPhase::PickFromTray) {
    const FVector TraySpot = TrayLocation + FVector(0.0f, 0.0f, 4.5f);
    SetActorLocation(TraySpot);

    if (HeldTourniquetPivot) {
      const float HoverZ = FMath::Sin(AnimTime * 2.5f) * 0.7f;
      HeldTourniquetPivot->SetWorldLocation(TrayLocation +
                                            FVector(0.0f, 0.0f, HoverZ));
      HeldTourniquetPivot->SetWorldRotation(
          FRotator(0.0f, AnimTime * 20.0f, 0.0f));
      HeldTourniquetPivot->SetWorldScale3D(FVector::OneVector);
      HeldTourniquetPivot->SetVisibility(true, true);
    }

    if (GuideDotMesh) {
      const float PulseDot = 0.042f * (1.0f + 0.14f * FMath::Sin(AnimTime * 5.0f));
      GuideDotMesh->SetWorldLocation(TraySpot + FVector(0.0f, 0.0f, 6.0f));
      GuideDotMesh->SetWorldScale3D(FVector(PulseDot));
      if (GuideDotMat) {
        GuideDotMat->SetVectorParameterValue(
            TEXT("Color"), FLinearColor(0.20f, 0.85f, 1.0f, 1.0f));
      }
      GuideDotMesh->SetVisibility(true);
    }

    bool bHandAtTray = false;
    bool bLeftHand = false;
    if (GraceTimer <= 0.0f) {
      bHandAtTray = DetectAnyHandAt(TraySpot, TouchDistanceCm, bLeftHand);
      if (bWaitHandClearBeforeAction) {
        if (!bHandAtTray) {
          bWaitHandClearBeforeAction = false;
        } else {
          bHandAtTray = false;
        }
      }
    }

    if (bHandAtTray) {
      FTransform PalmXform;
      float PinchDist = 999.0f;
      bool bHasPinch = false;
      GetHandPalmAndPinch(bLeftHand, PalmXform, PinchDist, bHasPinch);
      const bool bPinching = (bHasPinch && PinchDist <= PinchThresholdCm);

      GrabHoldProgress =
          bPinching
              ? 1.0f
              : FMath::Clamp(GrabHoldProgress + DeltaTime / 0.50f, 0.0f, 1.0f);

      if (GuideDotMat) {
        GuideDotMat->SetVectorParameterValue(
            TEXT("Color"), FLinearColor(0.25f, 1.0f, 0.50f, 1.0f));
      }
      if (PromptText) {
        PromptText->SetText(FText::FromString(FString::Printf(
            TEXT("PEGANDO GARROTE...\n%.0f%%"), GrabHoldProgress * 100.0f)));
      }

      if (GrabHoldProgress >= 1.0f) {
        bCarrierIsLeftHand = bLeftHand;
        CurrentPhase = ETourniquetStepPhase::CarryToArm;
        bWaitHandClearBeforeAction = false;
        PlaceHoldProgress = 0.0f;
        GraceTimer = 0.35f;
        PickupStartLoc = HeldTourniquetPivot
                             ? HeldTourniquetPivot->GetComponentLocation()
                             : TrayLocation;
        PickupStartRot = HeldTourniquetPivot
                             ? HeldTourniquetPivot->GetComponentRotation()
                             : FRotator::ZeroRotator;
        PickupInterpAlpha = 0.0f;

        PlayShortSnapSound(TraySpot, 0.25f, 1.25f);
        if (PromptText) {
          PromptText->SetTextRenderColor(FColor(120, 230, 255));
          PromptText->SetText(FText::FromString(
              TEXT("1. LEVE AO BICEPS\nEncoste 7-10 cm acima do cotovelo")));
        }
        UE_LOG(LogTemp, Warning,
               TEXT("TourniquetStation: Garrote pego na bandeja pela mao %s."),
               bCarrierIsLeftHand ? TEXT("esquerda") : TEXT("direita"));
      }
    } else {
      GrabHoldProgress = FMath::Max(0.0f, GrabHoldProgress - DeltaTime * 2.0f);
      if (PromptText) {
        PromptText->SetText(FText::FromString(
            bWaitHandClearBeforeAction
                ? TEXT("ETAPA 10 [EC]: GARROTE\nAfaste e pegue o garrote na bandeja")
                : TEXT("ETAPA 10 [EC]: GARROTE\nPegue o garrote na bandeja (pinca)")));
      }
    }

    if (PromptText) {
      PromptText->SetWorldLocation(TrayLocation + FVector(0.0f, 0.0f, 18.0f));
      OrientBillboardText(PromptText);
    }
  } else if (CurrentPhase == ETourniquetStepPhase::CarryToArm) {
    FTransform PalmXform;
    float PinchDist = 999.0f;
    bool bHasPinch = false;
    const bool bHasPalm =
        GetHandPalmAndPinch(bCarrierIsLeftHand, PalmXform, PinchDist, bHasPinch);

    if (HeldTourniquetPivot && bHasPalm) {
      PickupInterpAlpha =
          FMath::Clamp(PickupInterpAlpha + DeltaTime / 0.28f, 0.0f, 1.0f);
      const float Smooth =
          FMath::InterpEaseOut(0.0f, 1.0f, PickupInterpAlpha, 2.0f);

      const FVector PalmLoc = PalmXform.GetLocation();
      const float DistToArm = FVector::Dist(PalmLoc, BandLoc);
      const float ArmAlignBlend =
          1.0f - FMath::Clamp((DistToArm - 10.0f) / 22.0f, 0.0f, 1.0f);
      const FQuat PalmQuat = PalmXform.GetRotation();
      const FQuat ArmQuat =
          FRotationMatrix::MakeFromXY(AnteriorDir, -ArmAxis).ToQuat();
      const FQuat TargetHandQuat =
          FQuat::Slerp(PalmQuat, ArmQuat, ArmAlignBlend * 0.75f);

      HeldTourniquetPivot->SetWorldLocationAndRotation(
          FMath::Lerp(PickupStartLoc, PalmLoc, Smooth),
          FQuat::Slerp(PickupStartRot.Quaternion(), TargetHandQuat, Smooth));
      HeldTourniquetPivot->SetWorldScale3D(
          FVector(FMath::Lerp(1.0f, 0.88f, Smooth)));
      HeldTourniquetPivot->SetVisibility(true, true);
    }

    SetActorLocation(BandLoc);

    if (bHasArm) {
      UpdateArmGuideRing(BandLoc, ArmAxis, AnteriorDir, AntRadius, LatRadius,
                         0.0f, 0.0f, false, TooLowCooldown > 0.8f);
      const FVector EntryDotLoc =
          BandLoc + SideDir * (LatRadius + 2.6f) + AnteriorDir * 1.5f;
      if (GuideDotMesh) {
        const float PulseDot =
            0.048f * (1.0f + 0.14f * FMath::Sin(AnimTime * 5.0f));
        GuideDotMesh->SetWorldLocation(EntryDotLoc);
        GuideDotMesh->SetWorldScale3D(FVector(PulseDot));
        if (GuideDotMat) {
          GuideDotMat->SetVectorParameterValue(
              TEXT("Color"), TooLowCooldown > 0.8f
                                 ? FLinearColor(1.0f, 0.45f, 0.10f, 1.0f)
                                 : FLinearColor(0.20f, 0.85f, 1.0f, 1.0f));
        }
        GuideDotMesh->SetVisibility(true);
      }
    }

    bool bAtBicepsEntry = false;
    if (GraceTimer <= 0.0f && bHasArm) {
      FVector FossaLoc;
      bool bDummyLeft = false;
      if (TooLowCooldown <= 0.0f && Proc->GetCubitalFossaLocation(FossaLoc) &&
          DetectAnyHandAt(FossaLoc, 10.0f, bDummyLeft) &&
          !DetectAnyHandAt(BandLoc, 13.0f, bDummyLeft)) {
        TooLowCooldown = 1.8f;
        if (PromptText) {
          PromptText->SetTextRenderColor(FColor(255, 185, 65));
          PromptText->SetText(FText::FromString(
              TEXT("MUITO BAIXO!\nSuba 7-10 cm acima do cotovelo")));
        }
      }

      bool bTouchLeft = false;
      const float EntryRadiusCm = 14.5f;
      const bool bHandAtArm =
          DetectAnyHandAt(BandLoc, EntryRadiusCm, bTouchLeft);
      const bool bHeldAtArm =
          HeldTourniquetPivot &&
          FVector::DistSquared(HeldTourniquetPivot->GetComponentLocation(),
                               BandLoc) <= FMath::Square(EntryRadiusCm);
      bAtBicepsEntry = (bHandAtArm || bHeldAtArm);
    }

    if (bAtBicepsEntry) {
      PlaceHoldProgress =
          FMath::Clamp(PlaceHoldProgress + DeltaTime / 0.30f, 0.0f, 1.0f);
      if (PlaceHoldProgress >= 1.0f) {
        FVector HandLoc = BuckleSpot;
        FTransform CurPalm;
        float DP = 0.0f;
        bool DH = false;
        if (GetHandPalmAndPinch(bCarrierIsLeftHand, CurPalm, DP, DH)) {
          HandLoc = CurPalm.GetLocation();
        }
        FVector Radial = (HandLoc - BandLoc) -
                         ArmAxis * FVector::DotProduct(HandLoc - BandLoc, ArmAxis);
        if (Radial.SizeSquared() < 1.0f) {
          Radial = SideDir;
        }
        Radial.Normalize();

        WrapStartAngleRad = FMath::Atan2(FVector::DotProduct(Radial, SideDir),
                                         FVector::DotProduct(Radial, AnteriorDir));
        LastWrapAngleRad = WrapStartAngleRad;
        WrappedSignedDeg = 0.0f;
        WrapProgress = 0.05f;
        AwayFromArmTime = 0.0f;
        CurrentPhase = ETourniquetStepPhase::WrapAroundArm;

        PlayShortSnapSound(BandLoc, 0.20f, 1.15f);
        if (PromptText) {
          PromptText->SetTextRenderColor(FColor(110, 255, 190));
          PromptText->SetText(FText::FromString(
              TEXT("ENVOLVA O BRACO EM ARCO\nContorne o biceps (0%)")));
        }
        UE_LOG(LogTemp, Warning,
               TEXT("TourniquetStation: Iniciando movimento em arco para "
                    "envolver o biceps."));
      }
    } else {
      PlaceHoldProgress = FMath::Max(0.0f, PlaceHoldProgress - DeltaTime * 2.0f);
      if (PromptText && TooLowCooldown <= 0.8f) {
        PromptText->SetTextRenderColor(FColor(120, 230, 255));
        PromptText->SetText(FText::FromString(
            TEXT("1. LEVE AO BICEPS\nEncoste 7-10 cm acima do cotovelo")));
      }
    }

    if (PromptText) {
      PromptText->SetWorldLocation(BuckleSpot + FVector(0.0f, 0.0f, 18.0f));
      OrientBillboardText(PromptText);
    }
  } else if (CurrentPhase == ETourniquetStepPhase::WrapAroundArm) {
    FTransform PalmXform;
    float PinchDist = 999.0f;
    bool bHasPinch = false;
    bool bHasPalm =
        GetHandPalmAndPinch(bCarrierIsLeftHand, PalmXform, PinchDist, bHasPinch);
    if (!bHasPalm) {
      bHasPalm = GetHandPalmAndPinch(!bCarrierIsLeftHand, PalmXform, PinchDist,
                                     bHasPinch);
    }

    SetActorLocation(BandLoc);

    if (bHasArm && bHasPalm) {
      const FVector HandLoc = PalmXform.GetLocation();
      const FVector DeltaFromBand = HandLoc - BandLoc;
      const float AlongArm = FMath::Abs(FVector::DotProduct(DeltaFromBand, ArmAxis));
      const FVector RadialVec = DeltaFromBand - ArmAxis * FVector::DotProduct(DeltaFromBand, ArmAxis);
      const float RadialDist = RadialVec.Size();

      if (AlongArm <= 16.0f && RadialDist <= 29.0f && RadialDist > 1.5f) {
        AwayFromArmTime = 0.0f;
        const FVector RadialDir = RadialVec / RadialDist;
        const float CurAngleRad =
            FMath::Atan2(FVector::DotProduct(RadialDir, SideDir),
                         FVector::DotProduct(RadialDir, AnteriorDir));
        const float DeltaDeg = FMath::RadiansToDegrees(
            FMath::FindDeltaAngleRadians(LastWrapAngleRad, CurAngleRad));

        // Ignora micro-tremor parado e limita velocidade angular para movimento suave/intencional
        if (FMath::Abs(DeltaDeg) >= 0.70f) {
          const float MaxDegFrame = FMath::Max(1.0f, 95.0f * DeltaTime);
          const float ClampedStep =
              FMath::Clamp(DeltaDeg, -MaxDegFrame, MaxDegFrame);
          WrappedSignedDeg += ClampedStep;
          LastWrapAngleRad = CurAngleRad;
        }
        WrapProgress = FMath::Clamp(
            FMath::Abs(WrappedSignedDeg) / RequiredWrapArcDeg, 0.05f, 1.0f);
      } else {
        AwayFromArmTime += DeltaTime;
        if (AwayFromArmTime > 1.5f && WrapProgress <= 0.12f) {
          CurrentPhase = ETourniquetStepPhase::CarryToArm;
          WrapProgress = 0.0f;
          return;
        }
      }

      if (HeldTourniquetPivot) {
        const float BlendSurface = 0.45f;
        const FVector TangentSpot =
            BandLoc +
            (RadialVec.SizeSquared() > 1.0f
                 ? RadialVec.GetSafeNormal() * (LatRadius + 2.5f)
                 : AnteriorDir * (AntRadius + 2.5f));
        const FVector PivotLoc =
            FMath::Lerp(HandLoc, TangentSpot, BlendSurface);
        const FRotator WrapRot =
            FRotationMatrix::MakeFromXY(
                (RadialVec.SizeSquared() > 1.0f ? RadialVec.GetSafeNormal()
                                                : AnteriorDir),
                -ArmAxis)
                .Rotator();
        HeldTourniquetPivot->SetWorldLocationAndRotation(PivotLoc, WrapRot);
        HeldTourniquetPivot->SetWorldScale3D(FVector(0.85f));
        HeldTourniquetPivot->SetVisibility(true, true);
      }

      UpdateArmGuideRing(BandLoc, ArmAxis, AnteriorDir, AntRadius, LatRadius,
                         WrapStartAngleRad, WrapProgress, true, false);

      // Ponto verde guia mostrando o avanço ao redor do bíceps
      if (GuideDotMesh) {
        const float DirSign = (WrappedSignedDeg >= 0.0f) ? 1.0f : -1.0f;
        const float LeadTheta =
            WrapStartAngleRad + DirSign * (WrapProgress * 2.0f * PI + 0.55f);
        const FVector LeadSpot =
            BandLoc + AnteriorDir * (FMath::Cos(LeadTheta) * (AntRadius + 2.4f)) +
            SideDir * (FMath::Sin(LeadTheta) * (LatRadius + 2.4f));
        GuideDotMesh->SetWorldLocation(LeadSpot);
        GuideDotMesh->SetWorldScale3D(FVector(0.026f));
        if (GuideDotMat) {
          GuideDotMat->SetVectorParameterValue(
              TEXT("Color"), FLinearColor(0.20f, 1.0f, 0.50f, 1.0f));
        }
        GuideDotMesh->SetVisibility(true);
      }

      if (PromptText) {
        PromptText->SetTextRenderColor(FColor(110, 255, 190));
        PromptText->SetText(FText::FromString(FString::Printf(
            TEXT("ENVOLVENDO O BRACO...\nContorne o biceps (%.0f%%)"),
            WrapProgress * 100.0f)));
      }

      if (WrapProgress >= 1.0f) {
        HideAllGuides();
        Proc->SetTourniquetVisualPreview(0.0f, true);
        Proc->ApplyTourniquet(false);
        CurrentPhase = ETourniquetStepPhase::TightenOnArm;
        bWaitHandClearBeforeAction = true;
        bIsPullingLock = false;
        LockPullHoldTime = 0.0f;
        GraceTimer = 0.35f;
        if (HeldTourniquetPivot) {
          HeldTourniquetPivot->SetVisibility(false, true);
          HeldTourniquetPivot->SetWorldScale3D(FVector::OneVector);
        }
        PlayShortSnapSound(BandLoc, 0.24f, 1.15f);
        if (PromptText) {
          PromptText->SetTextRenderColor(FColor(120, 230, 255));
          PromptText->SetText(FText::FromString(
              TEXT("BRACO ENVOLVIDO!\nAfaste, faca PINCA na trava e puxe P/ CIMA")));
        }
        UE_LOG(LogTemp, Warning,
               TEXT("TourniquetStation: Volta ao redor do biceps concluida."));
      }
    }

    if (PromptText) {
      PromptText->SetWorldLocation(BuckleSpot + FVector(0.0f, 0.0f, 18.0f));
      OrientBillboardText(PromptText);
    }
  } else if (CurrentPhase == ETourniquetStepPhase::TightenOnArm) {
    SetActorLocation(BuckleSpot);

    if (bHasArm) {
      UpdatePullArrow(BuckleSpot, ArmAxis, AnteriorDir, true);
      if (GuideDotMesh) {
        const float PulseDot =
            0.018f * (1.0f + 0.14f * FMath::Sin(AnimTime * 5.0f));
        GuideDotMesh->SetWorldLocation(BuckleSpot + AnteriorDir * 2.2f -
                                       ArmAxis * 1.4f);
        GuideDotMesh->SetWorldScale3D(FVector(PulseDot));
        if (GuideDotMat) {
          GuideDotMat->SetVectorParameterValue(
              TEXT("Color"), bIsPullingLock
                                 ? FLinearColor(0.25f, 1.0f, 0.50f, 1.0f)
                                 : FLinearColor(0.20f, 0.85f, 1.0f, 1.0f));
        }
        GuideDotMesh->SetVisibility(true);
      }
    }

    bool bTouchLeft = false;
    bool bTouchingBuckle = false;
    if (GraceTimer <= 0.0f) {
      bTouchingBuckle = DetectAnyHandAt(BuckleSpot, TouchDistanceCm, bTouchLeft);
      if (bWaitHandClearBeforeAction) {
        if (!bTouchingBuckle) {
          bWaitHandClearBeforeAction = false;
        } else {
          bTouchingBuckle = false;
        }
      }
    }

    if (bTouchingBuckle) {
      FTransform HandPalm;
      float PinchDist = 999.0f;
      bool bHasPinch = false;
      const bool bHasTouchPalm =
          GetHandPalmAndPinch(bTouchLeft, HandPalm, PinchDist, bHasPinch);
      const FVector HandPos =
          bHasTouchPalm ? HandPalm.GetLocation() : BuckleSpot;

      // Exige gesto de pinca (polegar + indicador) para segurar/amarrar a trava,
      // com histerese durante a puxada para evitar soltura por micro-tremor.
      const float ActivePinchLimit =
          bIsPullingLock ? (PinchThresholdCm + 2.5f) : PinchThresholdCm;
      const bool bPinchEngaged =
          !bHasPinch || (PinchDist <= ActivePinchLimit);

      if (bPinchEngaged) {
        if (!bIsPullingLock) {
          bIsPullingLock = true;
          LockPullOriginLoc = HandPos;
          LockPullHoldTime = 0.0f;
          PlayShortSnapSound(BuckleSpot, 0.16f, 1.35f);
        }

        LockPullHoldTime += DeltaTime;
        const FVector PullDelta = HandPos - LockPullOriginLoc;
        const float UpwardSlideCm = FVector::DotProduct(PullDelta, -ArmAxis);
        const float BestUpwardCm = FMath::Max(UpwardSlideCm, PullDelta.Z);

        Proc->SetTourniquetVisualPreview(
            FMath::Clamp(BestUpwardCm / 4.8f, 0.0f, 1.0f),
            BestUpwardCm >= -1.5f);

        if (PromptText) {
          PromptText->SetTextRenderColor(FColor(110, 255, 170));
          PromptText->SetText(FText::FromString(
              TEXT("PINCANDO TRAVA! PUXE P/ CIMA\nMantenha as pontas p/ o ombro")));
        }

        if (BestUpwardCm >= 4.8f ||
            (!bHasPinch && LockPullHoldTime >= 1.8f) ||
            (bHasPinch && LockPullHoldTime >= 2.2f)) {
          FinishTightenStep(true);
          return;
        }
        if (BestUpwardCm <= -4.8f) {
          FinishTightenStep(false);
          return;
        }
      } else {
        bIsPullingLock = false;
        LockPullHoldTime = 0.0f;
        Proc->SetTourniquetVisualPreview(0.0f, true);
        if (PromptText) {
          PromptText->SetTextRenderColor(FColor(255, 220, 95));
          PromptText->SetText(FText::FromString(
              TEXT("FACA PINCA NA TRAVA\n(Polegar + Indicador) para puxar P/ CIMA")));
        }
      }
    } else {
      bIsPullingLock = false;
      LockPullHoldTime = 0.0f;
      Proc->SetTourniquetVisualPreview(0.0f, true);
      if (PromptText) {
        PromptText->SetTextRenderColor(FColor(120, 230, 255));
        PromptText->SetText(FText::FromString(
            bWaitHandClearBeforeAction
                ? TEXT("BRACO ENVOLVIDO!\nAfaste e faca PINCA na trava P/ CIMA")
                : TEXT("2. PRENDA O GARROTE\nFaca PINCA na trava e puxe P/ CIMA")));
      }
    }

    if (PromptText) {
      PromptText->SetWorldLocation(BuckleSpot + FVector(0.0f, 0.0f, 19.0f));
      OrientBillboardText(PromptText);
    }
  } else if (CurrentPhase == ETourniquetStepPhase::TightenedMonitor) {
    if (PromptText && Proc->TourniquetTightDuration > 2.4f) {
      PromptText->SetVisibility(false);
    } else if (PromptText && PromptText->IsVisible()) {
      PromptText->SetWorldLocation(BuckleSpot + FVector(0.0f, 0.0f, 22.0f));
      OrientBillboardText(PromptText);
    }
  } else if (CurrentPhase == ETourniquetStepPhase::ReleaseOnArm) {
    SetActorLocation(BuckleSpot);

    if (GuideDotMesh && bHasArm) {
      const float PulseDot =
          0.020f * (1.0f + 0.14f * FMath::Sin(AnimTime * 5.0f));
      GuideDotMesh->SetWorldLocation(BuckleSpot + AnteriorDir * 2.2f -
                                     ArmAxis * 1.4f);
      GuideDotMesh->SetWorldScale3D(FVector(PulseDot));
      if (GuideDotMat) {
        GuideDotMat->SetVectorParameterValue(
            TEXT("Color"), FLinearColor(1.0f, 0.82f, 0.25f, 1.0f));
      }
      GuideDotMesh->SetVisibility(true);
    }

    bool bTouchLeft = false;
    bool bTouchingLock = false;
    if (GraceTimer <= 0.0f) {
      bTouchingLock = DetectAnyHandAt(BuckleSpot, TouchDistanceCm, bTouchLeft);
      if (bWaitHandClearBeforeAction) {
        if (!bTouchingLock) {
          bWaitHandClearBeforeAction = false;
        } else {
          bTouchingLock = false;
        }
      }
    }

    if (bTouchingLock) {
      FTransform PalmXform;
      float PinchDist = 999.0f;
      bool bHasPinch = false;
      GetHandPalmAndPinch(bTouchLeft, PalmXform, PinchDist, bHasPinch);
      const bool bPinching = (bHasPinch && PinchDist <= PinchThresholdCm);

      ReleaseHoldProgress =
          bPinching
              ? FMath::Clamp(ReleaseHoldProgress + DeltaTime / 0.18f, 0.0f, 1.0f)
              : (!bHasPinch
                     ? FMath::Clamp(ReleaseHoldProgress + DeltaTime / 0.45f,
                                    0.0f, 1.0f)
                     : FMath::Clamp(ReleaseHoldProgress + DeltaTime / 1.40f,
                                    0.0f, 1.0f));
      if (GuideDotMat) {
        GuideDotMat->SetVectorParameterValue(
            TEXT("Color"), FLinearColor(0.25f, 1.0f, 0.50f, 1.0f));
      }

      if (ReleaseHoldProgress >= 1.0f) {
        HideAllGuides();
        Proc->ReleaseTourniquet();
        CurrentPhase = ETourniquetStepPhase::Idle;
        HideTimerAfterRelease = 1.6f;

        PlayShortSnapSound(BuckleSpot, 0.26f, 1.35f);
        if (PromptText) {
          PromptText->SetTextRenderColor(FColor(90, 255, 130));
          PromptText->SetText(FText::FromString(
              FString::Printf(TEXT("GARROTE SOLTO (%.0fs)!"),
                              Proc->TourniquetTightDuration)));
        }
        if (GEngine) {
          GEngine->AddOnScreenDebugMessage(
              920313, 5.0f, FColor::Green,
              FString::Printf(
                  TEXT("[ETAPA 13 CONCLUIDA] Garrote liberado em %.1fs."),
                  Proc->TourniquetTightDuration));
        }
        if (!bReleaseStepNotified) {
          bReleaseStepNotified = true;
          OnTourniquetReleasedCompleted.Broadcast();
        }
      }
    } else {
      ReleaseHoldProgress =
          FMath::Max(0.0f, ReleaseHoldProgress - DeltaTime * 2.0f);
    }

    if (PromptText && PromptText->IsVisible()) {
      PromptText->SetWorldLocation(BuckleSpot + FVector(0.0f, 0.0f, 20.0f));
      OrientBillboardText(PromptText);
    }
  }
}

void ATourniquetStation::UpdateTimerVisual(float DeltaTime) {
  UPatientProcedureComponent *Proc = ProcCompPtr.Get();
  if (!TimerText || !Proc) {
    return;
  }

  if (Proc->TourniquetState != ETourniquetState::Tightened) {
    if (HideTimerAfterRelease <= 0.0f) {
      TimerText->SetVisibility(false);
    }
    return;
  }

  FVector BandLoc, ArmAxis, AnteriorDir;
  if (Proc->GetTourniquetArmTransform(BandLoc, ArmAxis, AnteriorDir)) {
    TimerText->SetWorldLocation(BandLoc + AnteriorDir * 7.0f +
                                FVector(0.0f, 0.0f, 15.0f));
    OrientBillboardText(TimerText);
  }

  const float Elapsed = Proc->TourniquetTightDuration;
  const int32 Secs = FMath::FloorToInt(Elapsed);
  const float MaxSec = FMath::Max(1.0f, Proc->MaxSafeTourniquetDuration);

  FColor Color = FColor(90, 255, 150);
  FString Msg = FString::Printf(TEXT("GARROTE: 00:%02d / 01:00"), Secs);

  if (Elapsed >= MaxSec) {
    const bool bBlink = FMath::Fmod(AnimTime, 0.6f) < 0.3f;
    Color = bBlink ? FColor(255, 60, 60) : FColor(255, 180, 180);
    Msg = FString::Printf(TEXT("ALERTA (>60s): %02d:%02d! SOLTE!"), Secs / 60,
                          Secs % 60);
  } else if (Elapsed >= 40.0f) {
    Color = FColor(255, 220, 70);
    Msg = FString::Printf(TEXT("GARROTE: 00:%02d / 01:00 (Atencao)"), Secs);
  }

  TimerText->SetTextRenderColor(Color);
  TimerText->SetText(FText::FromString(Msg));
  TimerText->SetVisibility(true);
}

bool ATourniquetStation::ResolveTrayDropLocation(FVector &OutTrayLoc) const {
  UWorld *World = GetWorld();
  if (!World) {
    return false;
  }

  TArray<AActor *> AllActors;
  UGameplayStatics::GetAllActorsOfClass(World, AActor::StaticClass(),
                                        AllActors);

  AActor *TrayFallback = nullptr;
  for (AActor *Act : AllActors) {
    if (!Act) {
      continue;
    }
    const FString Name = Act->GetName();
    if (Name.Contains(TEXT("BP_Anchor_Tray"))) {
      OutTrayLoc = Act->GetActorLocation() + FVector(0.0f, 0.0f, 4.0f);
      return true;
    }
    if (!TrayFallback && Name.Contains(TEXT("BP_Tray"))) {
      TrayFallback = Act;
    }
  }

  if (TrayFallback) {
    OutTrayLoc = TrayFallback->GetActorLocation() + FVector(0.0f, 0.0f, 6.0f);
    return true;
  }
  return false;
}

bool ATourniquetStation::GetHandPalmAndPinch(bool bLeftHand,
                                             FTransform &OutPalmTransform,
                                             float &OutPinchDistanceCm,
                                             bool &bOutHasPinch) const {
  OutPinchDistanceCm = 999.0f;
  bOutHasPinch = false;

  const APawn *Pawn = UGameplayStatics::GetPlayerPawn(GetWorld(), 0);
  if (!Pawn) {
    return false;
  }

  const ETourniquetHandSide Wanted =
      bLeftHand ? ETourniquetHandSide::Left : ETourniquetHandSide::Right;
  TInlineComponentArray<USceneComponent *> Scenes(Pawn);
  for (const USceneComponent *Scene : Scenes) {
    if (GetCompHandSide(Scene) != Wanted) {
      continue;
    }

    if (const USkinnedMeshComponent *Skinned =
            Cast<USkinnedMeshComponent>(Scene)) {
      if (Skinned->IsVisible() && Skinned->GetNumBones() > 0) {
        const FTransform ToWorld = Skinned->GetComponentTransform();
        const int32 NumBones = Skinned->GetNumBones();

        int32 WristIdx = INDEX_NONE;
        int32 PalmIdx = INDEX_NONE;
        int32 ThumbTipIdx = INDEX_NONE;
        int32 IndexTipIdx = INDEX_NONE;

        for (int32 Bone = 0; Bone < NumBones; ++Bone) {
          const FString BName = Skinned->GetBoneName(Bone).ToString().ToLower();
          if (WristIdx == INDEX_NONE && BName.Contains(TEXT("wrist"))) {
            WristIdx = Bone;
          }
          if (BName.Contains(TEXT("palm")) ||
              BName.Contains(TEXT("middle_01")) ||
              BName.Contains(TEXT("middle1"))) {
            PalmIdx = Bone;
          }
          if (BName.Contains(TEXT("thumb")) &&
              (BName.Contains(TEXT("tip")) || BName.Contains(TEXT("3")) ||
               BName.Contains(TEXT("distal")))) {
            ThumbTipIdx = Bone;
          }
          if (BName.Contains(TEXT("index")) &&
              (BName.Contains(TEXT("tip")) || BName.Contains(TEXT("3")) ||
               BName.Contains(TEXT("distal")))) {
            IndexTipIdx = Bone;
          }
        }

        if (PalmIdx == INDEX_NONE) {
          PalmIdx = (WristIdx != INDEX_NONE) ? WristIdx : 0;
        }
        OutPalmTransform = Skinned->GetBoneTransform(PalmIdx, ToWorld);

        if (WristIdx != INDEX_NONE && WristIdx != PalmIdx) {
          const FVector WristPos =
              Skinned->GetBoneTransform(WristIdx, ToWorld).GetLocation();
          OutPalmTransform.SetLocation(
              FMath::Lerp(WristPos, OutPalmTransform.GetLocation(), 0.65f));
        }

        if (ThumbTipIdx != INDEX_NONE && IndexTipIdx != INDEX_NONE) {
          const FVector ThumbPos =
              Skinned->GetBoneTransform(ThumbTipIdx, ToWorld).GetLocation();
          const FVector IndexPos =
              Skinned->GetBoneTransform(IndexTipIdx, ToWorld).GetLocation();
          OutPinchDistanceCm = FVector::Dist(ThumbPos, IndexPos);
          bOutHasPinch = true;
        }
        return true;
      }
    } else {
      OutPalmTransform = Scene->GetComponentTransform();
      return true;
    }
  }
  return false;
}

bool ATourniquetStation::DetectAnyHandAt(const FVector &TargetWorldLoc,
                                         float RadiusCm,
                                         bool &bOutLeftHand) const {
  const float MaxDistSq = FMath::Square(RadiusCm);

  if (InteractionTrigger) {
    TArray<UPrimitiveComponent *> Overlapping;
    InteractionTrigger->GetOverlappingComponents(Overlapping);
    for (const UPrimitiveComponent *Comp : Overlapping) {
      if (!Comp || Comp->GetOwner() == this) {
        continue;
      }
      const ETourniquetHandSide Side = GetCompHandSide(Comp);
      if (Side != ETourniquetHandSide::None) {
        bOutLeftHand = (Side == ETourniquetHandSide::Left);
        return true;
      }
    }
  }

  const APawn *Pawn = UGameplayStatics::GetPlayerPawn(GetWorld(), 0);
  if (!Pawn) {
    return false;
  }

  TInlineComponentArray<USceneComponent *> Scenes(Pawn);
  for (const USceneComponent *Scene : Scenes) {
    const ETourniquetHandSide Side = GetCompHandSide(Scene);
    if (Side == ETourniquetHandSide::None) {
      continue;
    }
    if (const USkinnedMeshComponent *Skinned =
            Cast<USkinnedMeshComponent>(Scene)) {
      if (Skinned->IsVisible() && Skinned->GetNumBones() > 0) {
        const FTransform ToWorld = Skinned->GetComponentTransform();
        for (int32 Bone = 0; Bone < Skinned->GetNumBones(); ++Bone) {
          if (FVector::DistSquared(
                  Skinned->GetBoneTransform(Bone, ToWorld).GetLocation(),
                  TargetWorldLoc) <= MaxDistSq) {
            bOutLeftHand = (Side == ETourniquetHandSide::Left);
            return true;
          }
        }
      }
    } else if (FVector::DistSquared(Scene->GetComponentLocation(),
                                    TargetWorldLoc) <= MaxDistSq) {
      bOutLeftHand = (Side == ETourniquetHandSide::Left);
      return true;
    }
  }
  return false;
}

void ATourniquetStation::OrientBillboardText(
    UTextRenderComponent *TextComp) const {
  if (!TextComp) {
    return;
  }
  if (APlayerCameraManager *CamMgr =
          UGameplayStatics::GetPlayerCameraManager(GetWorld(), 0)) {
    FRotator LookRot =
        (CamMgr->GetCameraLocation() - TextComp->GetComponentLocation())
            .Rotation();
    LookRot.Pitch = 0.0f;
    LookRot.Roll = 0.0f;
    TextComp->SetWorldRotation(LookRot);
  }
}
