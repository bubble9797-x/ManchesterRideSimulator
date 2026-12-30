// Trams across the whole county: every line loads, runs to time, stays apart and keeps to its track's height.
#include "Misc/AutomationTest.h"
#include "World/MRGeoWorld.h"
#include "World/MRTramRoute.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMRTramLinesTest, "ManchesterRide.World.TramLines", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMRTramLinesTest::RunTest(const FString&)
{
	const TArray<FMRTramRoute> Lines = FMRTramRoute::Load();
	TestTrue(TEXT("at least twenty lines"), Lines.Num() >= 20);
	double Track = 0;
	int32 Bridges = 0, Tunnels = 0, Wrong = 0, Close = 0, Outer = 0;
	for (const FMRTramRoute& L : Lines)
	{
		Track += L.Schedule.Length;
		TestTrue(TEXT("the line is set by one of its stops"), L.Anchor > 0.f);
		for (const float Stop : L.Schedule.Stops) Outer += L.Sample(Stop).Size() > 800000.;
		for (float At = 0; At < L.Schedule.Length; At += 2500.f)
		{
			const FVector2D P = L.Sample(At);
			float Ground = 0, Rail = 0;
			if (!AMRGeoWorld::GetGroundHeight(P.X, P.Y, Ground)) { ++Wrong; continue; }
			if (!L.Height(At, Ground, Rail)) { ++Tunnels; continue; }
			Bridges += Rail > Ground + 200.f;
			Wrong += Rail < Ground || Rail > Ground + 3500.f;
		}
		// The busiest timetable: two trams on one line never closer than a tram and a half.
		const float Period = float(MRCity::FTramSchedule::Interval(3));
		for (float Clock = 0; Clock + Period < L.Schedule.TripTime(); Clock += 1.f)
			Close += L.Schedule.Position(Clock + Period) - L.Schedule.Position(Clock) < 4500.f;
	}
	AddInfo(FString::Printf(TEXT("%d lines, %.0f km, %d stops beyond 8 km, %d bridge and %d tunnel samples"), Lines.Num(), Track / 100000., Outer, Bridges, Tunnels));
	TestTrue(TEXT("most of the county's track has a service"), Track > 18000000.);
	TestTrue(TEXT("stops out in the towns"), Outer >= 40);
	TestTrue(TEXT("trams use bridges and tunnels"), Bridges > 0 && Tunnels > 0);
	TestEqual(TEXT("track points off the ground"), Wrong, 0);
	TestEqual(TEXT("trams too close together"), Close, 0);
	return true;
}
#endif
