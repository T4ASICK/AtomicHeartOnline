using UnrealBuildTool;

public class AHGhostCoopLogicEditor : ModuleRules
{
    public AHGhostCoopLogicEditor(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine" });
        PrivateDependencyModuleNames.AddRange(new[]
        {
            "AHGhostCoopLogic",
            "AssetRegistry",
            "BlueprintGraph",
            "Kismet",
            "InputCore",
            "KismetCompiler",
            "UMG",
            "UMGEditor",
            "Slate",
            "SlateCore",
            "RenderCore",
            "MeshUtilities",
            "MeshBuilder",
            "Json",
            "SlateRHIRenderer",
            "UnrealEd"
        });
    }
}
