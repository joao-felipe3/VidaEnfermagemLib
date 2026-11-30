// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "PatientLookAtComponent.generated.h"

class UAnimSequenceBase;
class UPatientAnimInstance;
class UPatientVoiceComponent;
class USkeletalMeshComponent;

// Faz o paciente olhar para o estudante (cabeça e olhos) quando ele se aproxima ou quando o paciente
// fala, com pequenos movimentos de cabeça para não parecer um boneco estático. Também anima o rosto:
// piscadas, sobrancelhas que acompanham a fala, leve preocupação de fundo e sorriso ao ser abordado.
//
// No BeginPlay troca a animação da malha por UPatientAnimInstance, que toca a mesma pose base
// (a "Anim to Play" configurada na cena, ex.: Sitted) e aplica o olhar por cima.
// Tom emocional da fala e reação do paciente
UENUM(BlueprintType)
enum class EPatientEmotionTone : uint8
{
	Neutral UMETA(DisplayName = "Neutro / Cooperativo"),
	Confused UMETA(DisplayName = "Confuso / Incerteza / Estranhamento"),
	Anxious UMETA(DisplayName = "Ansioso / Apreensivo com Agulha"),
	Defensive UMETA(DisplayName = "Alerta / Defensivo / Sobressalto"),
	Relieved UMETA(DisplayName = "Aliviado / Tranquilo / Acolhedor"),
	Thinking UMETA(DisplayName = "Pensativo / Reflexivo / Hesitante")
};

UCLASS(ClassGroup = (Animation), meta = (BlueprintSpawnableComponent))
class MEDICALGESTURELIB_API UPatientLookAtComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UPatientLookAtComponent();

	// Pose do corpo; vazio = usa a "Anim to Play" da malha (modo Use Animation Asset)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "LookAt")
	TObjectPtr<UAnimSequenceBase> BasePose;

	// Pose de sobreposição dos braços (ex.: Sitted_Ajustado para manter o braço na cadeira enquanto BasePose anima as pernas)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "LookAt")
	TObjectPtr<UAnimSequenceBase> ArmOverlayPose;

	// Pose de sobreposição do braço na coleta (Sitted_Collecting_Closed)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "LookAt")
	TObjectPtr<UAnimSequenceBase> CollectionArmPose;

	// Transição para a pose de coleta na calha (0.0 = repouso, 1.0 = calha de coleta)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "LookAt", meta = (ClampMin = "0", ClampMax = "1"))
	float ArmCollectionAlpha = 0.0f;

	// Distância (cm) em que o estudante "começa a interação" e o paciente passa a olhar para ele
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "LookAt", meta = (ClampMin = "0"))
	float EngageDistance = 500.0f;

	// Offset no alvo do olhar em cm (ajuste fino no Details; Z > 0 mira mais alto, Z < 0 mais baixo)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "LookAt")
	FVector TargetOffset = FVector::ZeroVector;

	// Offset procedural de translação de todo o corpo (cm; no espaço do personagem, Y > 0 move para a esquerda da tela / centro da cadeira)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PoseAdjust")
	FVector BodyOffset = FVector(0.0f, 4.5f, 0.0f);

	// Offset procedural da clavícula direita para projetar ombro suavemente à frente ao estender
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PoseAdjust")
	FRotator RightClavicleOffset = FRotator::ZeroRotator;

	// Offset procedural do braço direito para evitar que o braço colida com a calha de coleta
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PoseAdjust")
	FRotator RightArmOffset = FRotator(0.0f, -6.0f, 4.0f);

	// Offset procedural do antebraço direito (Pitch > 0 eleva a mão suavemente para repousar no apoio)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PoseAdjust")
	FRotator RightForeArmOffset = FRotator(4.0f, 0.0f, 0.0f);

	// Offset procedural da mão direita para repousar confortavelmente sobre o apoio/calha
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PoseAdjust")
	FRotator RightHandOffset = FRotator(2.0f, 0.0f, 0.0f);

	// Offset procedural do braço esquerdo (Roll > 0 fecha cotovelo para junto do tronco; Pitch ~0 repousa sobre a coxa)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PoseAdjust")
	FRotator LeftArmOffset = FRotator(0.0f, -4.0f, 18.0f);

	// Offset procedural do antebraço esquerdo para manter a mão apoiada na coxa esquerda
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PoseAdjust")
	FRotator LeftForeArmOffset = FRotator(2.0f, 0.0f, 0.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PoseAdjust")
	FRotator LeftHandOffset = FRotator::ZeroRotator;

	// Offset de inclinação da coluna/tronco (Pitch em graus; > 0 reclina mais no encosto, < 0 inclina para a frente)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PoseAdjust")
	float TorsoPitchOffset = 0.0f;

	// Olhar para o estudante sempre que o paciente estiver falando, mesmo de longe
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "LookAt")
	bool bLookWhileSpeaking = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "LookAt|Limits", meta = (ClampMin = "0", ClampMax = "85"))
	float MaxHeadYaw = 65.0f;

	// Limite máximo de inclinação vertical da cabeça para cima (essencial para paciente sentado olhar para o enfermeiro em pé em VR)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "LookAt|Limits", meta = (ClampMin = "0", ClampMax = "85"))
	float MaxHeadPitch = 65.0f;

	// Limite máximo de inclinação vertical da cabeça para baixo (olhar para o colo / mãos)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "LookAt|Limits", meta = (ClampMin = "0", ClampMax = "60"))
	float MaxHeadPitchDown = 35.0f;

	// Inverte o sinal da inclinação vertical (Pitch) caso a rotação no esqueleto vá na direção oposta
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "LookAt|Limits")
	bool bInvertHeadPitch = false;

	// Offset adicional em graus para a inclinação da cabeça (útil para elevar o queixo e compensar a curvatura sentada)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "LookAt|Limits")
	float HeadPitchOffset = 0.0f;

	// Offset adicional em graus para ajuste horizontal (Yaw) da cabeça (positivo = vira para a esquerda do enfermeiro/tela, negativo = esquerda do paciente)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "LookAt|Limits")
	float HeadYawOffset = 2.0f;

	// Offset adicional em graus para ajuste fino horizontal (Yaw) dos olhos
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "LookAt|Limits")
	float EyeYawOffset = 0.0f;

	// Offset adicional em graus para ajuste fino vertical (Pitch) dos olhos
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "LookAt|Limits")
	float EyePitchOffset = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "LookAt|Limits", meta = (ClampMin = "0", ClampMax = "45"))
	float MaxEyeYaw = 25.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "LookAt|Limits", meta = (ClampMin = "0", ClampMax = "40"))
	float MaxEyePitch = 25.0f;

	// Rapidez com que a cabeça vira (maior = mais rápido)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "LookAt", meta = (ClampMin = "0.5"))
	float HeadSpeed = 3.5f;

	// Morph targets de expressão criados por Tools/LipSync/criar_visemas_remy.py; vazio = ignora
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Face")
	FName BlinkMorph = TEXT("Blink");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Face")
	FName BrowUpMorph = TEXT("BrowUp");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Face")
	FName BrowDownMorph = TEXT("BrowDown");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Face")
	FName SmileMorph = TEXT("Smile");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Face")
	FName SquintMorph = TEXT("Squint");

	// Morph targets de musculatura facial anatômica (FACS AU)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Face")
	FName BrowInnerUpMorph = TEXT("BrowInnerUp");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Face")
	FName MouthFrownMorph = TEXT("MouthFrown");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Face")
	FName NoseWrinkleMorph = TEXT("NoseWrinkle");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Face")
	FName ChinRaiseMorph = TEXT("ChinRaise");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Face")
	FName CheekCompressMorph = TEXT("CheekCompress");

	// Morph targets de rotação dos olhos (para rigs sem ossos de olho como Mixamo)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Face")
	FName EyeLookLeftMorph = TEXT("EyeLookLeft");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Face")
	FName EyeLookRightMorph = TEXT("EyeLookRight");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Face")
	FName EyeLookUpMorph = TEXT("EyeLookUp");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Face")
	FName EyeLookDownMorph = TEXT("EyeLookDown");

	// Intervalo aleatório entre piscadas, em segundos (pessoas piscam a cada 2-6 s)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Face", meta = (ClampMin = "0.5"))
	FVector2D BlinkInterval = FVector2D(2.0f, 5.0f);

	// Sorriso no repouso: 0.0 mantém a boca 100% natural, relaxada e anatômica
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Face", meta = (ClampMin = "0", ClampMax = "1"))
	float BaseSmile = 0.0f;

	// Preocupação de fundo (sobrancelhas franzidas): leve concentração clínica natural
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Face", meta = (ClampMin = "0", ClampMax = "1"))
	float BaseConcern = 0.10f;

	// Sorriso educado ao ser cumprimentado pelo estudante
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Face", meta = (ClampMin = "0", ClampMax = "1"))
	float GreetingSmile = 0.40f;

	// Elevação expressiva das sobrancelhas nos picos de fala conversacional (prosódia)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Face", meta = (ClampMin = "0", ClampMax = "1"))
	float SpeechBrowRaise = 0.45f;

	// Tom emocional ativo que modula as expressões faciais
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Face|Emotion")
	EPatientEmotionTone CurrentEmotionTone = EPatientEmotionTone::Neutral;

	// Força um tom emocional específico (Duration < 0 mantém ativo enquanto durar a fala atual)
	UFUNCTION(BlueprintCallable, Category = "Face|Emotion")
	void SetEmotionTone(EPatientEmotionTone NewTone, float Duration = -1.0f);

	// Obtém o tom emocional atualmente ativo
	UFUNCTION(BlueprintPure, Category = "Face|Emotion")
	EPatientEmotionTone GetEmotionTone() const { return CurrentEmotionTone; }

	// Detecta o tom emocional a partir do identificador da fala e seu texto
	UFUNCTION(BlueprintPure, Category = "Face|Emotion")
	static EPatientEmotionTone DetectEmotionFromLine(FName LineId, const FString& LineText);

	// Avalia o tom emocional e desvio de olhar cognitivo no timestamp atual da fala (multi-fase / variação no meio da resposta)
	UFUNCTION(BlueprintPure, Category = "Face|Emotion")
	static EPatientEmotionTone GetEmotionToneForLineAtTime(FName LineId, const FString& LineText, float SpeechTime, bool& bOutCognitiveGlance);

	// Força uma expressão por alguns segundos (ex.: BrowDown 0.8 ao ver a agulha). 0..1 cada
	UFUNCTION(BlueprintCallable, Category = "Face")
	void SetExpression(float Smile, float BrowUp, float BrowDown, float Duration = 2.0f);

	// Força uma reação clínica específica (dor aguda/punção, preocupação/ansiedade, dúvida/hesitação). 0..1 cada
	UFUNCTION(BlueprintCallable, Category = "Face")
	void SetClinicalReaction(float InPain, float InConcern, float InHesitation, float Duration = 2.0f);

	// Pisca agora (ex.: ao ser surpreendido)
	UFUNCTION(BlueprintCallable, Category = "Face")
	void Blink();

	// Força o olhar ligado ou desligado (ex.: durante a coleta, olhar para o braço)
	UFUNCTION(BlueprintCallable, Category = "LookAt")
	void SetLookOverride(bool bEnable, bool bLook);

	// Olha para um ponto do mundo em vez do estudante; ZeroVector volta para o estudante
	UFUNCTION(BlueprintCallable, Category = "LookAt")
	void SetLookTarget(FVector WorldLocation);

	UFUNCTION(BlueprintPure, Category = "LookAt")
	bool IsEngaged() const { return Engagement > 0.5f; }

protected:
	virtual void BeginPlay() override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

private:
	void EnsureInitialized();
	void UpdateFace(float DeltaTime, bool bSpeaking, float Speech);

	TWeakObjectPtr<USkeletalMeshComponent> Mesh;
	TWeakObjectPtr<USkeletalMeshComponent> FaceMesh;
	TWeakObjectPtr<UPatientVoiceComponent> Voice;
	TWeakObjectPtr<UPatientAnimInstance> AnimInstance;
	TWeakObjectPtr<UPatientAnimInstance> FaceAnimInstance;
	FVector CustomTarget = FVector::ZeroVector;
	bool bOverride = false;
	bool bOverrideLook = false;
	float Engagement = 0.0f;

	// Rosto
	float BlinkTime = -1.0f;      // tempo desde o início da piscada atual (<0 = sem piscada)
	float NextBlink = 0.0f;
	bool bDoubleBlink = false;
	float GreetTime = -1.0f;      // tempo desde que o estudante chegou perto
	float ExpressionTime = 0.0f;  // segundos restantes da expressão forçada
	FVector ForcedExpression = FVector::ZeroVector;  // Smile, BrowUp, BrowDown
	float ClinicalReactionTime = 0.0f;
	float ForcedPain = 0.0f;
	float ForcedConcern = 0.0f;
	float ForcedHesitation = 0.0f;

	float Smile = 0.0f;
	float BrowUp = 0.0f;
	float BrowDown = 0.0f;
	float Squint = 0.0f;
	float BrowInnerUp = 0.0f;
	float MouthFrown = 0.0f;
	float NoseWrinkle = 0.0f;
	float ChinRaise = 0.0f;
	float CheekCompress = 0.0f;
	float SpeechPeak = 0.0f;
	float SpeechActivity = 0.0f;
	bool bWasSpeaking = false;
	float EmotionToneDuration = 0.0f;
	float QuizzicalAsym = 0.0f;
	float EmotionHeadRoll = 0.0f;
	float EmotionHeadPitch = 0.0f;
	float EyeWide = 0.0f;
	bool bCognitiveGlance = false;
};
