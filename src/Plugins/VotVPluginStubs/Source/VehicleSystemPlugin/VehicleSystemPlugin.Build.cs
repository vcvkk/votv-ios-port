// Stand-in for the third-party module VehicleSystemPlugin (see VotVPluginStubs.uplugin).
using UnrealBuildTool;

public class VehicleSystemPlugin : ModuleRules
{
	public VehicleSystemPlugin(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine" });
	}
}
