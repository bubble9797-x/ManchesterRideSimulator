// Protocol test bot for the dedicated server: the game's own link code (Net/MRServerLink.cpp) compiled outside Unreal.
//   linktest <host> <port> <name> <password> register|login|token <seconds> [chat text]
// Logs in, sends ride states at 30 Hz and a little fake voice, prints what it receives, and if the server
// offers a game update it downloads it and checks the SHA-256 (the same way the game does).
#ifndef MR_LINK_STANDALONE
#define MR_LINK_STANDALONE
#endif
#include "../../Source/ManchesterRide/Net/MRServerLink.h"
#include <chrono>
#include <cstdio>
#include <thread>
#include <set>
#include <charconv>

using namespace MRNet;

static double Now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

int main(int argc, char** argv)
{
	if (argc < 7) { printf("usage: linktest host port name password register|login|token|offer|download seconds [chat or old build number]\n"); return 2; }
	const std::string Host = argv[1], Name = argv[3], Pw = argv[4], Mode = argv[5];
	const double Secs = atof(argv[6]);
	const std::string Chat = argc > 7 ? argv[7] : "";
	// Protocol compatibility probe. An outdated build gets its offer before account lookup.
	const bool Probe = Mode == "offer" || Mode == "download";
	uint32_t ClientBuild = 0;
	if (Probe)
	{
		const auto End = Chat.data() + Chat.size();
		const auto Parsed = std::from_chars(Chat.data(), End, ClientBuild);
		if (Parsed.ec != std::errc{} || Parsed.ptr != End || !ClientBuild) return 2;
	}
	FServerLink L;
	L.Start(Host, uint16_t(atoi(argv[2])), Now());
	bool bSentLogin = false, bIn = false;
	double T0 = Now(), LastState = 0, LastVoice = 0;
	int States = 0, Voices = 0;
	uint16_t VoiceSeq = 0;
	// update download
	bool bDownloading = false; uint64_t Size = 0; uint32_t Chunk = 1024, NumChunks = 0, Have = 0; uint8_t Sha[32];
	std::vector<uint8_t> File; std::vector<uint8_t> Got; std::map<uint32_t, double> Outstanding; uint32_t NextReq = 0; double Window = 64;
	std::string Token;
	const bool Style = Chat == "--style";
	bool Started=false, Cancelled=false, SawStart=false, SawPoints=false, SawCancel=false;
	const bool WaitForPush = Chat == "--wait-for-update";
	// In an isolated, empty test relay start --drive-peer before --drive-tag.
	const bool Tagger = Chat == "--drive-tag", Drive = Tagger || Chat == "--drive-peer";
	uint16_t Self = 0, Peer = 0;
	double LastPulse = 0;
	bool JoinedMode = false, SawTag = false, SawFocus = false;
	auto BeginTransfer = [&](FReader& R) {
		if (bDownloading) return false;
		const std::string Ver = R.Str(); const uint32_t Build = R.U32(); Size = R.U64();
		const auto* Digest = R.Raw(32); Chunk = R.U32();
		if (!Digest || R.bBad || Size == 0 || Size > (1ull << 30) || Chunk != 1024) return false;
		memcpy(Sha, Digest, 32);
		NumChunks = uint32_t((Size + Chunk - 1) / Chunk);
		printf("  update %s build %u size %llu chunks %u\n", Ver.c_str(), Build, (unsigned long long)Size, NumChunks);
		if (Probe)
		{
			if (Build <= ClientBuild || R.Left()) return false;
			printf("manifest %u %llu ", Build, (unsigned long long)Size);
			for (auto Byte : Sha) printf("%02X", unsigned(Byte));
			printf("\n");
			if (Mode == "offer") return true;
		}
		File.assign(Size, 0); Got.assign(NumChunks, 0); bDownloading = true; T0 = Now();
		return true;
	};

	while (Now() - T0 < Secs)
	{
		const double T = Now();
		std::vector<std::vector<uint8_t>> Msgs;
		L.Poll(T, Msgs);
		if (L.GetState() == FServerLink::EState::Failed) { printf("FAILED: %s\n", L.GetError().c_str()); return 1; }
		if (L.GetState() == FServerLink::EState::Connected && !bSentLogin)
		{
			printf("connected, server key %s, rtt %.0f\n", L.GetServerFingerprint().c_str(), L.GetRttMs());
			FWriter W; W.U8(CLogin); W.U8(Mode == "register" ? 1 : Mode == "token" ? 2 : 0); W.Str(Name); W.Str(Pw); W.U32(Probe ? ClientBuild : Style ? 9 : Drive ? 7 : 1); W.Str(Probe ? "0." + std::to_string(ClientBuild) + ".0" : "linktest");
			L.SendReliable(W.B);
			bSentLogin = true;
		}
		for (auto& M : Msgs)
		{
			FReader R(M.data(), M.size(), 1);
			switch (M[0])
			{
			case SLoginResult:
			{
				const uint8_t Code = R.U8(); const std::string Msg = R.Str();
				printf("login result %d: %s\n", Code, Msg.c_str());
				if (Probe && Code != LoginNeedUpdate) return 5;
				if (Code == LoginOK)
				{
					const uint16_t Id = R.U16(); const std::string N = R.Str(); Token = R.Str(); const uint8_t Op = R.U8();
					const std::string Motd = R.Str(), SName = R.Str(); const uint16_t Max = R.U16();
					printf("  id %d name %s op %d token %s motd '%s' server '%s' max %d\n", Id, N.c_str(), Op, Token.empty() ? "(kept)" : "(new)", Motd.c_str(), SName.c_str(), Max);
					// Keep test tokens in memory. No player credentials belong in the checkout.
					bIn = true;
					Self = Id;
					if (Drive && (Max || R.U8() != 1)) return 7;
					FWriter W; W.U8(CLook); W.Str(Style ? "ebike_hardtail" : "bmx_street"); W.U32(0xff0000ff); W.U32(0xff00ff00); W.U32(0xffffffff); W.Str("abc");
					L.SendReliable(W.B);
					if (Drive) { FWriter Join; Join.U8(CDriveBy); Join.U8(1); L.SendReliable(Join.B); }
					else if (!Chat.empty() && !Style && !WaitForPush) { FWriter C; C.U8(CChat); C.Str(Chat); L.SendReliable(C.B); }
				}
				else if (Code == LoginNeedUpdate)
				{
					if (!BeginTransfer(R)) return 5;
					if (Mode == "offer") { L.Close(true); return 0; }
				}
				break;
			}
			case SPlayer:
			{
				const uint16_t Id = R.U16(); const std::string N = R.Str(); const uint8_t Op = R.U8(); const std::string V = R.Str();
				printf("player %d %s op %d vehicle %s\n", Id, N.c_str(), Op, V.c_str());
				if (Drive)
				{
					R.U32(); R.U32(); R.U32(); R.Str();
					if (R.U8()) { if (Id == Self) JoinedMode = true; else Peer = Id; }
				}
				break;
			}
			case SFocus: if (Drive && R.U16() == Peer) SawFocus = true; break;
			case SPulse:
			{
				const auto From = R.U16(), To = R.U16();
				const auto Points = R.U8();
				if (Drive && From == (Tagger ? Self : Peer) && To == (Tagger ? Peer : Self) && Points) SawTag = true;
				break;
			}
			case 0x90:
			{
				const auto Rider=R.U16();
				const auto Pose=R.U8();
				const auto Score=R.U32();
				if (Style && Rider!=Self)
				{
					if(Pose==6 && !Score) SawStart=true;
					if(Pose==6 && Score==135 && SawStart) SawPoints=true;
					if(!Pose && Score==135 && SawPoints) SawCancel=true;
				}
				break;
			}
			case SPlayerLeave: printf("player %d left\n", R.U16()); break;
			case SStates: States += R.U8(); break;
			case SChat: { const uint8_t K = R.U8(); const std::string F = R.Str(), Tx = R.Str(); printf("chat[%d] %s: %s\n", K, F.c_str(), Tx.c_str()); break; }
			case SKick: printf("KICKED: %s\n", R.Str().c_str()); return 3;
			case SVoice: ++Voices; break;
			case STeleport: { const uint8_t Md = R.U8(); const double A = R.F64(), B = R.F64(), C = R.F64(); printf("teleport mode %d %.4f %.4f %.1f\n", Md, A, B, C); break; }
			case SEnv: { const int8_t Wt = int8_t(R.U8()); const float H = R.F32(); printf("env weather %d hours %.2f\n", Wt, H); break; }
			case SUpdate:
			{
				if (WaitForPush && R.Left() >= 50)
				{
					if (!BeginTransfer(R)) return 5;
				}
				else if (WaitForPush)
				{
					printf("received update notice, requesting /getupdate\n");
					FWriter C; C.U8(CChat); C.Str("/getupdate"); L.SendReliable(C.B);
				}
				break;
			}
			case SFileChunk:
			{
				const uint32_t Idx = R.U32();
				const size_t Len = R.Left();
				const uint8_t* D = R.Raw(Len);
				if (bDownloading && Idx < NumChunks && !Got[Idx] && D && Len == std::min<uint64_t>(Chunk, Size - uint64_t(Idx) * Chunk)) { memcpy(&File[size_t(Idx) * Chunk], D, Len); Got[Idx] = 1; ++Have; Outstanding.erase(Idx); Window = std::min(1024.0, Window + 1.0 / 8); }
				break;
			}
			default: break;
			}
		}
		if (bDownloading)
		{
			const double Timeout = std::max(0.4, L.GetRttMs() * 4 / 1000.0);
			std::vector<uint32_t> Req;
			for (auto It = Outstanding.begin(); It != Outstanding.end();)
			{
				if (T - It->second > Timeout) { Req.push_back(It->first); It->second = T; Window = std::max(16.0, Window * 0.85); }
				++It;
			}
			while (Outstanding.size() < size_t(Window) && NextReq < NumChunks) { if (!Got[NextReq]) { Outstanding[NextReq] = T; Req.push_back(NextReq); } ++NextReq; }
			for (size_t i = 0; i < Req.size(); i += 200)
			{
				FWriter W; W.U8(CFileReq); const size_t N = std::min<size_t>(200, Req.size() - i); W.U16(uint16_t(N));
				for (size_t j = 0; j < N; ++j) W.U32(Req[i + j]);
				L.SendNow(W.B);
			}
			if (Have == NumChunks)
			{
				uint8_t H[32]; FSha256::Hash(File.data(), File.size(), H);
				printf("downloaded %llu bytes in %.1fs (%.1f MB/s), sha256 %s\n", (unsigned long long)Size, Now() - T0, Size / 1e6 / (Now() - T0), memcmp(H, Sha, 32) == 0 ? "MATCHES" : "WRONG");
				return memcmp(H, Sha, 32) == 0 ? 0 : 4;
			}
		}
		if (bIn && T - LastState > 1.0 / 30)
		{
			LastState = T;
			FWriter W; W.U8(CState); W.F32(Drive ? (Tagger ? 0.f : 2000.f) : 1000.f * float(T - T0)); W.F32(-2000.f); W.F32(500.f);
			for (int i = 0; i < StateSize - 12 - 4; ++i) W.U8(Style && i==10 ? 232 : Style && i==11 ? 3 : 0);
			W.F32(float(T - T0));
			L.SendUnreliable(W.B);
		}
		if (Style && bIn && ((!Started && T-T0>1.4) || (!Cancelled && T-T0>3.0)))
		{
			FWriter Stunt; Stunt.U8(0x0D); Stunt.U8(Started ? 0 : 6); L.SendReliable(Stunt.B);
			Cancelled=Started; Started=true;
		}
		if (Tagger && JoinedMode && Peer && T - LastPulse > 0.46)
		{
			LastPulse = T;
			FWriter Focus; Focus.U8(CFocus); Focus.F32(0); Focus.F32(0); L.SendUnreliable(Focus.B);
			FWriter Pulse; Pulse.U8(CPulse); Pulse.U16(Peer); Pulse.F32(0); Pulse.F32(0); L.SendUnreliable(Pulse.B);
		}
		if (bIn && !Drive && T - LastVoice > 0.04) { LastVoice = T; FWriter W; W.U8(CVoice); W.U16(VoiceSeq++); for (int i = 0; i < 60; ++i) W.U8(uint8_t(i)); L.SendNow(W.B); }
		L.Flush(T);
		std::this_thread::sleep_for(std::chrono::milliseconds(2));
	}
	printf("done: got %d ride states, %d voice packets, rtt %.1f ms\n", States, Voices, L.GetRttMs());
	L.Close(true);
	if(Style) return SawCancel ? 0 : 9;
	if (Drive)
	{
		printf("drive: joined=%d tag=%d focus=%d\n", JoinedMode, SawTag, SawFocus);
		return JoinedMode && SawTag && (Tagger || SawFocus) ? 0 : 8;
	}
	return bIn && !bDownloading && !WaitForPush ? 0 : 6;
}
