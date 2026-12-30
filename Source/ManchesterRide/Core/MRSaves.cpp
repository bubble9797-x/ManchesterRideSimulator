#include "Core/MRSaves.h"

#include "ManchesterRide.h"
#include "HAL/FileManager.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/AutomationTest.h"
#include "Misc/Crc.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

#include "Windows/AllowWindowsPlatformTypes.h"
#include "Windows/WindowsHWrapper.h"
#include "Windows/HideWindowsPlatformTypes.h"

namespace
{
	// After the engine's own bytes, which older builds read without looking further: "MRSV", then a checksum of everything before it.
	constexpr uint8 Mark[4] = { 'M', 'R', 'S', 'V' };
	constexpr int32 TailSize = 8;

	bool HasTail(const TArray<uint8>& B) { return B.Num() > TailSize && !FMemory::Memcmp(&B[B.Num() - TailSize], Mark, 4); }

	/** Whole and unchanged. Saves from before build 19 have no checksum: those must at least end the way the engine ends them. */
	bool IsSound(const TArray<uint8>& B)
	{
		if (HasTail(B))
		{
			uint32 Sum;
			FMemory::Memcpy(&Sum, &B[B.Num() - 4], 4);
			return Sum == FCrc::MemCrc32(B.GetData(), B.Num() - TailSize);
		}
		constexpr uint8 End[] = { 5, 0, 0, 0, 'N', 'o', 'n', 'e', 0, 0, 0, 0, 0 };
		return B.Num() > int32(sizeof(End)) && !FMemory::Memcmp(&B[B.Num() - int32(sizeof(End))], End, sizeof(End));
	}

	USaveGame* Read(TArray<uint8> B)
	{
		if (B.IsEmpty()) return nullptr;
		if (HasTail(B)) B.SetNum(B.Num() - TailSize);
		return UGameplayStatics::LoadGameFromMemory(B);
	}

	/** Takes the old file's place in one step: there is always either the old one or the new one. */
	bool Swap(const FString& From, const FString& To)
	{
		return ::MoveFileExW(*FPaths::ConvertRelativePathToFull(From), *FPaths::ConvertRelativePathToFull(To), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
	}

	bool Write(const TArray<uint8>& B, const FString& To)
	{
		const FString Temp = To + TEXT(".tmp");
		return FFileHelper::SaveArrayToFile(B, *Temp) && IFileManager::Get().FileSize(*Temp) == B.Num() && Swap(Temp, To);
	}
}

FString MRSaves::Path(const FString& Slot) { return FPaths::ProjectSavedDir() / TEXT("SaveGames") / Slot + TEXT(".sav"); }

bool MRSaves::Save(USaveGame* Object, const TCHAR* Slot)
{
	TArray<uint8> B;
	if (!Object || !UGameplayStatics::SaveGameToMemory(Object, B)) return false;
	const uint32 Sum = FCrc::MemCrc32(B.GetData(), B.Num());
	B.Append(Mark, 4);
	B.Append(reinterpret_cast<const uint8*>(&Sum), 4);
	const bool bDone = Write(B, Path(Slot));
	if (!bDone) UE_LOG(LogManchesterRide, Warning, TEXT("Could not save %s. The last save is still there."), Slot);
	return bDone;
}

USaveGame* MRSaves::Load(const TCHAR* Slot, ELoad& How)
{
	const FString Main = Path(Slot), Backup = Path(FString(Slot) + TEXT("-backup"));
	How = ELoad::Missing;
	if (!IFileManager::Get().FileExists(*Main)) return nullptr;
	TArray<uint8> B, Old;
	const bool bRead = FFileHelper::LoadFileToArray(B, *Main, FILEREAD_Silent);
	if (bRead && IsSound(B))
	{
		if (USaveGame* Object = Read(B))
		{
			How = ELoad::Good;
			Write(B, Backup);
			return Object;
		}
	}
	const FString Aside = Path(FString::Printf(TEXT("%s-damaged-%s"), Slot, *FDateTime::Now().ToString(TEXT("%Y%m%d-%H%M%S"))));
	UE_LOG(LogManchesterRide, Warning, TEXT("%s.sav is damaged. It is kept as %s"), Slot, *FPaths::GetCleanFilename(Aside));
	if (!Swap(Main, Aside)) IFileManager::Get().Copy(*Aside, *Main);
	if (FFileHelper::LoadFileToArray(Old, *Backup, FILEREAD_Silent) && IsSound(Old))
	{
		if (USaveGame* Object = Read(Old))
		{
			How = ELoad::Restored;
			Write(Old, Main);
			return Object;
		}
	}
	How = ELoad::Lost;
	// Without a backup, what can still be read of an older save is better than none of it.
	return HasTail(B) || B.Num() < 4 || FMemory::Memcmp(B.GetData(), "GVAS", 4) ? nullptr : Read(B);
}

#if WITH_DEV_AUTOMATION_TESTS
#include "Core/MRSaveGame.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMRSavesTest, "ManchesterRide.Core.Saves", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FMRSavesTest::RunTest(const FString&)
{
	const TCHAR* const Slot = TEXT("MRSavesTest");
	const FString Dir = FPaths::ProjectSavedDir() / TEXT("SaveGames");
	auto Files = [&](const TCHAR* Like) { TArray<FString> F; IFileManager::Get().FindFiles(F, *(Dir / Like), true, false); return F; };
	auto Clear = [&]() { for (const FString& F : Files(TEXT("MRSavesTest*"))) IFileManager::Get().Delete(*(Dir / F), false, true, true); };
	auto Make = [](const TCHAR* Name) { UMRSaveGame* P = NewObject<UMRSaveGame>(); P->PlayerName = Name; P->Discovered.Add(TEXT("Somewhere")); return P; };
	auto Name = [](const UMRSaveGame* P) { return P ? P->PlayerName : FString(TEXT("nothing")); };
	auto Spoil = [&](TFunctionRef<void(TArray<uint8>&)> How) { TArray<uint8> B; FFileHelper::LoadFileToArray(B, *MRSaves::Path(Slot)); How(B); FFileHelper::SaveArrayToFile(B, *MRSaves::Path(Slot)); };
	MRSaves::ELoad How;
	Clear();
	TestNull(TEXT("nothing saved yet"), MRSaves::Load<UMRSaveGame>(Slot, &How));
	TestTrue(TEXT("and that is not damage"), How == MRSaves::ELoad::Missing && Files(TEXT("MRSavesTest*")).IsEmpty());

	TestTrue(TEXT("saves"), MRSaves::Save(Make(TEXT("First")), Slot));
	TestEqual(TEXT("loads"), Name(MRSaves::Load<UMRSaveGame>(Slot, &How)), FString(TEXT("First")));
	TestTrue(TEXT("as good"), How == MRSaves::ELoad::Good);
	TestEqual(TEXT("older builds still read it"), Name(Cast<UMRSaveGame>(UGameplayStatics::LoadGameFromSlot(Slot, 0))), FString(TEXT("First")));

	// One changed letter, half a file, an empty file and rubbish: the backup comes back each time and the damaged file is kept.
	int32 Kept = 0;
	const TFunction<void(TArray<uint8>&)> Harm[] = {
		[](TArray<uint8>& B) { B[B.Num() / 2] ^= 0x20; },
		[](TArray<uint8>& B) { B.SetNum(B.Num() / 2); },
		[](TArray<uint8>& B) { B.Reset(); },
		[](TArray<uint8>& B) { for (uint8& V : B) V = uint8(V * 7 + 3); } };
	for (const auto& H : Harm)
	{
		MRSaves::Save(Make(TEXT("Second")), Slot);
		Spoil(H);
		for (const FString& F : Files(TEXT("MRSavesTest-damaged*"))) IFileManager::Get().Delete(*(Dir / F), false, true, true); // they are named by the second
		TestEqual(FString::Printf(TEXT("damage %d gives the backup"), Kept), Name(MRSaves::Load<UMRSaveGame>(Slot, &How)), FString(TEXT("First")));
		TestTrue(TEXT("and says so"), How == MRSaves::ELoad::Restored);
		TestEqual(TEXT("and keeps the damaged file"), Files(TEXT("MRSavesTest-damaged*")).Num(), 1);
		TestEqual(TEXT("next time it loads as usual"), Name(MRSaves::Load<UMRSaveGame>(Slot, &How)), FString(TEXT("First")));
		TestTrue(TEXT("with no fuss"), How == MRSaves::ELoad::Good);
		++Kept;
	}

	// No backup either.
	Spoil(Harm[0]);
	IFileManager::Get().Delete(*MRSaves::Path(TEXT("MRSavesTest-backup")));
	TestNull(TEXT("nothing left to load"), MRSaves::Load<UMRSaveGame>(Slot, &How));
	TestTrue(TEXT("and it says it was lost"), How == MRSaves::ELoad::Lost && Files(TEXT("MRSavesTest-damaged*")).Num() > 0 && !IFileManager::Get().FileExists(*MRSaves::Path(Slot)));

	// A save from an older build has no checksum.
	UGameplayStatics::SaveGameToSlot(Make(TEXT("Old")), Slot, 0);
	TestEqual(TEXT("a save from an older build loads"), Name(MRSaves::Load<UMRSaveGame>(Slot, &How)), FString(TEXT("Old")));
	TestTrue(TEXT("as good too"), How == MRSaves::ELoad::Good);
	Spoil([](TArray<uint8>& B) { B.SetNum(B.Num() - 40); });
	TestEqual(TEXT("one cut short does not"), Name(MRSaves::Load<UMRSaveGame>(Slot, &How)), FString(TEXT("Old")));
	TestTrue(TEXT("it is the backup"), How == MRSaves::ELoad::Restored);
	Clear();
	return true;
}
#endif
