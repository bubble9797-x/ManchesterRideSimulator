#pragma once
#include "CoreMinimal.h"
#include "Sim/RideCondition.h"

// Vertex ranges in an existing material section. Pivots are in that part's local frame.
struct FMRPanelRange
{
	MRSim::EPanel Panel;
	int32 First, Count;
	FVector Pivot;
	FRotator Bend;
	int Side;

	void Apply(const MRSim::FPartWear& Parts,float Fx,TArray<FVector>& V,TArray<FVector>& N) const
	{
		const double Amount=FMath::Clamp(Fx*Parts.Panel(Panel,Side),0.f,1.f);
		if(Amount<=0 || First<0 || First+Count>V.Num() || N.Num()!=V.Num()) return;
		if(Parts.Loose(Panel,Side))
		{
			for(int32 I=First;I<First+Count;++I) V[I]=Pivot; // no area, so nothing is drawn
			return;
		}
		const FQuat Q=(Bend*Amount).Quaternion();
		const FVector Scale=Panel==MRSim::EPanel::Tank?FVector(1-.10*Amount,1-.12*Amount,1-.22*Amount):
			Panel==MRSim::EPanel::Fairing?FVector(1-.17*Amount,1-.08*Amount,1):FVector::OneVector;
		for(int32 I=First;I<First+Count;++I)
		{
			V[I]=Pivot+Q.RotateVector((V[I]-Pivot)*Scale);
			N[I]=Q.RotateVector(N[I]/Scale).GetSafeNormal();
		}
	}
};

struct FMRPanelSection
{
	int32 Mesh, Section;
	TArray<FMRPanelRange> Ranges;
	TArray<FVector> Original, Normals;
};
