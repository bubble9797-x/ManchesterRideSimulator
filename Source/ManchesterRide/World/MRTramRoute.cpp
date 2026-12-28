#include "World/MRTramRoute.h"
#include "World/MRGeoWorld.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Algo/BinarySearch.h"
#include "Misc/FileHelper.h"

// Written by Tools/geo_pipeline/make_tram_lines.mjs.
TArray<FMRTramRoute> FMRTramRoute::Load()
{
	TArray<FMRTramRoute> Out;
	FString Text;
	const auto File=FPaths::Combine(AMRGeoWorld::GeoDataDir(),TEXT("tram_lines.json"));
	if (!FFileHelper::LoadFileToString(Text,*File)) return Out;
	TSharedPtr<FJsonObject> Data;
	const TArray<TSharedPtr<FJsonValue>>* Routes=nullptr;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text),Data) || !Data ||
		!Data->TryGetArrayField(TEXT("routes"),Routes) || Routes->Num()>64) return Out;
	for (const auto& Value:*Routes)
	{
		const TSharedPtr<FJsonObject>* Obj=nullptr;
		const TArray<TSharedPtr<FJsonValue>> *Coords=nullptr, *Halts=nullptr;
		double First=0;
		if (!Value->TryGetObject(Obj) || !Obj->IsValid() || !(*Obj)->TryGetNumberField(TEXT("anchor"),First) ||
			!(*Obj)->TryGetArrayField(TEXT("stops"),Halts) || !Halts->Num() || Halts->Num()>128 ||
			!(*Obj)->TryGetArrayField(TEXT("points"),Coords) || Coords->Num()<2 || Coords->Num()>8192) continue;
		FMRTramRoute Line;
		for (const auto& Pair:*Coords)
		{
			const TArray<TSharedPtr<FJsonValue>>* XY=nullptr;
			double X=0,Y=0,Z=0;
			if (!Pair->TryGetArray(XY) || XY->Num()<2 || XY->Num()>3 || !(*XY)[0]->TryGetNumber(X) || !(*XY)[1]->TryGetNumber(Y) ||
				!FMath::IsFinite(X) || !FMath::IsFinite(Y) || FMath::Abs(X)>5000000 || FMath::Abs(Y)>5000000) break;
			const FVector2D P(X,Y);
			const double Span=Line.Points.Num()?FVector2D::Distance(P,Line.Points.Last()):0;
			if (Span>20000 || (Span<1 && Line.Points.Num())) break;
			Line.Chainage.Add((Line.Chainage.Num()?Line.Chainage.Last():0)+Span);
			Line.Points.Add(P);
			Line.Deck.Add(XY->Num()<3 ? OnGround : (*XY)[2]->TryGetNumber(Z) && FMath::Abs(Z)<200000 ? float(Z) : Underground);
		}
		if (Line.Points.Num()!=Coords->Num()) continue;
		std::vector<float> Stops;
		for (const auto& Halt:*Halts)
		{
			double At=0;
			if (!Halt->TryGetNumber(At) || At-(Stops.empty()?0:Stops.back())<10000 || Line.Chainage.Last()-At<10000) break;
			Stops.push_back(float(At));
		}
		if (int32(Stops.size())!=Halts->Num()) continue;
		Line.Schedule=MRCity::FTramLine(Line.Chainage.Last(),Stops);
		for (size_t I=0;I<Stops.size();++I) if (FMath::Abs(Stops[I]-First)<2) Line.Anchor=Line.Schedule.Arrivals[I];
		Out.Add(MoveTemp(Line));
	}
	return Out;
}

bool FMRTramRoute::Height(float At,float Ground,float& Out) const
{
	At=FMath::Clamp(At,0.f,Schedule.Length);
	const int I=FMath::Clamp(Algo::UpperBound(Chainage,At),1,Points.Num()-1);
	const float A=Deck[I-1],B=Deck[I];
	Out=Ground;
	if (A==Underground || B==Underground) return false;
	if (A==OnGround && B==OnGround) return true;
	const float T=(At-Chainage[I-1])/(Chainage[I]-Chainage[I-1]);
	// Low decks lie on the ground, the same rule as the track itself (Ribbon in MRGeoWorld.cpp).
	const float Over=FMath::Lerp(A==OnGround?Ground:A,B==OnGround?Ground:B,T)-Ground;
	Out=Ground+Over*FMath::Clamp((Over-250.f)/200.f,0.f,1.f);
	return true;
}
FVector2D FMRTramRoute::Sample(float At) const
{
	At=FMath::Clamp(At,0.f,Schedule.Length);
	const int I=FMath::Clamp(Algo::UpperBound(Chainage,At),1,Points.Num()-1);
	return FMath::Lerp(Points[I-1],Points[I],(At-Chainage[I-1])/(Chainage[I]-Chainage[I-1]));
}
