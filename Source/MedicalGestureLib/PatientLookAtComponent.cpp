// Fill out your copyright notice in the Description page of Project Settings.

#include "PatientLookAtComponent.h"
#include "PatientProcedureComponent.h"
#include "ProcedureStepActors.h"

#include "Animation/AnimSequenceBase.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/ChildActorComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Actor.h"
#include "Kismet/GameplayStatics.h"
#include "PatientAnimInstance.h"
#include "PatientVoiceComponent.h"

namespace {
void FindPatientMeshes(AActor *Owner, USkeletalMeshComponent *&OutBodyMesh,
                       USkeletalMeshComponent *&OutFaceMesh) {
  OutBodyMesh = nullptr;
  OutFaceMesh = nullptr;

  if (!Owner) {
    return;
  }

  // 1. Procura primeiro dentro de ChildActorComponents (ex.: BP_Emanuel dentro
  // de BP_Patient)
  TArray<UChildActorComponent *> ChildComps;
  Owner->GetComponents<UChildActorComponent>(ChildComps);
  for (UChildActorComponent *ChildComp : ChildComps) {
    if (!ChildComp) {
      continue;
    }
    AActor *ChildActor = ChildComp->GetChildActor();
    if (!ChildActor) {
      continue;
    }

    TArray<USkeletalMeshComponent *> SkelComps;
    ChildActor->GetComponents<USkeletalMeshComponent>(SkelComps);
    for (USkeletalMeshComponent *Skel : SkelComps) {
      if (!Skel) {
        continue;
      }
      const FString CompName = Skel->GetName().ToLower();
      const FString AssetName =
          Skel->GetSkeletalMeshAsset()
              ? Skel->GetSkeletalMeshAsset()->GetName().ToLower()
              : FString();

      if (CompName.Contains(TEXT("face")) || AssetName.Contains(TEXT("face"))) {
        OutFaceMesh = Skel;
      } else if (CompName.Contains(TEXT("body")) ||
                 AssetName.Contains(TEXT("body"))) {
        OutBodyMesh = Skel;
      }
    }

    if (OutFaceMesh && !OutBodyMesh) {
      for (USkeletalMeshComponent *Skel : SkelComps) {
        if (Skel && Skel != OutFaceMesh) {
          OutBodyMesh = Skel;
          break;
        }
      }
    }
  }

  // 2. Se não achou Face ou Body no ChildActor, busca no próprio Owner (ex.:
  // Remy)
  if (!OutBodyMesh) {
    TArray<USkeletalMeshComponent *> OwnerSkelComps;
    Owner->GetComponents<USkeletalMeshComponent>(OwnerSkelComps);
    for (USkeletalMeshComponent *Skel : OwnerSkelComps) {
      if (!Skel) {
        continue;
      }
      const FString CompName = Skel->GetName().ToLower();
      if (CompName.Contains(TEXT("body"))) {
        OutBodyMesh = Skel;
        break;
      }
    }
    if (!OutBodyMesh && OwnerSkelComps.Num() > 0) {
      OutBodyMesh = OwnerSkelComps[0];
    }
  }

  if (!OutFaceMesh) {
    OutFaceMesh = OutBodyMesh;
  }
}

void SetFaceValue(USkeletalMeshComponent *InMesh,
                  std::initializer_list<FName> Names, float Value) {
  if (!InMesh) {
    return;
  }

  // 1. MetaHuman Animation Curves (LOD 0, 1, 2, 3 - RigLogic) no AnimInstance
  // principal
  if (UAnimInstance *AnimInst = InMesh->GetAnimInstance()) {
    for (const FName &Name : Names) {
      if (!Name.IsNone()) {
        AnimInst->AddCurveValue(Name, Value, true, true);
        AnimInst->OverrideCurveValue(Name, Value);
      }
    }
  }

  // 1b. MetaHuman Animation Curves no PostProcess AnimInstance (onde o RigLogic
  // avalia)
  if (UAnimInstance *PostInst = InMesh->GetPostProcessInstance()) {
    for (const FName &Name : Names) {
      if (!Name.IsNone()) {
        PostInst->AddCurveValue(Name, Value, true, true);
        PostInst->OverrideCurveValue(Name, Value);
      }
    }
  }

  // 2. Direct Morph Targets (LOD 0 and legacy meshes like Remy)
  for (const FName &Name : Names) {
    if (!Name.IsNone()) {
      InMesh->SetMorphTarget(Name, Value);
    }
  }
}
} // namespace

UPatientLookAtComponent::UPatientLookAtComponent() {
  PrimaryComponentTick.bCanEverTick = true;
  PrimaryComponentTick.TickGroup = TG_PrePhysics;
}

void UPatientLookAtComponent::EnsureInitialized() {
  if (Mesh.IsValid() && FaceMesh.IsValid() && AnimInstance.IsValid() &&
      (FaceAnimInstance.IsValid() || FaceMesh == Mesh)) {
    if (!FaceMesh->GetName().Contains(TEXT("remy"))) {
      return;
    }
  }

  AActor *Owner = GetOwner();
  if (!Owner) {
    return;
  }

  USkeletalMeshComponent *FoundBody = nullptr;
  USkeletalMeshComponent *FoundFace = nullptr;
  FindPatientMeshes(Owner, FoundBody, FoundFace);

  if (FoundBody) {
    Mesh = FoundBody;
  }
  if (FoundFace) {
    FaceMesh = FoundFace;
    // Força LOD 0 para renderizar expressões faciais completas em alta
    // fidelidade com RigLogic ativo
    FaceMesh->SetForcedLOD(1);
    FaceMesh->SetDisablePostProcessBlueprint(false);

    if (Mesh.IsValid()) {
      FaceMesh->AddTickPrerequisiteComponent(Mesh.Get());
    }

    // Configura UPatientAnimInstance no FaceMesh para alimentar diretamente o
    // RigLogic (Face_PostProcess_AnimBP)
    if (!FaceAnimInstance.IsValid() ||
        FaceAnimInstance->GetSkelMeshComponent() != FaceMesh.Get()) {
      FaceMesh->SetAnimationMode(EAnimationMode::AnimationBlueprint);
      FaceMesh->SetAnimInstanceClass(UPatientAnimInstance::StaticClass());
      FaceAnimInstance =
          Cast<UPatientAnimInstance>(FaceMesh->GetAnimInstance());
      if (FaceAnimInstance.IsValid()) {
        FaceAnimInstance->bIsFaceInstance = true;
        FaceAnimInstance->SourceMesh = Mesh.Get();
        FaceAnimInstance->MaxEyeYaw = MaxEyeYaw;
        FaceAnimInstance->MaxEyePitch = MaxEyePitch;
      }
    }

    if (!FaceMesh->GetPostProcessInstance()) {
      FaceMesh->InitAnim(true);
    }
  }
  if (FaceAnimInstance.IsValid() && Mesh.IsValid()) {
    FaceAnimInstance->SourceMesh = Mesh.Get();
  }
  if (!Voice.IsValid()) {
    Voice = Owner->FindComponentByClass<UPatientVoiceComponent>();
  }
  if (Voice.IsValid() && FaceMesh.IsValid()) {
    Voice->SetPatientMesh(FaceMesh.Get());
  }

  USkeletalMeshComponent *MeshComponent = Mesh.Get();
  if (!MeshComponent) {
    return;
  }

  if (AnimInstance.IsValid() &&
      AnimInstance->GetSkelMeshComponent() != MeshComponent) {
    AnimInstance = nullptr;
  }

  if (!AnimInstance.IsValid()) {
    UAnimSequenceBase *Pose = BasePose;
    if (!Pose && MeshComponent->GetAnimationMode() ==
                     EAnimationMode::AnimationSingleNode) {
      Pose = Cast<UAnimSequenceBase>(MeshComponent->AnimationData.AnimToPlay);
    }
    if (Pose) {
      if (!ArmOverlayPose) {
        ArmOverlayPose = LoadObject<UAnimSequenceBase>(
            nullptr,
            TEXT("/Game/MetaHumans/Emanuel/Sitted_Ajustado.Sitted_Ajustado"));
      }
      if (!CollectionArmPose) {
        CollectionArmPose = LoadObject<UAnimSequenceBase>(
            nullptr,
            TEXT("/Game/MetaHumans/Emanuel/Sitted_Collecting_Closed.Sitted_Collecting_Closed"));
      }

      // Se nenhum offset foi personalizado no Blueprint/Details, aplica calibração padrão confortável
      if (RightArmOffset.IsZero() && RightForeArmOffset.IsZero()) {
        RightArmOffset = FRotator(0.0f, -6.0f, 4.0f);
        RightForeArmOffset = FRotator(4.0f, 0.0f, 0.0f);
        RightHandOffset = FRotator(2.0f, 0.0f, 0.0f);
      }
      if (LeftArmOffset.IsZero() && LeftForeArmOffset.IsZero()) {
        LeftArmOffset = FRotator(0.0f, -4.0f, 18.0f);
        LeftForeArmOffset = FRotator(2.0f, 0.0f, 0.0f);
      }
      if (BodyOffset.IsZero()) {
        BodyOffset = FVector(0.0f, 4.5f, 0.0f);
      }

      MeshComponent->SetAnimationMode(EAnimationMode::AnimationBlueprint);
      MeshComponent->SetAnimInstanceClass(UPatientAnimInstance::StaticClass());
      UPatientAnimInstance *Instance =
          Cast<UPatientAnimInstance>(MeshComponent->GetAnimInstance());
      if (Instance) {
        Instance->BasePose = Pose;
        Instance->ArmOverlayPose = ArmOverlayPose;
        Instance->CollectionArmPose = CollectionArmPose;
        Instance->ArmCollectionAlpha = ArmCollectionAlpha;
        Instance->MaxHeadYaw = MaxHeadYaw;
        Instance->MaxHeadPitch = MaxHeadPitch;
        Instance->MaxHeadPitchDown = MaxHeadPitchDown;
        Instance->bInvertHeadPitch = bInvertHeadPitch;
        Instance->HeadPitchOffset = HeadPitchOffset;
        Instance->HeadYawOffset = HeadYawOffset;
        Instance->EyeYawOffset = EyeYawOffset;
        Instance->EyePitchOffset = EyePitchOffset;
        Instance->MaxEyeYaw = MaxEyeYaw;
        Instance->MaxEyePitch = MaxEyePitch;
        Instance->HeadSpeed = HeadSpeed;
        Instance->BodyOffset = BodyOffset;
        Instance->RightClavicleOffset = RightClavicleOffset;
        Instance->RightArmOffset = RightArmOffset;
        Instance->RightForeArmOffset = RightForeArmOffset;
        Instance->RightHandOffset = RightHandOffset;
        Instance->LeftArmOffset = LeftArmOffset;
        Instance->LeftForeArmOffset = LeftForeArmOffset;
        Instance->LeftHandOffset = LeftHandOffset;
        Instance->TorsoPitchOffset = TorsoPitchOffset;
        AnimInstance = Instance;

        UE_LOG(LogTemp, Warning,
               TEXT("PatientLookAt: Inicializado com sucesso no Body '%s' "
                    "(BasePose: %s, ArmOverlay: %s), Face: '%s'"),
               *MeshComponent->GetName(), *Pose->GetName(),
               ArmOverlayPose ? *ArmOverlayPose->GetName() : TEXT("Nenhum"),
               FaceMesh.IsValid() ? *FaceMesh->GetName() : TEXT("Nenhum"));
      }
    }
  }

  // Garante em tempo de jogo (PIE / VR / Quest) o UPatientProcedureComponent e o AClinicalProcedureDirector,
  // já APÓS a calibração inicial de RightArmOffset para preservar a pose de repouso
  if (Owner) {
    UWorld *World = Owner->GetWorld();
    if (World && World->IsGameWorld()) {
      if (!Owner->FindComponentByClass<UPatientProcedureComponent>()) {
        UPatientProcedureComponent *ProcComp = NewObject<UPatientProcedureComponent>(
            Owner, TEXT("PatientProcedureComponent"));
        if (ProcComp) {
          Owner->AddInstanceComponent(ProcComp);
          ProcComp->RegisterComponent();
          UE_LOG(LogTemp, Log,
                 TEXT("PatientLookAt: UPatientProcedureComponent registrado com sucesso em '%s'"),
                 *Owner->GetName());
        }
      }

      if (!UGameplayStatics::GetActorOfClass(World, AClinicalProcedureDirector::StaticClass())) {
        FActorSpawnParameters SpawnParams;
        SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        World->SpawnActor<AClinicalProcedureDirector>(
            AClinicalProcedureDirector::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
        UE_LOG(LogTemp, Log,
               TEXT("PatientLookAt: AClinicalProcedureDirector auto-instanciado com sucesso no mundo."));
      }
    }
  }
}

void UPatientLookAtComponent::BeginPlay() {
  Super::BeginPlay();
  EnsureInitialized();
}

void UPatientLookAtComponent::SetLookOverride(bool bEnable, bool bLook) {
  bOverride = bEnable;
  bOverrideLook = bLook;
}

void UPatientLookAtComponent::SetLookTarget(FVector WorldLocation) {
  CustomTarget = WorldLocation;
}

void UPatientLookAtComponent::SetExpression(float InSmile, float InBrowUp,
                                            float InBrowDown, float Duration) {
  ForcedExpression = FVector(InSmile, InBrowUp, InBrowDown);
  ExpressionTime = Duration;
}

void UPatientLookAtComponent::SetClinicalReaction(float InPain, float InConcern,
                                                  float InHesitation,
                                                  float Duration) {
  ForcedPain = FMath::Clamp(InPain, 0.0f, 1.0f);
  ForcedConcern = FMath::Clamp(InConcern, 0.0f, 1.0f);
  ForcedHesitation = FMath::Clamp(InHesitation, 0.0f, 1.0f);
  ClinicalReactionTime = Duration;
}

EPatientEmotionTone UPatientLookAtComponent::DetectEmotionFromLine(FName LineId, const FString& LineText) {
  const FString LineStr = LineId.ToString().ToLower();
  const FString TextLower = LineText.ToLower();

  // 1. Confusão / Incerteza / Estranhamento:
  // - P0_maos_sujas ("Ué... a senhora não vai lavar as mãos antes, não?")
  // - P2_pergunta_sugestiva ("Hã? Ah... é, sim, sou eu.")
  // - P3_alergia_generica ("Alergia? Hum... só a camarão, eu acho.")
  // - P6_sem_verificacao ("Ué... mas não precisa saber se eu tô em jejum, não?")
  // - P3_alergia_alcool ("A álcool? Não, não tenho, não.")
  if (LineStr.Contains(TEXT("maos_sujas")) ||
      LineStr.Contains(TEXT("sugestiva")) ||
      LineStr.Contains(TEXT("generica")) ||
      LineStr.Contains(TEXT("sem_verificacao")) ||
      LineStr.Contains(TEXT("confus")) ||
      LineStr.Contains(TEXT("duvida")) ||
      LineStr.Contains(TEXT("incerteza")) ||
      TextLower.StartsWith(TEXT("ué")) ||
      TextLower.StartsWith(TEXT("ue")) ||
      TextLower.StartsWith(TEXT("hã")) ||
      TextLower.StartsWith(TEXT("ha?")) ||
      TextLower.Contains(TEXT("alergia? hum")) ||
      TextLower.Contains(TEXT("a álcool?")) ||
      TextLower.Contains(TEXT("não precisa saber"))) {
    return EPatientEmotionTone::Confused;
  }

  // 2. Alerta / Defensivo / Sobressalto:
  // - P5_sem_consentimento ("Opa, opa, calma aí! Ninguém me perguntou nada ainda.")
  if (LineStr.Contains(TEXT("sem_consentimento")) ||
      LineStr.Contains(TEXT("defensiv")) ||
      LineStr.Contains(TEXT("alerta")) ||
      TextLower.Contains(TEXT("calma aí")) ||
      TextLower.Contains(TEXT("opa, opa"))) {
    return EPatientEmotionTone::Defensive;
  }

  // 3. Ansioso / Apreensivo com agulha:
  // - P1_acolhimento ("...só um pouquinho ansioso com o exame, sabe?")
  // - P4_coleta_vacuo ("...Mas, vou ser sincero... não gosto muito de agulha, não.")
  if (LineStr.Contains(TEXT("vacuo")) ||
      LineStr.Contains(TEXT("ansios")) ||
      LineStr.Contains(TEXT("agulha")) ||
      TextLower.Contains(TEXT("não gosto muito de agulha")) ||
      TextLower.Contains(TEXT("ansioso"))) {
    return EPatientEmotionTone::Anxious;
  }

  // 4. Aliviado / Agradecido / Tranquilo:
  // - P4_explicacao_ok ("Ah, entendi. Obrigado por explicar, viu? Assim eu fico mais tranquilo.")
  if (LineStr.Contains(TEXT("explicacao_ok")) ||
      LineStr.Contains(TEXT("aliviad")) ||
      LineStr.Contains(TEXT("tranquil")) ||
      TextLower.Contains(TEXT("mais tranquilo")) ||
      TextLower.Contains(TEXT("obrigado por explicar"))) {
    return EPatientEmotionTone::Relieved;
  }

  return EPatientEmotionTone::Neutral;
}

EPatientEmotionTone UPatientLookAtComponent::GetEmotionToneForLineAtTime(FName LineId, const FString& LineText, float SpeechTime, bool& bOutCognitiveGlance) {
  bOutCognitiveGlance = false;
  const FString LineStr = LineId.ToString().ToLower();

  // 1. P0_maos_sujas: "Ué... a senhora não vai lavar as mãos antes, não?" (~2.8s)
  if (LineStr.Contains(TEXT("maos_sujas")) || LineStr.Contains(TEXT("p0_"))) {
    if (SpeechTime < 1.0f) {
      bOutCognitiveGlance = true; // Desvio cognitivo de estranhamento inicial ("Ué...")
      return EPatientEmotionTone::Confused;
    }
    return EPatientEmotionTone::Defensive; // Alerta e reprovação interrogativa
  }

  // 2. P1_acolhimento: "Bom dia! Ah, eu tô bem, sim... só um pouquinho ansioso com o exame, sabe?" (~4.8s)
  if (LineStr.Contains(TEXT("acolhimento")) || LineStr.Contains(TEXT("p1_"))) {
    if (SpeechTime < 1.8f) {
      // "Bom dia! Ah, eu tô bem, sim..."
      return EPatientEmotionTone::Relieved; // Sorriso acolhedor e simpático
    }
    if (SpeechTime < 2.8f) {
      // "...só um pouquinho..."
      bOutCognitiveGlance = true; // Desvio reflexivo de admissão
      return EPatientEmotionTone::Thinking;
    }
    // "...ansioso com o exame, sabe?"
    return EPatientEmotionTone::Anxious; // Sobrancelha medial erguida, olhar apreensivo
  }

  // 3. P2_pergunta_sugestiva: "Hã? Ah... é, sim, sou eu." (~2.5s)
  if (LineStr.Contains(TEXT("sugestiva"))) {
    if (SpeechTime < 1.0f) {
      // "Hã?"
      bOutCognitiveGlance = true;
      return EPatientEmotionTone::Confused; // Sobrancelha arqueada inquisitiva, franzimento
    }
    // "Ah... é, sim, sou eu."
    return EPatientEmotionTone::Relieved; // Sorriso de alívio e assentimento
  }

  // 4. P3_alergia_generica: "Alergia? Hum... só a camarão, eu acho." (~3.1s)
  if (LineStr.Contains(TEXT("generica"))) {
    if (SpeechTime < 0.9f) {
      // "Alergia?"
      return EPatientEmotionTone::Confused;
    }
    if (SpeechTime < 1.9f) {
      // "Hum..."
      bOutCognitiveGlance = true; // Olha para cima/lado pensando na memória
      return EPatientEmotionTone::Thinking;
    }
    // "só a camarão, eu acho."
    return EPatientEmotionTone::Neutral;
  }

  // 5. P3_alergia_alcool: "A álcool? Não, não tenho, não." (~2.2s)
  if (LineStr.Contains(TEXT("alergia_alcool"))) {
    if (SpeechTime < 0.9f) {
      // "A álcool?"
      return EPatientEmotionTone::Confused;
    }
    // "Não, não tenho, não."
    return EPatientEmotionTone::Neutral;
  }

  // 6. P3_alergia_completa: "Olha, que eu saiba, não. Já passaram álcool..." (~5.4s)
  if (LineStr.Contains(TEXT("alergia_completa"))) {
    if (SpeechTime < 1.4f) {
      bOutCognitiveGlance = true;
      return EPatientEmotionTone::Thinking;
    }
    return EPatientEmotionTone::Neutral;
  }

  // 7. P4_coleta_vacuo: "Já fiz, sim. Foi no ano passado. Mas, vou ser sincero... não gosto muito de agulha, não." (~5.9s)
  if (LineStr.Contains(TEXT("coleta_vacuo")) || LineStr.Contains(TEXT("vacuo"))) {
    if (SpeechTime < 2.4f) {
      // "Já fiz, sim. Foi no ano passado."
      return EPatientEmotionTone::Neutral; // Calmo, cooperativo
    }
    if (SpeechTime < 3.8f) {
      // "Mas, vou ser sincero..."
      bOutCognitiveGlance = true; // Desvio sincero de olhar antes de confessar
      return EPatientEmotionTone::Thinking;
    }
    // "...não gosto muito de agulha, não."
    return EPatientEmotionTone::Anxious; // Apreensão, preocupação com agulha
  }

  // 8. P4_explicacao_ok: "Ah, entendi. Obrigado por explicar, viu? Assim eu fico mais tranquilo." (~4.9s)
  if (LineStr.Contains(TEXT("explicacao_ok"))) {
    if (SpeechTime < 1.6f) {
      // "Ah, entendi."
      return EPatientEmotionTone::Neutral; // Atento
    }
    // "Obrigado por explicar, viu? Assim eu fico mais tranquilo."
    return EPatientEmotionTone::Relieved; // Agradecido e aliviado, sorriso cordial
  }

  // 9. P5_sem_consentimento: "Opa, opa, calma aí! Ninguém me perguntou nada ainda." (~3.1s)
  if (LineStr.Contains(TEXT("sem_consentimento"))) {
    if (SpeechTime < 1.5f) {
      // "Opa, opa, calma aí!"
      return EPatientEmotionTone::Defensive; // Sobressalto, olhos arregalados, cabeça recua
    }
    // "Ninguém me perguntou nada ainda."
    return EPatientEmotionTone::Confused; // Reprovação firme, franzimento de testa
  }

  // 10. P6_sem_verificacao: "Ué... mas não precisa saber se eu tô em jejum, não?" (~3.2s)
  if (LineStr.Contains(TEXT("sem_verificacao"))) {
    if (SpeechTime < 1.0f) {
      // "Ué..."
      bOutCognitiveGlance = true;
      return EPatientEmotionTone::Confused;
    }
    // "mas não precisa saber se eu tô em jejum, não?"
    return EPatientEmotionTone::Confused; // Estranhamento inquisitivo contínuo
  }

  // 11. P6_medicamentos: "Tomo um remédio pra pressão, de manhã... a losartana. Mas hoje ainda não tomei." (~5.8s)
  if (LineStr.Contains(TEXT("medicamentos"))) {
    if (SpeechTime >= 2.0f && SpeechTime < 3.3f) {
      // "...a losartana." (Buscando na memória o nome do fármaco)
      bOutCognitiveGlance = true;
      return EPatientEmotionTone::Thinking;
    }
    return EPatientEmotionTone::Neutral;
  }

  // 12. P2_pulseira / P3_procedimento_padrao / P5_consentimento: falas receptivas/positivas
  if (LineStr.Contains(TEXT("pulseira")) || LineStr.Contains(TEXT("procedimento_padrao")) || LineStr.Contains(TEXT("consentimento"))) {
    return EPatientEmotionTone::Relieved;
  }

  // Fallback padrão: detecção global pelo texto/id
  return DetectEmotionFromLine(LineId, LineText);
}

void UPatientLookAtComponent::SetEmotionTone(EPatientEmotionTone NewTone, float Duration) {
  CurrentEmotionTone = NewTone;
  EmotionToneDuration = Duration;
}

void UPatientLookAtComponent::Blink() {
  if (BlinkTime < 0.0f) {
    BlinkTime = 0.0f;
  }
}

void UPatientLookAtComponent::UpdateFace(float DeltaTime, bool bSpeaking,
                                         float Speech) {
  USkeletalMeshComponent *TargetFace =
      FaceMesh.IsValid() ? FaceMesh.Get() : Mesh.Get();
  if (!TargetFace) {
    return;
  }
  const float Now = GetWorld()->GetTimeSeconds();

  // Disparo de piscada orgânica no início de uma fala (humanos quase sempre
  // piscam ao começar uma oração)
  if (bSpeaking && !bWasSpeaking && BlinkTime < 0.0f) {
    Blink();
  }
  bWasSpeaking = bSpeaking;

  // Piscada: fecha em 70 ms, segura 30 ms e abre em 130 ms; às vezes pisca duas
  // vezes
  constexpr float CloseTime = 0.07f, HoldTime = 0.03f, OpenTime = 0.13f;
  if (BlinkTime < 0.0f && Now >= NextBlink) {
    Blink();
  }
  float BlinkWeight = 0.0f;
  if (BlinkTime >= 0.0f) {
    BlinkTime += DeltaTime;
    if (BlinkTime < CloseTime) {
      BlinkWeight = BlinkTime / CloseTime;
    } else if (BlinkTime < CloseTime + HoldTime) {
      BlinkWeight = 1.0f;
    } else if (BlinkTime < CloseTime + HoldTime + OpenTime) {
      BlinkWeight = 1.0f - (BlinkTime - CloseTime - HoldTime) / OpenTime;
    } else {
      BlinkTime = -1.0f;
      if (!bDoubleBlink && FMath::FRand() < 0.15f) {
        bDoubleBlink = true;
        NextBlink = Now + 0.12f;
      } else {
        bDoubleBlink = false;
        const float IntervalMin =
            bSpeaking ? BlinkInterval.X * 0.70f : BlinkInterval.X;
        const float IntervalMax =
            bSpeaking ? BlinkInterval.Y * 0.85f : BlinkInterval.Y;
        NextBlink = Now + FMath::FRandRange(IntervalMin, IntervalMax);
      }
    }
  }
  BlinkWeight = FMath::SmoothStep(0.0f, 1.0f, BlinkWeight);

  // Atividade de fala: transição suave entre estado de escuta e modo de
  // conversação ativa
  SpeechActivity = FMath::FInterpTo(SpeechActivity, bSpeaking ? 1.0f : 0.0f,
                                    DeltaTime, 5.0f);

  // Normalização do envelope de fala para o range coloquial natural (0.05 a 0.35)
  // Permite que picos de ênfase silábica atinjam o range completo 0.0..1.0
  const float NormSpeech = FMath::Clamp(Speech / 0.28f, 0.0f, 1.0f);
  const float SpeechInput = bSpeaking ? NormSpeech : 0.0f;
  SpeechPeak = FMath::Max(SpeechPeak - DeltaTime * 2.8f, SpeechInput);

  // Ciclo de respiração e micro-movimentos orgânicos (o paciente está vivo e
  // respira o tempo todo)
  const float BreathCycle = FMath::Sin(Now * 1.5f);
  const float BreathMicroSmile = 0.015f * BreathCycle;
  const float BreathMicroConcern = 0.02f * FMath::Sin(Now * 1.5f + 0.8f);

  // Variações de atenção e pensamento a cada 3 a 5 segundos (elimina o efeito
  // de manequim no repouso)
  const float ThoughtWave =
      FMath::Sin(Now * 0.43f) * FMath::Cos(Now * 0.27f + 1.2f);
  const float IdleAttentiveLift =
      FMath::Clamp(ThoughtWave * 0.15f, 0.0f, 0.20f);
  const float IdleConcernShift = ThoughtWave * 0.08f;
  const float IdleSmileShift = ThoughtWave * 0.03f;

  // Saudação inicial ao ser abordado:
  // - Sobe nos primeiros 0.6s, mantém sustentado até 2.0s, e transiciona
  // suavemente para o BaseSmile em 3.5s
  float Greeting = 0.0f;
  if (GreetTime >= 0.0f) {
    GreetTime += DeltaTime;
    if (GreetTime < 0.6f) {
      Greeting = GreetTime / 0.6f;
    } else if (GreetTime < 2.0f) {
      Greeting = 1.0f;
    } else if (GreetTime < 3.5f) {
      Greeting = 1.0f - (GreetTime - 2.0f) / 1.5f;
    } else {
      Greeting = 0.0f;
    }
  }

  // Gestão do tom emocional:
  // Se houver override por Blueprint com duração fixa (EmotionToneDuration > 0.0f):
  if (EmotionToneDuration > 0.0f) {
    EmotionToneDuration -= DeltaTime;
    if (EmotionToneDuration <= 0.0f) {
      CurrentEmotionTone = EPatientEmotionTone::Neutral;
    }
  } else {
    // Avaliação contínua multi-fase guiada pelo timestamp da fala atual
    bool bCognitiveGlanceThisFrame = false;
    if (bSpeaking && Voice.IsValid()) {
      const FName CurLineId = Voice->GetCurrentLine();
      const FString CurLineText = Voice->GetLineText(CurLineId).ToString();
      const float SpeechTime = Voice->GetSpeechTime();

      CurrentEmotionTone = GetEmotionToneForLineAtTime(CurLineId, CurLineText, SpeechTime, bCognitiveGlanceThisFrame);
    } else {
      CurrentEmotionTone = EPatientEmotionTone::Neutral;
    }

    // Pisca organicamente ao entrar em desvio de olhar cognitivo (pensamento/hesitação)
    static bool bPrevGlance = false;
    if (bCognitiveGlanceThisFrame && !bPrevGlance && BlinkTime < 0.0f) {
      Blink();
    }
    bPrevGlance = bCognitiveGlanceThisFrame;
    bCognitiveGlance = bCognitiveGlanceThisFrame;
  }

  // Notificação e log em tempo real quando o tom emocional ou estado de fala muda
  static EPatientEmotionTone PrevLoggedTone = EPatientEmotionTone::Neutral;
  static bool bPrevLoggedGlance = false;
  static bool bPrevLoggedSpeaking = false;
  if (CurrentEmotionTone != PrevLoggedTone || bCognitiveGlance != bPrevLoggedGlance || bSpeaking != bPrevLoggedSpeaking) {
    PrevLoggedTone = CurrentEmotionTone;
    bPrevLoggedGlance = bCognitiveGlance;
    bPrevLoggedSpeaking = bSpeaking;
    static const TCHAR *ToneNames[] = {TEXT("Neutro"), TEXT("Confuso (Incerteza)"), TEXT("Pensativo (Reflexivo)"), TEXT("Ansioso (Apreensivo)"), TEXT("Defensivo (Alerta)"), TEXT("Aliviado (Tranquilo)")};
    const int32 ToneIdx = static_cast<int32>(CurrentEmotionTone);
    const TCHAR *ToneStr = (ToneIdx >= 0 && ToneIdx < 6) ? ToneNames[ToneIdx] : TEXT("Desconhecido");
    const FName CurLineId = (Voice.IsValid() && bSpeaking) ? Voice->GetCurrentLine() : NAME_None;
    const float SpeechTime = (Voice.IsValid() && bSpeaking) ? Voice->GetSpeechTime() : 0.0f;
    if (bSpeaking) {
      UE_LOG(LogTemp, Warning, TEXT("[PatientLookAt] Fala: '%s' (%.2fs) | Tom: %s | Glance: %s"),
             *CurLineId.ToString(), SpeechTime, ToneStr, bCognitiveGlance ? TEXT("SIM (Desvio Cognitivo)") : TEXT("NAO"));
      if (GEngine) {
        GEngine->AddOnScreenDebugMessage(7891, 2.5f, FColor::Cyan,
                                         FString::Printf(TEXT("[Emanuel] Fala: %s (%.1fs) | Tom: %s%s"),
                                                         *CurLineId.ToString(), SpeechTime, ToneStr,
                                                         bCognitiveGlance ? TEXT(" [Olhar Desviado]") : TEXT("")));
      }
    }
  }

  // Modificadores anatômicos (FACS) guiados pelo tom emocional da fala
  float EmotionSmile = 0.0f;
  float EmotionBrowUp = 0.0f;
  float EmotionBrowDown = 0.0f;
  float EmotionBrowInnerUp = 0.0f;
  float EmotionNoseWrinkle = 0.0f;
  float EmotionChinRaise = 0.0f;
  float EmotionCheekCompress = 0.0f;
  float EmotionSquint = 0.0f;
  float TargetEyeWide = 0.0f;
  float TargetQuizzicalAsym = 0.0f;
  float TargetHeadRoll = 0.0f;
  float TargetHeadPitch = 0.0f;

  switch (CurrentEmotionTone) {
  case EPatientEmotionTone::Confused:
    // TOM CONFUSO / INCERTEZA / ESTRANHAMENTO:
    // Rosto enrugado na testa (BrowDown 0.85), dorso nasal enrugado (NoseWrinkle 0.78),
    // sobrancelhas arqueadas inquisitivas (Quizzical Asym 0.75), queixo tenso de dúvida e head tilt
    // Squint sutil (0.14) mantém os olhos abertos e relaxados, sem fechar em fresta
    EmotionSmile = -0.30f;
    EmotionBrowDown = 0.85f;
    EmotionBrowInnerUp = 0.65f;
    EmotionNoseWrinkle = 0.78f;
    EmotionChinRaise = 0.25f;
    EmotionSquint = 0.14f;
    TargetQuizzicalAsym = 0.75f;
    TargetHeadRoll = 3.6f;
    TargetHeadPitch = 1.8f;
    break;

  case EPatientEmotionTone::Thinking:
    // TOM PENSATIVO / REFLEXIVO / HESITANTE ("Hum...", "Mas vou ser sincero..."):
    EmotionSmile = -0.05f;
    EmotionBrowDown = 0.45f;
    EmotionBrowInnerUp = 0.55f;
    EmotionNoseWrinkle = 0.25f;
    EmotionChinRaise = 0.20f;
    EmotionCheekCompress = 0.20f;
    EmotionSquint = 0.10f;
    TargetQuizzicalAsym = 0.40f;
    TargetHeadRoll = 2.4f;
    TargetHeadPitch = 1.4f;
    break;

  case EPatientEmotionTone::Anxious:
    // TOM ANSIOSO / APREENSIVO COM AGULHA:
    // Elevação acentuada das sobrancelhas mediais (AU1 0.82), olhar apreensivo
    EmotionBrowInnerUp = 0.82f;
    EmotionBrowDown = 0.35f;
    EmotionSmile = 0.05f;
    EmotionSquint = 0.10f;
    EmotionChinRaise = 0.18f;
    EmotionCheekCompress = 0.15f;
    TargetHeadPitch = -2.0f;
    break;

  case EPatientEmotionTone::Defensive:
    // TOM ALERTA / DEFENSIVO ("Opa, calma aí!"):
    EmotionSmile = -0.40f;
    EmotionBrowUp = 0.75f;
    EmotionBrowInnerUp = 0.75f;
    EmotionNoseWrinkle = 0.65f;
    EmotionChinRaise = 0.25f;
    TargetEyeWide = 0.70f;
    TargetHeadPitch = -3.5f;
    break;

  case EPatientEmotionTone::Relieved:
    // TOM ALIVIADO / TRANQUILO / ACOLHEDOR:
    EmotionSmile = 0.38f;
    EmotionBrowDown = -0.35f;
    EmotionBrowUp = 0.25f;
    EmotionSquint = 0.06f;
    TargetQuizzicalAsym = 0.0f;
    TargetHeadRoll = 0.0f;
    TargetHeadPitch = 0.0f;
    break;

  case EPatientEmotionTone::Neutral:
  default:
    break;
  }

  QuizzicalAsym = FMath::FInterpTo(QuizzicalAsym, TargetQuizzicalAsym, DeltaTime, 7.0f);
  EmotionHeadRoll = FMath::FInterpTo(EmotionHeadRoll, TargetHeadRoll, DeltaTime, 5.5f);
  EmotionHeadPitch = FMath::FInterpTo(EmotionHeadPitch, TargetHeadPitch, DeltaTime, 5.5f);

  // Tratamento de expressão forçada / clínica como baseline emocional (não congela a musculatura)
  float ForcedSmile = 0.0f;
  float ForcedBrowUp = 0.0f;
  float ForcedBrowDown = 0.0f;
  if (ExpressionTime > 0.0f) {
    ExpressionTime -= DeltaTime;
    const float BlendIn = FMath::Clamp(ExpressionTime / 0.35f, 0.0f, 1.0f);
    ForcedSmile = ForcedExpression.X * BlendIn;
    ForcedBrowUp = ForcedExpression.Y * BlendIn;
    ForcedBrowDown = ForcedExpression.Z * BlendIn;
  }

  // 1. SORRISO E BOCHECHAS (Smile / CheekRaiser):
  // - Estado normal: repouso sutil e natural, com acolhimento educado ao cumprimentar
  // - Falando: leve flexão e modulação de simpatia conversacional
  const float BaseSmileCombined = FMath::Max(
      Engagement * (BaseSmile + IdleSmileShift) + BreathMicroSmile + GreetingSmile * Greeting,
      ForcedSmile);
  const float SpeechSmileMod = 0.12f * NormSpeech + 0.08f * SpeechPeak;
  float WantedSmile =
      FMath::Clamp(BaseSmileCombined + EmotionSmile + SpeechActivity * SpeechSmileMod, 0.0f, 0.40f);

  // 2. SOBRANCELHAS ERGUIDAS (BrowUp):
  // - Prosódia conversacional viva nos picos silábicos e ênfase da fala (AU1 + AU2)
  // - Elevação expressiva (0.35 a 0.55) que acompanha o ritmo da resposta do paciente
  const float TargetBaseBrowUp = FMath::Max(IdleAttentiveLift, FMath::Max(0.42f * Greeting, ForcedBrowUp));
  const float SpeechBrowUp = 0.28f * SpeechActivity +
                             (SpeechBrowRaise * 0.70f) * SpeechPeak +
                             0.10f * FMath::Sin(Now * 4.2f) * SpeechActivity;
  float WantedBrowUp =
      FMath::Clamp(FMath::Max(TargetBaseBrowUp, SpeechBrowUp + EmotionBrowUp), 0.0f, 0.75f);

  // 3. PREOCUPAÇÃO / CONCENTRAÇÃO / ENRUGAMENTO (BrowDown):
  // - Estado normal: leve concentração médica de fundo
  // - Em tom confuso/incerteza: franzimento acentuado (BrowDown elevado)
  // - Ao sorrir ou falar com ênfase: o músculo corrugador relaxa organicamente (exceto em confusão/defensivo)
  const float TargetBaseBrowDown = FMath::Max(
      BaseConcern + BreathMicroConcern + IdleConcernShift + EmotionBrowDown,
      ForcedBrowDown);
  const float ConcernSpeakingReliefFactor = (CurrentEmotionTone == EPatientEmotionTone::Confused || CurrentEmotionTone == EPatientEmotionTone::Defensive) ? 0.0f : 1.0f;
  const float SpeakingConcernRelief = 0.16f * SpeechPeak * (TargetBaseBrowDown < 0.2f ? 1.0f : 0.3f) * ConcernSpeakingReliefFactor;
  const float SmileConcernRelief = 0.28f * WantedSmile;
  float WantedBrowDown = FMath::Clamp(
      (TargetBaseBrowDown - SpeakingConcernRelief - SmileConcernRelief) *
          (1.0f - 0.35f * Greeting),
      0.0f, 0.95f);

  Smile = FMath::FInterpTo(Smile, WantedSmile, DeltaTime, 6.0f);
  BrowUp = FMath::FInterpTo(BrowUp, WantedBrowUp, DeltaTime, 8.5f);
  BrowDown = FMath::FInterpTo(BrowDown, WantedBrowDown, DeltaTime, 7.5f);

  // 4. CONTRAÇÃO OCULAR / SQUINT (AU6 Cheek Raiser + AU7 Lid Tightener):
  // - Tônus de atenção vivo de fundo (sutil, mantém o olhar vivo, focado e relaxado)
  const float BaseAttentiveSquint =
      Engagement * (0.04f + IdleAttentiveLift * 0.12f);
  // - Sorriso Duchenne autêntico nos cantos dos olhos
  const float SmileDuchenneSquint = Smile * 0.20f;
  // - Expressividade dinâmica de fala (a musculatura periocular flexiona com suavidade)
  const float SpeechSquint = 0.04f * SpeechActivity + 0.06f * SpeechPeak;
  // - Concentração / preocupação clínica
  const float ConcernSquint = BrowDown * 0.12f;

  // Limite estrito de 0.28: impede que os olhos se fechem em fresta, mantendo a abertura natural e relaxada
  const float WantedSquint = FMath::Clamp(
      BaseAttentiveSquint + SmileDuchenneSquint + SpeechSquint + ConcernSquint + EmotionSquint,
      0.0f, 0.28f);
  Squint = FMath::FInterpTo(Squint, WantedSquint, DeltaTime, 7.0f);

  // 5. ATUALIZAÇÃO DAS REAÇÕES CLÍNICAS (DOR, PREOCUPAÇÃO, HESITAÇÃO)
  if (ClinicalReactionTime > 0.0f) {
    ClinicalReactionTime -= DeltaTime;
  } else {
    ForcedPain = FMath::FInterpTo(ForcedPain, 0.0f, DeltaTime, 3.0f);
    ForcedConcern = FMath::FInterpTo(ForcedConcern, 0.0f, DeltaTime, 3.0f);
    ForcedHesitation =
        FMath::FInterpTo(ForcedHesitation, 0.0f, DeltaTime, 3.0f);
  }

  // 6. SOBRANCELHA MEDIAL / BROW INNER UP (AU1 Frontalis pars medialis):
  // - Elevação da ponta interna: empatia, sinceridade conversacional, atenção ou preocupação
  const float IdleBrowInnerUp =
      0.45f * TargetBaseBrowDown + 0.30f * IdleAttentiveLift;
  const float SpeechBrowInnerUp =
      0.22f * SpeechActivity + 0.28f * SpeechPeak + 0.08f * FMath::Sin(Now * 3.8f + 0.5f) * SpeechActivity;
  const float ClinicalBrowInnerUp = 0.85f * ForcedConcern + 0.45f * ForcedPain;
  const float WantedBrowInnerUp = FMath::Clamp(
      FMath::Max(IdleBrowInnerUp, SpeechBrowInnerUp) + EmotionBrowInnerUp + ClinicalBrowInnerUp,
      0.0f, 0.85f);

  // 7. COMISSURA LABIAL / MOUTH FROWN (AU15 Depressor anguli oris):
  // - Rebaixamento dos cantos da boca: tristeza, dor, desânimo ou incerteza
  const float FrownSmileInhibition =
      FMath::Clamp(1.0f - WantedSmile * 2.2f, 0.0f, 1.0f);
  const float ClinicalFrown =
      (0.65f * ForcedPain + 0.45f * ForcedConcern) * FrownSmileInhibition;
  const float ForcedBrowDownFrown =
      (ExpressionTime > 0.0f && ForcedExpression.Z > 0.35f)
          ? (ForcedExpression.Z - 0.35f) * 0.50f
          : 0.0f;
  const float WantedMouthFrown =
      FMath::Clamp(ClinicalFrown + ForcedBrowDownFrown, 0.0f, 0.80f);

  // 8. ENRUGAMENTO NASAL / NOSE WRINKLE (AU9 Nasalis pars transversa &
  // Procerus):
  // - Contração de incerteza, dúvida, aversão ou dor
  const float ClinicalNoseWrinkle = 0.85f * ForcedPain;
  const float CorrugatorNoseSynergy =
      (WantedBrowDown > 0.40f) ? (WantedBrowDown - 0.40f) * 0.40f : 0.0f;
  const float WantedNoseWrinkle =
      FMath::Clamp(ClinicalNoseWrinkle + CorrugatorNoseSynergy + EmotionNoseWrinkle, 0.0f, 0.90f);

  // 9. ELEVAÇÃO DO QUEIXO / CHIN RAISE (AU17 Mentalis):
  // - Enrugamento do queixo e projeção do lábio inferior: dúvida, hesitação, contenção emocional moderada
  const float ClinicalChinRaise =
      0.60f * ForcedHesitation + 0.20f * ForcedConcern;
  const float IdleThoughtChin =
      (ThoughtWave < -0.15f) ? (-ThoughtWave - 0.15f) * 0.20f : 0.0f;
  const float SpeechChinRaise = 0.10f * SpeechActivity + 0.08f * SpeechPeak;
  const float WantedChinRaise = FMath::Clamp(
      ClinicalChinRaise + IdleThoughtChin + SpeechChinRaise + EmotionChinRaise, 0.0f, 0.50f);

  // 10. COMPRESSÃO DAS BOCHECHAS E ELEVAÇÃO MALAR (AU6 CheekRaiser + AU14 Buccinator):
  // - Tônus bucal ativo: sustentação do volume orofacial na fala, modíolo no
  // sorriso e tensão na hesitação
  const float SpeechCheekCompress = 0.12f * SpeechActivity + 0.12f * SpeechPeak;
  const float ClinicalCheekCompress =
      0.35f * ForcedHesitation + 0.20f * ForcedPain;
  const float SmileCheekCompress = 0.25f * WantedSmile;
  const float WantedCheekCompress = FMath::Clamp(
      SpeechCheekCompress + ClinicalCheekCompress + SmileCheekCompress, 0.0f,
      0.40f);

  BrowInnerUp =
      FMath::FInterpTo(BrowInnerUp, WantedBrowInnerUp, DeltaTime, 8.0f);
  MouthFrown = FMath::FInterpTo(MouthFrown, WantedMouthFrown, DeltaTime, 5.0f);
  NoseWrinkle =
      FMath::FInterpTo(NoseWrinkle, WantedNoseWrinkle, DeltaTime, 9.0f);
  ChinRaise = FMath::FInterpTo(ChinRaise, WantedChinRaise, DeltaTime, 7.5f);
  CheekCompress =
      FMath::FInterpTo(CheekCompress, WantedCheekCompress, DeltaTime, 7.0f);
  EyeWide = FMath::FInterpTo(EyeWide, TargetEyeWide, DeltaTime, 8.0f);

  // 11. GAZE-EYELID SYNERGY (Inervação óculo-palpebral fisiológica de Hering):
  // Quando os olhos olham para baixo (NormPitch < 0), a pálpebra superior desce
  // suavemente para acompanhar a córnea sem cobrir a pupila em excesso
  float GazeLidFollow = 0.0f;
  if (const UPatientAnimInstance *Instance = AnimInstance.Get()) {
    const float SafeMaxPitch = FMath::Max(MaxEyePitch, 1.0f);
    const float NormPitch =
        FMath::Clamp(Instance->EyePitch / SafeMaxPitch, -1.0f, 1.0f);
    if (NormPitch < 0.0f) {
      GazeLidFollow = -NormPitch * 0.12f;
    }
  }
  const float EffectiveBlink =
      FMath::Clamp(BlinkWeight + GazeLidFollow, 0.0f, 1.0f);

  SetFaceValue(
      TargetFace,
      {BlinkMorph, TEXT("eyeBlinkL"), TEXT("eyeBlinkR"), TEXT("eye_blink_L"),
       TEXT("eye_blink_R"), TEXT("head_wm1_blink_L"), TEXT("head_wm1_blink_R"),
       TEXT("EyeBlinkLeft"), TEXT("EyeBlinkRight"),
       TEXT("CTRL_expressions.eyeBlinkL"), TEXT("CTRL_expressions.eyeBlinkR"),
       TEXT("CTRL_expressions_eyeBlinkL"), TEXT("CTRL_expressions_eyeBlinkR"),
       TEXT("CTRL_L_eye_blink.ty"), TEXT("CTRL_R_eye_blink.ty"),
       TEXT("CTRL_L_eye_blink_ty"), TEXT("CTRL_R_eye_blink_ty"),
       TEXT("CTRL_L_eye_blink"), TEXT("CTRL_R_eye_blink"),
       TEXT("head_lod0_mesh__eye_blink_L"), TEXT("head_lod0_mesh__eye_blink_R"),
       TEXT("cartilage_lod0_mesh__eye_blink_L"),
       TEXT("cartilage_lod0_mesh__eye_blink_R")},
      EffectiveBlink);

  const float OuterBrowL =
      FMath::Clamp(BrowUp * 1.10f + QuizzicalAsym * 0.65f, 0.0f, 1.0f);
  const float OuterBrowR =
      FMath::Clamp(BrowUp * 0.90f - QuizzicalAsym * 0.45f, 0.0f, 1.0f);
  SetFaceValue(
      TargetFace,
      {BrowUpMorph, TEXT("browRaiseOuterL"), TEXT("brow_raiseOuter_left"),
       TEXT("brow_raise_L"), TEXT("head_wm1_browsRaiseOuter_L"),
       TEXT("BrowOuterUpLeft"),
       TEXT("CTRL_expressions.browRaiseOuterL"),
       TEXT("CTRL_expressions_browRaiseOuterL"),
       TEXT("CTRL_L_brow_raiseOut.ty"),
       TEXT("CTRL_L_brow_raiseOut_ty"), TEXT("CTRL_L_brow_raiseOut"),
       TEXT("head_lod0_mesh__brow_raiseOuter_left")},
      OuterBrowL);
  SetFaceValue(
      TargetFace,
      {BrowUpMorph, TEXT("browRaiseOuterR"), TEXT("brow_raiseOuter_right"),
       TEXT("brow_raise_R"), TEXT("head_wm1_browsRaiseOuter_R"),
       TEXT("BrowOuterUpRight"),
       TEXT("CTRL_expressions.browRaiseOuterR"),
       TEXT("CTRL_expressions_browRaiseOuterR"),
       TEXT("CTRL_R_brow_raiseOut.ty"),
       TEXT("CTRL_R_brow_raiseOut_ty"), TEXT("CTRL_R_brow_raiseOut"),
       TEXT("head_lod0_mesh__brow_raiseOuter_right")},
      OuterBrowR);

  const float BrowDownL =
      FMath::Clamp(BrowDown - QuizzicalAsym * 0.30f, 0.0f, 1.0f);
  const float BrowDownR =
      FMath::Clamp(BrowDown + QuizzicalAsym * 0.30f, 0.0f, 1.0f);

  SetFaceValue(TargetFace,
               {BrowDownMorph, TEXT("browDownL"), TEXT("brow_down_L"),
                TEXT("head_wm2_browsDown_L"), TEXT("BrowDownLeft"),
                TEXT("CTRL_expressions.browDownL"), TEXT("CTRL_expressions.browLateralL"),
                TEXT("CTRL_expressions_browDownL"), TEXT("CTRL_expressions_BrowDownL"),
                TEXT("CTRL_expressions_browLateralL"), TEXT("CTRL_expressions_BrowLateralL"),
                TEXT("CTRL_L_brow_down.ty"), TEXT("CTRL_L_brow_lateral.ty"),
                TEXT("CTRL_L_brow_down_ty"), TEXT("CTRL_L_brow_down"),
                TEXT("CTRL_L_brow_lateral_tx"), TEXT("head_lod0_mesh__brow_down_L"),
                TEXT("head_lod0_mesh__brow_lateral_L"),
                TEXT("head_lod0_mesh__Bdown_Blateral__browLower_L")},
               BrowDownL);

  SetFaceValue(TargetFace,
               {BrowDownMorph, TEXT("browDownR"), TEXT("brow_down_R"),
                TEXT("head_wm2_browsDown_R"), TEXT("BrowDownRight"),
                TEXT("CTRL_expressions.browDownR"), TEXT("CTRL_expressions.browLateralR"),
                TEXT("CTRL_expressions_browDownR"), TEXT("CTRL_expressions_BrowDownR"),
                TEXT("CTRL_expressions_browLateralR"), TEXT("CTRL_expressions_BrowLateralR"),
                TEXT("CTRL_R_brow_down.ty"), TEXT("CTRL_R_brow_lateral.ty"),
                TEXT("CTRL_R_brow_down_ty"), TEXT("CTRL_R_brow_down"),
                TEXT("CTRL_R_brow_lateral_tx"), TEXT("head_lod0_mesh__brow_down_R"),
                TEXT("head_lod0_mesh__brow_lateral_R"),
                TEXT("head_lod0_mesh__Bdown_Blateral__browLower_R")},
               BrowDownR);

  SetFaceValue(
      TargetFace,
      {SmileMorph, TEXT("mouthCornerPullL"), TEXT("mouthCornerPullR"),
       TEXT("mouth_cornerPull_left"), TEXT("mouth_cornerPull_right"),
       TEXT("head_wm3_smile_L"), TEXT("head_wm3_smile_R"),
       TEXT("MouthSmileLeft"), TEXT("MouthSmileRight"),
       TEXT("CTRL_expressions.mouthCornerPullL"),
       TEXT("CTRL_expressions.mouthCornerPullR"),
       TEXT("CTRL_expressions.mouthSmileL"),
       TEXT("CTRL_expressions.mouthSmileR"),
       TEXT("CTRL_expressions_mouthSmileL"),
       TEXT("CTRL_expressions_mouthSmileR"),
       TEXT("CTRL_expressions_mouthCornerPullL"),
       TEXT("CTRL_expressions_mouthCornerPullR"),
       TEXT("CTRL_L_mouth_cornerPull.ty"), TEXT("CTRL_R_mouth_cornerPull.ty"),
       TEXT("CTRL_L_mouth_cornerPull_ty"), TEXT("CTRL_R_mouth_cornerPull_ty"),
       TEXT("CTRL_L_mouth_cornerPull"), TEXT("CTRL_R_mouth_cornerPull"),
       TEXT("head_lod0_mesh__mouth_cornerPull_left"),
       TEXT("head_lod0_mesh__mouth_cornerPull_right")},
      Smile);

  SetFaceValue(TargetFace,
               {SquintMorph, TEXT("eyeSquintInnerL"), TEXT("eyeSquintInnerR"),
                TEXT("eye_squintInner_L"), TEXT("eye_squintInner_R"),
                TEXT("head_wm1_squintInner_L"), TEXT("head_wm1_squintInner_R"),
                TEXT("EyeSquintLeft"), TEXT("EyeSquintRight"),
                TEXT("CTRL_expressions.eyeSquintInnerL"),
                TEXT("CTRL_expressions.eyeSquintInnerR"),
                TEXT("CTRL_expressions_eyeSquintInnerL"),
                TEXT("CTRL_expressions_eyeSquintInnerR"),
                TEXT("CTRL_L_eye_squintInner.ty"),
                TEXT("CTRL_R_eye_squintInner.ty"),
                TEXT("CTRL_L_eye_squintInner_ty"),
                TEXT("CTRL_R_eye_squintInner_ty"),
                TEXT("CTRL_L_eye_squintInner"), TEXT("CTRL_R_eye_squintInner"),
                TEXT("head_lod0_mesh__eye_squintInner_L"),
                TEXT("head_lod0_mesh__eye_squintInner_R")},
               Squint);

  const float InnerBrowL =
      FMath::Clamp(BrowInnerUp * 1.10f + QuizzicalAsym * 0.35f, 0.0f, 1.0f);
  const float InnerBrowR =
      FMath::Clamp(BrowInnerUp * 0.90f - QuizzicalAsym * 0.20f, 0.0f, 1.0f);
  SetFaceValue(
      TargetFace,
      {BrowInnerUpMorph, TEXT("browRaiseInL"), TEXT("brow_raiseIn_L"),
       TEXT("head_wm1_browsRaiseInner_L"), TEXT("BrowInnerUp"),
       TEXT("CTRL_expressions.browRaiseInL"),
       TEXT("CTRL_expressions_browRaiseInL"),
       TEXT("CTRL_L_brow_raiseIn.ty"),
       TEXT("CTRL_L_brow_raiseIn_ty"),
       TEXT("CTRL_L_brow_raiseIn"), TEXT("head_lod0_mesh__brow_raiseIn_L"),
       TEXT("head_lod0_mesh__BraiseIn_Bdown__browInnerRaise_L")},
      InnerBrowL);
  SetFaceValue(
      TargetFace,
      {BrowInnerUpMorph, TEXT("browRaiseInR"), TEXT("brow_raiseIn_R"),
       TEXT("head_wm1_browsRaiseInner_R"), TEXT("BrowInnerUp"),
       TEXT("CTRL_expressions.browRaiseInR"),
       TEXT("CTRL_expressions_browRaiseInR"),
       TEXT("CTRL_R_brow_raiseIn.ty"),
       TEXT("CTRL_R_brow_raiseIn_ty"),
       TEXT("CTRL_R_brow_raiseIn"), TEXT("head_lod0_mesh__brow_raiseIn_R"),
       TEXT("head_lod0_mesh__BraiseIn_Bdown__browInnerRaise_R")},
      InnerBrowR);

  SetFaceValue(TargetFace,
               {MouthFrownMorph, TEXT("mouthCornerDepressL"),
                TEXT("mouthCornerDepressR"), TEXT("mouth_cornerDepress_L"),
                TEXT("mouth_cornerDepress_R"), TEXT("MouthFrownLeft"),
                TEXT("MouthFrownRight"),
                TEXT("CTRL_expressions.mouthCornerDepressL"),
                TEXT("CTRL_expressions.mouthCornerDepressR"),
                TEXT("CTRL_expressions.mouthCornerDownL"),
                TEXT("CTRL_expressions.mouthCornerDownR"),
                TEXT("CTRL_expressions_mouthFrownL"),
                TEXT("CTRL_expressions_mouthFrownR"),
                TEXT("CTRL_expressions_mouthCornerDepressL"),
                TEXT("CTRL_expressions_mouthCornerDepressR"),
                TEXT("CTRL_L_mouth_cornerDepress.ty"),
                TEXT("CTRL_R_mouth_cornerDepress.ty"),
                TEXT("CTRL_L_mouth_cornerDepress_ty"),
                TEXT("CTRL_R_mouth_cornerDepress_ty"),
                TEXT("CTRL_L_mouth_cornerDepress"),
                TEXT("CTRL_R_mouth_cornerDepress"),
                TEXT("head_lod0_mesh__mouth_cornerDepress_L"),
                TEXT("head_lod0_mesh__mouth_cornerDepress_R")},
               MouthFrown);

  SetFaceValue(
      TargetFace,
      {NoseWrinkleMorph, TEXT("noseWrinklerL"), TEXT("noseWrinklerR"),
       TEXT("nose_wrinkle_left"), TEXT("nose_wrinkle_right"),
       TEXT("NoseSneerLeft"), TEXT("NoseSneerRight"),
       TEXT("CTRL_expressions.noseWrinkleL"),
       TEXT("CTRL_expressions.noseWrinkleR"),
       TEXT("CTRL_expressions.noseWrinkleUpperL"),
       TEXT("CTRL_expressions.noseWrinkleUpperR"),
       TEXT("CTRL_expressions_noseWrinkleL"),
       TEXT("CTRL_expressions_noseWrinkleR"),
       TEXT("CTRL_L_nose_wrinkleUpper.ty"), TEXT("CTRL_R_nose_wrinkleUpper.ty"),
       TEXT("CTRL_L_nose_wrinkleUpper_ty"), TEXT("CTRL_R_nose_wrinkleUpper_ty"),
       TEXT("CTRL_L_nose_wrinkleUpper"), TEXT("CTRL_R_nose_wrinkleUpper"),
       TEXT("head_lod0_mesh__nose_wrinkle_left"),
       TEXT("head_lod0_mesh__nose_wrinkle_right")},
      NoseWrinkle);

  SetFaceValue(TargetFace,
               {ChinRaiseMorph, TEXT("chinRaiseL"), TEXT("chinRaiseR"),
                TEXT("jaw_lowerChinRaise_L"), TEXT("jaw_lowerChinRaise_R"),
                TEXT("MouthShrugLower"), TEXT("MouthShrugUpper"),
                TEXT("CTRL_expressions.jawChinRaiseUL"),
                TEXT("CTRL_expressions.jawChinRaiseUR"),
                TEXT("CTRL_expressions.jawChinRaiseDL"),
                TEXT("CTRL_expressions.jawChinRaiseDR"),
                TEXT("CTRL_expressions.jawChinCompressL"),
                TEXT("CTRL_expressions.jawChinCompressR"),
                TEXT("CTRL_expressions_jawChinRaiseUL"),
                TEXT("CTRL_expressions_jawChinRaiseUR"),
                TEXT("CTRL_L_jaw_ChinRaiseU.ty"),
                TEXT("CTRL_R_jaw_ChinRaiseU.ty"),
                TEXT("CTRL_L_jaw_ChinRaiseD.ty"),
                TEXT("CTRL_R_jaw_ChinRaiseD.ty"),
                TEXT("CTRL_L_jaw_chinCompress.ty"),
                TEXT("CTRL_R_jaw_chinCompress.ty"),
                TEXT("CTRL_L_jaw_ChinRaiseU_ty"),
                TEXT("CTRL_R_jaw_ChinRaiseU_ty"), TEXT("CTRL_L_jaw_ChinRaiseU"),
                TEXT("CTRL_R_jaw_ChinRaiseU"),
                TEXT("head_lod0_mesh__jaw_lowerChinRaise_L"),
                TEXT("head_lod0_mesh__jaw_lowerChinRaise_R"),
                TEXT("head_lod0_mesh__jaw_chinCompress_L"),
                TEXT("head_lod0_mesh__jaw_chinCompress_R")},
               ChinRaise);

  SetFaceValue(
      TargetFace,
      {CheekCompressMorph, TEXT("eyeCheekRaiseL"), TEXT("eyeCheekRaiseR"),
       TEXT("eye_cheekRaise_L"), TEXT("eye_cheekRaise_R"),
       TEXT("CheekSquintLeft"), TEXT("CheekSquintRight"),
       TEXT("CTRL_expressions.eyeCheekRaiseL"),
       TEXT("CTRL_expressions.eyeCheekRaiseR"),
       TEXT("CTRL_expressions_eyeCheekRaiseL"),
       TEXT("CTRL_expressions_eyeCheekRaiseR"),
       TEXT("CTRL_L_eye_cheekRaise.ty"), TEXT("CTRL_R_eye_cheekRaise.ty"),
       TEXT("CTRL_L_eye_cheekRaise_ty"), TEXT("CTRL_R_eye_cheekRaise_ty"),
       TEXT("CTRL_L_eye_cheekRaise"), TEXT("CTRL_R_eye_cheekRaise"),
       TEXT("head_lod0_mesh__eye_cheekRaise_L"),
       TEXT("head_lod0_mesh__eye_cheekRaise_R")},
      CheekCompress);

  // 10b. Sulco Nasolabial e Modíolo / Dimple (esculpem a face na fala e simpatia)
  const float NasolabialVal = FMath::Clamp(
      0.45f * CheekCompress + 0.35f * Smile + 0.25f * SpeechActivity, 0.0f,
      0.85f);
  SetFaceValue(TargetFace,
               {TEXT("CTRL_expressions.noseNasolabialDeepenL"),
                TEXT("CTRL_expressions.noseNasolabialDeepenR"),
                TEXT("CTRL_expressions_noseNasolabialDeepenL"),
                TEXT("CTRL_expressions_noseNasolabialDeepenR"),
                TEXT("CTRL_L_nose_nasolabialDeepen.ty"),
                TEXT("CTRL_R_nose_nasolabialDeepen.ty"),
                TEXT("CTRL_L_nose_nasolabialDeepen_ty"),
                TEXT("CTRL_R_nose_nasolabialDeepen_ty"),
                TEXT("CTRL_L_nose_nasolabialDeepen"),
                TEXT("CTRL_R_nose_nasolabialDeepen"),
                TEXT("head_lod0_mesh__nose_nasolabialDeepen_left"),
                TEXT("head_lod0_mesh__nose_nasolabialDeepen_right"),
                TEXT("head_lod0_mesh__nose_nasolabialDeepener_L"),
                TEXT("head_lod0_mesh__nose_nasolabialDeepener_R")},
               NasolabialVal);

  const float DimpleVal =
      FMath::Clamp(0.30f * Smile + 0.20f * SpeechActivity, 0.0f, 0.65f);
  SetFaceValue(TargetFace,
               {TEXT("CTRL_expressions.mouthDimpleL"),
                TEXT("CTRL_expressions.mouthDimpleR"),
                TEXT("CTRL_expressions_mouthDimpleL"),
                TEXT("CTRL_expressions_mouthDimpleR"),
                TEXT("CTRL_L_mouth_dimple.ty"),
                TEXT("CTRL_R_mouth_dimple.ty"),
                TEXT("CTRL_L_mouth_dimple_ty"),
                TEXT("CTRL_R_mouth_dimple_ty"),
                TEXT("CTRL_L_mouth_dimple"),
                TEXT("CTRL_R_mouth_dimple")},
               DimpleVal);

  SetFaceValue(TargetFace,
               {TEXT("eyeUpperLidUpL"), TEXT("eyeUpperLidUpR"),
                TEXT("CTRL_expressions.eyeUpperLidUpL"),
                TEXT("CTRL_expressions.eyeUpperLidUpR"),
                TEXT("CTRL_expressions.eyeWidenL"),
                TEXT("CTRL_expressions.eyeWidenR"),
                TEXT("CTRL_expressions_eyeUpperLidUpL"),
                TEXT("CTRL_expressions_eyeUpperLidUpR"),
                TEXT("CTRL_L_eye_eyelidU.ty"),
                TEXT("CTRL_R_eye_eyelidU.ty"),
                TEXT("CTRL_L_eye_faceUpperLidUp_ty"),
                TEXT("CTRL_R_eye_faceUpperLidUp_ty"),
                TEXT("EyeWideLeft"), TEXT("EyeWideRight"),
                TEXT("head_lod0_mesh__eye_faceUpperLidUp_L"),
                TEXT("head_lod0_mesh__eye_faceUpperLidUp_R")},
               EyeWide);

  // Olhar dos olhos (Gaze tracking nos morph targets e curvas do MetaHuman e
  // Mixamo)
  if (const UPatientAnimInstance *Instance = AnimInstance.Get()) {
    const float CurEyeYaw = Instance->EyeYaw;
    const float CurEyePitch = Instance->EyePitch;
    const float SafeMaxYaw = FMath::Max(MaxEyeYaw, 1.0f);
    const float SafeMaxPitch = FMath::Max(MaxEyePitch, 1.0f);
    const float NormYaw = FMath::Clamp(CurEyeYaw / SafeMaxYaw, -1.0f, 1.0f);
    const float NormPitch =
        FMath::Clamp(CurEyePitch / SafeMaxPitch, -1.0f, 1.0f);

    const float RightVal = NormYaw > 0.0f ? NormYaw : 0.0f;
    const float LeftVal = NormYaw < 0.0f ? -NormYaw : 0.0f;
    const float UpVal = NormPitch > 0.0f ? NormPitch : 0.0f;
    const float DownVal = NormPitch < 0.0f ? -NormPitch : 0.0f;

    SetFaceValue(TargetFace,
                 {EyeLookLeftMorph, TEXT("eyeLookLeftL"), TEXT("eyeLookLeftR"),
                  TEXT("eye_lookLeft_L"), TEXT("eye_lookLeft_R"),
                  TEXT("EyeLookLeftLeft"), TEXT("EyeLookLeftRight"),
                  TEXT("CTRL_expressions.eyeLookLeftL"),
                  TEXT("CTRL_expressions.eyeLookLeftR"),
                  TEXT("CTRL_expressions_eyeLookLeftL"),
                  TEXT("CTRL_expressions_eyeLookLeftR"),
                  TEXT("head_lod0_mesh__eye_lookLeft_L"),
                  TEXT("head_lod0_mesh__eye_lookLeft_R"),
                  TEXT("cartilage_lod0_mesh__eye_lookLeft_L"),
                  TEXT("cartilage_lod0_mesh__eye_lookLeft_R")},
                 LeftVal);

    SetFaceValue(TargetFace,
                 {EyeLookRightMorph, TEXT("eyeLookRightL"),
                  TEXT("eyeLookRightR"), TEXT("eye_lookRight_L"),
                  TEXT("eye_lookRight_R"), TEXT("EyeLookRightLeft"),
                  TEXT("EyeLookRightRight"),
                  TEXT("CTRL_expressions.eyeLookRightL"),
                  TEXT("CTRL_expressions.eyeLookRightR"),
                  TEXT("CTRL_expressions_eyeLookRightL"),
                  TEXT("CTRL_expressions_eyeLookRightR"),
                  TEXT("head_lod0_mesh__eye_lookRight_L"),
                  TEXT("head_lod0_mesh__eye_lookRight_R"),
                  TEXT("cartilage_lod0_mesh__eye_lookRight_L"),
                  TEXT("cartilage_lod0_mesh__eye_lookRight_R")},
                 RightVal);

    SetFaceValue(TargetFace,
                 {EyeLookUpMorph, TEXT("eyeLookUpL"), TEXT("eyeLookUpR"),
                  TEXT("eye_lookUp_L"), TEXT("eye_lookUp_R"),
                  TEXT("EyeLookUpLeft"), TEXT("EyeLookUpRight"),
                  TEXT("CTRL_expressions.eyeLookUpL"),
                  TEXT("CTRL_expressions.eyeLookUpR"),
                  TEXT("CTRL_expressions_eyeLookUpL"),
                  TEXT("CTRL_expressions_eyeLookUpR"),
                  TEXT("head_lod0_mesh__eye_lookUp_L"),
                  TEXT("head_lod0_mesh__eye_lookUp_R"),
                  TEXT("cartilage_lod0_mesh__eye_lookUp_L"),
                  TEXT("cartilage_lod0_mesh__eye_lookUp_R")},
                 UpVal);

    SetFaceValue(TargetFace,
                 {EyeLookDownMorph, TEXT("eyeLookDownL"), TEXT("eyeLookDownR"),
                  TEXT("eye_lookDown_L"), TEXT("eye_lookDown_R"),
                  TEXT("EyeLookDownLeft"), TEXT("EyeLookDownRight"),
                  TEXT("CTRL_expressions.eyeLookDownL"),
                  TEXT("CTRL_expressions.eyeLookDownR"),
                  TEXT("CTRL_expressions_eyeLookDownL"),
                  TEXT("CTRL_expressions_eyeLookDownR"),
                  TEXT("head_lod0_mesh__eye_lookDown_L"),
                  TEXT("head_lod0_mesh__eye_lookDown_R"),
                  TEXT("cartilage_lod0_mesh__eye_lookDown_L"),
                  TEXT("cartilage_lod0_mesh__eye_lookDown_R")},
                 DownVal);

    SetFaceValue(TargetFace,
                 {TEXT("CTRL_C_eye_parallelLook.tx")},
                 -NormYaw);

    SetFaceValue(TargetFace,
                 {TEXT("CTRL_C_eye_parallelLook.ty")},
                 NormPitch);
  }

  const UPatientVoiceComponent *VoiceComp = Voice.Get();
  const float Jaw = VoiceComp ? VoiceComp->GetJawOpen() : 0.0f;
  const float Pucker = VoiceComp ? VoiceComp->GetMouthPucker() : 0.0f;
  const float Wide = VoiceComp ? VoiceComp->GetMouthWide() : 0.0f;
  const float LipIn = VoiceComp ? VoiceComp->GetLowerLipIn() : 0.0f;
  const float LipsPress = VoiceComp ? VoiceComp->GetLipsPress() : 0.0f;
  const float UpperLipUp = VoiceComp ? VoiceComp->GetUpperLipUp() : 0.0f;
  const float TongueUp = VoiceComp ? VoiceComp->GetTongueUp() : 0.0f;

  // Alimenta as propriedades dos UPatientAnimInstance (Body e Face) para
  // avaliação procedural
  auto ApplyFaceCurves = [&](UPatientAnimInstance *Inst) {
    if (!Inst)
      return;
    Inst->BlinkWeight = EffectiveBlink;
    Inst->JawOpen = Jaw;
    Inst->MouthPucker = Pucker;
    Inst->MouthWide = Wide;
    Inst->LowerLipIn = LipIn;
    Inst->LipsPress = LipsPress;
    Inst->UpperLipUp = UpperLipUp;
    Inst->TongueUp = TongueUp;
    Inst->Smile = Smile;
    Inst->Frown = MouthFrown;
    Inst->BrowInnerUp = BrowInnerUp;
    Inst->BrowOuterUp = BrowUp;
    Inst->BrowDown = BrowDown;
    Inst->Squint = Squint;
    Inst->CheekRaise = CheekCompress;
    Inst->NoseWrinkle = NoseWrinkle;
    Inst->ChinRaise = ChinRaise;
    Inst->EyeWide = EyeWide;
    Inst->bCognitiveGlance = bCognitiveGlance;
    Inst->Speech = Speech;
    Inst->QuizzicalAsym = QuizzicalAsym;
    Inst->EmotionHeadRoll = EmotionHeadRoll;
    Inst->EmotionHeadPitch = EmotionHeadPitch;
    Inst->CurrentEmotionTone = CurrentEmotionTone;
    Inst->ForcedHesitation = ForcedHesitation;
    Inst->ForcedConcern = ForcedConcern;
    Inst->ForcedPain = ForcedPain;
  };
  ApplyFaceCurves(AnimInstance.Get());
  ApplyFaceCurves(FaceAnimInstance.Get());
}

void UPatientLookAtComponent::TickComponent(
    float DeltaTime, ELevelTick TickType,
    FActorComponentTickFunction *ThisTickFunction) {
  Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

  // Re-resolução dinâmica de malhas se ainda não encontrou ou se estava com o
  // remy antigo
  if (!FaceMesh.IsValid() || !Mesh.IsValid() ||
      FaceMesh->GetName().Contains(TEXT("remy")) || !AnimInstance.IsValid() ||
      (!FaceAnimInstance.IsValid() && FaceMesh != Mesh)) {
    EnsureInitialized();
  }

  const UPatientVoiceComponent *VoiceComponent = Voice.Get();
  const bool bSpeaking = VoiceComponent && VoiceComponent->IsSpeaking();
  const float Speech = VoiceComponent ? VoiceComponent->MouthOpen : 0.0f;
  UpdateFace(DeltaTime, bSpeaking, Speech);

  UPatientAnimInstance *Instance = AnimInstance.Get();
  const USkeletalMeshComponent *MeshComponent = Mesh.Get();
  if (!Instance || !MeshComponent) {
    return;
  }

  if (FaceAnimInstance.IsValid()) {
    FaceAnimInstance->SourceMesh = MeshComponent;
    FaceAnimInstance->EyeYaw = Instance->EyeYaw;
    FaceAnimInstance->EyePitch = Instance->EyePitch;
  }

  // Sincroniza sobreposição de braço, limites e offsets em tempo real
  Instance->ArmOverlayPose = ArmOverlayPose;
  Instance->CollectionArmPose = CollectionArmPose;
  Instance->ArmCollectionAlpha = ArmCollectionAlpha;
  Instance->BodyOffset = BodyOffset;
  Instance->RightClavicleOffset = RightClavicleOffset;
  Instance->RightArmOffset = RightArmOffset;
  Instance->RightForeArmOffset = RightForeArmOffset;
  Instance->RightHandOffset = RightHandOffset;
  Instance->LeftArmOffset = LeftArmOffset;
  Instance->LeftForeArmOffset = LeftForeArmOffset;
  Instance->LeftHandOffset = LeftHandOffset;
  Instance->TorsoPitchOffset = TorsoPitchOffset;
  Instance->MaxHeadYaw = MaxHeadYaw;
  Instance->MaxHeadPitch = MaxHeadPitch;
  Instance->MaxHeadPitchDown = MaxHeadPitchDown;
  Instance->bInvertHeadPitch = bInvertHeadPitch;
  Instance->HeadPitchOffset = HeadPitchOffset;
  Instance->HeadYawOffset = HeadYawOffset;
  Instance->EyeYawOffset = EyeYawOffset;
  Instance->EyePitchOffset = EyePitchOffset;
  Instance->MaxEyeYaw = MaxEyeYaw;
  Instance->MaxEyePitch = MaxEyePitch;
  Instance->HeadSpeed = HeadSpeed;

  if (FaceAnimInstance.IsValid()) {
    FaceAnimInstance->MaxEyeYaw = MaxEyeYaw;
    FaceAnimInstance->MaxEyePitch = MaxEyePitch;
  }

  // Olha para a câmera do jogador (o headset em VR), ou para um alvo definido
  // por Blueprint
  FVector Target = CustomTarget;
  if (Target.IsZero()) {
    if (const APawn *PlayerPawn = UGameplayStatics::GetPlayerPawn(this, 0)) {
      if (const UCameraComponent *Cam =
              PlayerPawn->FindComponentByClass<UCameraComponent>()) {
        Target = Cam->GetComponentLocation();
      } else {
        Target = PlayerPawn->GetPawnViewLocation();
      }
    }
    if (Target.IsZero()) {
      if (const APlayerCameraManager *Camera =
              UGameplayStatics::GetPlayerCameraManager(this, 0)) {
        Target = Camera->GetCameraLocation();
      }
    }
    if (Target.IsZero()) {
      return;
    }
  }

  // Ajuste fino do ponto de foco (ex.: altura dos olhos em Z)
  Target += TargetOffset;

  const USkeletalMeshComponent *HeadComp =
      FaceMesh.IsValid() ? FaceMesh.Get() : MeshComponent;
  FName HeadSocket = TEXT("Head");
  if (HeadComp->DoesSocketExist(TEXT("head"))) {
    HeadSocket = TEXT("head");
  } else if (HeadComp->DoesSocketExist(TEXT("Head"))) {
    HeadSocket = TEXT("Head");
  } else if (MeshComponent->DoesSocketExist(TEXT("head"))) {
    HeadComp = MeshComponent;
    HeadSocket = TEXT("head");
  } else if (MeshComponent->DoesSocketExist(TEXT("Head"))) {
    HeadComp = MeshComponent;
    HeadSocket = TEXT("Head");
  }

  const FVector Head = HeadComp->DoesSocketExist(HeadSocket)
                           ? HeadComp->GetSocketLocation(HeadSocket)
                           : HeadComp->GetComponentLocation();

  bool bLook = FVector::Dist(Head, Target) <= EngageDistance ||
               (bLookWhileSpeaking && bSpeaking);
  if (bOverride) {
    bLook = bOverrideLook;
  }
  if (bLook && Engagement < 0.5f) {
    // Começou a interação: cumprimenta com o rosto e pisca ao virar a cabeça,
    // como as pessoas fazem
    GreetTime = 0.0f;
    Blink();
  }
  Engagement = bLook ? 1.0f : 0.0f;

  Instance->LookTargetWorld = Target;
  Instance->Engagement = Engagement;
  Instance->Speech = Speech;

  if (FaceAnimInstance.IsValid()) {
    FaceAnimInstance->SourceMesh = MeshComponent;
    FaceAnimInstance->EyeYaw = Instance->EyeYaw;
    FaceAnimInstance->EyePitch = Instance->EyePitch;
    FaceAnimInstance->LookTargetWorld = Target;
    FaceAnimInstance->Engagement = Engagement;
    FaceAnimInstance->Speech = Speech;
  }
}
