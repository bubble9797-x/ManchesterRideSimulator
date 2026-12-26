#pragma once
#include "CoreMinimal.h"
#include "Sim/TramSchedule.h"

struct FMRTramRoute
{
	TArray<FVector2D> Points;
	TArray<float> Chainage;
	MRCity::FTramSchedule Schedule{};
	static TArray<FMRTramRoute> Load();
	FVector2D Sample(float At) const;
};
