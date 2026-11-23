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
class MEDICALGESTURELIB_API AProcedureStepBase : public AActor
{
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

	/** Delegate disparado quando a etapa é concluída para avançar o Storyteller */
	UPROPERTY(BlueprintAssignable, Category = "Procedure")
	FOnProcedureStepFinished OnStepFinished;

	/** Finaliza a etapa e notifica o Storyteller */
	UFUNCTION(BlueprintCallable, Category = "Procedure")
	virtual void FinishStep();

	/** Localiza o componente de procedimento no paciente da cena */
	UFUNCTION(BlueprintCallable, Category = "Procedure")
	UPatientProcedureComponent* GetPatientProcedure() const;

protected:
	mutable TWeakObjectPtr<UPatientProcedureComponent> CachedProcedureComp;
};

// ============================================================================
// ETAPA 8: POSICIONAR O BRAÇO DO PACIENTE (C)
// ============================================================================

UCLASS(Blueprintable, BlueprintType)
class MEDICALGESTURELIB_API AStep08_PositionArm : public AProcedureStepBase
{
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
class MEDICALGESTURELIB_API AStep09_ExposeArm : public AProcedureStepBase
{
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
class MEDICALGESTURELIB_API AStep10_ApplyTourniquet : public AProcedureStepBase
{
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
class MEDICALGESTURELIB_API AStep11_12_VeinSelection : public AProcedureStepBase
{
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
	void HandleVeinSelected(EVeinType Vein, bool bIsOptimal, const FString& Feedback);
};

// ============================================================================
// ETAPA 13: REMOVER O TORNIQUETE PRÉ-EXAME (EC)
// ============================================================================

UCLASS(Blueprintable, BlueprintType)
class MEDICALGESTURELIB_API AStep13_ReleaseTourniquet : public AProcedureStepBase
{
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
class MEDICALGESTURELIB_API AStep15_16_GatherTrayMaterials : public AProcedureStepBase
{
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
