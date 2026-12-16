#include "QueueTests.h"
#include "TestFramework.h"
#include "Queue.h"

#include <crtdbg.h>
#include <stdlib.h>
#include <string.h>

// ---------------------------------------------------------------- pomoćne funkcije

/** Pravi poruku sa malloc-ovanim podacima; `id` ide u clientId, tEnqueue i sadržaj. */
static Message MakeMsg(int id, int size = 4)
{
    Message m;
    memset(&m, 0, sizeof(m));
    m.clientId = id;
    m.size = size;
    m.data = (char*)malloc((size_t)size);
    memset(m.data, id & 0xFF, (size_t)size);
    m.tEnqueue = (uint64_t)id;
    return m;
}

/** Rezerviše mesto (bez čekanja) i upiše poruku; vraća true samo ako su oba koraka uspela. */
static bool EnqueueNow(Queue* q, int id, int size = 4)
{
    if (QueueReserveSlot(q, NULL, 0) != SLOT_ACQUIRED)
        return false;
    Message m = MakeMsg(id, size);
    if (!QueueEnqueue(q, &m))
    {
        free(m.data);
        return false;
    }
    return true;
}

/** Skida poruku i proverava da je njen clientId == expectedId; oslobađa podatke. */
static bool DequeueExpect(Queue* q, int expectedId)
{
    Message m;
    if (QueueDequeue(q, &m) != DEQUEUE_OK)
        return false;
    bool ok = m.clientId == expectedId && m.tEnqueue == (uint64_t)expectedId && m.data != NULL &&
              m.data[0] == (char)(expectedId & 0xFF);
    free(m.data);
    return ok;
}

// ---------------------------------------------------------------- jednonitni testovi

static void TestInitInvalid()
{
    Queue q;
    CHECK(!QueueInit(&q, 0));
    QueueDestroy(&q);
    CHECK(!QueueInit(&q, -5));
    QueueDestroy(&q);
    CHECK(!QueueInit(NULL, 4));
}

static void TestEmptyQueue()
{
    Queue q;
    REQUIRE(QueueInit(&q, 4));
    CHECK(QueueIsEmpty(&q));
    CHECK(QueueCount(&q) == 0);
    Message m;
    CHECK(QueueDequeue(&q, &m) == DEQUEUE_EMPTY);
    CHECK(QueueDequeueIfFits(&q, 100, &m) == DEQUEUE_EMPTY);
    QueueDestroy(&q);
}

static void TestFifoOrder()
{
    Queue q;
    REQUIRE(QueueInit(&q, 5));
    for (int i = 1; i <= 5; i++)
        CHECK(EnqueueNow(&q, i));
    CHECK(QueueCount(&q) == 5);
    CHECK(!QueueIsEmpty(&q));
    for (int i = 1; i <= 5; i++)
        CHECK(DequeueExpect(&q, i));
    CHECK(QueueIsEmpty(&q));
    QueueDestroy(&q);
}

static void TestWrapAround()
{
    // kapacitet 4, u redu uvek ostaje 1 poruka, pa se u svakom krugu red popuni do vrha (4) i isprazni na 1;
    // head i tail se tako obilaze oko bafera desetine puta
    Queue q;
    REQUIRE(QueueInit(&q, 4));
    int next = 0, expect = 0;
    CHECK(EnqueueNow(&q, next++));
    for (int round = 0; round < 100; round++)
    {
        for (int i = 0; i < 3; i++)
            CHECK(EnqueueNow(&q, next++));
        CHECK(QueueCount(&q) == 4);
        for (int i = 0; i < 3; i++)
            CHECK(DequeueExpect(&q, expect++));
        CHECK(QueueCount(&q) == 1);
    }
    CHECK(DequeueExpect(&q, expect++));
    CHECK(QueueIsEmpty(&q));
    QueueDestroy(&q);
}

static void TestFullQueueAndReserve()
{
    Queue q;
    REQUIRE(QueueInit(&q, 3));
    for (int i = 0; i < 3; i++)
        CHECK(EnqueueNow(&q, i));

    // pun red: nema slobodnog mesta
    CHECK(QueueReserveSlot(&q, NULL, 0) == SLOT_TIMEOUT);
    CHECK(QueueReserveSlot(&q, NULL, 20) == SLOT_TIMEOUT);

    // upis bez rezervacije u pun red mora da bude odbijen (i ne sme da pokvari red)
    Message m = MakeMsg(99);
    CHECK(!QueueEnqueue(&q, &m));
    free(m.data);
    CHECK(QueueCount(&q) == 3);

    // skidanje vraća mesto
    CHECK(DequeueExpect(&q, 0));
    CHECK(EnqueueNow(&q, 3));
    CHECK(QueueReserveSlot(&q, NULL, 0) == SLOT_TIMEOUT);

    for (int i = 1; i <= 3; i++)
        CHECK(DequeueExpect(&q, i));
    QueueDestroy(&q);
}

static void TestDequeueIfFits()
{
    Queue q;
    REQUIRE(QueueInit(&q, 2));
    CHECK(EnqueueNow(&q, 1, 100));
    CHECK(EnqueueNow(&q, 2, 50));

    Message m;
    CHECK(QueueDequeueIfFits(&q, 99, &m) == DEQUEUE_TOO_BIG);   // prva je 100 B
    CHECK(QueueCount(&q) == 2);
    CHECK(QueueReserveSlot(&q, NULL, 0) == SLOT_TIMEOUT);       // TOO_BIG ne sme da vrati mesto

    REQUIRE(QueueDequeueIfFits(&q, 100, &m) == DEQUEUE_OK);
    CHECK(m.clientId == 1 && m.size == 100);
    free(m.data);

    CHECK(QueueDequeueIfFits(&q, 49, &m) == DEQUEUE_TOO_BIG);   // sada je prva 50 B
    REQUIRE(QueueDequeueIfFits(&q, 50, &m) == DEQUEUE_OK);
    CHECK(m.clientId == 2 && m.size == 50);
    free(m.data);

    CHECK(QueueDequeueIfFits(&q, 1000, &m) == DEQUEUE_EMPTY);
    QueueDestroy(&q);
}

static void TestDestroyFreesRemainingMessages()
{
#ifdef _DEBUG
    // Debug CRT: posle QueueDestroy heap mora da bude identičan stanju pre QueueInit (nema curenja poruka)
    _CrtMemState before, after, diff;
    _CrtMemCheckpoint(&before);
#endif
    Queue q;
    bool ok = QueueInit(&q, 8);
    for (int i = 0; ok && i < 5; i++)
        ok = EnqueueNow(&q, i, 64);
    QueueDestroy(&q);
    QueueDestroy(&q);   // dvostruko uništavanje je bezbedno
#ifdef _DEBUG
    _CrtMemCheckpoint(&after);
    CHECK(!_CrtMemDifference(&diff, &before, &after));
#endif
    CHECK(ok);
}

// ---------------------------------------------------------------- testovi sa više niti

struct ReserveArgs
{
    Queue* q;
    HANDLE hStop;
    SlotResult result;
};

static DWORD WINAPI ReserveThread(LPVOID p)
{
    ReserveArgs* a = (ReserveArgs*)p;
    a->result = QueueReserveSlot(a->q, a->hStop, INFINITE);
    return 0;
}

static void TestStopEvent()
{
    Queue q;
    REQUIRE(QueueInit(&q, 1));
    HANDLE hStop = CreateEvent(NULL, TRUE, FALSE, NULL);   // manual-reset
    REQUIRE(hStop != NULL);

    // stop ima prednost čak i kad ima slobodnog mesta
    SetEvent(hStop);
    CHECK(QueueReserveSlot(&q, hStop, INFINITE) == SLOT_STOPPED);
    CHECK(EnqueueNow(&q, 1));   // slobodno mesto je ostalo netaknuto (stop ga ne rezerviše)
    ResetEvent(hStop);

    // red je pun: nit čeka dok se ne signalizira stop
    ReserveArgs a = { &q, hStop, SLOT_ERROR };
    HANDLE t = CreateThread(NULL, 0, ReserveThread, &a, 0, NULL);
    REQUIRE(t != NULL);
    Sleep(50);
    CHECK(WaitForSingleObject(t, 0) == WAIT_TIMEOUT);   // još blokirana
    SetEvent(hStop);
    CHECK(WaitForSingleObject(t, 5000) == WAIT_OBJECT_0);
    CHECK(a.result == SLOT_STOPPED);
    CloseHandle(t);

    CloseHandle(hStop);
    QueueDestroy(&q);
}

static void TestBackpressureBlocksUntilDequeue()
{
    Queue q;
    REQUIRE(QueueInit(&q, 1));
    CHECK(EnqueueNow(&q, 7));

    ReserveArgs a = { &q, NULL, SLOT_ERROR };
    HANDLE t = CreateThread(NULL, 0, ReserveThread, &a, 0, NULL);
    REQUIRE(t != NULL);
    Sleep(50);
    CHECK(WaitForSingleObject(t, 0) == WAIT_TIMEOUT);   // pošiljalac čeka jer je red pun

    CHECK(DequeueExpect(&q, 7));                         // skidanje oslobađa mesto
    CHECK(WaitForSingleObject(t, 5000) == WAIT_OBJECT_0);
    CHECK(a.result == SLOT_ACQUIRED);
    CloseHandle(t);
    QueueDestroy(&q);
}

struct ProducerArgs
{
    Queue* q;
    int producerId;
    int count;
};

/** Proizvođač: upisuje `count` poruka, clientId = producerId, tEnqueue = redni broj (0..count-1). */
static DWORD WINAPI ProducerThread(LPVOID p)
{
    ProducerArgs* a = (ProducerArgs*)p;
    for (int i = 0; i < a->count; i++)
    {
        if (QueueReserveSlot(a->q, NULL, INFINITE) != SLOT_ACQUIRED)
            return 1;
        Message m = MakeMsg(0);
        m.clientId = a->producerId;
        m.tEnqueue = (uint64_t)i;
        if (!QueueEnqueue(a->q, &m))
        {
            free(m.data);
            return 2;
        }
    }
    return 0;
}

/** Pokreće `producers` proizvođača sa po `perProducer` poruka i skida ih u ovoj niti; proverava redosled po proizvođaču. */
static void RunProducersConsumer(int capacity, int producers, int perProducer)
{
    const int MAX_PRODUCERS = 8;
    REQUIRE(producers <= MAX_PRODUCERS);

    Queue q;
    REQUIRE(QueueInit(&q, capacity));

    ProducerArgs args[MAX_PRODUCERS];
    HANDLE threads[MAX_PRODUCERS];
    for (int i = 0; i < producers; i++)
    {
        args[i].q = &q;
        args[i].producerId = i;
        args[i].count = perProducer;
        threads[i] = CreateThread(NULL, 0, ProducerThread, &args[i], 0, NULL);
        REQUIRE(threads[i] != NULL);
    }

    int nextSeq[MAX_PRODUCERS] = { 0 };
    int total = producers * perProducer, received = 0;
    ULONGLONG deadline = GetTickCount64() + 30000;
    bool orderOk = true;

    while (received < total && GetTickCount64() < deadline)
    {
        Message m;
        DequeueResult r = QueueDequeue(&q, &m);
        if (r == DEQUEUE_EMPTY)
        {
            SwitchToThread();
            continue;
        }
        if (m.clientId < 0 || m.clientId >= producers || m.tEnqueue != (uint64_t)nextSeq[m.clientId])
            orderOk = false;
        else
            nextSeq[m.clientId]++;
        free(m.data);
        received++;
    }

    CHECK(received == total);
    CHECK(orderOk);
    for (int i = 0; i < producers; i++)
    {
        CHECK(WaitForSingleObject(threads[i], 5000) == WAIT_OBJECT_0);
        DWORD code = 99;
        GetExitCodeThread(threads[i], &code);
        CHECK(code == 0);
        CloseHandle(threads[i]);
    }
    CHECK(QueueIsEmpty(&q));
    QueueDestroy(&q);
}

static void TestProducerConsumer10000()
{
    RunProducersConsumer(8, 1, 10000);   // mali red: stalno pun, pa se proverava backpressure
}

static void TestMultipleProducers()
{
    RunProducersConsumer(16, 4, 5000);   // 4 proizvođača, redosled se čuva po proizvođaču
}

// ---------------------------------------------------------------- pokretanje

void RunQueueTests()
{
    printf("Queue:\n");
    RUN_TEST(TestInitInvalid);
    RUN_TEST(TestEmptyQueue);
    RUN_TEST(TestFifoOrder);
    RUN_TEST(TestWrapAround);
    RUN_TEST(TestFullQueueAndReserve);
    RUN_TEST(TestDequeueIfFits);
    RUN_TEST(TestDestroyFreesRemainingMessages);
    RUN_TEST(TestStopEvent);
    RUN_TEST(TestBackpressureBlocksUntilDequeue);
    RUN_TEST(TestProducerConsumer10000);
    RUN_TEST(TestMultipleProducers);
}
