using UnrealBuildTool;

// Reconstructed native game module /Script/VotV (blocker #0). See src/Plugins/VotV/README.md.
public class VotV : ModuleRules
{
    public VotV(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        CppStandard = CppStandardVersion.Cpp17;

        PublicDependencyModuleNames.AddRange(new string[]
        {
            "Core", "CoreUObject", "Engine", "PhysicsCore",
            "CableComponent",     // UpdateChristmasLights takes UCableComponent*
            "MagicNodeRuntime",   // mn_*__CPP derive from UMagicNode (stand-in module in Plugins/VotVPluginStubs)
        });
        PrivateDependencyModuleNames.AddRange(new string[] { "Slate", "SlateCore" });

        // 1 while any native still has a TODO stub; see docs/ios/NATIVES-VotV.md.
        PublicDefinitions.Add("VOTV_NATIVES_RECONSTRUCTED=1");
    }
}
