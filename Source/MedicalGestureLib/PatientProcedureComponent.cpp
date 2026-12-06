#include "PatientProcedureComponent.h"
#include "Components/ChildActorComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "PatientAnimInstance.h"
#include "PatientLookAtComponent.h"

UPatientProcedureComponent::UPatientProcedureComponent() {
  PrimaryComponentTick.bCanEverTick = true;
  PrimaryComponentTick.TickInterval = 0.033f; // ~30 Hz para eficiência
}

void UPatientProcedureComponent::BeginPlay() {
  Super::BeginPlay();

  InitializeVeinData();
  ResolvePatientReferences();
  ApplyClothingVisuals();
}

void UPatientProcedureComponent::ResolvePatientReferences() {
  AActor *Owner = GetOwner();
  if (!Owner) {
    return;
  }

  if (!LookAtComponent.IsValid()) {
    LookAtComponent = Owner->FindComponentByClass<UPatientLookAtComponent>();
    if (!LookAtComponent.IsValid()) {
      TArray<UChildActorComponent *> ChildActors;
      Owner->GetComponents<UChildActorComponent>(ChildActors);
      for (UChildActorComponent *ChildComp : ChildActors) {
        if (ChildComp && ChildComp->GetChildActor()) {
          LookAtComponent =
              ChildComp->GetChildActor()
                  ->FindComponentByClass<UPatientLookAtComponent>();
          if (LookAtComponent.IsValid()) {
            break;
          }
        }
      }
    }
  }

  if (LookAtComponent.IsValid() && !bCapturedRestingPose) {
    if (!LookAtComponent->RightArmOffset.IsZero() ||
        !LookAtComponent->RightForeArmOffset.IsZero()) {
      RestingRightClavicleOffset = LookAtComponent->RightClavicleOffset;
      RestingRightArmOffset = LookAtComponent->RightArmOffset;
      RestingRightForeArmOffset = LookAtComponent->RightForeArmOffset;
      RestingRightHandOffset = LookAtComponent->RightHandOffset;
      bCapturedRestingPose = true;
    }
  }

  auto InspectSkelArray =
      [this](const TArray<USkeletalMeshComponent *> &SkelComps) {
        for (USkeletalMeshComponent *Skel : SkelComps) {
          if (!Skel) {
            continue;
          }
          const FString CompName = Skel->GetName().ToLower();
          const FString AssetName =
              Skel->GetSkeletalMeshAsset()
                  ? Skel->GetSkeletalMeshAsset()->GetName().ToLower()
                  : FString();

          if (CompName.Contains(TEXT("torso")) ||
              CompName.Contains(TEXT("top")) ||
              CompName.Contains(TEXT("hoodie")) ||
              AssetName.Contains(TEXT("top")) ||
              AssetName.Contains(TEXT("hoodie"))) {
            TopsMesh = Skel;
          } else if (CompName.Contains(TEXT("body")) ||
                     AssetName.Contains(TEXT("body"))) {
            BodyMesh = Skel;
          }
        }
      };

  if (!TopsMesh.IsValid() || !BodyMesh.IsValid()) {
    TArray<USkeletalMeshComponent *> SkelComps;
    Owner->GetComponents<USkeletalMeshComponent>(SkelComps);
    InspectSkelArray(SkelComps);

    if (!TopsMesh.IsValid() || !BodyMesh.IsValid()) {
      TArray<UChildActorComponent *> ChildActors;
      Owner->GetComponents<UChildActorComponent>(ChildActors);
      for (UChildActorComponent *ChildComp : ChildActors) {
        if (ChildComp && ChildComp->GetChildActor()) {
          TArray<USkeletalMeshComponent *> ChildSkels;
          ChildComp->GetChildActor()->GetComponents<USkeletalMeshComponent>(
              ChildSkels);
          InspectSkelArray(ChildSkels);
        }
      }
    }
  }
}

void UPatientProcedureComponent::TickComponent(
    float DeltaTime, ELevelTick TickType,
    FActorComponentTickFunction *ThisTickFunction) {
  Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

  if (!LookAtComponent.IsValid() || !bCapturedRestingPose ||
      !TopsMesh.IsValid() || !BodyMesh.IsValid()) {
    ResolvePatientReferences();
  }

  // Atualização do torniquete e simulação hemodinâmica da veia
  if (TourniquetState == ETourniquetState::Tightened) {
    TourniquetTightDuration += DeltaTime;

    // Engurgitamento venoso fisiológico progressivo sob garroteamento
    CurrentVeinTurgor =
        FMath::FInterpTo(CurrentVeinTurgor, 1.0f, DeltaTime, 1.2f);

    // Alerta clínico de estase prolongada (> 60 segundos)
    if (TourniquetTightDuration > MaxSafeTourniquetDuration &&
        !bWarnedTourniquetOvertime) {
      bWarnedTourniquetOvertime = true;
      OnTourniquetOvertimeWarning.Broadcast(TourniquetTightDuration);
      LogClinicalError(
          10, EClinicalStepCriticality::EC,
          TEXT("Garroteamento prolongado acima de 60 segundos"),
          TEXT("Manter o garrote por mais de 1 minuto causa estase venosa, "
               "hemólise e hemoconcentração, falseando resultados de potássio, "
               "cálcio e fatores de coagulação."));
    }
  } else {
    // Quando desarmado, a veia retorna à turgência basal
    CurrentVeinTurgor =
        FMath::FInterpTo(CurrentVeinTurgor, 0.40f, DeltaTime, 0.8f);
  }

  UpdateArmOffsets(DeltaTime);
  UpdateTourniquetVisual();
  UpdateRolledSleeveCuffVisual();

  if (SleeveLookTimer > 0.0f) {
    SleeveLookTimer = FMath::Max(0.0f, SleeveLookTimer - DeltaTime);
    if (LookAtComponent.IsValid()) {
      if (SleeveLookTimer > 0.0f && BodyMesh.IsValid() &&
          BodyMesh->DoesSocketExist(TEXT("lowerarm_r")) &&
          BodyMesh->DoesSocketExist(TEXT("upperarm_r"))) {
        const FVector LookPt =
            FMath::Lerp(BodyMesh->GetSocketLocation(TEXT("lowerarm_r")),
                        BodyMesh->GetSocketLocation(TEXT("upperarm_r")), 0.25f);
        LookAtComponent->SetLookTarget(LookPt);
      } else {
        LookAtComponent->SetLookTarget(FVector::ZeroVector);
      }
    }
  }

  if (BodyMesh.IsValid()) {
    if (UPatientAnimInstance *BodyAnim =
            Cast<UPatientAnimInstance>(BodyMesh->GetAnimInstance())) {
      BodyAnim->bRightSleeveRolledUp = IsRightArmExposed();
    }
  }

  if (TopsMesh.IsValid()) {
    if (UPatientAnimInstance *TopsAnim =
            Cast<UPatientAnimInstance>(TopsMesh->GetAnimInstance())) {
      TopsAnim->bRightSleeveRolledUp = IsRightArmExposed();
      TopsAnim->bIsClothingInstance = true;
      if (BodyMesh.IsValid()) {
        TopsAnim->SourceMesh = BodyMesh.Get();
      }
    }
  }
}

void UPatientProcedureComponent::InitializeVeinData() {
  Veins.Empty();

  // 1. Veia Mediana Cubital (Primeira escolha da EERP-USP)
  FVeinInfo Mediana;
  Mediana.Type = EVeinType::MedianaCubital;
  Mediana.Name = TEXT("Veia Mediana Cubital");
  Mediana.CaliberMM = 3.6f;
  Mediana.Elasticity = 0.95f;
  Mediana.DepthMM = 1.4f;
  Mediana.bIsOptimal = true;
  Mediana.ClinicalFeedback =
      TEXT("Excelente escolha: veia mais calibrosa, fixa na aponeurose "
           "bicipital e com menor percepção dolorosa.");
  Veins.Add(EVeinType::MedianaCubital, Mediana);

  // 2. Veia Cefálica (Segunda escolha)
  FVeinInfo Cefalica;
  Cefalica.Type = EVeinType::Cefalica;
  Cefalica.Name = TEXT("Veia Cefálica");
  Cefalica.CaliberMM = 2.8f;
  Cefalica.Elasticity = 0.80f;
  Cefalica.DepthMM = 1.8f;
  Cefalica.bIsOptimal = false;
  Cefalica.ClinicalFeedback =
      TEXT("Boa escolha: veia visível no aspecto lateral, porém tem maior "
           "mobilidade lateral (tende a rolar durante a punção).");
  Veins.Add(EVeinType::Cefalica, Cefalica);

  // 3. Veia Basílica (Terceira escolha)
  FVeinInfo Basilica;
  Basilica.Type = EVeinType::Basilica;
  Basilica.Name = TEXT("Veia Basílica");
  Basilica.CaliberMM = 3.1f;
  Basilica.Elasticity = 0.75f;
  Basilica.DepthMM = 2.4f;
  Basilica.bIsOptimal = false;
  Basilica.ClinicalFeedback =
      TEXT("Atenção: veia medial profunda, localizada próxima à artéria "
           "braquial e ao nervo cutâneo antebraquial medial.");
  Veins.Add(EVeinType::Basilica, Basilica);
}

void UPatientProcedureComponent::SetArmInCollectionPose(bool bInCollection) {
  ResolvePatientReferences();
  if (bInCollection) {
    bHasActivatedArmPose = true;
  }

  if (bArmInCollectionPose != bInCollection) {
    bArmInCollectionPose = bInCollection;
    OnArmPositionChanged.Broadcast(bArmInCollectionPose);

    UE_LOG(
        LogTemp, Warning,
        TEXT("PatientProcedure: Postura de coleta do braço alterada para %s"),
        bArmInCollectionPose
            ? TEXT("COLETA (Supinado na Calha com Manga Arregaçada)")
            : TEXT("REPOUSO"));
  }
}

void UPatientProcedureComponent::UpdateArmOffsets(float DeltaTime) {
  if (!LookAtComponent.IsValid()) {
    return;
  }

  // Transiciona o peso da pose oficial do braço estendido (Sitted_Collecting_Closed)
  const float TargetAlpha = bArmInCollectionPose ? 1.0f : 0.0f;
  LookAtComponent->ArmCollectionAlpha = FMath::FInterpTo(
      LookAtComponent->ArmCollectionAlpha, TargetAlpha, DeltaTime, ArmInterpSpeed);
}

void UPatientProcedureComponent::SetClothingState(
    EPatientClothingState NewState) {
  ResolvePatientReferences();
  if (ClothingState != NewState) {
    ClothingState = NewState;
    ApplyClothingVisuals();
    OnArmExposedChanged.Broadcast(IsRightArmExposed());

    if (ClothingState == EPatientClothingState::SleeveRolledUp) {
      SleeveLookTimer = 2.1f;
    } else if (SleeveLookTimer > 0.0f) {
      SleeveLookTimer = 0.0f;
      if (LookAtComponent.IsValid()) {
        LookAtComponent->SetLookTarget(FVector::ZeroVector);
      }
    }

    UE_LOG(LogTemp, Warning,
           TEXT("PatientProcedure: Vestimenta alterada para %d (Braço Exposto: "
                "%s)"),
           static_cast<int32>(ClothingState),
           IsRightArmExposed() ? TEXT("SIM") : TEXT("NÃO"));
  }
}

void UPatientProcedureComponent::ExposeRightArm(bool bExpose) {
  SetClothingState(bExpose ? EPatientClothingState::SleeveRolledUp
                           : EPatientClothingState::DefaultHoodie);
}

void UPatientProcedureComponent::ApplyClothingVisuals() {
  ResolvePatientReferences();

  USkeletalMeshComponent *Tops = TopsMesh.Get();
  USkeletalMeshComponent *Body = BodyMesh.Get();

  if (Body) {
    if (!OriginalBodyMesh) {
      OriginalBodyMesh = Body->GetSkeletalMeshAsset();
    }
    if (!EmanuelBodySkinMaterial) {
      EmanuelBodySkinMaterial = LoadObject<UMaterialInterface>(
          nullptr,
          TEXT("/Game/MetaHumans/Emanuel/Materials/M_BodySynthesized.M_BodySynthesized"));
      if (!EmanuelBodySkinMaterial && Body->GetNumMaterials() > 0) {
        EmanuelBodySkinMaterial = Body->GetMaterial(0);
      }
    }
  }

  auto ApplyEmanuelSkin = [this, Body](float HideScaleValue) {
    if (!Body) {
      return;
    }
    const int32 NumMats = Body->GetNumMaterials();
    for (int32 MatIdx = 0; MatIdx < NumMats; ++MatIdx) {
      UMaterialInstanceDynamic *DynBody = nullptr;
      if (EmanuelBodySkinMaterial) {
        DynBody = UMaterialInstanceDynamic::Create(EmanuelBodySkinMaterial, Body);
        if (DynBody) {
          Body->SetMaterial(MatIdx, DynBody);
        }
      } else {
        DynBody = Cast<UMaterialInstanceDynamic>(Body->GetMaterial(MatIdx));
        if (!DynBody && Body->GetMaterial(MatIdx)) {
          DynBody = Body->CreateAndSetMaterialInstanceDynamic(MatIdx);
        }
      }
      if (DynBody) {
        DynBody->SetScalarParameterValue(TEXT("BodyHideScale"), HideScaleValue);
      }
    }
  };

  const bool bExposed = IsRightArmExposed();

  // 1. Troca a malha do Body para a versão com antebraços completos (Kellan) quando exposto,
  // mantendo a pele real do Emanuel e BodyHideScale = 0.0f.
  if (Body) {
    if (bExposed) {
      USkeletalMesh *FullArmsBodyMesh = LoadObject<USkeletalMesh>(
          nullptr,
          TEXT("/Game/MetaHumans/Kellan/Male/Medium/NormalWeight/Body/m_med_nrw_body.m_med_nrw_body"));
      if (FullArmsBodyMesh && Body->GetSkeletalMeshAsset() != FullArmsBodyMesh) {
        Body->SetSkeletalMesh(FullArmsBodyMesh, false);
      } else if (!FullArmsBodyMesh) {
        UE_LOG(LogTemp, Error,
               TEXT("ApplyClothingVisuals: Falha ao carregar malha com antebracos do Kellan."));
      }
      ApplyEmanuelSkin(0.0f);
    } else {
      if (OriginalBodyMesh && Body->GetSkeletalMeshAsset() != OriginalBodyMesh) {
        Body->SetSkeletalMesh(OriginalBodyMesh, false);
      }
      ApplyEmanuelSkin(1.0f);
    }
  }

  // 2. Controla a vestimenta superior (Tops/Hoodie) e sincroniza com BodyAnim no mesmo frame
  if (Body) {
    if (UPatientAnimInstance *BodyAnim =
            Cast<UPatientAnimInstance>(Body->GetAnimInstance())) {
      BodyAnim->bRightSleeveRolledUp = bExposed;
    }
  }

  if (Tops && Body) {
    if (bExposed) {
      // Desativa PostProcessAnimBP do Body na Etapa 9 para que m_med_nrw_animbp não
      // sobrescreva o Swing-Twist nem o LeftSkinTuck do antebraço esquerdo.
      Body->SetDisablePostProcessBlueprint(true);
      Body->SetTickGroup(ETickingGroup::TG_PrePhysics);

      if (Tops->LeaderPoseComponent.IsValid() ||
          !Cast<UPatientAnimInstance>(Tops->GetAnimInstance())) {
        Tops->SetLeaderPoseComponent(nullptr);
        Tops->AttachToComponent(
            Body, FAttachmentTransformRules::SnapToTargetIncludingScale);
        Tops->SetRelativeTransform(FTransform::Identity);
        Tops->SetDisablePostProcessBlueprint(true);
        Tops->VisibilityBasedAnimTickOption =
            EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
        Tops->SetTickGroup(ETickingGroup::TG_PostUpdateWork);
        Tops->SetComponentTickEnabled(true);
        Tops->AddTickPrerequisiteComponent(Body);
        Tops->SetAnimationMode(EAnimationMode::AnimationBlueprint);
        Tops->SetAnimInstanceClass(UPatientAnimInstance::StaticClass());
        if (!Tops->GetAnimInstance()) {
          Tops->InitAnim(true);
        }
      }

      if (UPatientAnimInstance *TopsAnim =
              Cast<UPatientAnimInstance>(Tops->GetAnimInstance())) {
        TopsAnim->bIsClothingInstance = true;
        TopsAnim->SourceMesh = Body;
        TopsAnim->bRightSleeveRolledUp = true;
      }
    } else {
      Body->SetDisablePostProcessBlueprint(false);
      Tops->SetTickGroup(ETickingGroup::TG_PrePhysics);
      if (UPatientAnimInstance *TopsAnim =
              Cast<UPatientAnimInstance>(Tops->GetAnimInstance())) {
        TopsAnim->bRightSleeveRolledUp = false;
      }
      if (Tops->LeaderPoseComponent.Get() != Body) {
        Tops->SetLeaderPoseComponent(Body);
      }
    }

    UE_LOG(LogTemp, Warning,
           TEXT("ApplyClothingVisuals: BodyMeshAsset=%s Tops=%s Exposed=%s "
                "LeaderPose=%s"),
           Body->GetSkeletalMeshAsset() ? *Body->GetSkeletalMeshAsset()->GetName() : TEXT("NULL"),
           *Tops->GetName(),
           bExposed ? TEXT("SIM") : TEXT("NAO"),
           Tops->LeaderPoseComponent.IsValid() ? TEXT("ATIVO") : TEXT("NONE"));

    Tops->SetVisibility(ClothingState != EPatientClothingState::TopsHidden);
  } else {
    UE_LOG(LogTemp, Error,
           TEXT("ApplyClothingVisuals: Falha ao resolver malhas! Tops=%s Body=%s"),
           Tops ? *Tops->GetName() : TEXT("NULL"),
           Body ? *Body->GetName() : TEXT("NULL"));
  }
}

void UPatientProcedureComponent::UpdateTourniquetVisual() {
  const bool bShowBand = (TourniquetState == ETourniquetState::Tightened ||
                          TourniquetState == ETourniquetState::AppliedLoosely);
  USkeletalMeshComponent *Body = BodyMesh.Get();
  if (!Body) {
    return;
  }

  if (!bShowBand) {
    if (TourniquetBandMesh) {
      TourniquetBandMesh->SetVisibility(false);
    }
    return;
  }

  if (!TourniquetBandMesh && GetOwner()) {
    TourniquetBandMesh =
        NewObject<UStaticMeshComponent>(GetOwner(), TEXT("TourniquetBandMesh"));
    if (TourniquetBandMesh) {
      TourniquetBandMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
      if (UStaticMesh *CylMesh = LoadObject<UStaticMesh>(
              nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"))) {
        TourniquetBandMesh->SetStaticMesh(CylMesh);
      }
      TourniquetBandMesh->AttachToComponent(
          Body, FAttachmentTransformRules::KeepWorldTransform);
      TourniquetBandMesh->RegisterComponent();

      if (UMaterialInterface *BaseMat = LoadObject<UMaterialInterface>(
              nullptr, TEXT("/Engine/BasicShapes/"
                            "BasicShapeMaterial.BasicShapeMaterial"))) {
        UMaterialInstanceDynamic *DynBand =
            UMaterialInstanceDynamic::Create(BaseMat, TourniquetBandMesh);
        if (DynBand) {
          DynBand->SetVectorParameterValue(
              TEXT("Color"), FLinearColor(0.05f, 0.45f, 0.85f, 1.0f));
          TourniquetBandMesh->SetMaterial(0, DynBand);
        }
      }
    }
  }

  if (TourniquetBandMesh && Body->DoesSocketExist(TEXT("upperarm_r")) &&
      Body->DoesSocketExist(TEXT("lowerarm_r"))) {
    const FVector UpperLoc = Body->GetSocketLocation(TEXT("upperarm_r"));
    const FVector LowerLoc = Body->GetSocketLocation(TEXT("lowerarm_r"));
    const FVector BandLoc =
        FMath::Lerp(LowerLoc, UpperLoc, 0.32f); // ~8 cm acima da prega cubital
    const FVector ArmAxis = (LowerLoc - UpperLoc).GetSafeNormal();
    const FRotator BandRot = FRotationMatrix::MakeFromZ(ArmAxis).Rotator();

    TourniquetBandMesh->SetWorldLocationAndRotation(BandLoc, BandRot);
    TourniquetBandMesh->SetWorldScale3D(FVector(0.095f, 0.095f, 0.022f));
    TourniquetBandMesh->SetVisibility(true);
  }
}

void UPatientProcedureComponent::UpdateRolledSleeveCuffVisual() {
  // Enquanto a manga comprida estiver inteira no casaco, mantém o cilindro auxiliar oculto
  if (RolledSleeveCuffMesh) {
    RolledSleeveCuffMesh->SetVisibility(false);
  }
}

void UPatientProcedureComponent::ApplyTourniquet(bool bTighten) {
  TourniquetState =
      bTighten ? ETourniquetState::Tightened : ETourniquetState::AppliedLoosely;
  TourniquetTightDuration = 0.0f;
  bWarnedTourniquetOvertime = false;

  UpdateTourniquetVisual();
  OnTourniquetChanged.Broadcast(TourniquetState, TourniquetTightDuration);

  UE_LOG(LogTemp, Warning,
         TEXT("PatientProcedure: Torniquete aplicado (Estado: %s)"),
         bTighten ? TEXT("APERTADO (Garroteado)") : TEXT("SOB O BRAÇO"));
}

void UPatientProcedureComponent::ReleaseTourniquet() {
  TourniquetState = ETourniquetState::Released;
  UpdateTourniquetVisual();
  OnTourniquetChanged.Broadcast(TourniquetState, TourniquetTightDuration);

  UE_LOG(LogTemp, Warning,
         TEXT("PatientProcedure: Torniquete removido após %.1f segundos"),
         TourniquetTightDuration);
}

void UPatientProcedureComponent::PalpateVein(EVeinType Vein,
                                             float TouchPressure) {
  const FVeinInfo *Info = Veins.Find(Vein);
  const float Turgor =
      Info ? (Info->Elasticity * CurrentVeinTurgor) : CurrentVeinTurgor;

  OnVeinPalpated.Broadcast(Vein, Turgor);

  UE_LOG(LogTemp, Log,
         TEXT("PatientProcedure: Veia '%s' palpada (Pressão: %.2f, Turgência: "
              "%.2f)"),
         Info ? *Info->Name : TEXT("Desconhecida"), TouchPressure, Turgor);
}

void UPatientProcedureComponent::SelectVein(EVeinType Vein) {
  SelectedVein = Vein;
  bVeinSelected = true;

  const FVeinInfo *Info = Veins.Find(Vein);
  const bool bOptimal = Info ? Info->bIsOptimal : false;
  const FString Feedback =
      Info ? Info->ClinicalFeedback : TEXT("Veia selecionada.");

  OnVeinSelected.Broadcast(Vein, bOptimal, Feedback);

  UE_LOG(LogTemp, Log,
         TEXT("PatientProcedure: Veia selecionada: %s (Recomendada: %s)"),
         Info ? *Info->Name : TEXT("Desconhecida"),
         bOptimal ? TEXT("SIM") : TEXT("NÃO"));
}

void UPatientProcedureComponent::AddMaterialToTray(EClinicalMaterialItem Item) {
  GatheredItems.Add(Item);
  const bool bComplete = IsTrayComplete();

  OnTrayMaterialUpdated.Broadcast(Item, bComplete);

  UE_LOG(LogTemp, Log,
         TEXT("PatientProcedure: Material adicionado à bandeja (%d/7 reunidos, "
              "Completo: %s)"),
         GatheredItems.Num(), bComplete ? TEXT("SIM") : TEXT("NÃO"));
}

bool UPatientProcedureComponent::IsTrayComplete() const {
  return GatheredItems.Contains(EClinicalMaterialItem::Tourniquet) &&
         GatheredItems.Contains(EClinicalMaterialItem::NeedleWithHolder) &&
         GatheredItems.Contains(EClinicalMaterialItem::CollectionTubes) &&
         GatheredItems.Contains(EClinicalMaterialItem::AlcoholWipes70) &&
         GatheredItems.Contains(EClinicalMaterialItem::DryCotton) &&
         GatheredItems.Contains(EClinicalMaterialItem::AdhesiveBandage) &&
         GatheredItems.Contains(EClinicalMaterialItem::ProcedureGloves);
}

TArray<EClinicalMaterialItem>
UPatientProcedureComponent::GetMissingItems() const {
  TArray<EClinicalMaterialItem> Missing;
  const EClinicalMaterialItem AllRequired[] = {
      EClinicalMaterialItem::Tourniquet,
      EClinicalMaterialItem::NeedleWithHolder,
      EClinicalMaterialItem::CollectionTubes,
      EClinicalMaterialItem::AlcoholWipes70,
      EClinicalMaterialItem::DryCotton,
      EClinicalMaterialItem::AdhesiveBandage,
      EClinicalMaterialItem::ProcedureGloves};

  for (EClinicalMaterialItem Item : AllRequired) {
    if (!GatheredItems.Contains(Item)) {
      Missing.Add(Item);
    }
  }
  return Missing;
}

void UPatientProcedureComponent::LogClinicalError(
    int32 StepNumber, EClinicalStepCriticality Criticality,
    const FString &Description, const FString &Justification) {
  FClinicalErrorRecord Record;
  Record.StepNumber = StepNumber;
  Record.Criticality = Criticality;
  Record.Description = Description;
  Record.ClinicalJustification = Justification;
  Record.Timestamp = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0f;

  ClinicalErrors.Add(Record);
  OnClinicalErrorLogged.Broadcast(Record);

  UE_LOG(
      LogTemp, Warning,
      TEXT("PatientProcedure: [ERRO CLÍNICO - ETAPA %d (%s)]: %s | Motivo: %s"),
      StepNumber,
      Criticality == EClinicalStepCriticality::EC
          ? TEXT("EC")
          : (Criticality == EClinicalStepCriticality::MC ? TEXT("MC")
                                                         : TEXT("C")),
      *Description, *Justification);
}

int32 UPatientProcedureComponent::GetCriticalErrorCount(
    EClinicalStepCriticality Criticality) const {
  int32 Count = 0;
  for (const FClinicalErrorRecord &Err : ClinicalErrors) {
    if (Err.Criticality == Criticality) {
      Count++;
    }
  }
  return Count;
}

float UPatientProcedureComponent::CalculateClinicalScore() const {
  // Pontuação inicial 100%
  // Penalidades por criticidade segundo referencial da EERP-USP:
  // EC (Extremamente Crítico): -20 pontos
  // MC (Muito Crítico): -10 pontos
  // C (Crítico): -5 pontos
  float Penalty = 0.0f;
  for (const FClinicalErrorRecord &Err : ClinicalErrors) {
    switch (Err.Criticality) {
    case EClinicalStepCriticality::EC:
      Penalty += 20.0f;
      break;
    case EClinicalStepCriticality::MC:
      Penalty += 10.0f;
      break;
    case EClinicalStepCriticality::C:
      Penalty += 5.0f;
      break;
    }
  }
  return FMath::Clamp(100.0f - Penalty, 0.0f, 100.0f);
}
