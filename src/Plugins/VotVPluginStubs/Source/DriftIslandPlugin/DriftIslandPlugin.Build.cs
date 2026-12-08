// Stand-in for the third-party module DriftIslandPlugin (see VotVPluginStubs.uplugin).
using UnrealBuildTool;

public class DriftIslandPlugin : ModuleRules
{
	public DriftIslandPlugin(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine" });
	}
}
