// Dead Rising 3: no startup crash with many unpacked files
// At startup the game lists every loose file below data\ in a table sized by "Max File Infos" in
// data\data_budgets.csv (13000). With more files (unpacked archives, or an update\ folder, which Ultimate ASI
// Loader 10 shows inside data\) it writes past the end of the table and crashes. This makes the table grow as
// needed, so every file stays listed.
// Made for deadrising3.exe from Steam; with another exe the loader reports a missing pattern and nothing changes.
// Install: scripts\LooseFileLimit.cxx, with Ultimate ASI Loader 10.0.1 or newer as dinput8.dll.
#include <cstdint>
#include <cstring>
#include <safetyhook.hpp>
#include <Hooking.Patterns.h>

struct FileInfo
{
    uint32_t hash;
    uint32_t size;
    uint64_t offset;
};

struct FileIndex
{
    int64_t hash;
    int64_t info;
};

// The game's file layout cache: the file list and a sorted index into it
struct FileLayoutCache
{
    int64_t numIndex;    // +0x00
    int64_t maxIndex;    // +0x08
    uint8_t indexSorted; // +0x10
    FileIndex* index;    // +0x18
    FileInfo* infos;     // +0x20
    void* otherInfos;    // +0x28
    int32_t unknown;     // +0x30
    int32_t numInfos;    // +0x34
    int32_t maxInfos;    // +0x38
    int32_t mode;        // +0x3C
};
static_assert(sizeof(FileLayoutCache) == 0x40, "FileLayoutCache");

// The game's allocator: size, heap, category, tag, name, file, line, alignment, flags
typedef void* (*Alloc_t)(uint64_t size, int32_t heap, int32_t category, uint32_t tag, const char* name, const char* file,
                         uint32_t line, uint64_t alignment, int32_t flags);
typedef void (*Free_t)(void* memory);

Alloc_t allocate = nullptr;
Free_t release = nullptr;
SafetyHookMid appendHook{};

uintptr_t FollowCall(void* call)
{
    return (uintptr_t)call + 5 + *(int32_t*)((uintptr_t)call + 1);
}

// Moves the lists into arrays twice the size, made and freed by the game's own allocator
void Grow(FileLayoutCache* cache)
{
    int64_t count = (int64_t)cache->maxInfos * 2;
    FileInfo* infos = (FileInfo*)allocate(count * sizeof(FileInfo), 2, 3, 28, "Cached File Info[]", "", 0, 16, 0);
    FileIndex* index = (FileIndex*)allocate(count * sizeof(FileIndex), 2, 0, 28, "File Name Hash To Size And Offset Map", "", 0, 16, 0);
    if (!infos || !index)
    {
        release(infos);
        release(index);
        return;
    }

    // New entries start empty, as the constructor leaves them
    for (int64_t i = cache->numInfos; i < count; ++i)
    {
        infos[i].hash = 0xFFFFFFFF;
        infos[i].size = 0;
        infos[i].offset = 0;
    }
    memcpy(infos, cache->infos, (size_t)cache->numInfos * sizeof(FileInfo));
    memcpy(index, cache->index, (size_t)cache->numIndex * sizeof(FileIndex));

    FileInfo* oldInfos = cache->infos;
    FileIndex* oldIndex = cache->index;
    cache->infos = infos;
    cache->maxInfos = (int32_t)count;
    cache->index = index;
    cache->maxIndex = count;
    release(oldInfos);
    release(oldIndex);
}

void Init()
{
    // The cache's constructor allocates the file list with the game's allocator
    allocate = (Alloc_t)FollowCall(hook::get_pattern("44 8D 46 03 48 F7 E7 48 0F 40 C5 8D 56 02 48 8B C8 E8", 17));

    // Clearing the cache frees its lists
    release = (Free_t)FollowCall(hook::get_pattern("33 FF 48 8B D9 48 89 79 08 48 89 39 40 88 79 10 48 8B 49 18 48 85 C9 74 05 E8", 25));

    // The folder scan stores each new file at infos[numInfos] without checking the size: grow first when full
    appendHook = safetyhook::create_mid(hook::get_pattern("48 63 43 34 48 8B 0D ? ? ? ? 48 C1 E0 04"), [](SafetyHookContext& regs)
    {
        FileLayoutCache* cache = (FileLayoutCache*)regs.rbx;
        if (cache->numInfos >= cache->maxInfos)
            Grow(cache);
    });
}
