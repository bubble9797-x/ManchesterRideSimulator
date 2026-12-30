#include "Vehicles/MRVehicleMeshBuilder.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Sim/VehicleCatalog.h"
#include "Sim/Tuning.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMRModelTest,"ManchesterRide.Models.Individual",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// Every vehicle is its own shape, even when two share the same measurements, and every part is sound.
bool FMRModelTest::RunTest(const FString&)
{
	using namespace MRSim;
	auto Sum=[](const FMRVehicleVisual& Vis,int32& Tris,bool& Sound)
	{
		uint32 Hash=0;
		for(const auto* Part:{&Vis.Body,&Vis.Steer,&Vis.FrontLowers,&Vis.Swingarm,&Vis.FrontWheel,&Vis.RearWheel,&Vis.Crank})
		for(const auto& Section:Part->S)
		{
			Tris+=Section.T.Num()/3;
			Sound&=Section.V.Num()==Section.N.Num();
			for(const auto& V:Section.V) { Sound&=!V.ContainsNaN() && V.Size()<600.; Hash=HashCombineFast(Hash,GetTypeHash(FIntVector(V*20.))); }
			for(int32 I:Section.T) Sound&=Section.V.IsValidIndex(I);
		}
		return Hash;
	};
	TMap<uint32,FString> Seen;
	TMap<int32,const FVehicleEntry*> Reference;
	int32 Low=MAX_int32, High=0, Shared=0, Kits=0;
	for(const auto& E:FVehicleCatalog::All())
	{
		const FString Id=UTF8_TO_TCHAR(E.Id.c_str());
		int32 Tris=0; bool Sound=true;
		const uint32 Hash=Sum(MRBuildVehicleVisual(E.Params,Id),Tris,Sound);
		if(!Sound) AddError(FString::Printf(TEXT("Broken geometry on %s"),*Id));
		if(const FString* Other=Seen.Find(Hash)) AddError(FString::Printf(TEXT("%s has the same model as %s"),*Id,**Other));
		Seen.Add(Hash,Id);
		Low=FMath::Min(Low,Tris); High=FMath::Max(High,Tris);
		// Same measurements, different name: the shape must still differ from the first of its category.
		const FVehicleEntry*& First=Reference.FindOrAdd(int32(E.Params.Category));
		if(!First) First=&E;
		else
		{
			int32 Unused=0;
			const uint32 A=Sum(MRBuildVehicleVisual(First->Params,UTF8_TO_TCHAR(First->Id.c_str())),Unused,Sound);
			Shared+=A==Sum(MRBuildVehicleVisual(First->Params,Id),Unused,Sound);
		}
		if(Kits<40 && CanFitKit(E.Params))
		{
			FTune Tune; Tune.Kit=1+Kits%4;
			int32 With=0;
			Sum(MRBuildVehicleVisual(ApplyTune(E.Params,Tune),Id),With,Sound);
			TestTrue(TEXT("a conversion kit shows on the bike"),With>Tris && Sound);
			++Kits;
		}
	}
	TestEqual(TEXT("vehicles that only differ by size"),Shared,0);
	AddInfo(FString::Printf(TEXT("%d vehicles, %d different models, %d to %d triangles, %d kits"),int32(FVehicleCatalog::All().size()),Seen.Num(),Low,High,Kits));
	return Seen.Num()==int32(FVehicleCatalog::All().size());
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMRPanelTest,"ManchesterRide.Damage.Catalogue",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMRPanelTest::RunTest(const FString&)
{
	using namespace MRSim;
	int32 Models=0, Ranges=0;
	TSet<int32> Seen;
	for(const auto& E:FVehicleCatalog::All())
	{
		if(E.Params.Category!=EVehicleCategory::DirtBike && E.Params.Category!=EVehicleCategory::Motorcycle) continue;
		const auto Vis=MRBuildVehicleVisual(E.Params,UTF8_TO_TCHAR(E.Id.c_str()));
		const int32 Before=Ranges;
		for(const auto* Part:{&Vis.Body,&Vis.Steer,&Vis.FrontLowers,&Vis.FrontWheel,&Vis.RearWheel})
		for(const auto& Section:Part->S)
		{
			if(Section.Panels.IsEmpty()) continue;
			auto Positions=Section.V, Normals=Section.N;
			int32 End=0;
			for(const auto& R:Section.Panels)
			{
				if(R.First<End || R.Count<=0 || R.First+R.Count>Positions.Num() || Positions.Num()!=Normals.Num())
				{
					AddError(FString::Printf(TEXT("Invalid or overlapping panel on %s"),UTF8_TO_TCHAR(E.Id.c_str())));
					return false;
				}
				End=R.First+R.Count;
				Seen.Add(int32(R.Panel));
				++Ranges;
				R.Apply(FPartWear::Legacy(1),1,Positions,Normals);
				bool Moved=false;
				for(int32 I=R.First;I<End;++I)
				{
					if(Positions[I].ContainsNaN() || Normals[I].ContainsNaN() || !Normals[I].IsNormalized())
					{
						AddError(FString::Printf(TEXT("Invalid vertex or normal on %s panel %d"),UTF8_TO_TCHAR(E.Id.c_str()),int32(R.Panel)));
						return false;
					}
					Moved|=!Positions[I].Equals(Section.V[I]);
				}
				if(!TestTrue(TEXT("Damage moves tagged geometry"),Moved)) return false;
			}
			Positions=Section.V;
			Normals=Section.N;
			for(const auto& R:Section.Panels)
			{
				R.Apply(FPartWear{},1,Positions,Normals);
				R.Apply(FPartWear::Legacy(1),0,Positions,Normals);
			}
			if(!TestTrue(TEXT("Clean and disabled effects preserve geometry"),Positions==Section.V && Normals==Section.N)) return false;
		}
		if(Ranges==Before) AddError(FString::Printf(TEXT("No deformable parts for %s"),UTF8_TO_TCHAR(E.Id.c_str())));
		++Models;
	}
	AddInfo(FString::Printf(TEXT("Panel coverage %d models, %d ranges, %d panel types"),Models,Ranges,Seen.Num()));
	return Models>0 && TestEqual(TEXT("All panel types exercised"),Seen.Num(),int32(EPanel::Count));
}
#endif
