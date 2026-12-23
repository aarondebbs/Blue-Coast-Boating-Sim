using UnrealBuildTool;

public class BlueCoast : ModuleRules
{
	public BlueCoast(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core", "CoreUObject", "Engine", "InputCore", "EnhancedInput", "Water", "NetCore",
			"Slate", "SlateCore", "RenderCore", "MoviePlayer", "Json", "JsonUtilities", "AudioExtensions",
			"ImageWrapper", "MeshDescription", "StaticMeshDescription", "Landscape", "ProceduralMeshComponent"
		});

		// The island (height tiles, harbours and beaches, towns) is read as plain files from <Project>/Data/World at
		// runtime: stage them with every packaged build (they are not assets, so the cooker would leave them out)
		RuntimeDependencies.Add("$(ProjectDir)/Data/World/...", StagedFileType.NonUFS);

		// Steering-wheel force feedback through DirectInput (part of the Windows SDK, no extra install)
		if (Target.Platform == UnrealTargetPlatform.Win64)
		{
			PublicSystemLibraries.AddRange(new string[] { "dinput8.lib", "dxguid.lib" });
		}
	}
}
