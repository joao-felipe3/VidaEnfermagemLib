#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "PatientVoiceEvaluationComponent.h"
#include "VoiceMicButton.generated.h"

class UMaterialInstanceDynamic;
class USphereComponent;
class UStaticMeshComponent;
class UTextRenderComponent;

/**
 * Botão flutuante de microfone para conversar com o paciente usando só as mãos.
 * Aparece durante o diálogo, perto do aluno: um toque abre o microfone, o toque
 * seguinte envia a fala para avaliação.
 *
 * Para testar fora do diálogo: console "vida.MicButton.ForceShow 1".
 */
UCLASS()
class MEDICALGESTURELIB_API AVoiceMicButton : public AActor
{
	GENERATED_BODY()

public:
	AVoiceMicButton();

	virtual void Tick(float DeltaTime) override;

	void Setup(UPatientVoiceEvaluationComponent* InVoice);

	// Posição em relação à cabeça do aluno (cm): frente, direita, altura
	UPROPERTY(EditAnywhere, Category = "Mic Button")
	FVector HeadOffset = FVector(42.0f, 22.0f, -32.0f);

	// Envia a fala sozinho se o aluno esquecer de tocar de novo
	UPROPERTY(EditAnywhere, Category = "Mic Button")
	float MaxRecordingSeconds = 30.0f;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<USphereComponent> TouchSphere;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UStaticMeshComponent> ButtonMesh;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UTextRenderComponent> TitleText;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UTextRenderComponent> DetailText;

private:
	UFUNCTION()
	void HandleEvaluationCompleted(const FVoiceEvaluationResult& Result);

	bool IsDialogueActive() const;
	bool IsHandTouching() const;
	// Ponto da mão (osso ou ponto de toque) mais próximo de From; false se não há mão rastreada
	bool GetNearestHandPoint(const FVector& From, FVector& OutPoint, FString& OutWho) const;
	void PlaceNearPlayer(const FVector& HeadLocation, float HeadYaw);
	void SetShown(bool bShow);
	void UpdateTouch(float DeltaTime);
	void OnTouched();
	void StopAndSend();
	void ShowMessage(const FString& Title, const FString& Detail, const FLinearColor& Color, float Seconds);
	void UpdateVisual();

	TWeakObjectPtr<UPatientVoiceEvaluationComponent> Voice;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> ButtonMaterial;

	bool bShown = false;
	bool bDialogueActive = false;
	bool bStartedByButton = false;
	bool bTouchArmed = false;
	bool bTestPlaced = false;
	float DebugLogTimer = 0.0f;

	float DialogueCheckTimer = 0.0f;
	float DialogueInactiveTime = 0.0f;
	float HandInsideTime = 0.0f;
	float HandOutsideTime = 0.0f;
	float TouchCooldown = 0.0f;
	float RecordingTime = 0.0f;

	float MessageTimeLeft = 0.0f;
	FString MessageTitle;
	FString MessageDetail;
	FLinearColor MessageColor = FLinearColor::White;
};
