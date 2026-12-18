#include "FifoQueueTests.h"
#include "TestFramework.h"
#include "FifoQueue.h"

#include <crtdbg.h>
#include <stdlib.h>
#include <string.h>

// ---------------------------------------------------------------- pomoćne funkcije

/** Pravi poruku sa malloc-ovanim podacima od 4 B; `id` ide u clientId i tEnqueue. */
static Message MakeMsg(int id)
{
    Message m;
    memset(&m, 0, sizeof(m));
    m.clientId = id;
    m.size = 4;
    m.data = (char*)malloc(4);
    memset(m.data, id & 0xFF, 4);
    m.tEnqueue = (uint64_t)id;
    return m;
}

/** Upisuje poruku bez čekanja; ako red nije preuzeo podatke, oslobađa ih. */
static FifoResult PushNow(FifoQueue* f, int id)
{
    Message m = MakeMsg(id);
    FifoResult r = FifoPush(f, &m, NULL, 0);
    if (r != FIFO_OK)
        free(m.data);
    return r;
}

/** Skida poruku bez čekanja i proverava njen clientId; oslobađa podatke. */
static bool PopExpect(FifoQueue* f, int expectedId)
{
    Message m;
    if (FifoPop(f, &m, NULL, 0) != FIFO_OK)
        return false;
    bool ok = m.clientId == expectedId && m.tEnqueue == (uint64_t)expectedId;
    free(m.data);
    return ok;
}

// ---------------------------------------------------------------- jednonitni testovi

static void TestInitInvalid()
{
    FifoQueue f;
    CHECK(!FifoInit(&f, 0));
    FifoDestroy(&f);
    CHECK(!FifoInit(&f, -1));
    FifoDestroy(&f);
    CHECK(!FifoInit(NULL, 4));
}

static void TestOrderAndCount()
{
    FifoQueue f;
    REQUIRE(FifoInit(&f, 4));
    for (int i = 1; i <= 4; i++)
        CHECK(PushNow(&f, i) == FIFO_OK);
    CHECK(FifoCount(&f) == 4);
    for (int i = 1; i <= 4; i++)
        CHECK(PopExpect(&f, i));
    CHECK(FifoCount(&f) == 0);
    FifoDestroy(&f);
}

static void TestPopEmptyTimesOut()
{
    FifoQueue f;
    REQUIRE(FifoInit(&f, 2));
    Message m;
    CHECK(FifoPop(&f, &m, NULL, 0) == FIFO_TIMEOUT);
    ULONGLONG t0 = GetTickCount64();
    CHECK(FifoPop(&f, &m, NULL, 50) == FIFO_TIMEOUT);
    CHECK(GetTickCount64() - t0 >= 40);    // zaista je čekao (tolerancija tajmera)
    FifoDestroy(&f);
}

static void TestPushFullNoWait()
{
    // pun red: upis bez čekanja vraća TIMEOUT i ne preuzima podatke (pozivalac ih oslobađa)
    FifoQueue f;
    REQUIRE(FifoInit(&f, 2));
    CHECK(PushNow(&f, 1) == FIFO_OK);
    CHECK(PushNow(&f, 2) == FIFO_OK);
    CHECK(PushNow(&f, 3) == FIFO_TIMEOUT);
    CHECK(FifoCount(&f) == 2);
    CHECK(PopExpect(&f, 1));
    CHECK(PushNow(&f, 3) == FIFO_OK);       // skidanje je oslobodilo mesto
    CHECK(PopExpect(&f, 2));
    CHECK(PopExpect(&f, 3));
    FifoDestroy(&f);
}

static void TestStopHasPriority()
{
    FifoQueue f;
    REQUIRE(FifoInit(&f, 1));
    HANDLE hStop = CreateEvent(NULL, TRUE, TRUE, NULL);   // manual-reset, odmah signaliziran
    REQUIRE(hStop != NULL);

    Message m = MakeMsg(1);
    CHECK(FifoPush(&f, &m, hStop, INFINITE) == FIFO_STOPPED);
    free(m.data);                           // nije upisana: podaci su i dalje pozivaočevi
    CHECK(FifoCount(&f) == 0);

    ResetEvent(hStop);
    CHECK(PushNow(&f, 2) == FIFO_OK);
    SetEvent(hStop);
    CHECK(FifoPop(&f, &m, hStop, INFINITE) == FIFO_STOPPED);   // ima poruke, ali stop ima prednost
    CHECK(FifoCount(&f) == 1);              // poruka je ostala u redu

    CloseHandle(hStop);
    FifoDestroy(&f);                        // oslobađa i poruku 2
}

static void TestDestroyFreesRemainingMessages()
{
#ifdef _DEBUG
    _CrtMemState before, after, diff;
    _CrtMemCheckpoint(&before);
#endif
    FifoQueue f;
    bool ok = FifoInit(&f, 8);
    for (int i = 0; ok && i < 5; i++)
        ok = PushNow(&f, i) == FIFO_OK;
    FifoDestroy(&f);
    FifoDestroy(&f);   // dvostruko uništavanje je bezbedno
#ifdef _DEBUG
    _CrtMemCheckpoint(&after);
    CHECK(!_CrtMemDifference(&diff, &before, &after));
#endif
    CHECK(ok);
}

// ---------------------------------------------------------------- testovi sa više niti

struct PopArgs
{
    FifoQueue* f;
    HANDLE hStop;
    FifoResult result;
};

static DWORD WINAPI BlockingPopThread(LPVOID p)
{
    PopArgs* a = (PopArgs*)p;
    Message m;
    a->result = FifoPop(a->f, &m, a->hStop, INFINITE);
    if (a->result == FIFO_OK)
        free(m.data);
    return 0;
}

static void TestPopBlocksUntilPush()
{
    FifoQueue f;
    REQUIRE(FifoInit(&f, 2));
    PopArgs a = { &f, NULL, FIFO_ERROR };
    HANDLE t = CreateThread(NULL, 0, BlockingPopThread, &a, 0, NULL);
    REQUIRE(t != NULL);
    Sleep(50);
    CHECK(WaitForSingleObject(t, 0) == WAIT_TIMEOUT);   // potrošač čeka poruku, ne vrti petlju
    CHECK(PushNow(&f, 7) == FIFO_OK);
    CHECK(WaitForSingleObject(t, 5000) == WAIT_OBJECT_0);
    CHECK(a.result == FIFO_OK);
    CloseHandle(t);
    FifoDestroy(&f);
}

static void TestStopUnblocksPop()
{
    FifoQueue f;
    REQUIRE(FifoInit(&f, 2));
    HANDLE hStop = CreateEvent(NULL, TRUE, FALSE, NULL);
    REQUIRE(hStop != NULL);
    PopArgs a = { &f, hStop, FIFO_ERROR };
    HANDLE t = CreateThread(NULL, 0, BlockingPopThread, &a, 0, NULL);
    REQUIRE(t != NULL);
    Sleep(50);
    SetEvent(hStop);
    CHECK(WaitForSingleObject(t, 5000) == WAIT_OBJECT_0);
    CHECK(a.result == FIFO_STOPPED);
    CloseHandle(t);
    CloseHandle(hStop);
    FifoDestroy(&f);
}

struct ProducerArgs
{
    FifoQueue* f;
    int producerId;
    int count;
};

/** Upisuje `count` poruka sa čekanjem na mesto; clientId = producerId, tEnqueue = redni broj. */
static DWORD WINAPI ProducerThread(LPVOID p)
{
    ProducerArgs* a = (ProducerArgs*)p;
    for (int i = 0; i < a->count; i++)
    {
        Message m = MakeMsg(0);
        m.clientId = a->producerId;
        m.tEnqueue = (uint64_t)i;
        if (FifoPush(a->f, &m, NULL, INFINITE) != FIFO_OK)
        {
            free(m.data);
            return 1;
        }
    }
    return 0;
}

static void TestProducersBlockingConsumer()
{
    // 4 proizvođača x 2500 poruka u red kapaciteta 8; potrošač čeka na FifoPop (bez aktivnog čekanja)
    const int PRODUCERS = 4;
    const int PER_PRODUCER = 2500;
    FifoQueue f;
    REQUIRE(FifoInit(&f, 8));

    ProducerArgs args[PRODUCERS];
    HANDLE threads[PRODUCERS];
    for (int i = 0; i < PRODUCERS; i++)
    {
        args[i].f = &f;
        args[i].producerId = i;
        args[i].count = PER_PRODUCER;
        threads[i] = CreateThread(NULL, 0, ProducerThread, &args[i], 0, NULL);
        REQUIRE(threads[i] != NULL);
    }

    int nextSeq[PRODUCERS] = { 0 };
    int received = 0;
    bool orderOk = true;
    for (; received < PRODUCERS * PER_PRODUCER; received++)
    {
        Message m;
        if (FifoPop(&f, &m, NULL, 5000) != FIFO_OK)
            break;
        if (m.clientId < 0 || m.clientId >= PRODUCERS || m.tEnqueue != (uint64_t)nextSeq[m.clientId])
            orderOk = false;
        else
            nextSeq[m.clientId]++;
        free(m.data);
    }

    CHECK(received == PRODUCERS * PER_PRODUCER);
    CHECK(orderOk);
    CHECK(WaitForMultipleObjects(PRODUCERS, threads, TRUE, 5000) == WAIT_OBJECT_0);
    for (int i = 0; i < PRODUCERS; i++)
        CloseHandle(threads[i]);
    CHECK(FifoCount(&f) == 0);
    FifoDestroy(&f);
}

// ---------------------------------------------------------------- pokretanje

void RunFifoQueueTests()
{
    printf("FifoQueue:\n");
    RUN_TEST(TestInitInvalid);
    RUN_TEST(TestOrderAndCount);
    RUN_TEST(TestPopEmptyTimesOut);
    RUN_TEST(TestPushFullNoWait);
    RUN_TEST(TestStopHasPriority);
    RUN_TEST(TestDestroyFreesRemainingMessages);
    RUN_TEST(TestPopBlocksUntilPush);
    RUN_TEST(TestStopUnblocksPop);
    RUN_TEST(TestProducersBlockingConsumer);
}
