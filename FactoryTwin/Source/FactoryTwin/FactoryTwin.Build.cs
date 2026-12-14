// Copyright Epic Games, Inc. All Rights Reserved.

using UnrealBuildTool;

public class FactoryTwin : ModuleRules
{
	public FactoryTwin(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        RuntimeDependencies.Add("$(ProjectDir)/Content/Simulation/FactoryTwin_Replay.json", StagedFileType.UFS);
	
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "InputCore", "EnhancedInput", "UMG" });

		// 실습 06: Spring /state 받기 (HTTP) · 응답 읽기 (Json)
		// 실습 07: 중계 UDP 받기 (Sockets · Networking)
		PrivateDependencyModuleNames.AddRange(new string[] { "HTTP", "Json", "Sockets", "Networking" });

		// Uncomment if you are using Slate UI
		PrivateDependencyModuleNames.AddRange(new string[] { "Slate", "SlateCore" });
		
		// Uncomment if you are using online features
		// PrivateDependencyModuleNames.Add("OnlineSubsystem");

		// To include OnlineSubsystemSteam, add it to the plugins section in your uproject file with the Enabled attribute set to true
	}
}
