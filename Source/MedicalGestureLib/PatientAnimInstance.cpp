// Fill out your copyright notice in the Description page of Project Settings.

#include "PatientAnimInstance.h"

#include "Animation/AnimSequenceBase.h"
#include "Animation/AnimationPoseData.h"
#include "BonePose.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"

namespace
{
	const FName Spine1Bone = TEXT("Spine1");
	const FName Spine2Bone = TEXT("Spine2");
	const FName NeckBone = TEXT("Neck");
	const FName HeadBone = TEXT("Head");
	const FName LeftEyeBone = TEXT("LeftEye");
	const FName RightEyeBone = TEXT("RightEye");
	const FName LeftShoulderBone = TEXT("LeftShoulder");
	const FName RightShoulderBone = TEXT("RightShoulder");
}

void FPatientAnimInstanceProxy::PreUpdate(UAnimInstance* InAnimInstance, float DeltaSeconds)
{
	FAnimInstanceProxy::PreUpdate(InAnimInstance, DeltaSeconds);

	UPatientAnimInstance* Instance = CastChecked<UPatientAnimInstance>(InAnimInstance);
	BasePose = Instance->BasePose;
	ArmOverlayPose = Instance->ArmOverlayPose;
	Engagement = Instance->Engagement;
	Speech = Instance->Speech;
	MaxHeadYaw = Instance->MaxHeadYaw;
	MaxHeadPitch = Instance->MaxHeadPitch;
	MaxEyeYaw = Instance->MaxEyeYaw;
	MaxEyePitch = Instance->MaxEyePitch;
	HeadSpeed = Instance->HeadSpeed;
	RightArmOffset = Instance->RightArmOffset;
	RightForeArmOffset = Instance->RightForeArmOffset;

	// Transfere as curvas faciais para a avaliação do pose
	BlinkWeight = Instance->BlinkWeight;
	JawOpen = Instance->JawOpen;
	MouthPucker = Instance->MouthPucker;
	MouthWide = Instance->MouthWide;
	Smile = Instance->Smile;
	Frown = Instance->Frown;
	BrowInnerUp = Instance->BrowInnerUp;
	BrowOuterUp = Instance->BrowOuterUp;
	BrowDown = Instance->BrowDown;
	Squint = Instance->Squint;
	CheekRaise = Instance->CheekRaise;
	NoseWrinkle = Instance->NoseWrinkle;
	ChinRaise = Instance->ChinRaise;
	bIsFaceInstance = Instance->bIsFaceInstance;

	// Quando executando na malha Face (MetaHuman), copia a pose e mapa de ossos da malha do corpo (Body)
	SourceMesh = Instance->SourceMesh;
	if (bIsFaceInstance && SourceMesh.IsValid())
	{
		const USkeletalMeshComponent* SrcMesh = SourceMesh.Get();
		const USkeletalMeshComponent* TargetComp = Instance->GetSkelMeshComponent();
		if (SrcMesh && TargetComp)
		{
			SourceMeshTransformArray = SrcMesh->GetComponentSpaceTransforms();
			const USkeletalMesh* SourceSkelMesh = SrcMesh->GetSkeletalMeshAsset();
			const USkeletalMesh* TargetSkelMesh = TargetComp->GetSkeletalMeshAsset();
			if (SourceSkelMesh && TargetSkelMesh && (!bBoneMapInitialized || SourceSkelMesh != CurrentlyUsedSourceMesh || TargetSkelMesh != CurrentlyUsedTargetMesh))
			{
				CurrentlyUsedSourceMesh = SourceSkelMesh;
				CurrentlyUsedTargetMesh = TargetSkelMesh;
				BoneMapToSource.Reset();
				const FReferenceSkeleton& TargetRef = TargetSkelMesh->GetRefSkeleton();
				const FReferenceSkeleton& SrcRef = SourceSkelMesh->GetRefSkeleton();
				for (int32 BoneId = 0; BoneId < TargetRef.GetNum(); ++BoneId)
				{
					const FName BoneName = TargetRef.GetBoneName(BoneId);
					const int32 SourceIdx = SrcRef.FindBoneIndex(BoneName);
					if (SourceIdx != INDEX_NONE)
					{
						BoneMapToSource.Add(BoneId, SourceIdx);
					}
				}
				bBoneMapInitialized = true;
			}
		}
	}

	if (const USkeletalMeshComponent* Mesh = Instance->GetSkelMeshComponent())
	{
		TargetCS = Mesh->GetComponentTransform().InverseTransformPosition(Instance->LookTargetWorld);
	}

	// Transmite a rotação ocular computada para ser consumida pelos morph targets no LookAtComponent
	Instance->EyeYaw = EyeYaw;
	Instance->EyePitch = EyePitch;
}

void FPatientAnimInstanceProxy::Update(float DeltaSeconds)
{
	FAnimInstanceProxy::Update(DeltaSeconds);

	DeltaTime = DeltaSeconds;
	LifeTime += DeltaSeconds;
	if (BasePose)
	{
		const float Length = BasePose->GetPlayLength();
		PoseTime = Length > 0.0f ? FMath::Fmod(PoseTime + DeltaSeconds, Length) : 0.0f;
	}

	// Movimentos sacádicos sociais e desvio reflexivo cognitivo (Cognitive Gaze Aversion):
	// - Quando falando: desvia o olhar ~35% das vezes enquanto formula pensamento clínico ou relata sintomas
	// - Quando escutando: alterna fovealmente entre olho esquerdo, olho direito e leitura labial do estudante
	if (LifeTime >= NextSaccade)
	{
		static int32 SaccadeTargetIndex = 0;
		SaccadeTargetIndex = (SaccadeTargetIndex + 1) % 5;

		const bool bIsSpeaking = Speech > 0.04f;

		if (bIsSpeaking && SaccadeTargetIndex == 4)
		{
			// Desvio cognitivo ao formular pensamento durante a fala (olhar reflexivo lateral)
			const float AversionSign = (Random.FRand() < 0.5f) ? -1.0f : 1.0f;
			Saccade = FVector2D(AversionSign * Random.FRandRange(7.5f, 11.5f), Random.FRandRange(-3.5f, 2.0f));
			NextSaccade = LifeTime + Random.FRandRange(0.8f, 1.4f);
		}
		else
		{
			switch (SaccadeTargetIndex)
			{
			case 0:
				// Foco foveal no olho esquerdo do estudante
				Saccade = FVector2D(-4.5f + Random.FRandRange(-0.8f, 0.8f), 0.8f + Random.FRandRange(-0.4f, 0.4f));
				NextSaccade = LifeTime + Random.FRandRange(1.6f, 2.6f);
				break;
			case 1:
				// Foco foveal no olho direito do estudante
				Saccade = FVector2D(4.5f + Random.FRandRange(-0.8f, 0.8f), 0.8f + Random.FRandRange(-0.4f, 0.4f));
				NextSaccade = LifeTime + Random.FRandRange(1.6f, 2.6f);
				break;
			case 2:
				// Leitura orofacial na boca do estudante (escuta atenta e comunicação empática)
				Saccade = FVector2D(Random.FRandRange(-1.2f, 1.2f), -4.2f + Random.FRandRange(-0.6f, 0.6f));
				NextSaccade = LifeTime + Random.FRandRange(1.2f, 2.0f);
				break;
			case 3:
			default:
				// Micro-ajuste reflexivo rápido
				Saccade = FVector2D(Random.FRandRange(-3.2f, 3.2f), Random.FRandRange(-1.0f, 1.5f));
				NextSaccade = LifeTime + Random.FRandRange(0.9f, 1.6f);
				break;
			}
		}
	}
}

bool FPatientAnimInstanceProxy::Evaluate(FPoseContext& Output)
{
	if (bIsFaceInstance)
	{
		// Na malha Face do MetaHuman: inicializa em RefPose e copia as transformações relativas
		// dos ossos do corpo (root -> pelvis -> spine_01..05 -> neck_01..02 -> head).
		// Os 843 ossos da face (FACIAL_...) não existem no corpo e permanecem em sua pose local de referência,
		// sendo deformados pelo RigLogic a partir das curvas faciais abaixo!
		Output.ResetToRefPose();
		if (SourceMeshTransformArray.Num() > 0 && SourceMesh.IsValid())
		{
			const FBoneContainer& PoseBones = Output.Pose.GetBoneContainer();
			const USkeletalMesh* SrcMeshAsset = CurrentlyUsedSourceMesh.Get();
			if (SrcMeshAsset)
			{
				const FReferenceSkeleton& SrcRef = SrcMeshAsset->GetRefSkeleton();
				for (FCompactPoseBoneIndex PoseBoneIndex : Output.Pose.ForEachBoneIndex())
				{
					const FMeshPoseBoneIndex MeshBoneIndex = PoseBones.MakeMeshPoseIndex(PoseBoneIndex);
					const int32* Value = BoneMapToSource.Find(MeshBoneIndex.GetInt());
					if (Value && SourceMeshTransformArray.IsValidIndex(*Value))
					{
						const int32 SourceBoneIndex = *Value;
						const int32 ParentIndex = SrcRef.GetParentIndex(SourceBoneIndex);
						const FCompactPoseBoneIndex MyParentIndex = PoseBones.GetParentBoneIndex(PoseBoneIndex);
						if (SourceMeshTransformArray.IsValidIndex(ParentIndex) && MyParentIndex != INDEX_NONE)
						{
							const FTransform& ParentTransform = SourceMeshTransformArray[ParentIndex];
							const FTransform& ChildTransform = SourceMeshTransformArray[SourceBoneIndex];
							Output.Pose[PoseBoneIndex] = ChildTransform.GetRelativeTransform(ParentTransform);
						}
						else
						{
							Output.Pose[PoseBoneIndex] = SourceMeshTransformArray[SourceBoneIndex];
						}
					}
				}
			}
		}
	}
	else if (!BasePose)
	{
		Output.ResetToRefPose();
	}
	else
	{
		FAnimationPoseData PoseData(Output);
		BasePose->GetAnimationPose(PoseData, FAnimExtractContext(static_cast<double>(PoseTime), false, FDeltaTimeRecord(), true));

		// Se houver ArmOverlayPose (ex.: Sitted_Ajustado), sobrepõe a pose do braço direito mantendo o resto do corpo (pernas) no loop animado do BasePose
		if (ArmOverlayPose)
		{
			FPoseContext ArmContext(Output);
			FAnimationPoseData ArmPoseData(ArmContext);
			ArmOverlayPose->GetAnimationPose(ArmPoseData, FAnimExtractContext(0.0, false, FDeltaTimeRecord(), true));

			const FBoneContainer& Bones = Output.Pose.GetBoneContainer();
			for (FName BoneName : {
				TEXT("clavicle_r"), TEXT("upperarm_r"), TEXT("lowerarm_r"), TEXT("hand_r"),
				TEXT("index_01_r"), TEXT("index_02_r"), TEXT("index_03_r"),
				TEXT("middle_01_r"), TEXT("middle_02_r"), TEXT("middle_03_r"),
				TEXT("ring_01_r"), TEXT("ring_02_r"), TEXT("ring_03_r"),
				TEXT("pinky_01_r"), TEXT("pinky_02_r"), TEXT("pinky_03_r"),
				TEXT("thumb_01_r"), TEXT("thumb_02_r"), TEXT("thumb_03_r"),
				TEXT("upperarm_twist_01_r"), TEXT("upperarm_twist_02_r"),
				TEXT("lowerarm_twist_01_r"), TEXT("lowerarm_twist_02_r"),
				TEXT("upperarm_bck_r"), TEXT("upperarm_fwd_r"), TEXT("upperarm_in_r"), TEXT("upperarm_out_r"),
				TEXT("lowerarm_bck_r"), TEXT("lowerarm_fwd_r"), TEXT("lowerarm_in_r"), TEXT("lowerarm_out_r")
			})
			{
				const int32 BoneIdx = Bones.GetPoseBoneIndexForBoneName(BoneName);
				if (BoneIdx != INDEX_NONE)
				{
					const FCompactPoseBoneIndex CompactIdx = Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(BoneIdx));
					if (CompactIdx != INDEX_NONE)
					{
						Output.Pose[CompactIdx] = ArmContext.Pose[CompactIdx];
					}
				}
			}
		}
	}

	// Injeta curvas faciais diretamente no FPoseContext nativo (Output.Curve)
	// RigLogic (AnimNode_RigLogic) lê diretamente de InputContext.Curve para acionar os 843 ossos da face!
	Output.Curve.Set(TEXT("CTRL_L_eye_blink"), BlinkWeight);
	Output.Curve.Set(TEXT("CTRL_R_eye_blink"), BlinkWeight);
	Output.Curve.Set(TEXT("CTRL_C_jaw"), JawOpen);
	Output.Curve.Set(TEXT("CTRL_C_jaw_openExtreme"), JawOpen);
	Output.Curve.Set(TEXT("CTRL_L_mouth_cornerPull"), Smile);
	Output.Curve.Set(TEXT("CTRL_R_mouth_cornerPull"), Smile);
	Output.Curve.Set(TEXT("CTRL_L_mouth_cornerDepress"), Frown);
	Output.Curve.Set(TEXT("CTRL_R_mouth_cornerDepress"), Frown);
	Output.Curve.Set(TEXT("CTRL_L_brow_raiseIn"), BrowInnerUp);
	Output.Curve.Set(TEXT("CTRL_R_brow_raiseIn"), BrowInnerUp);
	Output.Curve.Set(TEXT("CTRL_L_brow_raiseOut"), BrowOuterUp);
	Output.Curve.Set(TEXT("CTRL_R_brow_raiseOut"), BrowOuterUp);
	Output.Curve.Set(TEXT("CTRL_L_brow_down"), BrowDown);
	Output.Curve.Set(TEXT("CTRL_R_brow_down"), BrowDown);
	Output.Curve.Set(TEXT("CTRL_L_eye_squintInner"), Squint);
	Output.Curve.Set(TEXT("CTRL_R_eye_squintInner"), Squint);
	Output.Curve.Set(TEXT("CTRL_L_eye_cheekRaise"), CheekRaise);
	Output.Curve.Set(TEXT("CTRL_R_eye_cheekRaise"), CheekRaise);
	Output.Curve.Set(TEXT("CTRL_L_nose_wrinkleUpper"), NoseWrinkle);
	Output.Curve.Set(TEXT("CTRL_R_nose_wrinkleUpper"), NoseWrinkle);
	Output.Curve.Set(TEXT("CTRL_L_jaw_ChinRaiseU"), ChinRaise);
	Output.Curve.Set(TEXT("CTRL_R_jaw_ChinRaiseU"), ChinRaise);

	// Curvas ARKit padrão
	Output.Curve.Set(TEXT("eyeBlinkLeft"), BlinkWeight);
	Output.Curve.Set(TEXT("eyeBlinkRight"), BlinkWeight);
	Output.Curve.Set(TEXT("eyeBlinkL"), BlinkWeight);
	Output.Curve.Set(TEXT("eyeBlinkR"), BlinkWeight);
	Output.Curve.Set(TEXT("jawOpen"), JawOpen);
	Output.Curve.Set(TEXT("mouthSmileLeft"), Smile);
	Output.Curve.Set(TEXT("mouthSmileRight"), Smile);
	Output.Curve.Set(TEXT("mouthSmileL"), Smile);
	Output.Curve.Set(TEXT("mouthSmileR"), Smile);
	Output.Curve.Set(TEXT("mouthFrownLeft"), Frown);
	Output.Curve.Set(TEXT("mouthFrownRight"), Frown);
	Output.Curve.Set(TEXT("browInnerUp"), BrowInnerUp);
	Output.Curve.Set(TEXT("browDownLeft"), BrowDown);
	Output.Curve.Set(TEXT("browDownRight"), BrowDown);
	Output.Curve.Set(TEXT("browOuterUpLeft"), BrowOuterUp);
	Output.Curve.Set(TEXT("browOuterUpRight"), BrowOuterUp);

	// Morph targets diretos de alta resolução no LOD 0
	Output.Curve.Set(TEXT("head_lod0_mesh__eye_blink_L"), BlinkWeight);
	Output.Curve.Set(TEXT("head_lod0_mesh__eye_blink_R"), BlinkWeight);
	Output.Curve.Set(TEXT("cartilage_lod0_mesh__eye_blink_L"), BlinkWeight);
	Output.Curve.Set(TEXT("cartilage_lod0_mesh__eye_blink_R"), BlinkWeight);
	Output.Curve.Set(TEXT("head_lod0_mesh__jaw_open"), JawOpen);
	Output.Curve.Set(TEXT("head_lod0_mesh__mouth_cornerPull_left"), Smile);
	Output.Curve.Set(TEXT("head_lod0_mesh__mouth_cornerPull_right"), Smile);
	Output.Curve.Set(TEXT("head_lod0_mesh__mouth_cornerDepress_L"), Frown);
	Output.Curve.Set(TEXT("head_lod0_mesh__mouth_cornerDepress_R"), Frown);
	Output.Curve.Set(TEXT("head_lod0_mesh__brow_down_L"), BrowDown);
	Output.Curve.Set(TEXT("head_lod0_mesh__brow_down_R"), BrowDown);
	Output.Curve.Set(TEXT("head_lod0_mesh__brow_raiseIn_L"), BrowInnerUp);
	Output.Curve.Set(TEXT("head_lod0_mesh__brow_raiseIn_R"), BrowInnerUp);
	Output.Curve.Set(TEXT("head_lod0_mesh__brow_raiseOuter_left"), BrowOuterUp);
	Output.Curve.Set(TEXT("head_lod0_mesh__brow_raiseOuter_right"), BrowOuterUp);
	Output.Curve.Set(TEXT("head_lod0_mesh__eye_squintInner_L"), Squint);
	Output.Curve.Set(TEXT("head_lod0_mesh__eye_squintInner_R"), Squint);
	Output.Curve.Set(TEXT("head_lod0_mesh__eye_cheekRaise_L"), CheekRaise);
	Output.Curve.Set(TEXT("head_lod0_mesh__eye_cheekRaise_R"), CheekRaise);

	// Pucker / Funnel
	Output.Curve.Set(TEXT("CTRL_expressions_mouthFunnel"), MouthPucker);
	Output.Curve.Set(TEXT("CTRL_L_mouth_funnelU"), MouthPucker);
	Output.Curve.Set(TEXT("CTRL_R_mouth_funnelU"), MouthPucker);
	Output.Curve.Set(TEXT("mouthPucker_L"), MouthPucker);
	Output.Curve.Set(TEXT("mouthPucker_R"), MouthPucker);
	Output.Curve.Set(TEXT("mouthFunnel"), MouthPucker);
	Output.Curve.Set(TEXT("head_lod0_mesh__mouth_funnel_UL"), MouthPucker);
	Output.Curve.Set(TEXT("head_lod0_mesh__mouth_funnel_UR"), MouthPucker);
	Output.Curve.Set(TEXT("head_lod0_mesh__mouth_funnel_DL"), MouthPucker);
	Output.Curve.Set(TEXT("head_lod0_mesh__mouth_funnel_DR"), MouthPucker);

	// Wide / Stretch
	Output.Curve.Set(TEXT("CTRL_expressions_mouthStretchL"), MouthWide);
	Output.Curve.Set(TEXT("CTRL_expressions_mouthStretchR"), MouthWide);
	Output.Curve.Set(TEXT("mouthStretchL"), MouthWide);
	Output.Curve.Set(TEXT("mouthStretchR"), MouthWide);

	// Olhar dos olhos (Gaze tracking nas curvas do RigLogic e morph targets)
	const float SafeMaxYaw = FMath::Max(MaxEyeYaw, 1.0f);
	const float SafeMaxPitch = FMath::Max(MaxEyePitch, 1.0f);
	const float NormEyeYaw = FMath::Clamp(EyeYaw / SafeMaxYaw, -1.0f, 1.0f);
	const float NormEyePitch = FMath::Clamp(EyePitch / SafeMaxPitch, -1.0f, 1.0f);
	const float EyeRightVal = NormEyeYaw > 0.0f ? NormEyeYaw : 0.0f;
	const float EyeLeftVal = NormEyeYaw < 0.0f ? -NormEyeYaw : 0.0f;
	const float EyeUpVal = NormEyePitch > 0.0f ? NormEyePitch : 0.0f;
	const float EyeDownVal = NormEyePitch < 0.0f ? -NormEyePitch : 0.0f;

	Output.Curve.Set(TEXT("CTRL_expressions_eyeLookLeftL"), EyeLeftVal);
	Output.Curve.Set(TEXT("CTRL_expressions_eyeLookLeftR"), EyeLeftVal);
	Output.Curve.Set(TEXT("CTRL_expressions_eyeLookRightL"), EyeRightVal);
	Output.Curve.Set(TEXT("CTRL_expressions_eyeLookRightR"), EyeRightVal);
	Output.Curve.Set(TEXT("CTRL_expressions_eyeLookUpL"), EyeUpVal);
	Output.Curve.Set(TEXT("CTRL_expressions_eyeLookUpR"), EyeUpVal);
	Output.Curve.Set(TEXT("CTRL_expressions_eyeLookDownL"), EyeDownVal);
	Output.Curve.Set(TEXT("CTRL_expressions_eyeLookDownR"), EyeDownVal);
	Output.Curve.Set(TEXT("eyeLookLeftL"), EyeLeftVal);
	Output.Curve.Set(TEXT("eyeLookLeftR"), EyeLeftVal);
	Output.Curve.Set(TEXT("eyeLookRightL"), EyeRightVal);
	Output.Curve.Set(TEXT("eyeLookRightR"), EyeRightVal);
	Output.Curve.Set(TEXT("eyeLookUpL"), EyeUpVal);
	Output.Curve.Set(TEXT("eyeLookUpR"), EyeUpVal);
	Output.Curve.Set(TEXT("eyeLookDownL"), EyeDownVal);
	Output.Curve.Set(TEXT("eyeLookDownR"), EyeDownVal);

	if (!bIsFaceInstance)
	{
		ApplyLook(Output);
	}
	return true;
}

void FPatientAnimInstanceProxy::ApplyLook(FPoseContext& Output)
{
	const FBoneContainer& Bones = Output.Pose.GetBoneContainer();
	auto FindBone = [&Bones](std::initializer_list<FName> Names) -> FCompactPoseBoneIndex
	{
		for (FName Name : Names)
		{
			const int32 BoneIdx = Bones.GetPoseBoneIndexForBoneName(Name);
			if (BoneIdx != INDEX_NONE)
			{
				return Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(BoneIdx));
			}
		}
		return FCompactPoseBoneIndex(INDEX_NONE);
	};

	const FCompactPoseBoneIndex Spine1 = FindBone({ TEXT("Spine1"), TEXT("spine_02"), TEXT("spine_01") });
	const FCompactPoseBoneIndex Spine2 = FindBone({ TEXT("Spine2"), TEXT("spine_04"), TEXT("spine_03") });
	const FCompactPoseBoneIndex Neck = FindBone({ TEXT("Neck"), TEXT("neck_01"), TEXT("neck_02") });
	const FCompactPoseBoneIndex Head = FindBone({ TEXT("Head"), TEXT("head") });
	const FCompactPoseBoneIndex LeftEye = FindBone({ TEXT("LeftEye"), TEXT("FACIAL_L_Eye"), TEXT("eye_l") });
	const FCompactPoseBoneIndex RightEye = FindBone({ TEXT("RightEye"), TEXT("FACIAL_R_Eye"), TEXT("eye_r") });
	const FCompactPoseBoneIndex LeftShoulder = FindBone({ TEXT("LeftShoulder"), TEXT("clavicle_l") });
	const FCompactPoseBoneIndex RightShoulder = FindBone({ TEXT("RightShoulder"), TEXT("clavicle_r") });
	if (Neck == INDEX_NONE || Head == INDEX_NONE)
	{
		return;
	}
	const bool bHasEyes = LeftEye != INDEX_NONE && RightEye != INDEX_NONE;

	FCSPose<FCompactPose> CSPose;
	CSPose.InitPose(Output.Pose);

	const FTransform HeadCS = CSPose.GetComponentSpaceTransform(Head);
	const FTransform NeckCS = CSPose.GetComponentSpaceTransform(Neck);
	const FQuat NeckParentRot = CSPose.GetComponentSpaceTransform(Bones.GetParentBoneIndex(Neck)).GetRotation();

	FVector EyesCS = HeadCS.GetLocation() + FVector(10.0f, 0.0f, 4.0f);
	if (bHasEyes)
	{
		EyesCS = (CSPose.GetComponentSpaceTransform(LeftEye).GetLocation() + CSPose.GetComponentSpaceTransform(RightEye).GetLocation()) * 0.5f;
	}

	// 1. RESPIRAÇÃO TORÁCICA E CLAVICULAR (~0.23 Hz, ~14 rpm com suspiros periódicos)
	const float BreathPhase = LifeTime * 1.45f;
	const float BreathSine = FMath::Sin(BreathPhase);
	const float BreathNorm = (BreathSine + 1.0f) * 0.5f;
	const float BreathCurve = FMath::Pow(BreathNorm, 1.4f) * 2.0f - 1.0f;

	// Suspiro profundo periódico (a cada ~28 segundos)
	const float SighCycle = FMath::Sin(LifeTime * 0.22f);
	const float SighFactor = (SighCycle > 0.82f) ? (1.0f + 0.95f * (SighCycle - 0.82f) / 0.18f) : 1.0f;

	// 2. REAJUSTE POSTURAL LENTO (Micro-shift de peso na cadeira a cada 30-45s para eliminar postura congelada)
	const float PosturePhase = LifeTime * 0.08f;
	const float PostureRoll = 0.55f * FMath::Sin(PosturePhase) * FMath::Cos(PosturePhase * 0.6f);
	const float PosturePitch = 0.40f * FMath::Sin(PosturePhase * 0.7f + 0.8f);

	// 3. GESTOS CLAVICULARES CONVERSACIONAIS (Micro-elevação de ombros em ênfase de fala)
	const float SpeechShrug = FMath::Clamp(Speech * 0.9f, 0.0f, 1.0f) * (0.45f + 0.25f * FMath::Sin(LifeTime * 3.8f));

	const float TotalSpinePitch = (BreathCurve * 0.85f * SighFactor) + PosturePitch;
	const float TotalSpineRoll = PostureRoll;
	const float TotalBreathZ = ((BreathCurve + 1.0f) * 0.22f * SighFactor) + (SpeechShrug * 0.20f);

	if (Spine1 != INDEX_NONE && Spine2 != INDEX_NONE)
	{
		const FQuat SpineDelta = FRotator(TotalSpinePitch * 0.5f, 0.0f, TotalSpineRoll * 0.5f).Quaternion();

		const FQuat Spine1ParentRot = CSPose.GetComponentSpaceTransform(Bones.GetParentBoneIndex(Spine1)).GetRotation();
		FTransform& Spine1Local = Output.Pose[Spine1];
		Spine1Local.SetRotation((Spine1ParentRot.Inverse() * SpineDelta * Spine1ParentRot * Spine1Local.GetRotation()).GetNormalized());

		const FQuat Spine2ParentRot = CSPose.GetComponentSpaceTransform(Bones.GetParentBoneIndex(Spine2)).GetRotation();
		FTransform& Spine2Local = Output.Pose[Spine2];
		Spine2Local.SetRotation((Spine2ParentRot.Inverse() * SpineDelta * Spine2ParentRot * Spine2Local.GetRotation()).GetNormalized());
		Spine2Local.AddToTranslation(Spine2ParentRot.Inverse().RotateVector(FVector(0.0f, 0.0f, TotalBreathZ)));
	}

	if (LeftShoulder != INDEX_NONE && RightShoulder != INDEX_NONE)
	{
		const float ShoulderLiftZ = ((BreathCurve + 1.0f) * 0.16f * SighFactor) + (SpeechShrug * 0.22f);
		const float ClaviclePitch = (BreathCurve * 0.60f * SighFactor) + (SpeechShrug * 0.75f);

		const FQuat LeftShoulderParentRot = CSPose.GetComponentSpaceTransform(Bones.GetParentBoneIndex(LeftShoulder)).GetRotation();
		FTransform& LeftShoulderLocal = Output.Pose[LeftShoulder];
		const FQuat ShoulderDeltaL = FRotator(ClaviclePitch * 0.6f, 0.0f, 0.0f).Quaternion();
		LeftShoulderLocal.SetRotation((LeftShoulderParentRot.Inverse() * ShoulderDeltaL * LeftShoulderParentRot * LeftShoulderLocal.GetRotation()).GetNormalized());
		LeftShoulderLocal.AddToTranslation(LeftShoulderParentRot.Inverse().RotateVector(FVector(0.0f, 0.0f, ShoulderLiftZ)));

		const FQuat RightShoulderParentRot = CSPose.GetComponentSpaceTransform(Bones.GetParentBoneIndex(RightShoulder)).GetRotation();
		FTransform& RightShoulderLocal = Output.Pose[RightShoulder];
		const FQuat ShoulderDeltaR = FRotator(ClaviclePitch * 0.6f, 0.0f, 0.0f).Quaternion();
		RightShoulderLocal.SetRotation((RightShoulderParentRot.Inverse() * ShoulderDeltaR * RightShoulderParentRot * RightShoulderLocal.GetRotation()).GetNormalized());
		RightShoulderLocal.AddToTranslation(RightShoulderParentRot.Inverse().RotateVector(FVector(0.0f, 0.0f, ShoulderLiftZ)));
	}

	// Ângulos até o alvo em Component Space a partir da orientação atual da cabeça na pose da animação:
	// Na convenção padrão da Unreal Engine: +X é Frente, +Y é Direita, +Z é Cima
	const FVector Dir = (TargetCS - EyesCS).GetSafeNormal();
	const FVector HeadForward = HeadCS.GetRotation().RotateVector(FVector::ForwardVector);
	const FQuat AimQuat = FQuat::FindBetweenNormals(HeadForward, Dir);
	const FRotator AimRot = AimQuat.Rotator();
	const float TargetYaw = FMath::Clamp(FMath::UnwindDegrees(AimRot.Yaw), -MaxHeadYaw, MaxHeadYaw);
	const float TargetPitch = FMath::Clamp(FMath::UnwindDegrees(AimRot.Pitch), -MaxHeadPitch, MaxHeadPitch);

	const float DotForward = FVector::DotProduct(HeadForward, Dir);
	const float WantedWeight = (DotForward > -0.2f && FMath::Abs(TargetYaw) < 110.0f) ? Engagement : 0.0f;
	Weight = FMath::FInterpTo(Weight, WantedWeight, DeltaTime, 2.5f);

	// Cabeça segue devagar; os olhos chegam antes e cobrem o restante
	const float WantedHeadYaw = TargetYaw * Weight;
	const float WantedHeadPitch = TargetPitch * Weight;
	HeadYaw = FMath::FInterpTo(HeadYaw, WantedHeadYaw, DeltaTime, HeadSpeed);
	HeadPitch = FMath::FInterpTo(HeadPitch, WantedHeadPitch, DeltaTime, HeadSpeed);

	// Micro-tremor nistágmico fisiológico contínuo (~1.4 Hz, micromovimento essencial para vida foveal)
	const float EyeTremorX = 0.35f * FMath::Sin(LifeTime * 8.8f) + 0.15f * FMath::Sin(LifeTime * 23.0f);
	const float EyeTremorY = 0.25f * FMath::Cos(LifeTime * 11.3f);

	const float WantedEyeYaw = FMath::Clamp((TargetYaw - HeadYaw) + (Saccade.X + EyeTremorX), -MaxEyeYaw, MaxEyeYaw) * Weight;
	const float WantedEyePitch = FMath::Clamp((TargetPitch - HeadPitch) + (Saccade.Y + EyeTremorY), -MaxEyePitch, MaxEyePitch) * Weight;
	EyeYaw = FMath::FInterpTo(EyeYaw, WantedEyeYaw, DeltaTime, 28.0f);
	EyePitch = FMath::FInterpTo(EyePitch, WantedEyePitch, DeltaTime, 28.0f);

	// Vida: balanço leve o tempo todo, acenos curtos acompanhando a fala e inclinação lateral (head tilt)
	const float IdleYaw = 1.3f * FMath::Sin(LifeTime * 0.37f) + 0.6f * FMath::Sin(LifeTime * 0.89f);
	const float IdlePitch = 0.8f * FMath::Sin(LifeTime * 0.53f);
	const float IdleRoll = 1.2f * FMath::Sin(LifeTime * 0.29f + 0.5f);

	// Gesticulação conversacional ativa:
	// - Aceno suave de cabeça (nod afirmativo e ênfase silábica)
	const float TalkPitch = -2.4f * Speech + 1.0f * Speech * FMath::Sin(LifeTime * 4.6f);
	const float TalkYaw = 1.2f * Speech * FMath::Sin(LifeTime * 1.5f);
	// - Inclinação lateral de escuta/atenção (head tilt típico de jovem de 24 anos ao conversar)
	const float TalkRoll = 1.6f * Speech * FMath::Sin(LifeTime * 1.1f + 0.8f);

	const float TotalYaw = HeadYaw + IdleYaw + TalkYaw;
	const float TotalPitch = HeadPitch + IdlePitch + TalkPitch;
	const float TotalRoll = IdleRoll + TalkRoll;

	// 35% do giro no pescoço e 65% na cabeça, em rotação nativa de Component Space (FRotator(Pitch, Yaw, Roll).Quaternion())
	const FQuat NeckDelta = FRotator(TotalPitch * 0.35f, TotalYaw * 0.35f, TotalRoll * 0.35f).Quaternion();
	const FQuat HeadDelta = FRotator(TotalPitch * 0.65f, TotalYaw * 0.65f, TotalRoll * 0.65f).Quaternion();

	FTransform& NeckLocal = Output.Pose[Neck];
	NeckLocal.SetRotation((NeckParentRot.Inverse() * NeckDelta * NeckParentRot * NeckLocal.GetRotation()).GetNormalized());

	const FQuat HeadParentRot = CSPose.GetComponentSpaceTransform(Bones.GetParentBoneIndex(Head)).GetRotation();
	FTransform& HeadLocal = Output.Pose[Head];
	HeadLocal.SetRotation((HeadParentRot.Inverse() * HeadDelta * HeadParentRot * HeadLocal.GetRotation()).GetNormalized());

	if (bHasEyes)
	{
		const FQuat NewHeadRot = HeadDelta * NeckDelta * HeadCS.GetRotation();
		const FQuat EyeDelta = FRotator(EyePitch, EyeYaw, 0.0f).Quaternion();
		for (const FCompactPoseBoneIndex Eye : { LeftEye, RightEye })
		{
			FTransform& EyeLocal = Output.Pose[Eye];
			EyeLocal.SetRotation((NewHeadRot.Inverse() * EyeDelta * NewHeadRot * EyeLocal.GetRotation()).GetNormalized());
		}
	}

	// Ajuste procedural de postura do braço direito para evitar colisão com a cadeira de coleta
	const FCompactPoseBoneIndex RightUpperArm = FindBone({ TEXT("RightArm"), TEXT("upperarm_r") });
	const FCompactPoseBoneIndex RightLowerArm = FindBone({ TEXT("RightForeArm"), TEXT("lowerarm_r") });

	if (RightUpperArm != INDEX_NONE && !RightArmOffset.IsZero())
	{
		FTransform& ArmLocal = Output.Pose[RightUpperArm];
		const FQuat OffsetQuat = RightArmOffset.Quaternion();
		ArmLocal.SetRotation((ArmLocal.GetRotation() * OffsetQuat).GetNormalized());
	}
	if (RightLowerArm != INDEX_NONE && !RightForeArmOffset.IsZero())
	{
		FTransform& ForeArmLocal = Output.Pose[RightLowerArm];
		const FQuat OffsetQuat = RightForeArmOffset.Quaternion();
		ForeArmLocal.SetRotation((ForeArmLocal.GetRotation() * OffsetQuat).GetNormalized());
	}
}
