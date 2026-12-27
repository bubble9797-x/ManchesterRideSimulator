#pragma once
#include "CoreMinimal.h"

/** Soft camera-facing puffs in one dynamic mesh section. Alpha fades to the rim. Used by bike smoke and street steam. */
struct FMRMistBatch
{
	static constexpr int32 PuffVertices=9;
	TArray<FVector> Positions;
	TArray<FLinearColor> Colors;
	TArray<int32> Indices;
	void Puff(FVector Center,FVector Across,FVector Up,FLinearColor Color,bool Create)
	{
		const int32 Base=Positions.Add(Center);
		Colors.Add(Color);
		Color.A=0;
		for(int32 I=0;I<8;++I)
		{
			const double Angle=I*UE_DOUBLE_PI/4;
			Positions.Add(Center+Across*FMath::Cos(Angle)+Up*FMath::Sin(Angle));
			Colors.Add(Color);
			if(Create) Indices.Append({Base,Base+1+I,Base+1+(I+1)%8});
		}
	}
};
