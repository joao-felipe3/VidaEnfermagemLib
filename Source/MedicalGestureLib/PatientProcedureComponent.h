#pragma once

#include "Components/ActorComponent.h"
#include "CoreMinimal.h"
#include "PatientProcedureComponent.generated.h"

// ============================================================================
// ENUMS CLÍNICOS SEGUNDO PROTOCOLO EERP-USP (REQUISITOS VIDA ENFERMAGEM)
// ============================================================================

/** Estado da vestimenta do paciente (Etapa 9: Expor o braço) */
UENUM(BlueprintType)
enum class EPatientClothingState : uint8 {
  DefaultHoodie UMETA(DisplayName = "Casaco Normal (Mangas compridas)"),
  SleeveRolledUp UMETA(DisplayName =
                           "Manga Direita Arregaçada (Fossa cubital exposta)"),
  TopsHidden UMETA(DisplayName = "Casaco Removido / Camiseta de manga curta")
};

/** Estado do torniquete / garrote (Etapas 10 e 13: Garroteamento pré-exame) */
UENUM(BlueprintType)
enum class ETourniquetState : uint8 {
  None UMETA(DisplayName = "Sem garrote"),
  AppliedLoosely UMETA(DisplayName = "Posicionado sob o braço"),
  Tightened UMETA(DisplayName = "Apertado (Pontas para cima, garroteado)"),
  Released UMETA(DisplayName = "Desarmado / Removido")
};

/** Veias da fossa cubital para inspeção e seleção (Etapas 11 e 12 - RF04) */
UENUM(BlueprintType)
enum class EVeinType : uint8 {
  MedianaCubital UMETA(
      DisplayName =
          "Veia Mediana Cubital (1ª Escolha - Mais fixa e calibrosa)"),
  Cefalica UMETA(DisplayName =
                     "Veia Cefálica (2ª Escolha - Lateral, boa visibilidade)"),
  Basilica UMETA(
      DisplayName =
          "Veia Basílica (3ª Escolha - Medial, próxima a artéria/nervo)")
};

/** Materiais clínicos requeridos na bandeja (Etapa 16) */
UENUM(BlueprintType)
enum class EClinicalMaterialItem : uint8 {
  Tourniquet UMETA(DisplayName = "Garrote de borracha"),
  NeedleWithHolder UMETA(DisplayName = "Agulha a vácuo conectada ao adaptador"),
  CollectionTubes UMETA(DisplayName = "Tubos de coleta a vácuo"),
  AlcoholWipes70 UMETA(DisplayName = "Algodão com álcool 70%"),
  DryCotton UMETA(DisplayName = "Algodão seco"),
  AdhesiveBandage UMETA(DisplayName = "Curativo adesivo"),
  ProcedureGloves UMETA(DisplayName = "Luvas de procedimento (EPI)")
};

/** Criticidade das etapas segundo o referencial da EERP-USP */
UENUM(BlueprintType)
enum class EClinicalStepCriticality : uint8 {
  C UMETA(DisplayName = "Crítica (C)"),
  MC UMETA(DisplayName = "Muito Crítica (MC)"),
  EC UMETA(DisplayName = "Extremamente Crítica (EC)")
};

// ============================================================================
// STRUCTS DE DADOS CLÍNICOS
// ============================================================================

USTRUCT(BlueprintType)
struct FVeinInfo {
  GENERATED_BODY()

  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vein")
  EVeinType Type = EVeinType::MedianaCubital;

  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vein")
  FString Name = TEXT("Veia Mediana Cubital");

  /** Calibre em milímetros (~3.5 mm) */
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vein")
  float CaliberMM = 3.5f;

  /** Elasticidade/Turgência ao toque (0.0 a 1.0) */
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vein")
  float Elasticity = 0.90f;

  /** Profundidade em milímetros */
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vein")
  float DepthMM = 1.5f;

  /** Se é a escolha padrão recomendada pelo protocolo da EERP-USP */
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vein")
  bool bIsOptimal = true;

  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vein")
  FString ClinicalFeedback =
      TEXT("Excelente escolha: veia calibrosa, bem ancorada pelo tecido "
           "conjuntivo e com menor inervação dolorosa.");
};

USTRUCT(BlueprintType)
struct FClinicalErrorRecord {
  GENERATED_BODY()

  UPROPERTY(BlueprintReadOnly, Category = "Evaluation")
  int32 StepNumber = 0;

  UPROPERTY(BlueprintReadOnly, Category = "Evaluation")
  EClinicalStepCriticality Criticality = EClinicalStepCriticality::C;

  UPROPERTY(BlueprintReadOnly, Category = "Evaluation")
  FString Description;

  UPROPERTY(BlueprintReadOnly, Category = "Evaluation")
  FString ClinicalJustification;

  UPROPERTY(BlueprintReadOnly, Category = "Evaluation")
  float Timestamp = 0.0f;
};

// ============================================================================
// DELEGATES DE EVENTOS DO PROCEDIMENTO
// ============================================================================

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnArmPositionChanged, bool,
                                            bInCollectionPose);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnArmExposedChanged, bool,
                                            bIsExposed);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnTourniquetChanged,
                                             ETourniquetState, NewState, float,
                                             DurationSeconds);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnTourniquetOvertimeWarning, float,
                                            DurationSeconds);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnVeinPalpated, EVeinType, Vein,
                                             float, Turgor);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FOnVeinSelected, EVeinType, Vein,
                                               bool, bIsOptimal,
                                               const FString &, Feedback);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnTrayMaterialUpdated,
                                             EClinicalMaterialItem, Item, bool,
                                             bTrayIsComplete);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnClinicalErrorLogged,
                                            const FClinicalErrorRecord &,
                                            Error);

// ============================================================================
// COMPONENTE PRINCIPAL DO PROCEDIMENTO CLÍNICO
// ============================================================================

UCLASS(ClassGroup = (Medical), meta = (BlueprintSpawnableComponent))
class MEDICALGESTURELIB_API UPatientProcedureComponent
    : public UActorComponent {
  GENERATED_BODY()

public:
  UPatientProcedureComponent();

  virtual void BeginPlay() override;
  virtual void
  TickComponent(float DeltaTime, ELevelTick TickType,
                FActorComponentTickFunction *ThisTickFunction) override;

  // ========================================================================
  // ETAPA 8: POSICIONAMENTO DO BRAÇO DO PACIENTE (C)
  // ========================================================================

  /** Se o braço do paciente está estendido e apoiado na calha de coleta */
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Procedure|Arm")
  bool bArmInCollectionPose = false;

  /** Velocidade de interpolação da pose do braço */
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Procedure|Arm")
  float ArmInterpSpeed = 1.8f;

  /** Rotação da clavícula direita para projetar ombro à frente ao apoiar na calha */
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Procedure|Arm")
  FRotator CollectionRightClavicleOffset = FRotator::ZeroRotator;

  /** Rotação do ombro/braço direito na postura de punção (abdução lateral e projeção para a calha azul) */
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Procedure|Arm")
  FRotator CollectionRightArmOffset = FRotator(28.0f, -38.0f, 15.0f);

  /** Rotação do antebraço direito: cotovelo estendido ao longo do canal da calha */
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Procedure|Arm")
  FRotator CollectionRightForeArmOffset = FRotator(-48.0f, -8.0f, -25.0f);

  /** Rotação da mão direita relaxada com palma aberta voltada para cima */
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Procedure|Arm")
  FRotator CollectionRightHandOffset = FRotator(8.0f, -6.0f, 35.0f);

  /** Transiciona o braço do Emanuel para a postura de coleta com o antebraço
   * supinado */
  UFUNCTION(BlueprintCallable, Category = "Procedure|Arm")
  void SetArmInCollectionPose(bool bInCollection);

  // ========================================================================
  // ETAPA 9: EXPOSIÇÃO DO BRAÇO DO PACIENTE (C)
  // ========================================================================

  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Procedure|Clothing")
  EPatientClothingState ClothingState = EPatientClothingState::DefaultHoodie;

  /** Altera o estado da vestimenta (ex.: arregaçar manga ou remover casaco) */
  UFUNCTION(BlueprintCallable, Category = "Procedure|Clothing")
  void SetClothingState(EPatientClothingState NewState);

  /** Atalho para expor ou cobrir o braço direito */
  UFUNCTION(BlueprintCallable, Category = "Procedure|Clothing")
  void ExposeRightArm(bool bExpose = true);

  UFUNCTION(BlueprintPure, Category = "Procedure|Clothing")
  bool IsRightArmExposed() const {
    return ClothingState != EPatientClothingState::DefaultHoodie;
  }

  // ========================================================================
  // ETAPAS 10 & 13: GARROTEAMENTO PRÉ-EXAME (EC)
  // ========================================================================

  UPROPERTY(BlueprintReadOnly, Category = "Procedure|Tourniquet")
  ETourniquetState TourniquetState = ETourniquetState::None;

  /** Tempo que o garrote permaneceu apertado (segundos) */
  UPROPERTY(BlueprintReadOnly, Category = "Procedure|Tourniquet")
  float TourniquetTightDuration = 0.0f;

  /** Limite seguro de garroteamento segundo a EERP-USP (padrão: 60s) */
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Procedure|Tourniquet")
  float MaxSafeTourniquetDuration = 60.0f;

  /** Retorna localização anatômica do garrote (7-10 cm acima da prega cubital),
   * eixo do braço e normal anterior */
  UFUNCTION(BlueprintPure, Category = "Procedure|Tourniquet")
  bool GetTourniquetArmTransform(FVector &OutBandLocation,
                                 FVector &OutArmAxis,
                                 FVector &OutAnteriorDir) const;

  /** Retorna raios anatômicos (anterior e lateral) medidos no bíceps para ajuste do garrote */
  UFUNCTION(BlueprintPure, Category = "Procedure|Tourniquet")
  void GetTourniquetArmRadii(float &OutAnteriorRadius,
                             float &OutLateralRadius) const;

  /** Define pré-visualização contínua de aperto/direção das pontas do torniquete */
  UFUNCTION(BlueprintCallable, Category = "Procedure|Tourniquet")
  void SetTourniquetVisualPreview(float TightnessAlpha, bool bUpwardTips = true);

  /** Retorna posição central aproximada da fossa cubital para palpação/veias */
  UFUNCTION(BlueprintPure, Category = "Procedure|Veins")
  bool GetCubitalFossaLocation(FVector &OutFossaLocation) const;

  /** Retorna posição 3D exata e normal da pele sobre cada veia da fossa cubital */
  UFUNCTION(BlueprintPure, Category = "Procedure|Veins")
  bool GetVeinWorldPoint(EVeinType Vein, FVector &OutPoint,
                         FVector &OutSurfaceNormal) const;

  /** Aplica e aperta o torniquete no braço */
  UFUNCTION(BlueprintCallable, Category = "Procedure|Tourniquet")
  void ApplyTourniquet(bool bTighten = true);

  /** Desarma/remove o torniquete */
  UFUNCTION(BlueprintCallable, Category = "Procedure|Tourniquet")
  void ReleaseTourniquet();

  // ========================================================================
  // ETAPAS 11 & 12: REDE VENOSA E PALPAÇÃO (RF04 - EC/MC)
  // ========================================================================

  /** Banco de dados anatômico das veias da fossa cubital */
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Procedure|Veins")
  TMap<EVeinType, FVeinInfo> Veins;

  /** Veia atualmente selecionada pelo estudante para a punção */
  UPROPERTY(BlueprintReadOnly, Category = "Procedure|Veins")
  EVeinType SelectedVein = EVeinType::MedianaCubital;

  UPROPERTY(BlueprintReadOnly, Category = "Procedure|Veins")
  bool bVeinSelected = false;

  /** Nível de turgência/engurgitamento da rede venosa (aumenta com o garrote)
   */
  UPROPERTY(BlueprintReadOnly, Category = "Procedure|Veins")
  float CurrentVeinTurgor = 0.40f;

  /** Chamado quando a mão do estudante palpa a fossa cubital */
  UFUNCTION(BlueprintCallable, Category = "Procedure|Veins")
  void PalpateVein(EVeinType Vein, float TouchPressure = 0.5f);

  /** Seleciona a veia para a punção venosa */
  UFUNCTION(BlueprintCallable, Category = "Procedure|Veins")
  void SelectVein(EVeinType Vein);

  // ========================================================================
  // ETAPA 16: REUNIÃO DE MATERIAIS NA BANDEJA (MC)
  // ========================================================================

  UPROPERTY(BlueprintReadOnly, Category = "Procedure|Tray")
  TSet<EClinicalMaterialItem> GatheredItems;

  UFUNCTION(BlueprintCallable, Category = "Procedure|Tray")
  void AddMaterialToTray(EClinicalMaterialItem Item);

  UFUNCTION(BlueprintPure, Category = "Procedure|Tray")
  bool IsTrayComplete() const;

  UFUNCTION(BlueprintPure, Category = "Procedure|Tray")
  TArray<EClinicalMaterialItem> GetMissingItems() const;

  // ========================================================================
  // AVALIAÇÃO CLÍNICA E LOG DE CRITICIDADE (RF08, RF09, RF10)
  // ========================================================================

  UPROPERTY(BlueprintReadOnly, Category = "Procedure|Evaluation")
  TArray<FClinicalErrorRecord> ClinicalErrors;

  UFUNCTION(BlueprintCallable, Category = "Procedure|Evaluation")
  void LogClinicalError(int32 StepNumber, EClinicalStepCriticality Criticality,
                        const FString &Description,
                        const FString &Justification);

  UFUNCTION(BlueprintPure, Category = "Procedure|Evaluation")
  int32 GetCriticalErrorCount(EClinicalStepCriticality Criticality) const;

  UFUNCTION(BlueprintPure, Category = "Procedure|Evaluation")
  float CalculateClinicalScore() const;

  // ========================================================================
  // EVENT DISPATCHERS
  // ========================================================================

  UPROPERTY(BlueprintAssignable, Category = "Procedure|Events")
  FOnArmPositionChanged OnArmPositionChanged;

  UPROPERTY(BlueprintAssignable, Category = "Procedure|Events")
  FOnArmExposedChanged OnArmExposedChanged;

  UPROPERTY(BlueprintAssignable, Category = "Procedure|Events")
  FOnTourniquetChanged OnTourniquetChanged;

  UPROPERTY(BlueprintAssignable, Category = "Procedure|Events")
  FOnTourniquetOvertimeWarning OnTourniquetOvertimeWarning;

  UPROPERTY(BlueprintAssignable, Category = "Procedure|Events")
  FOnVeinPalpated OnVeinPalpated;

  UPROPERTY(BlueprintAssignable, Category = "Procedure|Events")
  FOnVeinSelected OnVeinSelected;

  UPROPERTY(BlueprintAssignable, Category = "Procedure|Events")
  FOnTrayMaterialUpdated OnTrayMaterialUpdated;

  UPROPERTY(BlueprintAssignable, Category = "Procedure|Events")
  FOnClinicalErrorLogged OnClinicalErrorLogged;

private:
  void InitializeVeinData();
  void ResolvePatientReferences();
  void UpdateArmOffsets(float DeltaTime);
  void ApplyClothingVisuals();
  void UpdateTourniquetVisual(float DeltaTime);
  void UpdateVeinTurgorVisuals();
  void UpdateRolledSleeveCuffVisual();

  TWeakObjectPtr<class UPatientLookAtComponent> LookAtComponent;
  TWeakObjectPtr<USkeletalMeshComponent> TopsMesh;
  TWeakObjectPtr<USkeletalMeshComponent> BodyMesh;

  UPROPERTY(Transient)
  TObjectPtr<USkeletalMesh> OriginalBodyMesh = nullptr;

  UPROPERTY(Transient)
  TObjectPtr<UMaterialInterface> EmanuelBodySkinMaterial = nullptr;

  UPROPERTY(Transient)
  TObjectPtr<class UStaticMeshComponent> TourniquetBandMesh = nullptr;

  UPROPERTY(Transient)
  TObjectPtr<class UStaticMeshComponent> TourniquetBuckleMesh = nullptr;

  UPROPERTY(Transient)
  TArray<TObjectPtr<class UStaticMeshComponent>> TourniquetTailMeshes;

  UPROPERTY(Transient)
  TObjectPtr<class UStaticMesh> BuckleOpenMeshAsset = nullptr;

  UPROPERTY(Transient)
  TObjectPtr<class UStaticMesh> BuckleClosedMeshAsset = nullptr;

  UPROPERTY(Transient)
  TObjectPtr<class UMaterialInstanceDynamic> TourniquetBandMaterial = nullptr;

  UPROPERTY(Transient)
  TArray<TObjectPtr<class UStaticMeshComponent>> VeinVisualMeshes;

  UPROPERTY(Transient)
  TObjectPtr<class UMaterialInstanceDynamic> VeinVisualMaterial = nullptr;

  TArray<TWeakObjectPtr<class UMaterialInstanceDynamic>> BodySkinMaterials;

  UPROPERTY(Transient)
  TObjectPtr<class UTexture2D> BaseSkinColorTexture = nullptr;

  UPROPERTY(Transient)
  TObjectPtr<class UCanvasRenderTarget2D> SkinVeinRenderTarget = nullptr;

  UPROPERTY(Transient)
  TObjectPtr<class UTexture2D> VeinBrushTexture = nullptr;

  TArray<TArray<FVector2D>> ForearmVeinUVPaths;
  bool bBuiltForearmVeinUVs = false;
  float LastRenderedVeinTurgor = -1.0f;
  void EnsureVeinSkinResources();
  void BuildForearmVeinUVPaths(const FVector &WorldFossaUp,
                               const FVector &WorldLateral);
  void RedrawSkinVeins(float TurgorAlpha);

  UPROPERTY(Transient)
  TObjectPtr<class UStaticMeshComponent> RolledSleeveCuffMesh = nullptr;

  // Armazenamento da pose relaxada original para interpolação reversa
  FRotator RestingRightClavicleOffset = FRotator::ZeroRotator;
  FRotator RestingRightArmOffset = FRotator::ZeroRotator;
  FRotator RestingRightForeArmOffset = FRotator::ZeroRotator;
  FRotator RestingRightHandOffset = FRotator::ZeroRotator;
  bool bCapturedRestingPose = false;
  bool bHasActivatedArmPose = false;

  bool bWarnedTourniquetOvertime = false;
  float SleeveLookTimer = 0.0f;
  float TourniquetLookTimer = 0.0f;
  float TourniquetVisualTightness = 0.0f;
  float TourniquetReleaseFade = 0.0f;
  float ManualTightnessPreview = -1.0f;
  bool bTourniquetTipsUpward = true;
  bool bLoadedBuckleAssets = false;
  mutable bool bMeasuredArmCrossSection = false;
  mutable float CachedArmAntRadius = 5.55f;
  mutable float CachedArmLatRadius = 5.75f;
  mutable FVector CachedArmBandLocalOffset = FVector::ZeroVector;
  mutable float CachedFossaElbowRadius = 4.55f;
  mutable float CachedFossaForearmRadius = 4.15f;
  void MeasureArmCrossSectionIfNeeded() const;
};
