using UnrealBuildTool;

public class ManchesterRide : ModuleRules
{
	public ManchesterRide(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDefinitions.Add("SINGLE_PLAYER_OFFLINE=" + (Target.Type == TargetType.Server ? "0" : "1"));
		CppStandard = CppStandardVersion.Cpp20;

		PublicIncludePaths.AddRange(new string[] { ModuleDirectory, System.IO.Path.Combine(ModuleDirectory, "Sim") });

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine", "RHI", "RenderCore",
			"HTTP",
			"InputCore",
			"EnhancedInput",
			"PhysicsCore",
			"NetCore",
			"Sockets",
			"Networking",
			"AudioMixer",
			"SignalProcessing",
			"ApplicationCore",
			"ProceduralMeshComponent",
			"PakFile",
			"Json",
			"Slate",
			"SlateCore",
			"Voice",
		});

		// Dedicated server link (Net/MRServerLink.cpp): Winsock, Windows CNG crypto, DPAPI for the saved login.
		if (Target.Platform == UnrealTargetPlatform.Win64)
		{
			// Optional companion is built with Tools/browser/build.ps1. No SDK download in UBT.
			if (Target.Type != TargetType.Server)
			{
				string Browser = System.IO.Path.Combine(ModuleDirectory, "..", "..", "Binaries", "Win64", "MRWeb");
				string[] Files = { "RideBrowser.exe", "Microsoft.Web.WebView2.Core.dll", "Microsoft.Web.WebView2.WinForms.dll",
					"WebView2Loader.dll", "LICENSE.txt", "NOTICE.txt" };
				if (System.Array.TrueForAll(Files, Name => System.IO.File.Exists(System.IO.Path.Combine(Browser, Name))))
					foreach (string Name in Files)
						RuntimeDependencies.Add("$(ProjectDir)/Binaries/Win64/MRWeb/" + Name, StagedFileType.NonUFS);
			}
			PublicSystemLibraries.AddRange(new string[] { "Ws2_32.lib", "Bcrypt.lib", "Crypt32.lib", "Bthprops.lib" });
		}

		// Optional photoreal layer: only when Cesium for Unreal is installed in Plugins/CesiumForUnreal.
		// Cesium ships prebuilt for the Editor only and does not compile into a packaged (Shipping) game,
		// so it is compiled in for Editor targets alone; the Game target disables the plugin (see ManchesterRide.Target.cs).
		bool bCesium = Target.Type == TargetType.Editor
			&& System.IO.Directory.Exists(System.IO.Path.Combine(ModuleDirectory, "..", "..", "Plugins", "CesiumForUnreal"));
		if (bCesium) PrivateDependencyModuleNames.Add("CesiumRuntime");
		PublicDefinitions.Add("WITH_MR_CESIUM=" + (bCesium ? "1" : "0"));
	}
}
