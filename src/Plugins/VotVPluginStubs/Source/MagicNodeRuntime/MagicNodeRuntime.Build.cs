// Stand-in for the third-party module MagicNodeRuntime (see VotVPluginStubs.uplugin).
using UnrealBuildTool;

public class MagicNodeRuntime : ModuleRules
{
	public MagicNodeRuntime(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine" });
	}
}
