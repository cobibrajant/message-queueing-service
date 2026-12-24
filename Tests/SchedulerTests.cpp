#include "SchedulerTests.h"

#include "Ingress.h"
#include "Intake.h"
#include "MessageIo.h"
#include "Protocol.h"
#include "Scheduler.h"
#include "TestFramework.h"
#include "TestSockets.h"
#include "Timing.h"

#include <stdlib.h>
#include <string.h>

static const int CAPACITY = 64;
static const DWORD TIMEOUT_MS = 5000;

/** Redovi, događaji i lažni Servis 2 (prihvatni socket na slobodnom portu). */
struct SchedulerFixture
{
    Queue queues[NUM_PRIO];
    HANDLE hStop;
    HANDLE hMsg;
    SOCKET listener;
    SOCKET server;
    Scheduler scheduler;
    SchedulerConfig config;
    ~SchedulerFixture();
};

static void Setup(SchedulerFixture* f)
{
    const int QUANTA[NUM_PRIO] = { 4000, 2000, 1000, 500 };
    for (int i = 0; i < NUM_PRIO; i++)
        QueueInit(&f->queues[i], CAPACITY);
    f->hStop = CreateEvent(NULL, TRUE, FALSE, NULL);
    f->hMsg = CreateEvent(NULL, FALSE, FALSE, NULL);
    f->listener = NetListen(0);
    f->server = INVALID_SOCKET;
    f->config.host = LOOPBACK;
    f->config.port = NetLocalPort(f->listener);
    memcpy(f->config.quantum, QUANTA, sizeof(QUANTA));
    f->config.rateBps = 0;
    f->scheduler = Scheduler();
}

SchedulerFixture::~SchedulerFixture()
{
    SchedulerStop(&scheduler);
    NetClose(server);
    NetClose(listener);
    CloseHandle(hStop);
    CloseHandle(hMsg);
    for (int i = 0; i < NUM_PRIO; i++)
        QueueDestroy(&queues[i]);
}

/** Čeka vezu i postavlja rok za recv, da neispravan raspoređivač ne zaglavi testove. */
static bool Accept(SchedulerFixture* f)
{
    fd_set readable;
    FD_ZERO(&readable);
    FD_SET(f->listener, &readable);
    timeval limit = { (long)(TIMEOUT_MS / 1000), 0 };
    if (select(0, &readable, NULL, NULL, &limit) != 1)
        return false;
    f->server = accept(f->listener, NULL, NULL);
    DWORD timeout = TIMEOUT_MS;
    setsockopt(f->server, SOL_SOCKET, SO_RCVTIMEO, (const char*)&timeout, sizeof(timeout));
    return f->server != INVALID_SOCKET;
}

static bool Put(SchedulerFixture* f, int priority, int clientId, int size)
{
    Message m = {};
    m.priority = priority;
    m.clientId = clientId;
    m.size = size;
    m.data = (char*)malloc((size_t)size);
    if (m.data == NULL || QueueReserveSlot(&f->queues[priority], NULL, 0) != SLOT_ACQUIRED)
    {
        free(m.data);
        return false;
    }
    memset(m.data, (char)clientId, (size_t)size);
    m.tEnqueue = QpcNow();
    QueueEnqueue(&f->queues[priority], &m);
    SetEvent(f->hMsg);
    return true;
}

/** Prima jednu poruku i proverava primaoca, prioritet i sadržaj. */
static bool Expect(SchedulerFixture* f, int priority, int clientId, int size)
{
    Message m;
    if (MessageRecv(f->server, &m) != RECV_OK)
        return false;
    bool ok = m.priority == priority && m.clientId == clientId && m.size == size && m.data[size - 1] == (char)clientId;
    free(m.data);
    return ok;
}

static void TestSendsInDrrOrderWithWaitTime()
{
    SchedulerFixture f;
    Setup(&f);

    // poruke čekaju u redovima pre nego što raspoređivač krene, pa je redosled određen samo DRR-om
    for (int i = 1; i <= 2; i++)
        REQUIRE(Put(&f, 1, 10 + i, 1500));
    REQUIRE(Put(&f, 0, 1, 100));
    Sleep(20);
    REQUIRE(SchedulerStart(&f.scheduler, &f.config, f.queues, f.hStop, f.hMsg));
    REQUIRE(Accept(&f));

    Message m;
    REQUIRE(MessageRecv(f.server, &m) == RECV_OK);
    CHECK(m.clientId == 1);
    CHECK(m.waitUs >= 15000);
    free(m.data);
    CHECK(Expect(&f, 1, 11, 1500));
    CHECK(Expect(&f, 1, 12, 1500));
    SchedulerStop(&f.scheduler);
    CHECK(f.scheduler.sent == 3);
}

static void TestReconnectsWithoutLosingMessages()
{
    SchedulerFixture f;
    Setup(&f);
    REQUIRE(SchedulerStart(&f.scheduler, &f.config, f.queues, f.hStop, f.hMsg));
    REQUIRE(Accept(&f));
    REQUIRE(Put(&f, 0, 1, 100));
    CHECK(Expect(&f, 0, 1, 100));

    NetClose(f.server);     // prekid; listener ostaje otvoren kao na Servisu 2
    Sleep(100);
    REQUIRE(Put(&f, 2, 2, 100));
    REQUIRE(Accept(&f));
    CHECK(Expect(&f, 2, 2, 100));
    SchedulerStop(&f.scheduler);
    CHECK(f.scheduler.connects == 2);
    CHECK(f.scheduler.dropped == 0);
}

static void TestKeepsMessagesWhileService2IsDown()
{
    SchedulerFixture f;
    Setup(&f);
    NetClose(f.listener);   // na portu niko ne sluša
    f.listener = INVALID_SOCKET;
    REQUIRE(SchedulerStart(&f.scheduler, &f.config, f.queues, f.hStop, f.hMsg));
    REQUIRE(Put(&f, 3, 7, 100));
    Sleep(200);
    CHECK(QueueCount(&f.queues[3]) == 1);   // bez veze se ne skida iz reda

    f.listener = NetListen(f.config.port);
    REQUIRE(f.listener != INVALID_SOCKET);
    REQUIRE(Accept(&f));
    CHECK(Expect(&f, 3, 7, 100));
}

static void TestStopWhileService2IsDown()
{
    SchedulerFixture f;
    Setup(&f);
    NetClose(f.listener);
    f.listener = INVALID_SOCKET;
    REQUIRE(SchedulerStart(&f.scheduler, &f.config, f.queues, f.hStop, f.hMsg));
    REQUIRE(Put(&f, 0, 1, 100));
    Sleep(100);

    uint64_t start = QpcNow();
    SchedulerStop(&f.scheduler);
    CHECK(UsSince(start) < 1000000);
}

static void TestStopWhileSendIsBlocked()
{
    SchedulerFixture f;
    Setup(&f);
    REQUIRE(SchedulerStart(&f.scheduler, &f.config, f.queues, f.hStop, f.hMsg));
    REQUIRE(Accept(&f));

    // Servis 2 ne čita: mali prijemni i predajni bafer se brzo napune i send blokira
    int small = 1024;
    setsockopt(f.server, SOL_SOCKET, SO_RCVBUF, (const char*)&small, sizeof(small));
    setsockopt(f.scheduler.socket, SOL_SOCKET, SO_SNDBUF, (const char*)&small, sizeof(small));
    for (int i = 0; i < CAPACITY; i++)
        REQUIRE(Put(&f, 0, 1, MAX_MSG_SIZE));
    Sleep(300);

    uint64_t start = QpcNow();
    SchedulerStop(&f.scheduler);
    CHECK(UsSince(start) < 2000000);
    CHECK(f.scheduler.sent < CAPACITY);     // send je zaista bio blokiran
}

/** Klijent -> prijem Servisa 1 -> redovi -> DRR -> TR Servisa 2. */
static void TestClientToService2()
{
    const int CLIENT_ID = 4;
    const int COUNT = 1000;
    const int SIZE = 200;
    Queue queues[NUM_PRIO];
    for (int i = 0; i < NUM_PRIO; i++)
        QueueInit(&queues[i], CAPACITY);
    HANDLE hStop = CreateEvent(NULL, TRUE, FALSE, NULL);
    HANDLE hMsg = CreateEvent(NULL, FALSE, FALSE, NULL);
    FifoQueue inQ;
    REQUIRE(FifoInit(&inQ, COUNT));

    Intake intake;
    REQUIRE(IntakeStart(&intake, 0, &inQ, hStop));
    SchedulerConfig config = { LOOPBACK, NetLocalPort(intake.listener), { 4000, 2000, 1000, 500 }, 0 };
    Scheduler scheduler;
    REQUIRE(SchedulerStart(&scheduler, &config, queues, hStop, hMsg));
    Ingress ingress;
    REQUIRE(IngressStart(&ingress, 0, queues, hStop, hMsg));

    SOCKET client = NetConnect(LOOPBACK, IngressPort(&ingress));
    char hello[HELLO_SIZE];
    HelloPack(hello, CLIENT_ID);
    char status = HELLO_BUSY;
    REQUIRE(SendAll(client, hello, HELLO_SIZE) && RecvAll(client, &status, 1) && status == HELLO_OK);

    char data[SIZE] = {};
    for (int i = 0; i < COUNT; i++)
    {
        memcpy(data, &i, sizeof(i));
        Message m = {};
        m.clientId = CLIENT_ID;
        m.priority = i % NUM_PRIO;
        m.size = SIZE;
        m.data = data;
        REQUIRE(MessageSend(client, &m));
    }

    // svaka poruka stiže tačno jednom, a unutar prioriteta istim redom kojim je poslata
    int next[NUM_PRIO] = { 0, 1, 2, 3 };
    int received = 0;
    Message m;
    while (received < COUNT && FifoPop(&inQ, &m, hStop, TIMEOUT_MS) == FIFO_OK)
    {
        int sequence = -1;
        memcpy(&sequence, m.data, sizeof(sequence));
        CHECK(sequence == next[m.priority]);
        next[m.priority] += NUM_PRIO;
        free(m.data);
        received++;
    }
    CHECK(received == COUNT);

    NetClose(client);
    IngressStop(&ingress);
    SchedulerStop(&scheduler);
    IntakeStop(&intake);
    FifoDestroy(&inQ);
    CloseHandle(hStop);
    CloseHandle(hMsg);
    for (int i = 0; i < NUM_PRIO; i++)
        QueueDestroy(&queues[i]);
}

void RunSchedulerTests()
{
    printf("Scheduler (Servis 1 -> Servis 2):\n");
    if (!NetInit())
    {
        printf("    FAIL NetInit\n");
        g_testsFailed++;
        return;
    }
    RUN_TEST(TestSendsInDrrOrderWithWaitTime);
    RUN_TEST(TestReconnectsWithoutLosingMessages);
    RUN_TEST(TestKeepsMessagesWhileService2IsDown);
    RUN_TEST(TestStopWhileService2IsDown);
    RUN_TEST(TestStopWhileSendIsBlocked);
    RUN_TEST(TestClientToService2);
    NetCleanup();
}
