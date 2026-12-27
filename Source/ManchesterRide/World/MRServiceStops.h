#pragma once
#include "CoreMinimal.h"

namespace MRService
{
	// Fictional mobile workshops on OSM road nodes in world centimetres.
	struct FStop { const TCHAR* Street; FVector2D Location; };
	inline const FStop Stops[]={
		{TEXT("George Street"),{23447,12251}},
		{TEXT("Duke Street"),{-64301,37856}},
		{TEXT("Hope Street"),{68609,-9655}},
		{TEXT("Hulme Street"),{8833,79329}}
	};
	inline const FVector2D Clinics[]={{127000,186000},{48500,229000},{-55500,262000}};
	inline constexpr double Radius=3500;
	inline const FStop& Nearest(const FVector2D& Here)
	{
		const FStop* Best=&Stops[0];
		for(const auto& Stop:Stops)
			if(FVector2D::DistSquared(Here,Stop.Location)<FVector2D::DistSquared(Here,Best->Location))
				Best=&Stop;
		return *Best;
	}
	inline bool CanService(const FVector2D& Here,float Speed)
	{
		return FMath::Abs(Speed)<.5f && FVector2D::Distance(Here,Nearest(Here).Location)<=Radius;
	}
}
