using UnrealBuildTool;

public class RobotDuel : ModuleRules
{
	public RobotDuel(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		// each .cpp keeps small file-local helpers with common names, so compile them separately
		bUseUnity = false;
		PrivateDependencyModuleNames.Add("RenderCore"); // translucent Canvas health sectors
		PrivateDependencyModuleNames.Add("RHI"); // Mars map benchmark: GPU timing and draw counters
		PrivateDependencyModuleNames.Add("Niagara"); // authored fire systems, independent of damage simulation
		PrivateDependencyModuleNames.AddRange(new string[] { "MeshDescription", "StaticMeshDescription" }); // shared eight-face impact shard; also the sculpted cores (RobotCoreArt.cpp)

		PublicDependencyModuleNames.AddRange(new string[] {
			"Core", "CoreUObject", "Engine", "InputCore", "EnhancedInput",
			"PhysicsCore", "AIModule", "Json", "JsonUtilities", "UMG", "Slate", "SlateCore",
			"GeometryCore", "GeometryFramework",
			// the village terrain and its draped roads (RobotVillageGround.cpp)
			"ProceduralMeshComponent",
			// online play: replication, Steam sessions / invites and direct IP (RobotNet*.cpp, RobotOnline*.cpp)
			"NetCore", "OnlineSubsystem", "OnlineSubsystemUtils", "Sockets"
		});
		PrivateDependencyModuleNames.Add("CoreOnline"); // account ids as text, for the host's removed-players list (RobotOnlineLobby.cpp)
		PrivateDependencyModuleNames.Add("ApplicationCore"); // clipboard paste into the Join box
		// paid cosmetics: ask Steam itself whether the add-on is owned (RobotCosmetics.cpp)
		bool bSteamApi = Target.Platform == UnrealTargetPlatform.Win64;
		if (bSteamApi) AddEngineThirdPartyPrivateStaticDependencies(Target, "Steamworks");
		PrivateDefinitions.Add("RD_STEAM_API=" + (bSteamApi ? "1" : "0"));
		PrivateDependencyModuleNames.Add("AssetRegistry"); // Coral Cove finds its imported model parts (RobotTropicalArt.cpp)

		// the editor builds the generated arena / effect materials and textures (see RobotArt.cpp)
		if (Target.bBuildEditor)
		{
			PrivateDependencyModuleNames.AddRange(new string[] { "UnrealEd", "MaterialEditor", "AssetRegistry", "NiagaraEditor" });
		}
	}
}
