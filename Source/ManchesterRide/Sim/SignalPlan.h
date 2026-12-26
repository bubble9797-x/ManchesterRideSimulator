#pragma once
#include <algorithm>
#include <cmath>

// UK traffic light sequence for one junction: red, red + amber, green, amber, red. Timings are
// fictional. Pure functions of time, so every machine and every agent sees the same lights.
namespace MRCity
{
enum class ELight { Red, RedAmber, Green, Amber };

struct FSignalPlan
{
	int Junction=0;
	bool TwoPhase=false;

	static constexpr float Ready=2, Amber=3, AllRed=2, Walk=9, Clear=6;
	float GreenFor(int phase) const { return !TwoPhase?22.f:phase?14.f:18.f; }
	float PhaseLength(int phase) const { return Ready+GreenFor(phase)+Amber+AllRed; }
	float WalkStart() const { return PhaseLength(0)+(TwoPhase?PhaseLength(1):0); }
	float Cycle() const { return WalkStart()+Walk+Clear; }
	/** Neighbouring junctions start at different points in the cycle. */
	float Clock(double seconds) const { return float(std::fmod(seconds+Junction*17.0,double(Cycle()))); }

	ELight Light(int phase,double seconds) const
	{
		float t=Clock(seconds)-(phase?PhaseLength(0):0);
		if (t<0 || (phase && !TwoPhase)) return ELight::Red;
		if (t<Ready) return ELight::RedAmber;
		if (t<Ready+GreenFor(phase)) return ELight::Green;
		if (t<Ready+GreenFor(phase)+Amber) return ELight::Amber;
		return ELight::Red;
	}
	/** Seconds left to get across if the green man is lit, otherwise 0. All traffic is on red. */
	float WalkTime(double seconds) const
	{
		const float t=Clock(seconds)-WalkStart();
		return t>=0 && t<Walk?Walk+Clear-t:0;
	}
};

/** Whether a driver must stop. gap is from the front bumper to the line, in cm; speed in cm/s.
 *  Amber means stop unless that needs more than 7.5 m/s2. This must stay above the 6.5 m/s2
 *  that ApproachSpeed plans for, or a driver starts to brake and then changes their mind. */
inline bool MustStop(ELight light,float gap,float speed)
{
	if (light==ELight::Green || gap<-60) return false;
	return light!=ELight::Amber || gap>=speed*speed/1500.f;
}
}
