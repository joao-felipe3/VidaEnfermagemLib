#include "VeinPalpationStation.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/SkinnedMeshComponent.h"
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
#include "Sound/SoundBase.h"
#include "VidaCrashTrail.h"

namespace {
constexpr EVeinType OrderedVeins[3] = {
    EVeinType::Cefalica, EVeinType::MedianaCubital, EVeinType::Basilica};

int32 VeinToIdx(EVeinType Vein) {
  for (int32 i = 0; i < 3; ++i) {
    if (OrderedVeins[i] == Vein) {
      return i;
    }
  }
  return 1;
}

bool IsPalpationHandComponent(const USceneComponent *Comp) {
  if (!Comp) {
    return false;
  }
  if (Comp->ComponentHasTag(TEXT("LeftHand")) ||
      Comp->ComponentHasTag(TEXT("RightHand"))) {
    return true;
  }
  const FString NameLower = Comp->GetName().ToLower();
  return NameLower.Contains(TEXT("hand")) || NameLower.Contains(TEXT("poke")) ||
         NameLower.Contains(TEXT("finger")) ||
         NameLower.Contains(TEXT("motioncontroller"));
}
} // namespace

AVeinPalpationStation::AVeinPalpationStation() {
  PrimaryActorTick.bCanEverTick = true;

  USceneComponent *Root =
      CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
  RootComponent = Root;

  PromptText =
      CreateDefaultSubobject<UTextRenderComponent>(TEXT("PromptText"));
  PromptText->SetupAttachment(Root);
  PromptText->SetHorizontalAlignment(EHTA_Center);
  PromptText->SetVerticalAlignment(EVRTA_TextCenter);
  PromptText->SetWorldSize(2.0f);
  PromptText->SetTextRenderColor(FColor(120, 230, 255));

  ClinicalDetailText =
      CreateDefaultSubobject<UTextRenderComponent>(TEXT("ClinicalDetailText"));
  ClinicalDetailText->SetupAttachment(Root);
  ClinicalDetailText->SetHorizontalAlignment(EHTA_Center);
  ClinicalDetailText->SetVerticalAlignment(EVRTA_TextCenter);
  ClinicalDetailText->SetWorldSize(1.65f);
  ClinicalDetailText->SetTextRenderColor(FColor(220, 245, 255));
}

void AVeinPalpationStation::BeginPlay() {
  Super::BeginPlay();

  TouchSound = LoadObject<USoundBase>(
      nullptr, TEXT("/Game/StarterContent/Audio/Light01.Light01"));
  EnsureVeinMarkers();
  HideAllMarkers();

  if (CurrentPhase == EVeinPalpationPhase::Idle) {
    SetActorHiddenInGame(true);
    if (PromptText) {
      PromptText->SetVisibility(false);
    }
    if (ClinicalDetailText) {
      ClinicalDetailText->SetVisibility(false);
    }
  }
}

void AVeinPalpationStation::EndPlay(const EEndPlayReason::Type EndPlayReason) {
  HideAllMarkers();
  Super::EndPlay(EndPlayReason);
}

AVeinPalpationStation *
AVeinPalpationStation::GetOrSpawnStation(const UObject *WorldContextObject) {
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
    return Cast<AVeinPalpationStation>(Existing);
  }

  FActorSpawnParameters Params;
  Params.SpawnCollisionHandlingOverride =
      ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
  return World->SpawnActor<AVeinPalpationStation>(
      StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, Params);
}

void AVeinPalpationStation::EnsureVeinMarkers() {
  if (VeinMarkerMeshes.Num() > 0) {
    return;
  }

  UStaticMesh *SphereMesh = LoadObject<UStaticMesh>(
      nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
  UMaterialInterface *BaseMat = LoadObject<UMaterialInterface>(
      nullptr,
      TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));

  for (int32 i = 0; i < 3; ++i) {
    UMaterialInstanceDynamic *Mat =
        BaseMat ? UMaterialInstanceDynamic::Create(BaseMat, this) : nullptr;
    if (Mat) {
      Mat->SetVectorParameterValue(
          TEXT("Color"), FLinearColor(0.20f, 0.85f, 1.0f, 1.0f));
    }
    VeinMarkerMats.Add(Mat);

    const FName MarkerName(*FString::Printf(TEXT("VeinPalpMarker_%d"), i));
    UStaticMeshComponent *Marker =
        NewObject<UStaticMeshComponent>(this, MarkerName);
    if (Marker) {
      Marker->SetupAttachment(RootComponent);
      Marker->SetCollisionEnabled(ECollisionEnabled::NoCollision);
      Marker->SetCastShadow(false);
      if (SphereMesh) {
        Marker->SetStaticMesh(SphereMesh);
      }
      if (Mat) {
        Marker->SetMaterial(0, Mat);
      }
      Marker->RegisterComponent();
      Marker->SetVisibility(false);
      VeinMarkerMeshes.Add(Marker);
    }
  }
}

void AVeinPalpationStation::HideAllMarkers() {
  for (UStaticMeshComponent *M : VeinMarkerMeshes) {
    if (M) {
      M->SetVisibility(false);
    }
  }
}

void AVeinPalpationStation::PlaySoftFeedback(const FVector &WorldLoc,
                                             float Volume, float Pitch) const {
  if (TouchSound && !TouchSound->IsLooping()) {
    UGameplayStatics::PlaySoundAtLocation(this, TouchSound, WorldLoc, Volume,
                                          Pitch);
  }
}

void AVeinPalpationStation::ActivateStep(UPatientProcedureComponent *InProcComp) {
  VidaCrashTrail::Mark(TEXT("palpacao: iniciar"));
  EnsureVeinMarkers();
  ProcCompPtr = InProcComp;
  CurrentPhase = EVeinPalpationPhase::PalpateVeins;
  PalpatedVeins.Empty();
  bHasHoveredVein = false;
  HoverHoldTime = 0.0f;
  GraceTimer = 0.45f;
  HideTimer = -1.0f;
  bCompletionNotified = false;

  SetActorHiddenInGame(false);

  if (PromptText) {
    PromptText->SetTextRenderColor(FColor(120, 230, 255));
    PromptText->SetText(FText::FromString(
        TEXT("ETAPA 11 [EC]: PALPAR REDE VENOSA\nEncoste a ponta do dedo nas veias (0/2)")));
    PromptText->SetVisibility(true);
  }
  if (ClinicalDetailText) {
    ClinicalDetailText->SetTextRenderColor(FColor(210, 240, 255));
    ClinicalDetailText->SetText(FText::FromString(
        TEXT("Sinta calibre, elasticidade e profundidade")));
    ClinicalDetailText->SetVisibility(true);
  }

  UpdateMarkersVisual(0.0f);
  VidaCrashTrail::Mark(TEXT("palpacao: ativa"));
  UE_LOG(LogTemp, Warning,
         TEXT("VeinPalpationStation: Etapas 11 & 12 iniciadas - palpe as veias "
              "na fossa cubital."));
}

void AVeinPalpationStation::CompleteSelection(EVeinType ChosenVein) {
  UPatientProcedureComponent *Proc = ProcCompPtr.Get();
  if (!Proc) {
    return;
  }

  // Garante regra clínica da EERP-USP: se não palpou nenhuma veia antes de selecionar
  if (PalpatedVeins.Num() == 0) {
    Proc->LogClinicalError(
        11, EClinicalStepCriticality::EC,
        TEXT("Selecao da veia sem palpacao previa"),
        TEXT("E obrigatorio palpar o trajeto venoso antes de escolher a veia "
             "para confirmar calibre, profundidade e pulso arterial."));
  }

  if (ChosenVein == EVeinType::Basilica) {
    Proc->LogClinicalError(
        12, EClinicalStepCriticality::MC,
        TEXT("Escolha subotima da Veia Basilica havendo Mediana Cubital calibrosa"),
        TEXT("A veia basilica fica proxima a arteria braquial e nervo cutaneo "
             "antebraquial medial; priorizar a mediana cubital ou cefalica."));
  }

  Proc->SelectVein(ChosenVein);
  CurrentPhase = EVeinPalpationPhase::Completed;
  HideTimer = 1.6f;

  FVector VeinPos = GetActorLocation();
  FVector VeinNorm = FVector::UpVector;
  Proc->GetVeinWorldPoint(ChosenVein, VeinPos, VeinNorm);
  PlaySoftFeedback(VeinPos, 0.25f, ChosenVein == EVeinType::MedianaCubital ? 1.35f : 0.95f);

  const FVeinInfo *Info = Proc->Veins.Find(ChosenVein);
  if (PromptText) {
    if (ChosenVein == EVeinType::MedianaCubital) {
      PromptText->SetTextRenderColor(FColor(90, 255, 130));
      PromptText->SetText(FText::FromString(
          TEXT("MEDIANA CUBITAL SELECIONADA!\nOtima escolha (EERP-USP)")));
    } else if (ChosenVein == EVeinType::Cefalica) {
      PromptText->SetTextRenderColor(FColor(140, 235, 255));
      PromptText->SetText(FText::FromString(
          TEXT("CEFALICA SELECIONADA\nAtencao: tende a rolar na puncao")));
    } else {
      PromptText->SetTextRenderColor(FColor(255, 175, 70));
      PromptText->SetText(FText::FromString(
          TEXT("ALERTA [MC]: BASILICA\nRisco proximo a arteria/nervo")));
    }
  }
  if (ClinicalDetailText && Info) {
    ClinicalDetailText->SetText(FText::FromString(Info->ClinicalFeedback));
  }

  if (!bCompletionNotified) {
    bCompletionNotified = true;
    OnVeinPalpationCompleted.Broadcast(ChosenVein);
  }
}

void AVeinPalpationStation::ForceAdvanceDebug() {
  UPatientProcedureComponent *Proc = ProcCompPtr.Get();
  if (!Proc) {
    return;
  }

  if (CurrentPhase == EVeinPalpationPhase::PalpateVeins) {
    PalpatedVeins.Add(EVeinType::Cefalica);
    PalpatedVeins.Add(EVeinType::MedianaCubital);
    Proc->PalpateVein(EVeinType::Cefalica, 0.8f);
    Proc->PalpateVein(EVeinType::MedianaCubital, 0.95f);
    CurrentPhase = EVeinPalpationPhase::SelectVein;
    if (PromptText) {
      PromptText->SetTextRenderColor(FColor(110, 255, 190));
      PromptText->SetText(FText::FromString(
          TEXT("ETAPA 12 [MC]: SELECIONAR VEIA\nPince a melhor veia (Mediana Cubital)")));
    }
  } else if (CurrentPhase == EVeinPalpationPhase::SelectVein) {
    CompleteSelection(EVeinType::MedianaCubital);
  }
}

void AVeinPalpationStation::UpdateMarkersVisual(float DeltaTime) {
  UPatientProcedureComponent *Proc = ProcCompPtr.Get();
  if (!Proc) {
    return;
  }

  for (int32 i = 0; i < 3 && i < VeinMarkerMeshes.Num(); ++i) {
    UStaticMeshComponent *Marker = VeinMarkerMeshes[i];
    UMaterialInstanceDynamic *Mat =
        (i < VeinMarkerMats.Num()) ? VeinMarkerMats[i].Get() : nullptr;
    if (!Marker) {
      continue;
    }

    const EVeinType Vein = OrderedVeins[i];
    FVector VeinLoc, SurfNorm;
    if (!Proc->GetVeinWorldPoint(Vein, VeinLoc, SurfNorm)) {
      Marker->SetVisibility(false);
      continue;
    }

    const bool bPalpated = PalpatedVeins.Contains(Vein);
    const bool bHovered = (bHasHoveredVein && HoveredVein == Vein);
    const float Pulse = 1.0f + (bHovered ? 0.22f : 0.10f) *
                                   FMath::Sin(AnimTime * (bHovered ? 8.0f : 4.0f) + i);

    const FRotator Rot =
        FRotationMatrix::MakeFromXZ(SurfNorm, FVector::ForwardVector).Rotator();
    // Disco achatado discreto direto sobre a veia na textura da pele
    const float DiamCm = bHovered ? 0.013f : (bPalpated ? 0.0105f : 0.0095f);
    Marker->SetWorldLocationAndRotation(VeinLoc + SurfNorm * 0.22f, Rot);
    Marker->SetWorldScale3D(FVector(0.0035f, DiamCm * Pulse, DiamCm * Pulse));
    Marker->SetVisibility(true);

    if (Mat) {
      FLinearColor Col(0.20f, 0.80f, 1.0f, 1.0f); // Ciano pendente
      if (CurrentPhase == EVeinPalpationPhase::Completed &&
          Proc->SelectedVein == Vein) {
        Col = (Vein == EVeinType::MedianaCubital)
                  ? FLinearColor(0.15f, 1.0f, 0.40f, 1.0f)
                  : FLinearColor(1.0f, 0.55f, 0.15f, 1.0f);
      } else if (bHovered) {
        Col = FLinearColor(0.25f, 1.0f, 0.55f, 1.0f);
      } else if (bPalpated) {
        Col = (Vein == EVeinType::MedianaCubital)
                  ? FLinearColor(0.18f, 0.92f, 0.45f, 1.0f)
                  : FLinearColor(0.35f, 0.90f, 0.78f, 1.0f);
      }
      Mat->SetVectorParameterValue(TEXT("Color"), Col);
    }
  }
}

bool AVeinPalpationStation::FindClosestFingerToVeins(
    EVeinType &OutClosestVein, float &OutDistCm, bool &bOutPinching,
    bool &bOutHasPinch) const {
  OutDistCm = 999.0f;
  bOutPinching = false;
  bOutHasPinch = false;

  UPatientProcedureComponent *Proc = ProcCompPtr.Get();
  const APawn *Pawn = UGameplayStatics::GetPlayerPawn(GetWorld(), 0);
  if (!Proc || !Pawn) {
    return false;
  }

  FVector VeinPos[3];
  FVector VeinNorm[3];
  for (int32 i = 0; i < 3; ++i) {
    if (!Proc->GetVeinWorldPoint(OrderedVeins[i], VeinPos[i], VeinNorm[i])) {
      return false;
    }
  }

  bool bAnyMatched = false;
  TInlineComponentArray<USceneComponent *> Scenes(Pawn);
  for (const USceneComponent *Scene : Scenes) {
    if (!IsPalpationHandComponent(Scene)) {
      continue;
    }

    FVector FingerPos = Scene->GetComponentLocation();
    bool bHandPinching = false;
    bool bHandHasPinch = false;

    if (const USkinnedMeshComponent *Skinned =
            Cast<USkinnedMeshComponent>(Scene)) {
      if (!Skinned->IsVisible() || Skinned->GetNumBones() == 0) {
        continue;
      }
      const FTransform ToWorld = Skinned->GetComponentTransform();
      int32 IndexTipIdx = INDEX_NONE;
      int32 MiddleTipIdx = INDEX_NONE;
      int32 ThumbTipIdx = INDEX_NONE;

      for (int32 Bone = 0; Bone < Skinned->GetNumBones(); ++Bone) {
        const FString BName = Skinned->GetBoneName(Bone).ToString().ToLower();
        const bool bTip = BName.Contains(TEXT("tip")) ||
                          BName.Contains(TEXT("3")) ||
                          BName.Contains(TEXT("distal"));
        if (!bTip) {
          continue;
        }
        if (BName.Contains(TEXT("index"))) {
          IndexTipIdx = Bone;
        } else if (BName.Contains(TEXT("middle"))) {
          MiddleTipIdx = Bone;
        } else if (BName.Contains(TEXT("thumb"))) {
          ThumbTipIdx = Bone;
        }
      }

      if (IndexTipIdx != INDEX_NONE) {
        const FVector IndexPos =
            Skinned->GetBoneTransform(IndexTipIdx, ToWorld).GetLocation();
        if (MiddleTipIdx != INDEX_NONE) {
          const FVector MiddlePos =
              Skinned->GetBoneTransform(MiddleTipIdx, ToWorld).GetLocation();
          FingerPos = FMath::Lerp(IndexPos, MiddlePos, 0.35f);
        } else {
          FingerPos = IndexPos;
        }
        if (ThumbTipIdx != INDEX_NONE) {
          const FVector ThumbPos =
              Skinned->GetBoneTransform(ThumbTipIdx, ToWorld).GetLocation();
          const float PinchDist = FVector::Dist(ThumbPos, IndexPos);
          bHandHasPinch = true;
          bHandPinching = (PinchDist <= PinchThresholdCm);
        }
      }
    }

    for (int32 i = 0; i < 3; ++i) {
      const float D = FVector::Dist(FingerPos, VeinPos[i]);
      if (D <= VeinTouchRadiusCm && D < OutDistCm) {
        OutDistCm = D;
        OutClosestVein = OrderedVeins[i];
        bOutPinching = bHandPinching;
        bOutHasPinch = bHandHasPinch;
        bAnyMatched = true;
      }
    }
  }
  return bAnyMatched;
}

void AVeinPalpationStation::Tick(float DeltaTime) {
  Super::Tick(DeltaTime);

  AnimTime += DeltaTime;
  if (GraceTimer > 0.0f) {
    GraceTimer -= DeltaTime;
  }

  UPatientProcedureComponent *Proc = ProcCompPtr.Get();
  if (!Proc) {
    return;
  }

  FVector AnchorPos = GetActorLocation();
  FVector AnchorNorm = FVector::UpVector;
  if (Proc->GetVeinWorldPoint(EVeinType::MedianaCubital, AnchorPos,
                              AnchorNorm)) {
    SetActorLocation(AnchorPos);
    if (PromptText) {
      PromptText->SetWorldLocation(AnchorPos + AnchorNorm * 5.0f +
                                   FVector(0.0f, 0.0f, 15.0f));
      OrientBillboardText(PromptText);
    }
    if (ClinicalDetailText) {
      ClinicalDetailText->SetWorldLocation(AnchorPos + AnchorNorm * 5.0f +
                                           FVector(0.0f, 0.0f, 10.5f));
      OrientBillboardText(ClinicalDetailText);
    }
  }

  if (HideTimer > 0.0f) {
    HideTimer -= DeltaTime;
    UpdateMarkersVisual(DeltaTime);
    if (HideTimer <= 0.0f) {
      HideTimer = -1.0f;
      CurrentPhase = EVeinPalpationPhase::Idle;
      HideAllMarkers();
      if (PromptText) {
        PromptText->SetVisibility(false);
      }
      if (ClinicalDetailText) {
        ClinicalDetailText->SetVisibility(false);
      }
      SetActorHiddenInGame(true);
    }
    return;
  }

  if (CurrentPhase == EVeinPalpationPhase::Idle ||
      CurrentPhase == EVeinPalpationPhase::Completed) {
    return;
  }

  if (APlayerController *PC =
          UGameplayStatics::GetPlayerController(GetWorld(), 0)) {
    if (PC->WasInputKeyJustPressed(EKeys::T)) {
      ForceAdvanceDebug();
      return;
    }
  }

  if (GraceTimer <= 0.0f) {
    EVeinType ClosestVein = EVeinType::MedianaCubital;
    float DistCm = 999.0f;
    bool bPinching = false;
    bool bHasPinch = false;

    if (FindClosestFingerToVeins(ClosestVein, DistCm, bPinching, bHasPinch)) {
      if (!bHasHoveredVein || HoveredVein != ClosestVein) {
        bHasHoveredVein = true;
        HoveredVein = ClosestVein;
        HoverHoldTime = 0.0f;
      }
      HoverHoldTime += DeltaTime;

      const FVeinInfo *Info = Proc->Veins.Find(ClosestVein);
      if (CurrentPhase == EVeinPalpationPhase::PalpateVeins) {
        const bool bAlreadyPalpated = PalpatedVeins.Contains(ClosestVein);
        if (!bAlreadyPalpated && HoverHoldTime >= 0.45f) {
          PalpatedVeins.Add(ClosestVein);
          Proc->PalpateVein(ClosestVein, 0.85f);

          FVector VPos, VNorm;
          if (Proc->GetVeinWorldPoint(ClosestVein, VPos, VNorm)) {
            PlaySoftFeedback(VPos, 0.20f, 1.25f);
          }

          if (ClinicalDetailText && Info) {
            ClinicalDetailText->SetTextRenderColor(
                Info->bIsOptimal ? FColor(100, 255, 145)
                                 : (ClosestVein == EVeinType::Basilica
                                        ? FColor(255, 185, 80)
                                        : FColor(150, 235, 255)));
            ClinicalDetailText->SetText(FText::FromString(FString::Printf(
                TEXT("%s (%.1fmm - Elastic. %.0f%%)\n%s"), *Info->Name,
                Info->CaliberMM, Info->Elasticity * 100.0f,
                *Info->ClinicalFeedback)));
          }

          if (PalpatedVeins.Num() >= 2) {
            CurrentPhase = EVeinPalpationPhase::SelectVein;
            HoverHoldTime = 0.0f;
            GraceTimer = 0.35f;
            if (PromptText) {
              PromptText->SetTextRenderColor(FColor(110, 255, 190));
              PromptText->SetText(FText::FromString(
                  TEXT("ETAPA 12 [MC]: SELECIONAR VEIA\nPince a melhor veia (Mediana Cubital)")));
            }
          } else if (PromptText) {
            PromptText->SetText(FText::FromString(FString::Printf(
                TEXT("ETAPA 11 [EC]: PALPACAO (%d/2)\nPalpe outra veia para comparar ou pince para escolher"),
                PalpatedVeins.Num())));
          }
        } else if (bAlreadyPalpated && PalpatedVeins.Num() >= 1 && bPinching &&
                   HoverHoldTime >= 0.25f) {
          CompleteSelection(ClosestVein);
          return;
        }
      } else if (CurrentPhase == EVeinPalpationPhase::SelectVein) {
        if (ClinicalDetailText && Info) {
          ClinicalDetailText->SetText(FText::FromString(FString::Printf(
              TEXT("Selecionar: %s? Pince ou segure (%.0f%%)"), *Info->Name,
              FMath::Clamp(HoverHoldTime / 0.90f, 0.0f, 1.0f) * 100.0f)));
        }

        const bool bPinchConfirm = (bHasPinch && bPinching && HoverHoldTime >= 0.22f);
        const bool bHoldConfirm = (HoverHoldTime >= 0.90f);
        if (bPinchConfirm || bHoldConfirm) {
          CompleteSelection(ClosestVein);
          return;
        }
      }
    } else {
      bHasHoveredVein = false;
      HoverHoldTime = 0.0f;
    }
  }

  UpdateMarkersVisual(DeltaTime);
}

void AVeinPalpationStation::OrientBillboardText(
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
