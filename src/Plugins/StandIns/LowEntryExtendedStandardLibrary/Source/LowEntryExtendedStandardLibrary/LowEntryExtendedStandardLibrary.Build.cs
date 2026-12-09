// Stand-in for the third-party module LowEntryExtendedStandardLibrary (see ../../LowEntryExtendedStandardLibrary.uplugin).
using UnrealBuildTool;

public class LowEntryExtendedStandardLibrary : ModuleRules
{
	public LowEntryExtendedStandardLibrary(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "InputCore", "SlateCore", "Slate", "UMG", "ImageWrapper", "RenderCore", "RHI", "ApplicationCore", "EngineSettings" });
	}
}
