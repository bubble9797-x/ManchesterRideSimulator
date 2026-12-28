// The Drive By guns: one body for each tool, with the barrel, cell and core that are fitted to it.
#include "Vehicles/MRRideVehicle.h"

#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"
#include "Sim/DriveBy.h"

namespace MRBlaster
{
	enum EPart { Shell, Dark, Metal, Light, PartCount };
	const FLinearColor Glow[MRDrive::ToolCount + 1] = {
		{ .05f, .75f, 1.f }, { .25f, 1.f, .35f }, { .85f, .25f, 1.f }, { .35f, .45f, 1.f }, { .65f, .95f, 1.f }, { 1.f, .42f, .06f }, { .70f, 1.f, .08f } };
	const FLinearColor Paint[MRDrive::ToolCount + 1] = {
		{ .06f, .07f, .09f }, { .10f, .16f, .10f }, { .12f, .05f, .16f }, { .05f, .07f, .20f }, { .42f, .50f, .54f }, { .22f, .06f, .03f }, { .62f, .62f, .60f } };

	/** Grip at the origin, muzzle along +X, sizes in cm. Returns where the barrel ends. */
	float Build(int32 Tool, int32 Code, FMRMeshSection (&S)[PartCount])
	{
		using namespace MRMeshKit;
		const FQuat None = FQuat::Identity;
		auto Slab = [&](EPart P, FVector C, FVector Half, float Pitch = 0.f) { Box(S[P], C, FRotator(Pitch, 0, 0).Quaternion(), Half); };
		// Grip, guard and receiver are common to all of them.
		Slab(Dark, { -1.5f, 0, -3.5f }, { 2.1f, 1.5f, 6.f }, 14.f);
		Torus(S[Dark], { 4.2f, 0, -1.f }, FVector::RightVector, 3.f, .45f, 22, 7);
		Slab(Metal, { 3.6f, 0, -1.f }, { .4f, .4f, 1.6f }, -12.f);
		const float Long = Tool == 2 ? 15.f : Tool == 1 ? 10.f : 12.f, Wide = Tool == 1 ? 4.2f : Tool == 5 ? 3.8f : 2.7f;
		Slab(Shell, { 4.f, 0, 6.f }, { Long, Wide, 3.4f });
		Slab(Dark, { 4.f, 0, 9.7f }, { Long * .82f, Wide * .5f, .5f });
		Slab(Shell, { -Long + 2.f, 0, 4.4f }, { 3.4f, Wide * .8f, 2.6f }, 22.f);
		for (const float Side : { -1.f, 1.f })
		{
			Slab(Light, { 5.f, Side * (Wide + .1f), 6.6f }, { Long * .6f, .18f, .35f });
			for (int32 I = 0; I < 4; ++I) Slab(Dark, { -2.f + I * 2.2f, Side * (Wide + .12f), 4.6f }, { .6f, .2f, .9f }, 18.f);
			for (const float X : { -.8f, .8f }) Disc(S[Metal], { 4.f + X * Long, Side * (Wide + .1f), 8.4f }, FVector::RightVector, 0, .55f, .4f, 10);
		}
		float Front = 4.f + Long;
		// What makes each one itself.
		if (Tool == 1) for (const float Side : { -1.f, 1.f }) Tube(S[Metal], { Front - 2.f, Side * 3.f, 6.f }, { Front + 5.f, Side * 4.4f, 6.f }, 1.6f, 2.4f, 16);
		if (Tool == 2) { Slab(Metal, { Front - 4.f, 0, 3.f }, { 8.f, .9f, .5f }); for (int32 I = 0; I < 3; ++I) Ellipsoid(S[Light], { Front - 9.f + I * 4.f, 0, 10.6f }, { 1.3f, .8f, 1.1f }, None, 6, 4); }
		if (Tool == 3) for (const float Side : { -1.f, 1.f }) { PathTube(S[Metal], { { Front - 2.f, Side * 2.2f, 7.f }, { Front + 5.f, Side * 4.4f, 9.f }, { Front + 11.f, Side * 2.6f, 9.f } }, .55f, 8); Ellipsoid(S[Light], { Front + 11.5f, Side * 2.4f, 9.f }, { 1.f, 1.f, 1.f }, None, 12, 8); }
		if (Tool == 4) { Tube(S[Metal], { -9.f, 0, 11.6f }, { 4.f, 0, 11.6f }, 2.7f, 2.7f, 20); for (const float X : { -7.f, -2.5f, 2.f }) Torus(S[Light], { X, 0, 11.6f }, FVector::ForwardVector, 2.8f, .35f, 22, 6); }
		if (Tool == 5) { Torus(S[Metal], { Front + 2.f, 0, 6.f }, FVector::ForwardVector, 6.4f, 1.f, 34, 10); Torus(S[Light], { Front + 3.f, 0, 6.f }, FVector::ForwardVector, 6.4f, .5f, 34, 8); for (int32 I = 0; I < 3; ++I) { const float A = I * 2.f * PI / 3.f; Tube(S[Dark], { Front - 1.f, 0, 6.f }, { Front + 2.f, FMath::Sin(A) * 6.f, 6.f + FMath::Cos(A) * 6.f }, .7f, .5f, 8); } }

		if (Tool >= MRDrive::ToolCount) // the NPC gun: a jar with somebody waiting in it
		{
			Tube(S[Metal], { 1.f, 0, 9.4f }, { 1.f, 0, 11.f }, 4.6f, 4.6f, 24);
			Tube(S[Metal], { 1.f, 0, 24.f }, { 1.f, 0, 25.4f }, 4.6f, 3.6f, 24);
			for (int32 I = 0; I < 4; ++I) { const float A = PI * .25f + I * PI * .5f; Tube(S[Metal], { 1.f + FMath::Cos(A) * 4.3f, FMath::Sin(A) * 4.3f, 10.6f }, { 1.f + FMath::Cos(A) * 4.3f, FMath::Sin(A) * 4.3f, 24.4f }, .35f, .35f, 6); }
			Ellipsoid(S[Light], { 1.f, 0, 21.2f }, { 1.5f, 1.4f, 1.7f });
			Tube(S[Light], { 1.f, 0, 19.f }, { 1.f, 0, 15.f }, 1.5f, 1.2f, 12);
			for (const float Side : { -1.f, 1.f }) { Tube(S[Light], { 1.f, Side * 1.7f, 18.8f }, { 1.f, Side * 2.7f, 15.6f }, .5f, .45f, 8); Tube(S[Light], { 1.f, Side * .7f, 15.2f }, { 1.f, Side * .9f, 11.4f }, .6f, .5f, 8); }
			Tube(S[Shell], { Front, 0, 6.f }, { Front + 5.f, 0, 6.f }, 2.4f, 2.8f, 22);
			Tube(S[Dark], { Front + 5.f, 0, 6.f }, { Front + 12.f, 0, 6.f }, 2.8f, 6.f, 26);
			Torus(S[Light], { Front + 12.f, 0, 6.f }, FVector::ForwardVector, 5.8f, .5f, 34, 8);
			return Front + 12.f;
		}

		const FVector Bore(Front, 0, 6.f);
		auto Along = [&](float X) { return Bore + FVector(X, 0, 0); };
		float Muzzle = 0.f;
		switch (MRDrive::PartOf(Code, 0))
		{
		case 1: // long
			Muzzle = 25.f;
			Tube(S[Metal], Bore, Along(Muzzle), 1.5f, 1.25f, 20);
			for (int32 I = 0; I < 5; ++I) Torus(S[Dark], Along(4.f + I * 4.2f), FVector::ForwardVector, 1.9f, .4f, 20, 6);
			Slab(Dark, Along(11.f) + FVector(0, 0, -2.6f), { 10.f, .7f, .5f });
			break;
		case 2: // bell
			Muzzle = 11.f;
			Tube(S[Metal], Bore, Along(5.f), 1.9f, 2.f, 22);
			Tube(S[Metal], Along(5.f), Along(Muzzle), 2.f, 5.4f, 28, false);
			Disc(S[Dark], Along(6.6f), FVector::ForwardVector, 0, 2.7f, .4f, 26);
			Torus(S[Shell], Along(Muzzle), FVector::ForwardVector, 5.3f, .55f, 32, 8);
			break;
		case 3: // heavy
			Muzzle = 16.f;
			Tube(S[Dark], Bore, Along(Muzzle), 2.9f, 2.9f, 8);
			for (int32 I = 0; I < 6; ++I) Disc(S[Metal], Along(2.f + I * 2.1f), FVector::ForwardVector, 0, 3.7f, .7f, 24);
			Slab(Metal, Along(Muzzle - 1.f) + FVector(0, 0, 3.f), { 1.4f, 1.f, .8f });
			break;
		default:
			Muzzle = 13.f;
			Tube(S[Metal], Bore, Along(Muzzle), 1.7f, 1.6f, 20);
			Torus(S[Dark], Along(5.f), FVector::ForwardVector, 1.9f, .5f, 20, 6);
			break;
		}
		Torus(S[Light], Along(Muzzle), FVector::ForwardVector, MRDrive::PartOf(Code, 0) == 2 ? 4.2f : 1.5f, .35f, 26, 7);
		switch (MRDrive::PartOf(Code, 1))
		{
		case 1: // light
			Tube(S[Light], { 9.f, 0, 1.4f }, { 14.f, 0, 1.4f }, 1.f, 1.f, 14);
			Slab(Dark, { 11.5f, 0, .1f }, { 3.4f, 1.3f, .4f });
			break;
		case 2: // overcharge
			Tube(S[Light], { 6.f, 0, .2f }, { 15.f, 0, .2f }, 2.5f, 2.5f, 20);
			Helix(S[Metal], { 6.f, 0, .2f }, { 15.f, 0, .2f }, 3.1f, .35f, 6.f);
			for (const float X : { 5.6f, 15.4f }) Disc(S[Dark], { X, 0, .2f }, FVector::ForwardVector, 0, 3.4f, 1.f, 22);
			break;
		case 3: // rapid
			for (const float Side : { -1.f, 1.f }) { Tube(S[Light], { -2.f, Side * (Wide + 1.6f), 6.f }, { 11.f, Side * (Wide + 1.6f), 6.f }, 1.f, 1.f, 14); for (const float X : { -2.f, 4.5f, 11.f }) Torus(S[Dark], { X, Side * (Wide + 1.6f), 6.f }, FVector::ForwardVector, 1.2f, .4f, 16, 6); }
			break;
		default:
			Slab(Dark, { 10.f, 0, .8f }, { 4.f, 1.7f, 1.9f });
			Slab(Light, { 10.f, 0, -1.2f }, { 2.8f, 1.f, .25f });
			break;
		}
		switch (MRDrive::PartOf(Code, 2))
		{
		case 1: // splitter: three prongs past the muzzle
			for (int32 I = 0; I < 3; ++I)
			{
				const float A = I * 2.f * PI / 3.f; const FVector Out(0, FMath::Sin(A), FMath::Cos(A));
				PathTube(S[Metal], { Along(Muzzle - 3.f) + Out * 2.f, Along(Muzzle + 1.f) + Out * 4.f, Along(Muzzle + 5.f) + Out * 3.f }, .5f, 8);
				Ellipsoid(S[Light], Along(Muzzle + 5.4f) + Out * 2.9f, { .8f, .8f, .8f }, None, 10, 7);
			}
			break;
		case 2: // hunter: a scope
			Tube(S[Dark], { -2.f, 0, 13.4f }, { 9.f, 0, 13.4f }, 1.7f, 1.7f, 20);
			Tube(S[Dark], { 9.f, 0, 13.4f }, { 12.f, 0, 13.4f }, 1.7f, 2.4f, 20);
			Disc(S[Light], { 12.1f, 0, 13.4f }, FVector::ForwardVector, 0, 2.f, .3f, 20);
			for (const float X : { 0.f, 7.f }) Slab(Metal, { X, 0, 11.2f }, { .8f, .9f, 1.4f });
			break;
		case 3: // cryo: cold coils round the receiver
			for (int32 I = 0; I < 4; ++I) Torus(S[Light], { -1.f + I * 3.4f, 0, 6.f }, FVector::ForwardVector, Wide + 1.9f, .5f, 28, 7);
			PathTube(S[Metal], { { 9.2f, 0, 6.f + Wide + 1.9f }, { 13.f, 0, 12.f }, { Front, 0, 8.f } }, .5f, 8);
			break;
		default:
			Slab(Metal, { 0, 0, 10.6f }, { .5f, .35f, .8f });
			Slab(Metal, { 13.f, 0, 10.6f }, { .5f, .35f, .8f });
			break;
		}
		return Front + Muzzle;
	}
}

void AMRRideVehicle::BuildBlaster()
{
	const int32 Key = BlasterTool * 64 + BlasterCode;
	if (Blaster && BlasterKey == Key) return;
	BlasterKey = Key;
	FMRMeshSection S[MRBlaster::PartCount];
	BlasterLength = MRBlaster::Build(BlasterTool, BlasterCode, S);
	if (!Blaster)
	{
		Blaster = NewObject<UProceduralMeshComponent>(this);
		Blaster->SetupAttachment(BodyPivot);
		Blaster->SetUsingAbsoluteScale(true);
		Blaster->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Blaster->RegisterComponent();
	}
	Blaster->ClearAllMeshSections();
	for (int32 I = 0; I < MRBlaster::PartCount; ++I)
	{
		Blaster->CreateMeshSection_LinearColor(I, S[I].V, S[I].T, S[I].N, {}, {}, {}, false);
		auto* Mat = UMaterialInstanceDynamic::Create(SurfaceMaterial ? SurfaceMaterial.Get() : BaseMaterial.Get(), this);
		const FLinearColor Colours[] = { MRBlaster::Paint[BlasterTool], FLinearColor(.018f, .018f, .02f), FLinearColor(.55f, .56f, .6f), MRBlaster::Glow[BlasterTool] };
		const float Metal[] = { .4f, .1f, 1.f, 0.f }, Rough[] = { .35f, .55f, .28f, .2f };
		Mat->SetVectorParameterValue(TEXT("Color"), Colours[I]);
		Mat->SetScalarParameterValue(TEXT("Metallic"), Metal[I]);
		Mat->SetScalarParameterValue(TEXT("Roughness"), Rough[I]);
		Mat->SetScalarParameterValue(TEXT("Emissive"), I == MRBlaster::Light ? 4.f : 0.f);
		Blaster->SetMaterial(I, Mat);
	}
}
