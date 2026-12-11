// Single translation unit holding the miniaudio implementation.
#define MA_NO_DEVICE_IO_FOR_ENCODING
#define MA_NO_ENCODING
#define MA_NO_GENERATION
#define MINIAUDIO_IMPLEMENTATION
#include "miniaudio.h"

// Ogg Vorbis decoding (music and effects) for ZSoundDevice.
#define STB_VORBIS_NO_PUSHDATA_API
#include "stb_vorbis.c"
