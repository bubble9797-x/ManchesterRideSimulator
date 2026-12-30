#pragma once
#include "CoreMinimal.h"
#include "Sim/TramSchedule.h"

struct FMRTramRoute
{
	TArray<FVector2D> Points;
	TArray<float> Chainage;
	TArray<float> Deck;       // bridge deck height at each point, or OnGround, or Underground
	static constexpr float OnGround=-1e9f, Underground=-2e9f;
	float Anchor=0;           // seconds from the start to the stop the timetable is set by
	MRCity::FTramLine Schedule;
	static TArray<FMRTramRoute> Load();
	FVector2D Sample(float At) const;
	/** Track height there: on the ground, or on a bridge. False inside a tunnel. */
	bool Height(float At,float Ground,float& Out) const;
};
