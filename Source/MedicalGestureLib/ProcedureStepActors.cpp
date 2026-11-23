#include "ProcedureStepActors.h"
#include "Kismet/GameplayStatics.h"

// ============================================================================
// BASE STEP
// ============================================================================

AProcedureStepBase::AProcedureStepBase()
{
	PrimaryActorTick.bCanEverTick = false;
}

void AProcedureStepBase::BeginPlay()
{
	Super::BeginPlay();
	bIsFinished = false;
}

void AProcedureStepBase::FinishStep()
{
	if (!bIsFinished)
	{
		bIsFinished = true;
		OnStepFinished.Broadcast();

		UE_LOG(LogTemp, Warning, TEXT("ProcedureStep: [ETAPA %d CONCLUÍDA (%s)]: %s"),
			StepNumber,
			Criticality == EClinicalStepCriticality::EC ? TEXT("EC") : (Criticality == EClinicalStepCriticality::MC ? TEXT("MC") : TEXT("C")),
			*StepTitle);
	}
}

UPatientProcedureComponent* AProcedureStepBase::GetPatientProcedure() const
{
	if (CachedProcedureComp.IsValid())
	{
		return CachedProcedureComp.Get();
	}

	TArray<AActor*> FoundActors;
	UGameplayStatics::GetAllActorsWithTag(GetWorld(), TEXT("Patient"), FoundActors);
	if (FoundActors.Num() == 0)
	{
		UGameplayStatics::GetAllActorsWithTag(GetWorld(), TEXT("paciente"), FoundActors);
	}

	for (AActor* Act : FoundActors)
	{
		if (Act)
		{
			if (UPatientProcedureComponent* Comp = Act->FindComponentByClass<UPatientProcedureComponent>())
			{
				CachedProcedureComp = Comp;
				return Comp;
			}
		}
	}

	// Busca genérica por qualquer UPatientProcedureComponent no mundo
	TArray<AActor*> AllActors;
	UGameplayStatics::GetAllActorsOfClass(GetWorld(), AActor::StaticClass(), AllActors);
	for (AActor* Act : AllActors)
	{
		if (Act)
		{
			if (UPatientProcedureComponent* Comp = Act->FindComponentByClass<UPatientProcedureComponent>())
			{
				CachedProcedureComp = Comp;
				return Comp;
			}
		}
	}

	return nullptr;
}

// ============================================================================
// ETAPA 8: POSICIONAR O BRAÇO (C)
// ============================================================================

AStep08_PositionArm::AStep08_PositionArm()
{
	StepNumber = 8;
	StepTitle = TEXT("Posicionar o braço do paciente estendido sobre uma superfície estável");
	Criticality = EClinicalStepCriticality::C;
}

void AStep08_PositionArm::BeginPlay()
{
	Super::BeginPlay();

	if (UPatientProcedureComponent* Proc = GetPatientProcedure())
	{
		Proc->OnArmPositionChanged.AddDynamic(this, &AStep08_PositionArm::HandleArmPositionChanged);
		// Se já estiver na pose correta, finaliza imediatamente
		if (Proc->bArmInCollectionPose)
		{
			FinishStep();
		}
	}
}

void AStep08_PositionArm::RequestArmPositioning()
{
	if (UPatientProcedureComponent* Proc = GetPatientProcedure())
	{
		Proc->SetArmInCollectionPose(true);
	}
}

void AStep08_PositionArm::HandleArmPositionChanged(bool bInCollectionPose)
{
	if (bInCollectionPose)
	{
		FinishStep();
	}
}

// ============================================================================
// ETAPA 9: EXPOR O BRAÇO (C)
// ============================================================================

AStep09_ExposeArm::AStep09_ExposeArm()
{
	StepNumber = 9;
	StepTitle = TEXT("Expor o braço do paciente");
	Criticality = EClinicalStepCriticality::C;
}

void AStep09_ExposeArm::BeginPlay()
{
	Super::BeginPlay();

	if (UPatientProcedureComponent* Proc = GetPatientProcedure())
	{
		Proc->OnArmExposedChanged.AddDynamic(this, &AStep09_ExposeArm::HandleArmExposed);
		if (Proc->IsRightArmExposed())
		{
			FinishStep();
		}
	}
}

void AStep09_ExposeArm::RequestSleeveRoll()
{
	if (UPatientProcedureComponent* Proc = GetPatientProcedure())
	{
		Proc->ExposeRightArm(true);
	}
}

void AStep09_ExposeArm::HandleArmExposed(bool bIsExposed)
{
	if (bIsExposed)
	{
		FinishStep();
	}
}

// ============================================================================
// ETAPA 10: COLOCAR E APERTAR O TORNIQUETE (EC)
// ============================================================================

AStep10_ApplyTourniquet::AStep10_ApplyTourniquet()
{
	StepNumber = 10;
	StepTitle = TEXT("Colocar e apertar o torniquete no braço, com as pontas voltadas para cima");
	Criticality = EClinicalStepCriticality::EC;
}

void AStep10_ApplyTourniquet::BeginPlay()
{
	Super::BeginPlay();

	if (UPatientProcedureComponent* Proc = GetPatientProcedure())
	{
		Proc->OnTourniquetChanged.AddDynamic(this, &AStep10_ApplyTourniquet::HandleTourniquetChanged);
	}
}

void AStep10_ApplyTourniquet::ConfirmTourniquetApplied(bool bUpwardTips)
{
	if (UPatientProcedureComponent* Proc = GetPatientProcedure())
	{
		if (!bUpwardTips)
		{
			Proc->LogClinicalError(10, EClinicalStepCriticality::EC,
				TEXT("Torniquete com as pontas voltadas para baixo"),
				TEXT("As pontas devem ficar voltadas para cima para não contaminar o campo de punção na fossa cubital e facilitar a remoção rápida."));
		}
		Proc->ApplyTourniquet(true);
	}
}

void AStep10_ApplyTourniquet::HandleTourniquetChanged(ETourniquetState NewState, float Duration)
{
	if (NewState == ETourniquetState::Tightened)
	{
		FinishStep();
	}
}

// ============================================================================
// ETAPAS 11 & 12: INSPECIONAR, PALPAR E SELECIONAR A VEIA (EC / MC - RF04)
// ============================================================================

AStep11_12_VeinSelection::AStep11_12_VeinSelection()
{
	StepNumber = 11;
	StepTitle = TEXT("Inspecionar, palpar a rede venosa e selecionar a veia a ser puncionada");
	Criticality = EClinicalStepCriticality::EC;
}

void AStep11_12_VeinSelection::BeginPlay()
{
	Super::BeginPlay();
	bHasPalpated = false;

	if (UPatientProcedureComponent* Proc = GetPatientProcedure())
	{
		Proc->OnVeinPalpated.AddDynamic(this, &AStep11_12_VeinSelection::HandleVeinPalpated);
		Proc->OnVeinSelected.AddDynamic(this, &AStep11_12_VeinSelection::HandleVeinSelected);
	}
}

void AStep11_12_VeinSelection::Palpate(EVeinType Vein)
{
	if (UPatientProcedureComponent* Proc = GetPatientProcedure())
	{
		Proc->PalpateVein(Vein, 0.8f);
	}
}

void AStep11_12_VeinSelection::ChooseVein(EVeinType Vein)
{
	if (UPatientProcedureComponent* Proc = GetPatientProcedure())
	{
		if (!bHasPalpated)
		{
			Proc->LogClinicalError(11, EClinicalStepCriticality::EC,
				TEXT("Seleção da veia sem palpação prévia"),
				TEXT("A palpação é mandatória para avaliar profundidade, calibre e elasticidade da veia, não apenas a inspeção visual."));
		}
		Proc->SelectVein(Vein);
	}
}

void AStep11_12_VeinSelection::HandleVeinPalpated(EVeinType Vein, float Turgor)
{
	bHasPalpated = true;
}

void AStep11_12_VeinSelection::HandleVeinSelected(EVeinType Vein, bool bIsOptimal, const FString& Feedback)
{
	FinishStep();
}

// ============================================================================
// ETAPA 13: REMOVER O TORNIQUETE (EC)
// ============================================================================

AStep13_ReleaseTourniquet::AStep13_ReleaseTourniquet()
{
	StepNumber = 13;
	StepTitle = TEXT("Remover o torniquete após a seleção da veia");
	Criticality = EClinicalStepCriticality::EC;
}

void AStep13_ReleaseTourniquet::BeginPlay()
{
	Super::BeginPlay();

	if (UPatientProcedureComponent* Proc = GetPatientProcedure())
	{
		Proc->OnTourniquetChanged.AddDynamic(this, &AStep13_ReleaseTourniquet::HandleTourniquetChanged);
	}
}

void AStep13_ReleaseTourniquet::Release()
{
	if (UPatientProcedureComponent* Proc = GetPatientProcedure())
	{
		Proc->ReleaseTourniquet();
	}
}

void AStep13_ReleaseTourniquet::HandleTourniquetChanged(ETourniquetState NewState, float Duration)
{
	if (NewState == ETourniquetState::Released)
	{
		FinishStep();
	}
}

// ============================================================================
// ETAPAS 15 & 16: REUNIR MATERIAIS NA BANDEJA (MC)
// ============================================================================

AStep15_16_GatherTrayMaterials::AStep15_16_GatherTrayMaterials()
{
	StepNumber = 16;
	StepTitle = TEXT("Higienizar as mãos e reunir todo o material necessário na bandeja");
	Criticality = EClinicalStepCriticality::MC;
}

void AStep15_16_GatherTrayMaterials::BeginPlay()
{
	Super::BeginPlay();

	if (UPatientProcedureComponent* Proc = GetPatientProcedure())
	{
		Proc->OnTrayMaterialUpdated.AddDynamic(this, &AStep15_16_GatherTrayMaterials::HandleTrayUpdated);
		if (Proc->IsTrayComplete())
		{
			FinishStep();
		}
	}
}

void AStep15_16_GatherTrayMaterials::PlaceItemOnTray(EClinicalMaterialItem Item)
{
	if (UPatientProcedureComponent* Proc = GetPatientProcedure())
	{
		Proc->AddMaterialToTray(Item);
	}
}

void AStep15_16_GatherTrayMaterials::HandleTrayUpdated(EClinicalMaterialItem Item, bool bComplete)
{
	if (bComplete)
	{
		FinishStep();
	}
}
