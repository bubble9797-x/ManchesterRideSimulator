#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

/**
 * Rules of Drive By: a rider with invented light guns, whose hits only drain a shield. Alone it is
 * against flying drones; on a Drive By server it is against other riders, with the same guns, and the
 * server decides what counts (Server/drive.go). People appear only if the player spawns them with the NPC gun
 * (World/MRFighter.h). Engine-free and tested by SimTests. Distances are metres, z up.
 */
namespace MRDrive
{
	struct FVec
	{
		double X=0,Y=0,Z=0;
		FVec operator+(const FVec& O) const { return {X+O.X,Y+O.Y,Z+O.Z}; }
		FVec operator-(const FVec& O) const { return {X-O.X,Y-O.Y,Z-O.Z}; }
		FVec operator*(double S) const { return {X*S,Y*S,Z*S}; }
		double Dot(const FVec& O) const { return X*O.X+Y*O.Y+Z*O.Z; }
		double Size() const { return std::sqrt(Dot(*this)); }
		FVec Unit() const { const double L=Size(); return L>1e-6?*this*(1/L):FVec{1,0,0}; }
	};

	/** Emitter classes. Balance lives here and nowhere else. */
	struct FTool
	{
		const char* Name;
		const char* Hint;
		float Damage;     // per drone hit
		float Wait;       // seconds between uses
		float Cost;       // charge per use, out of 100
		float Cone;       // half angle in degrees
		float Range;      // metres
		int Targets;      // most drones one use can affect
		float Chain;      // metres it can jump from a hit drone to the next
		float Slow;       // seconds a hit drone is slowed for
		int Unlock;       // career points needed
	};
	constexpr int ToolCount=6;
	inline const FTool& Tool(int I)
	{
		static const FTool List[ToolCount]={
			{"Pulse", "Quick and balanced",        1.0f, .22f,  5.f, 2.2f,  70.f, 1,  0.f, 0.f,    0},
			{"Wave",  "Wide, short reach",         1.2f, .70f, 14.f, 13.f,  26.f, 6,  0.f, 0.f,    0},
			{"Prism", "Precise and long",          4.0f, 1.1f, 20.f, 1.0f, 140.f, 1,  0.f, 0.f,  600},
			{"Arc",   "Jumps between drones",      1.1f, .55f, 13.f, 3.0f,  45.f, 4, 14.f, 0.f, 1800},
			{"Frost", "Slows what it hits",         .7f, .40f,  9.f, 5.0f,  45.f, 3,  0.f, 3.5f,3600},
			{"Nova",  "Clears everything close",   3.0f, 2.6f, 45.f, 180.f, 24.f,12,  0.f, 0.f, 6500},
		};
		return List[I<0||I>=ToolCount?0:I];
	}

	/** What one hit takes off another rider's shield of 100. Same numbers as driveGuns in Server/drive.go. */
	constexpr float DuelDamage[ToolCount]={9,22,36,12,8,40};
	constexpr int DuelWin=10;
	constexpr float DuelMost=45;

	// ---- Gun parts: three places on every gun, three parts for each, 0 is the standard one. ----
	constexpr int GunSlots=3, GunParts=4;
	inline int PartOf(int Code,int Slot) { return Code>>(Slot*2)&3; }
	inline int WithPart(int Code,int Slot,int Part) { return (Code&~(3<<(Slot*2)))|((Part&3)<<(Slot*2)); }
	inline const char* SlotName(int Slot) { static const char* const N[GunSlots]={"Barrel","Power cell","Core"}; return N[Slot<0||Slot>=GunSlots?0:Slot]; }
	inline const char* PartName(int Slot,int Part)
	{
		static const char* const N[GunSlots][GunParts]={
			{"Standard","Long barrel","Bell barrel","Heavy barrel"},
			{"Standard","Light cell","Overcharge cell","Rapid cell"},
			{"Standard","Splitter core","Hunter core","Cryo core"}};
		return N[Slot<0||Slot>=GunSlots?0:Slot][Part&3];
	}
	inline const char* PartHint(int Slot,int Part)
	{
		static const char* const N[GunSlots][GunParts]={
			{"","Reaches further, needs a steadier hand","Hits a wider area, close up","Hits harder, fires slower"},
			{"","Uses less charge, hits softer","Hits harder, drains fast","Fires quicker, uses more charge"},
			{"","Hits one more target, each a little softer","More damage and range, narrower","Slows what it hits, fires slower"}};
		return N[Slot<0||Slot>=GunSlots?0:Slot][Part&3];
	}
	inline FTool Fit(FTool T,int Code)
	{
		switch(PartOf(Code,0))
		{
		case 1: T.Range*=1.3f; T.Cone*=.8f; break;
		case 2: T.Cone*=1.45f; T.Range*=.78f; break;
		case 3: T.Damage*=1.4f; T.Wait*=1.3f; break;
		}
		switch(PartOf(Code,1))
		{
		case 1: T.Cost*=.7f; T.Damage*=.88f; break;
		case 2: T.Damage*=1.3f; T.Cost*=1.4f; break;
		case 3: T.Wait*=.72f; T.Cost*=1.2f; break;
		}
		switch(PartOf(Code,2))
		{
		case 1: ++T.Targets; T.Damage*=.85f; break;
		case 2: T.Damage*=1.15f; T.Range*=1.1f; T.Cone*=.7f; break;
		case 3: T.Slow+=2.f; T.Wait*=1.15f; break;
		}
		T.Cost=std::min(T.Cost,100.f);
		return T;
	}

	enum class EDrone { Scout, Guard, Hunter };
	inline float DroneHealth(EDrone T) { return T==EDrone::Guard?4.f:T==EDrone::Hunter?2.f:1.f; }
	inline int DronePoints(EDrone T) { return T==EDrone::Guard?60:T==EDrone::Hunter?45:20; }

	// How the rider holds a tool at speed (m/s): arm drawn in against the wind, body lower, hand less steady.
struct FBrace { float Reach, Tuck, Shake; };
inline FBrace Brace(float Speed)
{
	const float W=std::clamp((std::abs(Speed)-3.f)/27.f,0.f,1.f);
	return {1.f-.22f*W,.16f*W,.8f+1.4f*W};
}

struct FDrone
	{
		EDrone Type=EDrone::Scout;
		FVec Pos, Vel;
		float Health=1, Phase=0, Slowed=0, Charge=0, Flash=0;
	};
	struct FOrb { FVec Pos, Vel; float Life=0; };

	struct FSettings { bool FullCharge=false, Shielded=false, AllTools=false; float Assist=1; };

	class FArena
	{
	public:
		std::vector<FDrone> Drones;
		std::vector<FOrb> Orbs;
		int Wave=0, Score=0, Combo=0, Cleared=0;
		float Charge=100, Shield=100, Focus=1, Cooldown=0, ComboLeft=0, Rest=3;
		bool Over=false;
		bool Duel=false; // against other riders: no drones, and the server owns the shield
		FSettings Assist;
		int Mods[ToolCount]={}; // gun parts, one code for each gun
		FTool Fitted(int I) const { return Fit(Tool(I),I<0||I>=ToolCount?0:Mods[I]); }

		explicit FArena(uint32_t Seed=583) : State(Seed?Seed:1) {}

		bool Unlocked(int I,int Career) const { return I>=0 && I<ToolCount && (Assist.AllTools || Career+Score>=Tool(I).Unlock); }
		/** Next usable tool in a direction, so switching never lands on a locked one. */
		int Cycle(int From,int Dir,int Career) const
		{
			for(int N=1;N<=ToolCount;++N)
			{
				const int I=((From+Dir*N)%ToolCount+ToolCount)%ToolCount;
				if(Unlocked(I,Career)) return I;
			}
			return 0;
		}

		void Tick(float Dt,const FVec& Rider,const FVec& Velocity,bool WantFocus)
		{
			if(Over || Dt<=0) return;
			Dt=std::min(Dt,.1f);
			Cooldown=std::max(0.f,Cooldown-Dt);
			Charge=Assist.FullCharge?100.f:std::min(100.f,Charge+Dt*16.f);
			// Focus slows time while it lasts. Empty focus must refill to a quarter before it works again.
			if(WantFocus && Focusing(true)) { Focus=std::max(0.f,Focus-Dt*.45f); if(Focus<=0) FocusSpent=true; }
			else { Focus=std::min(1.f,Focus+Dt*.09f); if(Focus>=.25f) FocusSpent=false; }
			if(ComboLeft>0 && (ComboLeft-=Dt)<=0) Combo=0;
			SinceHit+=Dt;
			if(Duel) return;
			if(SinceHit>6) Shield=std::min(100.f,Shield+Dt*8.f);

			if(Drones.empty())
			{
				Rest-=Dt;
				if(Rest<=0) StartWave(Rider,Velocity);
			}
			for(auto& D:Drones) Fly(D,Dt,Rider,Velocity);
			for(auto& O:Orbs)
			{
				O.Life-=Dt;
				O.Pos=O.Pos+O.Vel*Dt;
				if((O.Pos-Rider).Size()<1.3) { O.Life=0; Hurt(12); }
			}
			Orbs.erase(std::remove_if(Orbs.begin(),Orbs.end(),[](const FOrb& O){return O.Life<=0;}),Orbs.end());
		}
		bool Focusing(bool Want) const { return Want && !Over && !FocusSpent && Focus>0; }

		/** Uses a tool. Returns how many drones it hit, or -1 if it could not be used. */
		int Fire(int Slot,const FVec& Eye,const FVec& Aim)
		{
			const FTool T=Fitted(Slot);
			if(Over || Cooldown>0 || (!Assist.FullCharge && Charge<T.Cost)) return -1;
			Cooldown=T.Wait;
			if(!Assist.FullCharge) Charge-=T.Cost;
			std::vector<FVec> At;
			for(const auto& D:Drones) At.push_back(D.Pos);
			const std::vector<int> Hit=Reach(T,Eye,Aim,At,.5,Assist.Assist);
			for(const int I:Hit)
			{
				FDrone& D=Drones[I];
				D.Health-=T.Damage; D.Flash=.2f; D.Slowed=std::max(D.Slowed,T.Slow);
				if(D.Health>0) continue;
				Combo=std::min(Combo+1,20); ComboLeft=5;
				Score+=int(DronePoints(D.Type)*(1+.1*(Combo-1)));
				++Cleared;
			}
			const bool Had=!Drones.empty();
			Drones.erase(std::remove_if(Drones.begin(),Drones.end(),[](const FDrone& D){return D.Health<=0;}),Drones.end());
			if(Had && Drones.empty()) { Score+=50*Wave; Rest=4; }
			return int(Hit.size());
		}

		/** Which of some places one shot reaches, in the order it hits them. Radius is the size of what is there. */
		static std::vector<int> Reach(const FTool& T,const FVec& Eye,const FVec& Aim,const std::vector<FVec>& At,double Radius,double Widen=1)
		{
			const FVec Dir=Aim.Unit();
			const double Limit=std::cos(std::min(180.0,double(T.Cone)*Widen)*3.14159265358979/180);
			std::vector<std::pair<double,int>> Seen;
			for(int I=0;I<int(At.size());++I)
			{
				const FVec To=At[I]-Eye;
				const double Far=To.Size();
				if(Far>T.Range) continue;
				// A target has a body: allow for its radius close up.
				const double Facing=Far<.6?1:To.Dot(Dir)/Far, Body=std::atan2(Radius,std::max(.6,Far));
				if(std::cos(std::max(0.0,std::acos(std::clamp(Facing,-1.0,1.0))-Body))<Limit) continue;
				Seen.push_back({T.Targets==1?-Facing:Far,I});
			}
			std::sort(Seen.begin(),Seen.end());
			std::vector<int> Hit;
			if(T.Chain>0)
			{
				if(!Seen.empty()) Hit.push_back(Seen[0].second);
				while(!Hit.empty() && int(Hit.size())<T.Targets)
				{
					int Best=-1; double Near=T.Chain;
					for(int I=0;I<int(At.size());++I)
					{
						if(std::find(Hit.begin(),Hit.end(),I)!=Hit.end()) continue;
						const double D=(At[I]-At[Hit.back()]).Size();
						if(D<Near) { Near=D; Best=I; }
					}
					if(Best<0) break;
					Hit.push_back(Best);
				}
			}
			else for(const auto& S:Seen) if(int(Hit.size())<T.Targets) Hit.push_back(S.second);
			return Hit;
		}

		void Hurt(float Amount)
		{
			if(Assist.Shielded || Over) return;
			SinceHit=0; Combo=0; ComboLeft=0;
			Shield=std::max(0.f,Shield-Amount);
			if(Shield<=0) { Over=true; Drones.clear(); Orbs.clear(); }
		}

		static constexpr int MostDrones=14, MostOrbs=12;
	private:
		uint32_t State;
		float SinceHit=100;
		bool FocusSpent=false;
		double Rand() { State^=State<<13; State^=State>>17; State^=State<<5; return (State&0xFFFFFF)/double(0x1000000); }

		static FVec Ahead(const FVec& Velocity) { const FVec Flat{Velocity.X,Velocity.Y,0}; return Flat.Size()>.5?Flat.Unit():FVec{1,0,0}; }

		void StartWave(const FVec& Rider,const FVec& Velocity)
		{
			++Wave;
			const int Count=std::min(MostDrones,3+Wave);
			const FVec Way=Ahead(Velocity), Side{-Way.Y,Way.X,0};
			for(int I=0;I<Count;++I)
			{
				FDrone D;
				D.Type=Wave>=3 && I%5==4?EDrone::Guard:Wave>=2 && I%3==2?EDrone::Hunter:EDrone::Scout;
				D.Health=DroneHealth(D.Type);
				D.Phase=float(Rand()*6.283);
				D.Charge=float(2+Rand()*3);
				D.Pos=Rider+Way*(28+Rand()*22)+Side*((Rand()-.5)*34)+FVec{0,0,5+Rand()*6};
				Drones.push_back(D);
			}
		}

		void Fly(FDrone& D,float Dt,const FVec& Rider,const FVec& Velocity)
		{
			D.Flash=std::max(0.f,D.Flash-Dt);
			D.Slowed=std::max(0.f,D.Slowed-Dt);
			const float Pace=D.Slowed>0?.3f:1.f;
			D.Phase+=Dt*Pace*(D.Type==EDrone::Scout?1.7f:.9f);
			// Each drone holds a moving station around the rider, so the group keeps up with traffic speed.
			const FVec Way=Ahead(Velocity), Side{-Way.Y,Way.X,0};
			const double Lead=D.Type==EDrone::Guard?14:D.Type==EDrone::Hunter?22:18;
			const FVec Goal=Rider+Way*(Lead+7*std::cos(D.Phase*.7))+Side*(13*std::sin(D.Phase))+FVec{0,0,4.2+1.4*std::sin(D.Phase*1.9)};
			FVec Want=Velocity+(Goal-D.Pos)*.9;
			const double Top=(Velocity.Size()+14)*Pace;
			if(Want.Size()>Top) Want=Want.Unit()*Top;
			D.Vel=D.Vel+(Want-D.Vel)*std::min(1.0,Dt*3.0);
			D.Pos=D.Pos+D.Vel*Dt;
			D.Pos.Z=std::max(D.Pos.Z,Rider.Z+1.5);
			if(D.Type!=EDrone::Hunter || (D.Pos-Rider).Size()>45) return;
			D.Charge-=Dt*Pace;
			if(D.Charge>0 || int(Orbs.size())>=MostOrbs) return;
			D.Charge=float(std::max(2.2,4.5-Wave*.15)+Rand()*1.5);
			// Slow enough to swerve around: it aims where the rider will be, then never turns.
			const FVec To=Rider+FVec{0,0,.9}+Velocity*(((D.Pos-Rider).Size())/16.0)-D.Pos;
			Orbs.push_back({D.Pos,To.Unit()*16,5.f});
		}
	};
}
