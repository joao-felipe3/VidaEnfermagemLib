#include "VoiceMicButton.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Components/WidgetComponent.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "PatientVoiceComponent.h"
#include "ProcedureStepActors.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	TAutoConsoleVariable<int32> CVarMicButtonForceShow(
		TEXT("vida.MicButton.ForceShow"), 0,
		TEXT("1 = mostra o botao de microfone mesmo fora do dialogo (teste)."));

	TAutoConsoleVariable<int32> CVarMicButtonTestAtHand(
		TEXT("vida.MicButton.TestAtHand"), 0,
		TEXT("1 = coloca o botao em cima da mao rastreada (teste do toque)."));

	const FLinearColor IdleColor(0.0f, 0.35f, 1.0f);
	const FLinearColor RecordingColor(1.0f, 0.03f, 0.02f);
	const FLinearColor BusyColor(1.0f, 0.55f, 0.0f);
	const FLinearColor SuccessColor(0.02f, 0.75f, 0.15f);

	constexpr float ButtonDiameterCm = 7.0f;
	constexpr float TouchRadiusCm = 4.5f;
	// Distância do centro da esfera até um osso da mão que conta como encostar
	constexpr float HandTouchDistanceCm = 6.5f;
	constexpr float TouchDwellSeconds = 0.12f;
	constexpr float TouchReleaseSeconds = 0.3f;
	constexpr float TouchCooldownSeconds = 1.0f;
	constexpr float RepositionDistanceCm = 100.0f;

	// Quebra o texto em linhas curtas (o TextRender não faz isso sozinho)
	FString WrapText(const FString& Text, int32 MaxChars, int32 MaxLines)
	{
		TArray<FString> Words;
		Text.ParseIntoArrayWS(Words);

		TArray<FString> Lines;
		FString Line;
		for (const FString& Word : Words)
		{
			if (!Line.IsEmpty() && Line.Len() + 1 + Word.Len() > MaxChars)
			{
				Lines.Add(Line);
				Line.Reset();
			}
			Line += Line.IsEmpty() ? Word : TEXT(" ") + Word;
		}
		if (!Line.IsEmpty())
		{
			Lines.Add(Line);
		}
		if (Lines.Num() > MaxLines)
		{
			Lines.SetNum(MaxLines);
			Lines.Last() += TEXT("...");
		}
		return FString::Join(Lines, TEXT("\n"));
	}
}

AVoiceMicButton::AVoiceMicButton()
{
	PrimaryActorTick.bCanEverTick = true;

	TouchSphere = CreateDefaultSubobject<USphereComponent>(TEXT("TouchSphere"));
	RootComponent = TouchSphere;
	TouchSphere->SetSphereRadius(TouchRadiusCm);
	// Mesmo perfil da BP_ActionBubble, que as mãos já acionam
	TouchSphere->SetCollisionProfileName(TEXT("OverlapAll"));
	TouchSphere->SetGenerateOverlapEvents(true);

	ButtonMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("ButtonMesh"));
	ButtonMesh->SetupAttachment(TouchSphere);
	ButtonMesh->SetCollisionProfileName(TEXT("NoCollision"));
	ButtonMesh->SetCastShadow(false);
	ButtonMesh->SetRelativeScale3D(FVector(ButtonDiameterCm / 100.0f));

	static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereMesh(
		TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	if (SphereMesh.Succeeded())
	{
		ButtonMesh->SetStaticMesh(SphereMesh.Object);
	}
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> ShapeMaterial(
		TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	if (ShapeMaterial.Succeeded())
	{
		ButtonMesh->SetMaterial(0, ShapeMaterial.Object);
	}

	TitleText = CreateDefaultSubobject<UTextRenderComponent>(TEXT("TitleText"));
	TitleText->SetupAttachment(TouchSphere);
	TitleText->SetRelativeLocation(FVector(0.0f, 0.0f, 6.0f));
	TitleText->SetHorizontalAlignment(EHTA_Center);
	TitleText->SetVerticalAlignment(EVRTA_TextBottom);
	TitleText->SetWorldSize(2.6f);

	DetailText = CreateDefaultSubobject<UTextRenderComponent>(TEXT("DetailText"));
	DetailText->SetupAttachment(TouchSphere);
	DetailText->SetRelativeLocation(FVector(0.0f, 0.0f, -5.5f));
	DetailText->SetHorizontalAlignment(EHTA_Center);
	DetailText->SetVerticalAlignment(EVRTA_TextTop);
	DetailText->SetWorldSize(1.7f);
}

void AVoiceMicButton::Setup(UPatientVoiceEvaluationComponent* InVoice)
{
	Voice = InVoice;
	if (InVoice)
	{
		InVoice->OnEvaluationCompleted.AddUniqueDynamic(this, &AVoiceMicButton::HandleEvaluationCompleted);
	}
	ButtonMaterial = ButtonMesh->CreateAndSetMaterialInstanceDynamic(0);

	SetActorHiddenInGame(true);
	SetActorEnableCollision(false);
}

void AVoiceMicButton::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	UPatientVoiceEvaluationComponent* Component = Voice.Get();
	if (!Component)
	{
		SetShown(false);
		return;
	}

	DialogueCheckTimer -= DeltaTime;
	if (DialogueCheckTimer <= 0.0f)
	{
		DialogueCheckTimer = 0.25f;
		const bool bWasActive = bDialogueActive;
		bDialogueActive = IsDialogueActive();
		if (bDialogueActive != bWasActive)
		{
			UE_LOG(LogTemp, Warning, TEXT("VoiceMicButton: Dialogo %s."),
				bDialogueActive ? TEXT("ativo") : TEXT("encerrado"));
		}
	}

	const bool bForced = CVarMicButtonForceShow.GetValueOnGameThread() != 0;
	DialogueInactiveTime = (bDialogueActive || bForced) ? 0.0f : DialogueInactiveTime + DeltaTime;
	MessageTimeLeft = FMath::Max(0.0f, MessageTimeLeft - DeltaTime);

	// Diálogo encerrado por outro caminho (toque no quiz) com o microfone aberto pelo botão
	if (bStartedByButton && Component->bIsRecording && DialogueInactiveTime > 1.0f)
	{
		Component->CancelRecording();
		bStartedByButton = false;
	}

	const bool bDialogueRecently = bForced || bDialogueActive || (bShown && DialogueInactiveTime <= 1.0f);
	const bool bWantsShown = bDialogueRecently || Component->bIsEvaluating || MessageTimeLeft > 0.0f;

	APlayerCameraManager* Camera = UGameplayStatics::GetPlayerCameraManager(GetWorld(), 0);
	if (!Camera)
	{
		return;
	}
	const FVector HeadLocation = Camera->GetCameraLocation();

	// Reposiciona quando o aluno se afasta, ou quando a altura da cabeça muda muito
	// (no primeiro quadro o rastreamento ainda devolve a cabeça na altura zero)
	const float WantedHeightDelta = HeadLocation.Z + HeadOffset.Z - GetActorLocation().Z;
	if (bWantsShown && (!bShown || FVector::Dist2D(HeadLocation, GetActorLocation()) > RepositionDistanceCm
		|| FMath::Abs(WantedHeightDelta) > 45.0f))
	{
		PlaceNearPlayer(HeadLocation, Camera->GetCameraRotation().Yaw);
	}
	SetShown(bWantsShown);
	if (!bShown)
	{
		return;
	}

	if (Component->bIsRecording)
	{
		RecordingTime += DeltaTime;
		if (bStartedByButton && RecordingTime >= MaxRecordingSeconds)
		{
			StopAndSend();
		}
	}
	else
	{
		RecordingTime = 0.0f;
		bStartedByButton = false;
	}

	// Teste: depois que a mão saiu da esfera (botão armado), leva a esfera até a mão
	if (CVarMicButtonTestAtHand.GetValueOnGameThread() != 0 && bTouchArmed && !bTestPlaced)
	{
		FVector HandPoint;
		FString Who;
		if (GetNearestHandPoint(GetActorLocation(), HandPoint, Who))
		{
			bTestPlaced = true;
			SetActorLocation(HandPoint);
			UE_LOG(LogTemp, Warning, TEXT("VoiceMicButton: [teste] botao levado para a mao '%s' em %s."), *Who, *HandPoint.ToString());
		}
	}

	// Diagnóstico: mão mais próxima, a cada 3 s
	DebugLogTimer -= DeltaTime;
	if (DebugLogTimer <= 0.0f)
	{
		DebugLogTimer = 3.0f;
		FVector HandPoint;
		FString Who;
		if (GetNearestHandPoint(GetActorLocation(), HandPoint, Who))
		{
			UE_LOG(LogTemp, Log, TEXT("VoiceMicButton: mao mais proxima '%s' a %.1f cm."), *Who, FVector::Dist(HandPoint, GetActorLocation()));
		}
		else
		{
			UE_LOG(LogTemp, Log, TEXT("VoiceMicButton: nenhuma mao rastreada encontrada no pawn."));
		}
	}

	UpdateTouch(DeltaTime);
	UpdateVisual();

	const FRotator FaceHead = (HeadLocation - GetActorLocation()).Rotation();
	TitleText->SetWorldRotation(FaceHead);
	DetailText->SetWorldRotation(FaceHead);
}

bool AVoiceMicButton::IsDialogueActive() const
{
	// Diálogo já respondido por voz, ou encerrado pelo roteiro (também quando o
	// aluno termina as perguntas tocando no quiz): o botão não faz mais sentido
	if (const UPatientVoiceEvaluationComponent* Component = Voice.Get())
	{
		if (Component->bDialogueCompleted)
		{
			return false;
		}
	}
	for (TActorIterator<AClinicalProcedureDirector> It(GetWorld()); It; ++It)
	{
		if (It->IsDialogueFinished())
		{
			return false;
		}
	}

	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
	{
		const AActor* Actor = *It;
		const FString ClassName = Actor->GetClass()->GetName();
		if (ClassName.StartsWith(TEXT("BP_Dialogue_Step")))
		{
			return true;
		}
		if (ClassName.StartsWith(TEXT("BP_Dialogue_Widget_Manager")) && !Actor->IsHidden())
		{
			TInlineComponentArray<UWidgetComponent*> Widgets(Actor);
			for (const UWidgetComponent* Widget : Widgets)
			{
				if (Widget && Widget->IsVisible())
				{
					return true;
				}
			}
		}
	}
	return false;
}

bool AVoiceMicButton::GetNearestHandPoint(const FVector& From, FVector& OutPoint, FString& OutWho) const
{
	const APawn* Pawn = UGameplayStatics::GetPlayerPawn(GetWorld(), 0);
	if (!Pawn)
	{
		return false;
	}

	float BestSq = TNumericLimits<float>::Max();
	bool bFound = false;
	auto Consider = [&](const FVector& Point, const UActorComponent* Component)
	{
		const float Sq = FVector::DistSquared(Point, From);
		if (Sq < BestSq)
		{
			BestSq = Sq;
			OutPoint = Point;
			OutWho = Component->GetName();
			bFound = true;
		}
	};

	TInlineComponentArray<USceneComponent*> Scenes(Pawn);
	for (const USceneComponent* Scene : Scenes)
	{
		if (!Scene)
		{
			continue;
		}
		const FString Name = Scene->GetName().ToLower();
		const bool bTagged = Scene->ComponentHasTag(TEXT("LeftHand")) || Scene->ComponentHasTag(TEXT("RightHand"));
		const bool bHandName = Name.Contains(TEXT("hand")) || Name.Contains(TEXT("poke")) || Name.Contains(TEXT("finger"));
		if (!bTagged && !bHandName)
		{
			continue;
		}

		if (const USkinnedMeshComponent* Skinned = Cast<USkinnedMeshComponent>(Scene))
		{
			// Mão rastreada: todos os ossos (dedos, palma, punho)
			if (!Skinned->IsVisible() || Skinned->GetNumBones() == 0)
			{
				continue;
			}
			const FTransform ToWorld = Skinned->GetComponentTransform();
			for (int32 Bone = 0; Bone < Skinned->GetNumBones(); ++Bone)
			{
				Consider(Skinned->GetBoneTransform(Bone, ToWorld).GetLocation(), Skinned);
			}
		}
		else if (Name.Contains(TEXT("poke")) || bTagged)
		{
			// Ponto de toque do dedo ou componente da mão sem malha
			Consider(Scene->GetComponentLocation(), Scene);
		}
	}
	return bFound;
}

bool AVoiceMicButton::IsHandTouching() const
{
	// Proximidade dos ossos da mão: não depende da colisão configurada na mão
	FVector HandPoint;
	FString Who;
	if (GetNearestHandPoint(GetActorLocation(), HandPoint, Who)
		&& FVector::Dist(HandPoint, GetActorLocation()) <= HandTouchDistanceCm)
	{
		return true;
	}

	TArray<UPrimitiveComponent*> Overlapping;
	TouchSphere->GetOverlappingComponents(Overlapping);

	for (const UPrimitiveComponent* Component : Overlapping)
	{
		if (!Component || Component->GetOwner() == this)
		{
			continue;
		}
		// Mesmo critério das bolhas do jogo: componentes marcados como mão
		if (Component->ComponentHasTag(TEXT("LeftHand")) || Component->ComponentHasTag(TEXT("RightHand")))
		{
			return true;
		}
		const FString Name = Component->GetName().ToLower();
		if (Cast<APawn>(Component->GetOwner()) && (Name.Contains(TEXT("handmesh")) || Name.Contains(TEXT("poke"))))
		{
			return true;
		}
	}
	return false;
}

void AVoiceMicButton::PlaceNearPlayer(const FVector& HeadLocation, float HeadYaw)
{
	const FRotator Heading(0.0f, HeadYaw, 0.0f);
	SetActorLocation(HeadLocation + Heading.RotateVector(HeadOffset));

	// Uma mão que já esteja ali não pode acionar o botão ao aparecer
	bTouchArmed = false;
	HandInsideTime = 0.0f;
	HandOutsideTime = 0.0f;
}

void AVoiceMicButton::SetShown(bool bShow)
{
	if (bShow == bShown)
	{
		return;
	}
	bShown = bShow;
	UE_LOG(LogTemp, Warning, TEXT("VoiceMicButton: Botao %s em %s."),
		bShow ? TEXT("visivel") : TEXT("oculto"), *GetActorLocation().ToString());
	SetActorHiddenInGame(!bShow);
	SetActorEnableCollision(bShow);
	if (bShow)
	{
		TouchSphere->UpdateOverlaps();
		bTouchArmed = false;
		HandOutsideTime = 0.0f;
		TouchCooldown = TouchCooldownSeconds;
	}
}

void AVoiceMicButton::UpdateTouch(float DeltaTime)
{
	TouchCooldown = FMath::Max(0.0f, TouchCooldown - DeltaTime);

	if (!IsHandTouching())
	{
		HandInsideTime = 0.0f;
		HandOutsideTime += DeltaTime;
		if (HandOutsideTime >= TouchReleaseSeconds)
		{
			bTouchArmed = true;
		}
		return;
	}

	HandOutsideTime = 0.0f;
	HandInsideTime += DeltaTime;
	if (bTouchArmed && TouchCooldown <= 0.0f && HandInsideTime >= TouchDwellSeconds)
	{
		bTouchArmed = false;
		TouchCooldown = TouchCooldownSeconds;
		OnTouched();
	}
}

void AVoiceMicButton::OnTouched()
{
	UPatientVoiceEvaluationComponent* Component = Voice.Get();
	if (!Component || Component->bIsEvaluating)
	{
		return;
	}
	UE_LOG(LogTemp, Warning, TEXT("VoiceMicButton: Botao tocado."));

	if (Component->bIsRecording)
	{
		StopAndSend();
		return;
	}

	// Evita gravar a própria voz do paciente
	const UPatientVoiceComponent* PatientVoice = Component->GetOwner()
		? Component->GetOwner()->FindComponentByClass<UPatientVoiceComponent>()
		: nullptr;
	if (PatientVoice && PatientVoice->IsSpeaking())
	{
		ShowMessage(TEXT("AGUARDE"), TEXT("Espere o paciente terminar de falar"), BusyColor, 2.0f);
		return;
	}

	if (Component->StartRecording())
	{
		bStartedByButton = true;
		RecordingTime = 0.0f;
		MessageTimeLeft = 0.0f;
	}
	else
	{
		ShowMessage(TEXT("SEM MICROFONE"), TEXT("Permita o uso do microfone\ne toque de novo"), BusyColor, 4.0f);
	}
}

void AVoiceMicButton::StopAndSend()
{
	UPatientVoiceEvaluationComponent* Component = Voice.Get();
	if (Component && !Component->StopRecording())
	{
		ShowMessage(TEXT("NÃO OUVI"), TEXT("Fale a frase inteira\ne toque para enviar"), BusyColor, 3.0f);
	}
	bStartedByButton = false;
}

void AVoiceMicButton::HandleEvaluationCompleted(const FVoiceEvaluationResult& Result)
{
	const FString Feedback = WrapText(Result.Feedback, 34, 5);

	if (!Result.bHttpSuccess)
	{
		ShowMessage(TEXT("SEM CONEXÃO"), TEXT("Confira o Wi-Fi e tente de novo"), BusyColor, 6.0f);
	}
	else if (Result.HttpStatusCode != 200)
	{
		ShowMessage(TEXT("ERRO NO SERVIDOR"), FString::Printf(TEXT("Código %d. Tente de novo"), Result.HttpStatusCode), BusyColor, 6.0f);
	}
	else if (Result.bPassed)
	{
		ShowMessage(TEXT("MUITO BEM!"), Feedback, SuccessColor, 6.0f);
	}
	else if (Result.Status == TEXT("retry"))
	{
		ShowMessage(TEXT("NÃO ENTENDI"), TEXT("Toque e fale de novo,\ncom calma"), BusyColor, 5.0f);
	}
	else
	{
		ShowMessage(TEXT("QUASE LÁ"), Feedback, BusyColor, 8.0f);
	}
}

void AVoiceMicButton::ShowMessage(const FString& Title, const FString& Detail, const FLinearColor& Color, float Seconds)
{
	MessageTitle = Title;
	MessageDetail = Detail;
	MessageColor = Color;
	MessageTimeLeft = Seconds;
}

void AVoiceMicButton::UpdateVisual()
{
	const UPatientVoiceEvaluationComponent* Component = Voice.Get();
	if (!Component)
	{
		return;
	}

	FString Title;
	FString Detail;
	FLinearColor Color = IdleColor;
	float Scale = 1.0f;

	if (Component->bIsRecording)
	{
		const int32 Bars = FMath::Clamp(FMath::RoundToInt(Component->MicInputLevel * 12.0f), 0, 12);
		Title = FString::Printf(TEXT("OUVINDO %.0fs"), RecordingTime);
		Detail = FString::ChrN(Bars, TEXT('|')) + TEXT("\nToque para enviar");
		Color = RecordingColor;
		Scale = 1.0f + 0.35f * Component->MicInputLevel;
	}
	else if (Component->bIsEvaluating)
	{
		Title = TEXT("AVALIANDO...");
		Detail = TEXT("Aguarde um instante");
		Color = BusyColor;
		Scale = 1.0f + 0.08f * FMath::Sin(GetWorld()->GetTimeSeconds() * 5.0f);
	}
	else if (MessageTimeLeft > 0.0f)
	{
		Title = MessageTitle;
		Detail = MessageDetail;
		Color = MessageColor;
	}
	else
	{
		Title = TEXT("TOQUE PARA FALAR");
		Detail = FString::Printf(TEXT("Pergunta %d de %d"),
			Component->CurrentQuestionIndex + 1, Component->ScenarioQuestions.Num());
	}

	TitleText->SetText(FText::FromString(Title));
	TitleText->SetTextRenderColor(Color.ToFColor(true));
	// <br> é a quebra de linha entendida pelo TextRender
	DetailText->SetText(FText::FromString(Detail.Replace(TEXT("\n"), TEXT("<br>"))));
	ButtonMesh->SetRelativeScale3D(FVector(Scale * ButtonDiameterCm / 100.0f));
	if (ButtonMaterial)
	{
		ButtonMaterial->SetVectorParameterValue(TEXT("Color"), Color);
	}
}
