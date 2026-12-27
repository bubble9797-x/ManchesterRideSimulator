#pragma once
#include "CoreMinimal.h"
#include "Sim/RideCondition.h"

// How far a wrecked handlebar folds back and up on one side (-1 left, 1 right).
inline FRotator MRBarBend(int Side) { return FRotator(0,Side*10,Side*-7); }

// Vertex ranges in an existing material section. Pivots are in that part's local frame.
struct FMRPanelRange
{
	MRSim::EPanel Panel;
	int32 First, Count;
	FVector Pivot;
	FRotator Bend;
	int Side;
	// Levers and mirrors ride on the handlebar: they follow its bend about this point.
	FVector BarPivot=FVector::ZeroVector;
	bool OnBar=false;

	void Apply(const MRSim::FPartWear& Parts,float Fx,TArray<FVector>& V,TArray<FVector>& N) const
	{
		const double Amount=FMath::Clamp(Fx*Parts.Panel(Panel,Side),0.f,1.f);
		if(Amount<=0 || First<0 || First+Count>V.Num() || N.Num()!=V.Num()) return;
		if(Parts.Loose(Panel,Side))
		{
			for(int32 I=First;I<First+Count;++I) V[I]=Pivot; // no area, so nothing is drawn
			return;
		}
		if(Panel==MRSim::EPanel::Wheel)
		{
			// A flat spot at one point of the rim, and a buckle round it. Pivot.X is the wheel radius; the axle is Y.
			const double Radius=FMath::Max(Pivot.X,1.);
			for(int32 I=First;I<First+Count;++I)
			{
				const double R=FMath::Sqrt(V[I].X*V[I].X+V[I].Z*V[I].Z);
				if(R<1) continue;
				const double Cos=V[I].X/R, Rim=FMath::Square(FMath::Min(R/Radius,1.)), Dent=FMath::SmoothStep(.78,1.,Cos)*Rim;
				const double Keep=1-.09*Amount*Dent;
				V[I].X*=Keep; V[I].Z*=Keep;
				V[I].Y+=2.6*Amount*Rim*(2*Cos*Cos-1);
			}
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
		if(!OnBar) return;
		const FQuat Bar=(MRBarBend(Side)*FMath::Clamp(Fx*Parts.Panel(MRSim::EPanel::Bars,Side),0.f,1.f)).Quaternion();
		for(int32 I=First;I<First+Count;++I)
		{
			V[I]=BarPivot+Bar.RotateVector(V[I]-BarPivot);
			N[I]=Bar.RotateVector(N[I]);
		}
	}
};

struct FMRPanelSection
{
	int32 Mesh, Section;
	TArray<FMRPanelRange> Ranges;
	TArray<FVector> Original, Normals;
};
