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

struct FLocalRide
{
	float Visual=0, Wear=0, Alignment=0, Grip=1, Spring=1, Mass=1, Jump=1, Walk=1, FovOffset=0;
	bool NoFall=false, Instant=false, SuppressRecords=false;
	void Apply(FVehicleParams& bike, FRiderInput& input) const
	{
		const float d=std::clamp(Wear,0.f,1.f);
		bike.Mass*=Mass;
		bike.TyreGrip*=Grip*(1.f-.26f*d);
		bike.MaxBrakeForceFront*=1.f-.35f*d;
		bike.MaxBrakeForceRear*=1.f-.2f*d;
		bike.Front.Stiffness*=Spring*(1.f-.28f*d);
		bike.Rear.Stiffness*=Spring*(1.f-.17f*d);
		bike.Wheelie.BunnyHopSpeed*=Jump;
		bike.MaxSteerAngle*=1.f-.27f*d;
		input.Throttle*=1.f-.35f*d;
		input.Steer=std::clamp(input.Steer+Alignment*d*.045f,-1.f,1.f);
	}
};
}
