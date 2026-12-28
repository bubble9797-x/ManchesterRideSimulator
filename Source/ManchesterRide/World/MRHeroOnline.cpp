// The online side of a match: other riders' fighters follow what the server says, yours tells the server what it does.
#include "World/MRHeroMatch.h"

#include "Net/MRServerClient.h"
#include "World/MRFighter.h"

void AMRHeroMatch::JoinOnline(UMRServerClient* Client)
{
	Net = Client;
	AMRFighter* Me = GetPlayer();
	if (!Client || !Me) return;
	Client->EnterFight(Me->GetHeroId());
	Me->OnPower = [this](int32 Power) { if (Net.IsValid() && GetPlayer()) Net->SendFightPower(Power, GetPlayer()->GetActorLocation(), GetPlayer()->Aim); };
	SyncOnline(0.f);
}

AMRFighter* AMRHeroMatch::Find(uint16 Id) const
{
	for (AMRFighter* F : Fighters) if (F && F->bRemote && F->NetId == Id) return F;
	return nullptr;
}

/** Somebody to stand near: a rider on the other side if there is one, else anyone. */
bool AMRHeroMatch::Company(FVector& Out) const
{
	const AMRFighter* Best = nullptr;
	for (const AMRFighter* F : Fighters)
		if (F && F->bRemote && (!Best || (Best->GetSide() == GetPlayer()->GetSide() && F->GetSide() != Best->GetSide()))) Best = F;
	if (Best) Out = Best->GetActorLocation();
	return Best != nullptr;
}

void AMRHeroMatch::SyncOnline(float Dt)
{
	UMRServerClient* SC = Net.Get();
	AMRFighter* Me = GetPlayer();
	if (!SC || !Me) return;
	const auto& Riders = SC->GetRiders();

	// Who is here
	for (int32 I = Fighters.Num() - 1; I > 0; --I)
	{
		const FMRServerRider* R = Fighters[I] ? Riders.Find(Fighters[I]->NetId) : nullptr;
		if (R && R->HeroId == Fighters[I]->GetHeroId()) continue;
		if (Fighters[I]) Fighters[I]->Destroy();
		Fighters.RemoveAt(I);
		Brains.RemoveAt(I);
	}
	for (const auto& Pair : Riders)
	{
		const FMRServerRider& R = Pair.Value;
		if (R.HeroId < 0) continue;
		AMRFighter* F = Find(R.Id);
		if (!F)
		{
			FActorSpawnParameters Spawn;
			Spawn.ObjectFlags |= RF_Transient;
			Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			F = GetWorld()->SpawnActor<AMRFighter>(R.Fight.At, FRotator(0, R.Fight.Yaw, 0), Spawn);
			if (!F) continue;
			F->bRemote = true;
			F->NetId = R.Id;
			F->Label = R.Name;
			F->MakeHero(R.HeroId);
			F->OnStruck = [this, F](float Damage, const FVector& Point, const FVector& Push) { if (Net.IsValid()) Net->SendFightHit(F->NetId, Damage, Point, Push); };
			Fighters.Add(F);
			Brains.AddDefaulted();
			UE_LOG(LogTemp, Display, TEXT("Heroes: %s fights as %s"), *R.Name, UTF8_TO_TCHAR(F->GetHero().Name));
		}
		if (R.bFightPose) F->Follow(R.Fight);
	}

	// What happened
	for (const FMRFightEvent& E : SC->TakeFightEvents())
	{
		using EKind = FMRFightEvent::EKind;
		switch (E.Kind)
		{
		case EKind::Power:
			if (AMRFighter* F = Find(E.Who)) { F->Aim = E.Aim; F->UsePower(E.Power, true); }
			break;
		case EKind::Hit:
			if (AMRFighter* By = Find(E.By); By && !Me->IsDown() && !Match.Over())
			{
				Me->LastHitBy = By;
				Me->Hurt(E.Damage, E.At, E.Push);
			}
			break;
		case EKind::Fell:
		{
			const bool bMe = E.Who == SC->GetMyId();
			AMRFighter* Who = bMe ? Me : Find(E.Who);
			const AMRFighter* By = E.By == SC->GetMyId() ? Me : E.By ? Find(E.By) : nullptr;
			if (!Who) break;
			if (!bMe) Who->Fall(FVector(0, 0, 380) + (By ? (Who->GetChest() - By->GetChest()).GetSafeNormal2D() * 700. : FVector::ZeroVector), 1.f, Who->GetChest());
			if (By == Me && !bMe) ++Defeats;
			auto Name = [&](const AMRFighter* F) { return F == Me ? SC->GetMyName() : F->Label; };
			News.Add({ By ? Name(By) : FString(), Name(Who), Who->GetHero().Villain, GetWorld()->GetTimeSeconds() });
			if (News.Num() > 5) News.RemoveAt(0);
			break;
		}
		case EKind::NewMatch:
			Restart();
			break;
		}
	}
	Match.Score[0] = SC->GetFightScore(0);
	Match.Score[1] = SC->GetFightScore(1);

	// What you do
	NextPose -= Dt;
	if (NextPose > 0.f) return;
	NextPose = .05f;
	SC->SendFightPose(Me->GetPose());
}
