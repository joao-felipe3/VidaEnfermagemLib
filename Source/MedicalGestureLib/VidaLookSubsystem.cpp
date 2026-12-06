#include "VidaLookSubsystem.h"

#include "Components/LightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "UObject/UObjectIterator.h"

namespace
{
	TAutoConsoleVariable<float> CVarLightScale(
		TEXT("vida.LightScale"), -1.0f,
		TEXT("Fator das luzes diretas do nivel. -1 = automatico (reduz sem Mobile HDR)."));
	TAutoConsoleVariable<float> CVarIndirectScale(
		TEXT("vida.IndirectScale"), -1.0f,
		TEXT("Fator da luz baked (lightmaps e skylight). -1 = automatico (reduz sem Mobile HDR)."));

	bool IsMobileHdrOn()
	{
		const IConsoleVariable* Hdr = IConsoleManager::Get().FindConsoleVariable(TEXT("r.MobileHDR"));
		return Hdr && Hdr->GetInt() != 0;
	}
}

bool UVidaLookSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	return World && World->IsGameWorld() && Super::ShouldCreateSubsystem(Outer);
}

TStatId UVidaLookSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UVidaLookSubsystem, STATGROUP_Tickables);
}

void UVidaLookSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	bBegunPlay = true;
	float Direct, Indirect;
	ComputeTargetScales(Direct, Indirect);
	Apply(Direct, Indirect);
}

void UVidaLookSubsystem::ComputeTargetScales(float& OutDirect, float& OutIndirect) const
{
	const bool bHdr = IsMobileHdrOn();
	const float ManualDirect = CVarLightScale.GetValueOnGameThread();
	const float ManualIndirect = CVarIndirectScale.GetValueOnGameThread();
	OutDirect = ManualDirect >= 0.0f ? ManualDirect : (bHdr ? 1.0f : DefaultNoHdrDirectScale);
	OutIndirect = ManualIndirect >= 0.0f ? ManualIndirect : (bHdr ? 1.0f : DefaultNoHdrIndirectScale);
}

void UVidaLookSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	if (!bBegunPlay)
	{
		return;
	}
	float Direct, Indirect;
	ComputeTargetScales(Direct, Indirect);
	if (!FMath::IsNearlyEqual(Direct, AppliedDirect, 0.001f) || !FMath::IsNearlyEqual(Indirect, AppliedIndirect, 0.001f))
	{
		Apply(Direct, Indirect);
	}
}

void UVidaLookSubsystem::Apply(float DirectScale, float IndirectScale)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	int32 Changed = 0;
	for (TObjectIterator<ULightComponentBase> It; It; ++It)
	{
		ULightComponentBase* Light = *It;
		if (!Light || Light->GetWorld() != World || Light->IsTemplate())
		{
			continue;
		}

		float& Base = BaseIntensity.FindOrAdd(Light, Light->Intensity);
		const float NewIntensity = Base * DirectScale;
		if (ULightComponent* Regular = Cast<ULightComponent>(Light))
		{
			Regular->SetIntensity(NewIntensity);
			++Changed;
		}
		else if (USkyLightComponent* Sky = Cast<USkyLightComponent>(Light))
		{
			Sky->SetIntensity(NewIntensity);
			++Changed;
		}
	}

	// A luz baked (lightmaps e iluminação indireta do skylight) não responde à intensidade
	// das luzes: ela é escalada pelo "Indirect Lighting Intensity" do pós-processamento
	int32 Volumes = 0;
	for (TActorIterator<APostProcessVolume> It(World); It; ++It)
	{
		APostProcessVolume* Volume = *It;
		if (Volume && Volume->bUnbound)
		{
			Volume->Settings.bOverride_IndirectLightingIntensity = true;
			Volume->Settings.IndirectLightingIntensity = IndirectScale;
			++Volumes;
		}
	}

	AppliedDirect = DirectScale;
	AppliedIndirect = IndirectScale;
	UE_LOG(LogTemp, Warning, TEXT("VidaLook: luz direta x%.2f em %d luzes, luz baked x%.2f em %d volumes (Mobile HDR %s)."),
		DirectScale, Changed, IndirectScale, Volumes, IsMobileHdrOn() ? TEXT("ligado") : TEXT("desligado"));
}
