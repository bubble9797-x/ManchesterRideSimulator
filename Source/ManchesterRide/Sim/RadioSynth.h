#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

// Fictional Manchester radio. Every note is generated here from original patterns, so there are
// no recordings to license. Engine-free: Tests/SimTests renders every track and checks the output.
// To add a track, extend FStation::Tracks. To add a station, add a row and raise StationCount.
namespace MRRadio
{
constexpr int StationCount=4, TrackCount=3;

struct FTrack
{
	const char* Title;
	const char* Artist;
	float Tempo;       // beats per minute
	int Root;          // MIDI note of the home chord
	int Chords[4];     // scale degrees, one per bar
	uint16_t Lead;     // 16-step rhythm, bit 0 first
	int Contour;       // melody shape
};
struct FStation
{
	const char* Name;
	const char* Genre;
	bool Minor;
	uint16_t Kick, Snare, Hat, Bass; // 16-step rhythms
	float Drums, Low, Melody, Pad;   // mix
	float Edge;                      // 0 pure tone, 1 bright
	int Ident[4];                    // station chime, semitones above the root
	FTrack Tracks[TrackCount];
};

/** Index 1..StationCount. 0 means "radio off" everywhere else in the game. */
inline const FStation& Station(int Index)
{
	static const FStation All[StationCount]={
		{"Canal FM","Synthwave",true,0x1111,0x1010,0x4444,0x5555,.8f,.9f,.75f,.55f,.7f,{0,7,12,15},{
			{"Towpath Lights","Lock Ninety-Two",104,45,{0,5,2,6},0x5B6D,3},
			{"Viaduct After Dark","Lock Ninety-Two",96,43,{0,3,5,4},0x2D35,5},
			{"Last Tram Home","Neon Narrowboat",112,40,{0,6,5,6},0x7777,2}}},
		{"Mill FM","Ambient",false,0,0,0x0100,0x0101,.35f,.55f,.6f,1.f,.12f,{0,4,7,11},{
			{"Dawn Over Ancoats","The Quiet Looms",66,48,{0,4,5,3},0x1021,4},
			{"Cotton and Rain","The Quiet Looms",60,45,{0,3,0,4},0x0809,3},
			{"Skylight","Weavers Row",72,50,{5,3,0,4},0x2111,6}}},
		{"Drizzle Radio","Breakbeat",true,0x0405,0x9090,0x5555,0x0929,1.f,1.f,.6f,.35f,.85f,{0,3,7,10},{
			{"Puddle Jumper","Kerbstone Crew",168,41,{0,0,5,6},0x1249,5},
			{"Ring Road Roller","Kerbstone Crew",172,38,{0,2,3,2},0x4A29,2},
			{"Wet Cobbles","DJ Gully Grate",164,43,{0,5,3,4},0x2492,3}}},
		{"Bee Line","Funk and soul",false,0x0141,0x1010,0xD5D5,0x2D4B,.75f,1.f,.8f,.45f,.45f,{0,5,9,12},{
			{"Saturday on Market Street","The Civic Horns",108,46,{0,3,1,4},0x9A53,2},
			{"Two Wheels, One Sun","The Civic Horns",116,43,{3,4,2,5},0x6B2D,4},
			{"Corner Shop Shuffle","Marigold and the Terraces",98,48,{0,5,1,4},0x35A9,3}}}};
	return All[std::clamp(Index,1,StationCount)-1];
}

class FSynth
{
public:
	/** Any thread may choose what plays next by passing it here on the audio thread each block. */
	void Request(int InStation,int InTrack)
	{
		const int S=std::clamp(InStation,0,StationCount), T=((InTrack%TrackCount)+TrackCount)%TrackCount;
		if(S!=AskedStation || T!=AskedTrack) { AskedStation=S; AskedTrack=T; WantStation=S; WantTrack=T; }
	}
	void Chime() { ChimeTime=0; }
	int PlayingStation() const { return Playing; }
	int PlayingTrack() const { return Track; }
	int Advances() const { return Advanced; }

	/** One mono sample, roughly within +-0.5 at full gain. A gain of 0 pauses in place. */
	float Next(float Dt,float Gain)
	{
		const bool Changing=WantStation!=Playing || WantTrack!=Track;
		const float Target=Changing || !Playing?0.f:Gain;
		Level+=(Target-Level)*std::min(1.f,Dt*(Changing?9.f:5.f)); // cross-fade through silence
		if(Changing && (Level<.004f || !Playing))
		{
			if(WantStation!=Playing && WantStation) ChimeTime=0;
			Playing=WantStation; Track=WantTrack; Level=0;
			StepClock=0; Step=-1; Bar=0;
		}
		if(!Playing || (Gain<=0 && Level<.0005f)) return 0;
		const FStation& St=Station(Playing);
		const FTrack& Tr=St.Tracks[Track];

		StepClock+=Dt*Tr.Tempo/15.f; // sixteenth notes
		if(Step<0 || StepClock>=1)
		{
			if(Step>=0) StepClock-=1;
			if(++Step>=16) { Step=0; ++Bar; }
			if(Bar>=TrackBars) { WantTrack=(Track+1)%TrackCount; Bar=0; ++Advanced; }
			Trigger(St,Tr);
		}

		Noise=Noise*1664525u+1013904223u;
		const float White=float(Noise>>9)/4194304.f-1.f;
		float Out=0;
		// Drums
		KickAge+=Dt; SnareAge+=Dt; HatAge+=Dt;
		if(KickAge<.4f) Out+=St.Drums*.34f*Sine(47.f*KickAge+5.f*(1-std::exp(-28.f*KickAge)))*std::exp(-9.f*KickAge);
		if(SnareAge<.3f) Out+=St.Drums*(.15f*White+.08f*Sine(185.f*SnareAge))*std::exp(-19.f*SnareAge);
		HatLow+=(White-HatLow)*.45f;
		if(HatAge<.12f) Out+=St.Drums*.07f*(White-HatLow)*std::exp(-60.f*HatAge);
		// Bass and melody
		BassAge+=Dt; LeadAge+=Dt;
		Out+=St.Low*.19f*Tone(BassPhase,BassHz,Dt,St.Edge*.5f)*std::exp(-3.2f*BassAge);
		const float LeadEnv=std::min(1.f,LeadAge*90.f)*std::exp(-(St.Pad>.9f?1.6f:5.f)*LeadAge);
		Out+=St.Melody*.12f*Tone(LeadPhase,LeadHz,Dt,St.Edge)*LeadEnv;
		// Three-note pad glides between chords
		for(int I=0;I<3;++I)
		{
			PadHz[I]+=(PadTarget[I]-PadHz[I])*std::min(1.f,Dt*7.f);
			Out+=St.Pad*.055f*Tone(PadPhase[I],PadHz[I],Dt,St.Edge*.25f);
		}
		// Station chime ducks the music
		float Duck=1;
		if(ChimeTime<1.5f)
		{
			ChimeTime+=Dt;
			Duck=.3f+.7f*std::clamp((ChimeTime-1.1f)*2.5f,0.f,1.f);
			const int Note=std::min(3,int(ChimeTime/.2f));
			const float Age=ChimeTime-Note*.2f;
			Out=Out*Duck+.2f*Tone(ChimePhase,Hz(Tr.Root+24+St.Ident[Note]),Dt,.15f)*std::exp(-(Note==3?2.6f:6.f)*Age);
		}
		return Level*Out;
	}

	static constexpr int TrackBars=72;

private:
	static float Sine(float Turns) { return std::sin(6.2831853f*(Turns-std::floor(Turns))); }
	static float Hz(int Note) { return 440.f*std::pow(2.f,(Note-69)/12.f); }
	/** Sine with controllable odd and even harmonics. Soft enough not to alias audibly. */
	static float Tone(float& Phase,float Frequency,float Dt,float Edge)
	{
		Phase+=Frequency*Dt; Phase-=std::floor(Phase);
		return Sine(Phase)+Edge*(.42f*Sine(2*Phase)+.24f*Sine(3*Phase)+.1f*Sine(5*Phase));
	}
	static int Degree(bool Minor,int D)
	{
		static const int Scales[2][7]={{0,2,4,5,7,9,11},{0,2,3,5,7,8,10}};
		const int Oct=D>=0?D/7:-((6-D)/7);
		return Scales[Minor][D-Oct*7]+12*Oct;
	}
	void Trigger(const FStation& St,const FTrack& Tr)
	{
		const int Bit=1<<Step, Chord=Tr.Chords[Bar%4];
		const bool Fill=Bar%8==7 && Step>=12;
		// Sparse opening, so tracks build up.
		const bool Beat=Bar>=2;
		if(Beat && (St.Kick&Bit)) KickAge=0;
		if(Beat && ((St.Snare&Bit) || (Fill && St.Snare && Step%2==0))) SnareAge=0;
		if(St.Hat&Bit) HatAge=0;
		if(St.Bass&Bit)
		{
			BassAge=0;
			BassHz=Hz(Tr.Root-12+Degree(St.Minor,Chord+(Step==14?4:Step==7?2:0)));
		}
		if(Bar>=4 && Bar%16<14 && (Tr.Lead&Bit))
		{
			LeadAge=0;
			const int Steps=(Step*Tr.Contour+Bar*(Tr.Contour+1))%8;
			LeadHz=Hz(Tr.Root+12+Degree(St.Minor,Chord+(Steps<5?Steps:8-Steps)));
		}
		if(Step==0) for(int I=0;I<3;++I)
		{
			PadTarget[I]=Hz(Tr.Root+Degree(St.Minor,Chord+2*I));
			if(PadHz[I]<=0) PadHz[I]=PadTarget[I];
		}
	}

	int AskedStation=0, AskedTrack=0, WantStation=0, WantTrack=0, Playing=0, Track=0;
	int Step=-1, Bar=0, Advanced=0;
	float Level=0, StepClock=0, ChimeTime=10;
	float KickAge=1, SnareAge=1, HatAge=1, BassAge=9, LeadAge=9, HatLow=0;
	float BassPhase=0, LeadPhase=0, ChimePhase=0, BassHz=55, LeadHz=220;
	float PadPhase[3]={}, PadHz[3]={}, PadTarget[3]={};
	uint32_t Noise=22222u;
};

/** Small helmet speaker: no deep bass, no top end. */
class FHelmetSpeaker
{
public:
	float Next(float In,float Dt)
	{
		Low+=(In-Low)*std::min(1.f,Dt*1500.f);          // below about 240 Hz
		Top+=((In-Low)-Top)*std::min(1.f,Dt*21000.f);   // above about 3.3 kHz
		return Top*1.35f;
	}
private:
	float Low=0, Top=0;
};

/** Outside sounds through helmet padding. Amount 0 leaves the sound untouched. */
class FHelmetMuffle
{
public:
	float Next(float In,float Dt,float Amount)
	{
		const float K=std::min(1.f,Dt*7500.f); // two poles, about 1.2 kHz
		A+=(In-A)*K; B+=(A-B)*K;
		return In+(B*.9f-In)*Amount*.85f;
	}
private:
	float A=0, B=0;
};
}
