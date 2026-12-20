#include "Core/MRModManager.h"

#include "ManchesterRide.h"
#include "Misc/CoreDelegates.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "IPlatformFilePak.h"
#include "Engine/Engine.h"
#include "Kismet/GameplayStatics.h"

namespace
{
	int32 GLoadedMods = 0;
	FString GStatus(TEXT("No client mods loaded"));
}

bool FMRModManager::AreModsAllowed()
{
	// The explicit switch prevents a client from silently changing an online
	// session.  A private host can pass -AllowClientMods to opt into the same
	// content on every machine that has installed the mod.
	return !IsRunningDedicatedServer() &&
		(FParse::Param(FCommandLine::Get(), TEXT("AllowClientMods")) ||
		 FParse::Param(FCommandLine::Get(), TEXT("Standalone")));
}

bool FMRModManager::MountPak(const FString& Path)
{
	if (!FPaths::FileExists(Path)) return false;
	IPlatformFile& PlatformFile = FPlatformFileManager::Get().GetPlatformFile();
	FPakPlatformFile* PakFile = static_cast<FPakPlatformFile*>(&PlatformFile);
	const bool bMounted = PakFile && PakFile->Mount(*Path, 0, nullptr);
	if (bMounted)
	{
		++GLoadedMods;
		UE_LOG(LogManchesterRide, Log, TEXT("Mounted client mod: %s"), *Path);
	}
	else
	{
		UE_LOG(LogManchesterRide, Warning, TEXT("Could not mount client mod: %s"), *Path);
	}
	return bMounted;
}

void FMRModManager::LoadClientMods()
{
	GLoadedMods = 0;
	if (!AreModsAllowed())
	{
		GStatus = TEXT("Client mods disabled for this session");
		return;
	}

	TArray<FString> Roots;
	Roots.Add(FPaths::Combine(FPaths::ProjectDir(), TEXT("Mods")));
	Roots.Add(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Mods")));
	for (const FString& Root : Roots)
	{
		TArray<FString> Paks;
		IFileManager::Get().FindFilesRecursive(Paks, *Root, TEXT("*.pak"), true, false);
		Paks.Sort();
		for (const FString& Pak : Paks) MountPak(Pak);
	}
	GStatus = GLoadedMods ? FString::Printf(TEXT("%d client mod%s loaded"), GLoadedMods, GLoadedMods == 1 ? TEXT("") : TEXT("s")) : TEXT("No client mods found");
}

int32 FMRModManager::GetLoadedCount() { return GLoadedMods; }
FString FMRModManager::GetStatus() { return GStatus; }

bool FMRModManager::OpenCustomMap(const FString& MapName)
{
	if (!AreModsAllowed() || MapName.IsEmpty()) return false;
	FString Safe = MapName;
	Safe.ReplaceInline(TEXT("\\"), TEXT("/"));
	Safe.RemoveFromStart(TEXT("/Game/"));
	if (Safe.Contains(TEXT("..")) || !Safe.StartsWith(TEXT("Mods/"))) return false;
	UGameplayStatics::OpenLevel(GEngine->GetWorldContexts()[0].World(), FName(*FString(TEXT("/Game/" ) + Safe)));
	return true;
}
