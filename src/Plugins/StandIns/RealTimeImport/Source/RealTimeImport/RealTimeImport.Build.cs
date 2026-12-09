// Stand-in for the third-party module RealTimeImport (see ../../RealTimeImport.uplugin).
using UnrealBuildTool;

public class RealTimeImport : ModuleRules
{
	public RealTimeImport(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "ImageWrapper", "RenderCore", "RHI" });
	}
}
