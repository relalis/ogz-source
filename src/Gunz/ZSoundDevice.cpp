#include "stdafx.h"
#include "ZApplication.h"
#include "ZSoundDevice.h"
#include "MDebug.h"
#include "MZFileSystem.h"

#include "miniaudio.h"

#define STB_VORBIS_NO_PUSHDATA_API
#define STB_VORBIS_HEADER_ONLY
#include "stb_vorbis.c"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <string>
#include <vector>

struct ZSoundSample
{
	std::vector<unsigned char> Pcm;
	ma_format Format = ma_format_s16;
	ma_uint32 Channels = 1;
	ma_uint32 SampleRate = 44100;
	ma_uint64 Frames = 0;
	bool b3D = true;
	bool bLoop = false;
	float MinDist = 300.f;
	float MaxDist = 1000000000.f;
};

namespace
{

constexpr int kMaxChannels = 64;

struct Channel
{
	ma_sound Sound{};
	ma_audio_buffer_ref Ref{};
	bool Inited = false;
	unsigned Serial = 0;
	int Priority = 0;
	int Volume = 255;
	ZSoundSample* Sample = nullptr;
};

// Handle layout: (serial << 8) | slot, so a stale handle never controls a reused slot.
int MakeHandle(unsigned Serial, int Slot) { return static_cast<int>(((Serial & 0x7FFFFF) << 8) | static_cast<unsigned>(Slot)); }

// Gunz uses a left-handed, Z-up world; miniaudio is right-handed. Mirroring X converts
// between them so left/right panning stays correct.
void ToAudio(const float* v, float& x, float& y, float& z) { x = -v[0]; y = v[1]; z = v[2]; }

bool DecodeOgg(const void* Data, size_t Size, ZSoundSample& Out)
{
	int Channels = 0, Rate = 0;
	short* Pcm = nullptr;
	int Frames = stb_vorbis_decode_memory(static_cast<const unsigned char*>(Data), static_cast<int>(Size), &Channels, &Rate, &Pcm);
	if (Frames <= 0 || !Pcm)
		return false;
	Out.Format = ma_format_s16;
	Out.Channels = static_cast<ma_uint32>(Channels);
	Out.SampleRate = static_cast<ma_uint32>(Rate);
	Out.Frames = static_cast<ma_uint64>(Frames);
	Out.Pcm.assign(reinterpret_cast<unsigned char*>(Pcm), reinterpret_cast<unsigned char*>(Pcm) + size_t(Frames) * Channels * sizeof(short));
	free(Pcm);
	return true;
}

bool DecodeAny(const void* Data, size_t Size, ZSoundSample& Out)
{
	if (Size >= 4 && memcmp(Data, "OggS", 4) == 0)
		return DecodeOgg(Data, Size, Out);

	ma_decoder_config Config = ma_decoder_config_init(ma_format_s16, 0, 0);
	ma_uint64 Frames = 0;
	void* Pcm = nullptr;
	if (ma_decode_memory(Data, Size, &Config, &Frames, &Pcm) != MA_SUCCESS)
		return false;
	Out.Format = ma_format_s16;
	Out.Channels = Config.channels;
	Out.SampleRate = Config.sampleRate;
	Out.Frames = Frames;
	Out.Pcm.assign(static_cast<unsigned char*>(Pcm), static_cast<unsigned char*>(Pcm) + size_t(Frames) * Config.channels * sizeof(short));
	ma_free(Pcm, nullptr);
	return true;
}

} // namespace

struct ZSoundDevice::Impl
{
	ma_engine Engine{};
	bool Ready = false;
	Channel Channels[kMaxChannels];
	unsigned NextSerial = 1;
	float Rolloff = 1.0f;
	bool Muted = false;

	// Music
	ZSoundSample Music;
	bool MusicOpen = false;
	Channel MusicChannel;
	int MusicVolume = 255;
	bool MusicLoop = true;
	bool MusicMuted = false;
	ZSOUND_CALLBACK* MusicEndFn = nullptr;
	void* MusicCtx = nullptr;
	std::atomic<bool> MusicEnded{ false };

	Channel* Find(int Handle)
	{
		if (Handle < 0) return nullptr;
		int Slot = Handle & 0xFF;
		if (Slot >= kMaxChannels) return nullptr;
		auto& C = Channels[Slot];
		if (!C.Inited || (C.Serial & 0x7FFFFF) != (static_cast<unsigned>(Handle) >> 8)) return nullptr;
		return &C;
	}

	static bool Finished(Channel& C)
	{
		return !C.Inited || ma_sound_at_end(&C.Sound);
	}

	void Release(Channel& C)
	{
		if (C.Inited)
		{
			ma_sound_uninit(&C.Sound);
			C.Inited = false;
		}
		C.Sample = nullptr;
	}

	void ReapFinished()
	{
		for (auto& C : Channels)
			if (C.Inited && Finished(C))
				Release(C);
	}

	float Gain(int Vol) const { return std::clamp(Vol, 0, 255) / 255.0f; }
};

static ZSoundDevice g_Instance;

ZSoundDevice* ZSoundDevice::GetInstance() { return &g_Instance; }
ZSoundDevice* ZGetSoundDevice() { return ZSoundDevice::GetInstance(); }

ZSoundDevice::ZSoundDevice() : m(new Impl) {}
ZSoundDevice::~ZSoundDevice() = default;

bool ZSoundDevice::Create(HWND, int maxrate, int)
{
	if (m->Ready)
		return true;

	ma_engine_config Config = ma_engine_config_init();
	Config.channels = 2;
	Config.sampleRate = static_cast<ma_uint32>(maxrate);
	Config.listenerCount = 1;
	if (ma_engine_init(&Config, &m->Engine) != MA_SUCCESS)
	{
		mlog("Failed to initialise the audio engine\n");
		return false;
	}
	ma_engine_listener_set_world_up(&m->Engine, 0, 0.f, 0.f, 1.f);
	m->Ready = true;
	return true;
}

void ZSoundDevice::Close()
{
	if (!m->Ready)
		return;
	CloseMusic();
	for (auto& C : m->Channels)
		m->Release(C);
	ma_engine_uninit(&m->Engine);
	m->Ready = false;
}

ZSoundSample* ZSoundDevice::LoadWave(const char* szSoundFileName, int Flags)
{
	MZFile mzf;
	MZFileSystem* pFileSystem = ZApplication::GetFileSystem();
	if (!mzf.Open(szSoundFileName, pFileSystem))
		return nullptr;

	const int Length = mzf.GetLength();
	std::vector<char> Buffer(Length);
	mzf.Read(Buffer.data(), Length);
	mzf.Close();

	auto Sample = std::make_unique<ZSoundSample>();
	if (!DecodeAny(Buffer.data(), Buffer.size(), *Sample))
	{
		mlog("LoadWave: failed to decode %s\n", szSoundFileName);
		return nullptr;
	}
	Sample->b3D = (Flags & ZSND_3D) != 0 && !(Flags & ZSND_2D);
	Sample->bLoop = (Flags & ZSND_LOOP) != 0;
	return Sample.release();
}

void ZSoundDevice::Free(ZSoundSample* pFS)
{
	if (!pFS) return;
	// Channels still playing this sample reference its memory.
	for (auto& C : m->Channels)
		if (C.Inited && C.Sample == pFS)
			m->Release(C);
	delete pFS;
}

int ZSoundDevice::Play(ZSoundSample* pFS, int vol, int priority, bool bLoop)
{
	return Play(pFS, nullptr, nullptr, vol, priority, true, bLoop);
}

int ZSoundDevice::Play(ZSoundSample* pFS, const rvector* pos, const rvector* vel, int vol, int priority, bool bPlayer, bool bLoop)
{
	if (!pFS || !m->Ready) return -1;

	if (bPlayer)
		priority = 200;

	m->ReapFinished();

	int Slot = -1;
	for (int i = 0; i < kMaxChannels; ++i)
		if (!m->Channels[i].Inited) { Slot = i; break; }
	if (Slot < 0)
	{
		// Steal the lowest priority channel if the new sound outranks it.
		int Lowest = priority;
		for (int i = 0; i < kMaxChannels; ++i)
			if (m->Channels[i].Priority < Lowest) { Lowest = m->Channels[i].Priority; Slot = i; }
		if (Slot < 0) return -1;
		m->Release(m->Channels[Slot]);
	}

	auto& C = m->Channels[Slot];
	if (ma_audio_buffer_ref_init(pFS->Format, pFS->Channels, pFS->Pcm.data(), pFS->Frames, &C.Ref) != MA_SUCCESS)
		return -1;

	const bool Positional = pFS->b3D && !bPlayer && pos && pFS->Channels == 1;
	ma_uint32 Flags = MA_SOUND_FLAG_NO_PITCH;
	if (!Positional) Flags |= MA_SOUND_FLAG_NO_SPATIALIZATION;
	if (ma_sound_init_from_data_source(&m->Engine, &C.Ref, Flags, nullptr, &C.Sound) != MA_SUCCESS)
		return -1;

	C.Inited = true;
	C.Serial = m->NextSerial++;
	C.Priority = priority;
	C.Sample = pFS;
	C.Volume = static_cast<int>(bPlayer ? vol * 0.6f : vol);

	ma_sound_set_looping(&C.Sound, (bLoop || pFS->bLoop) ? MA_TRUE : MA_FALSE);
	ma_sound_set_volume(&C.Sound, m->Muted ? 0.f : m->Gain(C.Volume));

	if (Positional)
	{
		float x, y, z;
		ToAudio(reinterpret_cast<const float*>(pos), x, y, z);
		ma_sound_set_position(&C.Sound, x, y, z);
		if (vel)
		{
			ToAudio(reinterpret_cast<const float*>(vel), x, y, z);
			ma_sound_set_velocity(&C.Sound, x, y, z);
		}
		ma_sound_set_attenuation_model(&C.Sound, ma_attenuation_model_inverse);
		ma_sound_set_rolloff(&C.Sound, m->Rolloff);
		ma_sound_set_min_distance(&C.Sound, pFS->MinDist);
		ma_sound_set_max_distance(&C.Sound, pFS->MaxDist);
	}

	ma_sound_start(&C.Sound);
	return MakeHandle(C.Serial, Slot);
}

void ZSoundDevice::StopSound(int iChannel)
{
	if (auto* C = m->Find(iChannel))
		m->Release(*C);
}

void ZSoundDevice::StopSound()
{
	for (auto& C : m->Channels)
		m->Release(C);
}

void ZSoundDevice::SetVolume(int vol)
{
	for (auto& C : m->Channels)
		if (C.Inited)
		{
			C.Volume = vol;
			ma_sound_set_volume(&C.Sound, m->Muted ? 0.f : m->Gain(vol));
		}
}

void ZSoundDevice::SetVolume(int iChannel, int vol)
{
	if (auto* C = m->Find(iChannel))
	{
		C->Volume = vol;
		ma_sound_set_volume(&C->Sound, m->Muted ? 0.f : m->Gain(vol));
	}
}

void ZSoundDevice::SetMute(bool mute)
{
	m->Muted = mute;
	for (auto& C : m->Channels)
		if (C.Inited)
			ma_sound_set_volume(&C.Sound, mute ? 0.f : m->Gain(C.Volume));
}

void ZSoundDevice::SetMute(int iChannel, bool mute)
{
	if (auto* C = m->Find(iChannel))
		ma_sound_set_volume(&C->Sound, mute ? 0.f : m->Gain(C->Volume));
}

void ZSoundDevice::SetSamplingBits(ZSoundSample*, bool)
{
	// 8-bit playback only existed to save bandwidth on old sound cards.
}

bool ZSoundDevice::IsPlaying(int iChannel)
{
	auto* C = m->Find(iChannel);
	return C && !Impl::Finished(*C);
}

int ZSoundDevice::GetChannelsPlaying()
{
	int n = 0;
	for (auto& C : m->Channels)
		if (C.Inited && !Impl::Finished(C)) ++n;
	return n;
}

void ZSoundDevice::SetRollFactor(float f) { m->Rolloff = f; }
void ZSoundDevice::SetDistanceFactor(float) {}	// distances are already in world units
void ZSoundDevice::SetDopplerFactor(float) {}

void ZSoundDevice::SetListener(rvector& pos, rvector& vel, float fx, float fy, float fz, float ux, float uy, float uz)
{
	SetListener(&pos, &vel, fx, fy, fz, ux, uy, uz);
}

void ZSoundDevice::SetListener(rvector* pos, rvector*, float fx, float fy, float fz, float ux, float uy, float uz)
{
	if (!m->Ready || !pos) return;
	float p[3] = { pos->x, pos->y, pos->z }, f[3] = { fx, fy, fz }, u[3] = { ux, uy, uz };
	float x, y, z;
	ToAudio(p, x, y, z); ma_engine_listener_set_position(&m->Engine, 0, x, y, z);
	ToAudio(f, x, y, z); ma_engine_listener_set_direction(&m->Engine, 0, x, y, z);
	ToAudio(u, x, y, z); ma_engine_listener_set_world_up(&m->Engine, 0, x, y, z);
}

void ZSoundDevice::Update()
{
	if (!m->Ready) return;
	m->ReapFinished();
	if (m->MusicEnded.exchange(false) && m->MusicEndFn)
		m->MusicEndFn(m->MusicCtx);
}

void ZSoundDevice::SetMinMaxDistance(ZSoundSample* pFS, float min, float max)
{
	if (!pFS) return;
	pFS->MinDist = min;
	pFS->MaxDist = max;
}

void ZSoundDevice::SetMinMaxDistance(int nChannel, float min, float max)
{
	if (auto* C = m->Find(nChannel))
	{
		ma_sound_set_min_distance(&C->Sound, min);
		ma_sound_set_max_distance(&C->Sound, max);
	}
}

void ZSoundDevice::Set3DAttributes(int nChannel, const float* pos, const float* vel)
{
	auto* C = m->Find(nChannel);
	if (!C || !pos) return;
	float x, y, z;
	ToAudio(pos, x, y, z);
	ma_sound_set_position(&C->Sound, x, y, z);
	if (vel)
	{
		ToAudio(vel, x, y, z);
		ma_sound_set_velocity(&C->Sound, x, y, z);
	}
}

void ZSoundDevice::SetPan(int iChannel, float Pan)
{
	if (auto* C = m->Find(iChannel))
		ma_sound_set_pan(&C->Sound, std::clamp(Pan, -1.0f, 1.0f));
}

const char* ZSoundDevice::GetDriverName(int) { return "Default output device"; }
unsigned int ZSoundDevice::GetNumDriver() const { return 1; }
const char* ZSoundDevice::GetStreamName() { return nullptr; }

// ---- music ----

void ZSoundDevice::StopMusic()
{
	if (m->MusicChannel.Inited)
		ma_sound_stop(&m->MusicChannel.Sound);
}

void ZSoundDevice::CloseMusic()
{
	m->Release(m->MusicChannel);
	m->MusicOpen = false;
	m->Music = ZSoundSample{};
}

static void MusicEndTrampoline(void* UserData, ma_sound*)
{
	static_cast<std::atomic<bool>*>(UserData)->store(true);
}

void ZSoundDevice::PlayMusic(bool bLoop)
{
	if (!m->MusicOpen || !m->Ready) return;

	m->Release(m->MusicChannel);
	auto& C = m->MusicChannel;
	if (ma_audio_buffer_ref_init(m->Music.Format, m->Music.Channels, m->Music.Pcm.data(), m->Music.Frames, &C.Ref) != MA_SUCCESS)
		return;
	if (ma_sound_init_from_data_source(&m->Engine, &C.Ref, MA_SOUND_FLAG_NO_PITCH | MA_SOUND_FLAG_NO_SPATIALIZATION, nullptr, &C.Sound) != MA_SUCCESS)
		return;
	C.Inited = true;
	m->MusicLoop = bLoop;
	ma_sound_set_looping(&C.Sound, bLoop ? MA_TRUE : MA_FALSE);
	ma_sound_set_volume(&C.Sound, m->MusicMuted ? 0.f : m->Gain(m->MusicVolume));
	ma_sound_set_end_callback(&C.Sound, MusicEndTrampoline, &m->MusicEnded);
	ma_sound_start(&C.Sound);
}

void ZSoundDevice::SetMusicVolume(int vol)
{
	m->MusicVolume = vol;
	if (m->MusicChannel.Inited)
		ma_sound_set_volume(&m->MusicChannel.Sound, m->MusicMuted ? 0.f : m->Gain(vol));
}

void ZSoundDevice::SetMusicMute(bool mute)
{
	m->MusicMuted = mute;
	if (m->MusicChannel.Inited)
		ma_sound_set_volume(&m->MusicChannel.Sound, mute ? 0.f : m->Gain(m->MusicVolume));
}

bool ZSoundDevice::OpenStream(void* pData, int Length)
{
	CloseMusic();
	if (!m->Ready) return false;
	if (!DecodeAny(pData, static_cast<size_t>(Length), m->Music))
	{
		mlog("OpenStream: unsupported or corrupt music data\n");
		return false;
	}
	m->MusicOpen = true;
	return true;
}

void ZSoundDevice::SetMusicEndCallback(ZSOUND_CALLBACK* func, void* pContext)
{
	m->MusicEndFn = func;
	m->MusicCtx = pContext;
}
