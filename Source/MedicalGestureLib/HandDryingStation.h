#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "HandDryingStation.generated.h"

class UMaterialInstanceDynamic;
class USoundBase;
class USphereComponent;
class UStaticMesh;
class UStaticMeshComponent;
class UTextRenderComponent;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnHandDried, bool, bIsLeftHand);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnBothHandsDried);

/**
 * Estação interativa de secagem das mãos com papel-toalha após lavagem/sabão.
 * Posiciona a bolha na saída inferior do dispenser branco da cena, usa a malha
 * dobrada do papel-toalha, exibe gotículas secando nas mãos e anima o puxar e
 * friccionar do papel.
 */
UCLASS(Blueprintable, BlueprintType)
class MEDICALGESTURELIB_API AHandDryingStation : public AActor {
  GENERATED_BODY()

public:
  AHandDryingStation();

  virtual void BeginPlay() override;
  virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
  virtual void Tick(float DeltaTime) override;

  /** Localiza uma estação existente no mundo ou instancia uma nova junto ao papel-toalha */
  UFUNCTION(BlueprintCallable, Category = "Hand Hygiene",
            meta = (WorldContext = "WorldContextObject"))
  static AHandDryingStation *
  GetOrSpawnStation(const UObject *WorldContextObject);

  /** Inicia a etapa de secagem das mãos (chamado por BP_DryHands_Step ou pelo diretor) */
  UFUNCTION(BlueprintCallable, Category = "Hand Hygiene")
  void ActivateDryingStep(bool bFromStoryBlueprint = true);

  /** Reinicia os estados e oculta o guia visual da estação */
  UFUNCTION(BlueprintCallable, Category = "Hand Hygiene")
  void ResetDryingStep();

  /** Conclui imediatamente a secagem (útil para depuração sem HMD) */
  UFUNCTION(BlueprintCallable, Category = "Hand Hygiene")
  void ForceCompleteDrying();

  UFUNCTION(BlueprintPure, Category = "Hand Hygiene")
  bool IsStationActive() const { return bIsActive; }

  UFUNCTION(BlueprintPure, Category = "Hand Hygiene")
  bool AreBothHandsDried() const { return bLeftHandDried && bRightHandDried; }

  UFUNCTION(BlueprintPure, Category = "Hand Hygiene")
  bool WasActivatedByBlueprintStep() const { return bActivatedByBlueprintStep; }

  /** Trigger esférico na saída de papel do dispenser */
  UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
  TObjectPtr<USphereComponent> DryingTrigger = nullptr;

  /** Esfera guia fallback caso BP_ActionBubble não carregue */
  UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
  TObjectPtr<UStaticMeshComponent> GuideSphereMesh = nullptr;

  /** Folha pendente saindo pela fenda do dispenser */
  UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
  TObjectPtr<USceneComponent> DispenserPaperRoot = nullptr;

  UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
  TObjectPtr<UStaticMeshComponent> DispenserSheetMesh = nullptr;

  /** Folha puxada que acompanha e enxuga as mãos do aluno */
  UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
  TObjectPtr<USceneComponent> HandTowelRoot = nullptr;

  UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
  TObjectPtr<UStaticMeshComponent> HandTowelSheetMesh = nullptr;

  /** Texto 3D com billboard voltado para o aluno indicando o progresso */
  UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
  TObjectPtr<UTextRenderComponent> PromptText = nullptr;

  /** Deslocamento a partir da saída inferior do dispenser (frente / altura) */
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hand Hygiene")
  float SlotForwardOffsetCm = 4.5f;

  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hand Hygiene")
  float SlotVerticalOffsetCm = -5.5f;

  /** Raio de proximidade dos ossos/componentes das mãos VR em cm */
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hand Hygiene")
  float HandTouchDistanceCm = 22.0f;

  /** Tempo contínuo de contato/fricção por mão (s) para considerá-la seca */
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hand Hygiene")
  float RequiredDrySeconds = 1.05f;

  /** Som opcional ao puxar/secar e concluir (fallback silencioso se nulo) */
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hand Hygiene")
  TObjectPtr<USoundBase> DryCompleteSound = nullptr;

  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hand Hygiene")
  TObjectPtr<USoundBase> PaperRustleSound = nullptr;

  UPROPERTY(BlueprintAssignable, Category = "Hand Hygiene")
  FOnHandDried OnHandDried;

  UPROPERTY(BlueprintAssignable, Category = "Hand Hygiene")
  FOnBothHandsDried OnBothHandsDried;

private:
  bool ResolveDispenserPlacement(FVector &OutSlotLocation,
                                 FVector &OutForwardDir) const;
  void ConfigurePaperMeshes();
  void CreateWaterDroplets(UStaticMesh *SphereObj, UMaterialInterface *DropletMat);
  void UpdateWaterDroplets(float DeltaTime);
  void HideWaterDroplets();
  void SpawnNativeBubble();
  void DestroyNativeBubble();
  void SetNativeBubbleState(FName FunctionName, bool bArg = false);

  bool GetHandCenterWorld(bool bLeftHand, FVector &OutCenter) const;
  void DetectActiveHands(bool &bOutLeftTouching, bool &bOutRightTouching) const;
  void UpdateVisuals(float DeltaTime, bool bLeftTouching, bool bRightTouching);
  void CompleteDrying();

  UPROPERTY(Transient)
  TObjectPtr<AActor> SpawnedNativeBubble = nullptr;

  UPROPERTY(Transient)
  TObjectPtr<UMaterialInstanceDynamic> GuideMaterial = nullptr;

  UPROPERTY(Transient)
  TObjectPtr<UMaterialInstanceDynamic> PaperMaterial = nullptr;

  UPROPERTY(Transient)
  TObjectPtr<UMaterialInstanceDynamic> DropletMaterial = nullptr;

  UPROPERTY(Transient)
  TArray<TObjectPtr<UStaticMeshComponent>> LeftHandDroplets;

  UPROPERTY(Transient)
  TArray<TObjectPtr<UStaticMeshComponent>> RightHandDroplets;

  FVector DispenserSlotLocation = FVector::ZeroVector;
  FVector DispenserForwardDir = FVector(0.0f, 1.0f, 0.0f);
  FVector BaseLocation = FVector::ZeroVector;
  FVector DispenserSheetBaseScale = FVector(0.002f, 0.16f, 0.14f);
  FVector DispenserSheetBaseOffset = FVector(0.0f, 0.0f, -7.0f);
  FRotator DispenserSheetBaseRot = FRotator::ZeroRotator;
  FVector HandTowelBaseScale = FVector(0.13f, 0.14f, 0.006f);
  FVector HandTowelBaseOffset = FVector::ZeroVector;
  FRotator HandTowelBaseRot = FRotator::ZeroRotator;

  bool bHasResolvedAnchor = false;
  bool bIsActive = false;
  bool bActivatedByBlueprintStep = false;
  bool bPaperPulledFromDispenser = false;
  bool bCarrierIsLeftHand = false;
  bool bLeftHandDried = false;
  bool bRightHandDried = false;
  bool bCompleted = false;

  float LeftDryTime = 0.0f;
  float RightDryTime = 0.0f;
  float GraceTimer = 0.0f;
  float AnimTime = 0.0f;
  float PullTransitionAlpha = 0.0f;
  float PullTimestamp = 0.0f;
  float RustleCooldown = 0.0f;
  float HideAfterCompletionTimer = -1.0f;
};
