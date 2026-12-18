#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

/** Čvor lanca u jednoj kofi: ključ, vrednost (ne pripada mapi) i sledeći čvor. */
struct HashNode
{
    int key;
    void* value;
    HashNode* next;
};

/** Hash mapa int -> void* sa ulančavanjem, bezbedna za više niti; koristiti HashMapXxx funkcije, ne polja. */
struct HashMap
{
    HashNode** buckets;     /**< niz od `bucketCount` lanaca */
    int bucketCount;
    int size;               /**< ukupan broj ključeva */
    CRITICAL_SECTION cs;    /**< štiti buckets i size; rekurzivna, pa radi i unutar HashMapLock */
};

/** Inicijalizuje praznu mapu sa bucketCount kofa; false ako je bucketCount <= 0 ili nema memorije. */
bool HashMapInit(HashMap* map, int bucketCount);

/** Oslobađa čvorove i resurse mape (vrednosti ne dira); bezbedno i za neuspešno inicijalizovanu ili već uništenu mapu. */
void HashMapDestroy(HashMap* map);

/** Dodaje par key -> value; false ako ključ već postoji (vrednost se ne menja) ili nema memorije. */
bool HashMapInsert(HashMap* map, int key, void* value);

/** Traži ključ; true i *outValue (ako nije NULL) ako postoji. */
bool HashMapLookup(HashMap* map, int key, void** outValue);

/** Uklanja ključ; true i stara vrednost u *outValue (ako nije NULL) ako je postojao. */
bool HashMapRemove(HashMap* map, int key, void** outValue);

/** Funkcija koju HashMapForEach poziva za svaki par; ne sme da menja mapu. */
typedef void (*HashMapVisitor)(int key, void* value, void* context);

/** Poziva visit za svaki par, redosledom po kofama; mapa je sve vreme zaključana. */
void HashMapForEach(HashMap* map, HashMapVisitor visit, void* context);

/** Broj ključeva u mapi. */
int HashMapCount(HashMap* map);

/** Zaključava mapu spolja, da bi niz poziva (npr. lookup + upotreba vrednosti) bio atomaran; obavezno HashMapUnlock. */
void HashMapLock(HashMap* map);

/** Otključava mapu zaključanu sa HashMapLock. */
void HashMapUnlock(HashMap* map);
