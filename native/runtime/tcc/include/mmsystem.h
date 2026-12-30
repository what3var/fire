/* fire: the waves of winmm.dll for TinyCC on Windows, whose headers lack mmsystem.h - what the audio package uses, as the Windows SDK declares it;
 * with every compiler that has its own this folder is not on the include path (winsock2.h beside it says more). */
#ifndef _INC_MMSYSTEM
#define _INC_MMSYSTEM
#include <windows.h>
#include <pshpack1.h>
#define MAXPNAMELEN 32
#define MAXERRORLENGTH 256
#define MMSYSERR_NOERROR 0
#define MMSYSERR_ERROR 1
#define MMSYSERR_BADDEVICEID 2
#define MMSYSERR_ALLOCATED 4
#define MMSYSERR_NODRIVER 6
#define WAVERR_BADFORMAT 32
#define CALLBACK_NULL 0x00000000l
#define WAVE_MAPPER ((UINT)-1)
#define WAVE_FORMAT_PCM 1
#define WHDR_DONE 0x00000001
#define WHDR_PREPARED 0x00000002
typedef UINT MMRESULT;
typedef UINT MMVERSION;
DECLARE_HANDLE(HWAVEOUT);
DECLARE_HANDLE(HWAVEIN);
typedef HWAVEOUT* LPHWAVEOUT;
typedef HWAVEIN* LPHWAVEIN;
typedef struct tWAVEFORMATEX { WORD wFormatTag, nChannels; DWORD nSamplesPerSec, nAvgBytesPerSec; WORD nBlockAlign, wBitsPerSample, cbSize; } WAVEFORMATEX, *LPWAVEFORMATEX;
typedef struct wavehdr_tag { LPSTR lpData; DWORD dwBufferLength, dwBytesRecorded; DWORD_PTR dwUser; DWORD dwFlags, dwLoops; struct wavehdr_tag* lpNext; DWORD_PTR reserved; } WAVEHDR, *LPWAVEHDR;
typedef struct tagWAVEOUTCAPSA { WORD wMid, wPid; MMVERSION vDriverVersion; CHAR szPname[MAXPNAMELEN]; DWORD dwFormats; WORD wChannels, wReserved1; DWORD dwSupport; } WAVEOUTCAPSA, *LPWAVEOUTCAPSA;
typedef struct tagWAVEINCAPSA { WORD wMid, wPid; MMVERSION vDriverVersion; CHAR szPname[MAXPNAMELEN]; DWORD dwFormats; WORD wChannels, wReserved1; } WAVEINCAPSA, *LPWAVEINCAPSA;
#include <poppack.h>
UINT WINAPI waveOutGetNumDevs(void);
MMRESULT WINAPI waveOutGetDevCapsA(UINT_PTR device, LPWAVEOUTCAPSA caps, UINT size);
MMRESULT WINAPI waveOutGetErrorTextA(MMRESULT error, LPSTR text, UINT size);
MMRESULT WINAPI waveOutOpen(LPHWAVEOUT wave, UINT device, const WAVEFORMATEX* format, DWORD_PTR callback, DWORD_PTR instance, DWORD flags);
MMRESULT WINAPI waveOutClose(HWAVEOUT wave);
MMRESULT WINAPI waveOutPrepareHeader(HWAVEOUT wave, LPWAVEHDR header, UINT size);
MMRESULT WINAPI waveOutUnprepareHeader(HWAVEOUT wave, LPWAVEHDR header, UINT size);
MMRESULT WINAPI waveOutWrite(HWAVEOUT wave, LPWAVEHDR header, UINT size);
MMRESULT WINAPI waveOutReset(HWAVEOUT wave);
UINT WINAPI waveInGetNumDevs(void);
MMRESULT WINAPI waveInGetDevCapsA(UINT_PTR device, LPWAVEINCAPSA caps, UINT size);
MMRESULT WINAPI waveInOpen(LPHWAVEIN wave, UINT device, const WAVEFORMATEX* format, DWORD_PTR callback, DWORD_PTR instance, DWORD flags);
MMRESULT WINAPI waveInClose(HWAVEIN wave);
MMRESULT WINAPI waveInPrepareHeader(HWAVEIN wave, LPWAVEHDR header, UINT size);
MMRESULT WINAPI waveInUnprepareHeader(HWAVEIN wave, LPWAVEHDR header, UINT size);
MMRESULT WINAPI waveInAddBuffer(HWAVEIN wave, LPWAVEHDR header, UINT size);
MMRESULT WINAPI waveInStart(HWAVEIN wave);
MMRESULT WINAPI waveInReset(HWAVEIN wave);
#endif
