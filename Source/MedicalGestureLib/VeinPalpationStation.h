#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "PatientProcedureComponent.h"
#include "VeinPalpationStation.generated.h"

class UMaterialInstanceDynamic;
class USoundBase;
class UStaticMeshComponent;
class UTextRenderComponent;

UENUM(BlueprintType)
enum class EVeinPalpationPhase : uint8 {
  Idle,
  PalpateVeins,
  SelectVein,
  Completed
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnVeinPalpationCompleted,
                                            EVeinType, SelectedVein);

/**
 * Orquestra a palpação tátil real e a seleção clínica das veias da fossa cubital
 * (Etapas 11 e 12) diretamente sobre as veias desenhadas na pele do paciente.
 */
UCLASS(Blueprintable, BlueprintType)
class MEDICALGESTURELIB_API AVeinPalpationStation : public AActor {
  GENERATED_BODY()

public:
  AVeinPalpationStation();

  virtual void BeginPlay() override;
  virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
  virtual void Tick(float DeltaTime) override;

  UFUNCTION(BlueprintCallable, Category = "Procedure|Veins",
            meta = (WorldContext = "WorldContextObject"))
  static AVeinPalpationStation *
  GetOrSpawnStation(const UObject *WorldContextObject);

  UFUNCTION(BlueprintCallable, Category = "Procedure|Veins")
  void ActivateStep(UPatientProcedureComponent *InProcComp);

  UFUNCTION(BlueprintCallable, Category = "Procedure|Veins")
  void ForceAdvanceDebug();

  UFUNCTION(BlueprintPure, Category = "Procedure|Veins")
  EVeinPalpationPhase GetCurrentPhase() const { return CurrentPhase; }

  UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
  TObjectPtr<UTextRenderComponent> PromptText = nullptr;

  UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
  TObjectPtr<UTextRenderComponent> ClinicalDetailText = nullptr;

  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Procedure|Veins")
  float VeinTouchRadiusCm = 4.8f;

  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Procedure|Veins")
  float PinchThresholdCm = 4.8f;

  UPROPERTY(BlueprintAssignable, Category = "Procedure|Veins")
  FOnVeinPalpationCompleted OnVeinPalpationCompleted;

private:
  void EnsureVeinMarkers();
  void HideAllMarkers();
  void UpdateMarkersVisual(float DeltaTime);
  void CompleteSelection(EVeinType ChosenVein);
  bool FindClosestFingerToVeins(EVeinType &OutClosestVein, float &OutDistCm,
                                bool &bOutPinching, bool &bOutHasPinch) const;
  void OrientBillboardText(UTextRenderComponent *TextComp) const;
  void PlaySoftFeedback(const FVector &WorldLoc, float Volume,
                        float Pitch) const;

  TWeakObjectPtr<UPatientProcedureComponent> ProcCompPtr;

  UPROPERTY(Transient)
  TArray<TObjectPtr<UStaticMeshComponent>> VeinMarkerMeshes;

  UPROPERTY(Transient)
  TArray<TObjectPtr<UMaterialInstanceDynamic>> VeinMarkerMats;

  UPROPERTY(Transient)
  TObjectPtr<USoundBase> TouchSound = nullptr;

  EVeinPalpationPhase CurrentPhase = EVeinPalpationPhase::Idle;
  TSet<EVeinType> PalpatedVeins;
  EVeinType HoveredVein = EVeinType::MedianaCubital;
  bool bHasHoveredVein = false;
  float HoverHoldTime = 0.0f;
  float AnimTime = 0.0f;
  float GraceTimer = 0.0f;
  float HideTimer = -1.0f;
  bool bCompletionNotified = false;
};
