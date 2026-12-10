#include "ProcedureStepActors.h"
#include "HandDryingStation.h"
#include "TourniquetStation.h"
#include "VeinPalpationStation.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/ChildActorComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Components/WidgetComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "InputCoreTypes.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "PatientVoiceComponent.h"
#include "UObject/ConstructorHelpers.h"
#include "UObject/UnrealType.h"

// ============================================================================
// BASE STEP
// ============================================================================

AProcedureStepBase::AProcedureStepBase() {
  PrimaryActorTick.bCanEverTick = false;
}

void AProcedureStepBase::BeginPlay() {
  Super::BeginPlay();
  bIsFinished = false;
}

void AProcedureStepBase::FinishStep() {
  if (!bIsFinished) {
    bIsFinished = true;
    OnStepFinished.Broadcast();

    UE_LOG(LogTemp, Warning,
           TEXT("ProcedureStep: [ETAPA %d CONCLUÍDA (%s)]: %s"), StepNumber,
           Criticality == EClinicalStepCriticality::EC
               ? TEXT("EC")
               : (Criticality == EClinicalStepCriticality::MC ? TEXT("MC")
                                                              : TEXT("C")),
           *StepTitle);
  }
}

UPatientProcedureComponent *AProcedureStepBase::GetPatientProcedure() const {
  if (CachedProcedureComp.IsValid()) {
    return CachedProcedureComp.Get();
  }

  TArray<AActor *> FoundActors;
  UGameplayStatics::GetAllActorsWithTag(GetWorld(), TEXT("Patient"),
                                        FoundActors);
  if (FoundActors.Num() == 0) {
    UGameplayStatics::GetAllActorsWithTag(GetWorld(), TEXT("paciente"),
                                          FoundActors);
  }

  for (AActor *Act : FoundActors) {
    if (Act) {
      if (UPatientProcedureComponent *Comp =
              Act->FindComponentByClass<UPatientProcedureComponent>()) {
        CachedProcedureComp = Comp;
        return Comp;
      }
    }
  }

  // Busca genérica por qualquer UPatientProcedureComponent no mundo
  TArray<AActor *> AllActors;
  UGameplayStatics::GetAllActorsOfClass(GetWorld(), AActor::StaticClass(),
                                        AllActors);
  for (AActor *Act : AllActors) {
    if (Act) {
      if (UPatientProcedureComponent *Comp =
              Act->FindComponentByClass<UPatientProcedureComponent>()) {
        CachedProcedureComp = Comp;
        return Comp;
      }
    }
  }

  return nullptr;
}

// ============================================================================
// ETAPA 8: POSICIONAR O BRAÇO (C)
// ============================================================================

AStep08_PositionArm::AStep08_PositionArm() {
  StepNumber = 8;
  StepTitle = TEXT(
      "Posicionar o braço do paciente estendido sobre uma superfície estável");
  Criticality = EClinicalStepCriticality::C;
}

void AStep08_PositionArm::BeginPlay() {
  Super::BeginPlay();

  if (UPatientProcedureComponent *Proc = GetPatientProcedure()) {
    Proc->OnArmPositionChanged.AddDynamic(
        this, &AStep08_PositionArm::HandleArmPositionChanged);
    // Se já estiver na pose correta, finaliza imediatamente
    if (Proc->bArmInCollectionPose) {
      FinishStep();
    }
  }
}

void AStep08_PositionArm::RequestArmPositioning() {
  if (UPatientProcedureComponent *Proc = GetPatientProcedure()) {
    Proc->SetArmInCollectionPose(true);
  }
}

void AStep08_PositionArm::HandleArmPositionChanged(bool bInCollectionPose) {
  if (bInCollectionPose) {
    FinishStep();
  }
}

// ============================================================================
// ETAPA 9: EXPOR O BRAÇO (C)
// ============================================================================

AStep09_ExposeArm::AStep09_ExposeArm() {
  StepNumber = 9;
  StepTitle = TEXT("Expor o braço do paciente");
  Criticality = EClinicalStepCriticality::C;
}

void AStep09_ExposeArm::BeginPlay() {
  Super::BeginPlay();

  if (UPatientProcedureComponent *Proc = GetPatientProcedure()) {
    Proc->OnArmExposedChanged.AddDynamic(this,
                                         &AStep09_ExposeArm::HandleArmExposed);
    if (Proc->IsRightArmExposed()) {
      FinishStep();
    }
  }
}

void AStep09_ExposeArm::RequestSleeveRoll() {
  if (UPatientProcedureComponent *Proc = GetPatientProcedure()) {
    Proc->ExposeRightArm(true);
  }
}

void AStep09_ExposeArm::HandleArmExposed(bool bIsExposed) {
  if (bIsExposed) {
    FinishStep();
  }
}

// ============================================================================
// ETAPA 10: COLOCAR E APERTAR O TORNIQUETE (EC)
// ============================================================================

AStep10_ApplyTourniquet::AStep10_ApplyTourniquet() {
  StepNumber = 10;
  StepTitle = TEXT("Colocar e apertar o torniquete no braço, com as pontas "
                   "voltadas para cima");
  Criticality = EClinicalStepCriticality::EC;
}

void AStep10_ApplyTourniquet::BeginPlay() {
  Super::BeginPlay();

  if (UPatientProcedureComponent *Proc = GetPatientProcedure()) {
    Proc->OnTourniquetChanged.AddDynamic(
        this, &AStep10_ApplyTourniquet::HandleTourniquetChanged);
  }
}

void AStep10_ApplyTourniquet::ConfirmTourniquetApplied(bool bUpwardTips) {
  if (UPatientProcedureComponent *Proc = GetPatientProcedure()) {
    if (!bUpwardTips) {
      Proc->LogClinicalError(
          10, EClinicalStepCriticality::EC,
          TEXT("Torniquete com as pontas voltadas para baixo"),
          TEXT("As pontas devem ficar voltadas para cima para não contaminar o "
               "campo de punção na fossa cubital e facilitar a remoção "
               "rápida."));
    }
    Proc->ApplyTourniquet(true);
  }
}

void AStep10_ApplyTourniquet::HandleTourniquetChanged(ETourniquetState NewState,
                                                      float Duration) {
  if (NewState == ETourniquetState::Tightened) {
    FinishStep();
  }
}

// ============================================================================
// ETAPAS 11 & 12: INSPECIONAR, PALPAR E SELECIONAR A VEIA (EC / MC - RF04)
// ============================================================================

AStep11_12_VeinSelection::AStep11_12_VeinSelection() {
  StepNumber = 11;
  StepTitle = TEXT(
      "Inspecionar, palpar a rede venosa e selecionar a veia a ser puncionada");
  Criticality = EClinicalStepCriticality::EC;
}

void AStep11_12_VeinSelection::BeginPlay() {
  Super::BeginPlay();
  bHasPalpated = false;

  if (UPatientProcedureComponent *Proc = GetPatientProcedure()) {
    Proc->OnVeinPalpated.AddDynamic(
        this, &AStep11_12_VeinSelection::HandleVeinPalpated);
    Proc->OnVeinSelected.AddDynamic(
        this, &AStep11_12_VeinSelection::HandleVeinSelected);
  }
}

void AStep11_12_VeinSelection::Palpate(EVeinType Vein) {
  if (UPatientProcedureComponent *Proc = GetPatientProcedure()) {
    Proc->PalpateVein(Vein, 0.8f);
  }
}

void AStep11_12_VeinSelection::ChooseVein(EVeinType Vein) {
  if (UPatientProcedureComponent *Proc = GetPatientProcedure()) {
    if (!bHasPalpated) {
      Proc->LogClinicalError(
          11, EClinicalStepCriticality::EC,
          TEXT("Seleção da veia sem palpação prévia"),
          TEXT("A palpação é mandatória para avaliar profundidade, calibre e "
               "elasticidade da veia, não apenas a inspeção visual."));
    }
    Proc->SelectVein(Vein);
  }
}

void AStep11_12_VeinSelection::HandleVeinPalpated(EVeinType Vein,
                                                  float Turgor) {
  bHasPalpated = true;
}

void AStep11_12_VeinSelection::HandleVeinSelected(EVeinType Vein,
                                                  bool bIsOptimal,
                                                  const FString &Feedback) {
  FinishStep();
}

// ============================================================================
// ETAPA 13: REMOVER O TORNIQUETE (EC)
// ============================================================================

AStep13_ReleaseTourniquet::AStep13_ReleaseTourniquet() {
  StepNumber = 13;
  StepTitle = TEXT("Remover o torniquete após a seleção da veia");
  Criticality = EClinicalStepCriticality::EC;
}

void AStep13_ReleaseTourniquet::BeginPlay() {
  Super::BeginPlay();

  if (UPatientProcedureComponent *Proc = GetPatientProcedure()) {
    Proc->OnTourniquetChanged.AddDynamic(
        this, &AStep13_ReleaseTourniquet::HandleTourniquetChanged);
  }
}

void AStep13_ReleaseTourniquet::Release() {
  if (UPatientProcedureComponent *Proc = GetPatientProcedure()) {
    Proc->ReleaseTourniquet();
  }
}

void AStep13_ReleaseTourniquet::HandleTourniquetChanged(
    ETourniquetState NewState, float Duration) {
  if (NewState == ETourniquetState::Released) {
    FinishStep();
  }
}

// ============================================================================
// ETAPAS 15 & 16: REUNIR MATERIAIS NA BANDEJA (MC)
// ============================================================================

AStep15_16_GatherTrayMaterials::AStep15_16_GatherTrayMaterials() {
  StepNumber = 16;
  StepTitle =
      TEXT("Higienizar as mãos e reunir todo o material necessário na bandeja");
  Criticality = EClinicalStepCriticality::MC;
}

void AStep15_16_GatherTrayMaterials::BeginPlay() {
  Super::BeginPlay();

  if (UPatientProcedureComponent *Proc = GetPatientProcedure()) {
    Proc->OnTrayMaterialUpdated.AddDynamic(
        this, &AStep15_16_GatherTrayMaterials::HandleTrayUpdated);
    if (Proc->IsTrayComplete()) {
      FinishStep();
    }
  }
}

void AStep15_16_GatherTrayMaterials::PlaceItemOnTray(
    EClinicalMaterialItem Item) {
  if (UPatientProcedureComponent *Proc = GetPatientProcedure()) {
    Proc->AddMaterialToTray(Item);
  }
}

void AStep15_16_GatherTrayMaterials::HandleTrayUpdated(
    EClinicalMaterialItem Item, bool bComplete) {
  if (bComplete) {
    FinishStep();
  }
}

// ============================================================================
// ALVO INTERATIVO VR (BOLHA DE AÇÃO COM BILLBOARD 3D PARA ETAPAS)
// ============================================================================

AProcedureInteractiveTarget::AProcedureInteractiveTarget() {
  PrimaryActorTick.bCanEverTick = true;

  TargetRoot = CreateDefaultSubobject<USceneComponent>(TEXT("TargetRoot"));
  RootComponent = TargetRoot;

  OverlapSphere =
      CreateDefaultSubobject<USphereComponent>(TEXT("OverlapSphere"));
  OverlapSphere->SetupAttachment(TargetRoot);
  OverlapSphere->SetSphereRadius(18.0f);
  OverlapSphere->SetCollisionProfileName(TEXT("OverlapAllDynamic"));
  OverlapSphere->SetGenerateOverlapEvents(true);

  BubbleMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BubbleMesh"));
  BubbleMesh->SetupAttachment(TargetRoot);
  BubbleMesh->SetCollisionProfileName(TEXT("NoCollision"));
  BubbleMesh->SetRelativeScale3D(FVector(0.32f, 0.32f, 0.32f));

  static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereMeshFinder(
      TEXT("/Engine/BasicShapes/Sphere.Sphere"));
  if (SphereMeshFinder.Succeeded()) {
    BubbleMesh->SetStaticMesh(SphereMeshFinder.Object);
  }

  TitleText = CreateDefaultSubobject<UTextRenderComponent>(TEXT("TitleText"));
  TitleText->SetupAttachment(TargetRoot);
  TitleText->SetRelativeLocation(FVector(0.0f, 0.0f, 28.0f));
  TitleText->SetHorizontalAlignment(EHorizTextAligment::EHTA_Center);
  TitleText->SetWorldSize(8.5f);
  TitleText->SetTextRenderColor(FColor(0, 229, 255)); // Ciano brilhante
  TitleText->SetText(FText::FromString(TEXT("ETAPA 8 [CRÍTICA]")));
  TitleText->SetVisibility(false);
  TitleText->SetHiddenInGame(true);

  DescriptionText =
      CreateDefaultSubobject<UTextRenderComponent>(TEXT("DescriptionText"));
  DescriptionText->SetupAttachment(TargetRoot);
  DescriptionText->SetRelativeLocation(FVector(0.0f, 0.0f, 18.0f));
  DescriptionText->SetHorizontalAlignment(EHorizTextAligment::EHTA_Center);
  DescriptionText->SetWorldSize(6.2f);
  DescriptionText->SetTextRenderColor(FColor::White);
  DescriptionText->SetText(FText::FromString(
      TEXT("Toque na bolha para posicionar o braço na calha")));
  DescriptionText->SetVisibility(false);
  DescriptionText->SetHiddenInGame(true);
}

void AProcedureInteractiveTarget::BeginPlay() {
  Super::BeginPlay();
  BaseLocation = GetActorLocation();
  RunningTime = 0.0f;
  ActivationGracePeriod = 1.5f;
  bHasInteracted = false;

  if (OverlapSphere) {
    OverlapSphere->OnComponentBeginOverlap.AddDynamic(
        this, &AProcedureInteractiveTarget::HandleOverlap);
  }

  // Instancia a bolha azul translúcida nativa do jogo (BP_ActionBubble)
  SpawnNativeActionBubble();

  // Fallback visual caso BP_ActionBubble não esteja disponível
  if (!bSpawnedNativeBubble && BubbleMesh) {
    if (UMaterialInterface *TransMat = LoadObject<UMaterialInterface>(
            nullptr, TEXT("/Engine/VREditor/TransformGizmo/"
                          "TransformGizmoMaterial.TransformGizmoMaterial"))) {
      UMaterialInstanceDynamic *DynMat =
          UMaterialInstanceDynamic::Create(TransMat, this);
      if (DynMat) {
        DynMat->SetVectorParameterValue(TEXT("GizmoColor"),
                                        FLinearColor(0.0f, 0.66f, 1.0f, 0.7f));
        BubbleMesh->SetMaterial(0, DynMat);
      }
    }
  }
}

void AProcedureInteractiveTarget::EndPlay(
    const EEndPlayReason::Type EndPlayReason) {
  if (SpawnedActionBubble && IsValid(SpawnedActionBubble)) {
    SpawnedActionBubble->Destroy();
    SpawnedActionBubble = nullptr;
  }
  Super::EndPlay(EndPlayReason);
}

void AProcedureInteractiveTarget::SpawnNativeActionBubble() {
  UWorld *World = GetWorld();
  if (!World || StepNumber == 99) {
    if (BubbleMesh) {
      BubbleMesh->SetVisibility(false);
    }
    return;
  }

  UClass *ActionBubbleClass = LoadClass<AActor>(
      nullptr,
      TEXT("/Game/Blueprints/Stories/UI/BP_ActionBubble.BP_ActionBubble_C"));
  if (!ActionBubbleClass) {
    UE_LOG(LogTemp, Warning,
           TEXT("ProcedureTarget: BP_ActionBubble_C não encontrado; usando "
                "esfera fallback."));
    return;
  }

  FActorSpawnParameters Params;
  Params.SpawnCollisionHandlingOverride =
      ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

  AActor *Bubble = World->SpawnActor<AActor>(ActionBubbleClass, BaseLocation,
                                             FRotator::ZeroRotator, Params);
  if (!Bubble) {
    return;
  }

  SpawnedActionBubble = Bubble;
  bSpawnedNativeBubble = true;

  // Sem colisão durante o período de graça: evita que uma mão que ainda está
  // na região acione a bolha assim que ela nasce
  Bubble->SetActorEnableCollision(false);

  // Escala ergonômica (~30 cm, ou mais compacta ~12 cm na fossa cubital para não cobrir as veias nem o garrote)
  const float BubbleScale =
      (StepNumber == 11 || StepNumber == 12) ? 0.24f : 0.65f;
  Bubble->SetActorScale3D(FVector(BubbleScale, BubbleScale, BubbleScale));

  // Oculta a esfera opaca de fallback para exibir apenas a bolha azul nativa
  if (BubbleMesh) {
    BubbleMesh->SetVisibility(false);
    BubbleMesh->SetHiddenInGame(true);
  }

  // Configura SetBubbleRight(true) na bolha nativa para ela ficar verde e
  // estourar ao toque VR
  if (UFunction *SetRightFunc = Bubble->FindFunction(TEXT("SetBubbleRight"))) {
    TArray<uint8> Parms;
    Parms.SetNumZeroed(FMath::Max<int32>(1, SetRightFunc->ParmsSize));
    for (TFieldIterator<FProperty> PropIt(SetRightFunc); PropIt; ++PropIt) {
      if (FBoolProperty *BoolProp = CastField<FBoolProperty>(*PropIt)) {
        if (PropIt->HasAnyPropertyFlags(CPF_Parm) &&
            !PropIt->HasAnyPropertyFlags(CPF_ReturnParm)) {
          BoolProp->SetPropertyValue_InContainer(Parms.GetData(), true);
        }
      }
    }
    Bubble->ProcessEvent(
        SetRightFunc, SetRightFunc->ParmsSize > 0 ? Parms.GetData() : nullptr);
  }

  // Vincula os Event Dispatchers da bolha nativa com segurança de assinatura
  auto BindBubbleDispatcher = [this, Bubble](const TCHAR *DispatcherName) {
    FMulticastDelegateProperty *DelProp = CastField<FMulticastDelegateProperty>(
        Bubble->GetClass()->FindPropertyByName(DispatcherName));
    if (!DelProp || !DelProp->SignatureFunction) {
      return;
    }

    const int32 NumParms = DelProp->SignatureFunction->NumParms;
    FScriptDelegate ScriptDel;
    if (NumParms == 0) {
      ScriptDel.BindUFunction(this,
                              FName(TEXT("HandleNativeBubbleEventNoArgs")));
    } else if (NumParms == 1) {
      FProperty *FirstProp =
          CastField<FProperty>(DelProp->SignatureFunction->ChildProperties);
      if (CastField<FIntProperty>(FirstProp)) {
        ScriptDel.BindUFunction(this,
                                FName(TEXT("HandleNativeBubbleEventInt")));
      } else if (CastField<FObjectProperty>(FirstProp)) {
        ScriptDel.BindUFunction(this,
                                FName(TEXT("HandleNativeBubbleEventActor")));
      }
    }

    if (ScriptDel.IsBound()) {
      DelProp->AddDelegate(ScriptDel, Bubble);
    }
  };

  BindBubbleDispatcher(TEXT("OnBubbleDestroyed"));
  BindBubbleDispatcher(TEXT("OnAnyHandTrigger"));
  BindBubbleDispatcher(TEXT("OnLeftHandTrigger"));
  BindBubbleDispatcher(TEXT("OnRightHandTrigger"));

  UE_LOG(LogTemp, Warning,
         TEXT("ProcedureTarget: BP_ActionBubble nativa (%s) instanciada com "
              "sucesso em %s para a Etapa %d!"),
         *Bubble->GetName(), *BaseLocation.ToString(), StepNumber);
}

void AProcedureInteractiveTarget::HandleNativeBubbleEventNoArgs() {
  if (ActivationGracePeriod <= 0.0f) {
    TriggerInteraction();
  }
}

void AProcedureInteractiveTarget::HandleNativeBubbleEventInt(int32 BubbleIdx) {
  if (ActivationGracePeriod <= 0.0f) {
    TriggerInteraction();
  }
}

void AProcedureInteractiveTarget::HandleNativeBubbleEventActor(
    AActor *BubbleActor) {
  if (ActivationGracePeriod <= 0.0f) {
    TriggerInteraction();
  }
}

void AProcedureInteractiveTarget::Tick(float DeltaTime) {
  Super::Tick(DeltaTime);

  RunningTime += DeltaTime;

  if (ActivationGracePeriod > 0.0f) {
    ActivationGracePeriod -= DeltaTime;
    if (ActivationGracePeriod <= 0.0f && SpawnedActionBubble &&
        IsValid(SpawnedActionBubble)) {
      SpawnedActionBubble->SetActorEnableCollision(true);
    }
  }

  // Se a bolha nativa estourou (destruída após ficar verde ao toque da mão VR),
  // dispara imediatamente a conclusão da etapa!
  if (bSpawnedNativeBubble && !bHasInteracted &&
      ActivationGracePeriod <= 0.0f && !IsValid(SpawnedActionBubble)) {
    TriggerInteraction();
    return;
  }

  // Flutuação vertical suave sincronizada entre texto e bolha
  const float BobOffset = FMath::Sin(RunningTime * 2.5f) * 2.0f;
  const FVector FloatedLoc = BaseLocation + FVector(0.0f, 0.0f, BobOffset);
  SetActorLocation(FloatedLoc);

  if (SpawnedActionBubble && IsValid(SpawnedActionBubble)) {
    SpawnedActionBubble->SetActorLocation(FloatedLoc);
  } else if (BubbleMesh && BubbleMesh->IsVisible()) {
    const float ScalePulse =
        0.32f * (1.0f + 0.08f * FMath::Sin(RunningTime * 4.0f));
    BubbleMesh->SetRelativeScale3D(FVector(ScalePulse));
  }

  // Billboarding para a câmera do jogador (VR HMD)
  APlayerCameraManager *CamMgr =
      UGameplayStatics::GetPlayerCameraManager(GetWorld(), 0);
  if (CamMgr) {
    const FVector CamLoc = CamMgr->GetCameraLocation();
    FRotator LookRot = (CamLoc - GetActorLocation()).Rotation();
    LookRot.Pitch = 0.0f;
    LookRot.Roll = 0.0f;
    if (TitleText) {
      TitleText->SetWorldRotation(LookRot);
    }
    if (DescriptionText) {
      DescriptionText->SetWorldRotation(LookRot);
    }
  }
}

void AProcedureInteractiveTarget::HandleOverlap(
    UPrimitiveComponent *OverlappedComponent, AActor *OtherActor,
    UPrimitiveComponent *OtherComp, int32 OtherBodyIndex, bool bFromSweep,
    const FHitResult &SweepResult) {
  if (ActivationGracePeriod > 0.0f || bHasInteracted || !OtherActor ||
      OtherActor == this || OtherActor == SpawnedActionBubble ||
      StepNumber == 99) {
    return;
  }

  // Se a bolha nativa BP_ActionBubble está ativa, ela já gerencia
  // LeftHand/RightHand com feedback verde; aqui aceitamos estritamente
  // componentes de mão/dedo VR
  bool bIsVRHand = false;
  if (OtherComp) {
    if (OtherComp->ComponentHasTag(TEXT("LeftHand")) ||
        OtherComp->ComponentHasTag(TEXT("RightHand"))) {
      bIsVRHand = true;
    } else {
      const FString CompName = OtherComp->GetName().ToLower();
      if (CompName.Contains(TEXT("handmesh")) ||
          CompName.Contains(TEXT("poke"))) {
        bIsVRHand = true;
      }
    }
  }

  if (!bIsVRHand) {
    return;
  }

  TriggerInteraction();
}

void AProcedureInteractiveTarget::TriggerInteraction() {
  if (bHasInteracted) {
    return;
  }

  bHasInteracted = true;
  UE_LOG(LogTemp, Warning,
         TEXT("ProcedureTarget: Alvo da Etapa %d acionado pelo usuário!"),
         StepNumber);

  if (SpawnedActionBubble && IsValid(SpawnedActionBubble)) {
    if (UFunction *SuccessFunc =
            SpawnedActionBubble->FindFunction(TEXT("SetBubbleSuccess"))) {
      SpawnedActionBubble->ProcessEvent(SuccessFunc, nullptr);
    }
    SpawnedActionBubble->Destroy();
    SpawnedActionBubble = nullptr;
  }

  OnTargetInteracted.Broadcast(StepNumber);
  Destroy();
}

void AProcedureInteractiveTarget::SetupTarget(int32 InStepNumber,
                                              const FString &InTitle,
                                              const FString &InInstruction,
                                              const FVector &InWorldLocation) {
  StepNumber = InStepNumber;
  StepTitle = InTitle;
  Instruction = InInstruction;
  BaseLocation = InWorldLocation;
  SetActorLocation(InWorldLocation);

  if (StepNumber == 99 && SpawnedActionBubble && IsValid(SpawnedActionBubble)) {
    SpawnedActionBubble->Destroy();
    SpawnedActionBubble = nullptr;
    bSpawnedNativeBubble = false;
  } else if (SpawnedActionBubble && IsValid(SpawnedActionBubble)) {
    SpawnedActionBubble->SetActorLocation(InWorldLocation);
  }

  if (TitleText) {
    TitleText->SetText(FText::FromString(StepTitle));
  }
  if (DescriptionText) {
    DescriptionText->SetText(FText::FromString(Instruction));
  }
}

// ============================================================================
// DIRETOR / ORQUESTRADOR DO FLUXO CLÍNICO APÓS O DIÁLOGO
// ============================================================================

AClinicalProcedureDirector::AClinicalProcedureDirector() {
  PrimaryActorTick.bCanEverTick = true;
  CurrentStepNumber = 0;
  bProcedureStarted = false;
  bProcedureCompleted = false;
}

void AClinicalProcedureDirector::BeginPlay() {
  Super::BeginPlay();
  TryBindSceneEvents();
  GetOrSpawnHandDryingStation();
  UE_LOG(LogTemp, Warning,
         TEXT("ClinicalProcedureDirector iniciado no mundo. Monitorando fim do "
              "diálogo..."));
}

void AClinicalProcedureDirector::TryBindSceneEvents() {
  UWorld *World = GetWorld();
  if (!World) {
    return;
  }

  // 1. Vincula ao OnStoryTellerEnded do BP_Bubble_StoryTellerBase
  if (!bBoundToStoryTeller) {
    TArray<AActor *> AllActors;
    UGameplayStatics::GetAllActorsOfClass(World, AActor::StaticClass(),
                                          AllActors);
    for (AActor *Act : AllActors) {
      if (Act && Act->GetName().Contains(TEXT("StoryTeller"))) {
        if (FMulticastDelegateProperty *EndDelProp =
                CastField<FMulticastDelegateProperty>(
                    Act->GetClass()->FindPropertyByName(
                        TEXT("OnStoryTellerEnded")))) {
          FScriptDelegate ScriptDel;
          ScriptDel.BindUFunction(this, FName(TEXT("HandleStoryTellerEnded")));
          EndDelProp->AddDelegate(ScriptDel, Act);
          bBoundToStoryTeller = true;
          UE_LOG(LogTemp, Warning,
                 TEXT("ClinicalProcedureDirector: Vinculado diretamente ao "
                      "OnStoryTellerEnded de '%s'!"),
                 *Act->GetName());
        }
        break;
      }
    }
  }

  // 2. Vincula aos delegates de fala do UPatientVoiceComponent
  if (!bBoundToVoiceComponent) {
    if (AActor *PatientActor = FindPatientActor()) {
      UPatientVoiceComponent *VoiceComp =
          PatientActor->FindComponentByClass<UPatientVoiceComponent>();
      if (!VoiceComp) {
        TArray<UChildActorComponent *> ChildComps;
        PatientActor->GetComponents<UChildActorComponent>(ChildComps);
        for (UChildActorComponent *Child : ChildComps) {
          if (Child && Child->GetChildActor()) {
            VoiceComp = Child->GetChildActor()
                            ->FindComponentByClass<UPatientVoiceComponent>();
            if (VoiceComp) {
              break;
            }
          }
        }
      }

      if (VoiceComp) {
        VoiceComp->OnSpeechStarted.AddUniqueDynamic(
            this, &AClinicalProcedureDirector::HandlePatientSpeechStarted);
        VoiceComp->OnSpeechFinished.AddUniqueDynamic(
            this, &AClinicalProcedureDirector::HandlePatientSpeechFinished);
        bBoundToVoiceComponent = true;
        UE_LOG(LogTemp, Warning,
               TEXT("ClinicalProcedureDirector: Vinculado aos eventos de voz "
                    "do paciente com sucesso!"));
      }
    }
  }
}

void AClinicalProcedureDirector::HandleStoryTellerEnded() {
  bStoryTellerEndedReceived = true;
  bDialogueStoryFinished = true;
  UE_LOG(LogTemp, Warning,
         TEXT("ClinicalProcedureDirector: Evento OnStoryTellerEnded recebido! "
              "Aguardando término da última fala do paciente para iniciar a "
              "Etapa 8..."));
}

void AClinicalProcedureDirector::NotifyVoiceDialogueCompleted() {
  if (bProcedureStarted || bDialogueStoryFinished) {
    return;
  }
  bDialogueStoryFinished = true;
  PostSpeechSettleTimer = 0.0f;
  UE_LOG(LogTemp, Warning,
         TEXT("ClinicalProcedureDirector: Dialogo por voz concluido! Aguardando "
              "fim da voz..."));
}

void AClinicalProcedureDirector::HandlePatientSpeechStarted(
    FName LineId, const FText &LineText) {
  const FString LineStr = LineId.ToString();
  if (LineStr.StartsWith(TEXT("P1")) || LineStr.StartsWith(TEXT("P2")) ||
      LineStr.StartsWith(TEXT("P3")) || LineStr.StartsWith(TEXT("P4")) ||
      LineStr.StartsWith(TEXT("P5")) || LineStr.StartsWith(TEXT("P6"))) {
    bPatientSpokeDialogue = true;
    bDialogueWasOpened = true;
  }
}

void AClinicalProcedureDirector::HandlePatientSpeechFinished(FName LineId) {
  UE_LOG(LogTemp, Log,
         TEXT("ClinicalProcedureDirector: Fala '%s' encerrada pelo paciente."),
         *LineId.ToString());
}

void AClinicalProcedureDirector::Tick(float DeltaTime) {
  Super::Tick(DeltaTime);

  if (!bBoundToStoryTeller || !bBoundToVoiceComponent) {
    TryBindSceneEvents();
  }

  if (!bProcedureStarted) {
    CheckHandDryingTransition(DeltaTime);
    CheckDialogueEndCondition(DeltaTime);
  }

  if (bWaitingForNextStep) {
    TransitionTimer -= DeltaTime;
    if (TransitionTimer <= 0.0f) {
      bWaitingForNextStep = false;
      AdvanceToStep(PendingStepNumber);
    }
  }

  // Suporte a depuração rápida no teclado (Teclas P ou N iniciam/avançam a
  // etapa)
  if (APlayerController *PC =
          UGameplayStatics::GetPlayerController(GetWorld(), 0)) {
    if (PC->WasInputKeyJustPressed(EKeys::P) ||
        PC->WasInputKeyJustPressed(EKeys::N)) {
      if (DryingStation && DryingStation->IsStationActive()) {
        DryingStation->ForceCompleteDrying();
      } else if (TourniquetStation &&
                 TourniquetStation->GetCurrentPhase() !=
                     ETourniquetStepPhase::Idle &&
                 TourniquetStation->GetCurrentPhase() !=
                     ETourniquetStepPhase::TightenedMonitor) {
        TourniquetStation->ForceAdvanceDebug();
      } else if (VeinPalpationStation &&
                 VeinPalpationStation->GetCurrentPhase() !=
                     EVeinPalpationPhase::Idle &&
                 VeinPalpationStation->GetCurrentPhase() !=
                     EVeinPalpationPhase::Completed) {
        VeinPalpationStation->ForceAdvanceDebug();
      } else if (!bProcedureStarted) {
        StartProcedure();
      } else if (CurrentActiveTarget && IsValid(CurrentActiveTarget)) {
        CurrentActiveTarget->TriggerInteraction();
      }
    }
  }
}

ATourniquetStation *
AClinicalProcedureDirector::GetOrSpawnTourniquetStation() {
  if (!TourniquetStation || !IsValid(TourniquetStation)) {
    TourniquetStation = ATourniquetStation::GetOrSpawnStation(this);
  }
  if (TourniquetStation) {
    TourniquetStation->OnTourniquetAppliedCompleted.AddUniqueDynamic(
        this, &AClinicalProcedureDirector::HandleTourniquetAppliedFromStation);
    TourniquetStation->OnTourniquetReleasedCompleted.AddUniqueDynamic(
        this,
        &AClinicalProcedureDirector::HandleTourniquetReleasedFromStation);
  }
  return TourniquetStation;
}

void AClinicalProcedureDirector::HandleTourniquetAppliedFromStation() {
  if (CurrentStepNumber == 10) {
    UE_LOG(LogTemp, Warning,
           TEXT("ClinicalProcedureDirector: Etapa 10 concluída via "
                "TourniquetStation! Avançando para Etapas 11 & 12..."));
    bWaitingForNextStep = true;
    TransitionTimer = 1.6f;
    PendingStepNumber = 11;
  }
}

void AClinicalProcedureDirector::HandleTourniquetReleasedFromStation() {
  if (CurrentStepNumber == 13) {
    UE_LOG(LogTemp, Warning,
           TEXT("ClinicalProcedureDirector: Etapa 13 concluída via "
                "TourniquetStation! Avançando para encerramento..."));
    bWaitingForNextStep = true;
    TransitionTimer = 1.4f;
    PendingStepNumber = 99;
  }
}

AVeinPalpationStation *
AClinicalProcedureDirector::GetOrSpawnVeinPalpationStation() {
  if (!VeinPalpationStation || !IsValid(VeinPalpationStation)) {
    VeinPalpationStation = AVeinPalpationStation::GetOrSpawnStation(this);
  }
  if (VeinPalpationStation) {
    VeinPalpationStation->OnVeinPalpationCompleted.AddUniqueDynamic(
        this, &AClinicalProcedureDirector::HandleVeinPalpationCompleted);
  }
  return VeinPalpationStation;
}

void AClinicalProcedureDirector::HandleVeinPalpationCompleted(
    EVeinType ChosenVein) {
  if (CurrentStepNumber == 11 || CurrentStepNumber == 12) {
    UE_LOG(LogTemp, Warning,
           TEXT("ClinicalProcedureDirector: Etapas 11 & 12 concluídas via "
                "VeinPalpationStation (Veia=%d)! Avançando para Etapa 13..."),
           static_cast<int32>(ChosenVein));
    bWaitingForNextStep = true;
    TransitionTimer = 1.6f;
    PendingStepNumber = 13;
  }
}

AHandDryingStation *AClinicalProcedureDirector::GetOrSpawnHandDryingStation() {
  if (!DryingStation || !IsValid(DryingStation)) {
    DryingStation = AHandDryingStation::GetOrSpawnStation(this);
  }
  if (DryingStation) {
    DryingStation->OnBothHandsDried.AddUniqueDynamic(
        this, &AClinicalProcedureDirector::HandleHandsDriedCompleted);
  }
  return DryingStation;
}

void AClinicalProcedureDirector::HandleHandsDriedCompleted() {
  bHandsDriedBeforeDialogue = true;
  bDryHandsFallbackActive = false;
  SetDialoguePatientBubblesBlocked(false);

  UE_LOG(LogTemp, Warning,
         TEXT("ClinicalProcedureDirector: Maos secas confirmadas. Interacao "
              "com o paciente liberada."));
}

void AClinicalProcedureDirector::HandleHygieneStoryFinished() {
  bSawHygieneStep = true;
  bHygieneStoryFinishedEvent = true;

  if (UWorld *World = GetWorld()) {
    TArray<AActor *> AllActors;
    UGameplayStatics::GetAllActorsOfClass(World, AActor::StaticClass(),
                                          AllActors);
    for (AActor *Act : AllActors) {
      if (!Act || !IsValid(Act)) {
        continue;
      }
      const FString ClassName = Act->GetClass()->GetName();
      if (ClassName.Contains(TEXT("BP_WaterHands_Step")) ||
          ClassName.Contains(TEXT("BP_SoapHands_Step"))) {
        FinishedHygieneStepActors.AddUnique(Act);
      }
    }
  }

  UE_LOG(LogTemp, Warning,
         TEXT("ClinicalProcedureDirector: Historia de higienizacao finalizada "
              "(OnStoryFinished)!"));
}

void AClinicalProcedureDirector::SetDialoguePatientBubblesBlocked(bool bBlock) {
  if (!bBlock) {
    for (const TWeakObjectPtr<AActor> &BubblePtr : BlockedDialogueBubbles) {
      if (AActor *Bubble = BubblePtr.Get()) {
        Bubble->SetActorHiddenInGame(false);
        Bubble->SetActorEnableCollision(true);
      }
    }
    BlockedDialogueBubbles.Empty();
    return;
  }

  UWorld *World = GetWorld();
  if (!World) {
    return;
  }

  TArray<AActor *> AllActors;
  UGameplayStatics::GetAllActorsOfClass(World, AActor::StaticClass(),
                                        AllActors);

  FVector PatientAnchorLoc = FVector::ZeroVector;
  bool bHasPatientAnchor = false;
  for (AActor *Act : AllActors) {
    if (Act && Act->GetName().Contains(TEXT("BP_Anchor_Patient"))) {
      PatientAnchorLoc = Act->GetActorLocation();
      bHasPatientAnchor = true;
      break;
    }
  }

  if (!bHasPatientAnchor) {
    if (AActor *Patient = FindPatientActor()) {
      PatientAnchorLoc = Patient->GetActorLocation();
      bHasPatientAnchor = true;
    }
  }

  if (!bHasPatientAnchor) {
    return;
  }

  for (AActor *Act : AllActors) {
    if (!Act || !IsValid(Act)) {
      continue;
    }
    const FString ClassName = Act->GetClass()->GetName();
    if (ClassName.Contains(TEXT("BP_ActionBubble")) &&
        FVector::DistSquared(Act->GetActorLocation(), PatientAnchorLoc) <=
            FMath::Square(110.0f)) {
      Act->SetActorHiddenInGame(true);
      Act->SetActorEnableCollision(false);
      BlockedDialogueBubbles.AddUnique(Act);
    }
  }
}

void AClinicalProcedureDirector::CheckHandDryingTransition(float DeltaTime) {
  if (!bRequireHandDryingBeforeDialogue || bHandsDriedBeforeDialogue ||
      bDialogueWasOpened || bProcedureStarted) {
    return;
  }

  AHandDryingStation *Station = GetOrSpawnHandDryingStation();
  if (!Station) {
    return;
  }

  if (Station->WasActivatedByBlueprintStep()) {
    return;
  }

  HygieneCheckTimer += DeltaTime;
  if (HygieneCheckTimer < 0.05f) {
    return;
  }
  const float CheckElapsed = HygieneCheckTimer;
  HygieneCheckTimer = 0.0f;

  if (bDryHandsFallbackActive) {
    // Garante que a bolha do dialogo siga oculta caso o StoryTeller a instancie
    // no frame seguinte ao termino da higienizacao
    SetDialoguePatientBubblesBlocked(true);
    return;
  }

  UWorld *World = GetWorld();
  if (!World) {
    return;
  }

  TArray<AActor *> AllActors;
  UGameplayStatics::GetAllActorsOfClass(World, AActor::StaticClass(),
                                        AllActors);

  bool bSoapExistsNow = false;
  bool bWaterExistsNow = false;
  bool bDryStepExistsNow = false;
  AActor *StoryTeller = nullptr;
  TArray<FVector> SinkAnchorLocations;
  TArray<AActor *> ActiveActionBubbles;

  auto IsBubbleCurrentlyActive = [](AActor *Bubble) -> bool {
    if (!Bubble || !IsValid(Bubble) || Bubble->IsHidden() ||
        !Bubble->GetActorEnableCollision()) {
      return false;
    }
    bool bHasVisibleMesh = false;
    bool bHasCollider = false;
    TInlineComponentArray<UPrimitiveComponent *> Prims(Bubble);
    for (const UPrimitiveComponent *Prim : Prims) {
      if (!Prim) {
        continue;
      }
      if (Prim->IsVisible() && !Prim->bHiddenInGame) {
        bHasVisibleMesh = true;
      }
      if (Prim->GetCollisionEnabled() != ECollisionEnabled::NoCollision) {
        bHasCollider = true;
      }
    }
    return bHasVisibleMesh && bHasCollider;
  };

  auto IsFinishedResidualStep = [this](AActor *StepAct) -> bool {
    for (const TWeakObjectPtr<AActor> &Ptr : FinishedHygieneStepActors) {
      if (Ptr.Get() == StepAct) {
        return true;
      }
    }
    return false;
  };

  for (AActor *Act : AllActors) {
    if (!Act || !IsValid(Act)) {
      continue;
    }
    const FString ClassName = Act->GetClass()->GetName();
    const FString ActName = Act->GetName();

    if (ClassName.Contains(TEXT("BP_SoapHands_Step"))) {
      bSawHygieneStep = true;
      if (!IsFinishedResidualStep(Act)) {
        bSoapExistsNow = true;
      }
    } else if (ClassName.Contains(TEXT("BP_WaterHands_Step"))) {
      bSawHygieneStep = true;
      if (!IsFinishedResidualStep(Act)) {
        bWaterExistsNow = true;
      }
    } else if (ClassName.Contains(TEXT("BP_DryHands_Step"))) {
      bDryStepExistsNow = true;
    } else if (ActName.Contains(TEXT("StoryTeller"))) {
      StoryTeller = Act;
    } else if (ActName.Contains(TEXT("BP_Anchor_Sink")) ||
               ActName.Contains(TEXT("BP_Anchor_Water")) ||
               ActName.Contains(TEXT("BP_Anchor_Soap"))) {
      SinkAnchorLocations.Add(Act->GetActorLocation());
    } else if (ClassName.Contains(TEXT("BP_ActionBubble")) &&
               IsBubbleCurrentlyActive(Act)) {
      ActiveActionBubbles.Add(Act);
    }
  }

  if (bDryStepExistsNow) {
    HygieneClearStableTime = 0.0f;
    return;
  }

  // Vincula ao OnStoryFinished do CurrentStoryObject enquanto a higiene roda
  if (StoryTeller) {
    if (FObjectProperty *StoryObjProp = CastField<FObjectProperty>(
            StoryTeller->GetClass()->FindPropertyByName(
                TEXT("CurrentStoryObject")))) {
      UObject *ActiveStoryObj =
          StoryObjProp->GetObjectPropertyValue_InContainer(StoryTeller);
      if (IsValid(ActiveStoryObj) &&
          (bWaterExistsNow || bSoapExistsNow || bSawHygieneStep) &&
          BoundHygieneStoryObject.Get() != ActiveStoryObj) {
        if (FMulticastDelegateProperty *FinDel =
                CastField<FMulticastDelegateProperty>(
                    ActiveStoryObj->GetClass()->FindPropertyByName(
                        TEXT("OnStoryFinished")))) {
          FScriptDelegate ScriptDel;
          ScriptDel.BindUFunction(
              this, FName(TEXT("HandleHygieneStoryFinished")));
          FinDel->AddDelegate(ScriptDel, ActiveStoryObj);
          BoundHygieneStoryObject = ActiveStoryObj;
        }
      }
    }
  }

  // Verifica se ainda existe alguma bolha ativa de lavagem/sabao/enxague na pia
  bool bSinkHygieneBubbleExistsNow = false;
  for (AActor *Bubble : ActiveActionBubbles) {
    const FVector BubbleLoc = Bubble->GetActorLocation();
    for (const FVector &AnchorLoc : SinkAnchorLocations) {
      if (FVector::DistSquared(BubbleLoc, AnchorLoc) <= FMath::Square(95.0f)) {
        bSinkHygieneBubbleExistsNow = true;
        break;
      }
    }
    if (bSinkHygieneBubbleExistsNow) {
      break;
    }
  }

  // Nunca ativa secagem enquanto agua, sabao ou alguma bolha na pia estiver ativa
  if (!bSawHygieneStep || bWaterExistsNow || bSoapExistsNow ||
      bSinkHygieneBubbleExistsNow) {
    HygieneClearStableTime = 0.0f;
    if (bSawHygieneStep) {
      static float DiagWaitTimer = 0.0f;
      DiagWaitTimer += CheckElapsed;
      if (DiagWaitTimer >= 1.5f) {
        DiagWaitTimer = 0.0f;
        UE_LOG(LogTemp, Warning,
               TEXT("[DryHygieneWait] Water=%d Soap=%d SinkBubble=%d "
                    "ActiveBubbles=%d"),
               bWaterExistsNow ? 1 : 0, bSoapExistsNow ? 1 : 0,
               bSinkHygieneBubbleExistsNow ? 1 : 0, ActiveActionBubbles.Num());
      }
    }
    return;
  }

  HygieneClearStableTime += CheckElapsed;

  // Ativa somente após 0.8s contínuos sem nenhuma etapa ou bolha na pia
  // (garante que molhar + sabonete + enxague já terminaram completamente)
  if (HygieneClearStableTime >= 0.80f) {
    bDryHandsFallbackActive = true;
    Station->ActivateDryingStep(false);
    SetDialoguePatientBubblesBlocked(true);

    if (GEngine) {
      GEngine->AddOnScreenDebugMessage(
          920143, 7.0f, FColor::Cyan,
          TEXT("[HIGIENIZACAO] Agora seque as duas maos no papel-toalha antes "
               "de atender o paciente."));
    }
  }
}

void AClinicalProcedureDirector::CheckDialogueEndCondition(float DeltaTime) {
  if (bProcedureStarted) {
    return;
  }

  // Localiza componente de voz para verificar se o paciente ainda está falando
  AActor *PatientActor = FindPatientActor();
  UPatientVoiceComponent *VoiceComp = nullptr;
  if (PatientActor) {
    VoiceComp = PatientActor->FindComponentByClass<UPatientVoiceComponent>();
    if (!VoiceComp) {
      TArray<UChildActorComponent *> ChildComps;
      PatientActor->GetComponents<UChildActorComponent>(ChildComps);
      for (UChildActorComponent *Child : ChildComps) {
        if (Child && Child->GetChildActor()) {
          VoiceComp = Child->GetChildActor()
                          ->FindComponentByClass<UPatientVoiceComponent>();
          if (VoiceComp) {
            break;
          }
        }
      }
    }
  }

  const bool bIsSpeakingNow = (VoiceComp && VoiceComp->IsSpeaking());

  // Se já sabemos que o diálogo encerrou, apenas aguarda o paciente terminar o
  // áudio atual + 0.6s
  if (bDialogueStoryFinished) {
    PostSpeechSettleTimer =
        bIsSpeakingNow ? 0.0f : PostSpeechSettleTimer + DeltaTime;
    DialogueEndWaitTime += DeltaTime;
    // Teto de espera: um áudio que nunca reporta o fim não pode prender o roteiro
    if (PostSpeechSettleTimer >= 0.6f || DialogueEndWaitTime >= 15.0f) {
      UE_LOG(LogTemp, Warning,
             TEXT("ClinicalProcedureDirector: Gerando bolha da Etapa 8 "
                  "(espera de %.1fs)..."),
             DialogueEndWaitTime);
      StartProcedure();
    }
    return;
  }

  DialogueCheckTimer += DeltaTime;
  if (DialogueCheckTimer < 0.25f) {
    return;
  }
  DialogueCheckTimer = 0.0f;

  TArray<AActor *> AllActors;
  UGameplayStatics::GetAllActorsOfClass(GetWorld(), AActor::StaticClass(),
                                        AllActors);

  bool bDialogueStepActorExists = false;
  bool bDialogueWidgetVisible = false;
  AActor *StoryTeller = nullptr;

  for (AActor *Act : AllActors) {
    if (!Act) {
      continue;
    }
    const FString ActName = Act->GetName();
    const FString ClassName = Act->GetClass()->GetName();

    if (ActName.Contains(TEXT("StoryTeller"))) {
      StoryTeller = Act;
    }
    if (ClassName.Contains(TEXT("BP_Dialogue_Step"))) {
      bDialogueStepActorExists = true;
      bDialogueWasOpened = true;
    }
    if (ClassName.Contains(TEXT("BP_Dialogue_Widget_Manager")) ||
        ActName.Contains(TEXT("DialogueWidget"))) {
      if (!Act->IsHidden()) {
        TArray<UWidgetComponent *> WidgetComps;
        Act->GetComponents<UWidgetComponent>(WidgetComps);
        for (UWidgetComponent *WC : WidgetComps) {
          if (WC && WC->IsVisible()) {
            bDialogueWidgetVisible = true;
            bDialogueWasOpened = true;
          }
        }
      }
    }
  }

  // Fallback determinístico 1: O diálogo foi aberto (BP_Dialogue_Step existiu
  // ou paciente falou) e agora tanto o BP_Dialogue_Step foi destruído quanto o
  // Widget de Quiz foi ocultado!
  if (bDialogueWasOpened && !bDialogueStepActorExists &&
      !bDialogueWidgetVisible) {
    bDialogueStoryFinished = true;
    PostSpeechSettleTimer = 0.0f;
    UE_LOG(LogTemp, Warning,
           TEXT("ClinicalProcedureDirector: Fechamento de BP_Dialogue_Step e "
                "Widget de Quiz detectado! Aguardando fim da voz..."));
    return;
  }

  // Fallback determinístico 2: Inspeciona CurrentStoryObject do StoryTeller
  if (StoryTeller && bPatientSpokeDialogue) {
    FIntProperty *IndexProp = CastField<FIntProperty>(
        StoryTeller->GetClass()->FindPropertyByName(TEXT("CurrentStoryIndex")));
    FObjectProperty *StoryObjProp =
        CastField<FObjectProperty>(StoryTeller->GetClass()->FindPropertyByName(
            TEXT("CurrentStoryObject")));
    if (IndexProp && StoryObjProp) {
      const int32 CurrentIndex =
          IndexProp->GetPropertyValue_InContainer(StoryTeller);
      UObject *ActiveStoryObj =
          StoryObjProp->GetObjectPropertyValue_InContainer(StoryTeller);
      if (CurrentIndex >= 1 && !IsValid(ActiveStoryObj) &&
          !bDialogueStepActorExists && !bDialogueWidgetVisible) {
        bDialogueStoryFinished = true;
        PostSpeechSettleTimer = 0.0f;
        UE_LOG(LogTemp, Warning,
               TEXT("ClinicalProcedureDirector: CurrentStoryObject encerrado "
                    "após diálogo! Aguardando fim da voz..."));
      }
    }
  }
}

void AClinicalProcedureDirector::StartProcedure() {
  if (bProcedureStarted) {
    return;
  }

  SetDialoguePatientBubblesBlocked(false);
  bProcedureStarted = true;
  UE_LOG(LogTemp, Warning,
         TEXT("ClinicalProcedureDirector: === INICIANDO PROCEDIMENTO CLÍNICO "
              "DE COLETA (ETAPA 8) ==="));

  AdvanceToStep(8);
}

void AClinicalProcedureDirector::AdvanceToStep(int32 NextStepNumber) {
  CurrentStepNumber = NextStepNumber;

  if (CurrentActiveTarget && IsValid(CurrentActiveTarget)) {
    CurrentActiveTarget->Destroy();
    CurrentActiveTarget = nullptr;
  }

  SpawnTargetForCurrentStep();
}

void AClinicalProcedureDirector::SpawnTargetForCurrentStep() {
  FString Title;
  FString Instruction;

  switch (CurrentStepNumber) {
  case 8:
    Title = TEXT("ETAPA 8 [CRÍTICA]");
    Instruction =
        TEXT("Toque na bolha: Posicionar braço na calha (palma para cima)");
    break;
  case 9:
    Title = TEXT("ETAPA 9 [CRÍTICA]");
    Instruction =
        TEXT("Toque na bolha: Arregaçar a manga e expor a fossa cubital");
    break;
  case 15:
  case 16:
    Title = TEXT("ETAPAS 15 & 16 [MUITO CRÍTICA]");
    Instruction =
        TEXT("Toque na bolha: Conferir os 7 materiais na bandeja clínica");
    break;
  case 10:
    if (ATourniquetStation *TStation = GetOrSpawnTourniquetStation()) {
      TStation->ActivateApplyStep(GetProcedureComponent());
      OnStepChanged.Broadcast(10, TEXT("ETAPA 10 [EXTREMAMENTE CRÍTICA]"));
      return;
    }
    Title = TEXT("ETAPA 10 [EXTREMAMENTE CRÍTICA]");
    Instruction =
        TEXT("Toque na bolha: Aplicar garrote 7 a 10 cm acima do cotovelo");
    break;
  case 11:
  case 12:
    if (AVeinPalpationStation *VStation = GetOrSpawnVeinPalpationStation()) {
      VStation->ActivateStep(GetProcedureComponent());
      OnStepChanged.Broadcast(11, TEXT("ETAPAS 11 & 12 [MUITO CRÍTICA]"));
      return;
    }
    Title = TEXT("ETAPAS 11 & 12 [MUITO CRÍTICA]");
    Instruction =
        TEXT("Toque na bolha: Palpar e selecionar a Veia Mediana Cubital");
    break;
  case 13:
    if (ATourniquetStation *TStation = GetOrSpawnTourniquetStation()) {
      TStation->ActivateReleaseStep(GetProcedureComponent());
      OnStepChanged.Broadcast(13, TEXT("ETAPA 13 [EXTREMAMENTE CRÍTICA]"));
      return;
    }
    Title = TEXT("ETAPA 13 [MUITO CRÍTICA]");
    Instruction =
        TEXT("Toque na bolha: Soltar o garrote (evitar hemoconcentração)");
    break;
  case 99:
    Title = TEXT("PREPARO CLÍNICO CONCLUÍDO!");
    Instruction =
        TEXT("Parabéns! 100% de conformidade com o protocolo EERP-USP.");
    break;
  default:
    return;
  }

  const FVector TargetLoc = CalculateTargetLocationForStep(CurrentStepNumber);

  FActorSpawnParameters SpawnParams;
  SpawnParams.SpawnCollisionHandlingOverride =
      ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

  // Spawn adiado: define StepNumber antes do BeginPlay da bolha
  const FTransform TargetXform(FRotator::ZeroRotator, TargetLoc);
  CurrentActiveTarget =
      GetWorld()->SpawnActorDeferred<AProcedureInteractiveTarget>(
          AProcedureInteractiveTarget::StaticClass(), TargetXform, nullptr,
          nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);

  if (CurrentActiveTarget) {
    CurrentActiveTarget->StepNumber = CurrentStepNumber;
    CurrentActiveTarget->StepTitle = Title;
    CurrentActiveTarget->Instruction = Instruction;
    CurrentActiveTarget->OnTargetInteracted.AddDynamic(
        this, &AClinicalProcedureDirector::HandleTargetInteracted);
    UGameplayStatics::FinishSpawningActor(CurrentActiveTarget, TargetXform);
  }

  OnStepChanged.Broadcast(CurrentStepNumber, Title);
  UE_LOG(LogTemp, Warning,
         TEXT("ClinicalProcedureDirector: Bolha de interação gerada com "
              "sucesso para Etapa %d em %s"),
         CurrentStepNumber, *TargetLoc.ToString());
}

FVector
AClinicalProcedureDirector::CalculateTargetLocationForStep(int32 StepNum) {
  AActor *Patient = FindPatientActor();
  USkeletalMeshComponent *BodyMesh = nullptr;

  if (Patient) {
    TArray<USkeletalMeshComponent *> Skels;
    Patient->GetComponents<USkeletalMeshComponent>(Skels);
    for (USkeletalMeshComponent *Skel : Skels) {
      if (Skel && Skel->GetName().ToLower().Contains(TEXT("body"))) {
        BodyMesh = Skel;
        break;
      }
    }

    if (!BodyMesh) {
      TArray<UChildActorComponent *> ChildComps;
      Patient->GetComponents<UChildActorComponent>(ChildComps);
      for (UChildActorComponent *Child : ChildComps) {
        if (Child && Child->GetChildActor()) {
          TArray<USkeletalMeshComponent *> ChildSkels;
          Child->GetChildActor()->GetComponents<USkeletalMeshComponent>(
              ChildSkels);
          for (USkeletalMeshComponent *Skel : ChildSkels) {
            if (Skel && Skel->GetName().ToLower().Contains(TEXT("body"))) {
              BodyMesh = Skel;
              break;
            }
          }
          if (BodyMesh) {
            break;
          }
        }
      }
    }
  }

  // Vetores anatômicos em espaço de mundo independentes da rotação da sala:
  // ForwardDir aponta do peito/rosto do Emanuel para o estudante (+Y do
  // componente BodyMesh) RightSideDir aponta do ombro esquerdo para o ombro
  // direito (em direção à calha azul)
  FVector ForwardDir = FVector(1.0f, 0.0f, 0.0f);
  FVector RightSideDir = FVector(0.0f, 1.0f, 0.0f);

  if (BodyMesh) {
    const FVector NoseWorld =
        BodyMesh->GetComponentTransform()
            .TransformVectorNoScale(FVector(0.0f, 1.0f, 0.0f))
            .GetSafeNormal2D();
    if (!NoseWorld.IsNearlyZero()) {
      ForwardDir = NoseWorld;
    }

    if (BodyMesh->DoesSocketExist(TEXT("upperarm_r")) &&
        BodyMesh->DoesSocketExist(TEXT("upperarm_l"))) {
      const FVector ShoulderDelta =
          (BodyMesh->GetSocketLocation(TEXT("upperarm_r")) -
           BodyMesh->GetSocketLocation(TEXT("upperarm_l")))
              .GetSafeNormal2D();
      if (!ShoulderDelta.IsNearlyZero()) {
        RightSideDir = ShoulderDelta;
      }
    }
  }

  // 1. Etapa 8: Calha azul de apoio ao lado do antebraço direito
  if (StepNum == 8) {
    if (BodyMesh && BodyMesh->DoesSocketExist(TEXT("lowerarm_r"))) {
      return BodyMesh->GetSocketLocation(TEXT("lowerarm_r")) +
             RightSideDir * 14.0f + ForwardDir * 12.0f +
             FVector(0.0f, 0.0f, 14.0f);
    }
    if (Patient) {
      return Patient->GetActorLocation() + ForwardDir * 30.0f +
             FVector(0.0f, 0.0f, 85.0f);
    }
  }

  // 2. Etapa 9: Manga do antebraço direito do Emanuel
  if (StepNum == 9) {
    if (BodyMesh && BodyMesh->DoesSocketExist(TEXT("lowerarm_r"))) {
      return BodyMesh->GetSocketLocation(TEXT("lowerarm_r")) +
             ForwardDir * 12.0f + FVector(0.0f, 0.0f, 14.0f);
    }
  }

  // 3. Etapas 15 & 16: Bandeja branca de materiais sobre a bancada
  // (BP_Anchor_Tray)
  if (StepNum == 15 || StepNum == 16) {
    TArray<AActor *> AllActors;
    UGameplayStatics::GetAllActorsOfClass(GetWorld(), AActor::StaticClass(),
                                          AllActors);
    for (AActor *Act : AllActors) {
      if (Act && Act->GetName().Contains(TEXT("BP_Anchor_Tray"))) {
        return Act->GetActorLocation() + FVector(0.0f, 0.0f, 16.0f);
      }
    }
    for (AActor *Act : AllActors) {
      if (Act && Act->GetName().Contains(TEXT("Tray"))) {
        return Act->GetActorLocation() + FVector(0.0f, 0.0f, 18.0f);
      }
    }
    if (BodyMesh && BodyMesh->DoesSocketExist(TEXT("lowerarm_r"))) {
      return BodyMesh->GetSocketLocation(TEXT("lowerarm_r")) +
             RightSideDir * 45.0f + ForwardDir * 20.0f +
             FVector(0.0f, 0.0f, 16.0f);
    }
  }

  // 4. Etapas 10 & 13: Garrote (7 a 10 cm acima da fossa antecubital)
  if (StepNum == 10 || StepNum == 13) {
    if (BodyMesh && BodyMesh->DoesSocketExist(TEXT("upperarm_r")) &&
        BodyMesh->DoesSocketExist(TEXT("lowerarm_r"))) {
      const FVector UpLoc = BodyMesh->GetSocketLocation(TEXT("upperarm_r"));
      const FVector LowLoc = BodyMesh->GetSocketLocation(TEXT("lowerarm_r"));
      return FMath::Lerp(LowLoc, UpLoc, 0.35f) + ForwardDir * 10.0f +
             FVector(0.0f, 0.0f, 12.0f);
    }
  }

  // 5. Etapas 11 & 12: Fossa antecubital (Veia Mediana Cubital)
  if (StepNum == 11 || StepNum == 12) {
    if (BodyMesh && BodyMesh->DoesSocketExist(TEXT("lowerarm_r")) &&
        BodyMesh->DoesSocketExist(TEXT("hand_r"))) {
      const FVector LowLoc = BodyMesh->GetSocketLocation(TEXT("lowerarm_r"));
      const FVector HandLoc = BodyMesh->GetSocketLocation(TEXT("hand_r"));
      const FVector ForearmDir = (HandLoc - LowLoc).GetSafeNormal();
      return LowLoc + ForearmDir * 3.5f + FVector(0.0f, 0.0f, 6.0f);
    }
    FVector FossaLoc;
    if (UPatientProcedureComponent *Proc = GetProcedureComponent()) {
      if (Proc->GetCubitalFossaLocation(FossaLoc)) {
        return FossaLoc + FVector(0.0f, 0.0f, 3.5f);
      }
    }
    if (BodyMesh && BodyMesh->DoesSocketExist(TEXT("lowerarm_r"))) {
      return BodyMesh->GetSocketLocation(TEXT("lowerarm_r")) +
             ForwardDir * 10.0f + FVector(0.0f, 0.0f, 12.0f);
    }
  }

  // Conclusão (99): Painel de encerramento à frente do paciente
  if (BodyMesh && BodyMesh->DoesSocketExist(TEXT("spine_03"))) {
    return BodyMesh->GetSocketLocation(TEXT("spine_03")) + ForwardDir * 48.0f +
           FVector(0.0f, 0.0f, 16.0f);
  }
  if (Patient) {
    return Patient->GetActorLocation() + ForwardDir * 45.0f +
           FVector(0.0f, 0.0f, 95.0f);
  }
  return FVector(850.0f, 20.0f, 105.0f);
}

void AClinicalProcedureDirector::HandleTargetInteracted(int32 StepNumber) {
  UPatientProcedureComponent *ProcComp = GetProcedureComponent();

  switch (StepNumber) {
  case 8: // Posicionamento do braço na calha
    if (ProcComp) {
      ProcComp->SetArmInCollectionPose(true);
    }
    UE_LOG(LogTemp, Warning,
           TEXT("ClinicalProcedureDirector: Etapa 8 concluída! Braço posicionado na calha."));
    bWaitingForNextStep = true;
    TransitionTimer = 1.2f;
    PendingStepNumber = 9;
    break;

  case 9: // Arregaçar manga / expor fossa cubital
    if (ProcComp) {
      ProcComp->SetArmInCollectionPose(true);
      ProcComp->ExposeRightArm(true);
    }
    UE_LOG(
        LogTemp, Warning,
        TEXT(
            "ClinicalProcedureDirector: Etapa 9 concluída! Manga arregaçada."));
    bWaitingForNextStep = true;
    TransitionTimer = 2.6f;
    PendingStepNumber = 16; // Bandeja de materiais
    break;

  case 15:
  case 16: // Reunir materiais na bandeja
    if (ProcComp) {
      ProcComp->AddMaterialToTray(EClinicalMaterialItem::Tourniquet);
      ProcComp->AddMaterialToTray(EClinicalMaterialItem::NeedleWithHolder);
      ProcComp->AddMaterialToTray(EClinicalMaterialItem::CollectionTubes);
      ProcComp->AddMaterialToTray(EClinicalMaterialItem::AlcoholWipes70);
      ProcComp->AddMaterialToTray(EClinicalMaterialItem::DryCotton);
      ProcComp->AddMaterialToTray(EClinicalMaterialItem::AdhesiveBandage);
      ProcComp->AddMaterialToTray(EClinicalMaterialItem::ProcedureGloves);
    }
    UE_LOG(LogTemp, Warning,
           TEXT("ClinicalProcedureDirector: Etapas 15 e 16 concluídas! Bandeja "
                "completa."));
    bWaitingForNextStep = true;
    TransitionTimer = 1.2f;
    PendingStepNumber = 10; // Aplicar garrote
    break;

  case 10: // Aplicar o garrote
    if (ProcComp) {
      ProcComp->ApplyTourniquet(true);
    }
    UE_LOG(LogTemp, Warning,
           TEXT("ClinicalProcedureDirector: Etapa 10 concluída! Garrote "
                "aplicado."));
    bWaitingForNextStep = true;
    TransitionTimer = 1.2f;
    PendingStepNumber = 11; // Inspecionar/Palpar veias
    break;

  case 11:
  case 12: // Palpar e selecionar a Veia Mediana Cubital
    if (ProcComp) {
      ProcComp->PalpateVein(EVeinType::MedianaCubital);
      ProcComp->SelectVein(EVeinType::MedianaCubital);
    }
    UE_LOG(LogTemp, Warning,
           TEXT("ClinicalProcedureDirector: Etapas 11 e 12 concluídas! Veia "
                "Mediana Cubital selecionada."));
    bWaitingForNextStep = true;
    TransitionTimer = 1.2f;
    PendingStepNumber = 13; // Soltar o garrote
    break;

  case 13: // Soltar o garrote
    if (ProcComp) {
      ProcComp->ReleaseTourniquet();
    }
    UE_LOG(LogTemp, Warning,
           TEXT("ClinicalProcedureDirector: Etapa 13 concluída! Garrote solto, "
                "hemoconcentração prevenida."));
    bWaitingForNextStep = true;
    TransitionTimer = 1.2f;
    PendingStepNumber = 99; // Finalização
    break;

  case 99: // Procedimento completo
    bProcedureCompleted = true;
    if (ProcComp) {
      float FinalScore = ProcComp->CalculateClinicalScore();
      OnProcedureCompleted.Broadcast(FinalScore);
      UE_LOG(LogTemp, Warning,
             TEXT("ClinicalProcedureDirector: PROCEDIMENTO DE PREPARO "
                  "CONCLUÍDO! Pontuação: %.1f%%"),
             FinalScore);
    }
    break;

  default:
    break;
  }
}

AActor *AClinicalProcedureDirector::FindPatientActor() const {
  TArray<AActor *> FoundActors;
  UGameplayStatics::GetAllActorsWithTag(GetWorld(), TEXT("Patient"),
                                        FoundActors);
  if (FoundActors.Num() > 0)
    return FoundActors[0];

  UGameplayStatics::GetAllActorsWithTag(GetWorld(), TEXT("paciente"),
                                        FoundActors);
  if (FoundActors.Num() > 0)
    return FoundActors[0];

  TArray<AActor *> AllActors;
  UGameplayStatics::GetAllActorsOfClass(GetWorld(), AActor::StaticClass(),
                                        AllActors);
  for (AActor *Act : AllActors) {
    if (Act && (Act->GetName().Contains(TEXT("Patient")) ||
                Act->GetName().Contains(TEXT("Emanuel")))) {
      return Act;
    }
  }
  return nullptr;
}

UPatientProcedureComponent *
AClinicalProcedureDirector::GetProcedureComponent() const {
  AActor *Patient = FindPatientActor();
  if (Patient) {
    if (UPatientProcedureComponent *Comp =
            Patient->FindComponentByClass<UPatientProcedureComponent>()) {
      return Comp;
    }

    TArray<UChildActorComponent *> ChildComps;
    Patient->GetComponents<UChildActorComponent>(ChildComps);
    for (UChildActorComponent *Child : ChildComps) {
      if (Child && Child->GetChildActor()) {
        if (UPatientProcedureComponent *Comp =
                Child->GetChildActor()
                    ->FindComponentByClass<UPatientProcedureComponent>()) {
          return Comp;
        }
      }
    }
  }

  TArray<AActor *> AllActors;
  UGameplayStatics::GetAllActorsOfClass(GetWorld(), AActor::StaticClass(),
                                        AllActors);
  for (AActor *Act : AllActors) {
    if (Act) {
      if (UPatientProcedureComponent *Comp =
              Act->FindComponentByClass<UPatientProcedureComponent>()) {
        return Comp;
      }
    }
  }
  return nullptr;
}
