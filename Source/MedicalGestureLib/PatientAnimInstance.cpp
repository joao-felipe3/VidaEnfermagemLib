// Fill out your copyright notice in the Description page of Project Settings.

#include "PatientAnimInstance.h"

#include "Animation/AnimSequenceBase.h"
#include "Animation/AnimationPoseData.h"
#include "BonePose.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "TwoBoneIK.h"

namespace {
const FName Spine1Bone = TEXT("Spine1");
const FName Spine2Bone = TEXT("Spine2");
const FName NeckBone = TEXT("Neck");
const FName HeadBone = TEXT("Head");
const FName LeftEyeBone = TEXT("LeftEye");
const FName RightEyeBone = TEXT("RightEye");
const FName LeftShoulderBone = TEXT("LeftShoulder");
const FName RightShoulderBone = TEXT("RightShoulder");

// No espaço de componente da malha do paciente (+Y = Frente, -X = Direita / +X
// = Esquerda, +Z = Cima):
// - Pitch (inclinar queixo para cima/baixo): rotação ao redor do eixo X (+X
// inclina a face para cima +Z)
// - Yaw (girar cabeça para direita/esquerda): rotação ao redor do eixo Z (+Z
// gira a face para a direita -X)
// - Roll (inclinar orelha no ombro): rotação ao redor do eixo Y (+Y rola a face
// lateralmente)
FORCEINLINE FQuat MakeComponentLookDelta(float InPitchDeg, float InYawDeg,
                                         float InRollDeg) {
  const FQuat PitchQ(FVector(1.0f, 0.0f, 0.0f),
                     FMath::DegreesToRadians(InPitchDeg));
  const FQuat YawQ(FVector(0.0f, 0.0f, 1.0f),
                   FMath::DegreesToRadians(InYawDeg));
  const FQuat RollQ(FVector(0.0f, 1.0f, 0.0f),
                    FMath::DegreesToRadians(InRollDeg));
  return YawQ * PitchQ * RollQ;
}
} // namespace

void FPatientAnimInstanceProxy::PreUpdate(UAnimInstance *InAnimInstance,
                                          float DeltaSeconds) {
  FAnimInstanceProxy::PreUpdate(InAnimInstance, DeltaSeconds);

  UPatientAnimInstance *Instance =
      CastChecked<UPatientAnimInstance>(InAnimInstance);
  BasePose = Instance->BasePose;
  ArmOverlayPose = Instance->ArmOverlayPose;
  CollectionArmPose = Instance->CollectionArmPose;
  ArmCollectionAlpha = Instance->ArmCollectionAlpha;
  Engagement = Instance->Engagement;
  Speech = Instance->Speech;
  MaxHeadYaw = Instance->MaxHeadYaw;
  MaxHeadPitch = Instance->MaxHeadPitch;
  MaxHeadPitchDown = Instance->MaxHeadPitchDown;
  bInvertHeadPitch = Instance->bInvertHeadPitch;
  HeadPitchOffset = Instance->HeadPitchOffset;
  HeadYawOffset = Instance->HeadYawOffset;
  EyeYawOffset = Instance->EyeYawOffset;
  EyePitchOffset = Instance->EyePitchOffset;
  MaxEyeYaw = Instance->MaxEyeYaw;
  MaxEyePitch = Instance->MaxEyePitch;
  HeadSpeed = Instance->HeadSpeed;
  BodyOffset = Instance->BodyOffset;
  RightClavicleOffset = Instance->RightClavicleOffset;
  RightArmOffset = Instance->RightArmOffset;
  RightForeArmOffset = Instance->RightForeArmOffset;
  RightHandOffset = Instance->RightHandOffset;
  LeftArmOffset = Instance->LeftArmOffset;
  LeftForeArmOffset = Instance->LeftForeArmOffset;
  LeftHandOffset = Instance->LeftHandOffset;
  TorsoPitchOffset = Instance->TorsoPitchOffset;

  // Transfere as curvas faciais para a avaliação do pose
  BlinkWeight = Instance->BlinkWeight;
  JawOpen = Instance->JawOpen;
  MouthPucker = Instance->MouthPucker;
  MouthWide = Instance->MouthWide;
  LowerLipIn = Instance->LowerLipIn;
  LipsPress = Instance->LipsPress;
  UpperLipUp = Instance->UpperLipUp;
  TongueUp = Instance->TongueUp;
  Smile = Instance->Smile;
  Frown = Instance->Frown;
  BrowInnerUp = Instance->BrowInnerUp;
  BrowOuterUp = Instance->BrowOuterUp;
  BrowDown = Instance->BrowDown;
  Squint = Instance->Squint;
  CheekRaise = Instance->CheekRaise;
  NoseWrinkle = Instance->NoseWrinkle;
  ChinRaise = Instance->ChinRaise;
  EyeWide = Instance->EyeWide;
  bCognitiveGlance = Instance->bCognitiveGlance;
  QuizzicalAsym = Instance->QuizzicalAsym;
  EmotionHeadRoll = Instance->EmotionHeadRoll;
  EmotionHeadPitch = Instance->EmotionHeadPitch;
  Speech = Instance->Speech;
  CurrentEmotionTone = Instance->CurrentEmotionTone;
  ForcedHesitation = Instance->ForcedHesitation;
  ForcedConcern = Instance->ForcedConcern;
  ForcedPain = Instance->ForcedPain;
  bIsFaceInstance = Instance->bIsFaceInstance;
  bIsClothingInstance = Instance->bIsClothingInstance;
  bRightSleeveRolledUp = Instance->bRightSleeveRolledUp;

  // Quando executando na malha Face ou Vestimenta (MetaHuman), copia a pose e
  // mapa de ossos da malha do corpo (Body)
  SourceMesh = Instance->SourceMesh;
  if ((bIsFaceInstance || bIsClothingInstance) && SourceMesh.IsValid()) {
    const USkeletalMeshComponent *SrcMesh = SourceMesh.Get();
    const USkeletalMeshComponent *TargetComp = Instance->GetSkelMeshComponent();
    if (SrcMesh && TargetComp) {
      SourceMeshTransformArray = SrcMesh->GetComponentSpaceTransforms();
      const USkeletalMesh *SourceSkelMesh = SrcMesh->GetSkeletalMeshAsset();
      const USkeletalMesh *TargetSkelMesh = TargetComp->GetSkeletalMeshAsset();
      if (SourceSkelMesh && TargetSkelMesh &&
          (!bBoneMapInitialized || SourceSkelMesh != CurrentlyUsedSourceMesh ||
           TargetSkelMesh != CurrentlyUsedTargetMesh)) {
        CurrentlyUsedSourceMesh = SourceSkelMesh;
        CurrentlyUsedTargetMesh = TargetSkelMesh;
        BoneMapToSource.Reset();
        const FReferenceSkeleton &TargetRef = TargetSkelMesh->GetRefSkeleton();
        const FReferenceSkeleton &SrcRef = SourceSkelMesh->GetRefSkeleton();
        for (int32 BoneId = 0; BoneId < TargetRef.GetNum(); ++BoneId) {
          const FName BoneName = TargetRef.GetBoneName(BoneId);
          const int32 SourceIdx = SrcRef.FindBoneIndex(BoneName);
          if (SourceIdx != INDEX_NONE) {
            BoneMapToSource.Add(BoneId, SourceIdx);
          }
        }
        bBoneMapInitialized = true;
      }
    }
  }

  if (const USkeletalMeshComponent *Mesh = Instance->GetSkelMeshComponent()) {
    TargetCS = Mesh->GetComponentTransform().InverseTransformPosition(
        Instance->LookTargetWorld);
  }

  if (bIsFaceInstance) {
    // Na instância da Face, recebe a rotação ocular computada pelo Body /
    // LookAtComponent
    EyeYaw = Instance->EyeYaw;
    EyePitch = Instance->EyePitch;
    Engagement = Instance->Engagement;
    Speech = Instance->Speech;
  } else {
    // Na instância do Body, transmite a rotação ocular computada para ser
    // consumida pelo LookAtComponent e Face
    Instance->EyeYaw = EyeYaw;
    Instance->EyePitch = EyePitch;
  }
}

void FPatientAnimInstanceProxy::Update(float DeltaSeconds) {
  FAnimInstanceProxy::Update(DeltaSeconds);

  DeltaTime = DeltaSeconds;
  LifeTime += DeltaSeconds;
  if (BasePose) {
    const float Length = BasePose->GetPlayLength();
    PoseTime =
        Length > 0.0f ? FMath::Fmod(PoseTime + DeltaSeconds, Length) : 0.0f;
  }

  if (bRightSleeveRolledUp && !bWasRightSleeveRolledUp) {
    bSleevePullActive = true;
    SleevePullTime = 0.0f;
  }

  if (!bRightSleeveRolledUp) {
    bSleevePullActive = false;
    SleevePullTime = 0.0f;
    RightSleeveRollAlpha =
        FMath::FInterpTo(RightSleeveRollAlpha, 0.0f, DeltaSeconds, 4.0f);
  } else {
    if (bSleevePullActive) {
      SleevePullTime += DeltaSeconds;
      if (SleevePullTime >= 2.50f) {
        bSleevePullActive = false;
      }
      RightSleeveRollAlpha = FMath::SmoothStep(0.62f, 1.55f, SleevePullTime);
    } else {
      RightSleeveRollAlpha = 1.0f;
    }
  }
  bWasRightSleeveRolledUp = bRightSleeveRolledUp;

  LeftSleeveTuckAlpha =
      FMath::FInterpTo(LeftSleeveTuckAlpha, bRightSleeveRolledUp ? 1.0f : 0.0f,
                       DeltaSeconds, 8.0f);

  // Movimentos oculares dinâmicos: sacadas comunicativas na fala vs escuta e
  // aversão cognitiva Durante a fala (Speech > 0.02f), os olhos escaneiam o
  // "triângulo social" do interlocutor (olho esquerdo, direito e boca) a cada
  // 0.45-0.90s. Em momentos de pensamento/dúvida (bCognitiveGlance), ocorre
  // aversão cognitiva realista (olhar reflexivo para o lado/cima).
  const bool bGlanceTrigger = bCognitiveGlance && !bWasInCognitiveGlance;
  if (LifeTime >= NextSaccade || bGlanceTrigger) {
    bWasInCognitiveGlance = bCognitiveGlance;

    if (bCognitiveGlance) {
      // Aversão cognitiva de olhar: o paciente desvia o olhar momentaneamente
      // ao formular o pensamento
      static bool bCognitiveLookRight = true;
      bCognitiveLookRight = !bCognitiveLookRight;
      const float GlanceYaw = bCognitiveLookRight
                                  ? Random.FRandRange(3.8f, 5.5f)
                                  : Random.FRandRange(-5.5f, -3.8f);
      const float GlancePitch = Random.FRandRange(2.8f, 4.5f);
      Saccade = FVector2D(GlanceYaw, GlancePitch);
      NextSaccade = LifeTime + Random.FRandRange(0.55f, 0.90f);
    } else if (Speech > 0.015f || JawOpen > 0.015f) {
      // Fala conversacional ativa: escaneamento dinâmico e vivo (triângulo
      // social: olho esquerdo, olho direito, boca)
      static int32 SpeechSaccadeIdx = 0;
      SpeechSaccadeIdx = (SpeechSaccadeIdx + 1) % 4;
      switch (SpeechSaccadeIdx) {
      case 0:
        // Olho esquerdo do enfermeiro (focalização nítida)
        Saccade = FVector2D(-3.2f + Random.FRandRange(-0.45f, 0.45f),
                            0.8f + Random.FRandRange(-0.30f, 0.30f));
        break;
      case 1:
        // Olho direito do enfermeiro (focalização nítida)
        Saccade = FVector2D(3.2f + Random.FRandRange(-0.45f, 0.45f),
                            0.8f + Random.FRandRange(-0.30f, 0.30f));
        break;
      case 2:
        // Boca do enfermeiro (atenção social à fala / leitura labial)
        Saccade = FVector2D(Random.FRandRange(-0.60f, 0.60f),
                            -3.2f + Random.FRandRange(-0.45f, 0.45f));
        break;
      case 3:
      default:
        // Contato visual direto central (ponte do nariz)
        Saccade = FVector2D(Random.FRandRange(-0.55f, 0.55f),
                            Random.FRandRange(-0.35f, 0.35f));
        break;
      }
      NextSaccade = LifeTime + Random.FRandRange(0.35f, 0.75f);
    } else {
      // Escuta / Repouso: contato visual direto com micro-sacadas suaves (a
      // cada 1.8 - 3.2s)
      static int32 IdleSaccadeIdx = 0;
      IdleSaccadeIdx = (IdleSaccadeIdx + 1) % 3;
      switch (IdleSaccadeIdx) {
      case 0:
        Saccade = FVector2D(-1.2f + Random.FRandRange(-0.25f, 0.25f),
                            Random.FRandRange(-0.25f, 0.25f));
        break;
      case 1:
        Saccade = FVector2D(1.2f + Random.FRandRange(-0.25f, 0.25f),
                            Random.FRandRange(-0.25f, 0.25f));
        break;
      case 2:
      default:
        Saccade = FVector2D(Random.FRandRange(-0.35f, 0.35f),
                            Random.FRandRange(-0.20f, 0.20f));
        break;
      }
      NextSaccade = LifeTime + Random.FRandRange(1.8f, 3.2f);
    }
  }
}

bool FPatientAnimInstanceProxy::Evaluate(FPoseContext &Output) {
  if (bIsFaceInstance || bIsClothingInstance) {
    // Na malha Face ou Vestimenta (MetaHuman): inicializa em RefPose e copia as
    // transformações relativas dos ossos do corpo (root -> pelvis ->
    // spine_01..05 -> clavicles -> arms -> hands -> neck -> head).
    Output.ResetToRefPose();
    if (SourceMeshTransformArray.Num() > 0 && SourceMesh.IsValid()) {
      const FBoneContainer &PoseBones = Output.Pose.GetBoneContainer();
      const USkeletalMesh *SrcMeshAsset = CurrentlyUsedSourceMesh.Get();
      if (SrcMeshAsset) {
        const FReferenceSkeleton &SrcRef = SrcMeshAsset->GetRefSkeleton();
        for (FCompactPoseBoneIndex PoseBoneIndex :
             Output.Pose.ForEachBoneIndex()) {
          const FMeshPoseBoneIndex MeshBoneIndex =
              PoseBones.MakeMeshPoseIndex(PoseBoneIndex);
          const int32 *Value = BoneMapToSource.Find(MeshBoneIndex.GetInt());
          if (Value && SourceMeshTransformArray.IsValidIndex(*Value)) {
            const int32 SourceBoneIndex = *Value;

            // Encontra o ancestral mais próximo na malha de destino que também
            // existe na malha fonte (Body), evitando erro de espaço relativo
            // quando o esqueleto da roupa omite corrective roots.
            int32 ParentSourceIndex = INDEX_NONE;
            FCompactPoseBoneIndex WalkParent =
                PoseBones.GetParentBoneIndex(PoseBoneIndex);
            while (WalkParent != INDEX_NONE) {
              const FMeshPoseBoneIndex ParentMeshIdx =
                  PoseBones.MakeMeshPoseIndex(WalkParent);
              if (const int32 *FoundParentSrc =
                      BoneMapToSource.Find(ParentMeshIdx.GetInt())) {
                if (SourceMeshTransformArray.IsValidIndex(*FoundParentSrc)) {
                  ParentSourceIndex = *FoundParentSrc;
                  break;
                }
              }
              WalkParent = PoseBones.GetParentBoneIndex(WalkParent);
            }

            if (ParentSourceIndex != INDEX_NONE) {
              FTransform ParentTransform =
                  SourceMeshTransformArray[ParentSourceIndex];
              FTransform ChildTransform =
                  SourceMeshTransformArray[SourceBoneIndex];
              if (bIsClothingInstance) {
                ParentTransform.SetScale3D(FVector::OneVector);
                ChildTransform.SetScale3D(FVector::OneVector);
              }
              Output.Pose[PoseBoneIndex] =
                  ChildTransform.GetRelativeTransform(ParentTransform);
            } else {
              FTransform ChildTransform =
                  SourceMeshTransformArray[SourceBoneIndex];
              if (bIsClothingInstance) {
                ChildTransform.SetScale3D(FVector::OneVector);
              }
              Output.Pose[PoseBoneIndex] = ChildTransform;
            }

            // A vestimenta preserva escala 1.0 para nunca herdar acomodações de
            // pele do Body.
            if (bIsClothingInstance) {
              Output.Pose[PoseBoneIndex].SetScale3D(FVector::OneVector);
            }
          }
        }
      }

      // Se for instância de vestimenta (Tops) e a manga direita estiver
      // arregaçada, recua progressivamente os segmentos do punho até o bíceps
      // em sincronia com o deslizamento da mão esquerda.
      if (bIsClothingInstance &&
          (RightSleeveRollAlpha > 0.001f || LeftSleeveTuckAlpha > 0.001f)) {
        const float SmoothRoll =
            FMath::SmoothStep(0.0f, 1.0f, RightSleeveRollAlpha);

        auto ApplySleeveSegment = [&](FName BoneName, float SegmentAlpha) {
          if (SegmentAlpha <= 0.001f) {
            return;
          }
          const int32 BoneIdx = PoseBones.GetPoseBoneIndexForBoneName(BoneName);
          if (BoneIdx != INDEX_NONE) {
            const FCompactPoseBoneIndex CompactIdx =
                PoseBones.MakeCompactPoseIndex(FMeshPoseBoneIndex(BoneIdx));
            if (CompactIdx != INDEX_NONE) {
              const float SegScale = FMath::Lerp(1.0f, 0.0001f, SegmentAlpha);
              Output.Pose[CompactIdx].SetScale3D(FVector(SegScale));
            }
          }
        };

        if (SmoothRoll > 0.001f) {
          const float WristRoll = FMath::SmoothStep(0.00f, 0.40f, SmoothRoll);
          const float DistalRoll = FMath::SmoothStep(0.15f, 0.65f, SmoothRoll);
          const float ProxRoll = FMath::SmoothStep(0.35f, 0.85f, SmoothRoll);
          const float ElbowRoll = FMath::SmoothStep(0.45f, 1.00f, SmoothRoll);
          const float BicepsRoll = FMath::SmoothStep(0.55f, 1.00f, SmoothRoll);

          for (FName BoneName :
               {TEXT("hand_r"), TEXT("wrist_inner_r"), TEXT("wrist_outer_r")}) {
            ApplySleeveSegment(BoneName, WristRoll);
          }
          ApplySleeveSegment(TEXT("lowerarm_twist_01_r"), DistalRoll);
          ApplySleeveSegment(TEXT("lowerarm_twist_02_r"), ProxRoll);

          for (FName BoneName :
               {TEXT("lowerarm_r"), TEXT("lowerarm_correctiveRoot_r"),
                TEXT("lowerarm_bck_r"), TEXT("lowerarm_fwd_r"),
                TEXT("lowerarm_in_r"), TEXT("lowerarm_out_r")}) {
            ApplySleeveSegment(BoneName, ElbowRoll);
          }

          if (ElbowRoll > 0.001f) {
            const int32 LowerIdx =
                PoseBones.GetPoseBoneIndexForBoneName(TEXT("lowerarm_r"));
            if (LowerIdx != INDEX_NONE) {
              const FCompactPoseBoneIndex CompactIdx =
                  PoseBones.MakeCompactPoseIndex(FMeshPoseBoneIndex(LowerIdx));
              if (CompactIdx != INDEX_NONE) {
                Output.Pose[CompactIdx].SetTranslation(
                    Output.Pose[CompactIdx].GetTranslation() *
                    FMath::Lerp(1.0f, 0.36f, ElbowRoll));
              }
            }
          }

          // Recolhe os ossos distais do bíceps para dentro do contorno do braço
          // evitando sobras laterais da manga sobre a pele
          if (BicepsRoll > 0.001f) {
            auto ScaleSleeveBiceps = [&](FName BoneName, float TargetScale) {
              const int32 Idx = PoseBones.GetPoseBoneIndexForBoneName(BoneName);
              if (Idx != INDEX_NONE) {
                const FCompactPoseBoneIndex CompactIdx =
                    PoseBones.MakeCompactPoseIndex(FMeshPoseBoneIndex(Idx));
                if (CompactIdx != INDEX_NONE) {
                  Output.Pose[CompactIdx].SetScale3D(
                      FVector(FMath::Lerp(1.0f, TargetScale, BicepsRoll)));
                }
              }
            };
            ScaleSleeveBiceps(TEXT("upperarm_twist_02_r"), 0.32f);
            ScaleSleeveBiceps(TEXT("upperarm_twistCor_02_r"), 0.30f);
            ScaleSleeveBiceps(TEXT("upperarm_bicep_r"), 0.48f);
            ScaleSleeveBiceps(TEXT("upperarm_tricep_r"), 0.45f);
          }
        }

        // Garante leve folga na manga esquerda do moletom sobre o antebraço
        // esquerdo
        if (LeftSleeveTuckAlpha > 0.001f) {
          const float LeftSleeveEase =
              FMath::Lerp(1.0f, 1.07f, LeftSleeveTuckAlpha);
          for (FName LeftSleeveBone :
               {TEXT("lowerarm_twist_01_l"), TEXT("lowerarm_twist_02_l"),
                TEXT("lowerarm_bck_l"), TEXT("lowerarm_fwd_l"),
                TEXT("lowerarm_in_l"), TEXT("lowerarm_out_l")}) {
            const int32 BoneIdx =
                PoseBones.GetPoseBoneIndexForBoneName(LeftSleeveBone);
            if (BoneIdx != INDEX_NONE) {
              const FCompactPoseBoneIndex CompactIdx =
                  PoseBones.MakeCompactPoseIndex(FMeshPoseBoneIndex(BoneIdx));
              if (CompactIdx != INDEX_NONE) {
                Output.Pose[CompactIdx].SetScale3D(FVector(LeftSleeveEase));
              }
            }
          }
        }
      }
    }
  } else if (!BasePose) {
    Output.ResetToRefPose();
  } else {
    FAnimationPoseData PoseData(Output);
    BasePose->GetAnimationPose(
        PoseData, FAnimExtractContext(static_cast<double>(PoseTime), false,
                                      FDeltaTimeRecord(), true));

    // Se houver ArmOverlayPose (ex.: Sitted_Ajustado) ou CollectionArmPose
    // (ex.: Sitted_Collecting_Closed), sobrepõe e interpola realisticamente o
    // braço direito na cadeira/calha de coleta.
    if (ArmOverlayPose || CollectionArmPose) {
      FPoseContext RestContext(Output);
      if (ArmOverlayPose) {
        FAnimationPoseData RestPoseData(RestContext);
        ArmOverlayPose->GetAnimationPose(
            RestPoseData,
            FAnimExtractContext(0.0, false, FDeltaTimeRecord(), true));
      }

      FPoseContext CollectContext(Output);
      if (CollectionArmPose) {
        FAnimationPoseData CollectPoseData(CollectContext);
        CollectionArmPose->GetAnimationPose(
            CollectPoseData,
            FAnimExtractContext(0.0, false, FDeltaTimeRecord(), true));
      }

      const FBoneContainer &Bones = Output.Pose.GetBoneContainer();
      const float Alpha = FMath::Clamp(ArmCollectionAlpha, 0.0f, 1.0f);

      auto FindArmCompactBone =
          [&Bones](FName BoneName) -> FCompactPoseBoneIndex {
        const int32 BoneIdx = Bones.GetPoseBoneIndexForBoneName(BoneName);
        if (BoneIdx != INDEX_NONE) {
          return Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(BoneIdx));
        }
        return FCompactPoseBoneIndex(INDEX_NONE);
      };

      auto BlendBoneTransforms = [](const FTransform &A, const FTransform &B,
                                    float BlendAlpha) -> FTransform {
        FTransform Result;
        FQuat RotA = A.GetRotation();
        FQuat RotB = B.GetRotation();
        if ((RotA | RotB) < 0.0f) {
          RotB = -RotB;
        }
        Result.SetRotation(
            FQuat::Slerp(RotA, RotB, BlendAlpha).GetNormalized());
        Result.SetTranslation(
            FMath::Lerp(A.GetTranslation(), B.GetTranslation(), BlendAlpha));
        Result.SetScale3D(
            FMath::Lerp(A.GetScale3D(), B.GetScale3D(), BlendAlpha));
        return Result;
      };

      static const FName MainArmBoneNames[] = {
          TEXT("clavicle_r"),  TEXT("upperarm_r"),  TEXT("lowerarm_r"),
          TEXT("hand_r"),      TEXT("index_01_r"),  TEXT("index_02_r"),
          TEXT("index_03_r"),  TEXT("middle_01_r"), TEXT("middle_02_r"),
          TEXT("middle_03_r"), TEXT("ring_01_r"),   TEXT("ring_02_r"),
          TEXT("ring_03_r"),   TEXT("pinky_01_r"),  TEXT("pinky_02_r"),
          TEXT("pinky_03_r"),  TEXT("thumb_01_r"),  TEXT("thumb_02_r"),
          TEXT("thumb_03_r")};

      for (const FName &BoneName : MainArmBoneNames) {
        const FCompactPoseBoneIndex CompactIdx = FindArmCompactBone(BoneName);
        if (CompactIdx != INDEX_NONE) {
          if (CollectionArmPose && ArmOverlayPose) {
            Output.Pose[CompactIdx] =
                BlendBoneTransforms(RestContext.Pose[CompactIdx],
                                    CollectContext.Pose[CompactIdx], Alpha);
          } else if (CollectionArmPose && Alpha > 0.5f) {
            Output.Pose[CompactIdx] = CollectContext.Pose[CompactIdx];
          } else if (ArmOverlayPose) {
            Output.Pose[CompactIdx] = RestContext.Pose[CompactIdx];
          }
        }
      }

      // Corrective/twist bones do braço e ombro: em Alpha=1 usam a RefPose
      // limpa para evitar torções ou estrangulamentos herdados do retargeter.
      static const FName CorrectiveArmBoneNames[] = {
          TEXT("upperarm_twist_01_r"),
          TEXT("upperarm_twist_02_r"),
          TEXT("upperarm_bck_r"),
          TEXT("upperarm_fwd_r"),
          TEXT("upperarm_in_r"),
          TEXT("upperarm_out_r"),
          TEXT("lowerarm_correctiveRoot_r"),
          TEXT("lowerarm_bck_r"),
          TEXT("lowerarm_fwd_r"),
          TEXT("lowerarm_in_r"),
          TEXT("lowerarm_out_r")};

      for (const FName &BoneName : CorrectiveArmBoneNames) {
        const FCompactPoseBoneIndex CompactIdx = FindArmCompactBone(BoneName);
        if (CompactIdx != INDEX_NONE) {
          const FTransform RefTrans = Bones.GetRefPoseTransform(CompactIdx);
          if (CollectionArmPose && ArmOverlayPose) {
            Output.Pose[CompactIdx] = BlendBoneTransforms(
                RestContext.Pose[CompactIdx], RefTrans, Alpha);
          } else if (CollectionArmPose && Alpha > 0.5f) {
            Output.Pose[CompactIdx] = RefTrans;
          } else if (ArmOverlayPose) {
            Output.Pose[CompactIdx] = RestContext.Pose[CompactIdx];
          }
        }
      }

      const FCompactPoseBoneIndex LowerArmIdx =
          FindArmCompactBone(TEXT("lowerarm_r"));
      const FCompactPoseBoneIndex HandIdx = FindArmCompactBone(TEXT("hand_r"));
      const FCompactPoseBoneIndex LowerTwist01Idx =
          FindArmCompactBone(TEXT("lowerarm_twist_01_r"));
      const FCompactPoseBoneIndex LowerTwist02Idx =
          FindArmCompactBone(TEXT("lowerarm_twist_02_r"));
      const FCompactPoseBoneIndex WristInnerIdx =
          FindArmCompactBone(TEXT("wrist_inner_r"));
      const FCompactPoseBoneIndex WristOuterIdx =
          FindArmCompactBone(TEXT("wrist_outer_r"));

      if (CollectionArmPose != nullptr && LowerArmIdx != INDEX_NONE &&
          HandIdx != INDEX_NONE) {
        if (Alpha > 0.001f) {
          const FTransform LowerRef = Bones.GetRefPoseTransform(LowerArmIdx);
          const FTransform HandRef = Bones.GetRefPoseTransform(HandIdx);

          // Suaviza desvios/torções excessivas do punho herdadas do retargeter
          // em hand_r, mantendo 35% da pose de coleta sobre a RefPose reta do
          // punho.
          {
            FQuat HandRefRot = HandRef.GetRotation();
            FQuat HandCollectRot = CollectContext.Pose[HandIdx].GetRotation();
            if ((HandRefRot | HandCollectRot) < 0.0f) {
              HandCollectRot = -HandCollectRot;
            }
            const FQuat CleanCollectHandRot =
                FQuat::Slerp(HandRefRot, HandCollectRot, 0.35f).GetNormalized();

            if (ArmOverlayPose != nullptr) {
              FQuat RestHandRot = RestContext.Pose[HandIdx].GetRotation();
              FQuat TargetHandRot = CleanCollectHandRot;
              if ((RestHandRot | TargetHandRot) < 0.0f) {
                TargetHandRot = -TargetHandRot;
              }
              Output.Pose[HandIdx].SetRotation(
                  FQuat::Slerp(RestHandRot, TargetHandRot, Alpha)
                      .GetNormalized());
            } else {
              Output.Pose[HandIdx].SetRotation(CleanCollectHandRot);
            }
          }

          FVector BoneAxis = HandRef.GetLocation().GetSafeNormal();
          if (BoneAxis.IsNearlyZero()) {
            BoneAxis = FVector::ForwardVector;
          }
          const float ForearmLen = FMath::Max(
              FMath::Abs(FVector::DotProduct(HandRef.GetLocation(), BoneAxis)),
              1.0f);

          const FQuat Q_delta = LowerRef.GetRotation().Inverse() *
                                Output.Pose[LowerArmIdx].GetRotation();
          FQuat Q_swing, Q_twist;
          Q_delta.ToSwingTwist(BoneAxis, Q_swing, Q_twist);
          if (Q_twist.W < 0.0f) {
            Q_twist = -Q_twist;
          }

          const FQuat Q_transfer =
              FQuat::Slerp(FQuat::Identity, Q_twist, Alpha).GetNormalized();

          // Remove o twist axial do cotovelo (lowerarm_r) e transfere para a
          // mão (hand_r)
          Output.Pose[LowerArmIdx].SetRotation(
              (Output.Pose[LowerArmIdx].GetRotation() * Q_transfer.Inverse())
                  .GetNormalized());
          Output.Pose[HandIdx].SetRotation(
              (Q_transfer * Output.Pose[HandIdx].GetRotation())
                  .GetNormalized());

          // Engrossamento muscular natural aplicado apenas nos ossos folha
          // (twists e corretivos) para manter a cadeia estrutural (lowerarm_r /
          // hand_r) em escala 1.0 sem desalinhar a roupa.
          int32 LongAxisIdx = 0;
          const FVector HandRefLoc = HandRef.GetLocation();
          if (FMath::Abs(HandRefLoc.Y) > FMath::Abs(HandRefLoc.X) &&
              FMath::Abs(HandRefLoc.Y) >= FMath::Abs(HandRefLoc.Z)) {
            LongAxisIdx = 1;
          } else if (FMath::Abs(HandRefLoc.Z) > FMath::Abs(HandRefLoc.X) &&
                     FMath::Abs(HandRefLoc.Z) > FMath::Abs(HandRefLoc.Y)) {
            LongAxisIdx = 2;
          }

          auto MakeRadialScale = [LongAxisIdx](float LongScale,
                                               float RadialScale) -> FVector {
            FVector S(RadialScale, RadialScale, RadialScale);
            S[LongAxisIdx] = LongScale;
            return S;
          };

          const float TwistRadialExtra = FMath::Lerp(1.0f, 1.15f, Alpha);
          const FVector LowerTwistScale =
              MakeRadialScale(1.0f, TwistRadialExtra);

          float Twist01Frac = 0.0f;
          float Twist02Frac = 0.0f;
          const FCompactPoseBoneIndex TwistIndices[4] = {
              LowerTwist01Idx, LowerTwist02Idx, WristInnerIdx, WristOuterIdx};
          for (int32 i = 0; i < 4; ++i) {
            const FCompactPoseBoneIndex TwistIdx = TwistIndices[i];
            if (TwistIdx == INDEX_NONE) {
              continue;
            }
            const FTransform TwistRef = Bones.GetRefPoseTransform(TwistIdx);

            // Só aplica PartialTwist se o osso for filho direto de lowerarm_r.
            // Se for filho de hand_r, já herda 100% da rotação da mão e deve
            // ficar em RefPose.
            const bool bIsChildOfLowerArm =
                (Bones.GetParentBoneIndex(TwistIdx) == LowerArmIdx);
            FTransform TargetTwist = TwistRef;
            if (bIsChildOfLowerArm) {
              const float Dist =
                  FVector::DotProduct(TwistRef.GetLocation(), BoneAxis);
              const float Fraction =
                  FMath::Clamp(Dist / ForearmLen, 0.0f, 1.0f);
              if (i == 0) {
                Twist01Frac = Fraction;
              } else if (i == 1) {
                Twist02Frac = Fraction;
              }

              const FQuat PartialTwist =
                  FQuat::Slerp(FQuat::Identity, Q_transfer, Fraction)
                      .GetNormalized();
              TargetTwist.SetRotation(
                  (PartialTwist * TwistRef.GetRotation()).GetNormalized());
            }

            if (ArmOverlayPose != nullptr && Alpha < 0.999f) {
              Output.Pose[TwistIdx] = BlendBoneTransforms(
                  RestContext.Pose[TwistIdx], TargetTwist, Alpha);
            } else {
              Output.Pose[TwistIdx] = TargetTwist;
            }

            // Aplica o ganho de espessura radial nos twist bones do antebraço
            // (i < 2)
            if (i < 2) {
              Output.Pose[TwistIdx].SetScale3D(
                  Output.Pose[TwistIdx].GetScale3D() * LowerTwistScale);
            }
          }

          // Reforça levemente a espessura radial do bíceps e dos corretivos do
          // cotovelo
          const FVector BicepsTwistScale =
              MakeRadialScale(1.0f, FMath::Lerp(1.0f, 1.14f, Alpha));
          for (FName BicepsBone :
               {TEXT("upperarm_twist_01_r"), TEXT("upperarm_twist_02_r")}) {
            const FCompactPoseBoneIndex Idx = FindArmCompactBone(BicepsBone);
            if (Idx != INDEX_NONE) {
              Output.Pose[Idx].SetScale3D(Output.Pose[Idx].GetScale3D() *
                                          BicepsTwistScale);
            }
          }
          const float ElbowCorrectiveScale = FMath::Lerp(1.0f, 1.12f, Alpha);
          for (FName ElbowBone :
               {TEXT("lowerarm_bck_r"), TEXT("lowerarm_fwd_r"),
                TEXT("lowerarm_in_r"), TEXT("lowerarm_out_r")}) {
            const FCompactPoseBoneIndex Idx = FindArmCompactBone(ElbowBone);
            if (Idx != INDEX_NONE) {
              Output.Pose[Idx].SetScale3D(Output.Pose[Idx].GetScale3D() *
                                          ElbowCorrectiveScale);
            }
          }

          if (Alpha > 0.99f && !bLoggedArmCollectionDiag) {
            bLoggedArmCollectionDiag = true;
            UE_LOG(LogTemp, Warning,
                   TEXT("PatientAnimInstance: Swing-Twist antebraço aplicado "
                        "(Q_twist=%.1f deg, lowerarm_twist_01_r frac=%.2f, "
                        "lowerarm_twist_02_r frac=%.2f)"),
                   FMath::RadiansToDegrees(Q_twist.GetAngle()), Twist01Frac,
                   Twist02Frac);
          }
        } else if (ArmOverlayPose != nullptr) {
          for (FCompactPoseBoneIndex Idx : {LowerTwist01Idx, LowerTwist02Idx,
                                            WristInnerIdx, WristOuterIdx}) {
            if (Idx != INDEX_NONE) {
              Output.Pose[Idx] = RestContext.Pose[Idx];
            }
          }
        }
      } else if (ArmOverlayPose != nullptr) {
        for (FCompactPoseBoneIndex Idx :
             {LowerTwist01Idx, LowerTwist02Idx, WristInnerIdx, WristOuterIdx}) {
          if (Idx != INDEX_NONE) {
            Output.Pose[Idx] = RestContext.Pose[Idx];
          }
        }
      }
      // Evita que a pele do braço esquerdo atravesse a manga esquerda do
      // moletom: afina apenas os ossos folha do braço esquerdo (sem alterar
      // escala/posição estrutural de lowerarm_l ou hand_l).
      if (LeftSleeveTuckAlpha > 0.001f) {
        const float LeftSkinTuck =
            FMath::Lerp(1.0f, 0.50f, LeftSleeveTuckAlpha);
        for (FName LeftTuckBone :
             {TEXT("upperarm_twist_01_l"), TEXT("upperarm_twist_02_l"),
              TEXT("lowerarm_twist_01_l"), TEXT("lowerarm_twist_02_l"),
              TEXT("lowerarm_bck_l"), TEXT("lowerarm_fwd_l"),
              TEXT("lowerarm_in_l"), TEXT("lowerarm_out_l"),
              TEXT("upperarm_bck_l"), TEXT("upperarm_fwd_l"),
              TEXT("upperarm_in_l"), TEXT("upperarm_out_l"),
              TEXT("wrist_inner_l"), TEXT("wrist_outer_l")}) {
          const FCompactPoseBoneIndex Idx = FindArmCompactBone(LeftTuckBone);
          if (Idx != INDEX_NONE) {
            Output.Pose[Idx].SetScale3D(Output.Pose[Idx].GetScale3D() *
                                        LeftSkinTuck);
          }
        }
      }
    }
  }

  // Injeta curvas faciais diretamente no FPoseContext nativo (Output.Curve)
  // RigLogic (AnimNode_RigLogic) lê diretamente de InputContext.Curve para
  // acionar os 843 ossos da face!
  auto SetFaceCurve = [&](FName InName, float InValue, bool bIsMorph = false) {
    Output.Curve.Set(InName, InValue);
    if (bIsMorph) {
      Output.Curve.SetFlags(InName, UE::Anim::ECurveElementFlags::MorphTarget);
    }
  };

  // 1. Piscada (Blinking)
  for (FName Name :
       {FName(TEXT("CTRL_expressions.eyeBlinkL")),
        FName(TEXT("CTRL_expressions.eyeBlinkR")),
        FName(TEXT("CTRL_expressions_eyeBlinkL")),
        FName(TEXT("CTRL_expressions_eyeBlinkR")),
        FName(TEXT("CTRL_L_eye_blink.ty")), FName(TEXT("CTRL_R_eye_blink.ty")),
        FName(TEXT("CTRL_L_eye_blink_ty")), FName(TEXT("CTRL_R_eye_blink_ty")),
        FName(TEXT("CTRL_L_eye_blink")), FName(TEXT("CTRL_R_eye_blink")),
        FName(TEXT("eyeBlinkLeft")), FName(TEXT("eyeBlinkRight")),
        FName(TEXT("eyeBlinkL")), FName(TEXT("eyeBlinkR")),
        FName(TEXT("EyeBlinkLeft")), FName(TEXT("EyeBlinkRight")),
        FName(TEXT("Blink"))}) {
    SetFaceCurve(Name, BlinkWeight, false);
  }
  for (FName Name :
       {FName(TEXT("head_lod0_mesh__eye_blink_L")),
        FName(TEXT("head_lod0_mesh__eye_blink_R")),
        FName(TEXT("cartilage_lod0_mesh__eye_blink_L")),
        FName(TEXT("cartilage_lod0_mesh__eye_blink_R")),
        FName(TEXT("head_wm1_blink_L")), FName(TEXT("head_wm1_blink_R"))}) {
    SetFaceCurve(Name, BlinkWeight, true);
  }

  // 2. Mandíbula / Fala (Jaw Open - fala natural sem distorção extrema)
  // Quando há compressão labial (LipsPress nos fonemas M, B, P), a mandíbula
  // modera para vedar os lábios
  const float EffectiveJaw =
      FMath::Clamp(JawOpen * (1.0f - LipsPress * 0.80f), 0.0f, 1.0f);
  for (FName Name :
       {FName(TEXT("CTRL_expressions.jawOpen")),
        FName(TEXT("CTRL_expressions_jawOpen")), FName(TEXT("CTRL_C_jaw.ty")),
        FName(TEXT("CTRL_C_jaw_ty")), FName(TEXT("CTRL_C_jaw")),
        FName(TEXT("jawOpen")), FName(TEXT("JawOpen"))}) {
    SetFaceCurve(Name, EffectiveJaw, false);
  }
  for (FName Name : {FName(TEXT("head_lod0_mesh__jaw_open")),
                     FName(TEXT("head_wm1_jawOpen"))}) {
    SetFaceCurve(Name, EffectiveJaw, true);
  }

  // 3. Sorriso (Smile / Mouth Corner Pull)
  for (FName Name : {FName(TEXT("CTRL_expressions.mouthCornerPullL")),
                     FName(TEXT("CTRL_expressions.mouthCornerPullR")),
                     FName(TEXT("CTRL_expressions.mouthSmileL")),
                     FName(TEXT("CTRL_expressions.mouthSmileR")),
                     FName(TEXT("CTRL_expressions_mouthCornerPullL")),
                     FName(TEXT("CTRL_expressions_mouthCornerPullR")),
                     FName(TEXT("CTRL_expressions_mouthSmileL")),
                     FName(TEXT("CTRL_expressions_mouthSmileR")),
                     FName(TEXT("CTRL_L_mouth_cornerPull.ty")),
                     FName(TEXT("CTRL_R_mouth_cornerPull.ty")),
                     FName(TEXT("CTRL_L_mouth_cornerPull_ty")),
                     FName(TEXT("CTRL_R_mouth_cornerPull_ty")),
                     FName(TEXT("CTRL_L_mouth_cornerPull")),
                     FName(TEXT("CTRL_R_mouth_cornerPull")),
                     FName(TEXT("mouthSmileLeft")),
                     FName(TEXT("mouthSmileRight")),
                     FName(TEXT("mouthSmileL")),
                     FName(TEXT("mouthSmileR")),
                     FName(TEXT("mouthCornerPullL")),
                     FName(TEXT("mouthCornerPullR")),
                     FName(TEXT("MouthSmileLeft")),
                     FName(TEXT("MouthSmileRight")),
                     FName(TEXT("Smile"))}) {
    SetFaceCurve(Name, Smile, false);
  }
  for (FName Name :
       {FName(TEXT("head_lod0_mesh__mouth_cornerPull_left")),
        FName(TEXT("head_lod0_mesh__mouth_cornerPull_right")),
        FName(TEXT("head_wm3_smile_L")), FName(TEXT("head_wm3_smile_R"))}) {
    SetFaceCurve(Name, Smile, true);
  }

  // 4. Tristeza / Comissura Labial (Frown / Mouth Corner Depress)
  for (FName Name : {FName(TEXT("CTRL_expressions.mouthCornerDepressL")),
                     FName(TEXT("CTRL_expressions.mouthCornerDepressR")),
                     FName(TEXT("CTRL_expressions.mouthCornerDownL")),
                     FName(TEXT("CTRL_expressions.mouthCornerDownR")),
                     FName(TEXT("CTRL_expressions_mouthCornerDepressL")),
                     FName(TEXT("CTRL_expressions_mouthCornerDepressR")),
                     FName(TEXT("CTRL_expressions_mouthFrownL")),
                     FName(TEXT("CTRL_expressions_mouthFrownR")),
                     FName(TEXT("CTRL_L_mouth_cornerDepress.ty")),
                     FName(TEXT("CTRL_R_mouth_cornerDepress.ty")),
                     FName(TEXT("CTRL_L_mouth_cornerDepress_ty")),
                     FName(TEXT("CTRL_R_mouth_cornerDepress_ty")),
                     FName(TEXT("CTRL_L_mouth_cornerDepress")),
                     FName(TEXT("CTRL_R_mouth_cornerDepress")),
                     FName(TEXT("mouthFrownLeft")),
                     FName(TEXT("mouthFrownRight")),
                     FName(TEXT("mouthCornerDepressL")),
                     FName(TEXT("mouthCornerDepressR")),
                     FName(TEXT("MouthFrownLeft")),
                     FName(TEXT("MouthFrownRight")),
                     FName(TEXT("Frown"))}) {
    SetFaceCurve(Name, Frown, false);
  }
  for (FName Name : {FName(TEXT("head_lod0_mesh__mouth_cornerDepress_L")),
                     FName(TEXT("head_lod0_mesh__mouth_cornerDepress_R"))}) {
    SetFaceCurve(Name, Frown, true);
  }

  // 5. Sobrancelha Medial (Brow Inner Up) com assimetria anatômica e
  // inquisitiva
  const float BrowInL =
      FMath::Clamp(BrowInnerUp * 1.10f + QuizzicalAsym * 0.35f, 0.0f, 1.0f);
  const float BrowInR =
      FMath::Clamp(BrowInnerUp * 0.90f - QuizzicalAsym * 0.20f, 0.0f, 1.0f);
  for (FName Name :
       {FName(TEXT("CTRL_expressions.browRaiseInL")),
        FName(TEXT("CTRL_expressions_browRaiseInL")),
        FName(TEXT("CTRL_L_brow_raiseIn.ty")),
        FName(TEXT("CTRL_L_brow_raiseIn_ty")),
        FName(TEXT("CTRL_L_brow_raiseIn")), FName(TEXT("browRaiseInL")),
        FName(TEXT("browInnerUpLeft")), FName(TEXT("BrowInnerUpLeft"))}) {
    SetFaceCurve(Name, BrowInL, false);
  }
  for (FName Name :
       {FName(TEXT("CTRL_expressions.browRaiseInR")),
        FName(TEXT("CTRL_expressions_browRaiseInR")),
        FName(TEXT("CTRL_R_brow_raiseIn.ty")),
        FName(TEXT("CTRL_R_brow_raiseIn_ty")),
        FName(TEXT("CTRL_R_brow_raiseIn")), FName(TEXT("browRaiseInR")),
        FName(TEXT("browInnerUpRight")), FName(TEXT("BrowInnerUpRight"))}) {
    SetFaceCurve(Name, BrowInR, false);
  }
  SetFaceCurve(FName(TEXT("browInnerUp")), BrowInnerUp, false);
  SetFaceCurve(FName(TEXT("BrowInnerUp")), BrowInnerUp, false);
  SetFaceCurve(FName(TEXT("head_lod0_mesh__brow_raiseIn_L")), BrowInL, true);
  SetFaceCurve(FName(TEXT("head_lod0_mesh__brow_raiseIn_R")), BrowInR, true);
  SetFaceCurve(FName(TEXT("head_lod0_mesh__BraiseIn_Bdown__browInnerRaise_L")),
               BrowInL, true);
  SetFaceCurve(FName(TEXT("head_lod0_mesh__BraiseIn_Bdown__browInnerRaise_R")),
               BrowInR, true);
  SetFaceCurve(FName(TEXT("head_wm1_browsRaiseInner_L")), BrowInL, true);
  SetFaceCurve(FName(TEXT("head_wm1_browsRaiseInner_R")), BrowInR, true);

  // 6. Sobrancelha Lateral (Brow Outer Up) com assimetria anatômica e
  // arqueamento inquisitivo acentuado (Quizzical Brow)
  const float BrowOutL =
      FMath::Clamp(BrowOuterUp * 1.10f + QuizzicalAsym * 0.65f, 0.0f, 1.0f);
  const float BrowOutR =
      FMath::Clamp(BrowOuterUp * 0.90f - QuizzicalAsym * 0.45f, 0.0f, 1.0f);
  for (FName Name :
       {FName(TEXT("CTRL_expressions.browRaiseOuterL")),
        FName(TEXT("CTRL_expressions_browRaiseOuterL")),
        FName(TEXT("CTRL_L_brow_raiseOut.ty")),
        FName(TEXT("CTRL_L_brow_raiseOut_ty")),
        FName(TEXT("CTRL_L_brow_raiseOut")), FName(TEXT("browRaiseOuterL")),
        FName(TEXT("browOuterUpLeft")), FName(TEXT("BrowOuterUpLeft"))}) {
    SetFaceCurve(Name, BrowOutL, false);
  }
  for (FName Name :
       {FName(TEXT("CTRL_expressions.browRaiseOuterR")),
        FName(TEXT("CTRL_expressions_browRaiseOuterR")),
        FName(TEXT("CTRL_R_brow_raiseOut.ty")),
        FName(TEXT("CTRL_R_brow_raiseOut_ty")),
        FName(TEXT("CTRL_R_brow_raiseOut")), FName(TEXT("browRaiseOuterR")),
        FName(TEXT("browOuterUpRight")), FName(TEXT("BrowOuterUpRight"))}) {
    SetFaceCurve(Name, BrowOutR, false);
  }
  SetFaceCurve(FName(TEXT("head_lod0_mesh__brow_raiseOuter_left")), BrowOutL,
               true);
  SetFaceCurve(FName(TEXT("head_lod0_mesh__brow_raiseOuter_right")), BrowOutR,
               true);
  SetFaceCurve(FName(TEXT("head_wm1_browsRaiseOuter_L")), BrowOutL, true);
  SetFaceCurve(FName(TEXT("head_wm1_browsRaiseOuter_R")), BrowOutR, true);

  // 7. Sobrancelha Franzida (Brow Down + Brow Lateral para enrugamento glabelar
  // profundo)
  const float BrowDownL =
      FMath::Clamp(BrowDown - QuizzicalAsym * 0.30f, 0.0f, 1.0f);
  const float BrowDownR =
      FMath::Clamp(BrowDown + QuizzicalAsym * 0.30f, 0.0f, 1.0f);
  for (FName Name :
       {FName(TEXT("CTRL_expressions.browDownL")),
        FName(TEXT("CTRL_expressions_browDownL")),
        FName(TEXT("CTRL_expressions.browLateralL")),
        FName(TEXT("CTRL_expressions_browLateralL")),
        FName(TEXT("CTRL_L_brow_down.ty")), FName(TEXT("CTRL_L_brow_down_ty")),
        FName(TEXT("CTRL_L_brow_down")), FName(TEXT("CTRL_L_brow_lateral.ty")),
        FName(TEXT("CTRL_L_brow_lateral_tx")), FName(TEXT("browDownLeft")),
        FName(TEXT("browDownL")), FName(TEXT("BrowDownLeft"))}) {
    SetFaceCurve(Name, BrowDownL, false);
  }
  for (FName Name :
       {FName(TEXT("CTRL_expressions.browDownR")),
        FName(TEXT("CTRL_expressions_browDownR")),
        FName(TEXT("CTRL_expressions.browLateralR")),
        FName(TEXT("CTRL_expressions_browLateralR")),
        FName(TEXT("CTRL_R_brow_down.ty")), FName(TEXT("CTRL_R_brow_down_ty")),
        FName(TEXT("CTRL_R_brow_down")), FName(TEXT("CTRL_R_brow_lateral.ty")),
        FName(TEXT("CTRL_R_brow_lateral_tx")), FName(TEXT("browDownRight")),
        FName(TEXT("browDownR")), FName(TEXT("BrowDownRight"))}) {
    SetFaceCurve(Name, BrowDownR, false);
  }
  SetFaceCurve(FName(TEXT("head_lod0_mesh__brow_down_L")), BrowDownL, true);
  SetFaceCurve(FName(TEXT("head_lod0_mesh__brow_down_R")), BrowDownR, true);
  SetFaceCurve(FName(TEXT("head_lod0_mesh__brow_lateral_L")), BrowDownL, true);
  SetFaceCurve(FName(TEXT("head_lod0_mesh__brow_lateral_R")), BrowDownR, true);
  SetFaceCurve(FName(TEXT("head_lod0_mesh__Bdown_Blateral__browLower_L")),
               BrowDownL, true);
  SetFaceCurve(FName(TEXT("head_lod0_mesh__Bdown_Blateral__browLower_R")),
               BrowDownR, true);
  SetFaceCurve(FName(TEXT("head_wm2_browsDown_L")), BrowDownL, true);
  SetFaceCurve(FName(TEXT("head_wm2_browsDown_R")), BrowDownR, true);

  // 7b. Olhos Arregalados / Alerta (Eye Wide - AU5)
  for (FName Name :
       {FName(TEXT("CTRL_expressions.eyeUpperLidUpL")),
        FName(TEXT("CTRL_expressions.eyeUpperLidUpR")),
        FName(TEXT("CTRL_expressions.eyeWidenL")),
        FName(TEXT("CTRL_expressions.eyeWidenR")),
        FName(TEXT("CTRL_expressions_eyeUpperLidUpL")),
        FName(TEXT("CTRL_expressions_eyeUpperLidUpR")),
        FName(TEXT("CTRL_L_eye_eyelidU.ty")),
        FName(TEXT("CTRL_R_eye_eyelidU.ty")),
        FName(TEXT("CTRL_L_eye_faceUpperLidUp_ty")),
        FName(TEXT("CTRL_R_eye_faceUpperLidUp_ty")),
        FName(TEXT("eyeUpperLidUpL")), FName(TEXT("eyeUpperLidUpR")),
        FName(TEXT("EyeWideLeft")), FName(TEXT("EyeWideRight"))}) {
    SetFaceCurve(Name, EyeWide, false);
  }
  SetFaceCurve(FName(TEXT("head_lod0_mesh__eye_faceUpperLidUp_L")), EyeWide,
               true);
  SetFaceCurve(FName(TEXT("head_lod0_mesh__eye_faceUpperLidUp_R")), EyeWide,
               true);

  // 8. Aperto dos Olhos (Squint)
  for (FName Name :
       {FName(TEXT("CTRL_expressions.eyeSquintInnerL")),
        FName(TEXT("CTRL_expressions.eyeSquintInnerR")),
        FName(TEXT("CTRL_expressions_eyeSquintInnerL")),
        FName(TEXT("CTRL_expressions_eyeSquintInnerR")),
        FName(TEXT("CTRL_L_eye_squintInner.ty")),
        FName(TEXT("CTRL_R_eye_squintInner.ty")),
        FName(TEXT("CTRL_L_eye_squintInner_ty")),
        FName(TEXT("CTRL_R_eye_squintInner_ty")),
        FName(TEXT("CTRL_L_eye_squintInner")),
        FName(TEXT("CTRL_R_eye_squintInner")), FName(TEXT("eyeSquintLeft")),
        FName(TEXT("eyeSquintRight")), FName(TEXT("eyeSquintInnerL")),
        FName(TEXT("eyeSquintInnerR")), FName(TEXT("EyeSquintLeft")),
        FName(TEXT("EyeSquintRight")), FName(TEXT("Squint"))}) {
    SetFaceCurve(Name, Squint, false);
  }
  for (FName Name : {FName(TEXT("head_lod0_mesh__eye_squintInner_L")),
                     FName(TEXT("head_lod0_mesh__eye_squintInner_R")),
                     FName(TEXT("cartilage_lod0_mesh__eye_squintInner_L")),
                     FName(TEXT("cartilage_lod0_mesh__eye_squintInner_R")),
                     FName(TEXT("head_wm1_squintInner_L")),
                     FName(TEXT("head_wm1_squintInner_R"))}) {
    SetFaceCurve(Name, Squint, true);
  }

  // 9. Bochechas (Cheek Raise) - tônus malar suave sem ocluir a esclera
  // inferior
  const float EffectiveCheekRaise = CheekRaise * 0.65f;
  for (FName Name :
       {FName(TEXT("CTRL_expressions.eyeCheekRaiseL")),
        FName(TEXT("CTRL_expressions.eyeCheekRaiseR")),
        FName(TEXT("CTRL_expressions_eyeCheekRaiseL")),
        FName(TEXT("CTRL_expressions_eyeCheekRaiseR")),
        FName(TEXT("CTRL_L_eye_cheekRaise.ty")),
        FName(TEXT("CTRL_R_eye_cheekRaise.ty")),
        FName(TEXT("CTRL_L_eye_cheekRaise_ty")),
        FName(TEXT("CTRL_R_eye_cheekRaise_ty")),
        FName(TEXT("CTRL_L_eye_cheekRaise")),
        FName(TEXT("CTRL_R_eye_cheekRaise")), FName(TEXT("cheekSquintLeft")),
        FName(TEXT("cheekSquintRight")), FName(TEXT("eyeCheekRaiseL")),
        FName(TEXT("eyeCheekRaiseR")), FName(TEXT("CheekSquintLeft")),
        FName(TEXT("CheekSquintRight"))}) {
    SetFaceCurve(Name, EffectiveCheekRaise, false);
  }
  for (FName Name : {FName(TEXT("head_lod0_mesh__eye_cheekRaise_L")),
                     FName(TEXT("head_lod0_mesh__eye_cheekRaise_R")),
                     FName(TEXT("cartilage_lod0_mesh__eye_cheekRaise_L")),
                     FName(TEXT("cartilage_lod0_mesh__eye_cheekRaise_R"))}) {
    SetFaceCurve(Name, EffectiveCheekRaise, true);
  }

  // 9b. Sulco Nasolabial e Modíolo / Dimple (volume orofacial vivo na fala e no
  // sorriso)
  const float NasolabialVal = FMath::Clamp(
      0.50f * CheekRaise + 0.35f * Smile + 0.30f * Speech, 0.0f, 0.85f);
  for (FName Name : {FName(TEXT("CTRL_expressions.noseNasolabialDeepenL")),
                     FName(TEXT("CTRL_expressions.noseNasolabialDeepenR")),
                     FName(TEXT("CTRL_expressions_noseNasolabialDeepenL")),
                     FName(TEXT("CTRL_expressions_noseNasolabialDeepenR")),
                     FName(TEXT("CTRL_L_nose_nasolabialDeepen.ty")),
                     FName(TEXT("CTRL_R_nose_nasolabialDeepen.ty")),
                     FName(TEXT("CTRL_L_nose_nasolabialDeepen_ty")),
                     FName(TEXT("CTRL_R_nose_nasolabialDeepen_ty")),
                     FName(TEXT("CTRL_L_nose_nasolabialDeepen")),
                     FName(TEXT("CTRL_R_nose_nasolabialDeepen"))}) {
    SetFaceCurve(Name, NasolabialVal, false);
  }
  SetFaceCurve(FName(TEXT("head_lod0_mesh__nose_nasolabialDeepen_left")),
               NasolabialVal, true);
  SetFaceCurve(FName(TEXT("head_lod0_mesh__nose_nasolabialDeepen_right")),
               NasolabialVal, true);
  SetFaceCurve(FName(TEXT("head_lod0_mesh__nose_nasolabialDeepener_L")),
               NasolabialVal, true);
  SetFaceCurve(FName(TEXT("head_lod0_mesh__nose_nasolabialDeepener_R")),
               NasolabialVal, true);

  const float DimpleVal =
      FMath::Clamp(0.30f * Smile + 0.20f * Speech, 0.0f, 0.65f);
  for (FName Name : {FName(TEXT("CTRL_expressions.mouthDimpleL")),
                     FName(TEXT("CTRL_expressions.mouthDimpleR")),
                     FName(TEXT("CTRL_expressions_mouthDimpleL")),
                     FName(TEXT("CTRL_expressions_mouthDimpleR")),
                     FName(TEXT("CTRL_L_mouth_dimple.ty")),
                     FName(TEXT("CTRL_R_mouth_dimple.ty")),
                     FName(TEXT("CTRL_L_mouth_dimple_ty")),
                     FName(TEXT("CTRL_R_mouth_dimple_ty")),
                     FName(TEXT("CTRL_L_mouth_dimple")),
                     FName(TEXT("CTRL_R_mouth_dimple"))}) {
    SetFaceCurve(Name, DimpleVal, false);
  }

  // 10. Enrugamento Nasal (Nose Wrinkle)
  for (FName Name : {FName(TEXT("CTRL_expressions.noseWrinkleL")),
                     FName(TEXT("CTRL_expressions.noseWrinkleR")),
                     FName(TEXT("CTRL_expressions.noseWrinkleUpperL")),
                     FName(TEXT("CTRL_expressions.noseWrinkleUpperR")),
                     FName(TEXT("CTRL_expressions_noseWrinkleL")),
                     FName(TEXT("CTRL_expressions_noseWrinkleR")),
                     FName(TEXT("CTRL_expressions_noseWrinkleUpperL")),
                     FName(TEXT("CTRL_expressions_noseWrinkleUpperR")),
                     FName(TEXT("CTRL_L_nose_wrinkleUpper.ty")),
                     FName(TEXT("CTRL_R_nose_wrinkleUpper.ty")),
                     FName(TEXT("CTRL_L_nose_wrinkleUpper_ty")),
                     FName(TEXT("CTRL_R_nose_wrinkleUpper_ty")),
                     FName(TEXT("CTRL_L_nose_wrinkleUpper")),
                     FName(TEXT("CTRL_R_nose_wrinkleUpper")),
                     FName(TEXT("noseSneerLeft")),
                     FName(TEXT("noseSneerRight")),
                     FName(TEXT("noseWrinklerL")),
                     FName(TEXT("noseWrinklerR")),
                     FName(TEXT("NoseSneerLeft")),
                     FName(TEXT("NoseSneerRight"))}) {
    SetFaceCurve(Name, NoseWrinkle, false);
  }
  for (FName Name : {FName(TEXT("head_lod0_mesh__nose_wrinkle_left")),
                     FName(TEXT("head_lod0_mesh__nose_wrinkle_right"))}) {
    SetFaceCurve(Name, NoseWrinkle, true);
  }

  // 11. Queixo (Chin Raise)
  for (FName Name : {FName(TEXT("CTRL_expressions.jawChinRaiseUL")),
                     FName(TEXT("CTRL_expressions.jawChinRaiseUR")),
                     FName(TEXT("CTRL_expressions.jawChinRaiseDL")),
                     FName(TEXT("CTRL_expressions.jawChinRaiseDR")),
                     FName(TEXT("CTRL_expressions_jawChinRaiseUL")),
                     FName(TEXT("CTRL_expressions_jawChinRaiseUR")),
                     FName(TEXT("CTRL_expressions_jawChinRaiseDL")),
                     FName(TEXT("CTRL_expressions_jawChinRaiseDR")),
                     FName(TEXT("CTRL_L_jaw_ChinRaiseU.ty")),
                     FName(TEXT("CTRL_R_jaw_ChinRaiseU.ty")),
                     FName(TEXT("CTRL_L_jaw_ChinRaiseD.ty")),
                     FName(TEXT("CTRL_R_jaw_ChinRaiseD.ty")),
                     FName(TEXT("CTRL_L_jaw_chinCompress.ty")),
                     FName(TEXT("CTRL_R_jaw_chinCompress.ty")),
                     FName(TEXT("CTRL_L_jaw_ChinRaiseU_ty")),
                     FName(TEXT("CTRL_R_jaw_ChinRaiseU_ty")),
                     FName(TEXT("CTRL_L_jaw_ChinRaiseU")),
                     FName(TEXT("CTRL_R_jaw_ChinRaiseU")),
                     FName(TEXT("mouthShrugLower")),
                     FName(TEXT("mouthShrugUpper")),
                     FName(TEXT("chinRaiseL")),
                     FName(TEXT("chinRaiseR")),
                     FName(TEXT("MouthShrugLower")),
                     FName(TEXT("MouthShrugUpper"))}) {
    SetFaceCurve(Name, ChinRaise, false);
  }
  for (FName Name : {FName(TEXT("head_lod0_mesh__jaw_lowerChinRaise_L")),
                     FName(TEXT("head_lod0_mesh__jaw_lowerChinRaise_R")),
                     FName(TEXT("head_lod0_mesh__jaw_chinCompress_L")),
                     FName(TEXT("head_lod0_mesh__jaw_chinCompress_R"))}) {
    SetFaceCurve(Name, ChinRaise, true);
  }

  // 12. Bico / Funil (Mouth Pucker / Funnel)
  for (FName Name : {FName(TEXT("CTRL_expressions.mouthFunnelUL")),
                     FName(TEXT("CTRL_expressions.mouthFunnelUR")),
                     FName(TEXT("CTRL_expressions.mouthFunnelDL")),
                     FName(TEXT("CTRL_expressions.mouthFunnelDR")),
                     FName(TEXT("CTRL_expressions.mouthLipsPurseUL")),
                     FName(TEXT("CTRL_expressions.mouthLipsPurseUR")),
                     FName(TEXT("CTRL_expressions.mouthLipsPurseDL")),
                     FName(TEXT("CTRL_expressions.mouthLipsPurseDR")),
                     FName(TEXT("CTRL_expressions_mouthFunnelUL")),
                     FName(TEXT("CTRL_expressions_mouthFunnelUR")),
                     FName(TEXT("CTRL_expressions_mouthFunnelDL")),
                     FName(TEXT("CTRL_expressions_mouthFunnelDR")),
                     FName(TEXT("CTRL_expressions_mouthLipsPurseUL")),
                     FName(TEXT("CTRL_expressions_mouthLipsPurseUR")),
                     FName(TEXT("CTRL_expressions_mouthLipsPurseDL")),
                     FName(TEXT("CTRL_expressions_mouthLipsPurseDR")),
                     FName(TEXT("CTRL_expressions_mouthFunnel")),
                     FName(TEXT("CTRL_L_mouth_funnelU.ty")),
                     FName(TEXT("CTRL_R_mouth_funnelU.ty")),
                     FName(TEXT("CTRL_L_mouth_funnelD.ty")),
                     FName(TEXT("CTRL_R_mouth_funnelD.ty")),
                     FName(TEXT("CTRL_L_mouth_funnelU_ty")),
                     FName(TEXT("CTRL_R_mouth_funnelU_ty")),
                     FName(TEXT("CTRL_L_mouth_funnelD_ty")),
                     FName(TEXT("CTRL_R_mouth_funnelD_ty")),
                     FName(TEXT("CTRL_L_mouth_funnelU")),
                     FName(TEXT("CTRL_R_mouth_funnelU")),
                     FName(TEXT("mouthPucker")),
                     FName(TEXT("mouthFunnel")),
                     FName(TEXT("mouthPucker_L")),
                     FName(TEXT("mouthPucker_R")),
                     FName(TEXT("MouthPucker")),
                     FName(TEXT("MouthFunnel"))}) {
    SetFaceCurve(Name, MouthPucker, false);
  }
  for (FName Name : {FName(TEXT("head_lod0_mesh__mouth_funnel_UL")),
                     FName(TEXT("head_lod0_mesh__mouth_funnel_UR")),
                     FName(TEXT("head_lod0_mesh__mouth_funnel_DL")),
                     FName(TEXT("head_lod0_mesh__mouth_funnel_DR"))}) {
    SetFaceCurve(Name, MouthPucker, true);
  }

  // 13. Alargamento / Estiramento (Mouth Wide / Stretch fonético - sem sorriso
  // emocional)
  for (FName Name : {FName(TEXT("CTRL_expressions.mouthStretchL")),
                     FName(TEXT("CTRL_expressions.mouthStretchR")),
                     FName(TEXT("CTRL_expressions.mouthCornerWideL")),
                     FName(TEXT("CTRL_expressions.mouthCornerWideR")),
                     FName(TEXT("CTRL_expressions_mouthStretchL")),
                     FName(TEXT("CTRL_expressions_mouthStretchR")),
                     FName(TEXT("CTRL_expressions_mouthCornerWideL")),
                     FName(TEXT("CTRL_expressions_mouthCornerWideR")),
                     FName(TEXT("CTRL_L_mouth_stretch.ty")),
                     FName(TEXT("CTRL_R_mouth_stretch.ty")),
                     FName(TEXT("CTRL_L_mouth_stretch_ty")),
                     FName(TEXT("CTRL_R_mouth_stretch_ty")),
                     FName(TEXT("CTRL_L_mouth_stretch")),
                     FName(TEXT("CTRL_R_mouth_stretch")),
                     FName(TEXT("mouthStretchLeft")),
                     FName(TEXT("mouthStretchRight")),
                     FName(TEXT("mouthStretchL")),
                     FName(TEXT("mouthStretchR")),
                     FName(TEXT("MouthStretchLeft")),
                     FName(TEXT("MouthStretchRight"))}) {
    SetFaceCurve(Name, MouthWide, false);
  }

  // 14. Lábio Inferior / Mordida Labial (LowerLipIn / Bite - fonemas F, V)
  for (FName Name :
       {FName(TEXT("CTRL_expressions.mouthLowerLipBiteL")),
        FName(TEXT("CTRL_expressions.mouthLowerLipBiteR")),
        FName(TEXT("CTRL_expressions_mouthLowerLipBiteL")),
        FName(TEXT("CTRL_expressions_mouthLowerLipBiteR")),
        FName(TEXT("CTRL_L_mouth_lipBiteD.ty")),
        FName(TEXT("CTRL_R_mouth_lipBiteD.ty")),
        FName(TEXT("CTRL_L_mouth_lipBiteD_ty")),
        FName(TEXT("CTRL_R_mouth_lipBiteD_ty")),
        FName(TEXT("CTRL_L_mouth_lipBiteD")),
        FName(TEXT("CTRL_R_mouth_lipBiteD")), FName(TEXT("mouthLowerLipBiteL")),
        FName(TEXT("mouthLowerLipBiteR")), FName(TEXT("MouthRollLower"))}) {
    SetFaceCurve(Name, LowerLipIn, false);
  }
  for (FName Name : {FName(TEXT("head_lod0_mesh__mouth_lowerLipBite_L")),
                     FName(TEXT("head_lod0_mesh__mouth_lowerLipBite_R"))}) {
    SetFaceCurve(Name, LowerLipIn, true);
  }

  // 15. Compressão Labial (LipsPress - fonemas B, M, P)
  for (FName Name : {FName(TEXT("CTRL_expressions.mouthPressUL")),
                     FName(TEXT("CTRL_expressions.mouthPressUR")),
                     FName(TEXT("CTRL_expressions.mouthPressDL")),
                     FName(TEXT("CTRL_expressions.mouthPressDR")),
                     FName(TEXT("CTRL_expressions.mouthLipsTogetherUL")),
                     FName(TEXT("CTRL_expressions.mouthLipsTogetherUR")),
                     FName(TEXT("CTRL_expressions.mouthLipsTogetherDL")),
                     FName(TEXT("CTRL_expressions.mouthLipsTogetherDR")),
                     FName(TEXT("CTRL_expressions_mouthPressUL")),
                     FName(TEXT("CTRL_expressions_mouthPressUR")),
                     FName(TEXT("CTRL_expressions_mouthPressDL")),
                     FName(TEXT("CTRL_expressions_mouthPressDR")),
                     FName(TEXT("CTRL_expressions_mouthLipsTogetherUL")),
                     FName(TEXT("CTRL_expressions_mouthLipsTogetherUR")),
                     FName(TEXT("CTRL_expressions_mouthLipsTogetherDL")),
                     FName(TEXT("CTRL_expressions_mouthLipsTogetherDR")),
                     FName(TEXT("CTRL_L_mouth_lipsPressU.ty")),
                     FName(TEXT("CTRL_R_mouth_lipsPressU.ty")),
                     FName(TEXT("CTRL_L_mouth_lipsPressU_ty")),
                     FName(TEXT("CTRL_R_mouth_lipsPressU_ty")),
                     FName(TEXT("CTRL_L_mouth_lipsPressU")),
                     FName(TEXT("CTRL_R_mouth_lipsPressU")),
                     FName(TEXT("mouthPressLeft")),
                     FName(TEXT("mouthPressRight")),
                     FName(TEXT("MouthClose"))}) {
    SetFaceCurve(Name, LipsPress, false);
  }
  for (FName Name : {FName(TEXT("head_lod0_mesh__mouth_lipsPurse_UL")),
                     FName(TEXT("head_lod0_mesh__mouth_lipsPurse_UR")),
                     FName(TEXT("head_lod0_mesh__mouth_lipsPurse_DL")),
                     FName(TEXT("head_lod0_mesh__mouth_lipsPurse_DR"))}) {
    SetFaceCurve(Name, LipsPress, true);
  }

  // 16. Elevação do Lábio Superior (UpperLipUp)
  for (FName Name :
       {FName(TEXT("CTRL_expressions.mouthUpperLipRaiseL")),
        FName(TEXT("CTRL_expressions.mouthUpperLipRaiseR")),
        FName(TEXT("CTRL_expressions_mouthUpperLipRaiseL")),
        FName(TEXT("CTRL_expressions_mouthUpperLipRaiseR")),
        FName(TEXT("CTRL_L_mouth_upperLipRaise.ty")),
        FName(TEXT("CTRL_R_mouth_upperLipRaise.ty")),
        FName(TEXT("CTRL_L_mouth_upperLipRaise_ty")),
        FName(TEXT("CTRL_R_mouth_upperLipRaise_ty")),
        FName(TEXT("CTRL_L_mouth_upperLipRaise")),
        FName(TEXT("CTRL_R_mouth_upperLipRaise")),
        FName(TEXT("mouthUpperLipRaiseL")), FName(TEXT("mouthUpperLipRaiseR")),
        FName(TEXT("MouthUpperUpLeft")), FName(TEXT("MouthUpperUpRight"))}) {
    SetFaceCurve(Name, UpperLipUp, false);
  }
  for (FName Name :
       {FName(TEXT("head_lod0_mesh__mouth_upperLipRaise_left")),
        FName(TEXT("head_lod0_mesh__mouth_upperLipRaise_right"))}) {
    SetFaceCurve(Name, UpperLipUp, true);
  }

  // 17. Língua (TongueUp - fonemas L, R, LH)
  for (FName Name :
       {FName(TEXT("CTRL_C_tongue_tipMove.ty")),
        FName(TEXT("CTRL_C_tongue_bendTwist.ty")),
        FName(TEXT("CTRL_C_tongue_tipMove_ty")),
        FName(TEXT("CTRL_C_tongue_bendTwist_ty")),
        FName(TEXT("CTRL_C_tongue_tipMove")), FName(TEXT("TongueOut"))}) {
    SetFaceCurve(Name, TongueUp, false);
  }

  // 18. Olhar dos olhos (Gaze tracking nas curvas do RigLogic e morph targets)
  const float SafeMaxYaw = FMath::Max(MaxEyeYaw, 1.0f);
  const float SafeMaxPitch = FMath::Max(MaxEyePitch, 1.0f);
  const float NormEyeYaw = FMath::Clamp(EyeYaw / SafeMaxYaw, -1.0f, 1.0f);
  const float NormEyePitch = FMath::Clamp(EyePitch / SafeMaxPitch, -1.0f, 1.0f);
  const float EyeRightVal = NormEyeYaw > 0.0f ? NormEyeYaw : 0.0f;
  const float EyeLeftVal = NormEyeYaw < 0.0f ? -NormEyeYaw : 0.0f;
  const float EyeUpVal = NormEyePitch > 0.0f ? NormEyePitch : 0.0f;
  const float EyeDownVal = NormEyePitch < 0.0f ? -NormEyePitch : 0.0f;

  for (FName Name :
       {FName(TEXT("CTRL_expressions.eyeLookLeftL")),
        FName(TEXT("CTRL_expressions.eyeLookLeftR")),
        FName(TEXT("CTRL_expressions_eyeLookLeftL")),
        FName(TEXT("CTRL_expressions_eyeLookLeftR")),
        FName(TEXT("eyeLookLeftL")), FName(TEXT("eyeLookLeftR")),
        FName(TEXT("eye_lookLeft_L")), FName(TEXT("eye_lookLeft_R")),
        FName(TEXT("eyeLookLeftLeft")), FName(TEXT("eyeLookLeftRight")),
        FName(TEXT("EyeLookLeftLeft")), FName(TEXT("EyeLookLeftRight"))}) {
    SetFaceCurve(Name, EyeLeftVal, false);
  }
  for (FName Name : {FName(TEXT("head_lod0_mesh__eye_lookLeft_L")),
                     FName(TEXT("head_lod0_mesh__eye_lookLeft_R")),
                     FName(TEXT("cartilage_lod0_mesh__eye_lookLeft_L")),
                     FName(TEXT("cartilage_lod0_mesh__eye_lookLeft_R"))}) {
    SetFaceCurve(Name, EyeLeftVal, true);
  }

  for (FName Name :
       {FName(TEXT("CTRL_expressions.eyeLookRightL")),
        FName(TEXT("CTRL_expressions.eyeLookRightR")),
        FName(TEXT("CTRL_expressions_eyeLookRightL")),
        FName(TEXT("CTRL_expressions_eyeLookRightR")),
        FName(TEXT("eyeLookRightL")), FName(TEXT("eyeLookRightR")),
        FName(TEXT("eye_lookRight_L")), FName(TEXT("eye_lookRight_R")),
        FName(TEXT("eyeLookRightLeft")), FName(TEXT("eyeLookRightRight")),
        FName(TEXT("EyeLookRightLeft")), FName(TEXT("EyeLookRightRight"))}) {
    SetFaceCurve(Name, EyeRightVal, false);
  }
  for (FName Name : {FName(TEXT("head_lod0_mesh__eye_lookRight_L")),
                     FName(TEXT("head_lod0_mesh__eye_lookRight_R")),
                     FName(TEXT("cartilage_lod0_mesh__eye_lookRight_L")),
                     FName(TEXT("cartilage_lod0_mesh__eye_lookRight_R"))}) {
    SetFaceCurve(Name, EyeRightVal, true);
  }

  for (FName Name :
       {FName(TEXT("CTRL_expressions.eyeLookUpL")),
        FName(TEXT("CTRL_expressions.eyeLookUpR")),
        FName(TEXT("CTRL_expressions_eyeLookUpL")),
        FName(TEXT("CTRL_expressions_eyeLookUpR")), FName(TEXT("eyeLookUpL")),
        FName(TEXT("eyeLookUpR")), FName(TEXT("eye_lookUp_L")),
        FName(TEXT("eye_lookUp_R")), FName(TEXT("eyeLookUpLeft")),
        FName(TEXT("eyeLookUpRight")), FName(TEXT("EyeLookUpLeft")),
        FName(TEXT("EyeLookUpRight"))}) {
    SetFaceCurve(Name, EyeUpVal, false);
  }
  for (FName Name : {FName(TEXT("head_lod0_mesh__eye_lookUp_L")),
                     FName(TEXT("head_lod0_mesh__eye_lookUp_R")),
                     FName(TEXT("cartilage_lod0_mesh__eye_lookUp_L")),
                     FName(TEXT("cartilage_lod0_mesh__eye_lookUp_R"))}) {
    SetFaceCurve(Name, EyeUpVal, true);
  }

  for (FName Name :
       {FName(TEXT("CTRL_expressions.eyeLookDownL")),
        FName(TEXT("CTRL_expressions.eyeLookDownR")),
        FName(TEXT("CTRL_expressions_eyeLookDownL")),
        FName(TEXT("CTRL_expressions_eyeLookDownR")),
        FName(TEXT("eyeLookDownL")), FName(TEXT("eyeLookDownR")),
        FName(TEXT("eye_lookDown_L")), FName(TEXT("eye_lookDown_R")),
        FName(TEXT("eyeLookDownLeft")), FName(TEXT("eyeLookDownRight")),
        FName(TEXT("EyeLookDownLeft")), FName(TEXT("EyeLookDownRight"))}) {
    SetFaceCurve(Name, EyeDownVal, false);
  }
  for (FName Name : {FName(TEXT("head_lod0_mesh__eye_lookDown_L")),
                     FName(TEXT("head_lod0_mesh__eye_lookDown_R")),
                     FName(TEXT("cartilage_lod0_mesh__eye_lookDown_L")),
                     FName(TEXT("cartilage_lod0_mesh__eye_lookDown_R"))}) {
    SetFaceCurve(Name, EyeDownVal, true);
  }

  // Raw Controls bipolares do RigLogic (apenas os master controls para evitar
  // duplicação ou estrabismo)
  SetFaceCurve(FName(TEXT("CTRL_C_eye_parallelLook.tx")), -NormEyeYaw, false);
  SetFaceCurve(FName(TEXT("CTRL_C_eye_parallelLook.ty")), NormEyePitch, false);

  if (!bIsFaceInstance && !bIsClothingInstance) {
    ApplyLook(Output);
  }
  return true;
}

void FPatientAnimInstanceProxy::ApplyLook(FPoseContext &Output) {
  const FBoneContainer &Bones = Output.Pose.GetBoneContainer();
  auto FindBone =
      [&Bones](std::initializer_list<FName> Names) -> FCompactPoseBoneIndex {
    for (FName Name : Names) {
      const int32 BoneIdx = Bones.GetPoseBoneIndexForBoneName(Name);
      if (BoneIdx != INDEX_NONE) {
        return Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(BoneIdx));
      }
    }
    return FCompactPoseBoneIndex(INDEX_NONE);
  };

  const FCompactPoseBoneIndex Pelvis =
      FindBone({TEXT("pelvis"), TEXT("Pelvis")});
  const FCompactPoseBoneIndex Spine1 =
      FindBone({TEXT("Spine1"), TEXT("spine_02"), TEXT("spine_01")});
  const FCompactPoseBoneIndex Spine2 =
      FindBone({TEXT("Spine2"), TEXT("spine_04"), TEXT("spine_03")});
  const FCompactPoseBoneIndex Neck1 = FindBone({TEXT("neck_01"), TEXT("Neck")});
  const FCompactPoseBoneIndex Neck2 = FindBone({TEXT("neck_02")});
  const FCompactPoseBoneIndex Head = FindBone({TEXT("head"), TEXT("Head")});
  const FCompactPoseBoneIndex LeftEye =
      FindBone({TEXT("LeftEye"), TEXT("FACIAL_L_Eye"), TEXT("eye_l")});
  const FCompactPoseBoneIndex RightEye =
      FindBone({TEXT("RightEye"), TEXT("FACIAL_R_Eye"), TEXT("eye_r")});
  const FCompactPoseBoneIndex LeftShoulder =
      FindBone({TEXT("LeftShoulder"), TEXT("clavicle_l")});
  const FCompactPoseBoneIndex RightShoulder =
      FindBone({TEXT("RightShoulder"), TEXT("clavicle_r")});
  const FCompactPoseBoneIndex PrimaryNeck = Neck1 != INDEX_NONE ? Neck1 : Neck2;
  if (PrimaryNeck == INDEX_NONE || Head == INDEX_NONE) {
    return;
  }
  const bool bHasEyes = LeftEye != INDEX_NONE && RightEye != INDEX_NONE;

  // Offset procedural do corpo inteiro (translação da pelve; Y > 0 move para a
  // esquerda do observador / centro da cadeira)
  if (Pelvis != INDEX_NONE && !BodyOffset.IsZero()) {
    Output.Pose[Pelvis].AddToTranslation(BodyOffset);
  }

  FCSPose<FCompactPose> CSPose;
  CSPose.InitPose(Output.Pose);

  const FTransform HeadCS = CSPose.GetComponentSpaceTransform(Head);
  const FTransform NeckCS = CSPose.GetComponentSpaceTransform(PrimaryNeck);
  const FQuat NeckParentRot =
      CSPose.GetComponentSpaceTransform(Bones.GetParentBoneIndex(PrimaryNeck))
          .GetRotation();

  FVector EyesCS = HeadCS.GetLocation() + HeadCS.GetRotation().RotateVector(
                                              FVector(0.0f, 10.0f, 4.0f));
  if (bHasEyes) {
    EyesCS = (CSPose.GetComponentSpaceTransform(LeftEye).GetLocation() +
              CSPose.GetComponentSpaceTransform(RightEye).GetLocation()) *
             0.5f;
  }

  // 1. RESPIRAÇÃO TORÁCICA E CLAVICULAR (~0.23 Hz, ~14 rpm com suspiros
  // periódicos)
  const float BreathPhase = LifeTime * 1.45f;
  const float BreathSine = FMath::Sin(BreathPhase);
  const float BreathNorm = (BreathSine + 1.0f) * 0.5f;
  const float BreathCurve = FMath::Pow(BreathNorm, 1.4f) * 2.0f - 1.0f;

  // Suspiro profundo periódico (a cada ~28 segundos)
  const float SighCycle = FMath::Sin(LifeTime * 0.22f);
  const float SighFactor =
      (SighCycle > 0.82f) ? (1.0f + 0.95f * (SighCycle - 0.82f) / 0.18f) : 1.0f;

  // 2. REAJUSTE POSTURAL LENTO (Micro-shift de peso na cadeira a cada 30-45s
  // para eliminar postura congelada)
  const float PosturePhase = LifeTime * 0.08f;
  const float PostureRoll =
      0.55f * FMath::Sin(PosturePhase) * FMath::Cos(PosturePhase * 0.6f);
  const float PosturePitch = 0.40f * FMath::Sin(PosturePhase * 0.7f + 0.8f);

  // 3. GESTOS CLAVICULARES CONVERSACIONAIS (Micro-elevação de ombros em ênfase
  // de fala)
  const float SpeechShrug = FMath::Clamp(Speech * 2.2f, 0.0f, 1.0f) *
                            (0.55f + 0.25f * FMath::Sin(LifeTime * 3.8f));

  // Interpolação suave dos estados emocionais para linguagem corporal do tronco
  // e das mãos
  const float TargetAnxious =
      (CurrentEmotionTone == EPatientEmotionTone::Anxious)
          ? 1.0f
          : FMath::Max(ForcedConcern, ForcedPain);
  const float TargetThinking =
      (CurrentEmotionTone == EPatientEmotionTone::Thinking || bCognitiveGlance)
          ? 1.0f
          : ForcedHesitation;
  const float TargetConfused =
      (CurrentEmotionTone == EPatientEmotionTone::Confused) ? 1.0f : 0.0f;
  const float TargetDefensive =
      (CurrentEmotionTone == EPatientEmotionTone::Defensive) ? 1.0f : 0.0f;
  const float TargetRelieved =
      (CurrentEmotionTone == EPatientEmotionTone::Relieved) ? 1.0f : 0.0f;

  SmoothedAnxious =
      FMath::FInterpTo(SmoothedAnxious, TargetAnxious, DeltaTime, 3.5f);
  SmoothedThinking =
      FMath::FInterpTo(SmoothedThinking, TargetThinking, DeltaTime, 4.0f);
  SmoothedConfused =
      FMath::FInterpTo(SmoothedConfused, TargetConfused, DeltaTime, 4.0f);
  SmoothedDefensive =
      FMath::FInterpTo(SmoothedDefensive, TargetDefensive, DeltaTime, 5.5f);
  SmoothedRelieved =
      FMath::FInterpTo(SmoothedRelieved, TargetRelieved, DeltaTime, 3.0f);

  // Curvas da animação procedural da Etapa 9 (mão esquerda puxando a manga
  // direita)
  float SleeveGestureIKWeight = 0.0f;
  float SleeveGesturePullAlpha = 0.0f;
  float SleeveGestureReleaseWeight = 0.0f;
  float SleeveGestureReachArc = 0.0f;
  float SleeveGesturePinch = 0.0f;
  if (bSleevePullActive && SleevePullTime < 2.50f) {
    if (SleevePullTime < 0.65f) {
      SleeveGestureIKWeight = FMath::SmoothStep(0.00f, 0.65f, SleevePullTime);
    } else if (SleevePullTime < 1.75f) {
      SleeveGestureIKWeight = 1.0f;
    } else {
      SleeveGestureIKWeight =
          1.0f - FMath::SmoothStep(1.75f, 2.45f, SleevePullTime);
    }

    SleeveGesturePullAlpha = FMath::SmoothStep(0.62f, 1.55f, SleevePullTime);
    SleeveGestureReleaseWeight =
        FMath::SmoothStep(1.55f, 1.78f, SleevePullTime);
    SleeveGestureReachArc =
        FMath::Sin(FMath::Clamp(SleeveGestureIKWeight, 0.0f, 1.0f) * PI);

    if (SleevePullTime < 0.40f) {
      SleeveGesturePinch = -0.30f * FMath::Sin((SleevePullTime / 0.40f) * PI);
    } else if (SleevePullTime < 0.65f) {
      SleeveGesturePinch = FMath::SmoothStep(0.40f, 0.65f, SleevePullTime);
    } else if (SleevePullTime < 1.55f) {
      SleeveGesturePinch = 1.0f;
    } else if (SleevePullTime < 1.80f) {
      SleeveGesturePinch =
          1.0f - FMath::SmoothStep(1.55f, 1.80f, SleevePullTime);
    }
  }

  // Postura do tronco acoplada à emoção: recuo em alerta/defensivo (-2.2°) ou
  // leve atenção em dúvida (+0.8°), mais inclinação/rotação sutil ao puxar a
  // manga
  const float EmotionSpinePitch =
      (-2.2f * SmoothedDefensive) + (0.8f * SmoothedConfused);

  const float TotalSpinePitch =
      (BreathCurve * 0.85f * SighFactor) + PosturePitch + EmotionSpinePitch +
      TorsoPitchOffset - (4.5f * SleeveGestureIKWeight);
  const float TotalSpineYaw = 9.0f * SleeveGestureIKWeight;
  const float TotalSpineRoll = PostureRoll + (3.5f * SleeveGestureIKWeight);
  const float TotalBreathZ =
      ((BreathCurve + 1.0f) * 0.22f * SighFactor) + (SpeechShrug * 0.20f);

  if (Spine1 != INDEX_NONE && Spine2 != INDEX_NONE) {
    const FQuat SpineDelta = MakeComponentLookDelta(
        TotalSpinePitch * 0.5f, TotalSpineYaw * 0.5f, TotalSpineRoll * 0.5f);

    const FQuat Spine1ParentRot =
        CSPose.GetComponentSpaceTransform(Bones.GetParentBoneIndex(Spine1))
            .GetRotation();
    FTransform &Spine1Local = Output.Pose[Spine1];
    Spine1Local.SetRotation((Spine1ParentRot.Inverse() * SpineDelta *
                             Spine1ParentRot * Spine1Local.GetRotation())
                                .GetNormalized());

    const FQuat Spine2ParentRot =
        CSPose.GetComponentSpaceTransform(Bones.GetParentBoneIndex(Spine2))
            .GetRotation();
    FTransform &Spine2Local = Output.Pose[Spine2];
    Spine2Local.SetRotation((Spine2ParentRot.Inverse() * SpineDelta *
                             Spine2ParentRot * Spine2Local.GetRotation())
                                .GetNormalized());
    Spine2Local.AddToTranslation(Spine2ParentRot.Inverse().RotateVector(
        FVector(0.0f, 0.0f, TotalBreathZ)));
  }

  if (LeftShoulder != INDEX_NONE && RightShoulder != INDEX_NONE) {
    const float ShoulderLiftZ =
        ((BreathCurve + 1.0f) * 0.16f * SighFactor) + (SpeechShrug * 0.22f);
    const float ClaviclePitch =
        (BreathCurve * 0.60f * SighFactor) + (SpeechShrug * 0.75f);

    const FQuat LeftShoulderParentRot =
        CSPose
            .GetComponentSpaceTransform(Bones.GetParentBoneIndex(LeftShoulder))
            .GetRotation();
    FTransform &LeftShoulderLocal = Output.Pose[LeftShoulder];
    const FQuat ShoulderDeltaL = MakeComponentLookDelta(
        (ClaviclePitch * 0.6f) - (4.0f * SleeveGestureIKWeight),
        12.0f * SleeveGestureIKWeight, 0.0f);
    LeftShoulderLocal.SetRotation((LeftShoulderParentRot.Inverse() *
                                   ShoulderDeltaL * LeftShoulderParentRot *
                                   LeftShoulderLocal.GetRotation())
                                      .GetNormalized());
    LeftShoulderLocal.AddToTranslation(
        LeftShoulderParentRot.Inverse().RotateVector(
            FVector(0.0f, 1.8f * SleeveGestureIKWeight, ShoulderLiftZ)));

    const FQuat RightShoulderParentRot =
        CSPose
            .GetComponentSpaceTransform(Bones.GetParentBoneIndex(RightShoulder))
            .GetRotation();
    FTransform &RightShoulderLocal = Output.Pose[RightShoulder];
    const FQuat ShoulderDeltaR =
        MakeComponentLookDelta(ClaviclePitch * 0.6f, 0.0f, 0.0f);
    RightShoulderLocal.SetRotation((RightShoulderParentRot.Inverse() *
                                    ShoulderDeltaR * RightShoulderParentRot *
                                    RightShoulderLocal.GetRotation())
                                       .GetNormalized());
    RightShoulderLocal.AddToTranslation(
        RightShoulderParentRot.Inverse().RotateVector(
            FVector(0.0f, 0.0f, ShoulderLiftZ)));
  }

  // Ângulos diretos até o alvo em Component Space da malha do paciente (+Y =
  // Frente, -X = Direita / +X = Esquerda, +Z = Cima)
  const FVector Dir = (TargetCS - EyesCS).GetSafeNormal();
  const float DistXY = FMath::Sqrt(Dir.X * Dir.X + Dir.Y * Dir.Y);

  // Orientação atual da face do paciente na animação base (ex.: Sitted)
  // Em T-pose / referência, a face aponta para +Y (frente) e o topo da cabeça
  // para +Z
  const FVector CurrentNose = HeadCS.GetRotation()
                                  .RotateVector(FVector(0.0f, 1.0f, 0.0f))
                                  .GetSafeNormal();
  const float CurrentDistXY = FMath::Sqrt(CurrentNose.X * CurrentNose.X +
                                          CurrentNose.Y * CurrentNose.Y);
  const float CurrentHeadYaw =
      FMath::RadiansToDegrees(FMath::Atan2(-CurrentNose.X, CurrentNose.Y));
  const float CurrentHeadPitch =
      FMath::RadiansToDegrees(FMath::Atan2(CurrentNose.Z, CurrentDistXY));

  // Ângulos absolutos até o estudante no espaço do componente
  const float TargetYaw = FMath::RadiansToDegrees(FMath::Atan2(-Dir.X, Dir.Y));
  const float TargetPitch =
      FMath::RadiansToDegrees(FMath::Atan2(Dir.Z, DistXY));

  // Delta angular relativo necessário em relação à pose atual da animação
  // (compensa curvatura sentada)
  const float FullDeltaYaw =
      FMath::UnwindDegrees(TargetYaw - CurrentHeadYaw) + HeadYawOffset;
  const float FullDeltaPitch =
      (bInvertHeadPitch ? -1.0f : 1.0f) *
          FMath::UnwindDegrees(TargetPitch - CurrentHeadPitch) +
      HeadPitchOffset;

  const float TargetHeadYaw =
      FMath::Clamp(FullDeltaYaw, -MaxHeadYaw, MaxHeadYaw);
  const float TargetHeadPitch =
      FMath::Clamp(FullDeltaPitch, -MaxHeadPitchDown, MaxHeadPitch);

  const float WantedWeight =
      (Dir.Y > -0.2f && FMath::Abs(FullDeltaYaw) < 110.0f) ? Engagement : 0.0f;
  Weight = FMath::FInterpTo(Weight, WantedWeight, DeltaTime, 2.5f);

  // Cabeça segue suavemente em direção ao alvo
  const float WantedHeadYaw = TargetHeadYaw * Weight;
  const float WantedHeadPitch = TargetHeadPitch * Weight;
  HeadYaw = FMath::FInterpTo(HeadYaw, WantedHeadYaw, DeltaTime, HeadSpeed);
  HeadPitch =
      FMath::FInterpTo(HeadPitch, WantedHeadPitch, DeltaTime, HeadSpeed);

#if !(UE_BUILD_SHIPPING)
  static float LastLogTime = 0.0f;
  if (LifeTime - LastLogTime > 2.0f && Weight > 0.05f) {
    LastLogTime = LifeTime;
    UE_LOG(
        LogTemp, Warning,
        TEXT(
            "[PatientLookAt] TargetCS=(%.1f, %.1f, %.1f) EyesCS=(%.1f, %.1f, "
            "%.1f) Dir=(%.2f, %.2f, %.2f) CurNose=(%.2f, %.2f, %.2f) "
            "TgtYaw=%.1f CurYaw=%.1f DeltaYaw=%.1f TgtPitch=%.1f CurPitch=%.1f "
            "DeltaPitch=%.1f HeadPitch=%.1f EyePitch=%.1f W=%.2f"),
        TargetCS.X, TargetCS.Y, TargetCS.Z, EyesCS.X, EyesCS.Y, EyesCS.Z, Dir.X,
        Dir.Y, Dir.Z, CurrentNose.X, CurrentNose.Y, CurrentNose.Z, TargetYaw,
        CurrentHeadYaw, FullDeltaYaw, TargetPitch, CurrentHeadPitch,
        FullDeltaPitch, HeadPitch, EyePitch, Weight);
  }
#endif

  // Vida: balanço leve e natural, mantendo o foco centralizado no enfermeiro
  const float IdleYaw =
      0.4f * FMath::Sin(LifeTime * 0.37f) + 0.2f * FMath::Sin(LifeTime * 0.89f);
  const float IdlePitch = 0.4f * FMath::Sin(LifeTime * 0.53f);
  const float IdleRoll = 0.3f * FMath::Sin(LifeTime * 0.29f + 0.5f);

  // Gesticulação conversacional ativa e prosódica ao responder:
  // - Aceno natural de cabeça (nod afirmativo e ênfase silábica: 1.8° a 3.2°
  // orgânico e visível)
  const float SpeechNorm = FMath::Clamp(Speech / 0.28f, 0.0f, 1.0f);
  const float TalkPitch =
      (2.2f * SpeechNorm + 1.2f * FMath::Sin(LifeTime * 4.2f)) *
      (Speech > 0.03f ? 1.0f : 0.0f);
  // - Micro-giro de cabeça ao pontuar frases (~1.0°)
  const float TalkYaw =
      1.0f * FMath::Sin(LifeTime * 2.1f) * (Speech > 0.03f ? 1.0f : 0.0f);
  // - Inclinação lateral de pensamento / atenção conversacional (~0.8°)
  const float TalkRoll = 0.8f * FMath::Sin(LifeTime * 1.4f + 0.7f) *
                         (Speech > 0.03f ? 1.0f : 0.0f);

  const float TotalYaw = HeadYaw + IdleYaw + TalkYaw;
  const float TotalPitch = HeadPitch + IdlePitch + TalkPitch + EmotionHeadPitch;
  const float TotalRoll = IdleRoll + TalkRoll + EmotionHeadRoll;

  // Micro-tremor nistágmico fisiológico contínuo (~1.4 Hz, micromovimento
  // foveal essencial)
  const float EyeTremorX = 0.16f * FMath::Sin(LifeTime * 9.2f) +
                           0.08f * FMath::Sin(LifeTime * 24.0f);
  const float EyeTremorY = 0.12f * FMath::Cos(LifeTime * 11.7f);

  // Reflexo Vestíbulo-Ocular (VOR) e fixação foveal direta:
  // Os olhos cobrem o resíduo angular exato entre o alvo real no mundo e a
  // orientação resultante da cabeça
  const float ResidualYaw = (FullDeltaYaw - TotalYaw) * Weight;
  const float ResidualPitch = (FullDeltaPitch - TotalPitch) * Weight;

  const float WantedEyeYaw =
      FMath::Clamp(ResidualYaw + EyeYawOffset + (Saccade.X + EyeTremorX),
                   -MaxEyeYaw, MaxEyeYaw);
  const float WantedEyePitch =
      FMath::Clamp(ResidualPitch + EyePitchOffset + (Saccade.Y + EyeTremorY),
                   -MaxEyePitch, MaxEyePitch);
  EyeYaw = FMath::FInterpTo(EyeYaw, WantedEyeYaw, DeltaTime, 35.0f);
  EyePitch = FMath::FInterpTo(EyePitch, WantedEyePitch, DeltaTime, 35.0f);

  if (Neck1 != INDEX_NONE && Neck2 != INDEX_NONE) {
    // MetaHuman com neck_01 e neck_02: distribui a curvatura cervical anatômica
    // (20% neck_01, 20% neck_02, 60% head)
    const FQuat Neck1Delta = MakeComponentLookDelta(
        TotalPitch * 0.20f, TotalYaw * 0.20f, TotalRoll * 0.20f);
    const FQuat Neck2Delta = MakeComponentLookDelta(
        TotalPitch * 0.20f, TotalYaw * 0.20f, TotalRoll * 0.20f);
    const FQuat HeadDelta = MakeComponentLookDelta(
        TotalPitch * 0.60f, TotalYaw * 0.60f, TotalRoll * 0.60f);

    const FQuat Neck1ParentRot =
        CSPose.GetComponentSpaceTransform(Bones.GetParentBoneIndex(Neck1))
            .GetRotation();
    FTransform &Neck1Local = Output.Pose[Neck1];
    Neck1Local.SetRotation((Neck1ParentRot.Inverse() * Neck1Delta *
                            Neck1ParentRot * Neck1Local.GetRotation())
                               .GetNormalized());

    const FQuat Neck2ParentRot =
        CSPose.GetComponentSpaceTransform(Bones.GetParentBoneIndex(Neck2))
            .GetRotation();
    FTransform &Neck2Local = Output.Pose[Neck2];
    Neck2Local.SetRotation((Neck2ParentRot.Inverse() * Neck2Delta *
                            Neck2ParentRot * Neck2Local.GetRotation())
                               .GetNormalized());

    const FQuat HeadParentRot =
        CSPose.GetComponentSpaceTransform(Bones.GetParentBoneIndex(Head))
            .GetRotation();
    FTransform &HeadLocal = Output.Pose[Head];
    HeadLocal.SetRotation((HeadParentRot.Inverse() * HeadDelta * HeadParentRot *
                           HeadLocal.GetRotation())
                              .GetNormalized());
  } else if (PrimaryNeck != INDEX_NONE) {
    // Malha com único osso de pescoço (ex.: Remy / Mixamo): 35% pescoço e 65%
    // cabeça
    const FQuat NeckDelta = MakeComponentLookDelta(
        TotalPitch * 0.35f, TotalYaw * 0.35f, TotalRoll * 0.35f);
    const FQuat HeadDelta = MakeComponentLookDelta(
        TotalPitch * 0.65f, TotalYaw * 0.65f, TotalRoll * 0.65f);

    FTransform &NeckLocal = Output.Pose[PrimaryNeck];
    NeckLocal.SetRotation((NeckParentRot.Inverse() * NeckDelta * NeckParentRot *
                           NeckLocal.GetRotation())
                              .GetNormalized());

    const FQuat HeadParentRot =
        CSPose.GetComponentSpaceTransform(Bones.GetParentBoneIndex(Head))
            .GetRotation();
    FTransform &HeadLocal = Output.Pose[Head];
    HeadLocal.SetRotation((HeadParentRot.Inverse() * HeadDelta * HeadParentRot *
                           HeadLocal.GetRotation())
                              .GetNormalized());
  }

  if (bHasEyes) {
    const FQuat CombinedDelta =
        MakeComponentLookDelta(TotalPitch, TotalYaw, TotalRoll);
    const FQuat NewHeadRot = CombinedDelta * HeadCS.GetRotation();
    const FQuat EyeDelta = MakeComponentLookDelta(EyePitch, EyeYaw, 0.0f);
    for (const FCompactPoseBoneIndex Eye : {LeftEye, RightEye}) {
      FTransform &EyeLocal = Output.Pose[Eye];
      EyeLocal.SetRotation((NewHeadRot.Inverse() * EyeDelta * NewHeadRot *
                            EyeLocal.GetRotation())
                               .GetNormalized());
    }
  }

  // Offsets manuais do braço direito: são aplicados no repouso e suavemente
  // atenuados a zero conforme ArmCollectionAlpha sobe para 1.0, permitindo que
  // o asset Sitted_Collecting_Closed guie a anatomia perfeita da coleta sem
  // distorções nem gimbal lock.
  const float ProceduralArmWeight =
      FMath::Clamp(1.0f - ArmCollectionAlpha, 0.0f, 1.0f);

  const FCompactPoseBoneIndex RightClavicle =
      FindBone({TEXT("RightShoulder"), TEXT("clavicle_r")});
  if (RightClavicle != INDEX_NONE && !RightClavicleOffset.IsZero() &&
      ProceduralArmWeight > 0.001f) {
    FTransform &ClavLocal = Output.Pose[RightClavicle];
    const FQuat OffsetQuat = FQuat::Slerp(
        FQuat::Identity, RightClavicleOffset.Quaternion(), ProceduralArmWeight);
    ClavLocal.SetRotation(
        (ClavLocal.GetRotation() * OffsetQuat).GetNormalized());
  }

  const FCompactPoseBoneIndex RightUpperArm =
      FindBone({TEXT("RightArm"), TEXT("upperarm_r")});
  const FCompactPoseBoneIndex RightLowerArm =
      FindBone({TEXT("RightForeArm"), TEXT("lowerarm_r")});
  const FCompactPoseBoneIndex RightHandBone =
      FindBone({TEXT("RightHand"), TEXT("hand_r")});

  if (RightUpperArm != INDEX_NONE && !RightArmOffset.IsZero() &&
      ProceduralArmWeight > 0.001f) {
    FTransform &ArmLocal = Output.Pose[RightUpperArm];
    const FQuat OffsetQuat = FQuat::Slerp(
        FQuat::Identity, RightArmOffset.Quaternion(), ProceduralArmWeight);
    ArmLocal.SetRotation((ArmLocal.GetRotation() * OffsetQuat).GetNormalized());
  }
  if (RightLowerArm != INDEX_NONE && !RightForeArmOffset.IsZero() &&
      ProceduralArmWeight > 0.001f) {
    FTransform &ForeArmLocal = Output.Pose[RightLowerArm];
    const FQuat OffsetQuat = FQuat::Slerp(
        FQuat::Identity, RightForeArmOffset.Quaternion(), ProceduralArmWeight);
    ForeArmLocal.SetRotation(
        (ForeArmLocal.GetRotation() * OffsetQuat).GetNormalized());
  }
  if (RightHandBone != INDEX_NONE && !RightHandOffset.IsZero() &&
      ProceduralArmWeight > 0.001f) {
    FTransform &HandLocal = Output.Pose[RightHandBone];
    const FQuat OffsetQuat = FQuat::Slerp(
        FQuat::Identity, RightHandOffset.Quaternion(), ProceduralArmWeight);
    HandLocal.SetRotation(
        (HandLocal.GetRotation() * OffsetQuat).GetNormalized());
  }

  // Ajuste procedural de postura do braço esquerdo para fechar cotovelo e
  // alinhar com a perna/cadeira
  const FCompactPoseBoneIndex LeftUpperArm =
      FindBone({TEXT("LeftArm"), TEXT("upperarm_l")});
  const FCompactPoseBoneIndex LeftLowerArm =
      FindBone({TEXT("LeftForeArm"), TEXT("lowerarm_l")});
  const FCompactPoseBoneIndex LeftHandBone =
      FindBone({TEXT("LeftHand"), TEXT("hand_l")});

  if (LeftUpperArm != INDEX_NONE && !LeftArmOffset.IsZero()) {
    FTransform &ArmLocal = Output.Pose[LeftUpperArm];
    const FQuat OffsetQuat = LeftArmOffset.Quaternion();
    ArmLocal.SetRotation((ArmLocal.GetRotation() * OffsetQuat).GetNormalized());
  }
  if (LeftLowerArm != INDEX_NONE && !LeftForeArmOffset.IsZero()) {
    FTransform &ForeArmLocal = Output.Pose[LeftLowerArm];
    const FQuat OffsetQuat = LeftForeArmOffset.Quaternion();
    ForeArmLocal.SetRotation(
        (ForeArmLocal.GetRotation() * OffsetQuat).GetNormalized());
  }
  if (LeftHandBone != INDEX_NONE && !LeftHandOffset.IsZero()) {
    FTransform &HandLocal = Output.Pose[LeftHandBone];
    const FQuat OffsetQuat = LeftHandOffset.Quaternion();
    HandLocal.SetRotation(
        (HandLocal.GetRotation() * OffsetQuat).GetNormalized());
  }

  // Two-Bone IK procedural do braço esquerdo puxando a manga do braço direito
  // (Etapa 9)
  if (SleeveGestureIKWeight > 0.001f && LeftUpperArm != INDEX_NONE &&
      LeftLowerArm != INDEX_NONE && LeftHandBone != INDEX_NONE &&
      RightUpperArm != INDEX_NONE && RightLowerArm != INDEX_NONE &&
      RightHandBone != INDEX_NONE) {
    FCSPose<FCompactPose> GestureCSPose;
    GestureCSPose.InitPose(Output.Pose);

    const FVector RightUpperPos =
        GestureCSPose.GetComponentSpaceTransform(RightUpperArm).GetLocation();
    const FVector RightLowerPos =
        GestureCSPose.GetComponentSpaceTransform(RightLowerArm).GetLocation();
    const FVector RightHandPos =
        GestureCSPose.GetComponentSpaceTransform(RightHandBone).GetLocation();

    // Ponto de pega desliza da barra da manga (perto do punho) até acima do
    // cotovelo
    FVector SleeveSlidePoint;
    if (SleeveGesturePullAlpha < 0.50f) {
      const FVector WristGrabPoint =
          FMath::Lerp(RightLowerPos, RightHandPos, 0.78f);
      SleeveSlidePoint = FMath::Lerp(WristGrabPoint, RightLowerPos,
                                     SleeveGesturePullAlpha / 0.50f);
    } else {
      const FVector BicepsStopPoint =
          FMath::Lerp(RightLowerPos, RightUpperPos, 0.52f);
      SleeveSlidePoint = FMath::Lerp(RightLowerPos, BicepsStopPoint,
                                     (SleeveGesturePullAlpha - 0.50f) / 0.50f);
    }

    FTransform UpperL_CS =
        GestureCSPose.GetComponentSpaceTransform(LeftUpperArm);
    FTransform LowerL_CS =
        GestureCSPose.GetComponentSpaceTransform(LeftLowerArm);
    FTransform HandL_CS =
        GestureCSPose.GetComponentSpaceTransform(LeftHandBone);

    const FQuat OrigUpperL_LocalRot = Output.Pose[LeftUpperArm].GetRotation();
    const FQuat OrigLowerL_LocalRot = Output.Pose[LeftLowerArm].GetRotation();
    const FQuat OrigHandL_LocalRot = Output.Pose[LeftHandBone].GetRotation();
    const FQuat OrigHandRelLower =
        LowerL_CS.GetRotation().Inverse() * HandL_CS.GetRotation();

    // Vetor real dos dedos da mão esquerda no espaço de hand_l (medido via
    // middle_01_l), usado para posicionar a palma/dedos exatamente sobre a
    // barra da manga em vez de o punho ultrapassar para o lado direito.
    FVector LocalFingerAxis(1.0f, 0.0f, 0.0f);
    const FCompactPoseBoneIndex Mid1LIdx = FindBone({TEXT("middle_01_l")});
    if (Mid1LIdx != INDEX_NONE) {
      const FVector MidDir =
          Output.Pose[Mid1LIdx].GetTranslation().GetSafeNormal();
      if (!MidDir.IsNearlyZero()) {
        LocalFingerAxis = MidDir;
      }
    }
    const FVector FingerDirCS =
        HandL_CS.GetRotation().RotateVector(LocalFingerAxis).GetSafeNormal();

    // Recua o punho ao longo do eixo dos dedos (~7.5 cm) para que os dedos
    // fechados agarrem exatamente em cima de SleeveSlidePoint.
    const FVector EffectorPos =
        SleeveSlidePoint - (FingerDirCS * 7.5f) + FVector(0.0f, 2.5f, 3.5f) +
        (FVector(1.5f, 2.5f, 4.5f) * SleeveGestureReleaseWeight) +
        (FVector(2.0f, 5.5f, 5.5f) * SleeveGestureReachArc);

    const FVector ElbowPoleTarget =
        UpperL_CS.GetLocation() + FVector(24.0f, 12.0f, -26.0f);

    AnimationCore::SolveTwoBoneIK(UpperL_CS, LowerL_CS, HandL_CS,
                                  ElbowPoleTarget, EffectorPos, false, 1.0f,
                                  1.05f);

    // Mantém o punho esquerdo acompanhando o antebraço com leve inclinação de
    // pegada sobre a manga
    const FQuat GrabHandTilt = MakeComponentLookDelta(-10.0f, 0.0f, -18.0f);
    HandL_CS.SetRotation(
        (GrabHandTilt * LowerL_CS.GetRotation() * OrigHandRelLower)
            .GetNormalized());

    const FCompactPoseBoneIndex UpperLParentIdx =
        Bones.GetParentBoneIndex(LeftUpperArm);
    const FQuat UpperLParentRot =
        (UpperLParentIdx != INDEX_NONE)
            ? GestureCSPose.GetComponentSpaceTransform(UpperLParentIdx)
                  .GetRotation()
            : FQuat::Identity;

    FQuat IKUpperL_LocalRot =
        (UpperLParentRot.Inverse() * UpperL_CS.GetRotation()).GetNormalized();
    FQuat IKLowerL_LocalRot =
        (UpperL_CS.GetRotation().Inverse() * LowerL_CS.GetRotation())
            .GetNormalized();
    FQuat IKHandL_LocalRot =
        (LowerL_CS.GetRotation().Inverse() * HandL_CS.GetRotation())
            .GetNormalized();

    if ((OrigUpperL_LocalRot | IKUpperL_LocalRot) < 0.0f) {
      IKUpperL_LocalRot = -IKUpperL_LocalRot;
    }
    if ((OrigLowerL_LocalRot | IKLowerL_LocalRot) < 0.0f) {
      IKLowerL_LocalRot = -IKLowerL_LocalRot;
    }
    if ((OrigHandL_LocalRot | IKHandL_LocalRot) < 0.0f) {
      IKHandL_LocalRot = -IKHandL_LocalRot;
    }

    Output.Pose[LeftUpperArm].SetRotation(FQuat::Slerp(OrigUpperL_LocalRot,
                                                       IKUpperL_LocalRot,
                                                       SleeveGestureIKWeight)
                                              .GetNormalized());
    Output.Pose[LeftLowerArm].SetRotation(FQuat::Slerp(OrigLowerL_LocalRot,
                                                       IKLowerL_LocalRot,
                                                       SleeveGestureIKWeight)
                                              .GetNormalized());
    Output.Pose[LeftHandBone].SetRotation(FQuat::Slerp(OrigHandL_LocalRot,
                                                       IKHandL_LocalRot,
                                                       SleeveGestureIKWeight)
                                              .GetNormalized());
  }

  // =========================================================================
  // 4. LINGUAGEM CORPORAL E MICRO-GESTOS DE MÃOS E DEDOS
  // =========================================================================
  const FCompactPoseBoneIndex HandL =
      FindBone({TEXT("hand_l"), TEXT("Hand_L")});
  const FCompactPoseBoneIndex HandR =
      FindBone({TEXT("hand_r"), TEXT("Hand_R")});

  const FCompactPoseBoneIndex Thumb1L = FindBone({TEXT("thumb_01_l")});
  const FCompactPoseBoneIndex Thumb2L = FindBone({TEXT("thumb_02_l")});
  const FCompactPoseBoneIndex Index1L = FindBone({TEXT("index_01_l")});
  const FCompactPoseBoneIndex Index2L = FindBone({TEXT("index_02_l")});
  const FCompactPoseBoneIndex Index3L = FindBone({TEXT("index_03_l")});
  const FCompactPoseBoneIndex Middle1L = FindBone({TEXT("middle_01_l")});
  const FCompactPoseBoneIndex Middle2L = FindBone({TEXT("middle_02_l")});
  const FCompactPoseBoneIndex Middle3L = FindBone({TEXT("middle_03_l")});
  const FCompactPoseBoneIndex Ring1L = FindBone({TEXT("ring_01_l")});
  const FCompactPoseBoneIndex Ring2L = FindBone({TEXT("ring_02_l")});
  const FCompactPoseBoneIndex Ring3L = FindBone({TEXT("ring_03_l")});
  const FCompactPoseBoneIndex Pinky1L = FindBone({TEXT("pinky_01_l")});
  const FCompactPoseBoneIndex Pinky2L = FindBone({TEXT("pinky_02_l")});
  const FCompactPoseBoneIndex Pinky3L = FindBone({TEXT("pinky_03_l")});

  const FCompactPoseBoneIndex Index1R = FindBone({TEXT("index_01_r")});
  const FCompactPoseBoneIndex Index2R = FindBone({TEXT("index_02_r")});
  const FCompactPoseBoneIndex Middle1R = FindBone({TEXT("middle_01_r")});
  const FCompactPoseBoneIndex Middle2R = FindBone({TEXT("middle_02_r")});
  const FCompactPoseBoneIndex Ring1R = FindBone({TEXT("ring_01_r")});
  const FCompactPoseBoneIndex Ring2R = FindBone({TEXT("ring_02_r")});
  const FCompactPoseBoneIndex Pinky1R = FindBone({TEXT("pinky_01_r")});
  const FCompactPoseBoneIndex Pinky2R = FindBone({TEXT("pinky_02_r")});
  const FCompactPoseBoneIndex Thumb1R = FindBone({TEXT("thumb_01_r")});
  const FCompactPoseBoneIndex Thumb2R = FindBone({TEXT("thumb_02_r")});

  // Extração do eixo anatômico de flexão dos nós dos dedos da pose base
  // (Index2L / Index2R são juntas em dobradiça puras)
  FVector CurlAxisL = FVector(0.0f, 0.0f, 1.0f);
  if (Index2L != INDEX_NONE) {
    const FQuat Quat2L = Output.Pose[Index2L].GetRotation();
    if (Quat2L.GetAngle() > 0.04f) {
      CurlAxisL = Quat2L.GetRotationAxis();
    }
  }

  FVector CurlAxisR = FVector(0.0f, 0.0f, -1.0f);
  if (Index2R != INDEX_NONE) {
    const FQuat Quat2R = Output.Pose[Index2R].GetRotation();
    if (Quat2R.GetAngle() > 0.04f) {
      CurlAxisR = Quat2R.GetRotationAxis();
    }
  }

  auto RotateBoneLocal = [&](FCompactPoseBoneIndex BoneIdx,
                             const FVector &InAxis, float InDegrees) {
    if (BoneIdx != INDEX_NONE && FMath::Abs(InDegrees) > 0.01f) {
      FTransform &LocalTransform = Output.Pose[BoneIdx];
      const FQuat DeltaQ(InAxis, FMath::DegreesToRadians(InDegrees));
      LocalTransform.SetRotation(
          (LocalTransform.GetRotation() * DeltaQ).GetNormalized());
    }
  };

  auto CurlFingerL = [&](FCompactPoseBoneIndex B1, FCompactPoseBoneIndex B2,
                         FCompactPoseBoneIndex B3, float InDegrees) {
    RotateBoneLocal(B1, CurlAxisL, InDegrees * 0.50f);
    RotateBoneLocal(B2, CurlAxisL, InDegrees * 0.35f);
    RotateBoneLocal(B3, CurlAxisL, InDegrees * 0.15f);
  };

  auto CurlFingerR = [&](FCompactPoseBoneIndex B1, FCompactPoseBoneIndex B2,
                         float InDegrees) {
    RotateBoneLocal(B1, CurlAxisR, InDegrees * 0.60f);
    RotateBoneLocal(B2, CurlAxisR, InDegrees * 0.40f);
  };

  // 1. Respiração nas mãos (inalação relaxa sutilmente os dedos sobre a coxa;
  // expiração pousa)
  const float BreathHandRelief = -0.70f * BreathCurve;

  // 2. Micro-idling contínuo assíncrono (elimina rigidez estática nas mãos)
  const float IdleIndex =
      0.9f * FMath::Sin(LifeTime * 0.68f) * FMath::Cos(LifeTime * 0.37f);
  const float IdleMiddle = 0.8f * FMath::Sin(LifeTime * 0.54f + 0.8f);
  const float IdleRing = 0.7f * FMath::Sin(LifeTime * 0.48f + 1.6f);
  const float IdlePinky = 0.6f * FMath::Sin(LifeTime * 0.42f + 2.3f);
  const float IdleThumb = 0.8f * FMath::Sin(LifeTime * 0.61f + 1.1f);

  // 3. Tensão e Tamborilar de Ansiedade / Medo de Agulha (Mão esquerda sobre a
  // coxa)
  const float AnxiousGrip = 5.0f * SmoothedAnxious;
  const float TapPhase = LifeTime * 19.0f;
  const float PinkyTap =
      FMath::Max(0.0f, FMath::Sin(TapPhase)) * 3.8f * SmoothedAnxious;
  const float RingTap =
      FMath::Max(0.0f, FMath::Sin(TapPhase - 0.75f)) * 4.0f * SmoothedAnxious;
  const float MiddleTap =
      FMath::Max(0.0f, FMath::Sin(TapPhase - 1.50f)) * 4.2f * SmoothedAnxious;
  const float IndexTap =
      FMath::Max(0.0f, FMath::Sin(TapPhase - 2.25f)) * 3.8f * SmoothedAnxious;

  // 4. Toque Reflexivo de Dúvida / Pensamento (Dedo indicador/polegar tateia a
  // calça)
  const float ThinkCycle = FMath::Sin(LifeTime * 7.5f);
  const float ThinkTap =
      (ThinkCycle > 0.25f ? ThinkCycle * 3.2f : 0.0f) * SmoothedThinking;
  const float ThinkThumb =
      (FMath::Sin(LifeTime * 5.0f) > 0.3f ? 2.5f : 0.0f) * SmoothedThinking;

  // 5. Abertura de dedos e elevação do punho (Dúvida "Ué..." e Sobressalto
  // "Opa, calma aí!")
  const float OpenHand = -4.0f * SmoothedConfused - 7.5f * SmoothedDefensive;
  const float WristLift = 2.8f * SmoothedConfused + 5.5f * SmoothedDefensive;

  // 6. Gesticulação leve acompanhando a fala e Alívio
  const float SpeechHandMod = 1.2f * SpeechNorm * FMath::Sin(LifeTime * 3.5f);
  const float ReliefRelief = -1.5f * SmoothedRelieved;
  const float GrabFingerCurlL = 26.0f * SleeveGesturePinch;
  const float GrabThumbCurlL = 16.0f * SleeveGesturePinch;

  // Combinação dos ângulos de curvatura para a mão esquerda
  const float TotalIndexL = BreathHandRelief + IdleIndex + AnxiousGrip +
                            IndexTap + ThinkTap + OpenHand + SpeechHandMod +
                            ReliefRelief + GrabFingerCurlL;
  const float TotalMiddleL = BreathHandRelief + IdleMiddle + AnxiousGrip +
                             MiddleTap + OpenHand + (SpeechHandMod * 0.8f) +
                             ReliefRelief + GrabFingerCurlL;
  const float TotalRingL = BreathHandRelief + IdleRing + AnxiousGrip + RingTap +
                           OpenHand + (SpeechHandMod * 0.6f) + ReliefRelief +
                           (GrabFingerCurlL * 0.9f);
  const float TotalPinkyL = BreathHandRelief + IdlePinky + AnxiousGrip +
                            PinkyTap + OpenHand + (SpeechHandMod * 0.4f) +
                            ReliefRelief + (GrabFingerCurlL * 0.85f);
  const float TotalThumbL = (BreathHandRelief * 0.6f) + IdleThumb +
                            (AnxiousGrip * 0.6f) + ThinkThumb +
                            (OpenHand * 0.5f) + GrabThumbCurlL;

  CurlFingerL(Index1L, Index2L, Index3L, TotalIndexL);
  CurlFingerL(Middle1L, Middle2L, Middle3L, TotalMiddleL);
  CurlFingerL(Ring1L, Ring2L, Ring3L, TotalRingL);
  CurlFingerL(Pinky1L, Pinky2L, Pinky3L, TotalPinkyL);
  RotateBoneLocal(Thumb1L, CurlAxisL, TotalThumbL * 0.5f);
  RotateBoneLocal(Thumb2L, CurlAxisL, TotalThumbL * 0.5f);

  // Punho esquerdo: elevação em dúvida/defensivo ou leve apoio em ansiedade
  const float WristAngleL =
      -WristLift + (AnxiousGrip * 0.25f) + (SpeechHandMod * 0.5f);
  RotateBoneLocal(HandL, CurlAxisL, WristAngleL);

  // Mão direita (apoiada na braçadeira de coleta):
  // Sutil respiração e leve contração isométrica ao antecipar
  // punção/ansiedade/dor
  const float RightHandTension = (BreathHandRelief * 0.5f) +
                                 (3.0f * SmoothedAnxious) + (6.0f * ForcedPain);
  CurlFingerR(Index1R, Index2R, RightHandTension);
  CurlFingerR(Middle1R, Middle2R, RightHandTension * 0.95f);
  CurlFingerR(Ring1R, Ring2R, RightHandTension * 0.85f);
  CurlFingerR(Pinky1R, Pinky2R, RightHandTension * 0.70f);
  RotateBoneLocal(Thumb1R, CurlAxisR, RightHandTension * 0.5f);
}
