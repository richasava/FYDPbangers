using UnrealBuildTool;

public class ALIVEGame : ModuleRules
{
	public ALIVEGame(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[] {
			"Core",
			"CoreUObject",
			"Engine",
			"InputCore",
			"UMG",
			"Slate",
			"SlateCore",
			"Networking",
			"Sockets",
			"MQTTCore",
		});

		PrivateDependencyModuleNames.AddRange(new string[] { });
	}
}