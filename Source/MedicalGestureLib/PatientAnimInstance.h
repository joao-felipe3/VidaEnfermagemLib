// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "Animation/AnimInstance.h"
#include "Animation/AnimInstanceProxy.h"
#include "CoreMinimal.h"
#include "PatientLookAtComponent.h"
#include "PatientAnimInstance.generated.h"

class UAnimSequenceBase;

// Toca a pose base do paciente (ex.: Sitted) e gira pescoço, cabeça e olhos na
// direção de um alvo, com micro movimentos de respiração/fala. Tudo em C++, sem
// AnimBP.
USTRUCT()
struct MEDICALGESTURELIB_API FPatientAnimInstanceProxy
    : public FAnimInstanceProxy {
  GENERATED_BODY()

  FPatientAnimInstanceProxy() = default;
  explicit FPatientAnimInstanceProxy(UAnimInstance *InAnimInstance)
      : FAnimInstanceProxy(InAnimInstance) {}

protected:
  virtual void PreUpdate(UAnimInstance *InAnimInstance,
                         float DeltaSeconds) override;
  virtual void Update(float DeltaSeconds) override;
  virtual bool Evaluate(FPoseContext &Output) override;

private:
  void ApplyLook(FPoseContext &Output);

  // Copiado do UPatientAnimInstance a cada quadro
  TObjectPtr<UAnimSequenceBase> BasePose = nullptr;
  TObjectPtr<UAnimSequenceBase> ArmOverlayPose = nullptr;
  TObjectPtr<UAnimSequenceBase> CollectionArmPose = nullptr;
  float ArmCollectionAlpha = 0.0f;
  bool bLoggedArmCollectionDiag = false;
  FVector TargetCS = FVector::ZeroVector;
  float Engagement = 0.0f;
  float Speech = 0.0f;
  float MaxHeadYaw = 65.0f;
  float MaxHeadPitch = 65.0f;
  float MaxHeadPitchDown = 35.0f;
  bool bInvertHeadPitch = false;
  float HeadPitchOffset = 0.0f;
  float HeadYawOffset = 2.0f;
  float EyeYawOffset = 0.0f;
  float EyePitchOffset = 0.0f;
  float MaxEyeYaw = 25.0f;
  float MaxEyePitch = 25.0f;
  float HeadSpeed = 3.5f;
  FVector BodyOffset = FVector::ZeroVector;
  FRotator RightClavicleOffset = FRotator::ZeroRotator;
  FRotator RightArmOffset = FRotator::ZeroRotator;
  FRotator RightForeArmOffset = FRotator::ZeroRotator;
  FRotator RightHandOffset = FRotator::ZeroRotator;
  FRotator LeftArmOffset = FRotator::ZeroRotator;
  FRotator LeftForeArmOffset = FRotator::ZeroRotator;
  FRotator LeftHandOffset = FRotator::ZeroRotator;
  float TorsoPitchOffset = 0.0f;

  // Curvas faciais transferidas para FPoseContext na avaliação
  float BlinkWeight = 0.0f;
  float JawOpen = 0.0f;
  float MouthPucker = 0.0f;
  float MouthWide = 0.0f;
  float LowerLipIn = 0.0f;
  float LipsPress = 0.0f;
  float UpperLipUp = 0.0f;
  float TongueUp = 0.0f;
  float Smile = 0.0f;
  float Frown = 0.0f;
  float BrowInnerUp = 0.0f;
  float BrowOuterUp = 0.0f;
  float BrowDown = 0.0f;
  float Squint = 0.0f;
  float CheekRaise = 0.0f;
  float NoseWrinkle = 0.0f;
  float ChinRaise = 0.0f;
  float EyeWide = 0.0f;
  bool bCognitiveGlance = false;
  bool bWasInCognitiveGlance = false;
  bool bIsFaceInstance = false;
  bool bIsClothingInstance = false;
  bool bRightSleeveRolledUp = false;
  bool bWasRightSleeveRolledUp = false;
  bool bSleevePullActive = false;
  float SleevePullTime = 0.0f;
  float RightSleeveRollAlpha = 0.0f;
  float LeftSleeveTuckAlpha = 0.0f;

  // Cópia de pose de ossos do corpo quando executando na malha Face ou
  // Vestimenta (Tops)
  TWeakObjectPtr<const USkeletalMeshComponent> SourceMesh = nullptr;
  TArray<FTransform> SourceMeshTransformArray;
  TMap<int32, int32> BoneMapToSource;
  bool bBoneMapInitialized = false;
  TWeakObjectPtr<const USkeletalMesh> CurrentlyUsedSourceMesh = nullptr;
  TWeakObjectPtr<const USkeletalMesh> CurrentlyUsedTargetMesh = nullptr;

  // Estado
  float PoseTime = 0.0f;
  float LifeTime = 0.0f;
  float DeltaTime = 0.0f;
  float Weight = 0.0f;
  float HeadYaw = 0.0f;
  float HeadPitch = 0.0f;
  float EyeYaw = 0.0f;
  float EyePitch = 0.0f;
  float QuizzicalAsym = 0.0f;
  float EmotionHeadRoll = 0.0f;
  float EmotionHeadPitch = 0.0f;
  FVector2D Saccade = FVector2D::ZeroVector;
  float NextSaccade = 0.0f;
  FRandomStream Random{1978};

  // Tom emocional e reações clínicas ativas
  EPatientEmotionTone CurrentEmotionTone = EPatientEmotionTone::Neutral;
  float ForcedHesitation = 0.0f;
  float ForcedConcern = 0.0f;
  float ForcedPain = 0.0f;

  // Estados emocionais suavizados para linguagem corporal, tronco e dedos
  float SmoothedAnxious = 0.0f;
  float SmoothedThinking = 0.0f;
  float SmoothedConfused = 0.0f;
  float SmoothedDefensive = 0.0f;
  float SmoothedRelieved = 0.0f;
};

UCLASS(Transient, NotBlueprintable)
class MEDICALGESTURELIB_API UPatientAnimInstance : public UAnimInstance {
  GENERATED_BODY()

public:
  // Animação que define a pose do corpo (fica em loop)
  UPROPERTY(Transient)
  TObjectPtr<UAnimSequenceBase> BasePose;

  // Pose de sobreposição dos braços (ex.: Sitted_Ajustado para manter o braço
  // na cadeira enquanto BasePose anima as pernas)
  UPROPERTY(Transient)
  TObjectPtr<UAnimSequenceBase> ArmOverlayPose;

  // Pose de sobreposição do braço na coleta (Sitted_Collecting_Closed)
  UPROPERTY(Transient)
  TObjectPtr<UAnimSequenceBase> CollectionArmPose;

  // 0.0 = repouso (ArmOverlayPose), 1.0 = estendido na calha (CollectionArmPose)
  UPROPERTY(Transient)
  float ArmCollectionAlpha = 0.0f;

  // Ponto que o paciente olha, em coordenadas do mundo
  FVector LookTargetWorld = FVector::ZeroVector;

  // 0 = olha para frente, 1 = olha para o alvo
  float Engagement = 0.0f;

  // Abertura da boca (0..1) enquanto fala, para pequenos acenos de cabeça
  float Speech = 0.0f;

  float MaxHeadYaw = 65.0f;
  float MaxHeadPitch = 65.0f;
  float MaxHeadPitchDown = 35.0f;
  bool bInvertHeadPitch = false;
  float HeadPitchOffset = 0.0f;
  float HeadYawOffset = 2.0f;
  float EyeYawOffset = 0.0f;
  float EyePitchOffset = 0.0f;
  float MaxEyeYaw = 25.0f;
  float MaxEyePitch = 25.0f;
  float HeadSpeed = 3.5f;

  // Offset procedural de translação de todo o corpo (cm; no espaço do
  // personagem, Y > 0 move para a esquerda da tela / centro da cadeira)
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PoseAdjust")
  FVector BodyOffset = FVector(0.0f, 4.5f, 0.0f);

  // Offset procedural da clavícula direita para projetar ombro suavemente à
  // frente ao estender
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PoseAdjust")
  FRotator RightClavicleOffset = FRotator::ZeroRotator;

  // Offset procedural do braço direito para evitar colisão com a calha da
  // cadeira de coleta
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PoseAdjust")
  FRotator RightArmOffset = FRotator(0.0f, -6.0f, 4.0f);

  // Offset procedural do antebraço direito (Pitch > 0 eleva a mão suavemente
  // para repousar no apoio)
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PoseAdjust")
  FRotator RightForeArmOffset = FRotator(4.0f, 0.0f, 0.0f);

  // Offset procedural da mão direita para repousar confortavelmente sobre o
  // apoio/calha
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PoseAdjust")
  FRotator RightHandOffset = FRotator(2.0f, 0.0f, 0.0f);

  // Offset procedural do braço esquerdo (Roll > 0 fecha cotovelo para junto do
  // tronco; Pitch ~0 repousa sobre a coxa)
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PoseAdjust")
  FRotator LeftArmOffset = FRotator(0.0f, -4.0f, 18.0f);

  // Offset procedural do antebraço esquerdo para manter a mão apoiada na coxa
  // esquerda
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PoseAdjust")
  FRotator LeftForeArmOffset = FRotator(2.0f, 0.0f, 0.0f);

  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PoseAdjust")
  FRotator LeftHandOffset = FRotator::ZeroRotator;

  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PoseAdjust")
  float TorsoPitchOffset = 0.0f;

  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "LookAt")
  bool bIsFaceInstance = false;

  // Executa na malha de vestimenta (Tops/Hoodie) copiando ossos do corpo e
  // permitindo arregaçar manga
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Clothing")
  bool bIsClothingInstance = false;

  // Controla visualmente se a manga direita deve ser encolhida/arregaçada
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Clothing")
  bool bRightSleeveRolledUp = false;

  // Componente de malha fonte (Body) para cópia de pose quando bIsFaceInstance
  // ou bIsClothingInstance = true
  UPROPERTY(Transient)
  TWeakObjectPtr<const USkeletalMeshComponent> SourceMesh;

  // Curvas faciais controladas pelo PatientLookAtComponent e
  // PatientVoiceComponent
  UPROPERTY(Transient)
  float BlinkWeight = 0.0f;

  UPROPERTY(Transient)
  float JawOpen = 0.0f;

  UPROPERTY(Transient)
  float MouthPucker = 0.0f;

  UPROPERTY(Transient)
  float MouthWide = 0.0f;

  UPROPERTY(Transient)
  float LowerLipIn = 0.0f;

  UPROPERTY(Transient)
  float LipsPress = 0.0f;

  UPROPERTY(Transient)
  float UpperLipUp = 0.0f;

  UPROPERTY(Transient)
  float TongueUp = 0.0f;

  UPROPERTY(Transient)
  float Smile = 0.0f;

  UPROPERTY(Transient)
  float Frown = 0.0f;

  UPROPERTY(Transient)
  float BrowInnerUp = 0.0f;

  UPROPERTY(Transient)
  float BrowOuterUp = 0.0f;

  UPROPERTY(Transient)
  float BrowDown = 0.0f;

  UPROPERTY(Transient)
  float Squint = 0.0f;

  UPROPERTY(Transient)
  float CheekRaise = 0.0f;

  UPROPERTY(Transient)
  float NoseWrinkle = 0.0f;

  UPROPERTY(Transient)
  float ChinRaise = 0.0f;

  UPROPERTY(Transient)
  float EyeWide = 0.0f;

  UPROPERTY(Transient)
  bool bCognitiveGlance = false;

  UPROPERTY(Transient)
  float QuizzicalAsym = 0.0f;

  UPROPERTY(Transient)
  float EmotionHeadRoll = 0.0f;

  UPROPERTY(Transient)
  float EmotionHeadPitch = 0.0f;

  // Tom emocional e reações clínicas sincronizadas pelo PatientLookAtComponent
  UPROPERTY(Transient)
  EPatientEmotionTone CurrentEmotionTone = EPatientEmotionTone::Neutral;

  UPROPERTY(Transient)
  float ForcedHesitation = 0.0f;

  UPROPERTY(Transient)
  float ForcedConcern = 0.0f;

  UPROPERTY(Transient)
  float ForcedPain = 0.0f;

  // Rotação calculada dos olhos (graus) para direcionar os morph targets no
  // UPatientLookAtComponent
  UPROPERTY(Transient, BlueprintReadOnly, Category = "LookAt")
  float EyeYaw = 0.0f;

  UPROPERTY(Transient, BlueprintReadOnly, Category = "LookAt")
  float EyePitch = 0.0f;

protected:
  virtual FAnimInstanceProxy *CreateAnimInstanceProxy() override {
    return new FPatientAnimInstanceProxy(this);
  }

  friend struct FPatientAnimInstanceProxy;
};
