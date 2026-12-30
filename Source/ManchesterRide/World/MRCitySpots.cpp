#include "World/MRCitySpots.h"
#include "World/MRGeoWorld.h"
#include "Vehicles/MRVehicleMeshBuilder.h"
#include "Components/TextRenderComponent.h"
#include "Engine/Texture2D.h"
#include "ImageUtils.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/Paths.h"
#include "ProceduralMeshComponent.h"
#include "UObject/ConstructorHelpers.h"

AMRCitySpots::AMRCitySpots()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickInterval = 0.5f;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> SurfaceFinder(TEXT("/Game/MR/Materials/M_MRSurface.M_MRSurface"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> PictureFinder(TEXT("/Game/MR/Materials/M_MRPicture.M_MRPicture"));
	Surface = SurfaceFinder.Object;
	Picture = PictureFinder.Object;
}

FVector2D AMRCitySpots::MemorialAt() { return FVector2D(53900., -19300.); } // the lawn in Piccadilly Gardens

void AMRCitySpots::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const AMRGeoWorld* Geo = AMRGeoWorld::Find(this);
	const FVector2D At = MemorialAt();
	float Ground = 0.f;
	if (!Geo || !AMRGeoWorld::GetGroundHeight(At.X, At.Y, Ground) || !Geo->IsGroundReadyAt(FVector(At, Ground))) return;
	if (!bMemorial) BuildMemorial(Ground);
	// Walls come after the ground, so keep looking for a while.
	if (!bPoster) bPoster = BuildPoster();
	if (bPoster || ++PosterTries > 240) SetActorTickEnabled(false);
}

UTextRenderComponent* AMRCitySpots::Letters(const FString& Text, const FVector& At, const FRotator& Facing, float Size, FColor Colour)
{
	auto* C = NewObject<UTextRenderComponent>(this);
	C->SetupAttachment(RootComponent);
	C->SetHorizontalAlignment(EHTA_Center);
	C->SetVerticalAlignment(EVRTA_TextCenter);
	C->SetTextRenderColor(Colour);
	C->SetWorldSize(Size);
	C->SetText(FText::FromString(Text));
	C->SetCastShadow(false);
	C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	C->RegisterComponent();
	C->SetWorldLocationAndRotation(At, Facing);
	return C;
}

void AMRCitySpots::BuildMemorial(float Ground)
{
	using namespace MRMeshKit;
	bMemorial = true;
	enum { Slabs, Granite, Gold, Leaves, Petals, Glow, Parts };
	FMRMeshSection S[Parts];
	const FVector C(MemorialAt(), Ground);
	const FVector Up = FVector::UpVector;
	// A round stone terrace with two steps, sunk so a slope never shows a gap.
	Disc(S[Slabs], C - Up * 26.f, Up, 0.f, 420.f, 80.f, 48);
	Disc(S[Slabs], C - Up * 5.f, Up, 0.f, 330.f, 68.f, 48);
	const float Top = 29.f;
	Disc(S[Gold], C + Up * (Top + 0.4f), Up, 292.f, 304.f, 1.4f, 64);
	// The stone, facing west towards the path across the gardens.
	Box(S[Granite], C + Up * (Top + 22.f), FQuat::Identity, FVector(62.f, 118.f, 22.f));
	Box(S[Granite], C + Up * (Top + 172.f), FQuat::Identity, FVector(24.f, 92.f, 130.f));
	Box(S[Gold], C + FVector(0, 0, Top + 303.f), FQuat::Identity, FVector(27.f, 96.f, 2.5f));
	// A crown resting on top: a band, eight points and a small ball on each.
	const FVector Crown = C + Up * (Top + 306.f);
	Tube(S[Gold], Crown, Crown + Up * 24.f, 40.f, 43.f, 40, false);
	Tube(S[Gold], Crown + Up * 24.f, Crown, 40.f, 37.f, 40, false);
	Torus(S[Gold], Crown + Up * 3.f, Up, 40.f, 3.2f, 48, 10);
	Torus(S[Gold], Crown + Up * 24.f, Up, 43.f, 2.6f, 48, 10);
	for (int32 k = 0; k < 8; ++k)
	{
		const float A = 2.f * PI * k / 8.f;
		const FVector Out(FMath::Cos(A), FMath::Sin(A), 0.f), Foot = Crown + Out * 43.f + Up * 23.f, Tip = Crown + Out * 49.f + Up * 58.f;
		Tube(S[Gold], Foot, Tip, 9.f, 1.6f, 10, true);
		Ellipsoid(S[Gold], Tip + Up * 3.f, FVector(4.6f), FQuat::Identity, 14, 8);
		Ellipsoid(S[k % 2 ? Petals : Glow], Crown + Out * 42.f + Up * 13.f, FVector(3.6f, 3.6f, 4.8f), FQuat::Identity, 10, 6);
	}
	// Flower beds either side, and four low lamps.
	for (const float Side : { -1.f, 1.f })
	{
		const FVector Bed = C + FVector(0.f, Side * 205.f, Top);
		Box(S[Granite], Bed + Up * 14.f, FQuat::Identity, FVector(58.f, 60.f, 14.f));
		for (int32 k = 0; k < 46; ++k)
		{
			const float U = FMath::Frac(k * 0.618034f), W = FMath::Frac(k * 0.7548777f), H = 13.f + 11.f * FMath::Frac(k * 0.5698403f);
			const FVector P = Bed + FVector((U - .5f) * 100.f, (W - .5f) * 104.f, 28.f);
			Tube(S[Leaves], P, P + Up * H, 1.f, .7f, 5, false);
			Ellipsoid(S[Leaves], P + Up * 3.f, FVector(6.f, 6.f, 4.f), FQuat::Identity, 7, 4);
			for (int32 Petal = 0; Petal < 5; ++Petal)
			{
				const float A = 2.f * PI * Petal / 5.f;
				Ellipsoid(S[Petals], P + FVector(FMath::Cos(A) * 2.6f, FMath::Sin(A) * 2.6f, H), FVector(2.3f, 2.3f, 1.2f), FQuat::Identity, 6, 4);
			}
			Ellipsoid(S[Gold], P + Up * (H + .8f), FVector(1.4f), FQuat::Identity, 6, 4);
		}
	}
	for (int32 k = 0; k < 4; ++k)
	{
		const float A = PI * .25f + PI * .5f * k;
		const FVector P = C + FVector(FMath::Cos(A), FMath::Sin(A), 0.f) * 268.f + Up * Top;
		Tube(S[Granite], P, P + Up * 46.f, 9.f, 8.f, 14, true);
		Tube(S[Glow], P + Up * 46.f, P + Up * 56.f, 7.f, 7.f, 14, true);
	}
	auto* Mesh = NewObject<UProceduralMeshComponent>(this);
	Mesh->SetupAttachment(RootComponent);
	Mesh->bUseAsyncCooking = true;
	Mesh->SetCollisionProfileName(TEXT("BlockAll"));
	Mesh->RegisterComponent();
	struct FLook { FLinearColor Colour; float Metal, Rough, Shine; };
	const FLook Looks[Parts] = {
		{ FLinearColor(.36f, .35f, .33f), 0.f, .8f, 0.f }, { FLinearColor(.035f, .037f, .045f), 0.f, .22f, 0.f },
		{ FLinearColor(1.f, .62f, .12f), 1.f, .22f, .06f }, { FLinearColor(.05f, .16f, .03f), 0.f, .8f, 0.f },
		{ FLinearColor(.95f, .22f, .42f), 0.f, .55f, .04f }, { FLinearColor(1.f, .78f, .42f), 0.f, .4f, 3.f } };
	for (int32 k = 0; k < Parts; ++k)
	{
		Mesh->CreateMeshSection_LinearColor(k, S[k].V, S[k].T, S[k].N, {}, {}, {}, k == Slabs || k == Granite);
		if (!Surface) continue;
		auto* Mat = UMaterialInstanceDynamic::Create(Surface, this);
		Mat->SetVectorParameterValue(TEXT("Color"), Looks[k].Colour);
		Mat->SetScalarParameterValue(TEXT("Metallic"), Looks[k].Metal);
		Mat->SetScalarParameterValue(TEXT("Roughness"), Looks[k].Rough);
		Mat->SetScalarParameterValue(TEXT("Emissive"), Looks[k].Shine);
		Mesh->SetMaterial(k, Mat);
	}
	const FColor Ink(255, 205, 96);
	for (const float Side : { -1.f, 1.f }) // the same words on both faces
	{
		const FRotator Face(0.f, Side < 0.f ? 180.f : 0.f, 0.f);
		const FVector Wall = C + FVector(Side * 24.8f, 0.f, Top);
		Letters(TEXT("IN MEMORY OF"), Wall + Up * 268.f, Face, 13.f, Ink);
		Letters(TEXT("TECHNOBLADE"), Wall + Up * 236.f, Face, 25.f, Ink);
		Letters(TEXT("1999 - 2022"), Wall + Up * 206.f, Face, 16.f, Ink);
		Letters(TEXT("He made millions laugh,"), Wall + Up * 160.f, Face, 12.f, Ink);
		Letters(TEXT("and kept joking to the end."), Wall + Up * 143.f, Face, 12.f, Ink);
		Letters(TEXT("Never forgotten."), Wall + Up * 112.f, Face, 14.f, Ink);
		Letters(TEXT("From the riders of Manchester"), C + FVector(Side * 62.8f, 0.f, Top + 22.f), Face, 10.f, Ink);
	}
}

bool AMRCitySpots::BuildPoster()
{
	constexpr double HalfW = 260., HalfH = 390.;
	const FVector2D At = MemorialAt();
	float Ground = 0.f;
	AMRGeoWorld::GetGroundHeight(At.X, At.Y, Ground);
	const FVector From(At, Ground + 850.);
	FCollisionQueryParams Query(SCENE_QUERY_STAT(MRPoster), true, this);
	// The nearest flat wall around the gardens with room for the whole sheet.
	FHitResult Best;
	double BestDistance = 20000.;
	for (int32 k = 0; k < 72; ++k)
	{
		const double A = 2. * PI * k / 72.;
		const FVector Dir(FMath::Cos(A), FMath::Sin(A), 0.);
		FHitResult Hit;
		if (!GetWorld()->LineTraceSingleByChannel(Hit, From, From + Dir * BestDistance, ECC_Visibility, Query)) continue;
		if (FMath::Abs(Hit.ImpactNormal.Z) > .05 || (Hit.ImpactNormal | Dir) > -.55 || Hit.Distance < 2500.) continue;
		const FVector Side = FVector::CrossProduct(FVector::UpVector, Hit.ImpactNormal);
		bool bFlat = true;
		for (const FVector2D& Corner : { FVector2D(-1, -1), FVector2D(1, -1), FVector2D(-1, 1), FVector2D(1, 1), FVector2D(-1, 0), FVector2D(1, 0) })
		{
			const FVector P = Hit.ImpactPoint + Side * (Corner.X * HalfW * 1.1) + FVector(0, 0, Corner.Y * HalfH * 1.05);
			FHitResult Near;
			bFlat &= GetWorld()->LineTraceSingleByChannel(Near, P + Hit.ImpactNormal * 400., P - Hit.ImpactNormal * 60., ECC_Visibility, Query)
				&& FMath::Abs((Near.ImpactPoint - Hit.ImpactPoint) | Hit.ImpactNormal) < 35.;
		}
		if (!bFlat) continue;
		Best = Hit; BestDistance = Hit.Distance;
	}
	if (!Best.bBlockingHit) return false;
	if (!Poster) Poster = FImageUtils::ImportFileAsTexture2D(FPaths::Combine(FPaths::ProjectContentDir(), TEXT("Brand"), TEXT("Poster.png")));
	if (!Poster || !Picture) return false;

	const FVector N = Best.ImpactNormal.GetSafeNormal2D(), Side = FVector::CrossProduct(FVector::UpVector, N), C = Best.ImpactPoint + N * 38.;
	auto* Mesh = NewObject<UProceduralMeshComponent>(this);
	Mesh->SetupAttachment(RootComponent);
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->RegisterComponent();
	const FVector Up(0, 0, HalfH), Out = Side * HalfW;
	// Seen from in front, Side points to the viewer's left.
	const TArray<FVector> V{ C + Out + Up, C - Out + Up, C - Out - Up, C + Out - Up };
	Mesh->CreateMeshSection_LinearColor(0, V, { 0, 1, 2, 0, 2, 3 }, { N, N, N, N }, { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 } }, {}, {}, false);
	auto* Mat = UMaterialInstanceDynamic::Create(Picture, this);
	Mat->SetTextureParameterValue(TEXT("Picture"), Poster);
	Mat->SetScalarParameterValue(TEXT("Glow"), .55f);
	Mesh->SetMaterial(0, Mat);
	FMRMeshSection Frame;
	const FQuat Q = FRotationMatrix::MakeFromXZ(N, FVector::UpVector).ToQuat();
	MRMeshKit::Box(Frame, C - N * 20., Q, FVector(18., HalfW + 14., HalfH + 14.));
	Mesh->CreateMeshSection_LinearColor(1, Frame.V, Frame.T, Frame.N, {}, {}, {}, false);
	if (Surface)
	{
		auto* Metal = UMaterialInstanceDynamic::Create(Surface, this);
		Metal->SetVectorParameterValue(TEXT("Color"), FLinearColor(.02f, .022f, .026f));
		Metal->SetScalarParameterValue(TEXT("Roughness"), .4f);
		Mesh->SetMaterial(1, Metal);
	}
	View = FTransform((-N).Rotation(), C + N * 1600.);
	double Lat = 53.47936 - C.Y / 11125000., Lon = -2.24484 + C.X / 6625000.;
	UE_LOG(LogTemp, Display, TEXT("Poster on the wall at %.5f,%.5f facing %.0f"), Lat, Lon, N.Rotation().Yaw);
	return true;
}
