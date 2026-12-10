#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "PatientProcedureComponent.h"
#include "ProcedureStepActors.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnProcedureStepFinished);

/**
 * Classe base em C++ para as etapas do procedimento de enfermagem.
 * Compatível diretamente com o fluxo do Storyteller e BP_StepBase.
 */
UCLASS(Blueprintable, BlueprintType)
class MEDICALGESTURELIB_API AProcedureStepBase : public AActor {
  GENERATED_BODY()

public:
  AProcedureStepBase();

  virtual void BeginPlay() override;

  /** Número da etapa segundo o roteiro oficial da EERP-USP (1 a 57) */
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Procedure")
  int32 StepNumber = 0;

  /** Título da etapa clínica */
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Procedure")
  FString StepTitle = TEXT("Etapa Clínica");

  /** Criticidade segundo referencial da EERP-USP */
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Procedure")
  EClinicalStepCriticality Criticality = EClinicalStepCriticality::C;

  /** Se a etapa já foi concluída com sucesso */
  UPROPERTY(BlueprintReadOnly, Category = "Procedure")
  bool bIsFinished = false;

  /** Delegate disparado quando a etapa é concluída para avançar o Storyteller
   */
  UPROPERTY(BlueprintAssignable, Category = "Procedure")
  FOnProcedureStepFinished OnStepFinished;

  /** Finaliza a etapa e notifica o Storyteller */
  UFUNCTION(BlueprintCallable, Category = "Procedure")
  virtual void FinishStep();

  /** Localiza o componente de procedimento no paciente da cena */
  UFUNCTION(BlueprintCallable, Category = "Procedure")
  UPatientProcedureComponent *GetPatientProcedure() const;

protected:
  mutable TWeakObjectPtr<UPatientProcedureComponent> CachedProcedureComp;
};

// ============================================================================
// ETAPA 8: POSICIONAR O BRAÇO DO PACIENTE (C)
// ============================================================================

UCLASS(Blueprintable, BlueprintType)
class MEDICALGESTURELIB_API AStep08_PositionArm : public AProcedureStepBase {
  GENERATED_BODY()

public:
  AStep08_PositionArm();
  virtual void BeginPlay() override;

  /** Solicita ao paciente que estenda o braço na calha estável */
  UFUNCTION(BlueprintCallable, Category = "Procedure")
  void RequestArmPositioning();

private:
  UFUNCTION()
  void HandleArmPositionChanged(bool bInCollectionPose);
};

// ============================================================================
// ETAPA 9: EXPOR O BRAÇO DO PACIENTE (C)
// ============================================================================

UCLASS(Blueprintable, BlueprintType)
class MEDICALGESTURELIB_API AStep09_ExposeArm : public AProcedureStepBase {
  GENERATED_BODY()

public:
  AStep09_ExposeArm();
  virtual void BeginPlay() override;

  /** Pede ao paciente para arregaçar a manga direita */
  UFUNCTION(BlueprintCallable, Category = "Procedure")
  void RequestSleeveRoll();

private:
  UFUNCTION()
  void HandleArmExposed(bool bIsExposed);
};

// ============================================================================
// ETAPA 10: COLOCAR E APERTAR O TORNIQUETE (EC)
// ============================================================================

UCLASS(Blueprintable, BlueprintType)
class MEDICALGESTURELIB_API AStep10_ApplyTourniquet
    : public AProcedureStepBase {
  GENERATED_BODY()

public:
  AStep10_ApplyTourniquet();
  virtual void BeginPlay() override;

  /** Chamado quando o jogador amarra o garrote com as pontas para cima */
  UFUNCTION(BlueprintCallable, Category = "Procedure")
  void ConfirmTourniquetApplied(bool bUpwardTips = true);

private:
  UFUNCTION()
  void HandleTourniquetChanged(ETourniquetState NewState, float Duration);
};

// ============================================================================
// ETAPAS 11 & 12: INSPECIONAR, PALPAR E SELECIONAR A VEIA (EC / MC - RF04)
// ============================================================================

UCLASS(Blueprintable, BlueprintType)
class MEDICALGESTURELIB_API AStep11_12_VeinSelection
    : public AProcedureStepBase {
  GENERATED_BODY()

public:
  AStep11_12_VeinSelection();
  virtual void BeginPlay() override;

  /** Registra a palpação tátil da veia */
  UFUNCTION(BlueprintCallable, Category = "Procedure")
  void Palpate(EVeinType Vein);

  /** Seleciona a veia definitiva para a punção */
  UFUNCTION(BlueprintCallable, Category = "Procedure")
  void ChooseVein(EVeinType Vein);

private:
  bool bHasPalpated = false;

  UFUNCTION()
  void HandleVeinPalpated(EVeinType Vein, float Turgor);

  UFUNCTION()
  void HandleVeinSelected(EVeinType Vein, bool bIsOptimal,
                          const FString &Feedback);
};

// ============================================================================
// ETAPA 13: REMOVER O TORNIQUETE PRÉ-EXAME (EC)
// ============================================================================

UCLASS(Blueprintable, BlueprintType)
class MEDICALGESTURELIB_API AStep13_ReleaseTourniquet
    : public AProcedureStepBase {
  GENERATED_BODY()

public:
  AStep13_ReleaseTourniquet();
  virtual void BeginPlay() override;

  /** Desarma o torniquete para evitar hemoconcentração */
  UFUNCTION(BlueprintCallable, Category = "Procedure")
  void Release();

private:
  UFUNCTION()
  void HandleTourniquetChanged(ETourniquetState NewState, float Duration);
};

// ============================================================================
// ETAPAS 15 & 16: REUNIR MATERIAIS NA BANDEJA (MC)
// ============================================================================

UCLASS(Blueprintable, BlueprintType)
class MEDICALGESTURELIB_API AStep15_16_GatherTrayMaterials
    : public AProcedureStepBase {
  GENERATED_BODY()

public:
  AStep15_16_GatherTrayMaterials();
  virtual void BeginPlay() override;

  /** Adiciona um material à bandeja */
  UFUNCTION(BlueprintCallable, Category = "Procedure")
  void PlaceItemOnTray(EClinicalMaterialItem Item);

private:
  UFUNCTION()
  void HandleTrayUpdated(EClinicalMaterialItem Item, bool bComplete);
};

// ============================================================================
// ALVO INTERATIVO VR (BOLHA DE AÇÃO COM BILLBOARD 3D PARA ETAPAS)
// ============================================================================

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnProcedureTargetInteracted, int32,
                                            StepNumber);

UCLASS(Blueprintable, BlueprintType)
class MEDICALGESTURELIB_API AProcedureInteractiveTarget : public AActor {
  GENERATED_BODY()

public:
  AProcedureInteractiveTarget();

  virtual void BeginPlay() override;
  virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
  virtual void Tick(float DeltaTime) override;

  UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
  class USceneComponent *TargetRoot;

  UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
  class USphereComponent *OverlapSphere;

  UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
  class UStaticMeshComponent *BubbleMesh;

  UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
  class UTextRenderComponent *TitleText;

  UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
  class UTextRenderComponent *DescriptionText;

  /** Número da etapa associada (8, 9, 10, 11, 13, 16) */
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Target")
  int32 StepNumber = 8;

  /** Título formatado com criticidade */
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Target")
  FString StepTitle = TEXT("ETAPA 8 [CRÍTICA]");

  /** Instrução detalhada em português */
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Target")
  FString Instruction =
      TEXT("Posicione o braço do paciente na calha com a palma para cima");

  /** Delegate disparado quando o usuário toca ou clica no alvo */
  UPROPERTY(BlueprintAssignable, Category = "Target")
  FOnProcedureTargetInteracted OnTargetInteracted;

  UFUNCTION(BlueprintCallable, Category = "Target")
  void TriggerInteraction();

  void SetupTarget(int32 InStepNumber, const FString &InTitle,
                   const FString &InInstruction,
                   const FVector &InWorldLocation);

protected:
  UFUNCTION()
  void HandleOverlap(UPrimitiveComponent *OverlappedComponent,
                     AActor *OtherActor, UPrimitiveComponent *OtherComp,
                     int32 OtherBodyIndex, bool bFromSweep,
                     const FHitResult &SweepResult);

  UFUNCTION()
  void HandleNativeBubbleEventNoArgs();

  UFUNCTION()
  void HandleNativeBubbleEventInt(int32 BubbleIdx);

  UFUNCTION()
  void HandleNativeBubbleEventActor(AActor *BubbleActor);

private:
  void SpawnNativeActionBubble();

  UPROPERTY(Transient)
  TObjectPtr<AActor> SpawnedActionBubble = nullptr;

  bool bSpawnedNativeBubble = false;
  bool bHasInteracted = false;
  float RunningTime = 0.0f;
  float ActivationGracePeriod = 0.8f;
  FVector BaseLocation = FVector::ZeroVector;
};

// ============================================================================
// DIRETOR / ORQUESTRADOR DO FLUXO CLÍNICO APÓS O DIÁLOGO
// ============================================================================

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnProcedureDirectorStepChanged,
                                             int32, StepNumber, const FString &,
                                             StepTitle);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnProcedureDirectorCompleted,
                                            float, FinalClinicalScore);

class AHandDryingStation;
class ATourniquetStation;
class AVeinPalpationStation;

UCLASS(Blueprintable, BlueprintType)
class MEDICALGESTURELIB_API AClinicalProcedureDirector : public AActor {
  GENERATED_BODY()

public:
  AClinicalProcedureDirector();

  virtual void BeginPlay() override;
  virtual void Tick(float DeltaTime) override;

  /** Etapa clínica atualmente ativa (8, 9, 15, 10, 11, 13) */
  UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Procedure")
  int32 CurrentStepNumber = 0;

  /** Se o procedimento foi iniciado após o término do diálogo */
  UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Procedure")
  bool bProcedureStarted = false;

  /** Se o procedimento foi concluído */
  UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Procedure")
  bool bProcedureCompleted = false;

  /** Inicia a fase de venopunção (Etapas 8 a 16) */
  UFUNCTION(BlueprintCallable, Category = "Procedure")
  void StartProcedure();

  /** Avança manualmente ou programaticamente para a próxima etapa */
  UFUNCTION(BlueprintCallable, Category = "Procedure")
  void AdvanceToStep(int32 NextStepNumber);

  /** Callback recebido do alvo interativo */
  UFUNCTION()
  void HandleTargetInteracted(int32 StepNumber);

  /** Callback vinculado diretamente ao Event Dispatcher OnStoryTellerEnded do
   * BP_Bubble_StoryTellerBase */
  UFUNCTION()
  void HandleStoryTellerEnded();

  /** Chamado pela avaliação de voz quando a última pergunta é aprovada */
  void NotifyVoiceDialogueCompleted();

  /** Callbacks vinculados ao UPatientVoiceComponent para rastrear histórico
   * real de falas */
  UFUNCTION()
  void HandlePatientSpeechStarted(FName LineId, const FText &LineText);

  UFUNCTION()
  void HandlePatientSpeechFinished(FName LineId);

  /** Exige secagem das mãos antes do diálogo mesmo sem BP_DryHands_Step no StoryList */
  UPROPERTY(EditAnywhere, BlueprintReadWrite,
            Category = "Procedure|Hand Hygiene")
  bool bRequireHandDryingBeforeDialogue = true;

  /** Verdadeiro depois que ambas as mãos foram secas com papel-toalha */
  UPROPERTY(VisibleAnywhere, BlueprintReadOnly,
            Category = "Procedure|Hand Hygiene")
  bool bHandsDriedBeforeDialogue = false;

  /** Retorna (ou instancia) a estação de secagem das mãos junto a BP_Anchor_Paper */
  UFUNCTION(BlueprintCallable, Category = "Procedure|Hand Hygiene")
  AHandDryingStation *GetOrSpawnHandDryingStation();

  /** Callback disparado quando a estação conclui a secagem das duas mãos */
  UFUNCTION()
  void HandleHandsDriedCompleted();

  /** Callback vinculado ao OnStoryFinished da história de higienização */
  UFUNCTION()
  void HandleHygieneStoryFinished();

  /** Retorna (ou instancia) a estação interativa do garrote (Etapas 10 e 13) */
  UFUNCTION(BlueprintCallable, Category = "Procedure|Tourniquet")
  ATourniquetStation *GetOrSpawnTourniquetStation();

  UFUNCTION()
  void HandleTourniquetAppliedFromStation();

  UFUNCTION()
  void HandleTourniquetReleasedFromStation();

  /** Retorna (ou instancia) a estação de palpação e seleção de veias (Etapas 11 e 12) */
  UFUNCTION(BlueprintCallable, Category = "Procedure|Veins")
  AVeinPalpationStation *GetOrSpawnVeinPalpationStation();

  UFUNCTION()
  void HandleVeinPalpationCompleted(EVeinType ChosenVein);

  /** Verdadeiro quando o diálogo clínico (perguntas ao paciente) já terminou */
  UFUNCTION(BlueprintPure, Category = "Procedure")
  bool IsDialogueFinished() const {
    return bDialogueStoryFinished || bStoryTellerEndedReceived ||
           bProcedureStarted;
  }

  /** Localiza o paciente MetaHuman Emanuel na cena */
  UFUNCTION(BlueprintCallable, Category = "Procedure")
  AActor *FindPatientActor() const;

  /** Localiza o componente de procedimento clínico */
  UFUNCTION(BlueprintCallable, Category = "Procedure")
  UPatientProcedureComponent *GetProcedureComponent() const;

  UPROPERTY(BlueprintAssignable, Category = "Procedure")
  FOnProcedureDirectorStepChanged OnStepChanged;

  UPROPERTY(BlueprintAssignable, Category = "Procedure")
  FOnProcedureDirectorCompleted OnProcedureCompleted;

private:
  void TryBindSceneEvents();
  void CheckHandDryingTransition(float DeltaTime);
  void SetDialoguePatientBubblesBlocked(bool bBlock);
  void CheckDialogueEndCondition(float DeltaTime);
  void SpawnTargetForCurrentStep();
  FVector CalculateTargetLocationForStep(int32 StepNum);

  UPROPERTY()
  AProcedureInteractiveTarget *CurrentActiveTarget = nullptr;

  UPROPERTY()
  TObjectPtr<AHandDryingStation> DryingStation = nullptr;

  UPROPERTY()
  TObjectPtr<ATourniquetStation> TourniquetStation = nullptr;

  UPROPERTY()
  TObjectPtr<AVeinPalpationStation> VeinPalpationStation = nullptr;

  TWeakObjectPtr<UObject> BoundHygieneStoryObject;
  TArray<TWeakObjectPtr<AActor>> FinishedHygieneStepActors;
  TArray<TWeakObjectPtr<AActor>> BlockedDialogueBubbles;

  bool bBoundToStoryTeller = false;
  bool bBoundToVoiceComponent = false;
  bool bStoryTellerEndedReceived = false;
  bool bDialogueWasOpened = false;
  bool bDialogueStoryFinished = false;
  bool bPatientSpokeDialogue = false;
  bool bSawHygieneStep = false;
  bool bHygieneStoryFinishedEvent = false;
  bool bDryHandsFallbackActive = false;

  float HygieneCheckTimer = 0.0f;
  float HygieneClearStableTime = 0.0f;

  float PostSpeechSettleTimer = 0.0f;
  float DialogueEndWaitTime = 0.0f;
  float DialogueCheckTimer = 0.0f;
  float TransitionTimer = 0.0f;
  bool bWaitingForNextStep = false;
  int32 PendingStepNumber = 0;
};
