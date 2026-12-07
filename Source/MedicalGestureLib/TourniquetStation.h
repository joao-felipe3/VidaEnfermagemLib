#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "TourniquetStation.generated.h"

class UMaterialInstanceDynamic;
class UPatientProcedureComponent;
class USoundBase;
class USphereComponent;
class UStaticMesh;
class UStaticMeshComponent;
class UTextRenderComponent;

UENUM(BlueprintType)
enum class ETourniquetStepPhase : uint8 {
  Idle,
  PickFromTray,
  CarryToArm,
  WrapAroundArm,
  TightenOnArm,
  TightenedMonitor,
  ReleaseOnArm
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnTourniquetStepEvent);

/**
 * Orquestra a interação física e feedback 3D do garroteamento nas Etapas 10 e 13:
 * 1) Pegar o garrote real na bandeja (pinça ou contato mantido)
 * 2) Carregar o garrote centralizado na palma até o bíceps direito (7-10 cm acima do cotovelo)
 * 3) Envolver fisicamente o braço contornando o bíceps em arco com faixa azul progressiva
 * 4) Puxar a trava para cima rumo ao ombro (validando pontas p/ cima EERP-USP)
 * 5) Soltar na trava durante a Etapa 13
 */
UCLASS(Blueprintable, BlueprintType)
class MEDICALGESTURELIB_API ATourniquetStation : public AActor {
  GENERATED_BODY()

public:
  ATourniquetStation();

  virtual void BeginPlay() override;
  virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
  virtual void Tick(float DeltaTime) override;

  UFUNCTION(BlueprintCallable, Category = "Procedure|Tourniquet",
            meta = (WorldContext = "WorldContextObject"))
  static ATourniquetStation *
  GetOrSpawnStation(const UObject *WorldContextObject);

  UFUNCTION(BlueprintCallable, Category = "Procedure|Tourniquet")
  void ActivateApplyStep(UPatientProcedureComponent *InProcComp);

  UFUNCTION(BlueprintCallable, Category = "Procedure|Tourniquet")
  void ActivateReleaseStep(UPatientProcedureComponent *InProcComp);

  UFUNCTION(BlueprintCallable, Category = "Procedure|Tourniquet")
  void ForceAdvanceDebug();

  UFUNCTION(BlueprintPure, Category = "Procedure|Tourniquet")
  ETourniquetStepPhase GetCurrentPhase() const { return CurrentPhase; }

  UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
  TObjectPtr<USphereComponent> InteractionTrigger = nullptr;

  UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
  TObjectPtr<USceneComponent> HeldTourniquetPivot = nullptr;

  UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
  TObjectPtr<UStaticMeshComponent> HeldTourniquetMesh = nullptr;

  UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
  TObjectPtr<UTextRenderComponent> PromptText = nullptr;

  UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
  TObjectPtr<UTextRenderComponent> TimerText = nullptr;

  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Procedure|Tourniquet")
  float TouchDistanceCm = 19.0f;

  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Procedure|Tourniquet")
  float PinchThresholdCm = 4.8f;

  UPROPERTY(BlueprintAssignable, Category = "Procedure|Tourniquet")
  FOnTourniquetStepEvent OnTourniquetAppliedCompleted;

  UPROPERTY(BlueprintAssignable, Category = "Procedure|Tourniquet")
  FOnTourniquetStepEvent OnTourniquetReleasedCompleted;

private:
  static constexpr int32 NumWrapSegments = 18;
  static constexpr float RequiredWrapArcDeg = 205.0f;

  bool ResolveTrayDropLocation(FVector &OutTrayLoc) const;
  bool DetectAnyHandAt(const FVector &TargetWorldLoc, float RadiusCm,
                       bool &bOutLeftHand) const;
  bool GetHandPalmAndPinch(bool bLeftHand, FTransform &OutPalmTransform,
                           float &OutPinchDistanceCm,
                           bool &bOutHasPinch) const;
  void ConfigureBuckleMeshMaterials(UStaticMeshComponent *MeshComp) const;
  void EnsureVisualHelpers();
  void HideAllGuides();
  void UpdateArmGuideRing(const FVector &BandLoc, const FVector &ArmAxis,
                          const FVector &AnteriorDir, float AntRadius,
                          float LatRadius, float StartAngleRad,
                          float ProgressAlpha, bool bShowWrapArc,
                          bool bTooLowWarning);
  void UpdatePullArrow(const FVector &BuckleSpot, const FVector &ArmAxis,
                       const FVector &AnteriorDir, bool bVisible);
  void OrientBillboardText(UTextRenderComponent *TextComp) const;
  void UpdateTimerVisual(float DeltaTime);
  void PlayShortSnapSound(const FVector &WorldLoc, float Volume,
                          float Pitch) const;
  void FinishTightenStep(bool bUpwardTips);

  TWeakObjectPtr<UPatientProcedureComponent> ProcCompPtr;

  UPROPERTY(Transient)
  TArray<TObjectPtr<UStaticMeshComponent>> GuideRingMeshes;

  UPROPERTY(Transient)
  TArray<TObjectPtr<UStaticMeshComponent>> WrapArcMeshes;

  UPROPERTY(Transient)
  TObjectPtr<UStaticMeshComponent> GuideDotMesh = nullptr;

  UPROPERTY(Transient)
  TObjectPtr<UStaticMeshComponent> PullArrowShaftMesh = nullptr;

  UPROPERTY(Transient)
  TObjectPtr<UStaticMeshComponent> PullArrowHeadMesh = nullptr;

  UPROPERTY(Transient)
  TObjectPtr<UMaterialInstanceDynamic> GuideRingMat = nullptr;

  UPROPERTY(Transient)
  TObjectPtr<UMaterialInstanceDynamic> GuideDotMat = nullptr;

  UPROPERTY(Transient)
  TObjectPtr<UMaterialInstanceDynamic> PullArrowMat = nullptr;

  UPROPERTY(Transient)
  TObjectPtr<USoundBase> SnapSound = nullptr;

  ETourniquetStepPhase CurrentPhase = ETourniquetStepPhase::Idle;
  FVector TrayLocation = FVector::ZeroVector;
  FVector HeldBaseScale = FVector(1.0f);
  FVector HeldCenterOffset = FVector::ZeroVector;

  FVector PickupStartLoc = FVector::ZeroVector;
  FRotator PickupStartRot = FRotator::ZeroRotator;
  FVector LockPullOriginLoc = FVector::ZeroVector;

  float WrapStartAngleRad = 0.0f;
  float LastWrapAngleRad = 0.0f;
  float WrappedSignedDeg = 0.0f;
  float WrapProgress = 0.0f;
  float AwayFromArmTime = 0.0f;

  bool bCarrierIsLeftHand = false;
  bool bApplyStepNotified = false;
  bool bReleaseStepNotified = false;
  bool bWaitHandClearBeforeAction = false;
  bool bIsPullingLock = false;

  float AnimTime = 0.0f;
  float GraceTimer = 0.0f;
  float GrabHoldProgress = 0.0f;
  float PlaceHoldProgress = 0.0f;
  float LockPullHoldTime = 0.0f;
  float ReleaseHoldProgress = 0.0f;
  float PickupInterpAlpha = 1.0f;
  float TooLowCooldown = 0.0f;
  float HideTimerAfterRelease = -1.0f;
};
