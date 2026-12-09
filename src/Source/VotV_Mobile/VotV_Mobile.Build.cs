using UnrealBuildTool;
using System.IO;

public class VotV_Mobile : ModuleRules
{
    public VotV_Mobile(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        CppStandard = CppStandardVersion.Cpp17;
        PublicDependencyModuleNames.AddRange(new string[] {
            "Core",
            "CoreUObject",
            "Engine",
            "InputCore",
            "Slate",
            "SlateCore",
            "UMG",
            "RenderCore",
            "RHI",
            "ApplicationCore"
        });
        // Runtime mobile settings and scene diagnostics share Engine/UMG; no new runtime module.
        PrivateDependencyModuleNames.Add("Json");
        PrivateDependencyModuleNames.Add("Landscape");
        PrivateDependencyModuleNames.Add("PhysicsCore");
        PrivateDependencyModuleNames.Add("PakFile");
        PrivateDependencyModuleNames.AddRange(new string[] { "AudioAnalyzer", "AudioSynesthesia", "AudioSynesthesiaCore" });
        if (Target.Platform == UnrealTargetPlatform.Android)
        {
            PrivateDependencyModuleNames.AddRange(new string[] { "VulkanRHI", "NavigationSystem" });
            AddEngineThirdPartyPrivateStaticDependencies(Target, "Vulkan");
            AdditionalPropertiesForReceipt.Add("AndroidPlugin", Path.Combine(ModuleDirectory, "MobileTouch_UPL.xml"));
        }
        else if (Target.Platform == UnrealTargetPlatform.IOS)
        {
            // iOS glue lives in VotV_Mobile/IOS/*.mm (UBT only compiles the IOS/ folder for iOS).
            // Vulkan hooks (MobileVulkanPsoDiag/SpirvFix) are Android-only and compile to stubs here:
            // UE 4.27 on iOS is Metal-only, there is no VulkanRHI/MoltenVK path.
            PrivateDependencyModuleNames.Add("NavigationSystem");
            PublicFrameworks.AddRange(new string[] { "Foundation", "UIKit", "UniformTypeIdentifiers" });
            // IOS/VotVIOSDocumentPicker.mm guards NSFileManager/NSData calls with @try/@catch.
            bEnableObjCExceptions = true;
        }
    }
}
