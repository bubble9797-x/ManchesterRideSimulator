#include "Vehicles/MRRideVehicle.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "PhysicsEngine/PhysicsConstraintComponent.h"
#include "ProceduralMeshComponent.h"
#include "ManchesterRide.h"
#include "World/MREffects.h"

void AMRRideVehicle::ClearCrashRig()
{
	Rig.Clear();
}

void AMRRideVehicle::BeginCrashRig(const FMRRiderPose& Pose, FVector Velocity, FVector Spin)
{
	CrashEye = Pose.Seg[2].InverseTransformPosition(Pose.Eye);
	if (!Rig.Begin(this, Pose, RiderDims.Height / 178.f, Velocity, Spin)) return;
	for (UCapsuleComponent* Part : Rig.Bodies) Part->OnComponentHit.AddDynamic(this, &AMRRideVehicle::CrashContact);
	UE_LOG(LogTemp,Display,TEXT("Ride crash: Chaos bodies %d, joints %d"),Rig.Bodies.Num(),Rig.Joints.Num());
}

/** Blows up the rider and whatever they are riding. Back on the bike after the usual wait. */
void AMRRideVehicle::SelfDestruct()
{
	if (!IsLocallyControlled() || bBlown || bRagdoll || Sim.bCrashed || bReplayPlaying || !BodyPivot) return;
	const FVector At = GetActorLocation();
	bBlown = Sim.bCrashed = true;
	Sim.Speed = Sim.LateralSpeed = 0.f;
	CrashRespawnTimer = 0.f;
	RiderVel = FMath::VRand() * 260.f + FVector(0, 0, 780.f);
	if (AMREffects* Fx = AMREffects::Get(this)) Fx->Blast(At, 1.f);
	ThrowWreck(At);
	UE_LOG(LogManchesterRide, Display, TEXT("Self-destruct"));
}

void AMRRideVehicle::KnockOff()
{
	if (!IsLocallyControlled() || bBlown || bRagdoll || Sim.bCrashed) return;
	Sim.bCrashed = true;
	CrashRespawnTimer = 0.f;
}

void AMRRideVehicle::BlowRiderApart(const FVector& From)
{
	Rig.Push(From, 900.f);
	const int32 Level = AMREffects::InjuryLevel(this);
	if (Level < 2) return;
	// Always at least an arm and a leg; the rest is luck.
	const int32 Sure[] = { FMath::RandRange(3, 6), FMath::RandRange(9, 12) };
	for (int32 I = 1; I < Rig.Bodies.Num(); ++I)
		if (I == Sure[0] || I == Sure[1] || FMath::FRand() < .42f)
			Rig.Sever(I, RiderSegs, (Rig.Bodies[I]->GetComponentLocation() - From).GetSafeNormal() * 420.f + FMath::VRand() * 260.f);
	for (int32 I = 3; I < Rig.Bodies.Num(); ++I)
		if (!Rig.Lost.Contains(I) && FMath::FRand() < .35f) Rig.Fracture(I, RiderSegs, Rig.Bodies[I]->GetComponentLocation() + FMath::VRand().GetSafeNormal2D() * 3.f, FMath::VRand().GetSafeNormal2D());
}

/** The bike in pieces: every separate part of its model flies off as a solid object. */
void AMRRideVehicle::ThrowWreck(const FVector& From)
{
	TSet<const USceneComponent*> Person;
	for (USceneComponent* Seg : RiderSegs) if (Seg) Person.Add(Seg);
	int32 Thrown = 0;
	auto Copy = [&](const UProceduralMeshComponent* C, const FTransform& At)
	{
		if (Thrown >= 14 || !C->GetNumSections()) return;
		FBox Bounds(ForceInit);
		for (int32 I = 0; I < C->GetNumSections(); ++I)
			if (const FProcMeshSection* Section = const_cast<UProceduralMeshComponent*>(C)->GetProcMeshSection(I)) Bounds += Section->SectionLocalBox;
		if (!Bounds.IsValid || Bounds.GetSize().GetMax() < 6.) return;
		FActorSpawnParameters Spawn;
		Spawn.ObjectFlags |= RF_Transient;
		Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		AActor* Piece = GetWorld()->SpawnActor<AActor>(Spawn);
		if (!Piece) return;
		auto* New = NewObject<UProceduralMeshComponent>(Piece);
		New->bUseComplexAsSimpleCollision = false;
		Piece->SetRootComponent(New);
		New->RegisterComponent();
		for (int32 I = 0; I < C->GetNumSections(); ++I)
			if (const FProcMeshSection* Section = const_cast<UProceduralMeshComponent*>(C)->GetProcMeshSection(I))
			{
				New->SetProcMeshSection(I, *Section);
				New->SetMaterial(I, C->GetMaterial(I));
			}
		TArray<FVector> Corners;
		const FVector Mid = Bounds.GetCenter(), Half = Bounds.GetExtent() * .82;
		for (int32 I = 0; I < 8; ++I) Corners.Add(Mid + FVector(I & 1 ? Half.X : -Half.X, I & 2 ? Half.Y : -Half.Y, I & 4 ? Half.Z : -Half.Z));
		New->AddCollisionConvexMesh(Corners);
		New->SetWorldTransform(At, false, nullptr, ETeleportType::TeleportPhysics);
		New->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		New->SetCollisionObjectType(ECC_PhysicsBody);
		New->SetCollisionResponseToAllChannels(ECR_Block);
		for (const ECollisionChannel Channel : { ECC_Pawn, ECC_Vehicle, ECC_Camera, ECC_Visibility }) New->SetCollisionResponseToChannel(Channel, ECR_Ignore);
		New->SetMassOverrideInKg(NAME_None, FMath::Clamp(float(Bounds.GetVolume()) / 9000.f, 2.f, 60.f), true);
		New->SetSimulatePhysics(true);
		const FVector Way = (At.TransformPosition(Mid) - From).GetSafeNormal();
		New->SetPhysicsLinearVelocity(Way * FMath::FRandRange(250.f, 700.f) + FVector(0, 0, FMath::FRandRange(350.f, 850.f)));
		New->SetPhysicsAngularVelocityInDegrees(FMath::VRand() * FMath::FRandRange(180.f, 620.f));
		Piece->SetLifeSpan(14.f);
		++Thrown;
	};
	if (ParkedParts.Num())
	{
		for (USceneComponent* C : ParkedParts) if (const auto* Mesh = Cast<UProceduralMeshComponent>(C)) Copy(Mesh, Mesh->GetComponentTransform());
		ClearParkedBike();
	}
	else for (UProceduralMeshComponent* C : VehicleMeshes)
	{
		if (!C || !C->IsVisible()) continue;
		bool bWorn = false;
		for (const USceneComponent* Up = C; Up; Up = Up->GetAttachParent()) bWorn |= Person.Contains(Up);
		if (!bWorn) Copy(C, C->GetComponentTransform());
	}
	ShowBike(false);
	WreckPieces = Thrown;
}
void AMRRideVehicle::CrashContact(UPrimitiveComponent* Part,AActor* Other,UPrimitiveComponent* OtherComp,FVector Impulse,const FHitResult& Hit)
{
	if (!bRagdoll || Other==this || !SphereMesh) return;
	const int32 I=Rig.Bodies.IndexOfByPredicate([Part](const auto& B){return B.Get()==Part;});
	if (I<0) return;
	const float Severity = Impulse.Size()/FMath::Max(.5f,Part->GetMass());
	if (Severity<100.f) return;
	const int32 Injuries = AMREffects::InjuryLevel(this);
	if (Injuries > 0 && Severity > 420.f)
		if (AMREffects* Fx = AMREffects::Get(this)) Fx->Bleed(Hit.ImpactPoint, Hit.ImpactNormal * 130.f, FMath::Min(10, int32(Severity / 160.f)));
	if (Injuries > 1 && Rig.Lost.Num() < 4)
	{
		if (Severity > FMRBodyRig::TearSpeed(I) && Rig.Sever(I, RiderSegs, Hit.ImpactNormal * 160.f)) return;
		if (Severity > 1250.f) Rig.Fracture(I, RiderSegs, Part->GetComponentLocation() + Hit.ImpactNormal * Rig.Bodies[I]->GetScaledCapsuleRadius() * .8f, (Hit.ImpactNormal + FMath::VRand() * .5f).GetSafeNormal());
	}
	if (CrashMarks.Num()>=18 || MarkedParts.Contains(I)) return;
	// Place surface marks on the nearest mesh vertex, keeping them on that limb after recovery.
	const FTransform Xf=Rig.Offsets[I]*Part->GetComponentTransform();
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
