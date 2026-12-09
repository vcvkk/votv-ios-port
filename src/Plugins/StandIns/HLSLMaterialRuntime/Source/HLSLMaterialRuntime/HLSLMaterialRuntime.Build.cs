// Stand-in for the third-party module HLSLMaterialRuntime (see ../../HLSLMaterialRuntime.uplugin).
using UnrealBuildTool;

public class HLSLMaterialRuntime : ModuleRules
{
	public HLSLMaterialRuntime(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine" });
	}
}
