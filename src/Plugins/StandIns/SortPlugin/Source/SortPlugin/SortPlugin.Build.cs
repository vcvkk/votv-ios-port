// Stand-in for the third-party module SortPlugin (see ../../SortPlugin.uplugin).
using UnrealBuildTool;

public class SortPlugin : ModuleRules
{
	public SortPlugin(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine" });
	}
}
