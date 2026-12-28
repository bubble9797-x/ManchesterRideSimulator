// Drive By between riders (Server/drive.go). This game says what it fired and whom that reached; the server decides
// what counts, owns everyone's shield and keeps the score.
#include "Net/MRServerClient.h"

using namespace MRNet;

void UMRServerClient::ForgetDrive()
{
	DriveEvents.Reset();
	MyDrive = FMRDriveRider();
	DrivePlace = 0;
	bDriveOver = false;
	DriveSlow = 0.f;
	for (auto& P : Riders) P.Value.Drive = FMRDriveRider();
}

void UMRServerClient::SendDriveShot(int32 Tool, int32 Parts, const FRotator& Aim, const TArray<uint16>& At)
{
	if (!InDriveBy()) return;
	FWriter W; W.U8(CFight); W.U8(DriveShot); W.U8(uint8(Tool)); W.U8(uint8(Parts));
	W.U16(uint16(FMath::RoundToInt(FRotator::ClampAxis(Aim.Yaw) * (65536. / 360.)) & 0xFFFF));
	W.U16(uint16(int16(FMath::RoundToInt(FMath::Clamp(FRotator::NormalizeAxis(Aim.Pitch), -90., 90.) * 300.))));
	const int32 Count = FMath::Min(At.Num(), 32);
	W.U8(uint8(Count));
	for (int32 I = 0; I < Count; ++I) W.U16(At[I]);
	Link->SendReliable(W.B);
}

void UMRServerClient::HandleDrive(FReader& R)
{
	auto Tell = [this](FMRDriveEvent&& E) { if (DriveEvents.Num() < 400) DriveEvents.Add(MoveTemp(E)); };
	auto Rider = [this](uint16 Id) -> FMRDriveRider* { if (Id == MyId) return &MyDrive; FMRServerRider* Rd = Riders.Find(Id); return Rd ? &Rd->Drive : nullptr; };
	switch (R.U8())
	{
	case DriveShots:
	{
		FMRDriveEvent E;
		E.Who = R.U16(); E.Tool = R.U8(); E.Parts = R.U8();
		E.Aim.Yaw = R.U16() * (360. / 65536.); E.Aim.Pitch = int16(R.U16()) / 300.;
		for (int32 N = R.U8(); N > 0 && !R.bBad; --N) E.Hits.Add(R.U16());
		if (!R.bBad) Tell(MoveTemp(E));
		break;
	}
	case DriveShield:
	{
		const uint16 Id = R.U16();
		const uint8 Shield = R.U8(), Slow = R.U8();
		R.U16(); // who did it: the shot already said so
		if (R.bBad) break;
		if (FMRDriveRider* D = Rider(Id)) { D->Shield = Shield; D->bDown = Shield == 0; }
		if (Id == MyId) DriveSlow = FMath::Max(DriveSlow, Slow * .1f);
		break;
	}
	case DriveFell:
	{
		FMRDriveEvent E;
		E.Kind = FMRDriveEvent::EKind::Fell;
		E.Who = R.U16(); E.By = R.U16();
		if (!R.bBad) Tell(MoveTemp(E));
		break;
	}
	case DriveTable:
	{
		const uint8 Flags = R.U8(), Place = R.U8();
		for (int32 N = R.U8(); N > 0; --N)
		{
			const uint16 Id = R.U16();
			const uint8 Beaten = R.U8(), Falls = R.U8();
			if (R.bBad) break;
			if (FMRDriveRider* D = Rider(Id)) { D->Beaten = Beaten; D->Falls = Falls; }
		}
		if (R.bBad) break;
		bDriveOver = (Flags & 2) != 0;
		DrivePlace = Place;
		if (Flags & 1) { FMRDriveEvent E; E.Kind = FMRDriveEvent::EKind::NewMatch; Tell(MoveTemp(E)); }
		break;
	}
	default: break;
	}
}