#include "World/MRTramRoute.h"
#include "World/MRGeoWorld.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Algo/BinarySearch.h"
#include "Misc/FileHelper.h"

TArray<FMRTramRoute> FMRTramRoute::Load()
{
	TArray<FMRTramRoute> Out;
	FString Text;
	const auto File=FPaths::Combine(AMRGeoWorld::GeoDataDir(),TEXT("tram_routes.json"));
	if (!FFileHelper::LoadFileToString(Text,*File)) return Out;
	TSharedPtr<FJsonObject> Data;
	const TArray<TSharedPtr<FJsonValue>>* Routes=nullptr;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text),Data) || !Data ||
		!Data->TryGetArrayField(TEXT("routes"),Routes) || Routes->Num()>8) return Out;
	for (const auto& Value:*Routes)
	{
		const TSharedPtr<FJsonObject>* Obj=nullptr;
		const TArray<TSharedPtr<FJsonValue>>* Coords=nullptr;
		double Stop=0;
		if (!Value->TryGetObject(Obj) || !Obj->IsValid() || !(*Obj)->TryGetNumberField(TEXT("centre"),Stop) ||
			!(*Obj)->TryGetArrayField(TEXT("points"),Coords) || Coords->Num()<2 || Coords->Num()>4096) continue;
		FMRTramRoute Line;
		for (const auto& Pair:*Coords)
		{
			const TArray<TSharedPtr<FJsonValue>>* XY=nullptr;
			double X=0,Y=0;
			if (!Pair->TryGetArray(XY) || XY->Num()!=2 || !(*XY)[0]->TryGetNumber(X) || !(*XY)[1]->TryGetNumber(Y) ||
				!FMath::IsFinite(X) || !FMath::IsFinite(Y) || FMath::Abs(X)>5000000 || FMath::Abs(Y)>5000000) break;
			const FVector2D P(X,Y);
			const double Span=Line.Points.Num()?FVector2D::Distance(P,Line.Points.Last()):0;
			if (Span>20000 || (Span<1 && Line.Points.Num())) break;
			Line.Chainage.Add((Line.Chainage.Num()?Line.Chainage.Last():0)+Span);
			Line.Points.Add(P);
		}
		if (Line.Points.Num()!=Coords->Num() || !FMath::IsFinite(Stop) || Stop<10000 || Line.Chainage.Last()-Stop<10000) continue;
		Line.Schedule={Line.Chainage.Last(),float(Stop)};
		double Second=0;
		if ((*Obj)->TryGetNumberField(TEXT("second"),Second) && FMath::IsFinite(Second) &&
			Second-Stop>=10000 && Line.Schedule.Length-Second>=10000)
			Line.Schedule.Second=float(Second);
		Out.Add(MoveTemp(Line));
	}
	return Out;
}

FVector2D FMRTramRoute::Sample(float At) const
{
	At=FMath::Clamp(At,0.f,Schedule.Length);
	const int I=FMath::Clamp(Algo::UpperBound(Chainage,At),1,Points.Num()-1);
	return FMath::Lerp(Points[I-1],Points[I],(At-Chainage[I-1])/(Chainage[I]-Chainage[I-1]));
}
