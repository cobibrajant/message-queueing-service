#include "NetUtilTests.h"
#include "TestFramework.h"
#include "NetUtil.h"

#include <stdlib.h>
#include <string.h>

// ---------------------------------------------------------------- pomoćne funkcije

static const char* LOOPBACK = "127.0.0.1";

/** Port na kom socket sluša (NetListen(0) bira slobodan port). */
static unsigned short LocalPort(SOCKET s)
{
    sockaddr_in addr;
    int len = sizeof(addr);
    if (getsockname(s, (sockaddr*)&addr, &len) == SOCKET_ERROR)
        return 0;
    return ntohs(addr.sin_port);
}

/** Par povezanih soketa preko loopback-a: client (NetConnect) i server (accept). */
struct SocketPair
{
    SOCKET listener;
    SOCKET client;
    SOCKET server;
};

static bool OpenPair(SocketPair* p)
{
    p->client = p->server = INVALID_SOCKET;
    p->listener = NetListen(0);
    if (p->listener == INVALID_SOCKET)
        return false;
    p->client = NetConnect(LOOPBACK, LocalPort(p->listener));
    if (p->client == INVALID_SOCKET)
        return false;
    p->server = accept(p->listener, NULL, NULL);
    return p->server != INVALID_SOCKET;
}

static void ClosePair(SocketPair* p)
{
    NetClose(p->client);
    NetClose(p->server);
    NetClose(p->listener);
    p->client = p->server = p->listener = INVALID_SOCKET;
}

/** Bajt na poziciji i u test podacima (ponavlja se na 251, pa se pomeranje u toku lako primeti). */
static char Pattern(int i)
{
    return (char)(i % 251);
}

struct SendArgs
{
    SOCKET s;
    const char* buf;
    int len;
    int chunk;      /**< koliko bajtova po SendAll pozivu (deli poruku u delove) */
    bool ok;
};

/** Šalje buf u delovima od `chunk` bajtova. */
static DWORD WINAPI SendThread(LPVOID p)
{
    SendArgs* a = (SendArgs*)p;
    a->ok = true;
    for (int off = 0; off < a->len && a->ok; off += a->chunk)
    {
        int n = (a->len - off < a->chunk) ? a->len - off : a->chunk;
        a->ok = SendAll(a->s, a->buf + off, n);
        if (a->chunk < 4)
            Sleep(1);   // mali delovi stižu kao odvojeni TCP segmenti
    }
    return 0;
}

struct RecvArgs
{
    SOCKET s;
    char* buf;
    int len;
    bool ok;
};

static DWORD WINAPI RecvThread(LPVOID p)
{
    RecvArgs* a = (RecvArgs*)p;
    a->ok = RecvAll(a->s, a->buf, a->len);
    return 0;
}

// ---------------------------------------------------------------- testovi

static void TestInvalidArguments()
{
    char b[4] = { 0 };
    CHECK(!SendAll(INVALID_SOCKET, b, -1));
    CHECK(!RecvAll(INVALID_SOCKET, b, -1));
    CHECK(!SendAll(INVALID_SOCKET, NULL, 4));
    CHECK(!RecvAll(INVALID_SOCKET, NULL, 4));
    CHECK(SendAll(INVALID_SOCKET, b, 0));   // nula bajtova: nema šta da se radi
    CHECK(RecvAll(INVALID_SOCKET, b, 0));
    CHECK(!SendAll(INVALID_SOCKET, b, 4));  // neispravan socket
    CHECK(NetConnect(NULL, 1) == INVALID_SOCKET);
    NetClose(INVALID_SOCKET);               // ne sme da pukne
}

static void TestExchangeBothDirections()
{
    SocketPair p;
    REQUIRE(OpenPair(&p));

    const char req[] = "zahtev";
    const char resp[] = "odgovor!";
    char buf[16] = { 0 };
    CHECK(SendAll(p.client, req, sizeof(req)));
    CHECK(RecvAll(p.server, buf, sizeof(req)) && memcmp(buf, req, sizeof(req)) == 0);
    CHECK(SendAll(p.server, resp, sizeof(resp)));
    CHECK(RecvAll(p.client, buf, sizeof(resp)) && memcmp(buf, resp, sizeof(resp)) == 0);
    ClosePair(&p);
}

static void TestFragmentedMessage()
{
    // zaglavlje od 20 B stiže bajt po bajt: RecvAll mora da ga sastavi u celini
    SocketPair p;
    REQUIRE(OpenPair(&p));

    const int LEN = 20;
    char out[LEN], in[LEN];
    for (int i = 0; i < LEN; i++)
        out[i] = Pattern(i);
    memset(in, 0, sizeof(in));

    SendArgs a = { p.client, out, LEN, 1, false };
    HANDLE t = CreateThread(NULL, 0, SendThread, &a, 0, NULL);
    REQUIRE(t != NULL);
    CHECK(RecvAll(p.server, in, LEN));
    CHECK(WaitForSingleObject(t, 5000) == WAIT_OBJECT_0);
    CloseHandle(t);
    CHECK(a.ok);
    CHECK(memcmp(in, out, LEN) == 0);
    ClosePair(&p);
}

static void TestLargeTransfer()
{
    // 4 MB je više od TCP bafera: send mora da se ponavlja dok druga strana čita
    const int LEN = 4 * 1024 * 1024;
    char* out = (char*)malloc(LEN);
    char* in = (char*)malloc(LEN);
    SocketPair p;
    bool ready = out != NULL && in != NULL && OpenPair(&p);
    if (!ready)
    {
        free(out);
        free(in);
        CHECK(ready);
        return;
    }
    for (int i = 0; i < LEN; i++)
        out[i] = Pattern(i);
    memset(in, 0, LEN);

    SendArgs a = { p.client, out, LEN, LEN, false };    // jedan SendAll za ceo blok
    HANDLE t = CreateThread(NULL, 0, SendThread, &a, 0, NULL);
    CHECK(t != NULL);
    if (t != NULL)
    {
        CHECK(RecvAll(p.server, in, LEN));
        CHECK(WaitForSingleObject(t, 30000) == WAIT_OBJECT_0);
        CloseHandle(t);
        CHECK(a.ok);
        CHECK(memcmp(in, out, LEN) == 0);
    }
    ClosePair(&p);
    free(out);
    free(in);
}

static void TestPeerClosedMidMessage()
{
    // pošiljalac pošalje pola zaglavlja i zatvori vezu: RecvAll vraća false (delimična poruka se odbacuje)
    SocketPair p;
    REQUIRE(OpenPair(&p));
    char half[10] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10 };
    CHECK(SendAll(p.client, half, sizeof(half)));
    NetClose(p.client);
    p.client = INVALID_SOCKET;

    char buf[20];
    CHECK(!RecvAll(p.server, buf, sizeof(buf)));
    ClosePair(&p);
}

static void TestPeerClosedCleanly()
{
    SocketPair p;
    REQUIRE(OpenPair(&p));
    NetClose(p.client);
    p.client = INVALID_SOCKET;
    char c;
    CHECK(!RecvAll(p.server, &c, 1));   // recv vraća 0: veza zatvorena
    ClosePair(&p);
}

static void TestCloseUnblocksRecv()
{
    // nit je blokirana u RecvAll; NetClose iz druge niti mora da je odblokira (graceful shutdown)
    SocketPair p;
    REQUIRE(OpenPair(&p));
    char buf[8];
    RecvArgs a = { p.server, buf, sizeof(buf), true };
    HANDLE t = CreateThread(NULL, 0, RecvThread, &a, 0, NULL);
    REQUIRE(t != NULL);
    Sleep(50);
    CHECK(WaitForSingleObject(t, 0) == WAIT_TIMEOUT);   // još čeka podatke

    NetClose(p.server);
    p.server = INVALID_SOCKET;
    CHECK(WaitForSingleObject(t, 5000) == WAIT_OBJECT_0);
    CHECK(!a.ok);
    CloseHandle(t);
    ClosePair(&p);
}

static void TestConnectRefused()
{
    // port na kom niko ne sluša: NetConnect vraća INVALID_SOCKET (Windows ponavlja SYN, traje ~2 s)
    SOCKET l = NetListen(0);
    REQUIRE(l != INVALID_SOCKET);
    unsigned short port = LocalPort(l);
    NetClose(l);
    CHECK(port != 0);
    SOCKET s = NetConnect(LOOPBACK, port);
    CHECK(s == INVALID_SOCKET);
    NetClose(s);
}

static void TestListenPortInUse()
{
    SOCKET l1 = NetListen(0);
    REQUIRE(l1 != INVALID_SOCKET);
    SOCKET l2 = NetListen(LocalPort(l1));   // isti port je zauzet
    CHECK(l2 == INVALID_SOCKET);
    NetClose(l2);
    NetClose(l1);
}

// ---------------------------------------------------------------- pokretanje

void RunNetUtilTests()
{
    printf("NetUtil:\n");
    if (!NetInit())
    {
        printf("  [FAIL] NetInit\n");
        g_testsRun++;
        g_testsFailed++;
        return;
    }
    RUN_TEST(TestInvalidArguments);
    RUN_TEST(TestExchangeBothDirections);
    RUN_TEST(TestFragmentedMessage);
    RUN_TEST(TestLargeTransfer);
    RUN_TEST(TestPeerClosedMidMessage);
    RUN_TEST(TestPeerClosedCleanly);
    RUN_TEST(TestCloseUnblocksRecv);
    RUN_TEST(TestConnectRefused);
    RUN_TEST(TestListenPortInUse);
    NetCleanup();
}
