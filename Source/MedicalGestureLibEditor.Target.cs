// Fill out your copyright notice in the Description page of Project Settings.

using UnrealBuildTool;
using System.Collections.Generic;

public class MedicalGestureLibEditorTarget : TargetRules
{
	public MedicalGestureLibEditorTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Editor;
		DefaultBuildSettings = BuildSettingsVersion.V5;

		ExtraModuleNames.AddRange( new string[] { "MedicalGestureLib" } );

		// Compatibilidade da UE 5.4 com MSVC 14.4x+ (Visual Studio 2026):
		// Experimental/ConcurrentLinearAllocator.h usa __has_feature, que o MSVC nao
		// define, e falha com C4668/C4067 quando <sanitizer/asan_interface.h> existe.
		// Definimos PLATFORM_HAS_ASAN_INCLUDE=0 no ambiente global para que chegue ao
		// PCH compartilhado e o bloco de ASan seja pulado. Sem ASan, IS_ASAN_ENABLED ja
		// e 0 e as macros de poison sao no-op: nao altera o ABI dos modulos da engine.
		// bOverrideBuildEnvironment permite isso com a engine instalada pelo Launcher.
		// Afeta so o editor no Windows; o alvo Android (clang) nao muda.
		if (Target.Platform == UnrealTargetPlatform.Win64)
		{
			bOverrideBuildEnvironment = true;
			GlobalDefinitions.Add("PLATFORM_HAS_ASAN_INCLUDE=0");
		}
	}
}
