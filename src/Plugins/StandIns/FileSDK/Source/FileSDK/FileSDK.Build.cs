// Stand-in for the third-party module FileSDK (see ../../FileSDK.uplugin).
using UnrealBuildTool;

public class FileSDK : ModuleRules
{
	public FileSDK(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine" });
	}
}
