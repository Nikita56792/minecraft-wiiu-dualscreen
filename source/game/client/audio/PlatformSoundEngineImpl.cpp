#include "game/client/audio/PlatformSoundEngineImpl.hpp"

#include <stdio.h>
#include <string.h>

#include "platform/wiiu/C4JThreadImpl.hpp"

#include "vendor/MilesRib.hpp"

extern "C" void AXInit();
extern "C" void MIXInit();

extern "C" int BinkADec_RIB_Main(unsigned int uiProvider, int iUpDown,
                                 RIB_ALLOC_PROVIDER_HANDLE_CALLBACK pAllocProviderHandle,
                                 RIB_REGISTER_INTERFACE_CALLBACK pRegisterInterface,
                                 RIB_UNREGISTER_INTERFACE_CALLBACK pUnregisterInterface);

#include "platform/wiiu/WiiUMilesFileSystem.hpp"
#include "game/client/audio/FalloffGraph.hpp"
#include "vendor/MilesApi.hpp"
#include "vendor/MilesEventExec.hpp"

extern "C" void AIL_startup();
extern "C" void AIL_shutdown();
extern "C" const char* AIL_last_error();
extern "C" int AIL_set_sample_is_3D(_SAMPLE* pSample, int iIs3D);
extern "C" unsigned int AIL_enqueue_event_start();
extern "C" unsigned int AIL_enqueue_event_buffer(unsigned int* puiQueue, void* pData, int iDataSize, int iFlags);
extern "C" void AIL_enqueue_event_end_named(unsigned int uiQueue, const char* pEventName);

extern "C" void MilesSetEventErrorCallback(void (*pCallback)(long long, const char*));

static char szSoundPath[] = "WiiU/Sound/";

#include <coreinit/memdefaultheap.h>

extern "C" void* platform_alloc(unsigned int uiSize)
{
    return MEMAllocFromDefaultHeapEx(uiSize, 0x40);
}

extern "C" void platform_free(void* pBlock)
{
    MEMFreeToDefaultHeap(pBlock);
}

PlatformSoundEngineImpl::PlatformSoundEngineImpl()
{
    m_pStream = NULL;
    m_pStreamDRC = NULL;
    m_pDigitalDriver = NULL;
    m_separateOutputs = false;
}

PlatformSoundEngineImpl::~PlatformSoundEngineImpl()
{
}

int PlatformSoundEngineImpl::initAX(void* pArg)
{
    AXInit();
    return 0;
}

void PlatformSoundEngineImpl::ErrorCallback(long long iErrorCode, const char* pErrorText)
{
    AIL_last_error();
}

float PlatformSoundEngineImpl::custom_falloff_function(_SAMPLE* pSample, float fDistance, float fRolloffFactor,
                                                       float fMinDistance, float fMaxDistance)
{
    if (fMaxDistance == 10000.0f)
    {
        return 1.0f;
    }

    float fVolume = 1.0f - fDistance / fMaxDistance;

    if (fVolume < 0.0f)
    {
        fVolume = 0.0f;
    }
    else if (fVolume > 1.0f)
    {
        fVolume = 1.0f;
    }

    return fVolume;
}

void PlatformSoundEngineImpl::init(char* pSoundBankPath, SoundBankLoadedCallback pSoundBankLoaded)
{
    C4JThreadImpl* pAXInitThread;
    RADSS_OPEN_DRIVER_CALLBACK pProvider;
    char szSoundBankFile[256];

    RIB_load_static_provider_library(BinkADec_RIB_Main, "BinkADec");

    pAXInitThread = new C4JThreadImpl(initAX, NULL, "AXInitThread", 0);
    pAXInitThread->SetProcessor(2);
    pAXInitThread->Run();
    pAXInitThread->WaitForCompletion(-1);
    delete pAXInitThread;

    MIXInit();

    AIL_set_file_callbacks(file_open_callback, file_close_callback, file_seek_callback, file_read_callback);
    AIL_startup();

    pProvider = AIL_output_ax(3);

    m_pDigitalDriver = AIL_open_generic_digital_driver(32000, 16, 128, 0, pProvider);

    if (m_pDigitalDriver == NULL)
    {
        AIL_shutdown();
        return;
    }

    MilesSetEventErrorCallback(ErrorCallback);
    AIL_set_3D_rolloff_factor(m_pDigitalDriver, 1.0f);

    if (MilesStartupEventSystem(m_pDigitalDriver, 0x20000, 0, 0x40000) == 0)
    {
        AIL_close_digital_driver(m_pDigitalDriver);
        AIL_shutdown();
        return;
    }

    sprintf(szSoundBankFile, "%s", szSoundPath);
    strcat(szSoundBankFile, "Minecraft.msscmp");

    m_pSoundBank = MilesAddSoundBank(szSoundBankFile, 0);

    if (m_pSoundBank == NULL)
    {
        AIL_last_error();
        AIL_close_digital_driver(m_pDigitalDriver);
        AIL_shutdown();
        return;
    }

    MilesEnqueueEventByName("Minecraft/CacheSounds");
}

void PlatformSoundEngineImpl::tick(void* pUserData, float fListenerX, float fListenerY, float fListenerZ,
                                   float fListenerForwardX, float fListenerForwardY, float fListenerForwardZ,
                                   ConfigureSoundCallback pConfigureSound, UpdateSoundCallback pUpdateSound,
                                   RouteToDRCCallback pRouteToDRC, bool separateOutputs, bool* pbSystemMusicPlaying)
{
    SoundInstanceInfo info;
    unsigned int uiNext;

    *pbSystemMusicPlaying = false;
    m_separateOutputs = separateOutputs;

    AIL_set_listener_3D_position(m_pDigitalDriver, fListenerX, fListenerY, fListenerZ);
    AIL_set_listener_3D_orientation(m_pDigitalDriver, fListenerForwardX, fListenerForwardY, fListenerForwardZ, 0.0f,
                                    1.0f, 0.0f);

    MilesBeginEventQueueProcessing();

    uiNext = 0xFFFFFFFF;

    while (MilesEnumerateSoundInstances(NULL, &uiNext, 0, NULL, 0, 0, &info) != 0)
    {
        const bool gamePad = pRouteToDRC(pUserData, const_cast<void*>(info.m_selectionData));
        info.m_sample->outputToDRC = gamePad;
        info.m_sample->separateOutputs = m_separateOutputs;

        switch (info.m_state)
        {
        case 1:
        {
            bool bIs3D;
            float fMinDistance;
            float fPlaybackRate;
            float fX;
            float fY;
            float fZ;
            float fVolume;

            pConfigureSound(pUserData, const_cast<void*>(info.m_selectionData), gamePad, &bIs3D, &fMinDistance, &fPlaybackRate,
                            &fX, &fY, &fZ, &fVolume);

            AIL_register_falloff_function_callback(info.m_sample, custom_falloff_function);

            if (fPlaybackRate != 0.0f)
            {
                AIL_set_sample_playback_rate_factor(info.m_sample, fPlaybackRate);
            }

            if (bIs3D)
            {
                AIL_set_sample_is_3D(info.m_sample, 1);
                AIL_set_sample_3D_distances(info.m_sample, fMinDistance, 1.0f, 0);
                AIL_set_sample_3D_position(info.m_sample, fX, fY, fZ);
            }
            else
            {
                AIL_set_sample_is_3D(info.m_sample, 0);
            }

            AIL_set_sample_volume_levels(info.m_sample, fVolume, fVolume);

            pUpdateSound(pUserData, const_cast<void*>(info.m_selectionData), gamePad, &bIs3D, 0, &fX, &fY, &fZ, &fVolume);
            break;
        }
        case 4:
        {
            bool bIs3D;
            float fX;
            float fY;
            float fZ;
            float fVolume;

            pUpdateSound(pUserData, const_cast<void*>(info.m_selectionData), gamePad, &bIs3D, 2, &fX, &fY, &fZ, &fVolume);
            break;
        }
        default:
        {
            bool bIs3D;
            float fX;
            float fY;
            float fZ;
            float fVolume;

            pUpdateSound(pUserData, const_cast<void*>(info.m_selectionData), gamePad, &bIs3D, 1, &fX, &fY, &fZ, &fVolume);

            if (bIs3D)
            {
                AIL_set_sample_3D_position(info.m_sample, fX, fY, fZ);
            }

            AIL_set_sample_volume_levels(info.m_sample, fVolume, fVolume);
            break;
        }
        }
    }

    MilesCompleteEventQueueProcessing();
}

void PlatformSoundEngineImpl::startSound(void* pSoundData, int iSoundDataSize, char* pEventName)
{
    unsigned int uiQueue;

    uiQueue = AIL_enqueue_event_start();
    AIL_enqueue_event_buffer(&uiQueue, pSoundData, iSoundDataSize, 0);
    AIL_enqueue_event_end_named(uiQueue, pEventName);
}

bool PlatformSoundEngineImpl::openStream(char* pFileName)
{
    m_pStreamDRC = AIL_open_stream(m_pDigitalDriver, pFileName, 0);

    if (m_pStreamDRC == NULL)
    {
        return false;
    }

    m_pStream = AIL_open_stream(m_pDigitalDriver, pFileName, 0);

    if (m_pStream == NULL)
    {
        AIL_close_stream(m_pStreamDRC);
        m_pStreamDRC = NULL;
        return false;
    }

    return true;
}

void PlatformSoundEngineImpl::startStream(void* pUserData, ConfigureSoundCallback pConfigureSound)
{
    _STREAM* const streams[] = {m_pStream, m_pStreamDRC};
    for (int output = 0; output < 2; ++output)
    {
        const bool gamePad = output == 1;
        bool bIs3D;
        float fMinDistance, fPlaybackRate, fX, fY, fZ, fVolume;
        pConfigureSound(pUserData, NULL, gamePad, &bIs3D, &fMinDistance, &fPlaybackRate, &fX, &fY, &fZ, &fVolume);

        _SAMPLE* sample = AIL_stream_sample_handle(streams[output]);
        sample->outputToDRC = gamePad;
        sample->separateOutputs = m_separateOutputs;
        AIL_register_falloff_function_callback(sample, custom_falloff_function);
        AIL_set_sample_is_3D(sample, bIs3D);
        if (bIs3D)
        {
            AIL_set_sample_3D_distances(sample, fMinDistance, 1.0f, 0);
            AIL_set_sample_3D_position(sample, fX, fY, fZ);
        }
        AIL_set_sample_playback_rate_factor(sample, fPlaybackRate);
        AIL_set_sample_volume_levels(sample, fVolume, fVolume);
    }
    AIL_start_stream(m_pStream);
    AIL_start_stream(m_pStreamDRC);
}

void PlatformSoundEngineImpl::setStreamVol(float fVolume)
{
    _SAMPLE* pSample;
    _SAMPLE* pSampleDRC;

    pSample = AIL_stream_sample_handle(m_pStream);
    AIL_set_sample_volume_levels(pSample, fVolume, fVolume);

    pSampleDRC = AIL_stream_sample_handle(m_pStreamDRC);
    pSampleDRC->outputToDRC = true;
    AIL_set_sample_volume_levels(pSampleDRC, fVolume, fVolume);
}

void PlatformSoundEngineImpl::stopStream()
{
    AIL_pause_stream(m_pStream, 1);
    AIL_close_stream(m_pStream);
    m_pStream = NULL;

    AIL_pause_stream(m_pStreamDRC, 1);
    AIL_close_stream(m_pStreamDRC);
    m_pStreamDRC = NULL;
}

void PlatformSoundEngineImpl::updateStreamPos(void* pUserData, UpdateSoundCallback pUpdateSound)
{
    _STREAM* const streams[] = {m_pStream, m_pStreamDRC};
    for (int output = 0; output < 2; ++output)
    {
        if (streams[output] == NULL)
            continue;
        bool bIs3D;
        float fX, fY, fZ, fVolume;
        pUpdateSound(pUserData, NULL, output == 1, &bIs3D, 1, &fX, &fY, &fZ, &fVolume);
        _SAMPLE* sample = AIL_stream_sample_handle(streams[output]);
        sample->separateOutputs = m_separateOutputs;
        if (bIs3D)
            AIL_set_sample_3D_position(sample, fX, fY, fZ);
    }
}

bool PlatformSoundEngineImpl::isStreamComplete()
{
    if (m_pStream != NULL && AIL_stream_status(m_pStream) == 2)
    {
        AIL_close_stream(m_pStream);
        m_pStream = NULL;
        AIL_close_stream(m_pStreamDRC);
        m_pStreamDRC = NULL;
        return true;
    }

    return false;
}

void PlatformSoundEngineImpl::shutdown()
{
    AIL_shutdown();
}
