#include "DispatcherTests.h"
#include "TestFramework.h"
#include "Dispatcher.h"

#include <crtdbg.h>
#include <stdlib.h>
#include <string.h>

// ---------------------------------------------------------------- pomoćne funkcije

static const int BUCKETS = 16;

/** Poruka za primaoca `clientId`; redni broj `seq` ide u tEnqueue. */
static Message MakeMsg(int clientId, int seq)
{
    Message m;
    memset(&m, 0, sizeof(m));
    m.clientId = clientId;
    m.priority = seq % 4;
    m.size = 8;
    m.data = (char*)malloc(8);
    memset(m.data, seq & 0xFF, 8);
    m.tEnqueue = (uint64_t)seq;
    return m;
}

/** Mapa primalaca + dispečer bez niti (inQ i hStopEvent se postavljaju u testovima koji ih koriste). */
struct Fixture
{
    HashMap map;
    Dispatcher d;
};

static bool FixtureInit(Fixture* fx)
{
    memset(fx, 0, sizeof(*fx));
    if (!HashMapInit(&fx->map, BUCKETS))
        return false;
    fx->d.receivers = &fx->map;
    return true;
}

/** Dodaje primaoca bez socketa sa outQ datog kapaciteta. */
static Receiver* AddReceiver(Fixture* fx, int clientId, int outCapacity)
{
    Receiver* r = ReceiverCreate(clientId, INVALID_SOCKET, outCapacity);
    if (r != NULL && !HashMapInsert(&fx->map, clientId, r))
    {
        ReceiverDestroy(r);
        r = NULL;
    }
    return r;
}

/** Uklanja i uništava sve primaoce sa ključevima 0..maxId, pa mapu. */
static void FixtureDestroy(Fixture* fx, int maxId)
{
    for (int id = 0; id <= maxId; id++)
    {
        void* v = NULL;
        if (HashMapRemove(&fx->map, id, &v))
            ReceiverDestroy((Receiver*)v);
    }
    HashMapDestroy(&fx->map);
}

/** Skida sve iz outQ i proverava da su poruke za ovog primaoca i u rastućem redosledu; vraća broj skinutih. */
static int DrainOutQ(Receiver* r, bool* orderOk)
{
    int n = 0;
    int64_t last = -1;
    Message m;
    while (FifoPop(&r->outQ, &m, NULL, 0) == FIFO_OK)
    {
        if (m.clientId != r->clientId || (int64_t)m.tEnqueue <= last)
            *orderOk = false;
        last = (int64_t)m.tEnqueue;
        free(m.data);
        n++;
    }
    return n;
}

// ---------------------------------------------------------------- testovi

static void TestReceiverCreateInvalid()
{
    CHECK(ReceiverCreate(1, INVALID_SOCKET, 0) == NULL);
    ReceiverDestroy(NULL);   // ne sme da pukne
}

static void TestUnknownReceiverDropped()
{
#ifdef _DEBUG
    _CrtMemState before, after, diff;
    _CrtMemCheckpoint(&before);
#endif
    Fixture fx;
    REQUIRE(FixtureInit(&fx));
    REQUIRE(AddReceiver(&fx, 1, 4) != NULL);

    Message m = MakeMsg(99, 0);
    CHECK(DispatchToReceiver(&fx.d, &m) == DISPATCH_DROP_UNKNOWN);   // podaci su oslobođeni u dispečeru
    CHECK(fx.d.dropUnknown == 1);
    CHECK(fx.d.dropSlow == 0);
    FixtureDestroy(&fx, 1);
#ifdef _DEBUG
    _CrtMemCheckpoint(&after);
    CHECK(!_CrtMemDifference(&diff, &before, &after));   // odbačena poruka nije procurela
#endif
}

static void TestDeliveredToRightReceiver()
{
    Fixture fx;
    REQUIRE(FixtureInit(&fx));
    Receiver* a = AddReceiver(&fx, 1, 16);
    Receiver* b = AddReceiver(&fx, 2, 16);
    REQUIRE(a != NULL && b != NULL);

    for (int seq = 0; seq < 10; seq++)
    {
        Message m = MakeMsg(seq % 2 == 0 ? 1 : 2, seq);
        CHECK(DispatchToReceiver(&fx.d, &m) == DISPATCH_QUEUED);
    }
    bool orderOk = true;
    CHECK(DrainOutQ(a, &orderOk) == 5);
    CHECK(DrainOutQ(b, &orderOk) == 5);
    CHECK(orderOk);
    CHECK(fx.d.dropUnknown == 0 && fx.d.dropSlow == 0);
    FixtureDestroy(&fx, 2);
}

static void TestSlowReceiverDoesNotBlockOthers()
{
    // A ne prazni svoj outQ (kapacitet 2); B ima mesta: B dobija sve, A višak gubi, a dispečer nikad ne čeka
#ifdef _DEBUG
    _CrtMemState before, after, diff;
    _CrtMemCheckpoint(&before);
#endif
    Fixture fx;
    REQUIRE(FixtureInit(&fx));
    Receiver* slow = AddReceiver(&fx, 1, 2);
    Receiver* fast = AddReceiver(&fx, 2, 100);
    REQUIRE(slow != NULL && fast != NULL);

    const int N = 100;
    ULONGLONG t0 = GetTickCount64();
    for (int seq = 0; seq < N; seq++)
    {
        Message m = MakeMsg(seq % 2 == 0 ? 1 : 2, seq);
        DispatchToReceiver(&fx.d, &m);
    }
    CHECK(GetTickCount64() - t0 < 1000);   // bez blokiranja na punom outQ

    CHECK(FifoCount(&fast->outQ) == N / 2);
    CHECK(FifoCount(&slow->outQ) == 2);
    CHECK(fx.d.dropSlow == N / 2 - 2);
    CHECK(slow->dropped == N / 2 - 2);
    CHECK(fast->dropped == 0);
    CHECK(fx.d.dropUnknown == 0);

    bool orderOk = true;
    CHECK(DrainOutQ(fast, &orderOk) == N / 2);
    CHECK(orderOk);
    FixtureDestroy(&fx, 2);   // ReceiverDestroy oslobađa 2 poruke zaostale kod sporog primaoca
#ifdef _DEBUG
    _CrtMemCheckpoint(&after);
    CHECK(!_CrtMemDifference(&diff, &before, &after));
#endif
}

static void TestRemovedReceiverBecomesUnknown()
{
    Fixture fx;
    REQUIRE(FixtureInit(&fx));
    REQUIRE(AddReceiver(&fx, 5, 4) != NULL);

    Message m = MakeMsg(5, 0);
    CHECK(DispatchToReceiver(&fx.d, &m) == DISPATCH_QUEUED);

    // prekid veze: primalac se uklanja iz mape (pod CS mape), pa uništava sa porukom koja je ostala u outQ
    void* v = NULL;
    REQUIRE(HashMapRemove(&fx.map, 5, &v));
    ReceiverDestroy((Receiver*)v);

    m = MakeMsg(5, 1);
    CHECK(DispatchToReceiver(&fx.d, &m) == DISPATCH_DROP_UNKNOWN);
    CHECK(fx.d.dropUnknown == 1);
    FixtureDestroy(&fx, 5);
}

static void TestQueueErrorIsNotSlowDrop()
{
    // neispravan semafor simulira grešku čekanja: broji se kao dropError, a ne kao spor primalac
    Fixture fx;
    REQUIRE(FixtureInit(&fx));
    Receiver* r = AddReceiver(&fx, 1, 4);
    REQUIRE(r != NULL);

    HANDLE semFree = r->outQ.q.semFree;
    r->outQ.q.semFree = NULL;
    Message m = MakeMsg(1, 0);
    CHECK(DispatchToReceiver(&fx.d, &m) == DISPATCH_ERROR);
    r->outQ.q.semFree = semFree;

    CHECK(fx.d.dropError == 1);
    CHECK(fx.d.dropSlow == 0 && r->dropped == 0);
    FixtureDestroy(&fx, 1);
}

static void TestUnknownWarningIsRateLimited()
{
    Fixture fx;
    REQUIRE(FixtureInit(&fx));

    // poslednje upozorenje je "upravo sad": nove poruke se broje, ali se ne ispisuju
    ULONGLONG recent = GetTickCount64();
    fx.d.lastWarnMs = recent;
    for (int seq = 0; seq < 100; seq++)
    {
        Message m = MakeMsg(99, seq);
        CHECK(DispatchToReceiver(&fx.d, &m) == DISPATCH_DROP_UNKNOWN);
    }
    CHECK(fx.d.dropUnknown == 100);
    CHECK(fx.d.lastWarnMs == recent);

    // interval je istekao: sledeća poruka ponovo ispisuje upozorenje
    ULONGLONG expired = GetTickCount64() - WARN_INTERVAL_MS;
    fx.d.lastWarnMs = expired;
    Message m = MakeMsg(99, 100);
    CHECK(DispatchToReceiver(&fx.d, &m) == DISPATCH_DROP_UNKNOWN);
    CHECK(fx.d.lastWarnMs > expired);
    FixtureDestroy(&fx, 0);
}

static void TestDispatchThread()
{
    // TR (ovde test) puni inQ, TI je raspoređuje: 2 primaoca po 1000 poruka + 3 za nepoznatog
    const int PER_RECEIVER = 1000;
    const int UNKNOWN = 3;
    Fixture fx;
    REQUIRE(FixtureInit(&fx));
    Receiver* a = AddReceiver(&fx, 1, PER_RECEIVER);
    Receiver* b = AddReceiver(&fx, 2, PER_RECEIVER);
    REQUIRE(a != NULL && b != NULL);

    FifoQueue inQ;
    REQUIRE(FifoInit(&inQ, 16));    // mali ulazni red: TR čeka dok TI ne napravi mesta
    fx.d.inQ = &inQ;
    fx.d.hStopEvent = CreateEvent(NULL, TRUE, FALSE, NULL);
    REQUIRE(fx.d.hStopEvent != NULL);
    HANDLE t = CreateThread(NULL, 0, DispatchThread, &fx.d, 0, NULL);
    REQUIRE(t != NULL);

    int seq = 0;
    for (int i = 0; i < PER_RECEIVER; i++)
    {
        for (int id = 1; id <= 2; id++)
        {
            Message m = MakeMsg(id, seq++);
            CHECK(FifoPush(&inQ, &m, NULL, 5000) == FIFO_OK);
        }
        if (i < UNKNOWN)
        {
            Message m = MakeMsg(42, seq++);
            CHECK(FifoPush(&inQ, &m, NULL, 5000) == FIFO_OK);
        }
    }

    // TI je gotova kad je ulazni red prazan i sve poruke su raspoređene
    ULONGLONG deadline = GetTickCount64() + 5000;
    while (GetTickCount64() < deadline &&
           FifoCount(&a->outQ) + FifoCount(&b->outQ) + fx.d.dropUnknown < 2 * PER_RECEIVER + UNKNOWN)
        Sleep(1);

    SetEvent(fx.d.hStopEvent);
    CHECK(WaitForSingleObject(t, 5000) == WAIT_OBJECT_0);   // TI izlazi na stop
    DWORD code = 99;
    GetExitCodeThread(t, &code);
    CHECK(code == 0);
    CloseHandle(t);

    bool orderOk = true;
    CHECK(DrainOutQ(a, &orderOk) == PER_RECEIVER);
    CHECK(DrainOutQ(b, &orderOk) == PER_RECEIVER);
    CHECK(orderOk);
    CHECK(fx.d.dropUnknown == UNKNOWN);
    CHECK(fx.d.dropSlow == 0);

    CloseHandle(fx.d.hStopEvent);
    FifoDestroy(&inQ);
    FixtureDestroy(&fx, 2);
}

// ---------------------------------------------------------------- pokretanje

void RunDispatcherTests()
{
    printf("Servis 2 - isporuka (TI):\n");
    RUN_TEST(TestReceiverCreateInvalid);
    RUN_TEST(TestUnknownReceiverDropped);
    RUN_TEST(TestDeliveredToRightReceiver);
    RUN_TEST(TestSlowReceiverDoesNotBlockOthers);
    RUN_TEST(TestRemovedReceiverBecomesUnknown);
    RUN_TEST(TestQueueErrorIsNotSlowDrop);
    RUN_TEST(TestUnknownWarningIsRateLimited);
    RUN_TEST(TestDispatchThread);
}
