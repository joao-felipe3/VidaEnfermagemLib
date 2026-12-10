#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "VidaCookReferences.generated.h"

/**
 * Referências fixas aos assets que o código carrega por caminho (LoadObject/LoadClass).
 *
 * O cooker não enxerga esses caminhos em texto, então sem isto os assets ficam de fora
 * do APK e a função correspondente falha só no headset. Ao adicionar um LoadObject de um
 * asset do projeto que o mapa não usa, inclua o caminho em VidaCookReferences.cpp.
 */
UCLASS()
class MEDICALGESTURELIB_API UVidaCookReferences : public UObject
{
	GENERATED_BODY()

public:
	UVidaCookReferences();

	UPROPERTY()
	TArray<TObjectPtr<UObject>> Assets;
};
