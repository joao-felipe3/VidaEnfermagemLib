#include "VidaCookReferences.h"

#include "UObject/ConstructorHelpers.h"

UVidaCookReferences::UVidaCookReferences()
{
	static const TCHAR* const Paths[] = {
		// Poses do braço do paciente
		TEXT("/Game/MetaHumans/Emanuel/Sitted_Ajustado.Sitted_Ajustado"),
		TEXT("/Game/MetaHumans/Emanuel/Sitted_Collecting_Closed.Sitted_Collecting_Closed"),
		// Corpo com antebraços completos (braço exposto)
		TEXT("/Game/MetaHumans/Kellan/Male/Medium/NormalWeight/Body/m_med_nrw_body.m_med_nrw_body"),
		// Garrote
		TEXT("/Game/RefAssets/VIDAEnfermagem/Pickables/TourniquetBuckle/S_TourniquetBuckle_Closed.S_TourniquetBuckle_Closed"),
		TEXT("/Game/RefAssets/VIDAEnfermagem/Pickables/TourniquetBuckle/S_TourniquetBuckle_Open.S_TourniquetBuckle_Open"),
		TEXT("/Game/RefAssets/VIDAEnfermagem/MaterialLibrary/SimpleColors/M_Blue.M_Blue"),
		// Secagem das mãos e palpação das veias
		TEXT("/Game/RefAssets/VIDAEnfermagem/Environment/Clinic/paperTowel/PaperTowel.PaperTowel"),
		TEXT("/Game/StarterContent/Audio/Starter_Wind06.Starter_Wind06"),
		TEXT("/Game/StarterContent/Audio/Light01.Light01"),
	};

	if (!HasAnyFlags(RF_ClassDefaultObject))
	{
		return;
	}

	for (const TCHAR* Path : Paths)
	{
		ConstructorHelpers::FObjectFinder<UObject> Finder(Path);
		if (Finder.Succeeded())
		{
			Assets.Add(Finder.Object);
		}
	}
}
