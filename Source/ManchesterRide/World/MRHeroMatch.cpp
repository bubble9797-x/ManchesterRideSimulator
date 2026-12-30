#include "World/MRHeroMatch.h"

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Net/MRServerClient.h"
#include "World/MRFighter.h"
#include "World/MRGeoWorld.h"

void AMRHeroMatch::EndPlay(const EEndPlayReason::Type Reason)
{
	if (Net.IsValid()) Net->LeaveFight();
	for (AMRFighter* F : Fighters) if (F) F->Destroy();
	if (Camera) Camera->Destroy();
	Super::EndPlay(Reason);
}

bool AMRHeroMatch::FindSpot(const FVector& Near, float Least, float Most, FVector& Out) const
{
	FCollisionQueryParams Query(SCENE_QUERY_STAT(MRHeroSpot), false, this);
	for (int32 I = 0; I < 40; ++I)
	{
		const float A = FMath::FRandRange(0.f, 2.f * PI), R = FMath::FRandRange(Least, Most);
		const FVector2D P(Near.X + FMath::Cos(A) * R, Near.Y + FMath::Sin(A) * R);
		float Z = 0.f;
		if (!AMRGeoWorld::GetGroundHeight(P.X, P.Y, Z)) Z = float(Near.Z);
		FHitResult Hit;
		// Open to the sky, so nobody starts inside a building or under a bridge.
		if (!GetWorld()->LineTraceSingleByChannel(Hit, FVector(P, Z + 20000.), FVector(P, Z - 200.), ECC_Visibility, Query)) continue;
		if (Hit.ImpactNormal.Z < .85 || FMath::Abs(Hit.ImpactPoint.Z - Z) > 70.) continue;
		if (GetWorld()->OverlapBlockingTestByChannel(Hit.ImpactPoint + FVector(0, 0, 110), FQuat::Identity, ECC_Pawn, FCollisionShape::MakeCapsule(45.f, 80.f), Query)) continue;
		Out = Hit.ImpactPoint;
		return true;
	}
	return false;
}

bool AMRHeroMatch::Begin(int32 HeroId, const FVector& Around, float Yaw, UMRServerClient* Server)
{
	Home = Around;
	bOnline = Server != nullptr;
	const bool bVillain = MRHero::Hero(HeroId).Villain;
	TArray<int32> Own, Other;
	for (int32 I = 0; I < MRHero::Count; ++I)
		if (I != HeroId) (MRHero::Hero(I).Villain == bVillain ? Own : Other).Add(I);
	auto Take = [](TArray<int32>& From) { const int32 At = FMath::RandRange(0, From.Num() - 1), Id = From[At]; From.RemoveAt(At); return Id; };
	TArray<int32> Cast = { HeroId };
	while (!Server && Cast.Num() < MRHero::TeamSize) Cast.Add(Take(Own));
	while (!Server && Cast.Num() < 2 * MRHero::TeamSize) Cast.Add(Take(Other));

	FActorSpawnParameters Spawn;
	Spawn.ObjectFlags |= RF_Transient;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	for (int32 I = 0; I < Cast.Num(); ++I)
	{
		FVector Spot;
		const bool bEnemy = I >= MRHero::TeamSize;
		if (!FindSpot(Home, bEnemy ? 2200.f : I ? 250.f : 0.f, bEnemy ? 4200.f : 900.f, Spot)) Spot = Home + FVector(I * 130., 0, 0);
		auto* F = GetWorld()->SpawnActor<AMRFighter>(Spot + FVector(0, 0, AMRFighter::Middle + 3.f), FRotator(0, Yaw, 0), Spawn);
		if (!F) return false;
		F->MakeHero(Cast[I]);
		F->Aim = FRotator(0, Yaw, 0);
		Fighters.Add(F);
		Brains.AddDefaulted();
	}
	Camera = GetWorld()->SpawnActor<ACameraActor>(Home + FVector(0, 0, 300), FRotator(-10, Yaw, 0), Spawn);
	if (!Camera) return false;
	Camera->GetCameraComponent()->bConstrainAspectRatio = false;
	Camera->GetCameraComponent()->SetFieldOfView(88.f);
	if (Server) JoinOnline(Server);
	return true;
}

void AMRHeroMatch::Restart()
{
	Match = MRHero::FMatch();
	News.Reset();
	Defeats = Falls = 0;
	if (GetPlayer()) Home = GetPlayer()->GetActorLocation();
	if (bOnline) Company(Home);
	for (int32 I = 0; I < (bOnline ? 1 : Fighters.Num()); ++I)
	{
		FVector Spot;
		const bool bEnemy = I >= MRHero::TeamSize;
		if (!FindSpot(Home, bEnemy ? 2200.f : 0.f, bEnemy ? 4200.f : 900.f, Spot)) Spot = Fighters[I]->GetActorLocation() - FVector(0, 0, AMRFighter::Middle);
		Brains[I] = FBrain();
		Fighters[I]->Rise(Spot, Fighters[I]->GetActorRotation().Yaw);
	}
}

void AMRHeroMatch::Step(float Dt)
{
	Match.Clock += Dt;
	if (bOnline) SyncOnline(Dt);
	if (GetPlayer() && !GetPlayer()->IsDown()) Home = GetPlayer()->GetActorLocation(); // the fight follows the player
	for (int32 I = 0; I < (bOnline ? 1 : Fighters.Num()); ++I)
	{
		AMRFighter* F = Fighters[I];
		FBrain& B = Brains[I];
		if (!F) continue;
		if (F->IsDown())
		{
			if (!B.bCounted)
			{
				B.bCounted = true;
				B.Back = RespawnTime;
				if (bOnline)
				{
					const auto* Winner = Cast<AMRFighter>(F->LastHitBy.Get());
					++Falls;
					if (Net.IsValid()) Net->SendFightDown(Winner ? Winner->NetId : 0);
					continue;
				}
				Match.Down(F->GetHero().Villain);
				const auto* By = Cast<AMRFighter>(F->LastHitBy.Get());
				if (I == 0) ++Falls;
				if (By && By == GetPlayer() && I != 0) ++Defeats;
				News.Add({ By && By->IsHero() ? FString(UTF8_TO_TCHAR(By->GetHero().Name)) : FString(), FString(UTF8_TO_TCHAR(F->GetHero().Name)), F->GetHero().Villain, GetWorld()->GetTimeSeconds() });
				if (News.Num() > 5) News.RemoveAt(0);
			}
			B.Back -= Dt;
			FVector Spot;
			if (bOnline) Company(Home);
			if (B.Back <= 0.f && !Match.Over() && FindSpot(Home, 1500.f, 3800.f, Spot))
			{
				B = FBrain();
				F->Rise(Spot, float((Home - Spot).Rotation().Yaw));
			}
			continue;
		}
		// Off the edge of the built map, or left far behind: back into the fight.
		float Z = 0.f;
		const FVector At = F->GetActorLocation();
		const bool bLost = (AMRGeoWorld::GetGroundHeight(At.X, At.Y, Z) && At.Z < Z - 600.f) || (I && FVector::DistSquared2D(At, Home) > FMath::Square(14000.));
		FVector Spot;
		if (bLost && FindSpot(I ? Home : At, 1200.f, 3600.f, Spot))
		{
			const MRHero::FState Kept = F->State;
			F->Rise(Spot, F->GetActorRotation().Yaw);
			F->State = Kept;
		}
		if (I) Control(I, Dt);
	}
}

void AMRHeroMatch::Control(int32 Index, float Dt)
{
	AMRFighter* F = Fighters[Index];
	FBrain& B = Brains[Index];
	F->bFaceAim = true;
	if (Match.Over()) { F->Want = FVector::ZeroVector; F->bArmed = false; F->SetFlying(false); return; }
	const FVector Here = F->GetChest();
	const auto& H = F->GetHero();
	FCollisionQueryParams Query(SCENE_QUERY_STAT(MRHeroSight), false, this);
	auto Sees = [&](const AMRFighter* T)
	{
		FHitResult Wall;
		return !GetWorld()->LineTraceSingleByChannel(Wall, Here, T->GetChest(), ECC_Visibility, Query) || FVector::DistSquared(Wall.ImpactPoint, T->GetChest()) < 900.;
	};
	B.Think -= Dt;
	B.Wait -= Dt;
	if (B.Think <= 0.f || !B.Target.IsValid() || B.Target->IsDown())
	{
		B.Think = FMath::FRandRange(.7f, 1.5f);
		B.Side = FMath::RandBool() ? 1.f : -1.f;
		B.Error = FRotator(FMath::FRandRange(-1.6f, 1.6f), FMath::FRandRange(-2.4f, 2.4f), 0.f); // nobody aims perfectly
		B.Target = nullptr;
		double Best = 1e18;
		for (AMRFighter* T : Fighters)
		{
			if (!T || T->IsDown() || T->GetSide() == F->GetSide()) continue;
			double Score = FVector::Dist(T->GetChest(), Here) * (Sees(T) ? 1. : 1.8);
			if (T == F->LastHitBy.Get()) Score *= .7; // hits back
			if (Score < Best) { Best = Score; B.Target = T; }
		}
	}
	AMRFighter* T = B.Target.Get();
	if (!T) { F->Want = FVector::ZeroVector; F->bArmed = false; return; }
	const FVector To = T->GetChest() - Here;
	const float Far = float(To.Size()) / 100.f, Keep = MRHero::KeepAway(H);
	F->Aim = To.Rotation() + B.Error * FMath::Clamp(Far / 12.f, .3f, 1.f);
	F->Aim.Roll = 0.f;
	const bool bSight = Sees(T);
	const FVector Flat = To.GetSafeNormal2D(), Across = FVector(-Flat.Y, Flat.X, 0) * B.Side;
	FVector Go = Far > Keep * 1.25f || !bSight ? Flat + Across * .25 : Far < Keep * .55f && H.Powers[0].Kind != MRHero::EKind::Swing ? -Flat * .8 + Across * .5 : Across * .7;
	F->bSprint = Far > Keep * 1.8f || !bSight;
	// Round corners and over walls.
	FHitResult Ahead;
	if (!Go.IsNearlyZero() && GetWorld()->LineTraceSingleByChannel(Ahead, Here, Here + Go.GetSafeNormal() * 260., ECC_Visibility, Query))
	{
		B.Stuck += Dt;
		Go = FVector::VectorPlaneProject(Go, FVector(Ahead.Normal.X, Ahead.Normal.Y, 0.).GetSafeNormal()).GetSafeNormal2D() + Across * .35;
		if (F->IsGrounded() && B.Stuck > .5f) { F->Jump(); B.Stuck = 0.f; }
	}
	else B.Stuck = FMath::Max(0.f, B.Stuck - Dt);
	if (H.Fly > 0.f)
	{
		const bool bUp = T->IsFlying() || Far > 34.f || !bSight;
		if (bUp && !F->IsFlying()) F->SetFlying(true);
		if (F->IsFlying())
		{
			const double Height = bSight ? (T->IsFlying() ? To.Z : bUp ? To.Z + 500. : -400.) : 900.;
			Go.Z = FMath::Clamp(Height / 500., -.8, .8);
		}
	}
	F->Want = Go.GetClampedToMaxSize(1.);
	F->bArmed = bSight && H.Powers[0].Kind != MRHero::EKind::Swing;
	if (B.Wait > 0.f) return;
	int32 Close = 0;
	for (const AMRFighter* O : Fighters) Close += O && !O->IsDown() && O->GetSide() != F->GetSide() && FVector::Dist(O->GetChest(), Here) < 1000.;
	const int32 Power = MRHero::Choose(H, F->State, Far, Close);
	if (Power < 0 || (!bSight && H.Powers[Power].Kind != MRHero::EKind::Guard)) return;
	const auto Kind = H.Powers[Power].Kind;
	if (Kind == MRHero::EKind::Bomb) F->Aim = (T->GetActorLocation() - FVector(0, 0, 60) - (Here + FVector(0, 0, 18))).Rotation() + B.Error;
	if (F->UsePower(Power)) B.Wait = FMath::FRandRange(.12f, .5f);
}

void AMRHeroMatch::View(float Dt, const FRotator& Look)
{
	AMRFighter* P = GetPlayer();
	if (!P || !Camera) return;
	const FVector Way = Look.Vector(), Right = FRotationMatrix(FRotator(0, Look.Yaw, 0)).GetUnitAxis(EAxis::Y);
	const FVector Pivot = (P->IsDown() ? P->GetChest() : P->GetActorLocation() + FVector(0, 0, 55)) + FVector(0, 0, 25);
	const FVector Want = Pivot + Right * (P->IsDown() ? 0. : 62.) - Way * (P->IsDown() ? 520. : 360.);
	FCollisionQueryParams Query(SCENE_QUERY_STAT(MRHeroCamera), false, this);
	FHitResult Hit;
	const float Full = float(FVector::Dist(Pivot, Want));
	const bool bBlocked = GetWorld()->SweepSingleByChannel(Hit, Pivot, Want, FQuat::Identity, ECC_Visibility, FCollisionShape::MakeSphere(14.f), Query);
	const float Room = bBlocked ? Hit.Time * Full : Full;
	Boom = Room < Boom ? Room : FMath::FInterpTo(Boom, Room, Dt, 7.f);
	const FVector Eye = Pivot + (Want - Pivot).GetSafeNormal() * Boom;
	Camera->SetActorLocationAndRotation(Eye, Look);
	auto* Lens = Camera->GetCameraComponent();
	Lens->SetFieldOfView(FMath::FInterpTo(Lens->FieldOfView, 84.f + FMath::Min(P->GetPace(), 24.f) * .7f, Dt, 4.f));

	// The point under the sight: an opponent near its line, or the first solid thing.
	double Reach = 12000.;
	if (GetWorld()->LineTraceSingleByChannel(Hit, Eye, Eye + Way * Reach, ECC_Visibility, Query)) Reach = Hit.Distance;
	for (const AMRFighter* F : Fighters)
	{
		if (!F || F == P || F->IsDown() || F->GetSide() == P->GetSide()) continue;
		const FVector To = F->GetChest() - Eye;
		const double Along = FVector::DotProduct(To, Way);
		if (Along > Boom && Along < Reach && (To - Way * Along).Size() < 60. + Along * .012) Reach = Along;
	}
	AimPoint = Eye + Way * FMath::Max(Reach, Boom + 150.);
	if (!P->IsDown()) P->Aim = (AimPoint - (P->GetChest() + FVector(0, 0, 18))).Rotation();
}
