#include "PatientProcedureComponent.h"
#include "PatientLookAtComponent.h"
#include "Components/ChildActorComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"

UPatientProcedureComponent::UPatientProcedureComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickInterval = 0.033f; // ~30 Hz para eficiência
}

void UPatientProcedureComponent::BeginPlay()
{
	Super::BeginPlay();

	InitializeVeinData();

	// Tenta localizar o UPatientLookAtComponent no próprio Owner ou através de ChildActor
	AActor* Owner = GetOwner();
	if (Owner)
	{
		LookAtComponent = Owner->FindComponentByClass<UPatientLookAtComponent>();
		if (!LookAtComponent.IsValid())
		{
			TArray<UChildActorComponent*> ChildActors;
			Owner->GetComponents<UChildActorComponent>(ChildActors);
			for (UChildActorComponent* ChildComp : ChildActors)
			{
				if (ChildComp && ChildComp->GetChildActor())
				{
					LookAtComponent = ChildComp->GetChildActor()->FindComponentByClass<UPatientLookAtComponent>();
					if (LookAtComponent.IsValid())
					{
						break;
					}
				}
			}
		}

		if (LookAtComponent.IsValid())
		{
			RestingRightArmOffset = LookAtComponent->RightArmOffset;
			RestingRightForeArmOffset = LookAtComponent->RightForeArmOffset;
			RestingRightHandOffset = LookAtComponent->RightHandOffset;
		}

		// Localiza malhas de vestimenta (Tops/Hoodie) e corpo
		TArray<USkeletalMeshComponent*> SkelComps;
		Owner->GetComponents<USkeletalMeshComponent>(SkelComps);
		for (USkeletalMeshComponent* Skel : SkelComps)
		{
			if (!Skel)
			{
				continue;
			}
			const FString CompName = Skel->GetName().ToLower();
			if (CompName.Contains(TEXT("top")) || CompName.Contains(TEXT("hoodie")))
			{
				TopsMesh = Skel;
			}
			else if (CompName.Contains(TEXT("body")))
			{
				BodyMesh = Skel;
			}
		}

		// Se o Owner for o BP_Patient e tiver ChildActor (BP_Emanuel), busca as malhas no filho
		if (!TopsMesh.IsValid() || !BodyMesh.IsValid())
		{
			TArray<UChildActorComponent*> ChildActors;
			Owner->GetComponents<UChildActorComponent>(ChildActors);
			for (UChildActorComponent* ChildComp : ChildActors)
			{
				if (ChildComp && ChildComp->GetChildActor())
				{
					TArray<USkeletalMeshComponent*> ChildSkels;
					ChildComp->GetChildActor()->GetComponents<USkeletalMeshComponent>(ChildSkels);
					for (USkeletalMeshComponent* Skel : ChildSkels)
					{
						if (!Skel)
						{
							continue;
						}
						const FString CompName = Skel->GetName().ToLower();
						if (CompName.Contains(TEXT("top")) || CompName.Contains(TEXT("hoodie")))
						{
							TopsMesh = Skel;
						}
						else if (CompName.Contains(TEXT("body")))
						{
							BodyMesh = Skel;
						}
					}
				}
			}
		}
	}

	ApplyClothingVisuals();
}

void UPatientProcedureComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	// Atualização do torniquete e simulação hemodinâmica da veia
	if (TourniquetState == ETourniquetState::Tightened)
	{
		TourniquetTightDuration += DeltaTime;

		// Engurgitamento venoso fisiológico progressivo sob garroteamento
		CurrentVeinTurgor = FMath::FInterpTo(CurrentVeinTurgor, 1.0f, DeltaTime, 1.2f);

		// Alerta clínico de estase prolongada (> 60 segundos)
		if (TourniquetTightDuration > MaxSafeTourniquetDuration && !bWarnedTourniquetOvertime)
		{
			bWarnedTourniquetOvertime = true;
			OnTourniquetOvertimeWarning.Broadcast(TourniquetTightDuration);
			LogClinicalError(10, EClinicalStepCriticality::EC,
				TEXT("Garroteamento prolongado acima de 60 segundos"),
				TEXT("Manter o garrote por mais de 1 minuto causa estase venosa, hemólise e hemoconcentração, falseando resultados de potássio, cálcio e fatores de coagulação."));
		}
	}
	else
	{
		// Quando desarmado, a veia retorna à turgência basal
		CurrentVeinTurgor = FMath::FInterpTo(CurrentVeinTurgor, 0.40f, DeltaTime, 0.8f);
	}

	UpdateArmOffsets(DeltaTime);
}

void UPatientProcedureComponent::InitializeVeinData()
{
	Veins.Empty();

	// 1. Veia Mediana Cubital (Primeira escolha da EERP-USP)
	FVeinInfo Mediana;
	Mediana.Type = EVeinType::MedianaCubital;
	Mediana.Name = TEXT("Veia Mediana Cubital");
	Mediana.CaliberMM = 3.6f;
	Mediana.Elasticity = 0.95f;
	Mediana.DepthMM = 1.4f;
	Mediana.bIsOptimal = true;
	Mediana.ClinicalFeedback = TEXT("Excelente escolha: veia mais calibrosa, fixa na aponeurose bicipital e com menor percepção dolorosa.");
	Veins.Add(EVeinType::MedianaCubital, Mediana);

	// 2. Veia Cefálica (Segunda escolha)
	FVeinInfo Cefalica;
	Cefalica.Type = EVeinType::Cefalica;
	Cefalica.Name = TEXT("Veia Cefálica");
	Cefalica.CaliberMM = 2.8f;
	Cefalica.Elasticity = 0.80f;
	Cefalica.DepthMM = 1.8f;
	Cefalica.bIsOptimal = false;
	Cefalica.ClinicalFeedback = TEXT("Boa escolha: veia visível no aspecto lateral, porém tem maior mobilidade lateral (tende a rolar durante a punção).");
	Veins.Add(EVeinType::Cefalica, Cefalica);

	// 3. Veia Basílica (Terceira escolha)
	FVeinInfo Basilica;
	Basilica.Type = EVeinType::Basilica;
	Basilica.Name = TEXT("Veia Basílica");
	Basilica.CaliberMM = 3.1f;
	Basilica.Elasticity = 0.75f;
	Basilica.DepthMM = 2.4f;
	Basilica.bIsOptimal = false;
	Basilica.ClinicalFeedback = TEXT("Atenção: veia medial profunda, localizada próxima à artéria braquial e ao nervo cutâneo antebraquial medial.");
	Veins.Add(EVeinType::Basilica, Basilica);
}

void UPatientProcedureComponent::SetArmInCollectionPose(bool bInCollection)
{
	if (bArmInCollectionPose != bInCollection)
	{
		bArmInCollectionPose = bInCollection;
		OnArmPositionChanged.Broadcast(bArmInCollectionPose);

		UE_LOG(LogTemp, Log, TEXT("PatientProcedure: Postura de coleta do braço alterada para %s"),
			bArmInCollectionPose ? TEXT("COLETA (Supinado na Calha)") : TEXT("REPOUSO"));
	}
}

void UPatientProcedureComponent::UpdateArmOffsets(float DeltaTime)
{
	if (!LookAtComponent.IsValid())
	{
		return;
	}

	const FRotator TargetArm = bArmInCollectionPose ? CollectionRightArmOffset : RestingRightArmOffset;
	const FRotator TargetForeArm = bArmInCollectionPose ? CollectionRightForeArmOffset : RestingRightForeArmOffset;
	const FRotator TargetHand = bArmInCollectionPose ? CollectionRightHandOffset : RestingRightHandOffset;

	LookAtComponent->RightArmOffset = FMath::RInterpTo(LookAtComponent->RightArmOffset, TargetArm, DeltaTime, ArmInterpSpeed);
	LookAtComponent->RightForeArmOffset = FMath::RInterpTo(LookAtComponent->RightForeArmOffset, TargetForeArm, DeltaTime, ArmInterpSpeed);
	LookAtComponent->RightHandOffset = FMath::RInterpTo(LookAtComponent->RightHandOffset, TargetHand, DeltaTime, ArmInterpSpeed);
}

void UPatientProcedureComponent::SetClothingState(EPatientClothingState NewState)
{
	if (ClothingState != NewState)
	{
		ClothingState = NewState;
		ApplyClothingVisuals();
		OnArmExposedChanged.Broadcast(IsRightArmExposed());

		UE_LOG(LogTemp, Log, TEXT("PatientProcedure: Vestimenta alterada para %d (Braço Exposto: %s)"),
			static_cast<int32>(ClothingState), IsRightArmExposed() ? TEXT("SIM") : TEXT("NÃO"));
	}
}

void UPatientProcedureComponent::ExposeRightArm(bool bExpose)
{
	SetClothingState(bExpose ? EPatientClothingState::SleeveRolledUp : EPatientClothingState::DefaultHoodie);
}

void UPatientProcedureComponent::ApplyClothingVisuals()
{
	USkeletalMeshComponent* Tops = TopsMesh.Get();
	if (!Tops)
	{
		return;
	}

	switch (ClothingState)
	{
	case EPatientClothingState::DefaultHoodie:
		Tops->SetVisibility(true);
		// Restaura material padrão com manga estendida
		if (UMaterialInstanceDynamic* DynMat = Cast<UMaterialInstanceDynamic>(Tops->GetMaterial(0)))
		{
			DynMat->SetScalarParameterValue(TEXT("SleeveRollAmount"), 0.0f);
			DynMat->SetScalarParameterValue(TEXT("RightSleeveOpacity"), 1.0f);
		}
		break;

	case EPatientClothingState::SleeveRolledUp:
		Tops->SetVisibility(true);
		{
			UMaterialInterface* CurrentMat = Tops->GetMaterial(0);
			UMaterialInstanceDynamic* DynMat = Cast<UMaterialInstanceDynamic>(CurrentMat);
			if (!DynMat && CurrentMat)
			{
				DynMat = Tops->CreateAndSetMaterialInstanceDynamic(0);
			}
			if (DynMat)
			{
				DynMat->SetScalarParameterValue(TEXT("SleeveRollAmount"), 1.0f);
				DynMat->SetScalarParameterValue(TEXT("RightSleeveOpacity"), 0.0f);
			}
		}
		break;

	case EPatientClothingState::TopsHidden:
		// Remove o casaco exibindo a pele completa do MetaHuman (Body)
		Tops->SetVisibility(false);
		break;
	}
}

void UPatientProcedureComponent::ApplyTourniquet(bool bTighten)
{
	TourniquetState = bTighten ? ETourniquetState::Tightened : ETourniquetState::AppliedLoosely;
	TourniquetTightDuration = 0.0f;
	bWarnedTourniquetOvertime = false;

	OnTourniquetChanged.Broadcast(TourniquetState, TourniquetTightDuration);

	UE_LOG(LogTemp, Log, TEXT("PatientProcedure: Torniquete aplicado (Estado: %s)"),
		bTighten ? TEXT("APERTADO (Garroteado)") : TEXT("SOB O BRAÇO"));
}

void UPatientProcedureComponent::ReleaseTourniquet()
{
	TourniquetState = ETourniquetState::Released;
	OnTourniquetChanged.Broadcast(TourniquetState, TourniquetTightDuration);

	UE_LOG(LogTemp, Log, TEXT("PatientProcedure: Torniquete removido após %.1f segundos"), TourniquetTightDuration);
}

void UPatientProcedureComponent::PalpateVein(EVeinType Vein, float TouchPressure)
{
	const FVeinInfo* Info = Veins.Find(Vein);
	const float Turgor = Info ? (Info->Elasticity * CurrentVeinTurgor) : CurrentVeinTurgor;

	OnVeinPalpated.Broadcast(Vein, Turgor);

	UE_LOG(LogTemp, Log, TEXT("PatientProcedure: Veia '%s' palpada (Pressão: %.2f, Turgência: %.2f)"),
		Info ? *Info->Name : TEXT("Desconhecida"), TouchPressure, Turgor);
}

void UPatientProcedureComponent::SelectVein(EVeinType Vein)
{
	SelectedVein = Vein;
	bVeinSelected = true;

	const FVeinInfo* Info = Veins.Find(Vein);
	const bool bOptimal = Info ? Info->bIsOptimal : false;
	const FString Feedback = Info ? Info->ClinicalFeedback : TEXT("Veia selecionada.");

	OnVeinSelected.Broadcast(Vein, bOptimal, Feedback);

	UE_LOG(LogTemp, Log, TEXT("PatientProcedure: Veia selecionada: %s (Recomendada: %s)"),
		Info ? *Info->Name : TEXT("Desconhecida"), bOptimal ? TEXT("SIM") : TEXT("NÃO"));
}

void UPatientProcedureComponent::AddMaterialToTray(EClinicalMaterialItem Item)
{
	GatheredItems.Add(Item);
	const bool bComplete = IsTrayComplete();

	OnTrayMaterialUpdated.Broadcast(Item, bComplete);

	UE_LOG(LogTemp, Log, TEXT("PatientProcedure: Material adicionado à bandeja (%d/7 reunidos, Completo: %s)"),
		GatheredItems.Num(), bComplete ? TEXT("SIM") : TEXT("NÃO"));
}

bool UPatientProcedureComponent::IsTrayComplete() const
{
	return GatheredItems.Contains(EClinicalMaterialItem::Tourniquet) &&
	       GatheredItems.Contains(EClinicalMaterialItem::NeedleWithHolder) &&
	       GatheredItems.Contains(EClinicalMaterialItem::CollectionTubes) &&
	       GatheredItems.Contains(EClinicalMaterialItem::AlcoholWipes70) &&
	       GatheredItems.Contains(EClinicalMaterialItem::DryCotton) &&
	       GatheredItems.Contains(EClinicalMaterialItem::AdhesiveBandage) &&
	       GatheredItems.Contains(EClinicalMaterialItem::ProcedureGloves);
}

TArray<EClinicalMaterialItem> UPatientProcedureComponent::GetMissingItems() const
{
	TArray<EClinicalMaterialItem> Missing;
	const EClinicalMaterialItem AllRequired[] = {
		EClinicalMaterialItem::Tourniquet,
		EClinicalMaterialItem::NeedleWithHolder,
		EClinicalMaterialItem::CollectionTubes,
		EClinicalMaterialItem::AlcoholWipes70,
		EClinicalMaterialItem::DryCotton,
		EClinicalMaterialItem::AdhesiveBandage,
		EClinicalMaterialItem::ProcedureGloves
	};

	for (EClinicalMaterialItem Item : AllRequired)
	{
		if (!GatheredItems.Contains(Item))
		{
			Missing.Add(Item);
		}
	}
	return Missing;
}

void UPatientProcedureComponent::LogClinicalError(int32 StepNumber, EClinicalStepCriticality Criticality, const FString& Description, const FString& Justification)
{
	FClinicalErrorRecord Record;
	Record.StepNumber = StepNumber;
	Record.Criticality = Criticality;
	Record.Description = Description;
	Record.ClinicalJustification = Justification;
	Record.Timestamp = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0f;

	ClinicalErrors.Add(Record);
	OnClinicalErrorLogged.Broadcast(Record);

	UE_LOG(LogTemp, Warning, TEXT("PatientProcedure: [ERRO CLÍNICO - ETAPA %d (%s)]: %s | Motivo: %s"),
		StepNumber,
		Criticality == EClinicalStepCriticality::EC ? TEXT("EC") : (Criticality == EClinicalStepCriticality::MC ? TEXT("MC") : TEXT("C")),
		*Description, *Justification);
}

int32 UPatientProcedureComponent::GetCriticalErrorCount(EClinicalStepCriticality Criticality) const
{
	int32 Count = 0;
	for (const FClinicalErrorRecord& Err : ClinicalErrors)
	{
		if (Err.Criticality == Criticality)
		{
			Count++;
		}
	}
	return Count;
}

float UPatientProcedureComponent::CalculateClinicalScore() const
{
	// Pontuação inicial 100%
	// Penalidades por criticidade segundo referencial da EERP-USP:
	// EC (Extremamente Crítico): -20 pontos
	// MC (Muito Crítico): -10 pontos
	// C (Crítico): -5 pontos
	float Penalty = 0.0f;
	for (const FClinicalErrorRecord& Err : ClinicalErrors)
	{
		switch (Err.Criticality)
		{
		case EClinicalStepCriticality::EC:
			Penalty += 20.0f;
			break;
		case EClinicalStepCriticality::MC:
			Penalty += 10.0f;
			break;
		case EClinicalStepCriticality::C:
			Penalty += 5.0f;
			break;
		}
	}
	return FMath::Clamp(100.0f - Penalty, 0.0f, 100.0f);
}
