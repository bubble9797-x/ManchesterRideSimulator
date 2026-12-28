// Player servers: hosted from the game, running inside the Manchester server (Server/rooms.go), listed for everyone.
#include "Net/MRServerClient.h"

#include "ManchesterRide.h"
#include "World/MRWorldEnvironment.h"

using namespace MRNet;

namespace MRRoomText
{
	static std::string Out(const FString& S) { FTCHARToUTF8 C(*S); return std::string(C.Get(), C.Length()); }
	static FString In(const std::string& S) { FUTF8ToTCHAR C(S.data(), int32(S.size())); return FString(C.Length(), C.Get()); }
}

void UMRServerClient::AskForRooms()
{
	const double Now = FPlatformTime::Seconds();
	if (!HasRooms() || Now - RoomsAsked < 2.) return;
	RoomsAsked = Now;
	FWriter W; W.U8(CRoom); W.U8(RoomList);
	Link->SendReliable(W.B);
}

void UMRServerClient::HostRoom(const FString& Name, const FString& Password, int32 Most, uint8 Mode)
{
	if (!HasRooms())
	{
		// Hosting needs your account, so sign in first and open the server as soon as that is done.
		WantedRoom = FWantedRoom{ Name, Password, Most, Mode };
		if (!IsOnline() && !IsBusy()) Connect(EMRLoginMode::Saved, FString(), FString());
		return;
	}
	FWriter W; W.U8(CRoom); W.U8(RoomHost);
	W.Str(MRRoomText::Out(Name.TrimStartAndEnd().Left(32))); W.Str(MRRoomText::Out(Password.Left(32)));
	W.U16(uint16(FMath::Clamp(Most, 2, 64))); W.U8(Mode);
	Link->SendReliable(W.B);
	TriedPassword = Password.Left(32);
	MyRoomPassword = TriedPassword;
}

void UMRServerClient::JoinRoom(uint32 Id, const FString& Password)
{
	if (!HasRooms()) return;
	FWriter W; W.U8(CRoom); W.U8(RoomJoin); W.U32(Id); W.Str(MRRoomText::Out(Password.Left(32)));
	Link->SendReliable(W.B);
	TriedPassword = Password.Left(32);
}

void UMRServerClient::PlayOnline(uint8 Mode)
{
	if (IsOnline() && Room.Id && Room.Mode == Mode) return; // already playing it
	if (LacksRooms()) { Notices.Add(TEXT("The server needs an update before you can play this online.")); return; }
	if (!IsOnline() && !IsBusy() && HasSavedLogin()) Connect(EMRLoginMode::Saved, FString(), FString());
	WantedMode = Mode; // kept while you log in
	RoomsAsked = 0.; // look again, the list may be old
	AskForRooms();
}

void UMRServerClient::FindWantedPlace()
{
	if (const uint8 Mode = WantedMode)
	{
		WantedMode = 0;
		Back.Reset(); // you have chosen something else
		for (const FMRRoom& R : Rooms) if (R.bOwn && R.Mode == Mode) { JoinRoom(R.Id, FString()); return; }
		Notices.Add(TEXT("This server has no place for that yet. Find or host one in the server browser."));
		return;
	}
	if (!Back) return;
	// Back after a dropped connection. Ids start again when the relay restarts, names do not.
	const FBack Was = *Back;
	const FMRRoom* There = Rooms.FindByPredicate([&](const FMRRoom& R) { return R.Name == Was.Room.Name && R.Mode == Was.Room.Mode; });
	const bool bOpenAgain = !There && Was.Room.bMine && MyRoomPassword.IsSet();
	if (!There && !bOpenAgain && FPlatformTime::Seconds() < Was.Until) return; // ask again
	Back.Reset();
	if (There) JoinRoom(There->Id, Was.Password);
	else if (bOpenAgain) HostRoom(Was.Room.Name, FString(*MyRoomPassword), Was.Room.Max, Was.Room.Mode);
	else Notices.Add(FString::Printf(TEXT("%s has closed. You are on %s."), *Was.Room.Name, *ServerName));
}

void UMRServerClient::LeaveRoom()
{
	if (!HasRooms()) return;
	Back.Reset();
	FWriter W; W.U8(CRoom); W.U8(RoomLeave);
	Link->SendReliable(W.B);
}

void UMRServerClient::CloseRoom()
{
	if (!HasRooms()) return;
	Back.Reset(); MyRoomPassword.Reset();
	FWriter W; W.U8(CRoom); W.U8(RoomClose);
	Link->SendReliable(W.B);
}

void UMRServerClient::KickFromRoom(const FString& Name)
{
	if (!HasRooms()) return;
	FWriter W; W.U8(CRoom); W.U8(RoomKick); W.Str(MRRoomText::Out(Name));
	Link->SendReliable(W.B);
}

void UMRServerClient::SetRoomSky(int32 Weather, float Hours)
{
	if (!HasRooms() || !Room.bMine) return;
	FWriter W; W.U8(CRoom); W.U8(RoomSky); W.U8(uint8(int8(Weather))); W.F32(Hours);
	Link->SendReliable(W.B);
}

void UMRServerClient::ForgetRooms()
{
	RestoreSky();
	Rooms.Reset(); IncomingRooms.Reset();
	Room = FMRRoom();
	RoomPassword.Reset(); TriedPassword.Reset();
	bRoomsReady = bJustMoved = false;
	RoomsAsked = 0.;
	ForgetDrive();
	FightEvents.Reset();
	FightScore[0] = FightScore[1] = 0;
}

void UMRServerClient::RestoreSky()
{
	if (!SkyBefore.IsSet()) return;
	UWorld* World = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
	if (AMRWorldEnvironment* Env = World ? AMRWorldEnvironment::Get(World) : nullptr)
	{
		Env->SetWeather(SkyBefore->Weather, SkyBefore->bLocked);
		Env->SetTimeOfDay(SkyBefore->Hours);
	}
	SkyBefore.Reset();
}

void UMRServerClient::HandleRoom(FReader& R)
{
	switch (R.U8())
	{
	case RoomPage:
	{
		const uint8 Flags = R.U8();
		if (Flags & 1) IncomingRooms.Reset();
		for (int32 N = R.U8(); N > 0 && !R.bBad; --N)
		{
			FMRRoom E;
			E.Id = R.U32(); E.Name = MRRoomText::In(R.Str()); E.Host = MRRoomText::In(R.Str());
			E.Riders = R.U16(); E.Max = R.U16(); E.Mode = R.U8();
			const uint8 About = R.U8();
			E.bLocked = (About & 1) != 0; E.bMine = (About & 2) != 0; E.bOwn = (About & 4) != 0;
			if (!R.bBad) IncomingRooms.Add(MoveTemp(E));
		}
		if ((Flags & 2) && !R.bBad) { Rooms = MoveTemp(IncomingRooms); IncomingRooms.Reset(); FindWantedPlace(); }
		break;
	}
	case RoomHere:
	{
		FMRRoom Now;
		Now.Id = R.U32(); Now.Name = MRRoomText::In(R.Str()); Now.bMine = R.U8() != 0; Now.Max = R.U16(); Now.Mode = R.U8();
		if (R.bBad) break;
		const bool bFirst = !bRoomsReady, bMoved = !bFirst && Now.Id != Room.Id;
		if (!bFirst && (bMoved || Now.Mode != Room.Mode))
		{
			bJustMoved = true;
			FightEvents.Reset();
			FightScore[0] = FightScore[1] = 0;
			ForgetDrive();
			for (auto& P : Riders) P.Value.HeroId = -1;
		}
		if (bMoved)
		{
			UE_LOG(LogManchesterRide, Log, TEXT("Server: now on %s (%u)"), *Now.Name, Now.Id);
			if (!Room.Id)
			{
				UWorld* World = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
				if (const AMRWorldEnvironment* Env = World ? AMRWorldEnvironment::Get(World) : nullptr)
					SkyBefore = FSky{ Env->GetWeather(), Env->GetTimeOfDayHours(), !Env->Automatic() };
			}
			else if (!Now.Id) RestoreSky();
		}
		if (bMoved && Now.Id) Back.Reset(); // you are somewhere again
		if (!Now.Id) RoomPassword.Reset();
		else if (bMoved || Now.bMine) RoomPassword = TriedPassword;
		Room = MoveTemp(Now);
		MaxPlayers = Room.Max;
		bRoomsReady = true;
		RoomsAsked = 0.; // the list has changed too
		if (bFirst && WantedRoom.IsSet())
		{
			const FWantedRoom W = *WantedRoom;
			WantedRoom.Reset();
			Back.Reset();
			HostRoom(W.Name, W.Password, W.Most, W.Mode);
		}
		else if (WantedMode || Back) AskForRooms();
		break;
	}
	case RoomAnswer:
	{
		bRoomSaidNo = R.U8() == 0;
		const FString Text = MRRoomText::In(R.Str());
		if (R.bBad || Text.IsEmpty()) break;
		UE_LOG(LogManchesterRide, Log, TEXT("Player servers: %s"), *Text);
		if (Notices.Num() < 5) Notices.Add(Text);
		break;
	}
	default: break;
	}
}
