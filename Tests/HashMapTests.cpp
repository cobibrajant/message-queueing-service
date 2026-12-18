#include "HashMapTests.h"
#include "TestFramework.h"
#include "HashMap.h"

#include <crtdbg.h>
#include <limits.h>
#include <stdint.h>

// ---------------------------------------------------------------- pomoćne funkcije

/** Vrednost za ključ u testovima: pokazivač napravljen od broja (mapa vrednost samo čuva, ne dereferencira). */
static void* Val(int x)
{
    return (void*)(intptr_t)x;
}

// ---------------------------------------------------------------- jednonitni testovi

static void TestInitInvalid()
{
    HashMap m;
    CHECK(!HashMapInit(&m, 0));
    HashMapDestroy(&m);
    CHECK(!HashMapInit(&m, -3));
    HashMapDestroy(&m);
    CHECK(!HashMapInit(NULL, 8));
}

static void TestInsertLookup()
{
    HashMap m;
    REQUIRE(HashMapInit(&m, 8));
    CHECK(HashMapCount(&m) == 0);

    CHECK(HashMapInsert(&m, 1, Val(100)));
    CHECK(HashMapInsert(&m, 2, Val(200)));
    CHECK(HashMapInsert(&m, 3, NULL));      // NULL je dozvoljena vrednost
    CHECK(HashMapCount(&m) == 3);

    void* v = NULL;
    CHECK(HashMapLookup(&m, 1, &v) && v == Val(100));
    CHECK(HashMapLookup(&m, 2, &v) && v == Val(200));
    v = Val(-1);
    CHECK(HashMapLookup(&m, 3, &v) && v == NULL);
    CHECK(HashMapLookup(&m, 2, NULL));      // samo provera postojanja
    HashMapDestroy(&m);
}

static void TestMissingKey()
{
    HashMap m;
    REQUIRE(HashMapInit(&m, 8));
    void* v = Val(42);
    CHECK(!HashMapLookup(&m, 5, &v));
    CHECK(v == Val(42));                    // izlazna vrednost se ne dira kad ključ ne postoji
    CHECK(!HashMapRemove(&m, 5, &v));

    CHECK(HashMapInsert(&m, 5, Val(1)));
    CHECK(!HashMapLookup(&m, 13, &v));      // 13 % 8 == 5: ista kofa, drugi ključ
    CHECK(!HashMapRemove(&m, 13, NULL));
    CHECK(HashMapCount(&m) == 1);
    HashMapDestroy(&m);
}

static void TestDuplicateKey()
{
    HashMap m;
    REQUIRE(HashMapInit(&m, 8));
    CHECK(HashMapInsert(&m, 7, Val(1)));
    CHECK(!HashMapInsert(&m, 7, Val(2)));   // duplikat se odbija
    CHECK(HashMapCount(&m) == 1);
    void* v = NULL;
    CHECK(HashMapLookup(&m, 7, &v) && v == Val(1));   // stara vrednost ostaje
    HashMapDestroy(&m);
}

static void TestRemove()
{
    HashMap m;
    REQUIRE(HashMapInit(&m, 8));
    CHECK(HashMapInsert(&m, 1, Val(10)));
    CHECK(HashMapInsert(&m, 2, Val(20)));

    void* v = NULL;
    CHECK(HashMapRemove(&m, 1, &v) && v == Val(10));
    CHECK(!HashMapLookup(&m, 1, NULL));
    CHECK(HashMapLookup(&m, 2, NULL));
    CHECK(HashMapCount(&m) == 1);
    CHECK(!HashMapRemove(&m, 1, NULL));     // drugo uklanjanje ne uspeva

    CHECK(HashMapInsert(&m, 1, Val(11)));   // posle uklanjanja ključ može ponovo da se doda
    CHECK(HashMapLookup(&m, 1, &v) && v == Val(11));
    HashMapDestroy(&m);
}

static void TestCollisions()
{
    // jedna kofa: svi ključevi u istom lancu, pa se proverava uklanjanje sa početka, iz sredine i sa kraja lanca
    HashMap m;
    REQUIRE(HashMapInit(&m, 1));
    const int N = 10;
    for (int k = 0; k < N; k++)
        CHECK(HashMapInsert(&m, k, Val(k * 10)));
    CHECK(HashMapCount(&m) == N);

    void* v = NULL;
    CHECK(HashMapRemove(&m, 9, &v) && v == Val(90));    // glava lanca (poslednji ubačen)
    CHECK(HashMapRemove(&m, 5, &v) && v == Val(50));    // sredina
    CHECK(HashMapRemove(&m, 0, &v) && v == Val(0));     // kraj lanca (prvi ubačen)
    CHECK(HashMapCount(&m) == N - 3);

    for (int k = 0; k < N; k++)
    {
        bool expected = (k != 0 && k != 5 && k != 9);
        bool found = HashMapLookup(&m, k, &v);
        CHECK(found == expected);
        if (found)
            CHECK(v == Val(k * 10));
    }
    HashMapDestroy(&m);
}

static void TestNegativeAndLargeKeys()
{
    HashMap m;
    REQUIRE(HashMapInit(&m, 7));
    const int keys[] = { -1, -7, INT_MIN, INT_MAX, 0 };
    const int n = sizeof(keys) / sizeof(keys[0]);
    for (int i = 0; i < n; i++)
        CHECK(HashMapInsert(&m, keys[i], Val(i)));
    for (int i = 0; i < n; i++)
    {
        void* v = NULL;
        CHECK(HashMapLookup(&m, keys[i], &v) && v == Val(i));
    }
    CHECK(HashMapCount(&m) == n);
    HashMapDestroy(&m);
}

static void TestManyKeys()
{
    // 10.000 ključeva u 64 kofe: dugi lanci, provera da se ništa ne izgubi
    HashMap m;
    REQUIRE(HashMapInit(&m, 64));
    const int N = 10000;
    for (int k = 0; k < N; k++)
        CHECK(HashMapInsert(&m, k, Val(k + 1)));
    CHECK(HashMapCount(&m) == N);

    bool allFound = true;
    for (int k = 0; k < N; k++)
    {
        void* v = NULL;
        if (!HashMapLookup(&m, k, &v) || v != Val(k + 1))
            allFound = false;
    }
    CHECK(allFound);

    for (int k = 0; k < N; k += 2)
        CHECK(HashMapRemove(&m, k, NULL));
    CHECK(HashMapCount(&m) == N / 2);
    CHECK(!HashMapLookup(&m, 0, NULL));
    CHECK(HashMapLookup(&m, 1, NULL));
    HashMapDestroy(&m);
}

struct VisitSums
{
    int count;
    int keys;
    int values;
};

static void SumVisitor(int key, void* value, void* context)
{
    VisitSums* s = (VisitSums*)context;
    s->count++;
    s->keys += key;
    s->values += (int)(intptr_t)value;
}

static void TestForEachVisitsAll()
{
    HashMap m;
    REQUIRE(HashMapInit(&m, 4));
    VisitSums s = {};
    HashMapForEach(&m, SumVisitor, &s);
    CHECK(s.count == 0);                // prazna mapa

    for (int k = 1; k <= 10; k++)       // 10 ključeva u 4 kofe: obilaze se i lanci
        CHECK(HashMapInsert(&m, k, Val(k * 2)));
    HashMapForEach(&m, SumVisitor, &s);
    CHECK(s.count == 10 && s.keys == 55 && s.values == 110);
    HashMapDestroy(&m);
}

static void TestDestroyFreesNodes()
{
#ifdef _DEBUG
    // Debug CRT: posle HashMapDestroy heap mora da bude identičan stanju pre HashMapInit
    _CrtMemState before, after, diff;
    _CrtMemCheckpoint(&before);
#endif
    HashMap m;
    bool ok = HashMapInit(&m, 4);
    for (int k = 0; ok && k < 20; k++)
        ok = HashMapInsert(&m, k, Val(k));
    HashMapDestroy(&m);
    HashMapDestroy(&m);   // dvostruko uništavanje je bezbedno
#ifdef _DEBUG
    _CrtMemCheckpoint(&after);
    CHECK(!_CrtMemDifference(&diff, &before, &after));
#endif
    CHECK(ok);
}

// ---------------------------------------------------------------- testovi sa više niti

struct WorkerArgs
{
    HashMap* map;
    int firstKey;
    int count;
    int failures;
};

/** Ubacuje ključeve [firstKey, firstKey+count), proverava ih lookup-om, pa uklanja svaki drugi. */
static DWORD WINAPI InsertRemoveThread(LPVOID p)
{
    WorkerArgs* a = (WorkerArgs*)p;
    for (int k = a->firstKey; k < a->firstKey + a->count; k++)
    {
        if (!HashMapInsert(a->map, k, Val(k)))
            a->failures++;
    }
    for (int k = a->firstKey; k < a->firstKey + a->count; k++)
    {
        void* v = NULL;
        if (!HashMapLookup(a->map, k, &v) || v != Val(k))
            a->failures++;
    }
    for (int k = a->firstKey; k < a->firstKey + a->count; k += 2)
    {
        if (!HashMapRemove(a->map, k, NULL))
            a->failures++;
    }
    return 0;
}

static void TestConcurrentInsertRemove()
{
    const int THREADS = 4;
    const int PER_THREAD = 5000;
    HashMap m;
    REQUIRE(HashMapInit(&m, 31));   // mali broj kofa: niti stalno dele iste lance

    WorkerArgs args[THREADS];
    HANDLE threads[THREADS];
    for (int i = 0; i < THREADS; i++)
    {
        args[i].map = &m;
        args[i].firstKey = i * PER_THREAD;
        args[i].count = PER_THREAD;
        args[i].failures = 0;
        threads[i] = CreateThread(NULL, 0, InsertRemoveThread, &args[i], 0, NULL);
        REQUIRE(threads[i] != NULL);
    }
    CHECK(WaitForMultipleObjects(THREADS, threads, TRUE, 30000) == WAIT_OBJECT_0);
    for (int i = 0; i < THREADS; i++)
    {
        CHECK(args[i].failures == 0);
        CloseHandle(threads[i]);
    }

    CHECK(HashMapCount(&m) == THREADS * PER_THREAD / 2);
    bool ok = true;
    for (int k = 0; k < THREADS * PER_THREAD; k++)
    {
        if (HashMapLookup(&m, k, NULL) != (k % 2 == 1))
            ok = false;
    }
    CHECK(ok);
    HashMapDestroy(&m);
}

struct CounterArgs
{
    HashMap* map;
    int iterations;
};

/** Pod HashMapLock radi lookup pa upis uvećane vrednosti (remove + insert) — bez spoljnog zaključavanja gubili bi se upisi. */
static DWORD WINAPI IncrementThread(LPVOID p)
{
    CounterArgs* a = (CounterArgs*)p;
    for (int i = 0; i < a->iterations; i++)
    {
        HashMapLock(a->map);
        void* v = NULL;
        if (HashMapLookup(a->map, 1, &v))
        {
            HashMapRemove(a->map, 1, NULL);
            HashMapInsert(a->map, 1, Val((int)(intptr_t)v + 1));
        }
        HashMapUnlock(a->map);
    }
    return 0;
}

static void TestExternalLock()
{
    const int THREADS = 4;
    const int ITERATIONS = 5000;
    HashMap m;
    REQUIRE(HashMapInit(&m, 8));
    REQUIRE(HashMapInsert(&m, 1, Val(0)));

    CounterArgs args = { &m, ITERATIONS };
    HANDLE threads[THREADS];
    for (int i = 0; i < THREADS; i++)
    {
        threads[i] = CreateThread(NULL, 0, IncrementThread, &args, 0, NULL);
        REQUIRE(threads[i] != NULL);
    }
    CHECK(WaitForMultipleObjects(THREADS, threads, TRUE, 30000) == WAIT_OBJECT_0);
    for (int i = 0; i < THREADS; i++)
        CloseHandle(threads[i]);

    void* v = NULL;
    CHECK(HashMapLookup(&m, 1, &v) && v == Val(THREADS * ITERATIONS));
    HashMapDestroy(&m);
}

// ---------------------------------------------------------------- pokretanje

void RunHashMapTests()
{
    printf("HashMap:\n");
    RUN_TEST(TestInitInvalid);
    RUN_TEST(TestInsertLookup);
    RUN_TEST(TestMissingKey);
    RUN_TEST(TestDuplicateKey);
    RUN_TEST(TestRemove);
    RUN_TEST(TestCollisions);
    RUN_TEST(TestNegativeAndLargeKeys);
    RUN_TEST(TestManyKeys);
    RUN_TEST(TestForEachVisitsAll);
    RUN_TEST(TestDestroyFreesNodes);
    RUN_TEST(TestConcurrentInsertRemove);
    RUN_TEST(TestExternalLock);
}
