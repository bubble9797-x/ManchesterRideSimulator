#include "Vehicles/MRRideVehicle.h"
#include "Vehicles/MRVehicleMeshBuilder.h"
#include "Core/MRPlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"

void AMRRideVehicle::StartHandsetBlend()
{
	auto* PC=Cast<APlayerController>(GetController());
	if(!PC || !PC->PlayerCameraManager || PC->GetViewTarget()!=this) return;
	const auto& View=PC->PlayerCameraManager->GetCameraCacheView();
	HandsetFrom=View.Location;
	HandsetRotation=View.Rotation.Quaternion();
	HandsetFov=View.FOV;
	HandsetBlendStart=FPlatformTime::Seconds();
}

void AMRRideVehicle::BeginHandsetView()
{
	if(!bHandsetView)
	{
		BeforeHandset=CameraMode;
		bHandsetView=true;
		if(CameraMode!=EMRCameraMode::FirstPerson) StartHandsetBlend();
	}
	SetCameraMode(EMRCameraMode::FirstPerson);
}

void AMRRideVehicle::EndHandsetView()
{
	if(!bHandsetView) return;
	bHandsetView=false;
	if(BeforeHandset!=EMRCameraMode::FirstPerson) StartHandsetBlend();
	SetCameraMode(BeforeHandset);
}

bool AMRRideVehicle::HasHandsetMesh() const
{
	return HandsetCase && HandsetCase->IsVisible();
}

void AMRRideVehicle::BuildHandsetCase()
{
	HandsetCase=NewObject<UProceduralMeshComponent>(this);
	HandsetCase->SetupAttachment(RootComponent);
	HandsetCase->SetAbsolute(true,true,true);
	HandsetCase->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	HandsetCase->SetCastShadow(false);
	HandsetCase->SetOnlyOwnerSee(true);
	HandsetCase->RegisterComponent();
	// Local Y and Z follow the same logical pixels as MRHUD and pointer hit testing.
	FMRMeshSection Rim,Inset;
	using namespace MRMeshKit;
	const double Y=MRHandset::Width*.5, Z=MRHandset::Height*.5;
	// Rounded corners: two crossed slabs with a cylinder in each corner.
	auto Slab=[&](FMRMeshSection& S,double X,double Thick,double HY,double HZ,double R)
	{
		Box(S,{X,0,0},FQuat::Identity,{Thick,HY-R,HZ});
		Box(S,{X,0,0},FQuat::Identity,{Thick,HY,HZ-R});
		for(double A:{-1.,1.}) for(double B:{-1.,1.})
			Tube(S,{X-Thick,A*(HY-R),B*(HZ-R)},{X+Thick,A*(HY-R),B*(HZ-R)},R,R,40,true);
	};
	Slab(Rim,16,14,Y+15,Z+15,58);
	Slab(Inset,2,3,Y+12,Z+12,55);
	Box(Rim,{14,Y+18,183},FQuat::Identity,{7,4,42});
	for(double H:{154.,228.}) Box(Rim,{14,-Y-18,H},FQuat::Identity,{7,4,29});
	for(double H:{-335.,335.})
		Box(Inset,{16,0,H},FQuat::Identity,{14.1,Y+15.2,2});
	auto Section=[this](int32 Id,const FMRMeshSection& Shape,FLinearColor Color,float Metal)
	{
		HandsetCase->CreateMeshSection_LinearColor(Id,Shape.V,Shape.T,Shape.N,{}, {},{},false);
		auto* Mat=UMaterialInstanceDynamic::Create(SurfaceMaterial?SurfaceMaterial.Get():BaseMaterial.Get(),this);
		Mat->SetVectorParameterValue(TEXT("Color"),Color);
		Mat->SetScalarParameterValue(TEXT("Metallic"),Metal);
		Mat->SetScalarParameterValue(TEXT("Roughness"),.27f);
		HandsetCase->SetMaterial(Id,Mat);
	};
	Section(0,Rim,FLinearColor(.27f,.31f,.38f),.82f);
	Section(1,Inset,FLinearColor(.009f,.012f,.016f),.2f);
}

void AMRRideVehicle::CalcCamera(float DeltaTime,FMinimalViewInfo& OutResult)
{
	Super::CalcCamera(DeltaTime,OutResult);
	const auto* PC=Cast<AMRPlayerController>(GetController());
	if(HandsetBlendStart>=0)
	{
		const float T=FMath::SmoothStep(0.f,.22f,float(FPlatformTime::Seconds()-HandsetBlendStart));
		if(T>=1 || !PC || bRagdoll || FVector::DistSquared(HandsetFrom,OutResult.Location)>1000000.)
			HandsetBlendStart=-1;
		else
		{
			OutResult.Location=FMath::Lerp(HandsetFrom,OutResult.Location,T);
			OutResult.Rotation=FQuat::Slerp(HandsetRotation,OutResult.Rotation.Quaternion(),T).Rotator();
			OutResult.FOV=FMath::Lerp(HandsetFov,OutResult.FOV,T);
		}
	}
	const float Offset=PC && PC->IsLocalController()?PC->HandsetOffset():-1.f;
	if(Offset<0 || bRagdoll)
	{
		if(HasHandsetMesh()) HandsetCase->SetVisibility(false);
		return;
	}
	int32 W=0,H=0;
	PC->GetViewportSize(W,H);
	if(W<=0 || H<=0) return;
	if(!HandsetCase) BuildHandsetCase();
	const double Depth=22.;
	const double Pixel=2*Depth*FMath::Tan(FMath::DegreesToRadians(OutResult.FOV*.5))/W*FMath::Min(H/1080.,W/1100.);
	const FQuat Q=OutResult.Rotation.Quaternion();
	HandsetCase->SetWorldTransform(FTransform(Q,OutResult.Location+Q.RotateVector(FVector(Depth,0,-Offset*Pixel)),FVector(Pixel)));
	if(!HandsetCase->IsVisible()) HandsetCase->SetVisibility(true);
}
