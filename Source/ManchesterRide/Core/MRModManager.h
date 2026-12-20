#pragma once

#include "CoreMinimal.h"

/** Client-only mod and custom-map loader.
 *
 * Mods are mounted from <install>/Mods and Saved/Mods.  They are deliberately
 * disabled for dedicated servers and normal online clients; self-hosted/local
 * sessions must opt in with -AllowClientMods.  This keeps the public server's
 * cooked content authoritative while still allowing private experimentation.
 */
class FMRModManager
{
public:
	static void LoadClientMods();
	static bool AreModsAllowed();
	static int32 GetLoadedCount();
	static FString GetStatus();
	static bool OpenCustomMap(const FString& MapName);

private:
	static bool MountPak(const FString& Path);
};
