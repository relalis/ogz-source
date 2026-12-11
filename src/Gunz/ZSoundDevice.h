#pragma once

// Audio backend built on miniaudio (replaces FMOD 3.x / DirectSound).
// The interface mirrors what ZSoundEngine used from the former FMOD wrapper.

#include "RTypes.h"
#include <memory>

struct ZSoundSample;

typedef void(ZSOUND_CALLBACK)(void* pCallbackContext);

enum ZSoundLoadFlags
{
	ZSND_3D     = 1 << 0,	// positional (mono) sample
	ZSND_2D     = 1 << 1,	// plain stereo/mono, no spatialisation
	ZSND_LOOP   = 1 << 2,
};

class ZSoundDevice
{
public:
	ZSoundDevice();
	~ZSoundDevice();

	bool Create(HWND hwnd, int maxrate = 44100, int maxchannels = 32);
	void Close();

	// Effects
	ZSoundSample* LoadWave(const char* szSoundFileName, int Flags);
	void Free(ZSoundSample* pFS);
	int Play(ZSoundSample* pFS, int nVol, int nPriority, bool bLoop);
	int Play(ZSoundSample* pFS, const rvector* pos, const rvector* vel, int vol, int priority, bool bPlayer, bool bLoop = false);
	void StopSound(int iChannel);
	void StopSound();
	void SetVolume(int vol);					// 0..255, applies to every playing effect
	void SetVolume(int iChannel, int vol);
	void SetMute(bool m);
	void SetMute(int iChannel, bool m);
	void SetSamplingBits(ZSoundSample* pFS, bool b8Bits);
	bool IsPlaying(int iChannel);
	int GetChannelsPlaying();

	// 3D
	void SetRollFactor(float f = 1.0f);
	void SetDistanceFactor(float f = 1.0f);
	void SetDopplerFactor(float f = 1.0f);
	void SetListener(rvector& pos, rvector& vel, float fx, float fy, float fz, float ux, float uy, float uz);
	void SetListener(rvector* pos, rvector* vel, float fx, float fy, float fz, float ux, float uy, float uz);
	void Update();
	void SetMinMaxDistance(ZSoundSample* pFS, float min, float max);
	void SetMinMaxDistance(int nChannel, float min, float max);
	void Set3DAttributes(int nChannel, const float* pos, const float* vel);

	// 2D
	void SetPan(int iChannel, float Pan /*-1~1*/);

	// Info
	const char* GetDriverName(int id);
	unsigned int GetNumDriver() const;
	const char* GetStreamName();

	// Music
	void StopMusic();
	void CloseMusic();
	void PlayMusic(bool bLoop);
	void SetMusicVolume(int vol);
	void SetMusicMute(bool m);
	bool OpenStream(void* pData, int Length);
	void SetMusicEndCallback(ZSOUND_CALLBACK* func, void* pContext);

	static ZSoundDevice* GetInstance();

private:
	struct Impl;
	std::unique_ptr<Impl> m;
};

ZSoundDevice* ZGetSoundDevice();
