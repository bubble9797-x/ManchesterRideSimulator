#pragma once
#include "RideSimTypes.h"
#include <algorithm>
#include <cmath>

namespace MRSim
{
inline float ImpactWear(float speed, float vertical)
{
	return std::clamp((std::hypot(speed,vertical)-2.f)*.026f,.035f,.65f);
}
inline float Recover(float hours, float gameMinutes, float factor)
{
	return std::max(0.f,hours-std::max(0.f,gameMinutes)*std::clamp(factor,.25f,4.f)/60.f);
}

// How sore a region looks from its remaining recovery time. Fades over the last hours.
inline float Soreness(float hours) { return std::clamp(hours/18.f,0.f,1.f); }
// Share (0..1) of holding a hurt arm against the body: only when barely moving and off the brakes.
inline float NurseArm(float hurt,float speed,float brake)
{
	return std::clamp((hurt-.25f)*2.f,0.f,1.f)*std::clamp(1.f-std::abs(speed)/3.f,0.f,1.f)*(brake>.05f?0.f:1.f);
}

// Sampled once on the fixed simulation step where the crash starts. Speeds are m/s.
struct FRideImpact
{
	float Forward=0, Vertical=0, Side=0;
	bool Wall=false, Pending=false;
	float Severity() const { return ImpactWear(Forward,Vertical); }
	int Region() const
	{
		if (Wall) return Forward<0?4:0;
		if (std::abs(Vertical)>3.f) return 3;
		return Side<-.2f?1:Side>.2f?2:Forward<0?4:0;
	}
};

enum class EPanel { Tank, Fairing, Exhaust, Screen, RearGuard, FrontGuard, Plate, Mirror, Indicator, Lever, Bars, Wheel, Count };

struct FPartWear
{
	float Front=0, Rear=0, Body=0, Drive=0;
	float Left=0, Right=0;
	float Tyre=0; // tread used up by sliding, burnouts and distance
	float Panel(EPanel part,int side=0) const
	{
		const float flank=side<0?Left:side>0?Right:std::max(Left,Right);
		switch(part)
		{
		case EPanel::Tank: return .7f*Body+.3f*Front;
		case EPanel::Fairing: return .5f*Body+.3f*Front+.2f*flank;
		case EPanel::Exhaust: return .3f*Drive+.25f*Rear+.45f*Right;
		case EPanel::Screen: return .8f*Front+.2f*Body;
		case EPanel::RearGuard: case EPanel::Plate: return Rear;
		case EPanel::FrontGuard: return Front;
		case EPanel::Indicator: return .4f*Rear+.6f*flank;
		case EPanel::Mirror: case EPanel::Lever: return .3f*Front+.7f*flank;
		case EPanel::Bars: return .6f*Front+.4f*flank;
		case EPanel::Wheel: return side<0?Rear:Front; // side: 1 front, -1 rear
		default: return 0;
		}
	}
	// Small bolted-on parts come off altogether. Repairing the bike puts them back.
	bool Loose(EPanel part,int side=0) const
	{
		const bool bolted=part==EPanel::Mirror || part==EPanel::Plate || part==EPanel::Indicator || part==EPanel::Screen;
		return bolted && Panel(part,side)>=.8f;
	}
	static FPartWear Legacy(float wear)
	{
		const float d=std::clamp(wear,0.f,1.f);
		return {d,d,d,d,d,d,0};
	}
	float Average() const { return (Front+Rear+Body+Drive)*.25f; }
	void Record(const FRideImpact& hit)
	{
		const float d=hit.Severity();
		auto add=[d](float& part,float scale){part=std::clamp(part+d*scale,0.f,1.f);};
		const int region=hit.Region();
		const bool side=region==1 || region==2;
		add(Left,region==1?2.f:region==2?0.f:hit.Side<-.2f?1.2f:.25f);
		add(Right,region==2?2.f:region==1?0.f:hit.Side>.2f?1.2f:.25f);
		add(Front,region==0?1.55f:region==3?1.10f:side?.65f:.4f);
		add(Rear,region==4?1.55f:region==3?1.25f:side?.65f:.4f);
		add(Body,side?1.65f:region==3?.4f:1.1f);
		add(Drive,region==4?1.15f:side?.9f:region==3?.6f:.5f);
	}
};

// One foot of a walking rider: how far ahead (-1..1) and how high (0..1). A sore leg steps shorter and drags.
struct FWalkStep { float Ahead, Lift; };
inline FWalkStep WalkStep(float phase,float pace,float sore)
{
	const float m=std::clamp(pace/1.2f,0.f,1.f), s=std::clamp(sore,0.f,1.f);
	return {std::cos(phase)*m*(1-.45f*s),std::max(0.f,-std::sin(phase))*m*(1-.7f*s)};
}

// How a rider moves on foot. Run is 0 walking .. 1 flat out. Lengths are shares of body height except Stride (m for two steps).
struct FFootGait { float Run, Stride, Reach, Lift, Lean, Bounce, Swing, Elbow; };
inline FFootGait FootGait(float pace)
{
	const float a=std::clamp((std::abs(pace)-2.6f)/2.4f,0.f,1.f), r=a*a*(3-2*a);
	return {r,1.5f+1.5f*r,.20f+.13f*r,.075f+.14f*r,.05f+.20f*r,.025f+.03f*r,.12f+.10f*r,r};
}
inline float FootSpeed(bool sprint,bool winded) { return sprint && !winded?5.6f:2.4f; }

// Height above the take-off point. Returns true on the step that lands.
struct FFootJump
{
	float Height=0, Speed=0, Landed=1;
	bool Air=false;
	void Start(float boost=1) { if (!Air) { Air=true; Speed=4.1f*std::sqrt(std::clamp(boost,.25f,4.f)); Height=0; } }
	bool Tick(float dt,float gravity,float ground)
	{
		Landed=std::min(1.f,Landed+dt*4);
		if (!Air) return false;
		Height+=Speed*dt-.5f*9.81f*gravity*dt*dt;
		Speed-=9.81f*gravity*dt;
		if (Speed>0 || Height>ground) return false;
		Height=ground; Speed=0; Air=false; Landed=0;
		return true;
	}
};
// Headlight strength: a battered front end dims it, a wrecked one puts it out.
inline float LampOutput(float front) { return front>.9f?0.f:front>.55f?.35f:1.f; }

// Tread used in dt seconds. A tyre lasts about 1,500 km of riding, or a few minutes of burnouts.
inline float TyreUse(float speed,bool sliding,bool burnout,float dt)
{
	const float slip=burnout?14.f:sliding?std::min(std::abs(speed),14.f):0.f;
	return std::max(0.f,dt)*(slip/3500.f+std::abs(speed)/1500000.f);
}

struct FLocalRide
{
	FPartWear Parts;
	float Dirt=0;
	float Legs=1; // share of pedal power left by stamina
	float Hurt[5]={}; // torso, left arm, right arm, legs, back: 0 fine .. 1 badly hurt
	float Fx=0, GravityScale=1, Alignment=0, Grip=1, Spring=1, Mass=1, Jump=1, Walk=1, FovOffset=0;
	bool NoFall=false, Instant=false, SuppressRecords=false, TrackImpacts=false, Winded=false;
#if SINGLE_PLAYER_OFFLINE
	bool Drift=false, StuntHelp=false;
	FAssistSettings Assists(FAssistSettings Base) const
	{
		Base.bPowerSlide=Drift;
		if(StuntHelp)
		{
			Base.WheelieAssist=EWheelieAssist::Casual;
			Base.bLandingAssist=true;
		}
		return Base;
	}
#endif
	void Apply(FVehicleParams& bike, FRiderInput& input) const
	{
		const float f=Parts.Front, r=Parts.Rear;
		bike.Mass*=Mass;
		bike.TyreGrip*=Grip*(1.f-.10f*f-.16f*r)*(1.f-.18f*std::clamp(Parts.Tyre,0.f,1.f));
		bike.MaxBrakeForceFront*=1.f-.35f*f;
		bike.MaxBrakeForceRear*=1.f-.2f*r;
		bike.Front.Stiffness*=Spring*(1.f-.28f*f);
		bike.Rear.Stiffness*=Spring*(1.f-.17f*r);
		bike.Wheelie.BunnyHopSpeed*=Jump;
		bike.MaxSteerAngle*=1.f-.27f*f;
		input.Throttle*=1.f-.35f*Parts.Drive;
		if(bike.Powertrain.Type==EPowertrain::Pedal || bike.Powertrain.Type==EPowertrain::PedalAssist) input.Throttle*=Legs;
		input.Steer=std::clamp(input.Steer+Alignment*f*.045f,-1.f,1.f);
	}
};
}
