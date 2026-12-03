#include "platform/wiiu/MiiData.hpp"

#include "game/client/render/Renderer.hpp"

#include <string.h>
#include <nn/act/client_cpp.h>
#include <nn/ffl.h>

static FFLResult sAdditionalInfoResult;

void MiiData::CreateSysUserData(int slot)
{
    FFLStoreData storeData;
    FFLAdditionalInfo additionalInfo;
    MiiDataEntry entry;

    nn::act::GetMiiEx(&storeData, slot);

    sAdditionalInfoResult = FFLGetAdditionalInfo(&additionalInfo, FFL_DATA_SOURCE_STORE_DATA, &storeData, 0, TRUE);

    *reinterpret_cast<FFLCreateID*>(entry.mCreatorId) = additionalInfo.creatorID;
    entry.mIsAccountMii = true;
    entry.mIsGuestMii = false;

    nn::act::GetUuidEx(reinterpret_cast<char*>(&entry.mUuid), slot);

    memcpy(entry.mName, additionalInfo.name, sizeof(entry.mName));

    entry.mIconMemory = (void*)gRendererInstance->CreateMiiIconTexture(FFL_DATA_SOURCE_STORE_DATA, &storeData, 0,
                                                                       &entry.mIconTexture);

    mSysUserMiis.push_back(entry);
}

void MiiData::CreateGuestData(int index)
{
    FFLAdditionalInfo additionalInfo;
    MiiDataEntry entry;

    FFLGetAdditionalInfo(&additionalInfo, FFL_DATA_SOURCE_DEFAULT, NULL, index, TRUE);

    *reinterpret_cast<FFLCreateID*>(entry.mCreatorId) = additionalInfo.creatorID;
    entry.mIsAccountMii = false;
    entry.mIsGuestMii = true;

    memcpy(entry.mName, additionalInfo.name, sizeof(entry.mName));

    entry.mIconMemory = (void*)gRendererInstance->CreateMiiIconTexture(FFL_DATA_SOURCE_DEFAULT, NULL, index,
                                                                       &entry.mIconTexture);

    mGuestMiis.push_back(entry);
}

void MiiData::CreateMiiMakerData(int index)
{
    FFLAdditionalInfo additionalInfo;
    MiiDataEntry entry;

    FFLGetAdditionalInfo(&additionalInfo, FFL_DATA_SOURCE_OFFICIAL, NULL, index, TRUE);

    *reinterpret_cast<FFLCreateID*>(entry.mCreatorId) = additionalInfo.creatorID;
    entry.mIsAccountMii = false;
    entry.mIsGuestMii = false;

    memcpy(entry.mName, additionalInfo.name, sizeof(entry.mName));

    entry.mIconMemory = (void*)gRendererInstance->CreateMiiIconTexture(FFL_DATA_SOURCE_OFFICIAL, NULL, index,
                                                                       &entry.mIconTexture);

    mMiiMakerMiis.push_back(entry);
}

void MiiData::LoadAllData()
{
    if (!gRendererInstance->InitFFL())
    {
        int accountCount = nn::act::GetNumOfAccounts();
        for (int i = 0; i < accountCount; ++i)
        {
            int slot = i + 1;
            if (!nn::act::IsSlotOccupied(slot))
                continue;

            MiiDataEntry entry;
            memset(&entry, 0, sizeof(entry));
            entry.mIconTexture = -1;
            entry.mIconMemory = NULL;
            entry.mIsAccountMii = true;
            entry.mIsGuestMii = false;
            nn::act::GetUuidEx(reinterpret_cast<char*>(&entry.mUuid), slot);

            int16_t miiName[11];
            memset(miiName, 0, sizeof(miiName));
            nn::act::GetMiiNameEx(miiName, slot);
            if (miiName[0] != 0)
            {
                memcpy(entry.mName, miiName, sizeof(entry.mName));
                entry.mName[10] = 0;
            }
            else
            {
                static const unsigned short defaultName[9] = {'P', 'l', 'a', 'y', 'e', 'r', ' ', '1', 0};
                memcpy(entry.mName, defaultName, sizeof(defaultName));
                entry.mName[7] = static_cast<unsigned short>('0' + (slot % 10));
            }

            entry.mCreatorId[0] = static_cast<unsigned char>(slot);
            entry.mCreatorId[1] = 1;
            mSysUserMiis.push_back(entry);
        }

        if (mSysUserMiis.empty())
        {
            MiiDataEntry entry;
            memset(&entry, 0, sizeof(entry));
            entry.mIconTexture = -1;
            entry.mIconMemory = NULL;
            entry.mIsAccountMii = true;
            entry.mIsGuestMii = false;
            static const unsigned short defaultName[7] = {'P', 'l', 'a', 'y', 'e', 'r', 0};
            memcpy(entry.mName, defaultName, sizeof(defaultName));
            entry.mCreatorId[0] = 1;
            entry.mCreatorId[1] = 1;
            mSysUserMiis.push_back(entry);
        }

        for (int guestIndex = 0; guestIndex < 6; ++guestIndex)
        {
            MiiDataEntry entry;
            memset(&entry, 0, sizeof(entry));
            entry.mIconTexture = -1;
            entry.mIconMemory = NULL;
            entry.mIsAccountMii = false;
            entry.mIsGuestMii = true;
            static const unsigned short guestName[8] = {'G', 'u', 'e', 's', 't', ' ', '1', 0};
            memcpy(entry.mName, guestName, sizeof(guestName));
            entry.mName[6] = static_cast<unsigned short>('1' + guestIndex);
            entry.mCreatorId[0] = static_cast<unsigned char>(0x80 + guestIndex);
            entry.mCreatorId[1] = 2;
            mGuestMiis.push_back(entry);
        }
        return;
    }

    int accountCount = nn::act::GetNumOfAccounts();

    for (int i = 0; i < accountCount; ++i)
    {
        int slot = i + 1;
        if (nn::act::IsSlotOccupied(slot))
        {
            CreateSysUserData(slot);
        }
    }

    int officialDataCount = FFLGetAvailableOfficialDataNum();
    int foundCount = 0;

    for (int index = 0; index < 3000; ++index)
    {
        if (FFLIsAvailableOfficialData(index))
        {
            if (FFLIsRegularOfficialData(index))
            {
                CreateMiiMakerData(index);
            }

            ++foundCount;

            if (foundCount >= officialDataCount)
            {
                break;
            }
        }
    }

    for (int guestIndex = 0; guestIndex < 6; ++guestIndex)
    {
        CreateGuestData(guestIndex);
    }

    gRendererInstance->ShutdownFFL();
}

void MiiData::FreeAllData()
{
    for (int i = 0; i < mSysUserMiis.size(); ++i)
    {
        if (mSysUserMiis[i].mIconTexture >= 0 && mSysUserMiis[i].mIconMemory != NULL)
            gRendererInstance->FreeMiiIconTexture(mSysUserMiis[i].mIconTexture, mSysUserMiis[i].mIconMemory);
    }

    mSysUserMiis.clear();

    for (int i = 0; i < mGuestMiis.size(); ++i)
    {
        if (mGuestMiis[i].mIconTexture >= 0 && mGuestMiis[i].mIconMemory != NULL)
            gRendererInstance->FreeMiiIconTexture(mGuestMiis[i].mIconTexture, mGuestMiis[i].mIconMemory);
    }

    mGuestMiis.clear();

    for (int i = 0; i < mMiiMakerMiis.size(); ++i)
    {
        if (mMiiMakerMiis[i].mIconTexture >= 0 && mMiiMakerMiis[i].mIconMemory != NULL)
            gRendererInstance->FreeMiiIconTexture(mMiiMakerMiis[i].mIconTexture, mMiiMakerMiis[i].mIconMemory);
    }

    mMiiMakerMiis.clear();
}
