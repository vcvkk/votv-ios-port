// Stand-in for the third-party module VictoryBPLibrary (see ../../VictoryBPLibrary.uplugin).
using UnrealBuildTool;

public class VictoryBPLibrary : ModuleRules
{
	public VictoryBPLibrary(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "InputCore", "SlateCore", "Slate", "UMG", "ImageWrapper", "RenderCore", "RHI", "ApplicationCore" });
	}
}
