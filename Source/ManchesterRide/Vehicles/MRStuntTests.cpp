#include "Vehicles/MRStunts.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Sim/VehicleCatalog.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMRStuntRigTest, "ManchesterRide.Stunts.Catalogue",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMRStuntRigTest::RunTest(const FString&)
{
	TArray<FMRRiderDims> Riders;
	for (int Height : {150,178,200})
	{
		FMRRiderLook Look;
		Look.HeightCm=Height;
		Riders.Add(MRBuildRiderMesh(Look,false).D);
	}
	int Samples=0, Models=0;
	double WorstGrip=0, WorstFoot=0;
	for(const auto& E : MRSim::FVehicleCatalog::All())
	{
		++Models;
		const auto Vis=MRBuildVehicleVisual(E.Params,UTF8_TO_TCHAR(E.Id.c_str()));
		for(const auto& D:Riders)
		for(int Id=1;Id<int(UE_ARRAY_COUNT(MRStunts::List));++Id)
		{
			if(!MRStunts::Available(Id,E.Params.Category,true)) continue;
			for(float Weight : {0.f,.5f,1.f})
			{
				FMRRiderTargets T;
				T.Hip=Vis.Seat; T.HeadHint=Vis.Head;
				for(int I=0;I<2;++I)
				{
					T.Grip[I]=Vis.Bars+FVector(0,I?28:-28,0);
					T.FootBall[I]=Vis.Foot+FVector(0,I?13:-13,0);
				}
				MRStunts::Pose(T,Id,Weight,.5f,D.Height,Vis.Seat,Vis.Bars);
				FMRRiderPose Result;
				MRSolveRiderPose(D,T,Result);
				++Samples;
				for(const auto& Bone:Result.Seg)
					if(!Bone.IsValid()) { AddError(FString::Printf(TEXT("Invalid transform for trick %d"),Id)); return false; }
				if(Weight==1 && Id==6)
					WorstGrip=FMath::Max(WorstGrip,FVector::Dist(Result.Joint[int(EMRRiderJoint::HandL)],T.Grip[0]));
				if(Weight==1 && (Id==4 || Id==5))
					for(int I=0;I<2;++I)
					{
						const auto& Foot=Result.Seg[int(I?EMRRiderSeg::FootR:EMRRiderSeg::FootL)];
						WorstFoot=FMath::Max(WorstFoot,FVector::Dist(Foot.TransformPosition(FVector(D.FootBall,0,-D.AnkleH)),T.FootBall[I]));
					}
			}
		}
	}
	AddInfo(FString::Printf(TEXT("%d models, %d pose samples. Max errors in cm, Superman %.3f, stands %.3f"),Models,Samples,WorstGrip,WorstFoot));
	TestTrue(TEXT("Superman reaches seat"),WorstGrip<3.);
	TestTrue(TEXT("Stands reach targets"),WorstFoot<3.);
	return Samples>0;
}
#endif
