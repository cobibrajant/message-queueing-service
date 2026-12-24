#include "IngressTests.h"
#include "TestFramework.h"
#include "Ingress.h"
#include "Config.h"
#include "Protocol.h"

#include <stdlib.h>
#include <string.h>

// ---------------------------------------------------------------- pomoćne funkcije

const DWORD WAIT_MS = 5000;         // gornja granica svakog čekanja, da test sa greškom ne visi
const DWORD SETTLE_MS = 100;        // koliko se čeka da se potvrdi da se nešto NIJE desilo
const int TEST_CAPACITY = 8;

/** Redovi, događaji i pokrenut Ingress na slobodnom portu. */
struct Fixture
{
    Queue queues[NUM_PRIO];
    HANDLE hStop;
    HANDLE hMsg;
    Ingress ingress;
    unsigned short port;
    bool running;
};

static bool Start(Fixture* f, int capacity)
{
    memset(f, 0, sizeof(*f));
    for (int i = 0; i < NUM_PRIO; i++)
        if (!QueueInit(&f->queues[i], capacity))
            return false;
    f->hStop = CreateEvent(NULL, TRUE, FALSE, NULL);
    f->hMsg = CreateEvent(NULL, FALSE, FALSE, NULL);
    f->running = IngressStart(&f->ingress, 0, f->queues, f->hStop, f->hMsg);
    if (f->running)
        f->port = IngressPort(&f->ingress);
    return f->running;
}

static void Stop(Fixture* f)
{
    if (f->running)
        IngressStop(&f->ingress);
    f->running = false;
    for (int i = 0; i < NUM_PRIO; i++)
        QueueDestroy(&f->queues[i]);
    CloseHandle(f->hStop);
    CloseHandle(f->hMsg);
}

/** Povezuje se bez handshake-a; recv ima timeout. */
static SOCKET Dial(unsigned short port)
{
    SOCKET s = NetConnect("127.0.0.1", port);
    if (s != INVALID_SOCKET)
    {
        DWORD timeout = WAIT_MS;
        setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char*)&timeout, sizeof(timeout));
    }
    return s;
}

/** Povezuje se i radi handshake; *status je odgovor servisa. */
static SOCKET Join(unsigned short port, int clientId, char* status)
{
    SOCKET s = Dial(port);
    char hello[HELLO_SIZE];
    HelloPack(hello, clientId);
    if (s != INVALID_SOCKET && SendAll(s, hello, HELLO_SIZE) && RecvAll(s, status, 1))
        return s;
    NetClose(s);
    return INVALID_SOCKET;
}

/** Šalje zaglavlje i `size` bajtova sa vrednošću fill (size <= 0 šalje samo zaglavlje). */
static bool SendMsg(SOCKET s, int clientId, int priority, int size, char fill)
{
    char header[HDR_SIZE];
    HeaderPack(header, clientId, priority, size, 0);
    if (!SendAll(s, header, HDR_SIZE))
        return false;
    if (size <= 0 || size > MAX_MSG_SIZE)
        return true;
    char data[MAX_MSG_SIZE];
    memset(data, fill, (size_t)size);
    return SendAll(s, data, size);
}

static bool WaitCount(Queue* q, int expected)
{
    ULONGLONG deadline = GetTickCount64() + WAIT_MS;
    while (QueueCount(q) != expected && GetTickCount64() < deadline)
        Sleep(1);
    return QueueCount(q) == expected;
}

/** True ako je servis zatvorio vezu (recv vraća 0 ili grešku, ali ne zbog timeout-a). */
static bool ClosedByServer(SOCKET s)
{
    char byte;
    int n = recv(s, &byte, 1, 0);
    return n == 0 || (n == SOCKET_ERROR && WSAGetLastError() != WSAETIMEDOUT);
}

/** Skida poruku i proverava klijenta, veličinu i sadržaj. */
static bool Take(Queue* q, int clientId, int size, char fill)
{
    Message m;
    if (QueueDequeue(q, &m) != DEQUEUE_OK)
        return false;
    bool ok = m.clientId == clientId && m.size == size && m.tEnqueue != 0;
    for (int i = 0; ok && i < size; i++)
        ok = m.data[i] == fill;
    free(m.data);
    return ok;
}

// ---------------------------------------------------------------- testovi

static void TestConfig()
{
    ServiceConfig c;
    char name[] = "Service1", port[] = "--port", capacity[] = "--capacity", other[] = "--sto";
    char v1[] = "6000", v2[] = "25", zero[] = "0", big[] = "70000", junk[] = "12x";

    char* none[] = { name };
    CHECK(ConfigParse(1, none, &c) && c.port == DEFAULT_SERVICE1_PORT && c.queueCapacity == DEFAULT_QUEUE_CAPACITY);
    char* both[] = { name, port, v1, capacity, v2 };
    CHECK(ConfigParse(5, both, &c) && c.port == 6000 && c.queueCapacity == 25);

    char* missing[] = { name, port };
    CHECK(!ConfigParse(2, missing, &c));
    char* unknown[] = { name, other, v1 };
    CHECK(!ConfigParse(3, unknown, &c));
    char* badZero[] = { name, capacity, zero };
    CHECK(!ConfigParse(3, badZero, &c));
    char* badBig[] = { name, port, big };
    CHECK(!ConfigParse(3, badBig, &c));
    char* badJunk[] = { name, port, junk };
    CHECK(!ConfigParse(3, badJunk, &c));

    char atLimit[] = "10000", overLimit[] = "10001";
    char* largest[] = { name, capacity, atLimit };
    CHECK(ConfigParse(3, largest, &c) && c.queueCapacity == 10000);
    char* tooLarge[] = { name, capacity, overLimit };
    CHECK(!ConfigParse(3, tooLarge, &c));

    char host[] = "--s2-host", s2[] = "--s2-port", quanta[] = "--quanta", rate[] = "--rate";
    char pc2[] = "racunar2", p2[] = "7000", q[] = "1000,1000,500,250", bps[] = "50000";
    CHECK(ConfigParse(1, none, &c) && c.s2Port == DEFAULT_SERVICE2_PORT && c.rateBps == 0 && c.quantum[0] == 4000 && c.quantum[3] == 500);
    char* link[] = { name, host, pc2, s2, p2, quanta, q, rate, bps };
    CHECK(ConfigParse(9, link, &c) && strcmp(c.s2Host, "racunar2") == 0 && c.s2Port == 7000 && c.rateBps == 50000);
    CHECK(c.quantum[0] == 1000 && c.quantum[1] == 1000 && c.quantum[2] == 500 && c.quantum[3] == 250);

    char three[] = "1,2,3", five[] = "1,2,3,4,5", zeroQuantum[] = "1,0,3,4", gap[] = "1,,3,4";
    char* bad[] = { three, five, zeroQuantum, gap };
    for (char* text : bad)
    {
        char* args[] = { name, quanta, text };
        CHECK(!ConfigParse(3, args, &c));
    }
}

static void TestAcceptErrorClassification()
{
    CHECK(IngressAcceptErrorIsFatal(WSAENOTSOCK));
    CHECK(IngressAcceptErrorIsFatal(WSAEINVAL));
    CHECK(IngressAcceptErrorIsFatal(WSAEINTR));
    CHECK(!IngressAcceptErrorIsFatal(WSAECONNRESET));
    CHECK(!IngressAcceptErrorIsFatal(WSAEMFILE));
    CHECK(!IngressAcceptErrorIsFatal(WSAENOBUFS));
    CHECK(!IngressAcceptErrorIsFatal(WSAENETDOWN));
}

static void TestMessagesGoToPriorityQueues()
{
    Fixture f;
    REQUIRE(Start(&f, TEST_CAPACITY));
    char status = HELLO_BUSY;
    SOCKET s = Join(f.port, 7, &status);
    REQUIRE(s != INVALID_SOCKET);
    CHECK(status == HELLO_OK);

    // posle svake poruke ceka se event: servis mora da ga signalizira posle svakog upisa, ne samo prvog
    CHECK(SendMsg(s, 7, 2, 10, 'a'));
    CHECK(WaitForSingleObject(f.hMsg, WAIT_MS) == WAIT_OBJECT_0);
    CHECK(SendMsg(s, 7, 0, 1, 'b'));
    CHECK(WaitForSingleObject(f.hMsg, WAIT_MS) == WAIT_OBJECT_0);
    CHECK(SendMsg(s, 7, 2, MAX_MSG_SIZE, 'c'));
    CHECK(WaitForSingleObject(f.hMsg, WAIT_MS) == WAIT_OBJECT_0);
    CHECK(SendMsg(s, 7, NUM_PRIO - 1, 3, 'd'));
    CHECK(WaitForSingleObject(f.hMsg, WAIT_MS) == WAIT_OBJECT_0);

    CHECK(WaitCount(&f.queues[2], 2));
    CHECK(WaitCount(&f.queues[0], 1));
    CHECK(WaitCount(&f.queues[NUM_PRIO - 1], 1));
    CHECK(QueueCount(&f.queues[1]) == 0);

    CHECK(Take(&f.queues[2], 7, 10, 'a'));      // redosled unutar prioriteta
    CHECK(Take(&f.queues[2], 7, MAX_MSG_SIZE, 'c'));
    CHECK(Take(&f.queues[0], 7, 1, 'b'));
    CHECK(Take(&f.queues[NUM_PRIO - 1], 7, 3, 'd'));
    CHECK(f.ingress.received == 4);

    NetClose(s);
    Stop(&f);
}

/** Šalje jedno neispravno zaglavlje i proverava da servis zatvara vezu i ništa ne upisuje. */
static void ExpectRejected(Fixture* f, int clientId, int headerClientId, int priority, int size)
{
    char status = HELLO_BUSY;
    SOCKET s = Join(f->port, clientId, &status);
    REQUIRE(s != INVALID_SOCKET && status == HELLO_OK);
    CHECK(SendMsg(s, headerClientId, priority, size, 'x'));
    CHECK(ClosedByServer(s));
    for (int i = 0; i < NUM_PRIO; i++)
        CHECK(QueueCount(&f->queues[i]) == 0);
    NetClose(s);
}

static void TestInvalidHeaderClosesConnection()
{
    Fixture f;
    REQUIRE(Start(&f, TEST_CAPACITY));
    ExpectRejected(&f, 1, 1, 0, 0);
    ExpectRejected(&f, 2, 2, 0, MAX_MSG_SIZE + 1);
    ExpectRejected(&f, 3, 3, 0, -1);
    ExpectRejected(&f, 4, 4, NUM_PRIO, 10);
    ExpectRejected(&f, 5, 5, -1, 0);
    ExpectRejected(&f, 6, 99, 0, 0);            // clientId ne odgovara konekciji
    CHECK(f.ingress.invalid == 6);
    Stop(&f);
}

static void TestDuplicateClientIdRejected()
{
    Fixture f;
    REQUIRE(Start(&f, TEST_CAPACITY));
    char first = HELLO_BUSY, second = HELLO_OK;
    SOCKET a = Join(f.port, 5, &first);
    SOCKET b = Join(f.port, 5, &second);
    REQUIRE(a != INVALID_SOCKET && b != INVALID_SOCKET);
    CHECK(first == HELLO_OK);
    CHECK(second == HELLO_BUSY);
    CHECK(ClosedByServer(b));
    CHECK(f.ingress.busy == 1);

    CHECK(SendMsg(a, 5, 1, 4, 'k'));            // prva veza i dalje radi
    CHECK(WaitCount(&f.queues[1], 1));

    NetClose(a);
    NetClose(b);
    Stop(&f);
}

static void TestClientIdFreedAfterDisconnect()
{
    Fixture f;
    REQUIRE(Start(&f, TEST_CAPACITY));
    char status = HELLO_BUSY;
    SOCKET a = Join(f.port, 8, &status);
    REQUIRE(a != INVALID_SOCKET && status == HELLO_OK);
    NetClose(a);

    // servis primećuje prekid asinhrono, pa se ponavlja dok clientId ne bude slobodan
    ULONGLONG deadline = GetTickCount64() + WAIT_MS;
    status = HELLO_BUSY;
    while (status != HELLO_OK && GetTickCount64() < deadline)
    {
        SOCKET b = Join(f.port, 8, &status);
        NetClose(b);
        Sleep(1);
    }
    CHECK(status == HELLO_OK);
    Stop(&f);
}

static void TestFullQueueBlocksOnlyThatClient()
{
    Fixture f;
    REQUIRE(Start(&f, 2));
    char sa = HELLO_BUSY, sb = HELLO_BUSY;
    SOCKET a = Join(f.port, 1, &sa);
    SOCKET b = Join(f.port, 2, &sb);
    REQUIRE(a != INVALID_SOCKET && b != INVALID_SOCKET);

    for (int i = 0; i < 4; i++)
        CHECK(SendMsg(a, 1, 0, 8, (char)('a' + i)));
    CHECK(WaitCount(&f.queues[0], 2));
    Sleep(SETTLE_MS);
    CHECK(f.ingress.received == 2);             // treća poruka čeka mesto

    CHECK(SendMsg(b, 2, 3, 8, 'z'));            // drugi prioritet nije blokiran
    CHECK(WaitCount(&f.queues[3], 1));

    CHECK(Take(&f.queues[0], 1, 8, 'a'));       // oslobođeno mesto pušta treću
    CHECK(WaitCount(&f.queues[0], 2));
    CHECK(Take(&f.queues[0], 1, 8, 'b'));
    CHECK(Take(&f.queues[0], 1, 8, 'c'));
    CHECK(WaitCount(&f.queues[0], 1));
    CHECK(Take(&f.queues[0], 1, 8, 'd'));

    NetClose(a);
    NetClose(b);
    Stop(&f);
}

static void TestStopWithBlockedAndIdleClients()
{
    Fixture f;
    REQUIRE(Start(&f, 1));
    char status = HELLO_BUSY;
    SOCKET blocked = Join(f.port, 1, &status);      // nit čeka mesto u punom redu
    SOCKET idle = Join(f.port, 2, &status);         // nit čeka zaglavlje u recv
    SOCKET half = Join(f.port, 3, &status);         // nit čeka podatke posle zaglavlja
    SOCKET silent = Dial(f.port);                   // nit čeka handshake
    REQUIRE(blocked != INVALID_SOCKET && idle != INVALID_SOCKET && half != INVALID_SOCKET && silent != INVALID_SOCKET);

    CHECK(SendMsg(blocked, 1, 0, 16, 'a'));
    CHECK(SendMsg(blocked, 1, 0, 16, 'b'));
    char header[HDR_SIZE];
    HeaderPack(header, 3, 1, 100, 0);
    CHECK(SendAll(half, header, HDR_SIZE));
    CHECK(WaitCount(&f.queues[0], 1));
    Sleep(SETTLE_MS);

    ULONGLONG start = GetTickCount64();
    IngressStop(&f.ingress);
    f.running = false;
    CHECK(GetTickCount64() - start < WAIT_MS);
    CHECK(ClosedByServer(idle));
    CHECK(ClosedByServer(silent));

    NetClose(blocked);
    NetClose(idle);
    NetClose(half);
    NetClose(silent);
    Stop(&f);       // oslobađa i poruku zaostalu u redu
}

/** `rounds` puta se povezuje, šalje poruku i prekida vezu. */
static void Churn(Fixture* f, int rounds)
{
    for (int i = 0; i < rounds; i++)
    {
        char status = HELLO_BUSY;
        SOCKET s = Join(f->port, 100 + i, &status);
        REQUIRE(s != INVALID_SOCKET && status == HELLO_OK);
        CHECK(SendMsg(s, 100 + i, 0, 4, 'q'));
        CHECK(WaitCount(&f->queues[0], 1));
        CHECK(Take(&f->queues[0], 100 + i, 4, 'q'));
        NetClose(s);
    }
}

static void TestDisconnectedClientsDoNotLeakHandles()
{
    Fixture f;
    REQUIRE(Start(&f, TEST_CAPACITY));
    Churn(&f, 5);               // prvi prolaz: WinSock i sistem prave svoje trajne handle-ove
    Sleep(SETTLE_MS);
    DWORD before = 0, after = 0;
    GetProcessHandleCount(GetCurrentProcess(), &before);

    const int ROUNDS = 100;
    Churn(&f, ROUNDS);
    Sleep(SETTLE_MS);
    GetProcessHandleCount(GetCurrentProcess(), &after);
    CHECK(after < before + ROUNDS / 2);     // curenje po vezi bi dalo bar ROUNDS novih handle-ova
    Stop(&f);
}

void RunIngressTests()
{
    printf("Ingress (Servis 1):\n");
    if (!NetInit())
    {
        printf("  [FAIL] NetInit\n");
        g_testsFailed++;
        return;
    }
    RUN_TEST(TestConfig);
    RUN_TEST(TestAcceptErrorClassification);
    RUN_TEST(TestMessagesGoToPriorityQueues);
    RUN_TEST(TestInvalidHeaderClosesConnection);
    RUN_TEST(TestDuplicateClientIdRejected);
    RUN_TEST(TestClientIdFreedAfterDisconnect);
    RUN_TEST(TestFullQueueBlocksOnlyThatClient);
    RUN_TEST(TestStopWithBlockedAndIdleClients);
    RUN_TEST(TestDisconnectedClientsDoNotLeakHandles);
    NetCleanup();
}
