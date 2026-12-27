#pragma once
#include <algorithm>
#include <cmath>

namespace MRCity
{
// Accelerate from rest, cruise at 9 m/s, brake for the next stop. Distance in cm.
struct FTramSchedule
{
	float Length, Stop;
	float Second=0; // legacy routes have a single intermediate stop
	static constexpr float Ramp=6.f, MaxSpeed=900.f, Dwell=12.f;
	static float Duration(float span) { return span/MaxSpeed+Ramp; }
	static float Travel(float span,float time)
	{
		if (time<=0) return 0;
		const float left=Duration(span)-time;
		if (left<=0) return span;
		if (time<Ramp) return MaxSpeed*time*time/(2*Ramp);
		if (left<Ramp) return span-MaxSpeed*left*left/(2*Ramp);
		return MaxSpeed*(time-.5f*Ramp);
	}
	float TripTime() const { return Duration(Stop)+Dwell+Duration(Length-Stop)+(Second>Stop?Ramp+Dwell:0.f); }
	float Position(float time) const
	{
		if (time<Duration(Stop)) return Travel(Stop,time);
		time-=Duration(Stop)+Dwell;
		if (Second<=Stop) return Stop+Travel(Length-Stop,time);
		if (time<Duration(Second-Stop)) return Stop+Travel(Second-Stop,time);
		return Second+Travel(Length-Second,time-Duration(Second-Stop)-Dwell);
	}
	static int Interval(int Frequency) { return Frequency<=0?0:Frequency==1?180:Frequency==2?120:75; }
};
}
