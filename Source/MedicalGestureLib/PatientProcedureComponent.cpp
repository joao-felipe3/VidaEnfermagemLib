#include "PatientProcedureComponent.h"
#include "AnimationRuntime.h"
#include "Components/ChildActorComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Canvas.h"
#include "Engine/CanvasRenderTarget2D.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Kismet/KismetRenderingLibrary.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "PatientAnimInstance.h"
#include "PatientLookAtComponent.h"
#include "Rendering/SkeletalMeshLODRenderData.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "Rendering/SkinWeightVertexBuffer.h"
#include "RenderingThread.h"
#include "TextureResource.h"
#include "VidaCrashTrail.h"

namespace {
// Retorna o primeiro LOD residente do corpo cujos buffers podem ser lidos na
// CPU, ou INDEX_NONE. No Quest o LOD0 do MetaHuman nao fica carregado (0
// vertices e IndexBuffer nulo); como os check() da engine somem no Shipping,
// ler LODRenderData[0] as cegas derrubava o app ao apertar o garrote.
int32 FindCpuReadableBodyLOD(const FSkeletalMeshRenderData *SRD,
                             bool bNeedIndicesAndUVs) {
  if (!SRD || SRD->LODRenderData.Num() == 0) {
    return INDEX_NONE;
  }
  const int32 FirstLOD = FMath::Clamp<int32>(SRD->CurrentFirstLODIdx, 0,
                                             SRD->LODRenderData.Num() - 1);
  for (int32 LODIdx = FirstLOD; LODIdx < SRD->LODRenderData.Num(); ++LODIdx) {
    const FSkeletalMeshLODRenderData &LOD = SRD->LODRenderData[LODIdx];
    const FPositionVertexBuffer &Positions =
        LOD.StaticVertexBuffers.PositionVertexBuffer;
    if (Positions.GetNumVertices() == 0 || !Positions.GetAllowCPUAccess() ||
        !Positions.GetVertexData()) {
      continue;
    }
    if (bNeedIndicesAndUVs) {
      const FStaticMeshVertexBuffer &UVs =
          LOD.StaticVertexBuffers.StaticMeshVertexBuffer;
      if (UVs.GetNumVertices() != Positions.GetNumVertices() ||
          UVs.GetNumTexCoords() == 0 || !UVs.GetAllowCPUAccess() ||
          !UVs.GetTexCoordData()) {
        continue;
      }
      const FRawStaticIndexBuffer16or32Interface *IndexBuffer =
          LOD.MultiSizeIndexContainer.GetIndexBuffer();
      if (!IndexBuffer || IndexBuffer->Num() < 3) {
        continue;
      }
    }
    return LODIdx;
  }
  return INDEX_NONE;
}
} // namespace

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
  UpdateTourniquetVisual(DeltaTime);
  UpdateVeinTurgorVisuals();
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
      } else if (TourniquetLookTimer <= 0.0f) {
        LookAtComponent->SetLookTarget(FVector::ZeroVector);
      }
    }
  }

  if (TourniquetLookTimer > 0.0f) {
    TourniquetLookTimer = FMath::Max(0.0f, TourniquetLookTimer - DeltaTime);
    if (LookAtComponent.IsValid()) {
      FVector BandLoc, ArmAxis, AnteriorDir;
      if (TourniquetLookTimer > 0.0f &&
          GetTourniquetArmTransform(BandLoc, ArmAxis, AnteriorDir)) {
        LookAtComponent->SetLookTarget(BandLoc);
      } else if (SleeveLookTimer <= 0.0f) {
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

  // Transiciona o peso da pose oficial do braço estendido
  // (Sitted_Collecting_Closed)
  const float TargetAlpha = bArmInCollectionPose ? 1.0f : 0.0f;
  LookAtComponent->ArmCollectionAlpha =
      FMath::FInterpTo(LookAtComponent->ArmCollectionAlpha, TargetAlpha,
                       DeltaTime, ArmInterpSpeed);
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
          nullptr, TEXT("/Game/MetaHumans/Emanuel/Materials/"
                        "M_BodySynthesized.M_BodySynthesized"));
      if (!EmanuelBodySkinMaterial && Body->GetNumMaterials() > 0) {
        EmanuelBodySkinMaterial = Body->GetMaterial(0);
      }
    }
  }

  auto ApplyEmanuelSkin = [this, Body](float HideScaleValue) {
    if (!Body) {
      return;
    }
    BodySkinMaterials.Empty();
    const int32 NumMats = Body->GetNumMaterials();
    for (int32 MatIdx = 0; MatIdx < NumMats; ++MatIdx) {
      UMaterialInstanceDynamic *DynBody = nullptr;
      if (EmanuelBodySkinMaterial) {
        DynBody =
            UMaterialInstanceDynamic::Create(EmanuelBodySkinMaterial, Body);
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
        BodySkinMaterials.Add(DynBody);
      }
    }
    bBuiltForearmVeinUVs = false;
    LastRenderedVeinTurgor = -1.0f;
  };

  const bool bExposed = IsRightArmExposed();

  // 1. Troca a malha do Body para a versão com antebraços completos (Kellan)
  // quando exposto, mantendo a pele real do Emanuel e BodyHideScale = 0.0f.
  if (Body) {
    if (bExposed) {
      USkeletalMesh *FullArmsBodyMesh = LoadObject<USkeletalMesh>(
          nullptr, TEXT("/Game/MetaHumans/Kellan/Male/Medium/NormalWeight/Body/"
                        "m_med_nrw_body.m_med_nrw_body"));
      if (FullArmsBodyMesh &&
          Body->GetSkeletalMeshAsset() != FullArmsBodyMesh) {
        Body->SetSkeletalMesh(FullArmsBodyMesh, false);
      } else if (!FullArmsBodyMesh) {
        UE_LOG(LogTemp, Error,
               TEXT("ApplyClothingVisuals: Falha ao carregar malha com "
                    "antebracos do Kellan."));
      }
      ApplyEmanuelSkin(0.0f);
    } else {
      if (OriginalBodyMesh &&
          Body->GetSkeletalMeshAsset() != OriginalBodyMesh) {
        Body->SetSkeletalMesh(OriginalBodyMesh, false);
      }
      ApplyEmanuelSkin(1.0f);
    }
  }

  // 2. Controla a vestimenta superior (Tops/Hoodie) e sincroniza com BodyAnim
  // no mesmo frame
  if (Body) {
    if (UPatientAnimInstance *BodyAnim =
            Cast<UPatientAnimInstance>(Body->GetAnimInstance())) {
      BodyAnim->bRightSleeveRolledUp = bExposed;
    }
  }

  if (Tops && Body) {
    if (bExposed) {
      // Desativa PostProcessAnimBP do Body na Etapa 9 para que m_med_nrw_animbp
      // não sobrescreva o Swing-Twist nem o LeftSkinTuck do antebraço esquerdo.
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
           Body->GetSkeletalMeshAsset()
               ? *Body->GetSkeletalMeshAsset()->GetName()
               : TEXT("NULL"),
           *Tops->GetName(), bExposed ? TEXT("SIM") : TEXT("NAO"),
           Tops->LeaderPoseComponent.IsValid() ? TEXT("ATIVO") : TEXT("NONE"));

    Tops->SetVisibility(ClothingState != EPatientClothingState::TopsHidden);
  } else {
    UE_LOG(
        LogTemp, Error,
        TEXT("ApplyClothingVisuals: Falha ao resolver malhas! Tops=%s Body=%s"),
        Tops ? *Tops->GetName() : TEXT("NULL"),
        Body ? *Body->GetName() : TEXT("NULL"));
  }
}

void UPatientProcedureComponent::MeasureArmCrossSectionIfNeeded() const {
  if (bMeasuredArmCrossSection) {
    return;
  }
  USkeletalMeshComponent *Body = BodyMesh.Get();
  USkeletalMesh *SkelAsset = Body ? Body->GetSkeletalMeshAsset() : nullptr;
  if (!SkelAsset) {
    return;
  }

  const FReferenceSkeleton &RefSkel = SkelAsset->GetRefSkeleton();
  const int32 UpIdx = RefSkel.FindBoneIndex(TEXT("upperarm_r"));
  const int32 LowIdx = RefSkel.FindBoneIndex(TEXT("lowerarm_r"));
  if (UpIdx == INDEX_NONE || LowIdx == INDEX_NONE) {
    bMeasuredArmCrossSection = true;
    return;
  }

  const FSkeletalMeshRenderData *SRD = SkelAsset->GetResourceForRendering();
  if (!SRD || SRD->LODRenderData.Num() == 0) {
    return;
  }
  const int32 MeasureLODIdx =
      FindCpuReadableBodyLOD(SRD, /*bNeedIndicesAndUVs=*/false);
  if (MeasureLODIdx == INDEX_NONE) {
    // Sem dados de vertice na CPU: mantem os raios padrao.
    bMeasuredArmCrossSection = true;
    UE_LOG(LogTemp, Warning,
           TEXT("PatientProcedure: nenhum LOD do corpo legivel na CPU; "
                "usando raios padrao do braco."));
    return;
  }

  TArray<FTransform> CompSpace;
  FAnimationRuntime::FillUpComponentSpaceTransforms(
      RefSkel, RefSkel.GetRefBonePose(), CompSpace);
  const FTransform &UpperBoneCS = CompSpace[UpIdx];
  const FVector LowerLocal =
      UpperBoneCS.InverseTransformPosition(CompSpace[LowIdx].GetLocation());
  const float BoneLen = LowerLocal.Size();
  if (BoneLen < 10.0f) {
    bMeasuredArmCrossSection = true;
    return;
  }

  // Ponto anatômico 30% acima do cotovelo (7 a 10 cm da fossa cubital)
  const FVector LocalArmAxis = LowerLocal.GetSafeNormal();
  const FVector LocalBandPivot = LowerLocal * 0.70f;
  FVector OrthoU =
      FVector::UpVector -
      LocalArmAxis * FVector::DotProduct(FVector::UpVector, LocalArmAxis);
  if (OrthoU.SizeSquared() < KINDA_SMALL_NUMBER) {
    OrthoU = FVector::ForwardVector -
             LocalArmAxis *
                 FVector::DotProduct(FVector::ForwardVector, LocalArmAxis);
  }
  OrthoU.Normalize();
  const FVector OrthoV =
      FVector::CrossProduct(LocalArmAxis, OrthoU).GetSafeNormal();

  const FSkeletalMeshLODRenderData &LOD = SRD->LODRenderData[MeasureLODIdx];
  const uint32 NumVerts =
      LOD.StaticVertexBuffers.PositionVertexBuffer.GetNumVertices();

  float MinU = 999.0f, MaxU = -999.0f;
  float MinV = 999.0f, MaxV = -999.0f;
  int32 SampleCount = 0;

  for (uint32 i = 0; i < NumVerts; ++i) {
    const FVector PComp(
        LOD.StaticVertexBuffers.PositionVertexBuffer.VertexPosition(i));
    const FVector PLocal = UpperBoneCS.InverseTransformPosition(PComp);
    const FVector Delta = PLocal - LocalBandPivot;
    const float Along = FVector::DotProduct(Delta, LocalArmAxis);
    if (FMath::Abs(Along) <= 1.8f) {
      const float U = FVector::DotProduct(Delta, OrthoU);
      const float V = FVector::DotProduct(Delta, OrthoV);
      if (U * U + V * V <= 11.0f * 11.0f) {
        MinU = FMath::Min(MinU, U);
        MaxU = FMath::Max(MaxU, U);
        MinV = FMath::Min(MinV, V);
        MaxV = FMath::Max(MaxV, V);
        ++SampleCount;
      }
    }
  }

  bMeasuredArmCrossSection = true;
  if (SampleCount >= 16) {
    const float CenterU = 0.5f * (MinU + MaxU);
    const float CenterV = 0.5f * (MinV + MaxV);
    const float RadU = FMath::Clamp(0.5f * (MaxU - MinU), 4.6f, 7.2f);
    const float RadV = FMath::Clamp(0.5f * (MaxV - MinV), 4.6f, 7.2f);
    const float MaxR = FMath::Max(RadU, RadV);
    CachedArmAntRadius = FMath::Lerp(RadU, MaxR, 0.35f);
    CachedArmLatRadius = FMath::Lerp(RadV, MaxR, 0.35f);
    CachedArmBandLocalOffset = OrthoU * CenterU + OrthoV * CenterV;

    UE_LOG(LogTemp, Warning,
           TEXT("PatientProcedure: Secao transversal do biceps medida "
                "(Samples=%d, AntR=%.2fcm, LatR=%.2fcm, Offset=%s)"),
           SampleCount, CachedArmAntRadius, CachedArmLatRadius,
           *CachedArmBandLocalOffset.ToString());
  }

  // Mede também o contorno do antebraço na fossa cubital (lowerarm_r -> hand_r)
  const int32 HandIdx = RefSkel.FindBoneIndex(TEXT("hand_r"));
  if (HandIdx != INDEX_NONE) {
    const FTransform &LowerBoneCS = CompSpace[LowIdx];
    const FVector HandLocal =
        LowerBoneCS.InverseTransformPosition(CompSpace[HandIdx].GetLocation());
    const float ForearmLen = HandLocal.Size();
    if (ForearmLen > 12.0f) {
      const FVector FAxis = HandLocal.GetSafeNormal();
      double SumR0 = 0.0, SumR1 = 0.0;
      int32 C0 = 0, C1 = 0;
      for (uint32 i = 0; i < NumVerts; ++i) {
        const FVector PComp(
            LOD.StaticVertexBuffers.PositionVertexBuffer.VertexPosition(i));
        const FVector PLocal = LowerBoneCS.InverseTransformPosition(PComp);
        const float Along = FVector::DotProduct(PLocal, FAxis);
        const FVector Radial = PLocal - FAxis * Along;
        const float R = Radial.Size();
        if (R > 2.0f && R < 9.5f) {
          if (Along >= -1.2f && Along <= 1.8f) {
            SumR0 += R;
            ++C0;
          } else if (Along >= 4.2f && Along <= 7.2f) {
            SumR1 += R;
            ++C1;
          }
        }
      }
      if (C0 >= 12) {
        CachedFossaElbowRadius = FMath::Clamp((float)(SumR0 / C0), 3.6f, 6.2f);
      }
      if (C1 >= 12) {
        CachedFossaForearmRadius =
            FMath::Clamp((float)(SumR1 / C1), 3.2f, 5.8f);
      }
    }
  }
}

void UPatientProcedureComponent::GetTourniquetArmRadii(
    float &OutAnteriorRadius, float &OutLateralRadius) const {
  MeasureArmCrossSectionIfNeeded();
  OutAnteriorRadius = CachedArmAntRadius;
  OutLateralRadius = CachedArmLatRadius;
}

void UPatientProcedureComponent::SetTourniquetVisualPreview(
    float TightnessAlpha, bool bUpwardTips) {
  ManualTightnessPreview = FMath::Clamp(TightnessAlpha, 0.0f, 1.0f);
  bTourniquetTipsUpward = bUpwardTips;
}

bool UPatientProcedureComponent::GetTourniquetArmTransform(
    FVector &OutBandLocation, FVector &OutArmAxis,
    FVector &OutAnteriorDir) const {
  USkeletalMeshComponent *Body = BodyMesh.Get();
  if (!Body || !Body->DoesSocketExist(TEXT("upperarm_r")) ||
      !Body->DoesSocketExist(TEXT("lowerarm_r"))) {
    return false;
  }

  MeasureArmCrossSectionIfNeeded();

  const FTransform UpperXform = Body->GetSocketTransform(TEXT("upperarm_r"));
  const FVector UpperLoc = UpperXform.GetLocation();
  const FVector LowerLoc = Body->GetSocketLocation(TEXT("lowerarm_r"));
  OutBandLocation = FMath::Lerp(LowerLoc, UpperLoc, 0.30f) +
                    UpperXform.TransformVectorNoScale(CachedArmBandLocalOffset);
  OutArmAxis = (LowerLoc - UpperLoc).GetSafeNormal();

  const FVector ChestForward =
      Body->GetComponentTransform()
          .TransformVectorNoScale(FVector(0.0f, 1.0f, 0.0f))
          .GetSafeNormal();
  FVector DesiredUp =
      (FVector::UpVector * 0.78f + ChestForward * 0.45f).GetSafeNormal();
  FVector Perp =
      DesiredUp - OutArmAxis * FVector::DotProduct(DesiredUp, OutArmAxis);
  if (Perp.SizeSquared() < KINDA_SMALL_NUMBER) {
    Perp = FVector::CrossProduct(OutArmAxis, FVector::RightVector);
  }
  OutAnteriorDir = Perp.GetSafeNormal();
  return true;
}

bool UPatientProcedureComponent::GetCubitalFossaLocation(
    FVector &OutFossaLocation) const {
  USkeletalMeshComponent *Body = BodyMesh.Get();
  if (!Body || !Body->DoesSocketExist(TEXT("lowerarm_r"))) {
    return false;
  }
  const FVector LowerLoc = Body->GetSocketLocation(TEXT("lowerarm_r"));
  FVector FossaNormal = FVector::UpVector;
  if (Body->DoesSocketExist(TEXT("hand_r"))) {
    const FVector ForearmAxis =
        (Body->GetSocketLocation(TEXT("hand_r")) - LowerLoc).GetSafeNormal();
    const FVector Proj =
        FVector::UpVector -
        ForearmAxis * FVector::DotProduct(FVector::UpVector, ForearmAxis);
    if (Proj.SizeSquared() > KINDA_SMALL_NUMBER) {
      FossaNormal = Proj.GetSafeNormal();
    }
  }
  OutFossaLocation = LowerLoc + FossaNormal * 4.0f;
  return true;
}

bool UPatientProcedureComponent::GetVeinWorldPoint(
    EVeinType Vein, FVector &OutPoint, FVector &OutSurfaceNormal) const {
  USkeletalMeshComponent *Body = BodyMesh.Get();
  if (!Body || !Body->DoesSocketExist(TEXT("lowerarm_r")) ||
      !Body->DoesSocketExist(TEXT("hand_r"))) {
    return false;
  }

  MeasureArmCrossSectionIfNeeded();

  const FVector LowerLoc = Body->GetSocketLocation(TEXT("lowerarm_r"));
  const FVector HandLoc = Body->GetSocketLocation(TEXT("hand_r"));
  const FVector ForearmAxis = (HandLoc - LowerLoc).GetSafeNormal();

  FVector FossaUp =
      FVector::UpVector -
      ForearmAxis * FVector::DotProduct(FVector::UpVector, ForearmAxis);
  if (FossaUp.SizeSquared() < KINDA_SMALL_NUMBER) {
    FossaUp = FVector::UpVector;
  }
  FossaUp.Normalize();
  const FVector LateralAxis =
      FVector::CrossProduct(FossaUp, ForearmAxis).GetSafeNormal();

  // Pontos ao longo da curva exata de cada veia em BuildForearmVeinUVPaths
  constexpr float BaseShiftRad = -0.66f;
  float AlongCm = 3.1f;
  float LatCm = 0.0f;
  if (Vein == EVeinType::Cefalica) {
    // T = 0.62 ao longo da Cefálica
    constexpr float T = 0.62f;
    AlongCm = FMath::Lerp(0.6f, 5.8f, T);
    LatCm = 0.95f + 0.22f * FMath::Sin(T * PI) - 0.10f * T;
  } else if (Vein == EVeinType::Basilica) {
    // T = 0.35 ao longo da Basílica
    constexpr float T = 0.35f;
    AlongCm = FMath::Lerp(0.7f, 5.6f, T);
    LatCm = -0.95f - 0.20f * FMath::Sin(T * PI) + 0.10f * T;
  } else {
    // T = 0.50 no centro da Mediana Cubital
    constexpr float T = 0.50f;
    AlongCm = FMath::Lerp(1.8f, 3.9f, T) + 0.25f * FMath::Sin(T * PI);
    LatCm = FMath::Lerp(0.98f, -0.96f, T);
  }

  const float SurfAngle = BaseShiftRad + (LatCm / 5.0f);
  OutSurfaceNormal =
      (FossaUp * FMath::Cos(SurfAngle) + LateralAxis * FMath::Sin(SurfAngle))
          .GetSafeNormal();
  const float TaperFrac = FMath::Clamp(AlongCm / 6.0f, 0.0f, 1.0f);
  const float SkinR =
      FMath::Lerp(CachedFossaElbowRadius, CachedFossaForearmRadius, TaperFrac);
  OutPoint = LowerLoc + ForearmAxis * AlongCm + OutSurfaceNormal * SkinR;
  return true;
}

void UPatientProcedureComponent::UpdateTourniquetVisual(float DeltaTime) {
  const bool bActiveBand =
      (TourniquetState == ETourniquetState::Tightened ||
       TourniquetState == ETourniquetState::AppliedLoosely);
  if (TourniquetState == ETourniquetState::Released &&
      TourniquetReleaseFade > 0.0f) {
    TourniquetReleaseFade = FMath::Max(0.0f, TourniquetReleaseFade - DeltaTime);
  }

  const bool bShowBand = bActiveBand || (TourniquetReleaseFade > 0.0f);
  USkeletalMeshComponent *Body = BodyMesh.Get();
  if (!Body) {
    return;
  }

  if (!bShowBand) {
    if (TourniquetBandMesh) {
      TourniquetBandMesh->SetVisibility(false);
    }
    if (TourniquetBuckleMesh) {
      TourniquetBuckleMesh->SetVisibility(false);
    }
    for (UStaticMeshComponent *TailMesh : TourniquetTailMeshes) {
      if (TailMesh) {
        TailMesh->SetVisibility(false);
      }
    }
    return;
  }

  if (!bLoadedBuckleAssets) {
    bLoadedBuckleAssets = true;
    BuckleOpenMeshAsset = LoadObject<UStaticMesh>(
        nullptr,
        TEXT("/Game/RefAssets/VIDAEnfermagem/Pickables/TourniquetBuckle/"
             "S_TourniquetBuckle_Open.S_TourniquetBuckle_Open"));
    BuckleClosedMeshAsset = LoadObject<UStaticMesh>(
        nullptr,
        TEXT("/Game/RefAssets/VIDAEnfermagem/Pickables/TourniquetBuckle/"
             "S_TourniquetBuckle_Closed.S_TourniquetBuckle_Closed"));
  }

  auto EnsureBlueGrayMaterials = [&](UStaticMeshComponent *MeshComp) {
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
  };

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
        TourniquetBandMaterial =
            UMaterialInstanceDynamic::Create(BaseMat, TourniquetBandMesh);
        if (TourniquetBandMaterial) {
          TourniquetBandMaterial->SetVectorParameterValue(
              TEXT("Color"), FLinearColor(0.05f, 0.42f, 0.88f, 1.0f));
          TourniquetBandMesh->SetMaterial(0, TourniquetBandMaterial);
        }
      }
    }
  }

  if (!TourniquetBuckleMesh && GetOwner()) {
    TourniquetBuckleMesh = NewObject<UStaticMeshComponent>(
        GetOwner(), TEXT("TourniquetBuckleMesh"));
    if (TourniquetBuckleMesh) {
      TourniquetBuckleMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
      if (BuckleClosedMeshAsset || BuckleOpenMeshAsset) {
        TourniquetBuckleMesh->SetStaticMesh(BuckleOpenMeshAsset
                                                ? BuckleOpenMeshAsset.Get()
                                                : BuckleClosedMeshAsset.Get());
      }
      TourniquetBuckleMesh->AttachToComponent(
          Body, FAttachmentTransformRules::KeepWorldTransform);
      TourniquetBuckleMesh->RegisterComponent();
      EnsureBlueGrayMaterials(TourniquetBuckleMesh);
    }
  }

  if (TourniquetTailMeshes.Num() == 0 && GetOwner()) {
    UStaticMesh *CubeMesh =
        LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
    UMaterialInterface *BlueMat = LoadObject<UMaterialInterface>(
        nullptr, TEXT("/Game/RefAssets/VIDAEnfermagem/MaterialLibrary/"
                      "SimpleColors/M_Blue.M_Blue"));
    for (int32 i = 0; i < 2; ++i) {
      const FName TailName(*FString::Printf(TEXT("TourniquetTail_%d"), i));
      if (UStaticMeshComponent *Tail =
              NewObject<UStaticMeshComponent>(GetOwner(), TailName)) {
        Tail->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        if (CubeMesh) {
          Tail->SetStaticMesh(CubeMesh);
        }
        if (BlueMat) {
          Tail->SetMaterial(0, BlueMat);
        } else if (TourniquetBandMaterial) {
          Tail->SetMaterial(0, TourniquetBandMaterial);
        }
        Tail->AttachToComponent(Body,
                                FAttachmentTransformRules::KeepWorldTransform);
        Tail->RegisterComponent();
        TourniquetTailMeshes.Add(Tail);
      }
    }
  }

  const float TargetTight =
      (TourniquetState == ETourniquetState::Tightened)
          ? 1.0f
          : (ManualTightnessPreview >= 0.0f ? ManualTightnessPreview : 0.0f);
  TourniquetVisualTightness =
      FMath::FInterpTo(TourniquetVisualTightness, TargetTight, DeltaTime, 8.0f);

  FVector BandLoc, ArmAxis, AnteriorDir;
  if (GetTourniquetArmTransform(BandLoc, ArmAxis, AnteriorDir)) {
    float AntRadius = 5.55f, LatRadius = 5.75f;
    GetTourniquetArmRadii(AntRadius, LatRadius);
    const FVector SideDir =
        FVector::CrossProduct(ArmAxis, AnteriorDir).GetSafeNormal();

    const float ReleaseExpand =
        (TourniquetState == ETourniquetState::Released) ? 1.16f : 1.0f;
    const float RadialPad =
        FMath::Lerp(0.75f, 0.20f, TourniquetVisualTightness);
    const float BandAntRadius = (AntRadius + RadialPad) * ReleaseExpand;
    const float BandLatRadius = (LatRadius + RadialPad) * ReleaseExpand;
    const FRotator BandRot =
        FRotationMatrix::MakeFromZX(ArmAxis, AnteriorDir).Rotator();

    // Faixa elástica azul contornando exatamente o bíceps medido (2.6 cm de
    // largura)
    if (TourniquetBandMesh) {
      TourniquetBandMesh->SetWorldLocationAndRotation(BandLoc, BandRot);
      TourniquetBandMesh->SetWorldScale3D(
          FVector((BandAntRadius * 2.0f) / 100.0f,
                  (BandLatRadius * 2.0f) / 100.0f, 0.026f));
      TourniquetBandMesh->SetVisibility(true);
    }

    if (TourniquetBandMaterial) {
      const FLinearColor BandColor = FMath::Lerp(
          FLinearColor(0.08f, 0.54f, 0.94f, 1.0f),
          FLinearColor(0.03f, 0.34f, 0.80f, 1.0f), TourniquetVisualTightness);
      TourniquetBandMaterial->SetVectorParameterValue(TEXT("Color"), BandColor);
    }

    // Mantém o mesmo anel+fivela fechado desde o momento em que envolve o braço
    // (apenas mais frouxo enquanto não é apertado, apertando ao puxar a trava)
    if (TourniquetBuckleMesh) {
      UStaticMesh *WantedMesh = BuckleClosedMeshAsset
                                    ? BuckleClosedMeshAsset.Get()
                                    : BuckleOpenMeshAsset.Get();
      if (WantedMesh && TourniquetBuckleMesh->GetStaticMesh() != WantedMesh) {
        TourniquetBuckleMesh->SetStaticMesh(WantedMesh);
        EnsureBlueGrayMaterials(TourniquetBuckleMesh);
      }

      if (WantedMesh == BuckleClosedMeshAsset.Get() && WantedMesh) {
        // S_TourniquetBuckle_Closed: o furo da alça passa pelo eixo Y local!
        // LoopCenter local = (0.86, 0.968, 0.213), Diametro loop = 1.307,
        // largura Y = 0.548 Direcao da trava (Sec[1]) no plano X-Z = (0.739, 0,
        // 0.674)
        const FVector LoopX =
            (AnteriorDir * 0.739f + SideDir * 0.674f).GetSafeNormal();
        const FRotator BuckleRot =
            FRotationMatrix::MakeFromXY(LoopX, ArmAxis).Rotator();
        const float MaxDiam =
            FMath::Max(BandAntRadius, BandLatRadius) * 2.0f + 0.35f;
        const float LoopScaleXZ = MaxDiam / 1.307f;
        const float LoopScaleY = 2.8f / 0.548f;
        const FVector LoopScale(LoopScaleXZ, LoopScaleY, LoopScaleXZ);
        const FVector CenterOffset =
            BuckleRot.RotateVector(FVector(0.86f, 0.968f, 0.213f) * LoopScale);
        TourniquetBuckleMesh->SetWorldLocationAndRotation(
            BandLoc - CenterOffset, BuckleRot);
        TourniquetBuckleMesh->SetWorldScale3D(LoopScale);
        TourniquetBuckleMesh->SetVisibility(true);
      }
    }

    // Duas pontas elásticas saindo da trava (para cima rumo ao ombro quando
    // correto, ou p/ baixo no erro EC)
    const FVector TipDirAlongArm = bTourniquetTipsUpward ? -ArmAxis : ArmAxis;
    const FVector ClaspSurfaceSpot =
        BandLoc + AnteriorDir * (BandAntRadius + 0.95f);
    for (int32 i = 0; i < TourniquetTailMeshes.Num(); ++i) {
      UStaticMeshComponent *Tail = TourniquetTailMeshes[i];
      if (!Tail) {
        continue;
      }
      const float SideSign = (i == 0) ? -1.0f : 1.0f;
      const float TailLen = FMath::Lerp(3.6f, 6.8f, TourniquetVisualTightness);
      const FVector TailDir = (TipDirAlongArm * 0.90f + AnteriorDir * 0.36f +
                               SideDir * (SideSign * 0.22f))
                                  .GetSafeNormal();
      const FRotator TailRot =
          FRotationMatrix::MakeFromZX(TailDir, AnteriorDir).Rotator();
      const FVector TailPos = ClaspSurfaceSpot + SideDir * (SideSign * 0.65f) +
                              TailDir * (TailLen * 0.45f);
      Tail->SetWorldLocationAndRotation(TailPos, TailRot);
      Tail->SetWorldScale3D(FVector(0.0028f, 0.0135f, TailLen / 100.0f));
      Tail->SetVisibility(bShowBand);
    }
  }
}

void UPatientProcedureComponent::EnsureVeinSkinResources() {
  if (!BaseSkinColorTexture) {
    if (EmanuelBodySkinMaterial) {
      UTexture *ParamTex = nullptr;
      if (EmanuelBodySkinMaterial->GetTextureParameterValue(
              FMaterialParameterInfo(TEXT("Color_MAIN")), ParamTex)) {
        BaseSkinColorTexture = Cast<UTexture2D>(ParamTex);
      }
    }
    if (!BaseSkinColorTexture) {
      BaseSkinColorTexture = LoadObject<UTexture2D>(
          nullptr,
          TEXT("/Game/MetaHumans/Emanuel/Body/BodyBaseColor.BodyBaseColor"));
    }
  }

  if (!SkinVeinRenderTarget && BaseSkinColorTexture && GetWorld()) {
    VidaCrashTrail::Mark(TEXT("veias: criando textura da pele"));
    const bool bSrcSRGB = BaseSkinColorTexture->SRGB;
    const int32 RTSize = 2048;
    SkinVeinRenderTarget = NewObject<UCanvasRenderTarget2D>(
        GetOwner() ? Cast<UObject>(GetOwner()) : Cast<UObject>(this),
        TEXT("EmanuelVeinSkinRT"));
    if (SkinVeinRenderTarget) {
      SkinVeinRenderTarget->RenderTargetFormat =
          bSrcSRGB ? RTF_RGBA8_SRGB : RTF_RGBA8;
      SkinVeinRenderTarget->SRGB = bSrcSRGB;
      // TargetGamma = 1.0 evita dupla conversao pow(1/2.2) pelo Canvas quando
      // ETextureCreateFlags::SRGB ja realiza Linear -> sRGB no hardware da GPU
      SkinVeinRenderTarget->TargetGamma = 1.0f;
      SkinVeinRenderTarget->bAutoGenerateMips = false;
      SkinVeinRenderTarget->AddressX = TA_Wrap;
      SkinVeinRenderTarget->AddressY = TA_Wrap;
      SkinVeinRenderTarget->ClearColor = FLinearColor::Black;
      SkinVeinRenderTarget->InitCustomFormat(RTSize, RTSize, PF_B8G8R8A8,
                                             !bSrcSRGB);
      SkinVeinRenderTarget->UpdateResourceImmediate(false);
    }
  }

  if (!VeinBrushTexture) {
    VidaCrashTrail::Mark(TEXT("veias: criando pincel"));
    constexpr int32 BrushDim = 64;
    VeinBrushTexture =
        UTexture2D::CreateTransient(BrushDim, BrushDim, PF_B8G8R8A8);
    if (VeinBrushTexture) {
      VeinBrushTexture->SRGB = true;
      VeinBrushTexture->AddressX = TA_Clamp;
      VeinBrushTexture->AddressY = TA_Clamp;
      if (FTexturePlatformData *PlatData =
              VeinBrushTexture->GetPlatformData()) {
        if (PlatData->Mips.Num() > 0) {
          FByteBulkData &Bulk = PlatData->Mips[0].BulkData;
          if (uint8 *Pixels =
                  static_cast<uint8 *>(Bulk.Lock(LOCK_READ_WRITE))) {
            const float Half = (BrushDim - 1) * 0.5f;
            for (int32 y = 0; y < BrushDim; ++y) {
              for (int32 x = 0; x < BrushDim; ++x) {
                const float dx = (x - Half) / Half;
                const float dy = (y - Half) / Half;
                const float r2 = dx * dx + dy * dy;
                const float AlphaF =
                    (r2 >= 1.0f) ? 0.0f : FMath::Exp(-3.6f * r2) * (1.0f - r2);
                const int32 Idx = (y * BrushDim + x) * 4;
                Pixels[Idx + 0] = 255; // B
                Pixels[Idx + 1] = 255; // G
                Pixels[Idx + 2] = 255; // R
                Pixels[Idx + 3] = static_cast<uint8>(
                    FMath::Clamp(AlphaF * 255.0f, 0.0f, 255.0f));
              }
            }
            Bulk.Unlock();
          }
        }
      }
      VeinBrushTexture->UpdateResource();
    }
  }
}

void UPatientProcedureComponent::BuildForearmVeinUVPaths(
    const FVector &WorldFossaUp, const FVector &WorldLateral) {
  bBuiltForearmVeinUVs = true;
  ForearmVeinUVPaths.Reset();

  USkeletalMeshComponent *Body = BodyMesh.Get();
  USkeletalMesh *SkelAsset = Body ? Body->GetSkeletalMeshAsset() : nullptr;
  if (!SkelAsset || !SkelAsset->GetResourceForRendering() ||
      !Body->DoesSocketExist(TEXT("lowerarm_r")) ||
      !Body->DoesSocketExist(TEXT("hand_r"))) {
    return;
  }
  const FSkeletalMeshRenderData *SRD = SkelAsset->GetResourceForRendering();
  const int32 LODIdx = FindCpuReadableBodyLOD(SRD, /*bNeedIndicesAndUVs=*/true);
  if (LODIdx == INDEX_NONE) {
    // Sem malha legivel na CPU (ex.: LOD0 removido no Quest): segue o
    // procedimento sem pintar as veias, em vez de derrubar o app.
    VidaCrashTrail::Mark(TEXT("veias: nenhum LOD legivel na CPU, sem pintura"));
    UE_LOG(LogTemp, Warning,
           TEXT("PatientProcedure: nenhum LOD do corpo com indices/UVs na CPU; "
                "veias nao serao pintadas na pele."));
    return;
  }

  const FSkeletalMeshLODRenderData &LOD = SRD->LODRenderData[LODIdx];
  const uint32 NumVerts =
      LOD.StaticVertexBuffers.PositionVertexBuffer.GetNumVertices();
  VidaCrashTrail::Mark(FString::Printf(
      TEXT("veias: ler braco (LOD %d, %u vertices)"), LODIdx, NumVerts));
  TArray<uint32> Indices;
  LOD.MultiSizeIndexContainer.GetIndexBuffer(Indices);
  VidaCrashTrail::Mark(
      FString::Printf(TEXT("veias: calcular pele (%d indices)"), Indices.Num()));

  // Avalia os vértices deformados NA POSE ATIVA DE COLETA (inclui lowerarm_twist_01_r / 02_r),
  // garantindo alinhamento exato com GetVeinWorldPoint (os 3 discos na pele)!
  // So quando os pesos de skin tambem estao na CPU; senao usa a pose de bind.
  TArray<FVector3f> SkinnedVertsCS;
  FSkinWeightVertexBuffer *SkinWeights = Body->GetSkinWeightBuffer(LODIdx);
  if (SkinWeights && SkinWeights->GetNeedsCPUAccess() &&
      SkinWeights->GetNumVertices() == NumVerts) {
    // CacheRefToLocalMatrices le as transformacoes do componente base (leader
    // pose) e so tem check() para o tamanho: valida aqui para o Shipping.
    const USkinnedMeshComponent *BaseComp = Body->GetBaseComponent();
    if (BaseComp &&
        BaseComp->GetComponentSpaceTransforms().Num() >=
            SkelAsset->GetRefBasesInvMatrix().Num()) {
      TArray<FMatrix44f> CachedRefToLocals;
      Body->CacheRefToLocalMatrices(CachedRefToLocals);
      if (CachedRefToLocals.Num() > 0) {
        USkinnedMeshComponent::ComputeSkinnedPositions(
            Body, SkinnedVertsCS, CachedRefToLocals, LOD, *SkinWeights);
      }
    }
  }
  const bool bUseSkinned = ((uint32)SkinnedVertsCS.Num() == NumVerts);
  VidaCrashTrail::Mark(TEXT("veias: mapear trajetos"));

  const FTransform BodyXform = Body->GetComponentTransform();
  const FVector LowerCS = BodyXform.InverseTransformPosition(
      Body->GetSocketLocation(TEXT("lowerarm_r")));
  const FVector HandCS = BodyXform.InverseTransformPosition(
      Body->GetSocketLocation(TEXT("hand_r")));
  const FVector ForearmDeltaCS = HandCS - LowerCS;
  if (ForearmDeltaCS.SizeSquared() < 100.0f) {
    return;
  }
  const FVector CSForearmAxis = ForearmDeltaCS.GetSafeNormal();
  FVector CSUp = BodyXform.InverseTransformVectorNoScale(WorldFossaUp);
  CSUp = (CSUp - CSForearmAxis * FVector::DotProduct(CSUp, CSForearmAxis))
             .GetSafeNormal();
  FVector CSLat = BodyXform.InverseTransformVectorNoScale(WorldLateral);
  CSLat = (CSLat - CSForearmAxis * FVector::DotProduct(CSLat, CSForearmAxis))
              .GetSafeNormal();
  if (CSUp.IsNearlyZero() || CSLat.IsNearlyZero()) {
    return;
  }

  auto GetVertCS = [&](uint32 VertIdx) -> FVector {
    if (bUseSkinned) {
      return FVector(SkinnedVertsCS[VertIdx]);
    }
    return FVector(
        LOD.StaticVertexBuffers.PositionVertexBuffer.VertexPosition(VertIdx));
  };

  struct FFossaTri {
    FVector P0, P1, P2;
    FVector2D UV0, UV1, UV2;
  };
  TArray<FFossaTri> FossaTris;
  FossaTris.Reserve(512);

  for (int32 t = 0; t + 2 < Indices.Num(); t += 3) {
    const uint32 I0 = Indices[t];
    const uint32 I1 = Indices[t + 1];
    const uint32 I2 = Indices[t + 2];
    if (I0 >= NumVerts || I1 >= NumVerts || I2 >= NumVerts) {
      continue;
    }
    const FVector P0 = GetVertCS(I0) - LowerCS;
    const float Along0 = FVector::DotProduct(P0, CSForearmAxis);
    if (Along0 < -2.2f || Along0 > 8.2f) {
      continue;
    }
    const FVector Rad0 = P0 - CSForearmAxis * Along0;
    if (Rad0.SizeSquared() > 8.5f * 8.5f ||
        FVector::DotProduct(Rad0, CSUp) < -1.0f) {
      continue;
    }

    const FVector P1 = GetVertCS(I1) - LowerCS;
    const FVector P2 = GetVertCS(I2) - LowerCS;

    const FVector2f rawUV0 =
        LOD.StaticVertexBuffers.StaticMeshVertexBuffer.GetVertexUV(I0, 0);
    const FVector2f rawUV1 =
        LOD.StaticVertexBuffers.StaticMeshVertexBuffer.GetVertexUV(I1, 0);
    const FVector2f rawUV2 =
        LOD.StaticVertexBuffers.StaticMeshVertexBuffer.GetVertexUV(I2, 0);
    const FVector2D UV0(rawUV0.X, rawUV0.Y);
    const FVector2D UV1(rawUV1.X, rawUV1.Y);
    const FVector2D UV2(rawUV2.X, rawUV2.Y);

    // Ignora triangulos que cruzam costura UV
    if (FVector2D::DistSquared(UV0, UV1) > 0.04f ||
        FVector2D::DistSquared(UV1, UV2) > 0.04f ||
        FVector2D::DistSquared(UV2, UV0) > 0.04f) {
      continue;
    }

    FossaTris.Add({P0, P1, P2, UV0, UV1, UV2});
  }

  if (FossaTris.Num() == 0) {
    return;
  }

  auto ProjectPointToUV = [&](const FVector &Pt, FVector2D &OutUV) -> bool {
    float BestDistSq = FLT_MAX;
    bool bFound = false;
    for (const FFossaTri &Tri : FossaTris) {
      const FVector Closest =
          FMath::ClosestPointOnTriangleToPoint(Pt, Tri.P0, Tri.P1, Tri.P2);
      const float DSq = FVector::DistSquared(Pt, Closest);
      if (DSq < BestDistSq) {
        BestDistSq = DSq;
        const FVector Bary =
            FMath::ComputeBaryCentric2D(Closest, Tri.P0, Tri.P1, Tri.P2);
        const FVector2D RawUV =
            Tri.UV0 * Bary.X + Tri.UV1 * Bary.Y + Tri.UV2 * Bary.Z;
        auto Wrap01 = [](double V) -> double {
          double R = FMath::Fmod(V, 1.0);
          return (R < 0.0) ? (R + 1.0) : R;
        };
        OutUV = FVector2D(Wrap01(RawUV.X), Wrap01(RawUV.Y));
        bFound = true;
      }
    }
    return bFound;
  };

  constexpr int32 NumSamples = 26;
  ForearmVeinUVPaths.SetNum(3);
  // Mesmo BaseShiftRad = -0.66f de GetVeinWorldPoint (logo abaixo dos 3 discos!)
  constexpr float BaseShiftRad = -0.66f;
  for (int32 v = 0; v < 3; ++v) {
    for (int32 s = 0; s < NumSamples; ++s) {
      const float T = (float)s / (float)(NumSamples - 1);
      float AlongCm = 0.0f;
      float LatCm = 0.0f;
      if (v == 0) {
        // Cefálica (borda externa da fossa cubital)
        AlongCm = FMath::Lerp(0.6f, 5.8f, T);
        LatCm = 0.95f + 0.22f * FMath::Sin(T * PI) - 0.10f * T;
      } else if (v == 1) {
        // Basílica (borda interna da fossa cubital)
        AlongCm = FMath::Lerp(0.7f, 5.6f, T);
        LatCm = -0.95f - 0.20f * FMath::Sin(T * PI) + 0.10f * T;
      } else {
        // Mediana Cubital (ponte oblíqua central na fossa cubital)
        AlongCm = FMath::Lerp(1.8f, 3.9f, T) + 0.25f * FMath::Sin(T * PI);
        LatCm = FMath::Lerp(0.98f, -0.96f, T);
      }
      const float SurfAngle = BaseShiftRad + (LatCm / 5.0f);
      const FVector RadialDir =
          (CSUp * FMath::Cos(SurfAngle) + CSLat * FMath::Sin(SurfAngle))
              .GetSafeNormal();
      const FVector QueryPt = CSForearmAxis * AlongCm + RadialDir * 5.2f;
      FVector2D UV;
      if (ProjectPointToUV(QueryPt, UV)) {
        ForearmVeinUVPaths[v].Add(UV);
      }
    }
  }

  UE_LOG(LogTemp, Warning,
         TEXT("PatientProcedure: Mapeamento UV skinned da fossa cubital gerado "
              "(LOD=%d, Skinned=%d, Tris=%d, Cef=%d, Bas=%d, Med=%d)."),
         LODIdx, bUseSkinned ? 1 : 0, FossaTris.Num(), ForearmVeinUVPaths[0].Num(),
         ForearmVeinUVPaths[1].Num(), ForearmVeinUVPaths[2].Num());
}

void UPatientProcedureComponent::RedrawSkinVeins(float TurgorAlpha) {
  EnsureVeinSkinResources();
  if (!BaseSkinColorTexture || !SkinVeinRenderTarget) {
    return;
  }

  auto AssignSkinTexture = [&](UTexture *TexToAssign) {
    for (const TWeakObjectPtr<UMaterialInstanceDynamic> &WeakMat :
         BodySkinMaterials) {
      if (UMaterialInstanceDynamic *Mat = WeakMat.Get()) {
        Mat->SetTextureParameterValue(TEXT("Color_MAIN"), TexToAssign);
      }
    }
  };

  if (TurgorAlpha <= 0.02f || ForearmVeinUVPaths.Num() == 0) {
    AssignSkinTexture(BaseSkinColorTexture);
    LastRenderedVeinTurgor = 0.0f;
    return;
  }

  VidaCrashTrail::Mark(
      FString::Printf(TEXT("veias: desenhar %.2f"), TurgorAlpha));
  // Nos primeiros desenhos, espera a renderização antes do próximo registro
  static int32 TracedDraws = 0;
  const bool bWaitRender = TracedDraws++ < 3;

  UCanvas *Canvas = nullptr;
  FVector2D CanvasSize = FVector2D::ZeroVector;
  FDrawToRenderTargetContext Context;
  UKismetRenderingLibrary::BeginDrawCanvasToRenderTarget(
      this, SkinVeinRenderTarget, Canvas, CanvasSize, Context);

  if (Canvas && CanvasSize.X > 1.0f) {
    // 1. Copia a textura original real do Emanuel como base 100% fiel
    Canvas->K2_DrawTexture(BaseSkinColorTexture, FVector2D::ZeroVector,
                           CanvasSize, FVector2D::ZeroVector,
                           FVector2D::UnitVector, FLinearColor::White,
                           BLEND_Opaque);

    if (VeinBrushTexture) {
      for (int32 v = 0; v < ForearmVeinUVPaths.Num(); ++v) {
        const TArray<FVector2D> &Path = ForearmVeinUVPaths[v];
        if (Path.Num() < 2) {
          continue;
        }
        const float VesselThickMul = (v == 2) ? 1.18f : 0.96f;

        for (int32 s = 0; s + 1 < Path.Num(); ++s) {
          const FVector2D P0 = Path[s] * CanvasSize;
          const FVector2D P1 = Path[s + 1] * CanvasSize;
          const FVector2D Delta = P1 - P0;
          const float DistPx = Delta.Size();
          if (DistPx > CanvasSize.X * 0.15f) {
            continue;
          }
          const FVector2D Tang =
              (DistPx > 0.01f) ? (Delta / DistPx) : FVector2D(1.0f, 0.0f);
          const FVector2D Norm2D(-Tang.Y, Tang.X);

          const int32 SubSteps = FMath::Max(1, FMath::CeilToInt(DistPx / 3.5f));
          for (int32 k = 0; k <= SubSteps; ++k) {
            const float SubFrac = (float)k / (float)SubSteps;
            const float GlobalT =
                ((float)s + SubFrac) / (float)(Path.Num() - 1);
            const float EndFade = FMath::Pow(
                FMath::Clamp(FMath::Sin(GlobalT * PI), 0.0f, 1.0f), 0.65f);
            const float Alpha = TurgorAlpha * EndFade;
            if (Alpha <= 0.01f) {
              continue;
            }
            const FVector2D Center = FMath::Lerp(P0, P1, SubFrac);

            auto Stamp = [&](const FVector2D &Pos, float DiamPx,
                             const FLinearColor &Col) {
              const FVector2D HalfSz(DiamPx * 0.5f, DiamPx * 0.5f);
              Canvas->K2_DrawTexture(
                  VeinBrushTexture, Pos - HalfSz, FVector2D(DiamPx, DiamPx),
                  FVector2D::ZeroVector, FVector2D::UnitVector, Col,
                  BLEND_Translucent);
            };

            // Halo subcutaneo bem sutil (compensa o empilhamento dos sub-passos)
            Stamp(Center, 12.0f * VesselThickMul,
                  FLinearColor(0.038f, 0.056f, 0.062f, 0.080f * Alpha));

            // Micro-sombra lateral + brilho sutil de pele para sugerir relevo delicado
            Stamp(Center + Norm2D * 2.0f, 5.5f * VesselThickMul,
                  FLinearColor(0.016f, 0.018f, 0.022f, 0.045f * Alpha));
            Stamp(Center - Norm2D * 1.8f, 5.0f * VesselThickMul,
                  FLinearColor(0.120f, 0.066f, 0.040f, 0.055f * Alpha));

            // Tronco venoso principal discreto e nitido na pele parda
            Stamp(Center, 6.4f * VesselThickMul,
                  FLinearColor(0.030f, 0.046f, 0.060f, 0.135f * Alpha));
          }
        }
      }
    }
  }

  UKismetRenderingLibrary::EndDrawCanvasToRenderTarget(this, Context);
  if (bWaitRender) {
    VidaCrashTrail::Mark(TEXT("veias: enviar desenho"));
    FlushRenderingCommands();
    VidaCrashTrail::Mark(TEXT("veias: aplicar na pele"));
  }
  AssignSkinTexture(SkinVeinRenderTarget);
  if (bWaitRender) {
    FlushRenderingCommands();
    VidaCrashTrail::Mark(TEXT("veias: desenho ok"));
  }
  LastRenderedVeinTurgor = TurgorAlpha;
}

void UPatientProcedureComponent::UpdateVeinTurgorVisuals() {
  // Oculta eventuais malhas 3D antigas: as veias agora sao pintadas direto na
  // pele
  for (UStaticMeshComponent *VeinComp : VeinVisualMeshes) {
    if (VeinComp) {
      VeinComp->SetVisibility(false);
    }
  }

  USkeletalMeshComponent *Body = BodyMesh.Get();
  const bool bShowVeins = Body && IsRightArmExposed() &&
                          (TourniquetState == ETourniquetState::Tightened ||
                           CurrentVeinTurgor > 0.42f) &&
                          Body->DoesSocketExist(TEXT("lowerarm_r")) &&
                          Body->DoesSocketExist(TEXT("hand_r"));

  // Diagnóstico: depois de um fechamento, o resto do roteiro segue sem as veias
  if (bShowVeins && VidaCrashTrail::IsVeinPaintDisabled()) {
    return;
  }

  if (!bShowVeins) {
    if (LastRenderedVeinTurgor > 0.0f) {
      RedrawSkinVeins(0.0f);
    }
    return;
  }

  const float RawTurgor =
      FMath::Clamp((CurrentVeinTurgor - 0.40f) / 0.60f, 0.0f, 1.0f);
  const float TurgorAlpha = FMath::SmoothStep(0.0f, 1.0f, RawTurgor);

  if (!bBuiltForearmVeinUVs) {
    const FVector LowerLoc = Body->GetSocketLocation(TEXT("lowerarm_r"));
    const FVector HandLoc = Body->GetSocketLocation(TEXT("hand_r"));
    const FVector ForearmAxis = (HandLoc - LowerLoc).GetSafeNormal();
    FVector FossaUp =
        FVector::UpVector -
        ForearmAxis * FVector::DotProduct(FVector::UpVector, ForearmAxis);
    if (FossaUp.SizeSquared() < KINDA_SMALL_NUMBER) {
      FossaUp = FVector::UpVector;
    }
    FossaUp.Normalize();
    const FVector LateralAxis =
        FVector::CrossProduct(FossaUp, ForearmAxis).GetSafeNormal();
    BuildForearmVeinUVPaths(FossaUp, LateralAxis);
  }

  if (FMath::Abs(TurgorAlpha - LastRenderedVeinTurgor) >= 0.035f ||
      (TurgorAlpha > 0.98f && LastRenderedVeinTurgor < 0.98f)) {
    RedrawSkinVeins(TurgorAlpha);
  }
}

void UPatientProcedureComponent::UpdateRolledSleeveCuffVisual() {
  // Enquanto a manga comprida estiver inteira no casaco, mantém o cilindro
  // auxiliar oculto
  if (RolledSleeveCuffMesh) {
    RolledSleeveCuffMesh->SetVisibility(false);
  }
}

void UPatientProcedureComponent::ApplyTourniquet(bool bTighten) {
  ManualTightnessPreview = -1.0f;
  TourniquetState =
      bTighten ? ETourniquetState::Tightened : ETourniquetState::AppliedLoosely;
  TourniquetTightDuration = 0.0f;
  TourniquetReleaseFade = 0.0f;
  bWarnedTourniquetOvertime = false;
  TourniquetLookTimer = 1.9f;

  if (bTighten) {
    VidaCrashTrail::Mark(TEXT("APERTO: visual do garrote"));
  }
  UpdateTourniquetVisual(0.0f);
  if (bTighten) {
    VidaCrashTrail::Mark(TEXT("APERTO: eventos do garrote"));
  }
  OnTourniquetChanged.Broadcast(TourniquetState, TourniquetTightDuration);

  UE_LOG(LogTemp, Warning,
         TEXT("PatientProcedure: Torniquete aplicado (Estado: %s)"),
         bTighten ? TEXT("APERTADO (Garroteado)") : TEXT("SOB O BRAÇO"));
}

void UPatientProcedureComponent::ReleaseTourniquet() {
  ManualTightnessPreview = -1.0f;
  TourniquetState = ETourniquetState::Released;
  TourniquetReleaseFade = 0.65f;
  TourniquetLookTimer = 1.6f;
  UpdateTourniquetVisual(0.0f);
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
