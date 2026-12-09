// Stand-in for the third-party module RHIManager (see ../../RHIManager.uplugin).
using UnrealBuildTool;

public class RHIManager : ModuleRules
{
	public RHIManager(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine" });
	}
}
