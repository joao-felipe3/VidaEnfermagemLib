// Fill out your copyright notice in the Description page of Project Settings.

#include "PatientVoiceComponent.h"
#include "PatientAnimInstance.h"

#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Components/AudioComponent.h"
#include "Components/ChildActorComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/TextBlock.h"
#include "GameFramework/Actor.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundBase.h"
#include "UObject/UObjectIterator.h"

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

  // 2. Se não achou no ChildActor, busca no próprio Owner (ex.: Remy)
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

// Compara textos do quiz ignorando aspas, maiúsculas e espaços repetidos
FString NormalizeDialogue(const FString &Text) {
  FString Result;
  Result.Reserve(Text.Len());
  bool bPendingSpace = false;
  for (TCHAR Char : Text) {
    if (Char == TEXT('"') || Char == TEXT('\'') || Char == 0x201C ||
        Char == 0x201D) {
      continue;
    }
    if (FChar::IsWhitespace(Char)) {
      bPendingSpace = !Result.IsEmpty();
      continue;
    }
    if (bPendingSpace) {
      Result.AppendChar(TEXT(' '));
      bPendingSpace = false;
    }
    Result.AppendChar(FChar::ToLower(Char));
  }
  return Result;
}
} // namespace

UPatientVoiceComponent::UPatientVoiceComponent() {
  // Só precisa de tick enquanto a boca estiver se movendo
  PrimaryComponentTick.bCanEverTick = true;
  PrimaryComponentTick.bStartWithTickEnabled = false;
}

void UPatientVoiceComponent::BeginPlay() {
  Super::BeginPlay();

  AActor *Owner = GetOwner();
  USkeletalMeshComponent *FoundBody = nullptr;
  USkeletalMeshComponent *FoundFace = nullptr;
  FindPatientMeshes(Owner, FoundBody, FoundFace);

  if (FoundFace) {
    PatientMesh = FoundFace;
    FoundFace->SetForcedLOD(1);
  } else {
    PatientMesh = FoundBody;
  }

  VoiceAudio = NewObject<UAudioComponent>(Owner, TEXT("PatientVoiceAudio"));
  VoiceAudio->bAutoActivate = false;
  VoiceAudio->bAutoDestroy = false;
  VoiceAudio->bAllowSpatialization = true;
  VoiceAudio->AttenuationSettings = Attenuation;
  if (!Attenuation) {
    // Sem atenuação o som tocaria em 2D; usa uma esfera simples a partir da
    // cabeça
    VoiceAudio->bOverrideAttenuation = true;
    VoiceAudio->AttenuationOverrides.bAttenuate = true;
    VoiceAudio->AttenuationOverrides.bSpatialize = true;
    VoiceAudio->AttenuationOverrides.AttenuationShape =
        EAttenuationShape::Sphere;
    VoiceAudio->AttenuationOverrides.AttenuationShapeExtents =
        FVector(150.0f, 0.0f, 0.0f);
    VoiceAudio->AttenuationOverrides.FalloffDistance = FalloffDistance;
  }

  USkeletalMeshComponent *AudioMesh =
      PatientMesh.IsValid() ? PatientMesh.Get() : FoundBody;
  FName SocketToUse = HeadBoneName;
  if (AudioMesh) {
    if (!AudioMesh->DoesSocketExist(SocketToUse)) {
      if (AudioMesh->DoesSocketExist(TEXT("head"))) {
        SocketToUse = TEXT("head");
      } else if (AudioMesh->DoesSocketExist(TEXT("Head"))) {
        SocketToUse = TEXT("Head");
      } else if (FoundBody && FoundBody->DoesSocketExist(TEXT("head"))) {
        AudioMesh = FoundBody;
        SocketToUse = TEXT("head");
      } else if (FoundBody && FoundBody->DoesSocketExist(TEXT("Head"))) {
        AudioMesh = FoundBody;
        SocketToUse = TEXT("Head");
      }
    }
    VoiceAudio->SetupAttachment(AudioMesh, SocketToUse);
  } else {
    VoiceAudio->SetupAttachment(Owner->GetRootComponent());
  }
  VoiceAudio->RegisterComponent();

  // O envelope é calculado automaticamente pelo áudio renderer quando o
  // delegate é registrado
  VoiceAudio->EnvelopeFollowerAttackTime = 20;
  VoiceAudio->EnvelopeFollowerReleaseTime = 100;
  VoiceAudio->OnAudioSingleEnvelopeValue.AddDynamic(
      this, &UPatientVoiceComponent::HandleEnvelope);
  VoiceAudio->OnAudioFinished.AddDynamic(
      this, &UPatientVoiceComponent::HandleAudioFinished);

  if (bPreloadLines && VoiceLines) {
    VoiceLines->ForeachRow<FPatientVoiceLine>(
        TEXT("PatientVoice Preload"),
        [this](const FName &, const FPatientVoiceLine &Line) {
          if (USoundBase *Sound = Line.Som.LoadSynchronous()) {
            PreloadedSounds.Add(Sound);
          }
        });
  }
}

bool UPatientVoiceComponent::SpeakLine(FName LineId) {
  if (!VoiceLines) {
    UE_LOG(LogTemp, Warning, TEXT("PatientVoice: VoiceLines não definido"));
    return false;
  }

  const FPatientVoiceLine *Line = VoiceLines->FindRow<FPatientVoiceLine>(
      LineId, TEXT("PatientVoice SpeakLine"));
  if (!Line) {
    UE_LOG(LogTemp, Warning, TEXT("[PatientVoice] Linha '%s' não encontrada"), *LineId.ToString());
    return false;
  }

  UE_LOG(LogTemp, Warning, TEXT("[PatientVoice] Iniciando fala '%s' (Texto: \"%s\")"),
         *LineId.ToString(), *Line->Texto.ToString());
  return PlayVoice(Line->Som.LoadSynchronous(), LineId, Line->Visemas);
}

bool UPatientVoiceComponent::SpeakSound(USoundBase *Sound, FName LineId) {
  return PlayVoice(Sound, LineId, FString());
}

bool UPatientVoiceComponent::PlayVoice(USoundBase *Sound, FName LineId,
                                       const FString &Visemes) {
  if (!Sound || !VoiceAudio) {
    UE_LOG(LogTemp, Warning, TEXT("PatientVoice: som inválido para %s"),
           *LineId.ToString());
    return false;
  }

  StopSpeaking();

  CurrentLine = LineId;
  ParseVisemes(Visemes);
  VoiceAudio->SetSound(Sound);
  VoiceAudio->Play();
  SetComponentTickEnabled(true);

  OnSpeechStarted.Broadcast(LineId, GetLineText(LineId));
  return true;
}

void UPatientVoiceComponent::StopSpeaking() {
  if (VoiceAudio && VoiceAudio->IsPlaying()) {
    // Stop pode disparar OnAudioFinished na hora; não deve puxar a fila
    TGuardValue<bool> StoppingGuard(bStopping, true);
    VoiceAudio->Stop();
  }
  Cues.Reset();
  SetShapeTarget(TEXT('X'));
}

bool UPatientVoiceComponent::IsSpeaking() const {
  return VoiceAudio && VoiceAudio->IsPlaying();
}

FText UPatientVoiceComponent::GetLineText(FName LineId) const {
  if (VoiceLines) {
    if (const FPatientVoiceLine *Line = VoiceLines->FindRow<FPatientVoiceLine>(
            LineId, TEXT("PatientVoice GetLineText"), false)) {
      return Line->Texto;
    }
  }
  return FText::GetEmpty();
}

bool UPatientVoiceComponent::ReactToText(const FText &DialogueText) {
  const FString Key = NormalizeDialogue(DialogueText.ToString());
  if (!VoiceLines || Key.IsEmpty()) {
    return false;
  }

  FName Match = NAME_None;
  VoiceLines->ForeachRow<FPatientVoiceLine>(
      TEXT("PatientVoice ReactToText"),
      [&](const FName &RowName, const FPatientVoiceLine &Line) {
        if (Match.IsNone() && !Line.Disparo.IsEmpty() &&
            NormalizeDialogue(Line.Disparo) == Key) {
          Match = RowName;
        }
      });

  if (Match.IsNone()) {
    return false;
  }
  if (IsSpeaking()) {
    PendingLines.Add(Match);
    return true;
  }
  return SpeakLine(Match);
}

bool UPatientVoiceComponent::ReactToQuizWidget(UWidget *QuizWidget) {
  UWorld *World = QuizWidget ? QuizWidget->GetWorld() : nullptr;
  if (!World) {
    return false;
  }

  // Textos visíveis do widget e variáveis de texto do Blueprint (ex.:
  // AnswerText)
  TArray<FText> Texts;
  if (const UTextBlock *TextBlock = Cast<UTextBlock>(QuizWidget)) {
    Texts.Add(TextBlock->GetText());
  }
  if (const UUserWidget *UserWidget = Cast<UUserWidget>(QuizWidget);
      UserWidget && UserWidget->WidgetTree) {
    UserWidget->WidgetTree->ForEachWidget([&Texts](UWidget *Child) {
      if (const UTextBlock *TextBlock = Cast<UTextBlock>(Child)) {
        Texts.Add(TextBlock->GetText());
      }
    });
  }
  for (TFieldIterator<FProperty> It(QuizWidget->GetClass()); It; ++It) {
    if (const FTextProperty *TextProp = CastField<FTextProperty>(*It)) {
      Texts.Add(TextProp->GetPropertyValue_InContainer(QuizWidget));
    } else if (const FStrProperty *StrProp = CastField<FStrProperty>(*It)) {
      Texts.Add(
          FText::FromString(StrProp->GetPropertyValue_InContainer(QuizWidget)));
    }
  }

  for (TObjectIterator<UPatientVoiceComponent> Voice; Voice; ++Voice) {
    if (Voice->GetWorld() != World || !Voice->HasBegunPlay()) {
      continue;
    }
    for (const FText &Text : Texts) {
      if (Voice->ReactToText(Text)) {
        return true;
      }
    }
  }
  return false;
}

void UPatientVoiceComponent::ParseVisemes(const FString &Visemes) {
  Cues.Reset();
  CueIndex = 0;
  SpeechTime = 0.0f;

  TArray<FString> Entries;
  Visemes.ParseIntoArray(Entries, TEXT(";"));
  for (const FString &Entry : Entries) {
    FString TimeText, ShapeText;
    if (Entry.Split(TEXT(":"), &TimeText, &ShapeText) && !ShapeText.IsEmpty()) {
      const float Scale =
          1.0f + FMath::FRandRange(-ShapeVariation, ShapeVariation);
      Cues.Add({FCString::Atof(*TimeText), ShapeText[0], Scale});
    }
  }
}

void UPatientVoiceComponent::GetShapeWeights(TCHAR Shape,
                                             float OutWeights[NumChannels]) {
  // Peso de JawOpen, MouthPucker, MouthWide, LowerLipIn, LipsPress, UpperLipUp
  // e TongueUp para cada forma do Rhubarb: A = M/B/P, B = K/S/T/I, C = E, D =
  // A, E = O, F = U/W, G = F/V, H = L, X = repouso
  static const TMap<TCHAR, TArray<float>> Shapes = {
      // A = M/B/P (oclusiva bilabial: lábios selados com compressão firme)
      {TEXT('A'), {0.00f, 0.00f, 0.00f, 0.00f, 0.70f, 0.00f, 0.00f}},
      // B = K/S/T/I (dental/alveolar e semivogais: dentes próximos, leve abertura lateral)
      {TEXT('B'), {0.08f, 0.00f, 0.10f, 0.00f, 0.00f, 0.04f, 0.08f}},
      // C = E / Ê / É (vogal média não-arredondada: boca alargada, abertura moderada)
      {TEXT('C'), {0.20f, 0.00f, 0.16f, 0.00f, 0.00f, 0.04f, 0.00f}},
      // D = A / Á (vogal aberta: abertura natural da mandíbula em fala coloquial)
      {TEXT('D'), {0.32f, 0.00f, 0.06f, 0.00f, 0.00f, 0.05f, 0.00f}},
      // E = O / Ó (vogal posterior média arredondada: formato oval/arredondado moderado)
      {TEXT('E'), {0.18f, 0.30f, 0.00f, 0.00f, 0.00f, 0.00f, 0.00f}},
      // F = U / W (vogal posterior fechada arredondada: bico labial)
      {TEXT('F'), {0.10f, 0.38f, 0.00f, 0.00f, 0.00f, 0.00f, 0.00f}},
      // G = F / V (fricativa labiodental: lábio inferior aproxima dos incisivos)
      {TEXT('G'), {0.06f, 0.00f, 0.04f, 0.38f, 0.00f, 0.06f, 0.00f}},
      // H = L / R / LH (líquida alveolar: ponta da língua elevada)
      {TEXT('H'), {0.12f, 0.00f, 0.06f, 0.00f, 0.00f, 0.04f, 0.32f}},
      // X = repouso / silêncio
      {TEXT('X'), {0.00f, 0.00f, 0.00f, 0.00f, 0.00f, 0.00f, 0.00f}},
  };

  const TArray<float> *Weights = Shapes.Find(Shape);
  for (int32 Channel = 0; Channel < NumChannels; ++Channel) {
    OutWeights[Channel] = Weights ? (*Weights)[Channel] : 0.0f;
  }
}

void UPatientVoiceComponent::SetShapeTarget(TCHAR Shape) {
  GetShapeWeights(Shape, TargetMouth);
  TargetMouth[Jaw] *= JawScale;
  for (float &Weight : TargetMouth) {
    Weight *= MouthIntensity;
  }
}

void UPatientVoiceComponent::UpdateVisemeTarget() {
  const float VisemeTime = SpeechTime - VisemeTimeOffset;
  while (CueIndex + 1 < Cues.Num() && Cues[CueIndex + 1].Time <= VisemeTime) {
    ++CueIndex;
  }

  const FVisemeCue &Cue = Cues[CueIndex];
  float Weights[NumChannels];
  GetShapeWeights(Cue.Shape, Weights);
  for (float &Weight : Weights) {
    Weight *= Cue.Scale;
  }

  // Coarticulação: transição suave e contínua (S-Curve) entre fonemas
  // consecutivos
  if (CueIndex + 1 < Cues.Num() && CoarticulationTime > 0.0f) {
    const FVisemeCue &Next = Cues[CueIndex + 1];
    const float Remaining = Next.Time - VisemeTime;
    if (Remaining < CoarticulationTime && Remaining > 0.0f) {
      const float LinearAlpha = 1.0f - (Remaining / CoarticulationTime);
      const float SmoothAlpha = FMath::SmoothStep(0.0f, 1.0f, LinearAlpha);
      float NextWeights[NumChannels];
      GetShapeWeights(Next.Shape, NextWeights);
      for (int32 Channel = 0; Channel < NumChannels; ++Channel) {
        Weights[Channel] = FMath::Lerp(
            Weights[Channel], NextWeights[Channel] * Next.Scale, SmoothAlpha);
      }
    }
  }

  // Sílabas mais fortes abrem mais a boca sem abafar a forma fonética
  const float Loudness = FMath::Clamp(Envelope * EnvelopeGain, 0.0f, 1.0f);
  Weights[Jaw] *= FMath::Lerp(0.80f, 1.15f, Loudness) * JawScale;

  for (int32 Channel = 0; Channel < NumChannels; ++Channel) {
    TargetMouth[Channel] =
        FMath::Clamp(Weights[Channel], 0.0f, 1.0f) * MouthIntensity;
  }
}

void UPatientVoiceComponent::HandleEnvelope(const USoundWave *PlayingSoundWave,
                                            const float EnvelopeValue) {
  Envelope = EnvelopeValue;
  if (Cues.Num() == 0 && IsSpeaking()) {
    const float Loudness =
        FMath::Clamp(EnvelopeValue * EnvelopeGain * JawScale, 0.0f, 1.0f) *
        MouthIntensity;
    TargetMouth[Jaw] = Loudness * 0.32f;
    // Modulação procedural orgânica: adiciona leve abertura lateral nas vogais
    // e arredondamento rítmico
    const float SyllableCycle = FMath::Sin(SpeechTime * 14.0f);
    TargetMouth[Wide] =
        Loudness * FMath::Clamp(SyllableCycle * 0.35f, 0.0f, 0.25f);
    TargetMouth[Pucker] =
        Loudness * FMath::Clamp(-SyllableCycle * 0.25f, 0.0f, 0.20f);
  }
}

void UPatientVoiceComponent::HandleAudioFinished() {
  // Uma fala nova já começou; o fim da anterior chegou atrasado
  if (bStopping || VoiceAudio->IsPlaying()) {
    return;
  }

  Cues.Reset();
  SetShapeTarget(TEXT('X'));
  const FName FinishedLine = CurrentLine;
  CurrentLine = NAME_None;
  OnSpeechFinished.Broadcast(FinishedLine);

  if (PendingLines.Num() > 0) {
    const FName NextLine = PendingLines[0];
    PendingLines.RemoveAt(0);
    SpeakLine(NextLine);
  }
}

void UPatientVoiceComponent::TickComponent(
    float DeltaTime, ELevelTick TickType,
    FActorComponentTickFunction *ThisTickFunction) {
  Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

  if (!PatientMesh.IsValid() || PatientMesh->GetName().Contains(TEXT("remy"))) {
    USkeletalMeshComponent *FoundBody = nullptr;
    USkeletalMeshComponent *FoundFace = nullptr;
    FindPatientMeshes(GetOwner(), FoundBody, FoundFace);
    if (FoundFace) {
      PatientMesh = FoundFace;
      FoundFace->SetForcedLOD(1);
    } else if (FoundBody) {
      PatientMesh = FoundBody;
    }
  }

  if (IsSpeaking()) {
    SpeechTime += DeltaTime;
    if (Cues.Num() > 0) {
      UpdateVisemeTarget();
    } else {
      // Articulação procedural orgânica enquanto o áudio estiver tocando (sem cues Rhubarb)
      const float Loudness =
          FMath::Clamp(Envelope * EnvelopeGain * JawScale, 0.0f, 1.0f) *
          MouthIntensity;
      const float SyllableCycle =
          0.5f + 0.5f * FMath::Sin(SpeechTime * 13.0f) * FMath::Cos(SpeechTime * 6.5f);
      TargetMouth[Jaw] =
          Loudness * FMath::Clamp(0.16f + 0.16f * SyllableCycle, 0.0f, 0.32f);
      TargetMouth[Wide] = Loudness * 0.08f * MouthIntensity;
      TargetMouth[UpperUp] = 0.06f * TargetMouth[Jaw];
    }
  }

  bool bMoving = IsSpeaking();
  for (int32 Channel = 0; Channel < NumChannels; ++Channel) {
    const float Speed = Channel == Jaw ? JawSmoothingSpeed : SmoothingSpeed;
    CurrentMouth[Channel] = FMath::FInterpTo(
        CurrentMouth[Channel], TargetMouth[Channel], DeltaTime, Speed);
    if (CurrentMouth[Channel] < KINDA_SMALL_NUMBER &&
        TargetMouth[Channel] == 0.0f) {
      CurrentMouth[Channel] = 0.0f;
    }
    bMoving |= CurrentMouth[Channel] > 0.0f;
  }
  MouthOpen = CurrentMouth[Jaw];

  ApplyMorphs();

  if (!bMoving) {
    SetComponentTickEnabled(false);
  }
}

void UPatientVoiceComponent::ApplyMorphs() {
  USkeletalMeshComponent *Mesh = PatientMesh.Get();
  if (!Mesh) {
    return;
  }

  // Se o paciente tiver UPatientAnimInstance ativo (MetaHuman Emanuel),
  // sincroniza todas as curvas fonéticas na avaliação
  if (UPatientAnimInstance *FaceInst =
          Cast<UPatientAnimInstance>(Mesh->GetAnimInstance())) {
    FaceInst->JawOpen = CurrentMouth[Jaw];
    FaceInst->MouthPucker = CurrentMouth[Pucker];
    FaceInst->MouthWide = CurrentMouth[Wide];
    FaceInst->LowerLipIn = CurrentMouth[LipIn];
    FaceInst->LipsPress = CurrentMouth[Press];
    FaceInst->UpperLipUp = CurrentMouth[UpperUp];
    FaceInst->TongueUp = CurrentMouth[TongueUp];
  }

  // 1. Jaw (abertura de mandíbula / vogais abertas - NUNCA jawOpenExtreme em fala normal)
  const float JawVal = CurrentMouth[Jaw];
  SetFaceValue(Mesh,
               {JawOpenMorph, TEXT("jawOpen"),
                TEXT("head_wm1_jawOpen"), TEXT("JawOpen"),
                TEXT("CTRL_expressions.jawOpen"),
                TEXT("CTRL_expressions_jawOpen"),
                TEXT("CTRL_C_jaw.ty"), TEXT("CTRL_C_jaw_ty"),
                TEXT("CTRL_C_jaw"),
                TEXT("head_lod0_mesh__jaw_open")},
               JawVal);

  // 2. Pucker / Funnel (bico / vogais O e U)
  const float PuckerVal = CurrentMouth[Pucker];
  SetFaceValue(Mesh,
               {MouthPuckerMorph,
                TEXT("mouthFunnelUL"),
                TEXT("mouthFunnelUR"),
                TEXT("mouthFunnelDL"),
                TEXT("mouthFunnelDR"),
                TEXT("mouthPucker_L"),
                TEXT("mouthPucker_R"),
                TEXT("MouthFunnel"),
                TEXT("MouthPucker"),
                TEXT("CTRL_expressions.mouthFunnelUL"),
                TEXT("CTRL_expressions.mouthFunnelUR"),
                TEXT("CTRL_expressions.mouthFunnelDL"),
                TEXT("CTRL_expressions.mouthFunnelDR"),
                TEXT("CTRL_expressions.mouthLipsPurseUL"),
                TEXT("CTRL_expressions.mouthLipsPurseUR"),
                TEXT("CTRL_expressions.mouthLipsPurseDL"),
                TEXT("CTRL_expressions.mouthLipsPurseDR"),
                TEXT("CTRL_expressions_mouthFunnelUL"),
                TEXT("CTRL_expressions_mouthFunnelUR"),
                TEXT("CTRL_expressions_mouthFunnelDL"),
                TEXT("CTRL_expressions_mouthFunnelDR"),
                TEXT("CTRL_expressions_mouthLipsPurseUL"),
                TEXT("CTRL_expressions_mouthLipsPurseUR"),
                TEXT("CTRL_expressions_mouthLipsPurseDL"),
                TEXT("CTRL_expressions_mouthLipsPurseDR"),
                TEXT("CTRL_expressions_mouthFunnel"),
                TEXT("CTRL_L_mouth_funnelU.ty"),
                TEXT("CTRL_R_mouth_funnelU.ty"),
                TEXT("CTRL_L_mouth_funnelD.ty"),
                TEXT("CTRL_R_mouth_funnelD.ty"),
                TEXT("CTRL_L_mouth_funnelU_ty"),
                TEXT("CTRL_R_mouth_funnelU_ty"),
                TEXT("CTRL_L_mouth_funnelD_ty"),
                TEXT("CTRL_R_mouth_funnelD_ty"),
                TEXT("CTRL_L_mouth_funnelU"),
                TEXT("CTRL_R_mouth_funnelU"),
                TEXT("head_lod0_mesh__mouth_funnel_UL"),
                TEXT("head_lod0_mesh__mouth_funnel_UR"),
                TEXT("head_lod0_mesh__mouth_funnel_DL"),
                TEXT("head_lod0_mesh__mouth_funnel_DR")},
               PuckerVal);

  // 3. Wide (vogais abertas / abertura lateral fonética - NUNCA sorriso emocional)
  const float WideVal = CurrentMouth[Wide];
  SetFaceValue(Mesh,
               {MouthWideMorph,
                TEXT("mouthStretchL"),
                TEXT("mouthStretchR"),
                TEXT("MouthStretchLeft"),
                TEXT("MouthStretchRight"),
                TEXT("CTRL_expressions.mouthStretchL"),
                TEXT("CTRL_expressions.mouthStretchR"),
                TEXT("CTRL_expressions.mouthCornerWideL"),
                TEXT("CTRL_expressions.mouthCornerWideR"),
                TEXT("CTRL_expressions_mouthStretchL"),
                TEXT("CTRL_expressions_mouthStretchR"),
                TEXT("CTRL_expressions_mouthCornerWideL"),
                TEXT("CTRL_expressions_mouthCornerWideR"),
                TEXT("CTRL_L_mouth_stretch.ty"),
                TEXT("CTRL_R_mouth_stretch.ty"),
                TEXT("CTRL_L_mouth_stretch_ty"),
                TEXT("CTRL_R_mouth_stretch_ty"),
                TEXT("CTRL_L_mouth_stretch"),
                TEXT("CTRL_R_mouth_stretch")},
               WideVal);

  // 4. LowerLipIn / Bite (consoantes F e V)
  const float LipInVal = CurrentMouth[LipIn];
  SetFaceValue(
      Mesh,
      {LowerLipInMorph, TEXT("mouthLowerLipBiteL"), TEXT("mouthLowerLipBiteR"),
       TEXT("MouthRollLower"),
       TEXT("CTRL_expressions.mouthLowerLipBiteL"),
       TEXT("CTRL_expressions.mouthLowerLipBiteR"),
       TEXT("CTRL_expressions_mouthLowerLipBiteL"),
       TEXT("CTRL_expressions_mouthLowerLipBiteR"),
       TEXT("CTRL_L_mouth_lipBiteD.ty"), TEXT("CTRL_R_mouth_lipBiteD.ty"),
       TEXT("CTRL_L_mouth_lipBiteD_ty"), TEXT("CTRL_R_mouth_lipBiteD_ty"),
       TEXT("CTRL_L_mouth_lipBiteD"), TEXT("CTRL_R_mouth_lipBiteD"),
       TEXT("head_lod0_mesh__mouth_lowerLipBite_L"),
       TEXT("head_lod0_mesh__mouth_lowerLipBite_R")},
      LipInVal);

  // 5. LipsPress (consoantes bilabiais B, M, P)
  const float PressVal = CurrentMouth[Press];
  SetFaceValue(Mesh,
               {LipsPressMorph,
                TEXT("mouthLipsPurseUL"),
                TEXT("mouthLipsPurseUR"),
                TEXT("mouthLipsPurseDL"),
                TEXT("mouthLipsPurseDR"),
                TEXT("MouthPressLeft"),
                TEXT("MouthPressRight"),
                TEXT("MouthClose"),
                TEXT("CTRL_expressions.mouthPressUL"),
                TEXT("CTRL_expressions.mouthPressUR"),
                TEXT("CTRL_expressions.mouthPressDL"),
                TEXT("CTRL_expressions.mouthPressDR"),
                TEXT("CTRL_expressions.mouthLipsTogetherUL"),
                TEXT("CTRL_expressions.mouthLipsTogetherUR"),
                TEXT("CTRL_expressions.mouthLipsTogetherDL"),
                TEXT("CTRL_expressions.mouthLipsTogetherDR"),
                TEXT("CTRL_expressions_mouthPressUL"),
                TEXT("CTRL_expressions_mouthPressUR"),
                TEXT("CTRL_expressions_mouthPressDL"),
                TEXT("CTRL_expressions_mouthPressDR"),
                TEXT("CTRL_expressions_mouthLipsTogetherUL"),
                TEXT("CTRL_expressions_mouthLipsTogetherUR"),
                TEXT("CTRL_expressions_mouthLipsTogetherDL"),
                TEXT("CTRL_expressions_mouthLipsTogetherDR"),
                TEXT("CTRL_L_mouth_lipsPressU.ty"),
                TEXT("CTRL_R_mouth_lipsPressU.ty"),
                TEXT("CTRL_L_mouth_lipsPressU_ty"),
                TEXT("CTRL_R_mouth_lipsPressU_ty"),
                TEXT("CTRL_L_mouth_lipsPressU"),
                TEXT("CTRL_R_mouth_lipsPressU"),
                TEXT("head_lod0_mesh__mouth_lipsPurse_UL"),
                TEXT("head_lod0_mesh__mouth_lipsPurse_UR"),
                TEXT("head_lod0_mesh__mouth_lipsPurse_DL"),
                TEXT("head_lod0_mesh__mouth_lipsPurse_DR")},
               PressVal);

  // 6. UpperLipUp
  const float UpperUpVal = CurrentMouth[UpperUp];
  SetFaceValue(
      Mesh,
      {UpperLipUpMorph, TEXT("mouthUpperLipRaiseL"),
       TEXT("mouthUpperLipRaiseR"), TEXT("MouthUpperUpLeft"),
       TEXT("MouthUpperUpRight"),
       TEXT("CTRL_expressions.mouthUpperLipRaiseL"),
       TEXT("CTRL_expressions.mouthUpperLipRaiseR"),
       TEXT("CTRL_expressions_mouthUpperLipRaiseL"),
       TEXT("CTRL_expressions_mouthUpperLipRaiseR"),
       TEXT("CTRL_L_mouth_upperLipRaise.ty"),
       TEXT("CTRL_R_mouth_upperLipRaise.ty"),
       TEXT("CTRL_L_mouth_upperLipRaise_ty"),
       TEXT("CTRL_R_mouth_upperLipRaise_ty"),
       TEXT("CTRL_L_mouth_upperLipRaise"), TEXT("CTRL_R_mouth_upperLipRaise"),
       TEXT("head_lod0_mesh__mouth_upperLipRaise_left"),
       TEXT("head_lod0_mesh__mouth_upperLipRaise_right")},
      UpperUpVal);

  // 7. TongueUp
  const float TongueVal = CurrentMouth[TongueUp];
  SetFaceValue(
      Mesh, {TongueUpMorph, TEXT("TongueOut"), TEXT("CTRL_C_tongue_tipMove.ty"), TEXT("CTRL_C_tongue_tipMove")},
      TongueVal);
}
