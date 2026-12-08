using UnrealBuildTool;

// PLACEHOLDER for the native game module /Script/VotV (blocker #0). See PluginPlaceholders/VotV/README.md.
public class VotV : ModuleRules
{
    public VotV(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        CppStandard = CppStandardVersion.Cpp17;
        PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine" });
        PublicDefinitions.Add("VOTV_NATIVE_PLACEHOLDER=1");
    }
}
