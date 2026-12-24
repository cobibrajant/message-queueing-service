#include "DrrTests.h"

#include "Drr.h"
#include "TestFramework.h"
#include "Throttle.h"
#include "Timing.h"

#include <stdlib.h>

static const int MAX_EMITTED = 128;
static const int QUEUE_CAPACITY = 32;
static const int DEFAULT_QUANTA[NUM_PRIO] = { 4000, 2000, 1000, 500 };

/** Redovi, raspoređivač i zapis redosleda slanja. */
struct DrrFixture
{
    Queue queues[NUM_PRIO];
    Drr drr;
    int priority[MAX_EMITTED];
    int clientId[MAX_EMITTED];
    int count;
    int stopAfter;              /**< emit vraća false posle ovoliko poruka */
};

static void Setup(DrrFixture* f)
{
    for (int i = 0; i < NUM_PRIO; i++)
        QueueInit(&f->queues[i], QUEUE_CAPACITY);
    DrrInit(&f->drr, f->queues, DEFAULT_QUANTA);
    f->count = 0;
    f->stopAfter = MAX_EMITTED;
}

static void Teardown(DrrFixture* f)
{
    for (int i = 0; i < NUM_PRIO; i++)
        QueueDestroy(&f->queues[i]);
}

static void Put(DrrFixture* f, int priority, int clientId, int size)
{
    Message m = {};
    m.priority = priority;
    m.clientId = clientId;
    m.size = size;
    m.data = (char*)malloc((size_t)size);
    Queue* q = &f->queues[priority];
    if (m.data == NULL || QueueReserveSlot(q, NULL, 0) != SLOT_ACQUIRED || !QueueEnqueue(q, &m))
        free(m.data);
}

static bool Record(void* context, Message* m)
{
    DrrFixture* f = (DrrFixture*)context;
    if (f->count < MAX_EMITTED)
    {
        f->priority[f->count] = m->priority;
        f->clientId[f->count] = m->clientId;
        f->count++;
    }
    free(m->data);
    return f->count < f->stopAfter;
}

static void TestRoundSendsByQuantum()
{
    DrrFixture f;
    Setup(&f);
    const int PER_QUEUE = 10;
    for (int p = 0; p < NUM_PRIO; p++)
        for (int i = 0; i < PER_QUEUE; i++)
            Put(&f, p, i, 500);

    CHECK(DrrRound(&f.drr, Record, &f));

    // 4000/2000/1000/500 B uz poruke od 500 B: 8 + 4 + 2 + 1, redom po prioritetu i FIFO unutar reda
    const int EXPECTED[NUM_PRIO] = { 8, 4, 2, 1 };
    int k = 0;
    for (int p = 0; p < NUM_PRIO; p++)
        for (int i = 0; i < EXPECTED[p]; i++, k++)
        {
            CHECK(f.priority[k] == p);
            CHECK(f.clientId[k] == i);
        }
    CHECK(f.count == k);
    Teardown(&f);
}

static void TestMessageBiggerThanQuantum()
{
    DrrFixture f;
    Setup(&f);
    Put(&f, 3, 1, MAX_MSG_SIZE);

    // 4096 B uz kvantum 500 B: tek 9. krug skupi dovoljno
    const int ROUNDS = 9;
    for (int i = 1; i < ROUNDS; i++)
    {
        CHECK(DrrRound(&f.drr, Record, &f));
        CHECK(f.count == 0);
        CHECK(f.drr.deficit[3] == i * DEFAULT_QUANTA[3]);
    }
    CHECK(DrrHasWork(&f.drr));
    CHECK(DrrRound(&f.drr, Record, &f));
    CHECK(f.count == 1);
    CHECK(f.drr.deficit[3] == 0);   // red se ispraznio, ostatak se ne prenosi
    CHECK(!DrrHasWork(&f.drr));
    Teardown(&f);
}

static void TestDeficitKeptOnlyWhileQueueHasMessage()
{
    DrrFixture f;
    Setup(&f);
    Put(&f, 2, 1, 600);
    Put(&f, 2, 2, 600);

    CHECK(DrrRound(&f.drr, Record, &f));    // 1000 - 600, druga poruka ne staje
    CHECK(f.count == 1);
    CHECK(f.drr.deficit[2] == 400);
    CHECK(DrrRound(&f.drr, Record, &f));
    CHECK(f.count == 2);
    CHECK(f.drr.deficit[2] == 0);

    f.drr.deficit[0] = 100;                 // ostatak iz ranijeg kruga, a red je sada prazan
    CHECK(DrrRound(&f.drr, Record, &f));
    CHECK(f.drr.deficit[0] == 0);
    Teardown(&f);
}

static void TestEmitCanStopRound()
{
    DrrFixture f;
    Setup(&f);
    Put(&f, 0, 1, 100);
    Put(&f, 0, 2, 100);
    Put(&f, 1, 3, 100);
    f.stopAfter = 1;

    CHECK(!DrrRound(&f.drr, Record, &f));
    CHECK(f.count == 1);
    CHECK(QueueCount(&f.queues[0]) == 1);
    CHECK(QueueCount(&f.queues[1]) == 1);
    Teardown(&f);
}

static void TestThrottleDelay()
{
    // 50 000 B/s: 500 B traje 10 ms
    CHECK(ThrottleDelayMs(50000, 500, 0) == 10);
    CHECK(ThrottleDelayMs(50000, 500, 4) == 6);
    CHECK(ThrottleDelayMs(50000, 500, 10) == 0);
    CHECK(ThrottleDelayMs(50000, 500, 1000) == 0);
}

static void TestThrottleLimitsRate()
{
    HANDLE hStop = CreateEvent(NULL, TRUE, FALSE, NULL);
    Throttle t;
    ThrottleInit(&t, 10000);

    // 20 x 100 B uz 10 000 B/s = 200 ms; donja granica sa zazorom za rezoluciju tajmera
    uint64_t start = QpcNow();
    for (int i = 0; i < 20; i++)
        CHECK(ThrottleWait(&t, 100, hStop));
    uint64_t elapsedUs = UsSince(start);
    CHECK(elapsedUs >= 150000);

    // gašenje prekida i dugo čekanje
    SetEvent(hStop);
    start = QpcNow();
    CHECK(!ThrottleWait(&t, MAX_MSG_SIZE * 1000, hStop));
    CHECK(UsSince(start) < 1000000);
    CloseHandle(hStop);
}

void RunDrrTests()
{
    printf("DRR (Servis 1):\n");
    RUN_TEST(TestRoundSendsByQuantum);
    RUN_TEST(TestMessageBiggerThanQuantum);
    RUN_TEST(TestDeficitKeptOnlyWhileQueueHasMessage);
    RUN_TEST(TestEmitCanStopRound);
    printf("Throttle:\n");
    RUN_TEST(TestThrottleDelay);
    RUN_TEST(TestThrottleLimitsRate);
}
