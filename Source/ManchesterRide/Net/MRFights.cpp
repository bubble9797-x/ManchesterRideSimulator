// Heroes & Villains between riders on a player server (Server/fights.go). Each game moves its own fighter and decides
// when it falls; the server passes on poses, powers and hits, and keeps the score.
#include "Net/MRServerClient.h"

using namespace MRNet;

namespace MRFightWire
{
	static void Vec(FWriter& W, const FVector& V) { W.F32(float(V.X)); W.F32(float(V.Y)); W.F32(float(V.Z)); }
	static FVector Vec(FReader& R) { const float X = R.F32(), Y = R.F32(), Z = R.F32(); return FVector(X, Y, Z); }
	static uint16 Yaw(float Deg) { return uint16(FMath::RoundToInt(FRotator::ClampAxis(Deg) * (65536.f / 360.f)) & 0xFFFF); }
	static int16 Small(double V) { return int16(FMath::Clamp(FMath::RoundToInt(V), -32767, 32767)); }
	static bool Sane(const FVector& V) { return !V.ContainsNaN() && V.GetAbsMax() < 2e8; }
}

void UMRServerClient::EnterFight(int32 HeroId)
{
	if (!MayFight()) return;
	FWriter W; W.U8(CFight); W.U8(FightEnter); W.U8(uint8(HeroId));
	Link->SendReliable(W.B);
	FightEvents.Reset();
}

void UMRServerClient::LeaveFight()
{
	FightEvents.Reset();
	if (!IsOnline()) return;
	FWriter W; W.U8(CFight); W.U8(FightQuit);
	Link->SendReliable(W.B);
}

void UMRServerClient::SendFightPose(const FMRFightPose& P)
{
	if (!MayFight()) return;
	FWriter W; W.U8(CFight); W.U8(FightPose);
	MRFightWire::Vec(W, P.At);
	W.U16(MRFightWire::Yaw(P.Yaw)); W.U16(uint16(MRFightWire::Small(P.Pitch * 300.f)));
	for (const double V : { P.Velocity.X, P.Velocity.Y, P.Velocity.Z }) W.U16(uint16(MRFightWire::Small(V)));
	W.U8(P.Flags); W.U8(P.Health);
	Link->SendUnreliable(W.B);
}

void UMRServerClient::SendFightPower(int32 Power, const FVector& At, const FRotator& Aim)
{
	if (!MayFight()) return;
	FWriter W; W.U8(CFight); W.U8(FightPower); W.U8(uint8(Power));
	MRFightWire::Vec(W, At);
	W.U16(MRFightWire::Yaw(float(Aim.Yaw))); W.U16(uint16(MRFightWire::Small(Aim.Pitch * 300.)));
	Link->SendReliable(W.B);
}

void UMRServerClient::SendFightHit(uint16 Target, float Damage, const FVector& Point, const FVector& Push)
{
	if (!MayFight()) return;
	FWriter W; W.U8(CFight); W.U8(FightHit); W.U16(Target); W.F32(Damage);
	MRFightWire::Vec(W, Point); MRFightWire::Vec(W, Push);
	Link->SendReliable(W.B);
}

void UMRServerClient::SendFightDown(uint16 By)
{
	if (!MayFight()) return;
	FWriter W; W.U8(CFight); W.U8(FightDown); W.U16(By);
	Link->SendReliable(W.B);
}

void UMRServerClient::HandleFight(FReader& R)
{
	auto Tell = [this](FMRFightEvent&& E) { if (FightEvents.Num() < 400) FightEvents.Add(MoveTemp(E)); };
	switch (R.U8())
	{
	case FightWho:
	{
		const uint16 Id = R.U16();
		const uint8 Hero = R.U8();
		const FVector At = MRFightWire::Vec(R);
		FMRServerRider* Rd = Riders.Find(Id);
		if (R.bBad || !Rd || !MRFightWire::Sane(At)) break;
		Rd->HeroId = Hero == 255 ? -1 : int32(Hero);
		Rd->Fight = FMRFightPose();
		Rd->Fight.At = At;
		Rd->bFightPose = false;
		break;
	}
	case FightPoses:
		for (int32 N = R.U8(); N > 0; --N)
		{
			const uint16 Id = R.U16();
			FMRFightPose P;
			P.At = MRFightWire::Vec(R);
			P.Yaw = R.U16() * (360.f / 65536.f); P.Pitch = int16(R.U16()) / 300.f;
			const int16 X = int16(R.U16()), Y = int16(R.U16()), Z = int16(R.U16());
			P.Velocity = FVector(X, Y, Z);
			P.Flags = R.U8(); P.Health = R.U8();
			if (R.bBad) break;
			if (FMRServerRider* Rd = Riders.Find(Id); Rd && Rd->HeroId >= 0 && MRFightWire::Sane(P.At)) { P.Serial = Rd->Fight.Serial + 1; Rd->Fight = P; Rd->bFightPose = true; }
		}
		break;
	case FightPowers:
	{
		FMRFightEvent E;
		E.Kind = FMRFightEvent::EKind::Power;
		E.Who = R.U16(); E.Power = R.U8(); E.At = MRFightWire::Vec(R);
		E.Aim.Yaw = R.U16() * (360. / 65536.); E.Aim.Pitch = int16(R.U16()) / 300.;
		if (!R.bBad && MRFightWire::Sane(E.At)) Tell(MoveTemp(E));
		break;
	}
	case FightHits:
	{
		FMRFightEvent E;
		E.Kind = FMRFightEvent::EKind::Hit;
		E.By = R.U16(); E.Damage = R.F32(); E.At = MRFightWire::Vec(R); E.Push = MRFightWire::Vec(R);
		if (!R.bBad && MRFightWire::Sane(E.At) && MRFightWire::Sane(E.Push) && FMath::IsFinite(E.Damage)) Tell(MoveTemp(E));
		break;
	}
	case FightFell:
	{
		FMRFightEvent E;
		E.Kind = FMRFightEvent::EKind::Fell;
		E.Who = R.U16(); E.By = R.U16();
		if (!R.bBad) Tell(MoveTemp(E));
		break;
	}
	case FightScores:
	{
		const uint8 A = R.U8(), B = R.U8(), Fresh = R.U8();
		if (R.bBad) break;
		FightScore[0] = A; FightScore[1] = B;
		if (Fresh) { FMRFightEvent E; E.Kind = FMRFightEvent::EKind::NewMatch; Tell(MoveTemp(E)); }
		break;
	}
	default: break;
	}
}
