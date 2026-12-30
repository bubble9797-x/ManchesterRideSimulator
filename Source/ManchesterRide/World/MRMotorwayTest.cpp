// Sat-nav on the real road network: who is sent onto the motorway, and who never is.
#include "Misc/AutomationTest.h"
#include "World/MRRouter.h"
#include "World/MRGeoWorld.h"
#include "Sim/GeoProjection.h"
#include "Misc/Paths.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMRMotorwayRouteTest, "ManchesterRide.World.MotorwayRoutes", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMRMotorwayRouteTest::RunTest(const FString&)
{
	FMRRouteGraph G;
	if (!TestTrue(TEXT("the road network loads"), G.Load(FPaths::Combine(AMRGeoWorld::GeoDataDir(), TEXT("routes.bin"))))) return false;

	// Every straight piece of motorway, in the direction of travel.
	TSet<TPair<FVector2f, FVector2f>> Motorway;
	double Km = 0;
	for (const auto& E : G.Edges)
	{
		if (!E.Motorway()) continue;
		Km += E.Len / 100000.;
		for (int32 i = 1; i < E.Num; ++i) Motorway.Add({ G.Points[E.First + i - 1], G.Points[E.First + i] });
	}
	TestTrue(FString::Printf(TEXT("all the county's motorways are in it (%.0f km)"), Km), Km > 400);

	struct FTrip { const TCHAR* Name; double Lat0, Lon0, Lat1, Lon1; double Share; };
	const FTrip Trips[] = {
		{ TEXT("Worsley to Stockport"), 53.5010, -2.3800, 53.4083, -2.1610, .5 },
		{ TEXT("Rochdale to Wythenshawe"), 53.6136, -2.1610, 53.3800, -2.2640, .5 },
		{ TEXT("Bury to Stockport"), 53.5933, -2.2880, 53.4083, -2.1610, .5 },
	};
	for (const FTrip& T : Trips)
	{
		double X0, Y0, X1, Y1;
		MRGeo::LocalToUnreal(MRGeo::ToLocal({ T.Lat0, T.Lon0 }), X0, Y0);
		MRGeo::LocalToUnreal(MRGeo::ToLocal({ T.Lat1, T.Lon1 }), X1, Y1);
		for (const bool bMotorbike : { true, false })
		{
			TArray<FVector2f> Pts;
			float Len = 0;
			const double Start = FPlatformTime::Seconds();
			const bool bFound = G.FindRoute({ X0, Y0 }, { X1, Y1 }, Pts, Len, 30000.f, bMotorbike);
			const double Took = FPlatformTime::Seconds() - Start;
			double On = 0, Wrong = 0, Jump = 0;
			for (int32 i = 1; i < Pts.Num(); ++i)
			{
				const double L = FVector2f::Distance(Pts[i - 1], Pts[i]);
				if (Motorway.Contains({ Pts[i - 1], Pts[i] })) On += L;
				else if (Motorway.Contains({ Pts[i], Pts[i - 1] })) Wrong += L;
				Jump = FMath::Max(Jump, L);
			}
			const FString Who = FString::Printf(TEXT("%s by %s"), T.Name, bMotorbike ? TEXT("motorbike") : TEXT("bicycle"));
			AddInfo(FString::Printf(TEXT("%s: %.1f km, %.1f km of it motorway, %.0f ms"), *Who, Len / 1e5, On / 1e5, Took * 1000));
			TestTrue(Who + TEXT(" has a route"), bFound && Pts.Num() > 50);
			TestTrue(Who + TEXT(" never drives the wrong way along a motorway"), Wrong == 0);
			if (bMotorbike) TestTrue(Who + TEXT(" uses the motorway"), On > T.Share * Len);
			else TestTrue(Who + TEXT(" stays off the motorway"), On == 0);
			TestTrue(Who + TEXT(" is not a detour"), Len < 2.2 * FMath::Sqrt(FMath::Square(X1 - X0) + FMath::Square(Y1 - Y0)));
		}
	}
	return true;
}
#endif
