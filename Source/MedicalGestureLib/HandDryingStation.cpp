#include "HandDryingStation.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/AudioComponent.h"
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
#include "Sound/SoundBase.h"
#include "UObject/ConstructorHelpers.h"

namespace {
enum class EDetectedHandSide : uint8 { None, Left, Right };

// O som do papel é um vento gravado em loop: sem o fade-out ele nunca para, e
// cada novo disparo empilha mais uma cópia tocando para sempre.
void PlayPaperRustle(const UObject *WorldContext, USoundBase *Sound,
                     const FVector &Location, float Volume, float Pitch) {
  constexpr float RustleSeconds = 0.4f;
  if (UAudioComponent *Rustle = UGameplayStatics::SpawnSoundAtLocation(
          WorldContext, Sound, Location, FRotator::ZeroRotator, Volume,
          Pitch)) {
    Rustle->FadeOut(RustleSeconds, 0.0f);
  }
}

EDetectedHandSide CheckSingleHandComp(const USceneComponent *Target) {
  if (!Target) {
    return EDetectedHandSide::None;
  }
  if (Target->ComponentHasTag(TEXT("LeftHand"))) {
    return EDetectedHandSide::Left;
  }
  if (Target->ComponentHasTag(TEXT("RightHand"))) {
    return EDetectedHandSide::Right;
  }

  const FString NameLower = Target->GetName().ToLower();
  const bool bLooksLikeHand = NameLower.Contains(TEXT("hand")) ||
                              NameLower.Contains(TEXT("poke")) ||
                              NameLower.Contains(TEXT("finger")) ||
                              NameLower.Contains(TEXT("motioncontroller"));
  if (!bLooksLikeHand) {
    return EDetectedHandSide::None;
  }

  if (NameLower.Contains(TEXT("left")) || NameLower.EndsWith(TEXT("_l")) ||
      NameLower.Contains(TEXT("_l_"))) {
    return EDetectedHandSide::Left;
  }
  if (NameLower.Contains(TEXT("right")) || NameLower.EndsWith(TEXT("_r")) ||
      NameLower.Contains(TEXT("_r_"))) {
    return EDetectedHandSide::Right;
  }
  return EDetectedHandSide::None;
}

EDetectedHandSide ClassifyHandSide(const USceneComponent *Comp) {
  if (!Comp) {
    return EDetectedHandSide::None;
  }
  if (const EDetectedHandSide DirectSide = CheckSingleHandComp(Comp);
      DirectSide != EDetectedHandSide::None) {
    return DirectSide;
  }
  return CheckSingleHandComp(Comp->GetAttachParent());
}

void ComputeMeshOrientationAndScale(const UStaticMesh *Mesh, float TargetSpanCm,
                                    bool bOrientVerticalFront,
                                    bool bHangFromTop, FVector &OutScale,
                                    FVector &OutOffset, FRotator &OutRot) {
  if (!Mesh) {
    return;
  }
  const FBox Box = Mesh->GetBoundingBox();
  const FVector Size = Box.GetSize();
  const FVector Center = Box.GetCenter();
  const float MaxDim = FMath::Max3(Size.X, Size.Y, Size.Z);
  if (MaxDim <= KINDA_SMALL_NUMBER) {
    return;
  }

  const float UniScale = TargetSpanCm / MaxDim;
  OutScale = FVector(UniScale);

  // Descobre o eixo mais fino (espessura da folha) para orientar corretamente
  const int32 ThinAxis = (Size.X <= Size.Y && Size.X <= Size.Z)
                             ? 0
                             : ((Size.Y <= Size.Z) ? 1 : 2);

  if (bOrientVerticalFront) {
    // Folha pendente no dispenser: espessura em Local X (frente), largura em Y,
    // altura em Z
    if (ThinAxis == 2) {
      // Malha horizontal (espessura em Z): gira Pitch=90 para ficar vertical
      OutRot = FRotator(90.0f, 0.0f, 0.0f);
    } else if (ThinAxis == 1) {
      OutRot = FRotator(0.0f, 90.0f, 0.0f);
    } else {
      OutRot = FRotator::ZeroRotator;
    }
  } else {
    // Folha nas mãos: espessura em Local Z (achatada entre palmas)
    if (ThinAxis == 0) {
      OutRot = FRotator(90.0f, 0.0f, 0.0f);
    } else if (ThinAxis == 1) {
      OutRot = FRotator(0.0f, 0.0f, 90.0f);
    } else {
      OutRot = FRotator::ZeroRotator;
    }
  }

  const FVector ScaledCenter = OutRot.RotateVector(Center * UniScale);
  const FVector ScaledMin = OutRot.RotateVector(Box.Min * UniScale);
  const FVector ScaledMax = OutRot.RotateVector(Box.Max * UniScale);
  const float TopZ = FMath::Max(ScaledMin.Z, ScaledMax.Z);

  if (bHangFromTop) {
    OutOffset = FVector(-ScaledCenter.X, -ScaledCenter.Y, -TopZ);
  } else {
    OutOffset = -ScaledCenter;
  }
}
} // namespace

AHandDryingStation::AHandDryingStation() {
  PrimaryActorTick.bCanEverTick = true;

  USceneComponent *Root =
      CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
  RootComponent = Root;

  DryingTrigger =
      CreateDefaultSubobject<USphereComponent>(TEXT("DryingTrigger"));
  DryingTrigger->SetupAttachment(Root);
  DryingTrigger->SetSphereRadius(22.0f);
  DryingTrigger->SetCollisionProfileName(TEXT("OverlapAll"));
  DryingTrigger->SetGenerateOverlapEvents(true);

  GuideSphereMesh =
      CreateDefaultSubobject<UStaticMeshComponent>(TEXT("GuideSphereMesh"));
  GuideSphereMesh->SetupAttachment(Root);
  GuideSphereMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
  GuideSphereMesh->SetRelativeScale3D(FVector(0.24f));

  static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereAsset(
      TEXT("/Engine/BasicShapes/Sphere.Sphere"));
  UStaticMesh *SphereObj = SphereAsset.Succeeded() ? SphereAsset.Object : nullptr;
  if (SphereObj) {
    GuideSphereMesh->SetStaticMesh(SphereObj);
  }

  static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeAsset(
      TEXT("/Engine/BasicShapes/Cube.Cube"));
  UStaticMesh *CubeObj = CubeAsset.Succeeded() ? CubeAsset.Object : nullptr;

  static ConstructorHelpers::FObjectFinder<UMaterialInterface> BasicMat(
      TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
  UMaterialInterface *BasicMatObj =
      BasicMat.Succeeded() ? BasicMat.Object : nullptr;

  if (BasicMatObj) {
    GuideSphereMesh->SetMaterial(0, BasicMatObj);
  }

  static ConstructorHelpers::FObjectFinder<UMaterialInterface> GizmoMat(
      TEXT("/Engine/VREditor/TransformGizmo/"
           "TransformGizmoMaterial.TransformGizmoMaterial"));
  UMaterialInterface *DropletBaseMat =
      GizmoMat.Succeeded() ? GizmoMat.Object.Get() : BasicMatObj;
  if (GizmoMat.Succeeded()) {
    GuideSphereMesh->SetMaterial(0, GizmoMat.Object);
  }

  DispenserPaperRoot =
      CreateDefaultSubobject<USceneComponent>(TEXT("DispenserPaperRoot"));
  DispenserPaperRoot->SetupAttachment(Root);

  DispenserSheetMesh =
      CreateDefaultSubobject<UStaticMeshComponent>(TEXT("DispenserSheetMesh"));
  DispenserSheetMesh->SetupAttachment(DispenserPaperRoot);
  DispenserSheetMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
  DispenserSheetMesh->SetCastShadow(false);
  DispenserSheetMesh->SetRelativeScale3D(DispenserSheetBaseScale);
  DispenserSheetMesh->SetRelativeLocation(DispenserSheetBaseOffset);
  if (CubeObj) {
    DispenserSheetMesh->SetStaticMesh(CubeObj);
  }
  if (BasicMatObj) {
    DispenserSheetMesh->SetMaterial(0, BasicMatObj);
  }

  HandTowelRoot =
      CreateDefaultSubobject<USceneComponent>(TEXT("HandTowelRoot"));
  HandTowelRoot->SetupAttachment(Root);

  HandTowelSheetMesh =
      CreateDefaultSubobject<UStaticMeshComponent>(TEXT("HandTowelSheetMesh"));
  HandTowelSheetMesh->SetupAttachment(HandTowelRoot);
  HandTowelSheetMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
  HandTowelSheetMesh->SetCastShadow(false);
  HandTowelSheetMesh->SetRelativeScale3D(HandTowelBaseScale);
  HandTowelSheetMesh->SetRelativeLocation(FVector::ZeroVector);
  if (CubeObj) {
    HandTowelSheetMesh->SetStaticMesh(CubeObj);
  }
  if (BasicMatObj) {
    HandTowelSheetMesh->SetMaterial(0, BasicMatObj);
  }

  CreateWaterDroplets(SphereObj, DropletBaseMat);

  PromptText =
      CreateDefaultSubobject<UTextRenderComponent>(TEXT("PromptText"));
  PromptText->SetupAttachment(Root);
  PromptText->SetRelativeLocation(FVector(0.0f, 0.0f, 15.0f));
  PromptText->SetHorizontalAlignment(EHTA_Center);
  PromptText->SetVerticalAlignment(EVRTA_TextCenter);
  PromptText->SetWorldSize(2.6f);
  PromptText->SetTextRenderColor(FColor(120, 230, 255));
}

void AHandDryingStation::CreateWaterDroplets(UStaticMesh *SphereObj,
                                             UMaterialInterface *DropletMat) {
  auto MakeGroup = [&](const TCHAR *Prefix,
                       TArray<TObjectPtr<UStaticMeshComponent>> &OutArray) {
    for (int32 i = 0; i < 4; ++i) {
      const FName CompName(*FString::Printf(TEXT("%s_%d"), Prefix, i));
      UStaticMeshComponent *Drop = CreateDefaultSubobject<UStaticMeshComponent>(
          CompName);
      Drop->SetupAttachment(RootComponent);
      Drop->SetCollisionEnabled(ECollisionEnabled::NoCollision);
      Drop->SetCastShadow(false);
      Drop->SetRelativeScale3D(FVector(0.015f));
      if (SphereObj) {
        Drop->SetStaticMesh(SphereObj);
      }
      if (DropletMat) {
        Drop->SetMaterial(0, DropletMat);
      }
      OutArray.Add(Drop);
    }
  };

  MakeGroup(TEXT("LeftDrop"), LeftHandDroplets);
  MakeGroup(TEXT("RightDrop"), RightHandDroplets);
}

void AHandDryingStation::ConfigurePaperMeshes() {
  if (UStaticMesh *PaperObj = LoadObject<UStaticMesh>(
          nullptr, TEXT("/Game/RefAssets/VIDAEnfermagem/Environment/Clinic/"
                        "paperTowel/PaperTowel.PaperTowel"))) {
    ComputeMeshOrientationAndScale(PaperObj, 17.5f, true, true,
                                   DispenserSheetBaseScale,
                                   DispenserSheetBaseOffset,
                                   DispenserSheetBaseRot);
    ComputeMeshOrientationAndScale(PaperObj, 16.5f, false, false,
                                   HandTowelBaseScale, HandTowelBaseOffset,
                                   HandTowelBaseRot);

    if (DispenserSheetMesh) {
      DispenserSheetMesh->SetStaticMesh(PaperObj);
      DispenserSheetMesh->SetRelativeScale3D(DispenserSheetBaseScale);
      DispenserSheetMesh->SetRelativeLocation(DispenserSheetBaseOffset);
      DispenserSheetMesh->SetRelativeRotation(DispenserSheetBaseRot);
    }
    if (HandTowelSheetMesh) {
      HandTowelSheetMesh->SetStaticMesh(PaperObj);
      HandTowelSheetMesh->SetRelativeScale3D(HandTowelBaseScale);
      HandTowelSheetMesh->SetRelativeLocation(HandTowelBaseOffset);
      HandTowelSheetMesh->SetRelativeRotation(HandTowelBaseRot);
    }

    UE_LOG(LogTemp, Warning,
           TEXT("HandDryingStation: Malha detalhada PaperTowel carregada "
                "(DispenserScale=%s, HandScale=%s)."),
           *DispenserSheetBaseScale.ToString(),
           *HandTowelBaseScale.ToString());
  }

  UMaterialInterface *MatToUse = PaperMaterial.Get();
  if (!MatToUse && DispenserSheetMesh) {
    if (UMaterialInterface *BasicMat = LoadObject<UMaterialInterface>(
            nullptr,
            TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"))) {
      PaperMaterial = UMaterialInstanceDynamic::Create(BasicMat, this);
      if (PaperMaterial) {
        PaperMaterial->SetVectorParameterValue(
            TEXT("Color"), FLinearColor(0.97f, 0.94f, 0.85f, 1.0f));
        MatToUse = PaperMaterial.Get();
      }
    }
  }

  auto ApplyPaperMat = [&](UStaticMeshComponent *MeshComp) {
    if (!MeshComp || !MatToUse) {
      return;
    }
    const int32 NumMats = FMath::Max(1, MeshComp->GetNumMaterials());
    for (int32 Slot = 0; Slot < NumMats; ++Slot) {
      MeshComp->SetMaterial(Slot, MatToUse);
    }
  };

  ApplyPaperMat(DispenserSheetMesh);
  ApplyPaperMat(HandTowelSheetMesh);
}

void AHandDryingStation::BeginPlay() {
  Super::BeginPlay();

  if (GuideSphereMesh && GuideSphereMesh->GetMaterial(0)) {
    GuideMaterial = GuideSphereMesh->CreateDynamicMaterialInstance(0);
    if (GuideMaterial) {
      const FLinearColor InitColor(0.10f, 0.72f, 0.95f, 0.45f);
      GuideMaterial->SetVectorParameterValue(TEXT("Color"), InitColor);
      GuideMaterial->SetVectorParameterValue(TEXT("GizmoColor"), InitColor);
    }
  }

  if (DispenserSheetMesh && DispenserSheetMesh->GetMaterial(0)) {
    PaperMaterial = DispenserSheetMesh->CreateDynamicMaterialInstance(0);
    if (PaperMaterial) {
      PaperMaterial->SetVectorParameterValue(
          TEXT("Color"), FLinearColor(0.97f, 0.94f, 0.85f, 1.0f));
    }
  }

  if (LeftHandDroplets.Num() > 0 && LeftHandDroplets[0] &&
      LeftHandDroplets[0]->GetMaterial(0)) {
    DropletMaterial = LeftHandDroplets[0]->CreateDynamicMaterialInstance(0);
    if (DropletMaterial) {
      const FLinearColor DropColor(0.35f, 0.82f, 1.0f, 0.75f);
      DropletMaterial->SetVectorParameterValue(TEXT("Color"), DropColor);
      DropletMaterial->SetVectorParameterValue(TEXT("GizmoColor"), DropColor);
      for (UStaticMeshComponent *Drop : LeftHandDroplets) {
        if (Drop) {
          Drop->SetMaterial(0, DropletMaterial);
        }
      }
      for (UStaticMeshComponent *Drop : RightHandDroplets) {
        if (Drop) {
          Drop->SetMaterial(0, DropletMaterial);
        }
      }
    }
  }

  if (!PaperRustleSound) {
    PaperRustleSound = LoadObject<USoundBase>(
        nullptr, TEXT("/Game/StarterContent/Audio/Starter_Wind06.Starter_Wind06"));
  }

  ConfigurePaperMeshes();

  if (ResolveDispenserPlacement(DispenserSlotLocation, DispenserForwardDir)) {
    BaseLocation = DispenserSlotLocation +
                   DispenserForwardDir * SlotForwardOffsetCm +
                   FVector(0.0f, 0.0f, SlotVerticalOffsetCm);
    SetActorLocation(BaseLocation);
    bHasResolvedAnchor = true;
  } else {
    BaseLocation = GetActorLocation();
    DispenserSlotLocation = BaseLocation + FVector(0.0f, 0.0f, 9.0f);
  }

  if (!bIsActive && !bCompleted) {
    ResetDryingStep();
  }
}

void AHandDryingStation::EndPlay(const EEndPlayReason::Type EndPlayReason) {
  DestroyNativeBubble();
  Super::EndPlay(EndPlayReason);
}

AHandDryingStation *
AHandDryingStation::GetOrSpawnStation(const UObject *WorldContextObject) {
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
    return Cast<AHandDryingStation>(Existing);
  }

  FActorSpawnParameters Params;
  Params.SpawnCollisionHandlingOverride =
      ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
  return World->SpawnActor<AHandDryingStation>(
      StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, Params);
}

void AHandDryingStation::ActivateDryingStep(bool bFromStoryBlueprint) {
  if (bFromStoryBlueprint) {
    bActivatedByBlueprintStep = true;
  }

  if (ResolveDispenserPlacement(DispenserSlotLocation, DispenserForwardDir)) {
    BaseLocation = DispenserSlotLocation +
                   DispenserForwardDir * SlotForwardOffsetCm +
                   FVector(0.0f, 0.0f, SlotVerticalOffsetCm);
    SetActorLocation(BaseLocation);
    bHasResolvedAnchor = true;
  }

  bIsActive = true;
  bCompleted = false;
  bPaperPulledFromDispenser = false;
  bCarrierIsLeftHand = false;
  bLeftHandDried = false;
  bRightHandDried = false;
  LeftDryTime = 0.0f;
  RightDryTime = 0.0f;
  GraceTimer = 0.35f;
  AnimTime = 0.0f;
  PullTransitionAlpha = 0.0f;
  PullTimestamp = 0.0f;
  RustleCooldown = 0.0f;
  HideAfterCompletionTimer = -1.0f;

  SetActorHiddenInGame(false);
  SetActorEnableCollision(true);
  if (DryingTrigger) {
    DryingTrigger->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
  }

  SpawnNativeBubble();

  if (DispenserPaperRoot) {
    DispenserPaperRoot->SetVisibility(true, true);
    DispenserPaperRoot->SetWorldLocation(DispenserSlotLocation);
    DispenserPaperRoot->SetWorldRotation(DispenserForwardDir.Rotation());
  }
  if (DispenserSheetMesh) {
    DispenserSheetMesh->SetRelativeScale3D(DispenserSheetBaseScale);
    DispenserSheetMesh->SetRelativeLocation(DispenserSheetBaseOffset);
    DispenserSheetMesh->SetRelativeRotation(DispenserSheetBaseRot);
  }
  if (HandTowelRoot) {
    HandTowelRoot->SetVisibility(false, true);
    HandTowelRoot->SetWorldScale3D(FVector::OneVector);
    HandTowelRoot->SetWorldLocation(DispenserSlotLocation +
                                    FVector(0.0f, 0.0f, -8.0f));
  }
  if (PromptText) {
    PromptText->SetRelativeLocation(
        DispenserForwardDir * 6.0f + FVector(0.0f, 0.0f, 15.0f));
    PromptText->SetVisibility(true);
    PromptText->SetTextRenderColor(FColor(120, 230, 255));
    PromptText->SetText(
        FText::FromString(TEXT("SECAR AS MAOS\nPuxe o papel do dispenser")));
  }

  UpdateWaterDroplets(0.0f);

  UE_LOG(LogTemp, Warning,
         TEXT("HandDryingStation: Bolha e papel-toalha ativados em %s "
              "(fenda=%s, StoryBlueprint=%d)."),
         *GetActorLocation().ToString(), *DispenserSlotLocation.ToString(),
         bFromStoryBlueprint ? 1 : 0);
}

void AHandDryingStation::ResetDryingStep() {
  bIsActive = false;
  bCompleted = false;
  bPaperPulledFromDispenser = false;
  bLeftHandDried = false;
  bRightHandDried = false;
  LeftDryTime = 0.0f;
  RightDryTime = 0.0f;
  HideAfterCompletionTimer = -1.0f;

  HideWaterDroplets();
  DestroyNativeBubble();
  SetActorHiddenInGame(true);
  SetActorEnableCollision(false);
  if (DryingTrigger) {
    DryingTrigger->SetCollisionEnabled(ECollisionEnabled::NoCollision);
  }
}

void AHandDryingStation::ForceCompleteDrying() {
  if (!bCompleted) {
    bPaperPulledFromDispenser = true;
    CompleteDrying();
  }
}

void AHandDryingStation::SpawnNativeBubble() {
  DestroyNativeBubble();

  UWorld *World = GetWorld();
  if (!World) {
    return;
  }

  UClass *ActionBubbleClass = LoadClass<AActor>(
      nullptr,
      TEXT("/Game/Blueprints/Stories/UI/BP_ActionBubble.BP_ActionBubble_C"));
  if (!ActionBubbleClass) {
    if (GuideSphereMesh) {
      GuideSphereMesh->SetVisibility(true);
    }
    return;
  }

  FActorSpawnParameters Params;
  Params.SpawnCollisionHandlingOverride =
      ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

  AActor *Bubble = World->SpawnActor<AActor>(ActionBubbleClass, BaseLocation,
                                             FRotator::ZeroRotator, Params);
  if (!Bubble) {
    if (GuideSphereMesh) {
      GuideSphereMesh->SetVisibility(true);
    }
    return;
  }

  SpawnedNativeBubble = Bubble;
  Bubble->SetActorEnableCollision(false);
  Bubble->SetActorScale3D(FVector(0.36f));
  SetNativeBubbleState(TEXT("SetBubbleDefault"));

  if (GuideSphereMesh) {
    GuideSphereMesh->SetVisibility(false);
  }
}

void AHandDryingStation::DestroyNativeBubble() {
  if (SpawnedNativeBubble && IsValid(SpawnedNativeBubble)) {
    SpawnedNativeBubble->Destroy();
  }
  SpawnedNativeBubble = nullptr;
}

void AHandDryingStation::SetNativeBubbleState(FName FunctionName, bool bArg) {
  if (!SpawnedNativeBubble || !IsValid(SpawnedNativeBubble)) {
    return;
  }
  UFunction *Func = SpawnedNativeBubble->FindFunction(FunctionName);
  if (!Func) {
    return;
  }
  if (Func->ParmsSize == 0) {
    SpawnedNativeBubble->ProcessEvent(Func, nullptr);
    return;
  }

  TArray<uint8> Parms;
  Parms.SetNumZeroed(Func->ParmsSize);
  for (TFieldIterator<FProperty> PropIt(Func); PropIt; ++PropIt) {
    if (FBoolProperty *BoolProp = CastField<FBoolProperty>(*PropIt)) {
      if (PropIt->HasAnyPropertyFlags(CPF_Parm) &&
          !PropIt->HasAnyPropertyFlags(CPF_ReturnParm)) {
        BoolProp->SetPropertyValue_InContainer(Parms.GetData(), bArg);
      }
    }
  }
  SpawnedNativeBubble->ProcessEvent(Func, Parms.GetData());
}

void AHandDryingStation::Tick(float DeltaTime) {
  Super::Tick(DeltaTime);

  AnimTime += DeltaTime;
  if (RustleCooldown > 0.0f) {
    RustleCooldown -= DeltaTime;
  }

  if (HideAfterCompletionTimer > 0.0f) {
    HideAfterCompletionTimer -= DeltaTime;
    const float FadeFrac =
        FMath::Clamp(HideAfterCompletionTimer / 1.2f, 0.0f, 1.0f);
    if (HandTowelRoot && HandTowelRoot->IsVisible()) {
      // Dobra e solta o papel usado como se descartasse após enxugar
      HandTowelRoot->AddWorldOffset(FVector(0.0f, 0.0f, -26.0f * DeltaTime));
      HandTowelRoot->AddLocalRotation(FRotator(45.0f * DeltaTime,
                                               140.0f * DeltaTime,
                                               60.0f * DeltaTime));
      HandTowelRoot->SetWorldScale3D(
          FVector(FMath::Lerp(0.15f, 1.0f, FadeFrac)));
    }
    if (HideAfterCompletionTimer <= 0.0f) {
      HideAfterCompletionTimer = -1.0f;
      DestroyNativeBubble();
      HideWaterDroplets();
      SetActorHiddenInGame(true);
      SetActorEnableCollision(false);
    }
    return;
  }

  if (!bIsActive || bCompleted) {
    return;
  }

  if (!bHasResolvedAnchor) {
    if (ResolveDispenserPlacement(DispenserSlotLocation, DispenserForwardDir)) {
      BaseLocation = DispenserSlotLocation +
                     DispenserForwardDir * SlotForwardOffsetCm +
                     FVector(0.0f, 0.0f, SlotVerticalOffsetCm);
      SetActorLocation(BaseLocation);
      if (SpawnedNativeBubble && IsValid(SpawnedNativeBubble)) {
        SpawnedNativeBubble->SetActorLocation(BaseLocation);
      }
      bHasResolvedAnchor = true;
    }
  }

  if (GraceTimer > 0.0f) {
    GraceTimer -= DeltaTime;
    UpdateVisuals(DeltaTime, false, false);
    UpdateWaterDroplets(DeltaTime);
    return;
  }

  if (APlayerController *PC =
          UGameplayStatics::GetPlayerController(GetWorld(), 0)) {
    if (PC->WasInputKeyJustPressed(EKeys::K)) {
      ForceCompleteDrying();
      return;
    }
  }

  bool bLeftTouching = false;
  bool bRightTouching = false;
  DetectActiveHands(bLeftTouching, bRightTouching);

  if (!bPaperPulledFromDispenser && (bLeftTouching || bRightTouching)) {
    bPaperPulledFromDispenser = true;
    bCarrierIsLeftHand = bLeftTouching;
    PullTimestamp = AnimTime;
    SetNativeBubbleState(TEXT("SetBubbleRight"), true);

    if (HandTowelRoot) {
      HandTowelRoot->SetVisibility(true, true);
      HandTowelRoot->SetWorldScale3D(FVector(0.6f));
      HandTowelRoot->SetWorldLocation(DispenserSlotLocation +
                                      FVector(0.0f, 0.0f, -8.0f));
    }

    if (PaperRustleSound) {
      PlayPaperRustle(this, PaperRustleSound, DispenserSlotLocation, 0.18f,
                      1.65f);
      RustleCooldown = 0.65f;
    }

    UE_LOG(LogTemp, Warning,
           TEXT("HandDryingStation: Papel-toalha puxado pela mao %s."),
           bCarrierIsLeftHand ? TEXT("esquerda") : TEXT("direita"));
  }

  if (bLeftTouching && !bLeftHandDried) {
    LeftDryTime += DeltaTime;
    if (LeftDryTime >= RequiredDrySeconds) {
      bLeftHandDried = true;
      OnHandDried.Broadcast(true);
      UE_LOG(LogTemp, Warning, TEXT("HandDryingStation: Mao esquerda seca."));
    }
  }

  if (bRightTouching && !bRightHandDried) {
    RightDryTime += DeltaTime;
    if (RightDryTime >= RequiredDrySeconds) {
      bRightHandDried = true;
      OnHandDried.Broadcast(false);
      UE_LOG(LogTemp, Warning, TEXT("HandDryingStation: Mao direita seca."));
    }
  }

  if (bPaperPulledFromDispenser && (bLeftTouching || bRightTouching) &&
      RustleCooldown <= 0.0f && PaperRustleSound) {
    PlayPaperRustle(this, PaperRustleSound,
                    HandTowelRoot->GetComponentLocation(), 0.12f, 1.85f);
    RustleCooldown = 0.75f;
  }

  UpdateVisuals(DeltaTime, bLeftTouching, bRightTouching);
  UpdateWaterDroplets(DeltaTime);

  if (bLeftHandDried && bRightHandDried) {
    CompleteDrying();
  }
}

void AHandDryingStation::HideWaterDroplets() {
  for (UStaticMeshComponent *Drop : LeftHandDroplets) {
    if (Drop) {
      Drop->SetVisibility(false);
    }
  }
  for (UStaticMeshComponent *Drop : RightHandDroplets) {
    if (Drop) {
      Drop->SetVisibility(false);
    }
  }
}

void AHandDryingStation::UpdateWaterDroplets(float DeltaTime) {
  auto UpdateSide = [&](bool bLeft, float DryTime, bool bDone,
                        const TArray<TObjectPtr<UStaticMeshComponent>> &Drops) {
    FVector HandCenter;
    if (bDone || !GetHandCenterWorld(bLeft, HandCenter)) {
      for (UStaticMeshComponent *Drop : Drops) {
        if (Drop) {
          Drop->SetVisibility(false);
        }
      }
      return;
    }

    const float Remaining =
        1.0f - FMath::Clamp(DryTime / FMath::Max(0.1f, RequiredDrySeconds),
                            0.0f, 1.0f);
    const float DropScale = 0.015f * FMath::Sqrt(Remaining);

    for (int32 i = 0; i < Drops.Num(); ++i) {
      UStaticMeshComponent *Drop = Drops[i];
      if (!Drop) {
        continue;
      }
      if (Remaining <= 0.02f) {
        Drop->SetVisibility(false);
        continue;
      }

      const float Angle = (static_cast<float>(i) * 1.57f) + AnimTime * 2.2f;
      const float Radius = 4.2f + 1.2f * FMath::Sin(AnimTime * 4.0f + i);
      const float ZOff = FMath::Sin(AnimTime * 3.5f + i * 1.3f) * 2.2f;
      const FVector Offset(FMath::Cos(Angle) * Radius,
                           FMath::Sin(Angle) * Radius, ZOff);

      Drop->SetVisibility(true);
      Drop->SetWorldLocation(HandCenter + Offset);
      Drop->SetWorldScale3D(FVector(DropScale));
    }
  };

  UpdateSide(true, LeftDryTime, bLeftHandDried, LeftHandDroplets);
  UpdateSide(false, RightDryTime, bRightHandDried, RightHandDroplets);
}

bool AHandDryingStation::ResolveDispenserPlacement(
    FVector &OutSlotLocation, FVector &OutForwardDir) const {
  UWorld *World = GetWorld();
  if (!World) {
    return false;
  }

  TArray<AActor *> AllActors;
  UGameplayStatics::GetAllActorsOfClass(World, AActor::StaticClass(),
                                        AllActors);

  UStaticMeshComponent *DispenserMeshComp = nullptr;
  UStaticMeshComponent *DispenserFallbackComp = nullptr;
  FVector SinkLoc = FVector::ZeroVector;
  bool bHasSink = false;
  AActor *AnchorPaperFallback = nullptr;

  for (AActor *Act : AllActors) {
    if (!Act || Act == this) {
      continue;
    }

    const FString ActName = Act->GetName();
    if (!bHasSink && (ActName.Contains(TEXT("BP_Sink")) ||
                      ActName.Contains(TEXT("BP_Anchor_Water")) ||
                      ActName.Contains(TEXT("BP_Anchor_Sink")))) {
      SinkLoc = Act->GetActorLocation();
      bHasSink = true;
    }
    if (!AnchorPaperFallback && ActName.Contains(TEXT("BP_Anchor_Paper"))) {
      AnchorPaperFallback = Act;
    }

    if (!DispenserMeshComp && !ActName.Contains(TEXT("Soap"))) {
      TInlineComponentArray<UStaticMeshComponent *> MeshComps(Act);
      for (UStaticMeshComponent *MeshComp : MeshComps) {
        if (!MeshComp || !MeshComp->GetStaticMesh()) {
          continue;
        }
        const FString MeshName = MeshComp->GetStaticMesh()->GetName().ToLower();
        const FString MeshPath =
            MeshComp->GetStaticMesh()->GetPathName().ToLower();
        if (MeshName.Contains(TEXT("papeltoalhatext")) ||
            MeshName.Contains(TEXT("dispenser-p-papel")) ||
            MeshName.Contains(TEXT("premisse"))) {
          DispenserMeshComp = MeshComp;
          break;
        }
        if (!DispenserFallbackComp &&
            (MeshPath.Contains(TEXT("papertoweldispenser")) ||
             MeshName.Contains(TEXT("papeltoalha"))) &&
            !MeshName.Contains(TEXT("bobina"))) {
          DispenserFallbackComp = MeshComp;
        }
      }
    }
  }

  if (!DispenserMeshComp) {
    DispenserMeshComp = DispenserFallbackComp;
  }

  FVector RefOrigin = FVector::ZeroVector;
  if (DispenserMeshComp) {
    const FBoxSphereBounds Bounds = DispenserMeshComp->Bounds;
    RefOrigin = Bounds.Origin;
    OutSlotLocation =
        FVector(Bounds.Origin.X, Bounds.Origin.Y,
                Bounds.Origin.Z - Bounds.BoxExtent.Z);
    UE_LOG(LogTemp, Warning,
           TEXT("HandDryingStation: Dispenser '%s' (Mesh='%s') encontrado "
                "(Origin=%s, Extent=%s)."),
           *DispenserMeshComp->GetOwner()->GetName(),
           *DispenserMeshComp->GetStaticMesh()->GetName(),
           *Bounds.Origin.ToString(), *Bounds.BoxExtent.ToString());
  } else if (AnchorPaperFallback) {
    RefOrigin = AnchorPaperFallback->GetActorLocation();
    OutSlotLocation = RefOrigin + FVector(0.0f, 0.0f, 110.0f);
  } else if (bHasSink) {
    RefOrigin = SinkLoc;
    OutSlotLocation = SinkLoc + FVector(0.0f, 0.0f, 110.0f);
  } else {
    return false;
  }

  FVector ToFront = FVector::ZeroVector;
  if (bHasSink) {
    ToFront = SinkLoc - RefOrigin;
    ToFront.Z = 0.0f;
  }
  if (ToFront.SizeSquared2D() < 1.0f) {
    if (APlayerCameraManager *CamMgr =
            UGameplayStatics::GetPlayerCameraManager(World, 0)) {
      ToFront = CamMgr->GetCameraLocation() - RefOrigin;
      ToFront.Z = 0.0f;
    }
  }

  if (DispenserMeshComp) {
    const FBoxSphereBounds Bounds = DispenserMeshComp->Bounds;
    if (Bounds.BoxExtent.Y <= Bounds.BoxExtent.X) {
      OutForwardDir = (ToFront.Y >= 0.0f) ? FVector(0.0f, 1.0f, 0.0f)
                                          : FVector(0.0f, -1.0f, 0.0f);
    } else {
      OutForwardDir = (ToFront.X >= 0.0f) ? FVector(1.0f, 0.0f, 0.0f)
                                          : FVector(-1.0f, 0.0f, 0.0f);
    }
    const float FrontDepth = (Bounds.BoxExtent.Y <= Bounds.BoxExtent.X)
                                 ? Bounds.BoxExtent.Y
                                 : Bounds.BoxExtent.X;
    OutSlotLocation =
        FVector(Bounds.Origin.X, Bounds.Origin.Y,
                Bounds.Origin.Z - Bounds.BoxExtent.Z + 22.0f) +
        OutForwardDir * (FrontDepth * 0.60f);
  } else {
    OutForwardDir =
        ToFront.SizeSquared2D() > 1.0f ? ToFront.GetSafeNormal2D()
                                       : FVector(0.0f, 1.0f, 0.0f);
  }
  return true;
}

bool AHandDryingStation::GetHandCenterWorld(bool bLeftHand,
                                            FVector &OutCenter) const {
  const APawn *Pawn = UGameplayStatics::GetPlayerPawn(GetWorld(), 0);
  if (!Pawn) {
    return false;
  }

  const EDetectedHandSide WantedSide =
      bLeftHand ? EDetectedHandSide::Left : EDetectedHandSide::Right;

  TInlineComponentArray<USceneComponent *> Scenes(Pawn);
  for (const USceneComponent *Scene : Scenes) {
    if (ClassifyHandSide(Scene) != WantedSide) {
      continue;
    }

    if (const USkinnedMeshComponent *Skinned =
            Cast<USkinnedMeshComponent>(Scene)) {
      if (Skinned->IsVisible() && Skinned->GetNumBones() > 0) {
        const FTransform ToWorld = Skinned->GetComponentTransform();
        FVector Sum = FVector::ZeroVector;
        for (int32 Bone = 0; Bone < Skinned->GetNumBones(); ++Bone) {
          Sum += Skinned->GetBoneTransform(Bone, ToWorld).GetLocation();
        }
        OutCenter = Sum / static_cast<float>(Skinned->GetNumBones());
        return true;
      }
    } else {
      OutCenter = Scene->GetComponentLocation();
      return true;
    }
  }

  return false;
}

void AHandDryingStation::DetectActiveHands(bool &bOutLeftTouching,
                                           bool &bOutRightTouching) const {
  bOutLeftTouching = false;
  bOutRightTouching = false;

  if (DryingTrigger) {
    TArray<UPrimitiveComponent *> Overlapping;
    DryingTrigger->GetOverlappingComponents(Overlapping);
    for (const UPrimitiveComponent *Comp : Overlapping) {
      if (!Comp || Comp->GetOwner() == this) {
        continue;
      }
      const EDetectedHandSide Side = ClassifyHandSide(Comp);
      if (Side == EDetectedHandSide::Left) {
        bOutLeftTouching = true;
      } else if (Side == EDetectedHandSide::Right) {
        bOutRightTouching = true;
      }
    }
  }

  const APawn *Pawn = UGameplayStatics::GetPlayerPawn(GetWorld(), 0);
  if (!Pawn) {
    return;
  }

  const FVector TriggerCenter = DryingTrigger
                                    ? DryingTrigger->GetComponentLocation()
                                    : GetActorLocation();
  const FVector TowelCenter =
      (bPaperPulledFromDispenser && HandTowelRoot && HandTowelRoot->IsVisible())
          ? HandTowelRoot->GetComponentLocation()
          : TriggerCenter;
  const float MaxDistSq = FMath::Square(HandTouchDistanceCm);

  TInlineComponentArray<USceneComponent *> Scenes(Pawn);
  for (const USceneComponent *Scene : Scenes) {
    const EDetectedHandSide Side = ClassifyHandSide(Scene);
    if (Side == EDetectedHandSide::None) {
      continue;
    }
    if (Side == EDetectedHandSide::Left && bOutLeftTouching) {
      continue;
    }
    if (Side == EDetectedHandSide::Right && bOutRightTouching) {
      continue;
    }

    bool bNear = false;
    auto IsNearAnyTarget = [&](const FVector &Pt) {
      return FVector::DistSquared(Pt, TriggerCenter) <= MaxDistSq ||
             (bPaperPulledFromDispenser &&
              FVector::DistSquared(Pt, TowelCenter) <= MaxDistSq);
    };

    if (const USkinnedMeshComponent *Skinned =
            Cast<USkinnedMeshComponent>(Scene)) {
      if (Skinned->IsVisible() && Skinned->GetNumBones() > 0) {
        const FTransform ToWorld = Skinned->GetComponentTransform();
        for (int32 Bone = 0; Bone < Skinned->GetNumBones(); ++Bone) {
          if (IsNearAnyTarget(
                  Skinned->GetBoneTransform(Bone, ToWorld).GetLocation())) {
            bNear = true;
            break;
          }
        }
      }
    } else if (IsNearAnyTarget(Scene->GetComponentLocation())) {
      bNear = true;
    }

    if (bNear) {
      if (Side == EDetectedHandSide::Left) {
        bOutLeftTouching = true;
      } else {
        bOutRightTouching = true;
      }
    }
  }

  if (bPaperPulledFromDispenser) {
    FVector LeftCenter, RightCenter;
    if (GetHandCenterWorld(true, LeftCenter) &&
        GetHandCenterWorld(false, RightCenter)) {
      if (FVector::DistSquared(LeftCenter, RightCenter) <=
          FMath::Square(21.0f)) {
        bOutLeftTouching = true;
        bOutRightTouching = true;
      }
    }
  }
}

void AHandDryingStation::UpdateVisuals(float DeltaTime, bool bLeftTouching,
                                       bool bRightTouching) {
  const bool bAnyTouching = bLeftTouching || bRightTouching;

  if (SpawnedNativeBubble && IsValid(SpawnedNativeBubble)) {
    const float Pulse = 1.0f + 0.05f * FMath::Sin(AnimTime * 4.0f);
    const float Scale = (bAnyTouching ? 0.38f : 0.34f) * Pulse;
    SpawnedNativeBubble->SetActorLocation(BaseLocation);
    SpawnedNativeBubble->SetActorScale3D(FVector(Scale));
  } else if (GuideSphereMesh) {
    const float BaseScale = bAnyTouching ? 0.21f : 0.18f;
    const float Pulse = 1.0f + 0.08f * FMath::Sin(AnimTime * 4.5f);
    GuideSphereMesh->SetRelativeScale3D(FVector(BaseScale * Pulse));
    if (GuideMaterial) {
      const FLinearColor Color =
          bAnyTouching ? FLinearColor(0.18f, 0.92f, 0.45f, 0.65f)
                       : FLinearColor(0.10f, 0.72f, 0.95f, 0.45f);
      GuideMaterial->SetVectorParameterValue(TEXT("Color"), Color);
      GuideMaterial->SetVectorParameterValue(TEXT("GizmoColor"), Color);
    }
  }

  // 1. Folha pendurada saindo pela fenda do dispenser branco
  if (DispenserPaperRoot && DispenserSheetMesh) {
    const FRotator FaceRot = DispenserForwardDir.Rotation();
    if (!bPaperPulledFromDispenser) {
      const float SlideOutAlpha = FMath::Clamp(AnimTime / 0.55f, 0.0f, 1.0f);
      const float EaseOut =
          FMath::InterpEaseOut(0.0f, 1.0f, SlideOutAlpha, 2.0f);
      const float HeightScale = FMath::Lerp(0.25f, 1.0f, EaseOut);
      DispenserPaperRoot->SetWorldScale3D(FVector(1.0f, 1.0f, HeightScale));

      const float SwayPitch = FMath::Sin(AnimTime * 2.6f) * 6.5f;
      DispenserPaperRoot->SetWorldLocation(DispenserSlotLocation);
      DispenserPaperRoot->SetWorldRotation(FaceRot +
                                           FRotator(SwayPitch, 0.0f, 0.0f));
    } else {
      // Puxada com rasgo suave da folha e nova ponta apontando na fenda
      PullTransitionAlpha = FMath::Clamp(PullTransitionAlpha + DeltaTime * 3.2f,
                                         0.0f, 1.0f);
      const float NextHeightScale =
          FMath::Lerp(1.0f, 0.28f, PullTransitionAlpha);
      DispenserPaperRoot->SetWorldScale3D(
          FVector(1.0f, 1.0f, NextHeightScale));
      DispenserPaperRoot->SetWorldLocation(
          DispenserSlotLocation +
          FVector(0.0f, 0.0f, (1.0f - PullTransitionAlpha) * -2.5f));
      DispenserPaperRoot->SetWorldRotation(FaceRot);
    }
  }

  // 2. Folha puxada: desliza até a mão e anima secando/amassando entre palmas
  if (HandTowelRoot && bPaperPulledFromDispenser) {
    FVector LeftCenter, RightCenter;
    const bool bHasLeft = GetHandCenterWorld(true, LeftCenter);
    const bool bHasRight = GetHandCenterWorld(false, RightCenter);

    FVector TargetPos = BaseLocation;
    FRotator BaseTowelRot = DispenserForwardDir.Rotation();
    const bool bBothTogether =
        bHasLeft && bHasRight &&
        ((bLeftTouching && bRightTouching) ||
         FVector::DistSquared(LeftCenter, RightCenter) <=
             FMath::Square(24.0f));

    if (bBothTogether) {
      TargetPos = (LeftCenter + RightCenter) * 0.5f;
      // Alinha a folha achatada no plano entre as duas palmas
      const FVector Between = (RightCenter - LeftCenter).GetSafeNormal();
      if (!Between.IsNearlyZero()) {
        BaseTowelRot = FRotationMatrix::MakeFromZ(Between).Rotator();
      }
    } else if (bLeftTouching && bHasLeft) {
      TargetPos = LeftCenter;
    } else if (bRightTouching && bHasRight) {
      TargetPos = RightCenter;
    } else if (bCarrierIsLeftHand && bHasLeft) {
      TargetPos = LeftCenter;
    } else if (!bCarrierIsLeftHand && bHasRight) {
      TargetPos = RightCenter;
    }

    // Movimento de fricção em figura-8 (palma e dorso) com leve dobra/amassado
    const float RubAmp = bAnyTouching ? 3.8f : 0.9f;
    const float Freq = bAnyTouching ? 13.0f : 3.0f;
    const FVector RubOffset =
        DispenserForwardDir * (FMath::Sin(AnimTime * Freq) * RubAmp * 0.5f) +
        FVector(FMath::Sin(AnimTime * Freq * 0.5f) * RubAmp,
                FMath::Cos(AnimTime * Freq) * RubAmp * 0.8f,
                FMath::Sin(AnimTime * Freq * 1.4f) * RubAmp * 0.4f);

    const FVector NextLoc = FMath::VInterpTo(HandTowelRoot->GetComponentLocation(),
                                             TargetPos + RubOffset, DeltaTime,
                                             16.0f);
    HandTowelRoot->SetWorldLocation(NextLoc);

    const float PullAge = FMath::Clamp((AnimTime - PullTimestamp) / 0.35f, 0.0f, 1.0f);
    const float UnfoldScale = FMath::InterpEaseOut(0.65f, 1.0f, PullAge, 2.0f);
    const float CrumpleW =
        bAnyTouching ? (0.94f + 0.12f * FMath::Sin(AnimTime * 16.0f)) : 1.0f;
    const float CrumpleL =
        bAnyTouching ? (0.94f + 0.12f * FMath::Cos(AnimTime * 14.0f)) : 1.0f;
    HandTowelRoot->SetWorldScale3D(
        FVector(CrumpleW * UnfoldScale, CrumpleL * UnfoldScale, UnfoldScale));

    const FRotator RubRot =
        BaseTowelRot +
        FRotator(FMath::Sin(AnimTime * 8.5f) * (bAnyTouching ? 22.0f : 6.0f),
                 FMath::Cos(AnimTime * 6.5f) * (bAnyTouching ? 28.0f : 8.0f),
                 FMath::Sin(AnimTime * 11.5f) * (bAnyTouching ? 18.0f : 4.0f));
    HandTowelRoot->SetWorldRotation(RubRot);
  }

  if (PromptText) {
    if (APlayerCameraManager *CamMgr =
            UGameplayStatics::GetPlayerCameraManager(GetWorld(), 0)) {
      FRotator LookRot =
          (CamMgr->GetCameraLocation() - PromptText->GetComponentLocation())
              .Rotation();
      LookRot.Pitch = 0.0f;
      LookRot.Roll = 0.0f;
      PromptText->SetWorldRotation(LookRot);
    }

    FString StatusLine;
    if (bLeftHandDried && !bRightHandDried) {
      StatusLine = TEXT("Falta: Mao direita");
    } else if (bRightHandDried && !bLeftHandDried) {
      StatusLine = TEXT("Falta: Mao esquerda");
    } else if (bAnyTouching) {
      const float Pct =
          FMath::Clamp(FMath::Max(LeftDryTime, RightDryTime) /
                           FMath::Max(0.1f, RequiredDrySeconds),
                       0.0f, 1.0f) *
          100.0f;
      StatusLine = FString::Printf(TEXT("Enxugando... %.0f%%"), Pct);
    } else if (bPaperPulledFromDispenser) {
      StatusLine = TEXT("Enxugue as 2 maos");
    } else {
      StatusLine = TEXT("Puxe o papel do dispenser");
    }

    PromptText->SetText(FText::FromString(
        FString::Printf(TEXT("SECAR AS MAOS\n%s"), *StatusLine)));
  }
}

void AHandDryingStation::CompleteDrying() {
  bLeftHandDried = true;
  bRightHandDried = true;
  bCompleted = true;
  bIsActive = false;
  HideAfterCompletionTimer = 1.2f;

  HideWaterDroplets();
  SetNativeBubbleState(TEXT("SetBubbleSuccess"));

  if (GuideMaterial) {
    const FLinearColor DoneColor(0.15f, 0.95f, 0.35f, 0.70f);
    GuideMaterial->SetVectorParameterValue(TEXT("Color"), DoneColor);
    GuideMaterial->SetVectorParameterValue(TEXT("GizmoColor"), DoneColor);
  }
  if (PromptText) {
    PromptText->SetTextRenderColor(FColor(90, 255, 130));
    PromptText->SetText(
        FText::FromString(TEXT("MAOS SECAS!\nProssiga ao paciente")));
  }
  if (DryCompleteSound) {
    UGameplayStatics::PlaySoundAtLocation(this, DryCompleteSound,
                                          GetActorLocation());
  }
  if (GEngine) {
    GEngine->AddOnScreenDebugMessage(
        920144, 5.0f, FColor::Green,
        TEXT("[HIGIENIZACAO CONCLUIDA] Maos secas com papel-toalha!"));
  }

  UE_LOG(LogTemp, Warning,
         TEXT("HandDryingStation: Ambas as maos secas! Etapa concluida."));
  OnBothHandsDried.Broadcast();
}
