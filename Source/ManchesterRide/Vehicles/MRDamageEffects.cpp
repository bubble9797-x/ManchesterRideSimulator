#include "Vehicles/MRRideVehicle.h"
#include "ProceduralMeshComponent.h"
#include "Materials/MaterialInterface.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/PlayerController.h"
#include "Sim/VehicleCatalog.h"

namespace
{
	// One dynamic section shared by all puffs and droplets. Alpha fades to the rim.
	struct FMistBatch
	{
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
}

void AMRRideVehicle::UpdateDamageEffects(float Dt)
{
	const bool Bike=Params.Category==MRSim::EVehicleCategory::Motorcycle || Params.Category==MRSim::EVehicleCategory::DirtBike;
	const auto& Wear=LocalRide.Parts;
	const float Smoke=FMath::SmoothStep(.55f,1.f,Wear.Drive)*LocalRide.Fx;
	const float Leak=FMath::SmoothStep(.45f,.95f,Wear.Body)*LocalRide.Fx;
	const auto* PC=Cast<APlayerController>(GetController());
	if(!Bike || !IsLocallyControlled() || !PC || !PC->PlayerCameraManager || bOnFoot || bReplayPlaying ||
		(Smoke<=0 && Leak<=0))
	{
		if(DamageMist && DamageMist->IsVisible()) DamageMist->SetVisibility(false);
		MistDelay=0;
		return;
	}
	MistDelay-=Dt;
	if(MistDelay>0) return;
	MistDelay=1.f/24.f;
	const bool Create=!DamageMist;
	if(Create)
	{
		auto* Mat=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/MR/Materials/M_MRDamageMist.M_MRDamageMist"));
		if(!Mat) { MistDelay=5.f; return; }
		DamageMist=NewObject<UProceduralMeshComponent>(this);
		DamageMist->SetupAttachment(BodyPivot);
		DamageMist->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		DamageMist->SetCastShadow(false);
		DamageMist->SetMaterial(0,Mat);
		DamageMist->RegisterComponent();
	}
	const FTransform Frame=BodyPivot->GetComponentTransform();
	const FQuat View=PC->PlayerCameraManager->GetCameraRotation().Quaternion();
	const FVector Right=Frame.InverseTransformVectorNoScale(View.GetRightVector());
	const FVector Up=Frame.InverseTransformVectorNoScale(View.GetUpVector());
	const FVector Rise=Frame.InverseTransformVectorNoScale(FVector::UpVector);
	const float Time=GetWorld()->GetTimeSeconds();
	const float Air=FMath::Clamp(GetSpeedMps()*15.f,-40.f,180.f);
	const float L=Params.Wheelbase*100.f;
	const FVector Origin(L*.51,13,L*.30);
	FMistBatch Batch;
	Batch.Positions.Reserve(108);
	Batch.Colors.Reserve(108);
	for(int I=0;I<9;++I)
	{
		const float Age=FMath::Frac(Time*.85f+I/9.f);
		const float Radius=(6+Age*21)*(.7f+.3f*Smoke);
		const FVector Center=Origin+Rise*(Age*73)+FVector(-Air*Age,6*FMath::Sin(I*3.7f+Age*4),0);
		const float Opacity=Smoke*.46f*FMath::Sin(PI*Age)*(CameraMode==EMRCameraMode::FirstPerson?.35f:1.f);
		Batch.Puff(Center,Right*Radius,Up*(Radius*1.25),FLinearColor(.13f,.14f,.15f,Opacity),Create);
	}
	for(int I=0;I<3;++I)
	{
		const float Age=FMath::Frac(Time*1.8f+I/3.f);
		const FVector Center=Origin-Rise*(L*(.1+.19*Age*Age))+FVector(-Air*.12*Age,2*I,0);
		Batch.Puff(Center,Right*.95,Up*(1+Age*2),FLinearColor(.018f,.012f,.006f,Leak*(1-Age*Age)),Create);
	}
	if(Create) DamageMist->CreateMeshSection_LinearColor(0,Batch.Positions,Batch.Indices,{}, {},Batch.Colors,{},false);
	else DamageMist->UpdateMeshSection_LinearColor(0,Batch.Positions,{}, {},Batch.Colors,{});
	if(!DamageMist->IsVisible()) DamageMist->SetVisibility(true);
}

#if WITH_DEV_AUTOMATION_TESTS
bool AMRRideVehicle::CheckPanelRepair()
{
	if(!IsLocallyControlled() || GetNetMode()!=NM_Standalone) return false;
	const FName Previous=VehicleId;
	for(const auto& E:MRSim::FVehicleCatalog::All())
	{
		if(E.Params.Category!=MRSim::EVehicleCategory::Motorcycle) continue;
		VehicleId=FName(UTF8_TO_TCHAR(E.Id.c_str()));
		break;
	}
	ApplyVehicleConfig();
	auto Read=[this]()
	{
		TArray<FVector> Result;
		for(const auto& Panel:PanelSections)
			for(const auto& Vertex:VehicleMeshes[Panel.Mesh]->GetProcMeshSection(Panel.Section)->ProcVertexBuffer)
				Result.Add(Vertex.Position);
		return Result;
	};
	LocalRide={};
	UpdatePanelDamage();
	const auto Clean=Read();
	LocalRide.Parts=MRSim::FPartWear::Legacy(1);
	LocalRide.Fx=1;
	UpdatePanelDamage();
	UpdateDamageEffects(.1f);
	const bool Damaged=Clean.Num()>0 && Clean!=Read() && DamageMist && DamageMist->IsVisible() &&
		DamageMist->GetNumSections()==1 && DamageMist->GetProcMeshSection(0)->ProcVertexBuffer.Num()==108;
	LocalRide.Parts={};
	UpdatePanelDamage();
	UpdateDamageEffects(.1f);
	const bool Repaired=Clean==Read() && DamageMist && !DamageMist->IsVisible();
	VehicleId=Previous;
	ApplyVehicleConfig();
	return Damaged && Repaired;
}
#endif
