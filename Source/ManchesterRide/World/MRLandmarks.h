#pragma once
#include "CoreMinimal.h"
#include "GeoProjection.h"

// Places the rider can discover by riding near them. Discovered places join the trainer's
// fast travel list and stay in the profile. Coordinates are WGS84. Add a row to extend.
// The offline check verifies that every row has a road close enough to arrive on.
namespace MRLandmarks
{
	struct FPlace { const TCHAR* Name; double Lat, Lon; };
	inline const FPlace Places[]={
		{TEXT("Deansgate Square"),53.4727,-2.2514},
		{TEXT("Bridgewater Hall"),53.4753,-2.2458},
		{TEXT("Manchester Central"),53.4762,-2.2475},
		{TEXT("Piccadilly Station"),53.4776,-2.2316},
		{TEXT("Victoria Station"),53.4872,-2.2424},
		{TEXT("Central Library"),53.4781,-2.2447},
		{TEXT("Whitworth Hall"),53.4657,-2.2337},
		{TEXT("Cutting Room Square"),53.4843,-2.2263},
		{TEXT("Old Trafford"),53.4631,-2.2886},
		{TEXT("Etihad Stadium"),53.4831,-2.2023},
		{TEXT("Salford Quays"),53.4711,-2.2960}
	};
	inline constexpr double Range=22000; // cm
	inline FVector2D Location(const FPlace& Place)
	{
		double X=0,Y=0;
		MRGeo::LocalToUnreal(MRGeo::ToLocal({Place.Lat,Place.Lon}),X,Y);
		return {X,Y};
	}
}
