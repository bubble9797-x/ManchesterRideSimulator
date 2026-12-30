#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "MRDriveBySave.generated.h"

/** Drive By progress. A separate slot, so nothing here can touch the riding profile. */
UCLASS()
class MANCHESTERRIDE_API UMRDriveBySave : public USaveGame
{
	GENERATED_BODY()

public:
	static constexpr const TCHAR* SlotName = TEXT("DriveBy");
	UPROPERTY() int32 Career=0;       // points from unassisted runs; unlocks tools
	UPROPERTY() int32 BestScore=0;
	UPROPERTY() int32 BestWave=0;
	UPROPERTY() int32 DronesCleared=0;
	UPROPERTY() int32 Tool=0;
	UPROPERTY() TArray<int32> GunParts;  // one code for each gun (MRDrive::Fit)
	UPROPERTY() bool bSlowFocus=true;
	UPROPERTY() float Effects=1;      // sparks and flashes, 0..1
};