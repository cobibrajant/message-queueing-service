#include "HashMap.h"

#include <stdlib.h>
#include <string.h>

/** Kofa za ključ; cast u unsigned da bi i negativni ključevi dali indeks u [0, bucketCount). */
static int BucketIndex(const HashMap* map, int key)
{
    return (int)((unsigned int)key % (unsigned int)map->bucketCount);
}

/** Vraća čvor sa ključem ili NULL; poziva se pod CS. */
static HashNode* FindNode(const HashMap* map, int key)
{
    for (HashNode* n = map->buckets[BucketIndex(map, key)]; n != NULL; n = n->next)
    {
        if (n->key == key)
            return n;
    }
    return NULL;
}

bool HashMapInit(HashMap* map, int bucketCount)
{
    if (map == NULL)
        return false;

    memset(map, 0, sizeof(*map));
    if (bucketCount <= 0)
        return false;

    map->buckets = (HashNode**)calloc((size_t)bucketCount, sizeof(HashNode*));
    if (map->buckets == NULL)
        return false;

    map->bucketCount = bucketCount;
    InitializeCriticalSection(&map->cs);
    return true;
}

void HashMapDestroy(HashMap* map)
{
    if (map == NULL || map->buckets == NULL)
        return;

    for (int i = 0; i < map->bucketCount; i++)
    {
        HashNode* n = map->buckets[i];
        while (n != NULL)
        {
            HashNode* next = n->next;
            free(n);
            n = next;
        }
    }

    DeleteCriticalSection(&map->cs);
    free(map->buckets);
    memset(map, 0, sizeof(*map));
}

bool HashMapInsert(HashMap* map, int key, void* value)
{
    EnterCriticalSection(&map->cs);
    if (FindNode(map, key) != NULL)
    {
        LeaveCriticalSection(&map->cs);
        return false;
    }

    HashNode* n = (HashNode*)malloc(sizeof(HashNode));
    if (n == NULL)
    {
        LeaveCriticalSection(&map->cs);
        return false;
    }

    // novi čvor ide na početak lanca: O(1) posle provere duplikata
    int b = BucketIndex(map, key);
    n->key = key;
    n->value = value;
    n->next = map->buckets[b];
    map->buckets[b] = n;
    map->size++;
    LeaveCriticalSection(&map->cs);
    return true;
}

bool HashMapLookup(HashMap* map, int key, void** outValue)
{
    EnterCriticalSection(&map->cs);
    HashNode* n = FindNode(map, key);
    if (n != NULL && outValue != NULL)
        *outValue = n->value;
    LeaveCriticalSection(&map->cs);
    return n != NULL;
}

bool HashMapRemove(HashMap* map, int key, void** outValue)
{
    EnterCriticalSection(&map->cs);

    // link pokazuje na pokazivač koji treba prevezati (glava kofe ili next prethodnog čvora)
    HashNode** link = &map->buckets[BucketIndex(map, key)];
    while (*link != NULL && (*link)->key != key)
        link = &(*link)->next;

    HashNode* n = *link;
    if (n != NULL)
    {
        *link = n->next;
        map->size--;
        if (outValue != NULL)
            *outValue = n->value;
        free(n);
    }

    LeaveCriticalSection(&map->cs);
    return n != NULL;
}

void HashMapForEach(HashMap* map, HashMapVisitor visit, void* context)
{
    EnterCriticalSection(&map->cs);
    for (int i = 0; i < map->bucketCount; i++)
    {
        for (HashNode* n = map->buckets[i]; n != NULL; n = n->next)
            visit(n->key, n->value, context);
    }
    LeaveCriticalSection(&map->cs);
}

int HashMapCount(HashMap* map)
{
    EnterCriticalSection(&map->cs);
    int n = map->size;
    LeaveCriticalSection(&map->cs);
    return n;
}

void HashMapLock(HashMap* map)
{
    EnterCriticalSection(&map->cs);
}

void HashMapUnlock(HashMap* map)
{
    LeaveCriticalSection(&map->cs);
}
