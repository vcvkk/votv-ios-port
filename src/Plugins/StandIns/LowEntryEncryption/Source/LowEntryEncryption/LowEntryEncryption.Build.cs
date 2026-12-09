// Stand-in for the third-party module LowEntryEncryption (see ../../LowEntryEncryption.uplugin).
using UnrealBuildTool;

public class LowEntryEncryption : ModuleRules
{
	public LowEntryEncryption(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine" });
	}
}
