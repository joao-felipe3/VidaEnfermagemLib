// Fill out your copyright notice in the Description page of Project Settings.

#include "PatientAnimInstance.h"

#include "Animation/AnimSequenceBase.h"
#include "Animation/AnimationPoseData.h"
#include "BonePose.h"
#include "Components/SkeletalMeshComponent.h"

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

	// Giro simples (Yaw e Pitch)
	FQuat LookDelta(float YawDeg, float PitchDeg, const FVector& Right, const FVector& Up = FVector::UpVector)
	{
		return FQuat(Up, FMath::DegreesToRadians(YawDeg)) * FQuat(Right, -FMath::DegreesToRadians(PitchDeg));
	}

	// Giro completo 3-DOF com rolagem frontal (Head tilt natural para escuta e conversação)
	FQuat LookDelta(float YawDeg, float PitchDeg, float RollDeg, const FVector& Forward, const FVector& Right, const FVector& Up = FVector::UpVector)
	{
		return FQuat(Up, FMath::DegreesToRadians(YawDeg))
			* FQuat(Right, -FMath::DegreesToRadians(PitchDeg))
			* FQuat(Forward, FMath::DegreesToRadians(RollDeg));
	}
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
	if (!BasePose)
	{
		Output.ResetToRefPose();
		return true;
	}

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

	ApplyLook(Output);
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

	// Frente do rosto e eixos de rotação em Component Space
	const FVector Forward = FVector::ForwardVector;
	const FVector Right = FVector::RightVector;

	// Eixos locais da cabeça no pose da animação atual (ex.: Sitted)
	const FQuat HeadRot = HeadCS.GetRotation();
	const FVector HeadForward = HeadRot.GetForwardVector();
	const FVector HeadRight = HeadRot.GetRightVector();
	const FVector HeadUp = HeadRot.GetUpVector();

	FVector EyesCS = HeadCS.GetLocation() + HeadRot.RotateVector(FVector(10.0f, 0.0f, 4.0f));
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
		const FQuat SpineDelta = LookDelta(0.0f, TotalSpinePitch * 0.5f, TotalSpineRoll * 0.5f, Forward, Right);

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
		const FQuat ShoulderDeltaL = LookDelta(0.0f, ClaviclePitch * 0.6f, Right);
		LeftShoulderLocal.SetRotation((LeftShoulderParentRot.Inverse() * ShoulderDeltaL * LeftShoulderParentRot * LeftShoulderLocal.GetRotation()).GetNormalized());
		LeftShoulderLocal.AddToTranslation(LeftShoulderParentRot.Inverse().RotateVector(FVector(0.0f, 0.0f, ShoulderLiftZ)));

		const FQuat RightShoulderParentRot = CSPose.GetComponentSpaceTransform(Bones.GetParentBoneIndex(RightShoulder)).GetRotation();
		FTransform& RightShoulderLocal = Output.Pose[RightShoulder];
		const FQuat ShoulderDeltaR = LookDelta(0.0f, ClaviclePitch * 0.6f, Right);
		RightShoulderLocal.SetRotation((RightShoulderParentRot.Inverse() * ShoulderDeltaR * RightShoulderParentRot * RightShoulderLocal.GetRotation()).GetNormalized());
		RightShoulderLocal.AddToTranslation(RightShoulderParentRot.Inverse().RotateVector(FVector(0.0f, 0.0f, ShoulderLiftZ)));
	}

	// Ângulos até o alvo em relação à orientação atual da cabeça (elimina overshoot e desvio por pose base inclinada)
	const FVector Dir = (TargetCS - EyesCS).GetSafeNormal();
	const float ForwardDot = FVector::DotProduct(Dir, HeadForward);
	const float RightDot = FVector::DotProduct(Dir, HeadRight);
	const float UpDot = FVector::DotProduct(Dir, HeadUp);

	const float TargetYaw = FMath::RadiansToDegrees(FMath::Atan2(RightDot, ForwardDot));
	const float TargetPitch = FMath::RadiansToDegrees(FMath::Atan2(UpDot, FMath::Sqrt(ForwardDot * ForwardDot + RightDot * RightDot)));
	const float WantedWeight = FMath::Abs(TargetYaw) < 110.0f ? Engagement : 0.0f;
	Weight = FMath::FInterpTo(Weight, WantedWeight, DeltaTime, 2.5f);

	// Cabeça segue devagar; os olhos chegam antes e cobrem o que a cabeça não alcança
	const float WantedHeadYaw = FMath::Clamp(TargetYaw, -MaxHeadYaw, MaxHeadYaw) * Weight;
	const float WantedHeadPitch = FMath::Clamp(TargetPitch, -MaxHeadPitch, MaxHeadPitch) * Weight;
	HeadYaw = FMath::FInterpTo(HeadYaw, WantedHeadYaw, DeltaTime, HeadSpeed);
	HeadPitch = FMath::FInterpTo(HeadPitch, WantedHeadPitch, DeltaTime, HeadSpeed);
	// Micro-tremor nistágmico fisiológico contínuo (~1.4 Hz, micromovimento essencial para vida foveal)
	const float EyeTremorX = 0.35f * FMath::Sin(LifeTime * 8.8f) + 0.15f * FMath::Sin(LifeTime * 23.0f);
	const float EyeTremorY = 0.25f * FMath::Cos(LifeTime * 11.3f);

	const float WantedEyeYaw = FMath::Clamp(TargetYaw * Weight - HeadYaw, -MaxEyeYaw, MaxEyeYaw) + (Saccade.X + EyeTremorX) * Weight;
	const float WantedEyePitch = FMath::Clamp(TargetPitch * Weight - HeadPitch, -MaxEyePitch, MaxEyePitch) + (Saccade.Y + EyeTremorY) * Weight;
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

	// 40% do giro no pescoço e 60% na cabeça, alinhados aos eixos fisiológicos da cabeça
	const FQuat NeckDelta = LookDelta(TotalYaw * 0.4f, TotalPitch * 0.4f, TotalRoll * 0.4f, HeadForward, HeadRight, HeadUp);
	const FQuat HeadDelta = LookDelta(TotalYaw * 0.6f, TotalPitch * 0.6f, TotalRoll * 0.6f, HeadForward, HeadRight, HeadUp);

	FTransform& NeckLocal = Output.Pose[Neck];
	NeckLocal.SetRotation((NeckParentRot.Inverse() * NeckDelta * NeckParentRot * NeckLocal.GetRotation()).GetNormalized());

	const FQuat HeadParentRot = CSPose.GetComponentSpaceTransform(Bones.GetParentBoneIndex(Head)).GetRotation();
	FTransform& HeadLocal = Output.Pose[Head];
	HeadLocal.SetRotation((HeadParentRot.Inverse() * HeadDelta * HeadParentRot * HeadLocal.GetRotation()).GetNormalized());

	if (bHasEyes)
	{
		const FQuat NewHeadRot = HeadDelta * NeckDelta * HeadCS.GetRotation();
		const FQuat EyeDelta = LookDelta(EyeYaw, EyePitch, 0.0f, HeadForward, HeadRight, HeadUp);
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
