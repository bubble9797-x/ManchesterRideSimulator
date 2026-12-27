#include "Audio/MRRadioComponent.h"

UMRRadioComponent::UMRRadioComponent(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	NumChannels=1;
	bAutoActivate=false;
	bAllowSpatialization=false;
	bOverrideAttenuation=true;
	AttenuationOverrides.bAttenuate=true;
	AttenuationOverrides.AttenuationShapeExtents=FVector(250);
	AttenuationOverrides.FalloffDistance=2500;
}

void UMRRadioComponent::Play(int32 Station,int32 Track,float Volume,bool bFromBike,bool bHelmetSpeaker)
{
	TargetStation.store(FMath::Clamp(Station,0,MRRadio::StationCount));
	TargetTrack.store(Track);
	TargetGain.store(Station?FMath::Clamp(Volume,0.f,1.f):0.f);
	HelmetSpeaker.store(bHelmetSpeaker && !bFromBike);
	if(Station)
	{
		SilentSince=0;
		// The engine reads this only when playback starts.
		if(bool(bAllowSpatialization)!=bFromBike)
		{
			if(IsPlaying()) Stop();
			bAllowSpatialization=bFromBike;
		}
		if(!IsPlaying()) Start();
		return;
	}
	// Leave time to fade before releasing the voice.
	if(!IsPlaying()) return;
	const double Now=FPlatformTime::Seconds();
	if(SilentSince<=0) SilentSince=Now;
	else if(Now-SilentSince>1.5) Stop();
}

bool UMRRadioComponent::Init(int32& SampleRate)
{
	NumChannels=1;
	Rate=float(SampleRate);
	return true;
}

int32 UMRRadioComponent::OnGenerateAudio(float* OutAudio, int32 NumSamples)
{
	Synth.Request(TargetStation.load(),TargetTrack.load());
	if(ChimeRequest.exchange(false)) Synth.Chime();
	const float Gain=TargetGain.load(), Dt=1.f/Rate, WantSpeaker=HelmetSpeaker.load()?1.f:0.f;
	for(int32 I=0;I<NumSamples;++I)
	{
		SpeakerMix+=(WantSpeaker-SpeakerMix)*FMath::Min(1.f,Dt*8.f);
		const float Dry=Synth.Next(Dt,Gain);
		OutAudio[I]=FMath::Clamp(FMath::Lerp(Dry,Speaker.Next(Dry,Dt),SpeakerMix),-1.f,1.f);
	}
	AdvanceCount.store(Synth.Advances());
	return NumSamples;
}
