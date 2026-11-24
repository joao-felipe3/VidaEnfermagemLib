#include "ProcedureStepActors.h"
#include "PatientVoiceComponent.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/ChildActorComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/World.h"
#include "InputCoreTypes.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/ConstructorHelpers.h"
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

// ============================================================================
// ALVO INTERATIVO VR (BOLHA DE AÇÃO COM BILLBOARD 3D PARA ETAPAS)
// ============================================================================

AProcedureInteractiveTarget::AProcedureInteractiveTarget()
{
	PrimaryActorTick.bCanEverTick = true;

	TargetRoot = CreateDefaultSubobject<USceneComponent>(TEXT("TargetRoot"));
	RootComponent = TargetRoot;

	OverlapSphere = CreateDefaultSubobject<USphereComponent>(TEXT("OverlapSphere"));
	OverlapSphere->SetupAttachment(TargetRoot);
	OverlapSphere->SetSphereRadius(22.0f);
	OverlapSphere->SetCollisionProfileName(TEXT("OverlapAllDynamic"));
	OverlapSphere->SetGenerateOverlapEvents(true);

	BubbleMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BubbleMesh"));
	BubbleMesh->SetupAttachment(TargetRoot);
	BubbleMesh->SetCollisionProfileName(TEXT("NoCollision"));
	BubbleMesh->SetRelativeScale3D(FVector(0.35f, 0.35f, 0.35f));

	static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereMeshFinder(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	if (SphereMeshFinder.Succeeded())
	{
		BubbleMesh->SetStaticMesh(SphereMeshFinder.Object);
	}

	TitleText = CreateDefaultSubobject<UTextRenderComponent>(TEXT("TitleText"));
	TitleText->SetupAttachment(TargetRoot);
	TitleText->SetRelativeLocation(FVector(0.0f, 0.0f, 26.0f));
	TitleText->SetHorizontalAlignment(EHorizTextAligment::EHTA_Center);
	TitleText->SetWorldSize(9.0f);
	TitleText->SetTextRenderColor(FColor(0, 229, 255)); // Ciano brilhante
	TitleText->SetText(FText::FromString(TEXT("ETAPA 8 [CRÍTICA]")));

	DescriptionText = CreateDefaultSubobject<UTextRenderComponent>(TEXT("DescriptionText"));
	DescriptionText->SetupAttachment(TargetRoot);
	DescriptionText->SetRelativeLocation(FVector(0.0f, 0.0f, 15.0f));
	DescriptionText->SetHorizontalAlignment(EHorizTextAligment::EHTA_Center);
	DescriptionText->SetWorldSize(7.0f);
	DescriptionText->SetTextRenderColor(FColor::White);
	DescriptionText->SetText(FText::FromString(TEXT("Toque para posicionar o braço na calha")));
}

void AProcedureInteractiveTarget::BeginPlay()
{
	Super::BeginPlay();
	BaseLocation = GetActorLocation();
	RunningTime = 0.0f;
	ActivationGracePeriod = 1.0f; // 1 segundo de imunidade contra colisões espúrias na criação
	bHasInteracted = false;

	if (OverlapSphere)
	{
		OverlapSphere->OnComponentBeginOverlap.AddDynamic(this, &AProcedureInteractiveTarget::HandleOverlap);
	}

	if (BubbleMesh)
	{
		UMaterialInstanceDynamic* DynMat = BubbleMesh->CreateAndSetMaterialInstanceDynamic(0);
		if (DynMat)
		{
			DynMat->SetVectorParameterValue(TEXT("BaseColor"), FLinearColor(0.0f, 0.75f, 1.0f, 0.75f));
			DynMat->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.0f, 0.75f, 1.0f, 0.75f));
			DynMat->SetScalarParameterValue(TEXT("Opacity"), 0.75f);
		}
	}
}

void AProcedureInteractiveTarget::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	RunningTime += DeltaTime;

	if (ActivationGracePeriod > 0.0f)
	{
		ActivationGracePeriod -= DeltaTime;
	}

	// Flutuação vertical e pulsação suave
	const float BobOffset = FMath::Sin(RunningTime * 2.5f) * 2.5f;
	SetActorLocation(BaseLocation + FVector(0.0f, 0.0f, BobOffset));

	if (BubbleMesh)
	{
		const float ScalePulse = 0.35f * (1.0f + 0.08f * FMath::Sin(RunningTime * 4.0f));
		BubbleMesh->SetRelativeScale3D(FVector(ScalePulse));
	}

	// Billboarding para a câmera do jogador (HMD)
	APlayerCameraManager* CamMgr = UGameplayStatics::GetPlayerCameraManager(GetWorld(), 0);
	if (CamMgr)
	{
		FVector CamLoc = CamMgr->GetCameraLocation();
		FRotator LookRot = (CamLoc - GetActorLocation()).Rotation();
		LookRot.Pitch = 0.0f;
		LookRot.Roll = 0.0f;
		if (TitleText) TitleText->SetWorldRotation(LookRot);
		if (DescriptionText) DescriptionText->SetWorldRotation(LookRot);
	}
}

void AProcedureInteractiveTarget::HandleOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor,
                                               UPrimitiveComponent* OtherComp, int32 OtherBodyIndex, bool bFromSweep,
                                               const FHitResult& SweepResult)
{
	if (ActivationGracePeriod > 0.0f || bHasInteracted || !OtherActor || OtherActor == this)
	{
		return;
	}

	// Só aceita colisão do jogador ou de suas mãos / controles VR
	bool bIsPlayerOrHand = false;
	APawn* PlayerPawn = UGameplayStatics::GetPlayerPawn(GetWorld(), 0);
	if (OtherActor == PlayerPawn)
	{
		bIsPlayerOrHand = true;
	}

	const FString CompName = OtherComp ? OtherComp->GetName().ToLower() : FString();
	const FString ActorName = OtherActor->GetName().ToLower();

	if (CompName.Contains(TEXT("hand")) || CompName.Contains(TEXT("poke")) ||
	    CompName.Contains(TEXT("grab")) || CompName.Contains(TEXT("controller")) ||
	    CompName.Contains(TEXT("finger")) || CompName.Contains(TEXT("motion")) ||
	    CompName.Contains(TEXT("sphere")) || CompName.Contains(TEXT("rig")) ||
	    ActorName.Contains(TEXT("pawn")) || ActorName.Contains(TEXT("hand")) ||
	    ActorName.Contains(TEXT("controller")) || ActorName.Contains(TEXT("vr")))
	{
		bIsPlayerOrHand = true;
	}

	if (!bIsPlayerOrHand)
	{
		return;
	}

	TriggerInteraction();
}

void AProcedureInteractiveTarget::TriggerInteraction()
{
	if (bHasInteracted)
	{
		return;
	}

	bHasInteracted = true;
	UE_LOG(LogTemp, Warning, TEXT("ProcedureTarget: Alvo da Etapa %d acionado pelo usuário!"), StepNumber);

	OnTargetInteracted.Broadcast(StepNumber);
	Destroy();
}

void AProcedureInteractiveTarget::SetupTarget(int32 InStepNumber, const FString& InTitle, const FString& InInstruction, const FVector& InWorldLocation)
{
	StepNumber = InStepNumber;
	StepTitle = InTitle;
	Instruction = InInstruction;
	BaseLocation = InWorldLocation;
	SetActorLocation(InWorldLocation);

	if (TitleText)
	{
		TitleText->SetText(FText::FromString(StepTitle));
	}
	if (DescriptionText)
	{
		DescriptionText->SetText(FText::FromString(Instruction));
	}
}

// ============================================================================
// DIRETOR / ORQUESTRADOR DO FLUXO CLÍNICO APÓS O DIÁLOGO
// ============================================================================

AClinicalProcedureDirector::AClinicalProcedureDirector()
{
	PrimaryActorTick.bCanEverTick = true;
	CurrentStepNumber = 0;
	bProcedureStarted = false;
	bProcedureCompleted = false;
	DialogueCheckTimer = 0.0f;
	TransitionTimer = 0.0f;
	bWaitingForNextStep = false;
	PendingStepNumber = 0;
}

void AClinicalProcedureDirector::BeginPlay()
{
	Super::BeginPlay();
	UE_LOG(LogTemp, Warning, TEXT("ClinicalProcedureDirector iniciado no mundo. Monitorando fim do diálogo..."));
}

void AClinicalProcedureDirector::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	// Se ainda não começou, monitora o término do diálogo
	if (!bProcedureStarted)
	{
		CheckDialogueEndCondition(DeltaTime);
	}

	// Transição suave entre etapas com pequeno intervalo
	if (bWaitingForNextStep)
	{
		TransitionTimer -= DeltaTime;
		if (TransitionTimer <= 0.0f)
		{
			bWaitingForNextStep = false;
			AdvanceToStep(PendingStepNumber);
		}
	}

	// Suporte a depuração no Editor (Teclas P ou N avançam a etapa)
	APlayerController* PC = UGameplayStatics::GetPlayerController(GetWorld(), 0);
	if (PC)
	{
		if (PC->WasInputKeyJustPressed(EKeys::P) || PC->WasInputKeyJustPressed(EKeys::N))
		{
			if (!bProcedureStarted)
			{
				StartProcedure();
			}
			else if (CurrentActiveTarget && IsValid(CurrentActiveTarget))
			{
				CurrentActiveTarget->TriggerInteraction();
			}
		}
	}
}

void AClinicalProcedureDirector::CheckDialogueEndCondition(float DeltaTime)
{
	if (bProcedureStarted)
	{
		return;
	}

	DialogueCheckTimer += DeltaTime;
	if (DialogueCheckTimer < 0.35f)
	{
		return;
	}
	DialogueCheckTimer = 0.0f;

	// 1. Procura o paciente e seu componente de voz
	AActor* PatientActor = FindPatientActor();
	UPatientVoiceComponent* VoiceComp = nullptr;
	if (PatientActor)
	{
		VoiceComp = PatientActor->FindComponentByClass<UPatientVoiceComponent>();
		if (!VoiceComp)
		{
			TArray<UChildActorComponent*> ChildComps;
			PatientActor->GetComponents<UChildActorComponent>(ChildComps);
			for (UChildActorComponent* Child : ChildComps)
			{
				if (Child && Child->GetChildActor())
				{
					VoiceComp = Child->GetChildActor()->FindComponentByClass<UPatientVoiceComponent>();
					if (VoiceComp) break;
				}
			}
		}
	}

	// 2. Busca o Storyteller no mundo
	TArray<AActor*> AllActors;
	UGameplayStatics::GetAllActorsOfClass(GetWorld(), AActor::StaticClass(), AllActors);

	AActor* StoryTeller = nullptr;
	for (AActor* Act : AllActors)
	{
		if (Act && Act->GetName().Contains(TEXT("StoryTeller")))
		{
			StoryTeller = Act;
			break;
		}
	}

	if (StoryTeller)
	{
		FIntProperty* IndexProp = CastField<FIntProperty>(StoryTeller->GetClass()->FindPropertyByName(TEXT("CurrentStoryIndex")));
		FArrayProperty* ListProp = CastField<FArrayProperty>(StoryTeller->GetClass()->FindPropertyByName(TEXT("StoryList")));
		FArrayProperty* BubblesProp = CastField<FArrayProperty>(StoryTeller->GetClass()->FindPropertyByName(TEXT("ActiveBubbles")));

		if (IndexProp && ListProp)
		{
			int32 CurrentIndex = IndexProp->GetPropertyValue_InContainer(StoryTeller);
			FScriptArrayHelper ListHelper(ListProp, ListProp->ContainerPtrToValuePtr<void>(StoryTeller));
			int32 TotalStories = ListHelper.Num();

			int32 NumActiveBubbles = 0;
			if (BubblesProp)
			{
				FScriptArrayHelper BubbleHelper(BubblesProp, BubblesProp->ContainerPtrToValuePtr<void>(StoryTeller));
				NumActiveBubbles = BubbleHelper.Num();
			}

			// O Storyteller original possui 2 histórias (Índice 0: pia, Índice 1: diálogo).
			// O diálogo SÓ TERMINA quando CurrentIndex >= TotalStories (ou seja, CurrentIndex >= 2)!
			const bool bStoryTellerFinished = (CurrentIndex >= TotalStories && TotalStories > 0 && NumActiveBubbles == 0);

			// O paciente não pode estar falando no momento
			const bool bIsSpeaking = (VoiceComp && VoiceComp->IsSpeaking());

			// Verifica se o paciente já falou alguma das falas do diálogo
			bool bHasSpokenDialogue = false;
			if (VoiceComp)
			{
				const FString CurLine = VoiceComp->GetCurrentLine().ToString();
				if (CurLine.Contains(TEXT("P1")) || CurLine.Contains(TEXT("P2")) ||
				    CurLine.Contains(TEXT("P3")) || CurLine.Contains(TEXT("P4")) ||
				    CurLine.Contains(TEXT("P5")) || CurLine.Contains(TEXT("P6")))
				{
					bHasSpokenDialogue = true;
				}
			}

			// Verifica se há algum quiz na tela
			bool bQuizActive = false;
			for (AActor* Act : AllActors)
			{
				if (Act && Act->GetName().Contains(TEXT("Quiz")))
				{
					bQuizActive = true;
					break;
				}
			}

			// Condição real: O Storyteller concluiu todas as histórias (CurrentIndex >= 2),
			// o paciente terminou todas as falas (!bIsSpeaking) e não há quiz ativo na tela.
			if (bStoryTellerFinished && !bIsSpeaking && !bQuizActive && StoryTeller->GetGameTimeSinceCreation() > 15.0f)
			{
				UE_LOG(LogTemp, Warning, TEXT("ClinicalProcedureDirector: Diálogo concluído e falas do paciente encerradas com sucesso! Iniciando Etapa 8..."));
				StartProcedure();
			}
			else if (bHasSpokenDialogue && !bIsSpeaking && !bQuizActive && NumActiveBubbles == 0 && CurrentIndex >= 1 && StoryTeller->GetGameTimeSinceCreation() > 25.0f)
			{
				// Fallback caso o Storyteller fique em índice 1 mas todas as falas e o quiz tenham terminado
				UE_LOG(LogTemp, Warning, TEXT("ClinicalProcedureDirector: Diálogo finalizado via falas concluídas! Iniciando Etapa 8..."));
				StartProcedure();
			}
		}
	}
}

void AClinicalProcedureDirector::StartProcedure()
{
	if (bProcedureStarted)
	{
		return;
	}

	bProcedureStarted = true;
	UE_LOG(LogTemp, Warning, TEXT("ClinicalProcedureDirector: === INICIANDO PROCEDIMENTO CLÍNICO DE COLETA ==="));

	// Inicia imediatamente pela Etapa 8: Posicionamento do braço na calha
	AdvanceToStep(8);
}

void AClinicalProcedureDirector::AdvanceToStep(int32 NextStepNumber)
{
	CurrentStepNumber = NextStepNumber;

	if (CurrentActiveTarget && IsValid(CurrentActiveTarget))
	{
		CurrentActiveTarget->Destroy();
		CurrentActiveTarget = nullptr;
	}

	SpawnTargetForCurrentStep();
}

void AClinicalProcedureDirector::SpawnTargetForCurrentStep()
{
	FString Title;
	FString Instruction;

	switch (CurrentStepNumber)
	{
	case 8:
		Title = TEXT("ETAPA 8 [CRÍTICA]");
		Instruction = TEXT("Posicione o braço do paciente na calha com a palma para cima");
		break;
	case 9:
		Title = TEXT("ETAPA 9 [CRÍTICA]");
		Instruction = TEXT("Arregace a manga do casaco para expor a fossa antecubital");
		break;
	case 15:
	case 16:
		Title = TEXT("ETAPAS 15 & 16 [MUITO CRÍTICA]");
		Instruction = TEXT("Organize e confira a bandeja com os materiais de venopunção");
		break;
	case 10:
		Title = TEXT("ETAPA 10 [EXTREMAMENTE CRÍTICA]");
		Instruction = TEXT("Aplique o garrote 7 a 10 cm acima com as pontas viradas para cima");
		break;
	case 11:
	case 12:
		Title = TEXT("ETAPAS 11 & 12 [MUITO CRÍTICA]");
		Instruction = TEXT("Palpe a fossa cubital e selecione a Veia Mediana Cubital");
		break;
	case 13:
		Title = TEXT("ETAPA 13 [MUITO CRÍTICA]");
		Instruction = TEXT("Solte o garrote para evitar estase e hemoconcentração");
		break;
	case 99:
		Title = TEXT("PARABÉNS! FASE DE PREPARAÇÃO CONCLUÍDA");
		Instruction = TEXT("Conformidade de 100% com o protocolo EERP-USP!");
		break;
	default:
		return;
	}

	const FVector TargetLoc = CalculateTargetLocationForStep(CurrentStepNumber);

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	CurrentActiveTarget = GetWorld()->SpawnActor<AProcedureInteractiveTarget>(
		AProcedureInteractiveTarget::StaticClass(), TargetLoc, FRotator::ZeroRotator, SpawnParams);

	if (CurrentActiveTarget)
	{
		CurrentActiveTarget->OnTargetInteracted.AddDynamic(this, &AClinicalProcedureDirector::HandleTargetInteracted);
		CurrentActiveTarget->SetupTarget(CurrentStepNumber, Title, Instruction, TargetLoc);
	}

	OnStepChanged.Broadcast(CurrentStepNumber, Title);
	UE_LOG(LogTemp, Warning, TEXT("ClinicalProcedureDirector: Alvo gerado com sucesso para Etapa %d em %s"),
		CurrentStepNumber, *TargetLoc.ToString());
}

FVector AClinicalProcedureDirector::CalculateTargetLocationForStep(int32 StepNum)
{
	AActor* Patient = FindPatientActor();
	USkeletalMeshComponent* BodyMesh = nullptr;

	if (Patient)
	{
		TArray<USkeletalMeshComponent*> Skels;
		Patient->GetComponents<USkeletalMeshComponent>(Skels);
		for (USkeletalMeshComponent* Skel : Skels)
		{
			if (Skel && Skel->GetName().ToLower().Contains(TEXT("body")))
			{
				BodyMesh = Skel;
				break;
			}
		}

		if (!BodyMesh)
		{
			TArray<UChildActorComponent*> ChildComps;
			Patient->GetComponents<UChildActorComponent>(ChildComps);
			for (UChildActorComponent* Child : ChildComps)
			{
				if (Child && Child->GetChildActor())
				{
					TArray<USkeletalMeshComponent*> ChildSkels;
					Child->GetChildActor()->GetComponents<USkeletalMeshComponent>(ChildSkels);
					for (USkeletalMeshComponent* Skel : ChildSkels)
					{
						if (Skel && Skel->GetName().ToLower().Contains(TEXT("body")))
						{
							BodyMesh = Skel;
							break;
						}
					}
					if (BodyMesh) break;
				}
			}
		}
	}

	// 1. Etapa 8: Calha de apoio do braço direito
	if (StepNum == 8)
	{
		if (BodyMesh && BodyMesh->DoesSocketExist(TEXT("lowerarm_r")))
		{
			return BodyMesh->GetSocketLocation(TEXT("lowerarm_r")) + FVector(0.0f, 22.0f, 12.0f);
		}
		if (Patient)
		{
			return Patient->GetActorLocation() + FVector(20.0f, 35.0f, 65.0f);
		}
		return FVector(10.0f, 35.0f, 75.0f);
	}

	// 2. Etapa 9: Manga do antebraço direito
	if (StepNum == 9)
	{
		if (BodyMesh && BodyMesh->DoesSocketExist(TEXT("lowerarm_r")))
		{
			return BodyMesh->GetSocketLocation(TEXT("lowerarm_r")) + FVector(0.0f, 6.0f, 10.0f);
		}
		if (Patient)
		{
			return Patient->GetActorLocation() + FVector(20.0f, 25.0f, 68.0f);
		}
		return FVector(10.0f, 25.0f, 75.0f);
	}

	// 3. Etapas 15 & 16: Bandeja de materiais
	if (StepNum == 15 || StepNum == 16)
	{
		TArray<AActor*> TrayAnchors;
		UGameplayStatics::GetAllActorsWithTag(GetWorld(), TEXT("Tray"), TrayAnchors);
		if (TrayAnchors.Num() == 0)
		{
			UGameplayStatics::GetAllActorsWithTag(GetWorld(), TEXT("bandeja"), TrayAnchors);
		}
		for (AActor* Act : TrayAnchors)
		{
			if (Act) return Act->GetActorLocation() + FVector(0.0f, 0.0f, 15.0f);
		}

		TArray<AActor*> AllActors;
		UGameplayStatics::GetAllActorsOfClass(GetWorld(), AActor::StaticClass(), AllActors);
		for (AActor* Act : AllActors)
		{
			if (Act && (Act->GetName().Contains(TEXT("Anchor_Tray")) || Act->GetName().Contains(TEXT("Tray"))))
			{
				return Act->GetActorLocation() + FVector(0.0f, 0.0f, 15.0f);
			}
		}

		if (Patient)
		{
			return Patient->GetActorLocation() + FVector(45.0f, 40.0f, 65.0f);
		}
		return FVector(35.0f, 45.0f, 75.0f);
	}

	// 4. Etapas 10 & 13: Garrote (Braço superior, 7 a 10 cm acima da fossa cubital)
	if (StepNum == 10 || StepNum == 13)
	{
		if (BodyMesh && BodyMesh->DoesSocketExist(TEXT("upperarm_r")) && BodyMesh->DoesSocketExist(TEXT("lowerarm_r")))
		{
			FVector UpLoc = BodyMesh->GetSocketLocation(TEXT("upperarm_r"));
			FVector LowLoc = BodyMesh->GetSocketLocation(TEXT("lowerarm_r"));
			return (UpLoc * 0.40f + LowLoc * 0.60f) + FVector(0.0f, 0.0f, 8.0f);
		}
		if (Patient)
		{
			return Patient->GetActorLocation() + FVector(10.0f, 22.0f, 82.0f);
		}
		return FVector(10.0f, 22.0f, 85.0f);
	}

	// 5. Etapas 11 & 12: Fossa antecubital (Veia Mediana Cubital)
	if (StepNum == 11 || StepNum == 12)
	{
		if (BodyMesh && BodyMesh->DoesSocketExist(TEXT("lowerarm_r")))
		{
			return BodyMesh->GetSocketLocation(TEXT("lowerarm_r")) + FVector(4.0f, -2.0f, 6.0f);
		}
		if (Patient)
		{
			return Patient->GetActorLocation() + FVector(18.0f, 28.0f, 70.0f);
		}
		return FVector(18.0f, 28.0f, 75.0f);
	}

	// Conclusão: Em frente ao peito do paciente
	if (BodyMesh && BodyMesh->DoesSocketExist(TEXT("spine_03")))
	{
		return BodyMesh->GetSocketLocation(TEXT("spine_03")) + FVector(45.0f, 0.0f, 10.0f);
	}
	if (Patient)
	{
		return Patient->GetActorLocation() + FVector(40.0f, 0.0f, 80.0f);
	}
	return FVector(40.0f, 0.0f, 90.0f);
}

void AClinicalProcedureDirector::HandleTargetInteracted(int32 StepNumber)
{
	UPatientProcedureComponent* ProcComp = GetProcedureComponent();

	switch (StepNumber)
	{
	case 8: // Posicionamento do braço na calha
		if (ProcComp)
		{
			ProcComp->SetArmInCollectionPose(true);
		}
		UE_LOG(LogTemp, Warning, TEXT("ClinicalProcedureDirector: Etapa 8 concluída! Braço supinado na calha."));
		bWaitingForNextStep = true;
		TransitionTimer = 1.2f;
		PendingStepNumber = 9;
		break;

	case 9: // Arregaçar manga / expor fossa cubital
		if (ProcComp)
		{
			ProcComp->ExposeRightArm(true);
		}
		UE_LOG(LogTemp, Warning, TEXT("ClinicalProcedureDirector: Etapa 9 concluída! Manga arregaçada."));
		bWaitingForNextStep = true;
		TransitionTimer = 1.2f;
		PendingStepNumber = 16; // Bandeja de materiais
		break;

	case 15:
	case 16: // Reunir materiais na bandeja
		if (ProcComp)
		{
			ProcComp->AddMaterialToTray(EClinicalMaterialItem::Tourniquet);
			ProcComp->AddMaterialToTray(EClinicalMaterialItem::NeedleWithHolder);
			ProcComp->AddMaterialToTray(EClinicalMaterialItem::CollectionTubes);
			ProcComp->AddMaterialToTray(EClinicalMaterialItem::AlcoholWipes70);
			ProcComp->AddMaterialToTray(EClinicalMaterialItem::DryCotton);
			ProcComp->AddMaterialToTray(EClinicalMaterialItem::AdhesiveBandage);
			ProcComp->AddMaterialToTray(EClinicalMaterialItem::ProcedureGloves);
		}
		UE_LOG(LogTemp, Warning, TEXT("ClinicalProcedureDirector: Etapas 15 e 16 concluídas! Bandeja completa."));
		bWaitingForNextStep = true;
		TransitionTimer = 1.2f;
		PendingStepNumber = 10; // Aplicar garrote
		break;

	case 10: // Aplicar o garrote
		if (ProcComp)
		{
			ProcComp->ApplyTourniquet(true);
		}
		UE_LOG(LogTemp, Warning, TEXT("ClinicalProcedureDirector: Etapa 10 concluída! Garrote aplicado."));
		bWaitingForNextStep = true;
		TransitionTimer = 1.2f;
		PendingStepNumber = 11; // Inspecionar/Palpar veias
		break;

	case 11:
	case 12: // Palpar e selecionar a Veia Mediana Cubital
		if (ProcComp)
		{
			ProcComp->PalpateVein(EVeinType::MedianaCubital);
			ProcComp->SelectVein(EVeinType::MedianaCubital);
		}
		UE_LOG(LogTemp, Warning, TEXT("ClinicalProcedureDirector: Etapas 11 e 12 concluídas! Veia Mediana Cubital selecionada."));
		bWaitingForNextStep = true;
		TransitionTimer = 1.2f;
		PendingStepNumber = 13; // Soltar o garrote
		break;

	case 13: // Soltar o garrote
		if (ProcComp)
		{
			ProcComp->ReleaseTourniquet();
		}
		UE_LOG(LogTemp, Warning, TEXT("ClinicalProcedureDirector: Etapa 13 concluída! Garrote solto, hemoconcentração prevenida."));
		bWaitingForNextStep = true;
		TransitionTimer = 1.2f;
		PendingStepNumber = 99; // Finalização
		break;

	case 99: // Procedimento completo
		bProcedureCompleted = true;
		if (ProcComp)
		{
			float FinalScore = ProcComp->CalculateClinicalScore();
			OnProcedureCompleted.Broadcast(FinalScore);
			UE_LOG(LogTemp, Warning, TEXT("ClinicalProcedureDirector: PROCEDIMENTO DE PREPARO CONCLUÍDO! Pontuação: %.1f%%"), FinalScore);
		}
		break;

	default:
		break;
	}
}

AActor* AClinicalProcedureDirector::FindPatientActor() const
{
	TArray<AActor*> FoundActors;
	UGameplayStatics::GetAllActorsWithTag(GetWorld(), TEXT("Patient"), FoundActors);
	if (FoundActors.Num() > 0) return FoundActors[0];

	UGameplayStatics::GetAllActorsWithTag(GetWorld(), TEXT("paciente"), FoundActors);
	if (FoundActors.Num() > 0) return FoundActors[0];

	TArray<AActor*> AllActors;
	UGameplayStatics::GetAllActorsOfClass(GetWorld(), AActor::StaticClass(), AllActors);
	for (AActor* Act : AllActors)
	{
		if (Act && (Act->GetName().Contains(TEXT("Patient")) || Act->GetName().Contains(TEXT("Emanuel"))))
		{
			return Act;
		}
	}
	return nullptr;
}

UPatientProcedureComponent* AClinicalProcedureDirector::GetProcedureComponent() const
{
	AActor* Patient = FindPatientActor();
	if (Patient)
	{
		if (UPatientProcedureComponent* Comp = Patient->FindComponentByClass<UPatientProcedureComponent>())
		{
			return Comp;
		}

		TArray<UChildActorComponent*> ChildComps;
		Patient->GetComponents<UChildActorComponent>(ChildComps);
		for (UChildActorComponent* Child : ChildComps)
		{
			if (Child && Child->GetChildActor())
			{
				if (UPatientProcedureComponent* Comp = Child->GetChildActor()->FindComponentByClass<UPatientProcedureComponent>())
				{
					return Comp;
				}
			}
		}
	}

	TArray<AActor*> AllActors;
	UGameplayStatics::GetAllActorsOfClass(GetWorld(), AActor::StaticClass(), AllActors);
	for (AActor* Act : AllActors)
	{
		if (Act)
		{
			if (UPatientProcedureComponent* Comp = Act->FindComponentByClass<UPatientProcedureComponent>())
			{
				return Comp;
			}
		}
	}
	return nullptr;
}
