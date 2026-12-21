#include "Vehicles/MRRideVehicle.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "PhysicsEngine/PhysicsConstraintComponent.h"
#include "ProceduralMeshComponent.h"

void AMRRideVehicle::ClearCrashRig()
{
	for (UPhysicsConstraintComponent* Joint : CrashJoints) Joint->DestroyComponent();
	for (UCapsuleComponent* Part : CrashBodies) Part->DestroyComponent();
	CrashJoints.Reset();
	CrashBodies.Reset();
	SegmentOffsets.Reset();
}

void AMRRideVehicle::BeginCrashRig(const FMRRiderPose& Pose, FVector Velocity, FVector Spin)
{
	ClearCrashRig();
	using J = EMRRiderJoint;
	// In EMRRiderSeg order. Dimensions are scaled with the live character.
	struct FLink { J A,B; int Parent; float Radius,Mass,Swing,Side,Twist; };
	const FLink Links[] = {
		{J::Pelvis,J::Chest,-1,15,32,0,0,0},
		{J::Neck,J::Head,0,5,2,24,20,24},
		{J::Head,J::HeadTop,1,11,5,28,20,32},
		{J::ShL,J::ElbowL,0,5,2.4f,85,75,50},{J::ShR,J::ElbowR,0,5,2.4f,85,75,50},
		{J::ElbowL,J::WristL,3,4,1.6f,65,5,10},{J::ElbowR,J::WristR,4,4,1.6f,65,5,10},
		{J::WristL,J::HandL,5,4,0.7f,28,25,20},{J::WristR,J::HandR,6,4,0.7f,28,25,20},
		{J::HipL,J::KneeL,0,8,8,62,38,28},{J::HipR,J::KneeR,0,8,8,62,38,28},
		{J::KneeL,J::AnkleL,9,6,4,65,5,7},{J::KneeR,J::AnkleR,10,6,4,65,5,7},
		{J::AnkleL,J::ToeL,11,5,1,26,14,12},{J::AnkleR,J::ToeR,12,5,1,26,14,12}
	};
	static_assert(UE_ARRAY_COUNT(Links)==int32(EMRRiderSeg::Count));
	CrashEye = Pose.Seg[2].InverseTransformPosition(Pose.Eye);
	const float Scale = RiderDims.Height / 178.f;
	for (const FLink& L : Links)
	{
		const int32 I = CrashBodies.Num();
		const FVector A = Pose.Joint[int32(L.A)], B = Pose.Joint[int32(L.B)];
		const FVector Axis = (B-A).GetSafeNormal(), Centre = (A+B)*.5;
		auto* Part = NewObject<UCapsuleComponent>(this);
		Part->InitCapsuleSize(L.Radius*Scale, FMath::Max(double(L.Radius*Scale), (B-A).Size()*.5));
		Part->SetWorldLocationAndRotation(Centre, FRotationMatrix::MakeFromZ(Axis).ToQuat());
		Part->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		Part->SetCollisionObjectType(ECC_PhysicsBody);
		Part->SetCollisionResponseToAllChannels(ECR_Ignore);
		Part->SetCollisionResponseToChannel(ECC_WorldStatic,ECR_Block);
		Part->SetCollisionResponseToChannel(ECC_WorldDynamic,ECR_Block);
		Part->SetCollisionResponseToChannel(ECC_PhysicsBody,ECR_Block);
		Part->SetLinearDamping(.12f);
		Part->SetAngularDamping(1.8f);
		Part->SetNotifyRigidBodyCollision(true);
		Part->OnComponentHit.AddDynamic(this,&AMRRideVehicle::CrashContact);
		Part->RegisterComponent();
		CrashBodies.Add(Part);
		Part->SetMassOverrideInKg(NAME_None,L.Mass,true);
		Part->SetUseCCD(true);
		Part->SetSimulatePhysics(true);
		if (!Part->IsSimulatingPhysics()) { ClearCrashRig(); return; }
		SegmentOffsets.Add(Pose.Seg[I].GetRelativeTransform(Part->GetComponentTransform()));
		Part->SetPhysicsLinearVelocity(Velocity + FVector::CrossProduct(Spin,Centre-Pose.Joint[0]));
		Part->SetPhysicsAngularVelocityInRadians(Spin);
		if (L.Parent<0) continue;
		auto* Joint = NewObject<UPhysicsConstraintComponent>(this);
		// Swing 1 follows the current bend plane on elbows and knees.
		const FVector ParentAxis = CrashBodies[L.Parent]->GetUpVector();
		Joint->SetWorldLocationAndRotation(A, FRotationMatrix::MakeFromXY(Axis,ParentAxis).ToQuat());
		Joint->SetDisableCollision(true);
		Joint->SetLinearXLimit(LCM_Locked,0);
		Joint->SetLinearYLimit(LCM_Locked,0);
		Joint->SetLinearZLimit(LCM_Locked,0);
		Joint->SetAngularSwing1Limit(ACM_Limited,L.Swing);
		Joint->SetAngularSwing2Limit(ACM_Limited,L.Side);
		Joint->SetAngularTwistLimit(ACM_Limited,L.Twist);
		Joint->SetAngularDriveMode(EAngularDriveMode::SLERP);
		Joint->SetOrientationDriveSLERP(true);
		Joint->SetAngularVelocityDriveSLERP(true);
		Joint->SetAngularDriveParams(160.f,18.f,1200.f);
		Joint->RegisterComponent();
		Joint->SetConstrainedComponents(CrashBodies[L.Parent],NAME_None,Part,NAME_None);
		CrashJoints.Add(Joint);
	}
	UE_LOG(LogTemp,Display,TEXT("Ride crash: Chaos bodies %d, joints %d"),CrashBodies.Num(),CrashJoints.Num());
}

void AMRRideVehicle::CrashContact(UPrimitiveComponent* Part,AActor* Other,UPrimitiveComponent* OtherComp,FVector Impulse,const FHitResult& Hit)
{
	if (!bRagdoll || Other==this || CrashMarks.Num()>=18 || !SphereMesh) return;
	const int32 I=CrashBodies.IndexOfByPredicate([Part](const auto& B){return B.Get()==Part;});
	if (I<0 || MarkedParts.Contains(I)) return;
	const float Severity = Impulse.Size()/FMath::Max(.5f,Part->GetMass());
	if (Severity<100.f) return;
	// Place surface marks on the nearest mesh vertex, keeping them on that limb after recovery.
	const FTransform Xf=SegmentOffsets[I]*Part->GetComponentTransform();
	const FVector Local=Xf.InverseTransformPosition(Hit.ImpactPoint);
	double Best=400.;
	FVector Point=Local, Normal=FVector::UpVector;
	bool Skin=false;
	for (USceneComponent* Child : RiderSegs[I]->GetAttachChildren())
	{
		auto* Mesh=Cast<UProceduralMeshComponent>(Child);
		if (!Mesh) continue;
		for (int32 K=0; K<Mesh->GetNumSections(); ++K)
		{
			const auto* Section=Mesh->GetProcMeshSection(K);
			if (!Section) continue;
			for (const auto& V : Section->ProcVertexBuffer)
			{
				const double D=FVector::DistSquared(V.Position,Local);
				if (D>=Best) continue;
				Best=D; Point=V.Position; Normal=V.Normal;
				Skin=K==0 && Mesh->ComponentHasTag(TEXT("SkinFirst"));
			}
		}
	}
	if (Best>=400.) return;
	MarkedParts.Add(I);
	const FRotator Rot=FRotationMatrix::MakeFromZ(Normal).Rotator();
	auto Mark=[&](FVector Size,FLinearColor Color,double Shift){
		if (CrashMarks.Num() >= 18) return;
		CrashMarks.Add(AddPart(RiderSegs[I],SphereMesh,Point+Rot.RotateVector(FVector(0,Shift,.08)),Rot,Size,Color,-1));
	};
	Mark(FVector(5,3.2,.5),Skin ? FLinearColor(.21,.075,.10) : FLinearColor(.16,.105,.06),0);
	Mark(FVector(4,.65,.6),Skin ? FLinearColor(.46,.13,.085) : FLinearColor(.38,.28,.18),.65);
	if (Skin && Severity>340.f) Mark(FVector(3,.32,.72),FLinearColor(.26,.022,.018),-.35);
}
