#include "Vehicles/MRVehicleMeshBuilder.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Sim/VehicleCatalog.h"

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
