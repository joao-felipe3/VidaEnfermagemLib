#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "VidaLookSubsystem.generated.h"

class ULightComponentBase;

/**
 * Compensa o brilho da cena quando o Mobile HDR está desligado.
 *
 * Sem HDR o Unreal não aplica o tonemapper, então as superfícies claras estouram para
 * o branco. Este subsistema multiplica a intensidade das luzes do nível por um fator
 * (a luz baked das lightmaps não muda).
 *
 * Console: vida.LightScale <fator>  (-1 = automático: DefaultNoHdrScale sem HDR, 1 com HDR)
 */
UCLASS()
class MEDICALGESTURELIB_API UVidaLookSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	// Fatores usados quando o Mobile HDR está desligado (calibrados contra a imagem com HDR)
	static constexpr float DefaultNoHdrDirectScale = 0.5f;    // luzes diretas
	static constexpr float DefaultNoHdrIndirectScale = 0.62f; // lightmaps e skylight baked

	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

private:
	void ComputeTargetScales(float& OutDirect, float& OutIndirect) const;
	void Apply(float DirectScale, float IndirectScale);

	// Intensidade original de cada luz, para poder reaplicar outro fator
	TMap<TWeakObjectPtr<ULightComponentBase>, float> BaseIntensity;
	float AppliedDirect = 1.0f;
	float AppliedIndirect = 1.0f;
	bool bBegunPlay = false;
};
