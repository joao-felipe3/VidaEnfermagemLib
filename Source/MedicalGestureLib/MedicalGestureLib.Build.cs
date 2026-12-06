// Fill out your copyright notice in the Description page of Project Settings.

using UnrealBuildTool;

public class MedicalGestureLib : ModuleRules
{
	public MedicalGestureLib(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
	
		PublicDependencyModuleNames.AddRange(new string[] {
			"Core",
			"CoreUObject",
			"Engine",
			"AnimationCore",
			"InputCore",
			"HTTP",
			"Json",
			"JsonUtilities",
			"Voice"
		});

		PrivateDependencyModuleNames.AddRange(new string[] { "UMG" });

		// Uncomment if you are using Slate UI
		// PrivateDependencyModuleNames.AddRange(new string[] { "Slate", "SlateCore" });
		
		// Uncomment if you are using online features
		// PrivateDependencyModuleNames.Add("OnlineSubsystem");

		// To include OnlineSubsystemSteam, add it to the plugins section in your uproject file with the Enabled attribute set to true
	}
}
