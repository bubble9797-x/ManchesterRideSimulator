#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"

/**
 * Save files that survive a crash, a full disk or a bad sector. Every save is written beside the old one and only then
 * takes its place, and carries a checksum. The last copy that loaded is kept as <Slot>-backup.sav. A file that will not
 * load is never overwritten: it is put aside as <Slot>-damaged-<time>.sav.
 */
namespace MRSaves
{
	enum class ELoad : uint8
	{
		Missing,  // there is no save yet
		Good,
		Restored, // the save was damaged: this is the backup
		Lost,     // the save was damaged and there was no backup
	};

	MANCHESTERRIDE_API USaveGame* Load(const TCHAR* Slot, ELoad& How);
	MANCHESTERRIDE_API bool Save(USaveGame* Object, const TCHAR* Slot);
	MANCHESTERRIDE_API FString Path(const FString& Slot);

	template <class T> T* Load(const TCHAR* Slot, ELoad* How = nullptr)
	{
		ELoad Went;
		T* Object = Cast<T>(Load(Slot, Went));
		if (How) *How = Went;
		return Object;
	}
}
