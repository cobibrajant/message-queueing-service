# CLAUDE.md — Message Queueing Service (DRR), projekat #11, IKP 2026/27

Instrukcije za rad na ovom repozitorijumu. Sažetak zadatka, dizajna i kriterijuma ocenjivanja je ovde, da bi
repo bio samostalan. Izvori istine su PDF-ovi u nadređenom folderu (`..\projekat-11.pdf`, `..\dizajn.pdf`,
`..\pravila_polaganja.pdf`). Ako se nešto ovde ne slaže sa `dizajn.pdf`, **važi dizajn.pdf**, a u njemu
sekcije „DOPUNE DIZAJNA" **imaju prednost** nad osnovnim dijagramom (menjaju semafor → event, dodaju
per-klijent redove na Servisu 2, reconnect, byte order, throttle itd.).

Tim: Lazar Mitrović (PR 54/2022) i Aleksa Kulić (PR 155/2022). **Podela posla je u §13 — pre nego što počneš da radiš,
proveri čija je celina; tuđu celinu ne diraj bez dogovora.**

Ovaj fajl je u gitu i deli se između članova tima (Lazar i Aleksa); menjati ga samo svesno, jer važi za oba Claude-a.
PDF-ovi (`..\*.pdf`) su u Lazarovom nadređenom folderu (van repoa); Aleksa ih ima sa predmeta — putanje
`..\dizajn.pdf` čitaj kao „dizajn.pdf sa predmeta".

## 1. Zadatak

Servis za razmenu poruka između klijentskih procesa na **dva računara**. Svaka poruka ima prioritet 0..3
(0 najviši). Servis 1 (pošiljalac) drži poseban red po prioritetu i šalje ka Servisu 2 (primalac) algoritmom
**Deficit Round Robin**: kvantumi po redu u bajtovima (npr. 4000/2000/1000/500); red u krugu šalje poruke dok
mu staje u deficit. Klijent na drugoj strani prima poruke po redosledu dolaska i ispisuje **prioritet i vreme
čekanja** svake poruke.

Interfejs servisa (klijentska biblioteka):
- `Connect(int clientId)`
- `SendMessage(int clientId, int priority, void *message, int messageSize)`

Testirati na malom i velikom broju zahteva (~10.000) i dokumentovati. Poruke idu **samo u jednom smeru**:
`Proces A/B → Servis 1 → Servis 2 → Proces A'/B'`. Klijenti na Računaru 1 samo šalju, klijenti na Računaru 2
samo primaju i ispisuju `p, wait [ms]`. Nema aplikativnih poruka od Servisa 2 ka Servisu 1.

## 2. Opšta ograničenja (ne kršiti)

- **C/C++, Windows, Visual Studio, WinSock2**, x64. Komunikacija isključivo preko soketa (TCP).
- **Zabranjen STL** (`std::vector`, `std::queue`, `std::map`, `std::string`, `std::thread`, `std::mutex`,
  `std::atomic`…). Sve strukture podataka (kružni bafer/red, hash mapa sa ulančavanjem, FIFO) pišemo sami.
  Koristiti Win32: `CreateThread`/`_beginthreadex`, `CRITICAL_SECTION`, `CreateEvent`, `CreateSemaphore`,
  `Interlocked*`, `QueryPerformanceCounter`. C standardna biblioteka (`stdio`, `string.h`, `stdlib.h`) je OK.
- **Svaka struktura podataka ima svoje testove** koji dokazuju ispravnost.
- **Graceful shutdown**: sve niti same izlaze (`hStopEvent`), svi soketi i handle-ovi se zatvaraju, sva memorija
  se oslobađa (`free` poruka zaostalih u redovima, `CloseHandle`, `closesocket`, `WSACleanup`). Nema curenja
  memorije ni handle-ova → dokaz: **UMDH izveštaj + performance counter-i**.
- **Clean code**: odvojeni `.h` i `.cpp`, dokumentovane metode (u `.h`, **jedan kratak `/** ... */` red po funkciji/strukturi**; Claude ne piše `@file`/`@brief`/`@param`/`@return` blokove ni duge opise — komentari ne smeju da budu obimni; to je uputstvo za Claude-a, CI ga ne proverava), zajednički delovi
  (strukture podataka, rad sa soketima, protokol, merenje vremena) u **posebnim bibliotekama** (`.lib`), deljenim
  između Servisa 1, Servisa 2 i klijenata.
- Stil: identifikatori na engleskom kao u dizajnu (`hMsgEvent`, `semFree`, `recvAll`…), komentari/dokumentacija
  na srpskom. Bez „magičnih" brojeva — konstante u jednom `.h` (vidi §4).

## 3. Arhitektura (dizajn.pdf + dopune)

### Računar 1 — Servis 1 (pošiljalac)
- **TS1**: prihvatni socket (`listen/accept`); za svakog klijenta kreira nit prijema i registruje ga u hash mapi
  `clientId → ClientInfo`.
- **Nit po klijentu**: `recvAll(zaglavlje, data)` → `malloc` kopija podataka → `tEnqueue = QPC()` →
  `enqueue(red[priority])`. **Pre `malloc` validirati zaglavlje**: `size ∉ [1, 4096]` ili `priority ∉ [0, 3]` →
  poruka se ne prima i **veza sa klijentom se zatvara**. Pre enqueue čeka `{semFree, hStopEvent}` (backpressure
  kad je red pun), posle enqueue `SetEvent(hMsgEvent)`.
- **Redovi**: 4 × `DRRQueue` (`Queue` = kružni bafer + `CRITICAL_SECTION` + `semFree` za slobodna mesta;
  `quantum`, `deficit`).
- **TD (DRR nit)**: čeka na `WaitForMultipleObjects({hStopEvent, hMsgEvent})` (auto-reset `hMsgEvent`, jedan za sva
  4 reda), pa vrti DRR krugove dok svi redovi nisu prazni (`count` se čita pod CS), tek onda ponovo čeka.
  Posle svakog `dequeue` radi `ReleaseSemaphore(semFree, 1)`. Šalje ka Servisu 2 preko jednog TCP soketa.

### DRR krug (ispravljen — implementirati tačno ovako)
```
while true:
  if Wait({hStopEvent, hMsgEvent}) == hStopEvent: break
  do:
    for i in 0..3:
      if isEmpty(red[i]):            // count pod CS
        deficit[i] = 0; continue
      deficit[i] += Q[i]
      loop:
        EnterCS(red[i].cs)
        if red[i].count == 0:        // ispraznio se tokom kruga
          LeaveCS; deficit[i] = 0; break
        if head.size > deficit[i]:   // čeka sledeći krug
          LeaveCS; break
        m = dequeue(red[i])          // pod CS samo skidanje
        LeaveCS
        ReleaseSemaphore(red[i].semFree, 1)
        m.waitUs = usSince(m.tEnqueue)
        sendMessage(m)               // VAN CS
        deficit[i] -= m.size
        free(m.data); throttle(m.size)
  while !allEmpty() and !stop
```
- Deficit se postavlja na 0 i kad je red prazan na početku kruga i kad se isprazni tokom kruga —
  **neiskorišćen deficit se ne prenosi kad je red prazan** (prenosi se samo dok red ima poruku koja ne staje).
- Poruka veća od kvantuma se šalje kad se deficit nakupi: 4096 B u Redu 3 (Q3=500) posle ⌈4096/500⌉ = 9 krugova.
- Pod CS reda se samo skida poruka; `send` je van CS pa nit prijema može da puni red dok traje slanje.

### `waitUs`
- Definicija: samo čekanje u redu na Servisu 1 — od `tEnqueue` (QPC odmah pre enqueue, poruka već cela primljena)
  do QPC neposredno pre `send()` u DRR niti. Ne uključuje prijem od klijenta, mrežu, Servis 2 ni isporuku.
- Oba trenutka sa istog sata (QPC Računara 1). Računanje bez prekoračenja:
  `waitUs = d / f * 10^6 + (d % f) * 10^6 / f`, `d` = razlika QPC vrednosti, `f` = `QueryPerformanceFrequency`.
- Primalac ispisuje `waitUs / 1000.0` ms. `waitUs` se **ne preračunava** pri ponovnom slanju posle reconnect-a.

### Računar 2 — Servis 2 (primalac)
- **TA**: prihvatni socket za klijente A', B'… (`Connect` od primalaca) → hash mapa `clientId → Receiver`.
- **TR**: recv socket, `accept` od Servisa 1; `recvAll` + framing; enqueue u **FIFO red** (CS + semafor).
- **TI**: `dequeue` iz FIFO-a, `lookup` u hash mapi po `clientId`, `enqueue` u `outQ` tog primaoca **bez čekanja**
  (`WaitForSingleObject(semFree, 0)`). TI **više ne radi send**.
- **TK (nit po primaocu)**: skida iz svog `outQ` (ograničen, npr. 64 poruke) i šalje klijentu. Spor/zaglavljen A'
  blokira samo svoju TK; isporuka za B' teče normalno.
- Nepoznat `clientId` (nema u mapi) → poruka se odbacuje: `free(data)`, upozorenje, `dropUnknown++`. Ne čuva se za
  kasnije, Servisu 1 se ne javlja greška.
- Pun `outQ` → odbaci poruku samo za tog klijenta (`dropSlow++`), TI odmah nastavlja.
- Lookup + enqueue se rade pod CS mape; uklanjanje klijenta je takođe pod CS mape (TI nikad ne dira obrisanog).
- Prekid veze klijenta: TK dobije grešku na `send` → ukloni klijenta iz mape, `free()` preostalih iz `outQ`,
  `closesocket`.
- Ista biblioteka struktura i soketa kao Servis 1.

### Veza Servis 1 ↔ Servis 2 (reconnect)
- Vezu **uvek uspostavlja Servis 1** (DRR nit): `connect` u petlji pri pokretanju i posle prekida; između pokušaja
  `WaitForSingleObject(hStopEvent, 1000)` da gašenje radi i tokom čekanja.
- Prekid se otkriva kad `sendAll` vrati `SOCKET_ERROR` → `closesocket`, novi socket, petlja povezivanja.
- Servis 2 ništa ne šalje Servisu 1, pa DRR nit pre svakog slanja proverava `NetPeerClosed` i tako ranije otkriva prekid.
  Poruke koje su već u TCP baferu kad veza pukne mogu da se izgube (nema aplikativne potvrde) — navesti u dokumentaciji.
- Dok veze nema DRR ne skida poruke → redovi se pune → backpressure ka klijentima. **Poruke se ne gube.**
- Poruka u slanju se čuva u `Scheduler.inFlight` (ne oslobađa se); posle reconnect-a **šalje se prva, cela, od prvog
  bajta zaglavlja**. Semantika **at-least-once** — duplikati su mogući i ne filtriraju se.
- Servis 2 (TR): `recvAll` greška ili 0 usred poruke → odbaci delimičnu poruku, `closesocket`, nazad na `accept`
  (listen socket ostaje otvoren).

## 4. Protokol (žica)

```
#define NUM_PRIO     4
#define MAX_MSG_SIZE 4096
#define HDR_SIZE     20

| int32 clientId | int32 priority (0..3) | int32 size | uint64 waitUs | char data[size] |
```
- Fiksno zaglavlje 20 B + `size` bajtova. `recvAll()` ponavlja `recv()` dok ne pročita tačno traženi broj bajtova;
  isto `sendAll()`.
- **Network byte order (big-endian)**. Zaglavlje se serijalizuje **polje po polje** u `char[20]` — struct se ne šalje
  direktno (padding). `clientId/priority/size`: `htonl((uint32_t)x)` / `(int32_t)ntohl(x)`. `waitUs`: ručno
  bajt po bajt:
  ```c
  void put64(char* p, uint64_t v){ for(int k=0;k<8;k++) p[k]=(char)(v>>(56-8*k)); }
  uint64_t get64(const char* p){ uint64_t v=0; for(int k=0;k<8;k++) v=(v<<8)|(unsigned char)p[k]; return v; }
  ```
- Klijentska biblioteka: `SendMessage` vraća grešku za `size <= 0` ili `size > 4096` (i za neispravan prioritet);
  `Connect` otvara TCP vezu ka servisu.

## 5. Strukture podataka (bez STL-a, svaka sa testovima)

```c
struct Message   { int clientId; int priority; int size; char* data; uint64_t tEnqueue; uint64_t waitUs; };  // waitUs: Servis 2 ga prepisuje iz zaglavlja i šalje klijentu
struct Queue     { Message* buffer; int capacity; int head, tail, count;   // kružni bafer
                   CRITICAL_SECTION cs; HANDLE semFree; };                  // semFree (bilo semItems)
struct ClientInfo{ int clientId; SOCKET socket; HANDLE hThread; int active; };
struct HashNode  { int key; ClientInfo value; HashNode* next; };            // Servis 2: value = Receiver
struct HashMap   { HashNode** buckets; int bucketCount; int size; CRITICAL_SECTION cs; };  // ulančavanje
struct DRRQueue  { Queue q; int quantum; int deficit; };
struct Scheduler { DRRQueue q[NUM_PRIO]; HANDLE hMsgEvent /*auto-reset*/; SOCKET sock /*ka Servisu 2*/;
                   Message* inFlight; uint64_t rateBps /*0 = bez ogr.*/; };
struct Receiver  { int clientId; SOCKET socket; HANDLE hSendThread /*TK*/; Queue outQ; long dropped; };
```
Kod pisati generički tamo gde ima smisla (npr. `Queue` ista na obe strane), ali ne preterivati — cilj je da se
izbrane strukture mogu braniti (zašto kružni bafer, zašto hash mapa sa ulančavanjem, složenosti operacija).

## 6. Throttle i stress testovi

`throttle(size)` ograničava propusnost DRR niti na `RATE` B/s (argument komandne linije, `0` = bez ograničenja),
jer na lokalnoj mreži DRR šalje brže nego što klijenti pune redove pa se razlika između prioriteta ne vidi:
```
sent += size; dueMs = sent*1000/RATE; el = msSince(tStart)
if dueMs > el and Wait(hStopEvent, dueMs-el) == hStopEvent: stop
// kad se svi redovi isprazne: tStart = sad, sent = 0
```
**Stress test 1 (kašnjenje po prioritetu, redovi puni):** 4 klijenta-pošiljaoca, svaki na jednom prioritetu 0..3,
šalju poruke od 500 B bez pauze; kapacitet reda 100; `RATE = 50 000 B/s`; trajanje 60 s, prvih 10 s se ne računa.
Primalac upisuje `(p, waitUs, size)` u CSV; po prioritetu računati prosečno i maksimalno kašnjenje i propusnost.

**Stress test 2 (uticaj kvantuma):** isti scenario, skupovi kvantuma. Kad su redovi puni, red `i` dobija udeo
`Qi/ΣQ` propusnosti → `Wi ≈ (100·500 B) / (RATE · Qi/ΣQ)`. Očekivano prosečno kašnjenje:

| Skup | Q0/Q1/Q2/Q3 [B]              | p0     | p1    | p2    | p3    |
|------|------------------------------|--------|-------|-------|-------|
| K1   | 4000/2000/1000/500           | 1,9 s  | 3,8 s | 7,5 s | 15 s  |
| K2   | 1000/1000/1000/1000 (kontrola)| 4 s   | 4 s   | 4 s   | 4 s   |
| K3   | 8000/500/500/500             | 1,2 s  | 19 s  | 19 s  | 19 s  |
| K4   | kao K1, poruke 100–4096 B    | —      | —     | —     | —     |

K4 proverava da DRR deli **bajtove, a ne broj poruka**. Konačne stress testove **dogovoriti sa asistentima**.
Tokom testova pratiti: **CPU, memoriju, mrežno opterećenje, broj niti, context switch/s** (perf counters).
Rezultate (tabele, dijagrami) čuvati u `docs/results/`, zaključke objasniti (zašto bolje/lošije od očekivanog).

## 7. Struktura repozitorijuma i podešavanje projekata

```
MQS.slnx       solution u korenu repoa (Visual Studio 2026, novi .slnx format), 8 projekata
Common/        statička biblioteka: Constants.h (postoji), Queue, HashMap, FifoQueue(ako treba), Protocol (zaglavlje,
               put64/get64), NetUtil (WSA init, sendAll/recvAll, listen/connect helperi), Timing (QPC, usSince)
ClientLib/     Connect, SendMessage (+ funkcija za prijem na strani primaoca — vidi §9); trenutno samo kostur
Service1/      TS1, niti prijema, DRR raspoređivač, throttle, reconnect
Service2/      TA, TR, TI, TK, hash mapa primalaca
SenderClient/  demo/test klijent za Računar 1       ReceiverClient/  ispis „p, wait [ms]" za Računar 2
Tests/         unit testovi struktura + funkcionalni testovi (mali i ~10.000 poruka)
StressTests/   generatori opterećenja + obrada CSV-a
docs/          dokumentacija (pdf/docx/ppt), dizajn, results/, umdh/
```
`.gitignore` pokriva `Debug/`, `Release/`, `x64/`, `.vs/`, `*.VC.db`, `*.sdf`, `*.user`.

**Postavke Visual Studio projekata (već podešeno — održavati):**
- `Common` i `ClientLib` su **Static Library**; `Service1`, `Service2`, `SenderClient`, `ReceiverClient`, `Tests`,
  `StressTests` su **Console App**. Radi se samo **x64** (Win32 konfiguracije postoje u projektima, ali se ne koriste).
- **Bez precompiled header-a** (nema `pch.h`/`pch.cpp`/`framework.h`).
- **Reference:** `ClientLib` → `Common`; `Service1`, `Service2` → `Common`; `SenderClient`, `ReceiverClient`, `Tests`,
  `StressTests` → `Common` + `ClientLib`.
- **Include putanje** (`AdditionalIncludeDirectories`, relativno na `.vcxproj` preko `$(MSBuildThisFileDirectory)..\`):
  `Common` svuda, `ClientLib` u klijentima i testovima. Zato `#include "Queue.h"` radi iz svakog projekta.
- **`ws2_32.lib`** je u *Linker → Input → Additional Dependencies* svih Console App projekata (statičke biblioteke
  ga ne linkuju). Alternativa je `#pragma comment(lib, "ws2_32.lib")` u `Common`.
- Novi `.cpp`/`.h` fajl koji se napravi van Visual Studija mora da se doda u `.vcxproj` (`<ClCompile Include>` /
  `<ClInclude Include>`) i `.vcxproj.filters`, inače se ne kompajlira.
- **Zamka — makro `SendMessage`:** `windows.h` definiše `SendMessage` kao `SendMessageA/W`. Zato `ClientLib.h`
  uključuje `winsock2.h`/`windows.h` pa radi `#undef SendMessage` pre deklaracije; ne uklanjati to i ne uključivati
  `windows.h` posle `ClientLib.h` u drugom redosledu bez provere (nerazrešen simbol pri linkovanju).

## 8. Build, pokretanje, alati

- Build iz komandne linije: `MSBuild.exe MQS.slnx -p:Configuration=Release -p:Platform=x64 -m` (isto za `Debug`);
  MSBuild na ovoj mašini: `C:\Program Files\Microsoft Visual Studio\18\Community\MSBuild\Current\Bin\amd64\MSBuild.exe`.
  Izlaz ide u `x64\<Konfiguracija>\` u korenu (ignorisano). Osnova: x64 Debug i Release prolaze sa **0 upozorenja,
  0 grešaka** — tako i ostaviti. Posle test-builda obrisati `x64\` iz korena (a pred predaju uraditi pun Clean).
- **CI za clean code** (`.github/workflows/clean-code.yml`, GitHub Actions, `windows-latest`) pokreće na svaki push u
  `main` i svaki PR dve skripte; iste se pokreću i lokalno iz PowerShell-a:
  - `./scripts/check-clean-code.ps1` — (1) bez STL-a (`std::`, STL header-i), (2) uz svaki `.cpp` postoji `.h` (osim fajlova sa
    `main`), (3) svaka funkcija i tip u `.h` ima komentar iznad,
    (4) `Common`/`ClientLib` su StaticLibrary, aplikacije referenciraju `Common` (i `ClientLib` klijenti/testovi), linkuju
    `ws2_32.lib`, bez PCH-a, (5) ista funkcija nije definisana u više projekata (treba da ide u `Common`),
    (6) magični brojevi — samo **upozorenje**, ne obara CI (izdvojiti u `Constants.h`).
  - `./scripts/ci-build.ps1` — build x64 Debug i Release sa upozorenjima kao greškama (`-warnaserror`) i pokretanje
    `Tests.exe`. Projekti se grade pojedinačno (ne preko `.slnx`); toolset se bira po instaliranom VS-u (VS 2026 → `v145`,
    VS 2022 → `v143`). Novi izvršni projekat dodati u listu `$apps` u skripti, a novu biblioteku/projekat i u
    `check-clean-code.ps1` (`$libs`/`$apps`).
- Servisi se pokreću sa argumentima komandne linije (portovi, adresa Servisa 2, `RATE`, kvantumi, kapacitet reda).
  Ništa hardkodovano osim podrazumevanih vrednosti iz `Constants.h`.
- Dijagnostika/profilisanje koje se traži na odbrani: **VS Profiler**, **UMDH** (izveštaj se prilaže u arhivi),
  **Performance Counters** (handle count, thread count, context switches, private bytes), **PerfView**, **WinDbg**.
- UMDH: uključiti `gflags /i <exe> +ust`, snimiti `umdh -p:<pid> -f:before.txt`, opteretiti, ugasiti graceful,
  `umdh before.txt after.txt > diff.txt`. Cilj: nema razlike u alokacijama posle gašenja.
- Nikada ne testirati samo na `localhost` kao jedini scenario — proveriti i dva računara (ili bar dve mašine/VM)
  pre odbrane.

## 9. Otvorena pitanja (dizajn ih ne rešava — odluku doneti, upisati u dokumentaciju, pa ovde)

1. **REŠENO — handshake `Connect(clientId)`**: posle TCP konekcije klijent šalje `HELLO_SIZE` (4) bajta `htonl(clientId)`
   (`HelloPack`), servis odgovara jednim bajtom: `HELLO_OK` (0) ili `HELLO_BUSY` (1, zatim zatvara vezu). Isto koriste
   `ClientLib` i Servis 2 (TA). Implementirano na Servisu 1 (`Service1/Ingress.cpp`).
2. **Prijem na strani primaoca**: interfejs navodi samo `Connect` i `SendMessage`; za A'/B' treba funkcija u
   klijentskoj biblioteci (npr. `ReceiveMessage` ili callback) — format poruke Servis 2 → klijent (predlog: isti
   20 B header + data).
3. **REŠENO**: Servis 1 proverava da `clientId` iz zaglavlja odgovara konekciji; ako ne, zatvara vezu.
4. **REŠENO**: duplikat `Connect` sa istim `clientId` — novi se odbija (`HELLO_BUSY`).
5. Portovi: Servis 2 ima **dva** prihvatna socketa (TA za klijente, TR za Servis 1). Port za Servis 1 (TR):
   `DEFAULT_SERVICE2_PORT` = 5200 (Servis 1 ga menja sa `--s2-port`, adresu sa `--s2-host`); port za TA još nije određen.
6. Kapacitet redova Servisa 1 je `DEFAULT_QUEUE_CAPACITY` = 100 (`--capacity`); `outQ` primaoca ~64 još nije određen.
   Podrazumevani port Servisa 1 za klijente: `DEFAULT_SERVICE1_PORT` = 5100 (`--port`).

## 10. Ocenjivanje (50 bodova + 10 kolokvijum) — šta mora da bude spremno

Poeni se priznaju **kumulativno** (da bi se priznali poeni, mora da važi kriterijum za prethodne). Ovo je jedino mesto gde su kriterijumi zapisani (nisu u `README.md`); asistent prati rad kao collaborator na repou.

| Poeni | Kriterijum |
|------:|------------|
| 8  | Dizajn u skladu sa zahtevima sa časa |
| 6  | Dokumentacija po pravilima (poglavlja: Uvod, Dizajn, Strukture podataka, Rezultati testiranja, Zaključak, Potencijalna unapređenja) |
| 8  | Poznavanje struktura podataka i osnova računarskih mreža (TCP/UDP, protokoli, soketi) |
| 8  | Samostalna implementacija i prezentacija zadatka |
| 10 | Projekat implementiran u potpunosti + demonstracija testnih slučajeva (manji bugovi dozvoljeni) |
| 5  | Bez STL-a + stress test sa dokumentovanim rezultatima + VS Profiler + clean code (.h/.cpp, dokumentovane metode, biblioteke) |
| 5  | **Dva** stress testa koja dokazuju optimalnost + bez curenja memorije/handle-ova (UMDH + perf cnt) + UMDH izveštaj + graceful shutdown + PerfView/WinDbg + clean code (common u bibliotekama) |

Odbrana: januar, termin sa asistentima; ako se ne izađe ili ne odbrani → gube se svi dotadašnji bodovi.

## 11. Predaja

- Arhiva (7z/zip/rar) preko Google forme. Ime: **`IKP – <brojevi indeksa>, <Imena i prezimena>, 11`** (svi članovi tima). Za naš tim:
  `IKP – PR 54-2022, PR 155-2022, Lazar Mitrović, Aleksa Kulić, 11` (kosa crta u indeksu zamenjena crticom jer
  nije dozvoljena u imenu fajla).
- Prvo **Clean** u Visual Studiu; obrisati `Debug`, `Release`, `x64`, `*.VC.db`, `*.sdf`. Priložiti UMDH izveštaj i
  dokumentaciju. Arhiva **< ~500 KB** — ne stavljati velike CSV-ove/PDF-ove/binarke u arhivu.

## 12. Kako da radim ovde (Claude)

- Pre izmene dizajna/protokola proveriti `..\dizajn.pdf` (DOPUNE imaju prednost); ne uvoditi STL.
- Svaki novi modul: `.h` sa dokumentovanim funkcijama + `.cpp`; zajedničko ide u `Common`, ne duplirati.
- Uz svaku strukturu podataka pisati i testove; testove za greške (pun red, prazan red, nepoznat ključ, prekid veze).
- Svaka nit mora da ima put do izlaska preko `hStopEvent` — nikad beskonačno blokirajući `recv`/`WaitForSingleObject`
  bez mogućnosti prekida (gasiti `shutdown()` + `closesocket()` da se `recv` odblokira).
- Sva alokacija ima jasnog vlasnika (poruku oslobađa onaj ko je skinuo iz reda i poslao/odbacio).
- Ne commit-ovati i ne pushovati bez izričitog zahteva korisnika.
  U commit poruke i PR opise **ne dodavati Claude kao co-autora** (bez `Co-Authored-By` i „Generated with" linija).
- **README je živi spisak zadataka — ažurirati ga uz svaku izmenu koda:** kad završiš stavku, štikliraj `- [x]`;
  ako posao ne stane ni u jednu stavku, dodaj novu `- [ ]` pod pravu sekciju; veliku stavku razbij na manje kad je
  delimično urađena. Štiklirati tek kad kod prolazi build (0 upozorenja) i, gde stavka to traži, kad prolaze testovi.
  README ne sadrži kriterijume ocenjivanja ni uputstvo za predaju (oni su samo ovde, §10 i §11).
- Pre nego što kažeš da je nešto gotovo, pokreni `./scripts/check-clean-code.ps1` i `./scripts/ci-build.ps1` (§8); oba moraju da prođu.
- Visual Studio je obično otvoren na ovom solution-u: izmene `.vcxproj`/`.slnx` van VS-a traže da korisnik klikne
  „Reload". Prvo neka sačuva (Save All). Computer-use nad VS-om je samo klik (bez kucanja), pa projekte menjati
  preko fajlova, ne preko GUI-ja.

## 13. Podela posla (Lazar / Aleksa)

Svako radi svoju celinu da se ne bi radilo isto. Oznake u `README.md`: **[L]** Lazar, **[A]** Aleksa, **[L+A]** zajedno.
Ako te korisnik zamoli za nešto iz tuđe celine, upozori ga pre nego što počneš.

### Lazar — „Pošiljalac i jezgro" (Servis 1, Računar 1)
- `Common`: **Queue** (urađeno), **Timing** (QPC, `usSince`), **Protocol** (serijalizacija zaglavlja, `put64/get64`).
- **Service1** ceo: TS1 (accept), nit prijema po klijentu + validacija zaglavlja, `Scheduler`/DRR nit, throttle,
  konekcija ka Servisu 2 sa reconnect-om i `inFlight`, graceful shutdown.
- Testovi: `QueueTests`, Timing, Protocol, DRR (kvantumi, poruka veća od kvantuma, backpressure, reconnect).
- **StressTests** (generator opterećenja + obrada CSV-a, skupovi kvantuma K1–K4).
- Dokumentacija: Uvod, Dizajn, Rezultati testiranja. Alati: VS Profiler, UMDH za Servis 1.

### Aleksa — „Mreža, primalac i klijenti" (Servis 2, Računar 2)
- `Common`: **HashMap**, **NetUtil** (WSA init/cleanup, `SendAll`/`RecvAll`, listen/connect, `shutdown`+`closesocket`),
  FIFO red za Servis 2 (reuse `Queue` ako odgovara).
- **ClientLib** (`Connect`, `SendMessage`, prijem za primaoca), **SenderClient**, **ReceiverClient** (ispis `p, wait [ms]`, CSV).
- **Service2** ceo: TA, TR, TI, TK, `dropUnknown`/`dropSlow`, graceful shutdown.
- Testovi: HashMap, NetUtil, Servis 2 (nepoznat primalac, spor primalac ne blokira ostale, prekid veze).
- Dokumentacija: Strukture podataka, Zaključak, Potencijalna unapređenja. Alati: PerfView, WinDbg, UMDH za Servis 2.

### Zajedničko [L+A]
- Otvorena pitanja iz §9 se odlučuju zajedno, pa se upisuju ovde i u dokumentaciju.
- Stress testove izvršavamo zajedno na dva računara; međusobni pregled koda pre merge-a.
- Obojica moramo da razumemo ceo sistem (odbrana: poznavanje struktura podataka i mreža, samostalna prezentacija).

### Granični interfejsi (predlog — vlasnik sme da ga promeni, ali javlja drugom i ažurira ovde)
Cilj: da Servis 1 i Servis 2 mogu paralelno da se razvijaju čim se objave **deklaracije** (`.h`), pre implementacije.
- `Protocol.h` (Lazar): `void HeaderPack(char out[HDR_SIZE], int clientId, int priority, int size, uint64_t waitUs);`
  `void HeaderUnpack(const char in[HDR_SIZE], int* clientId, int* priority, int* size, uint64_t* waitUs);`
  `bool HeaderFieldsValid(int priority, int size);` — **urađeno**, kao i `Timing.h` (`QpcNow`, `QpcToUs`, `UsSince`).
- `NetUtil.h` (Aleksa): `bool NetInit(); void NetCleanup(); bool SendAll(SOCKET s, const char* buf, int len);`
  `bool RecvAll(SOCKET s, char* buf, int len);` (false = greška ili zatvorena veza) `SOCKET NetListen(unsigned short port);`
  `SOCKET NetConnect(const char* host, unsigned short port, HANDLE hStop = NULL, DWORD timeoutMs = INFINITE);` (`hStop` prekida
  povezivanje — koristiti u reconnect petlji Servisa 1) `void NetClose(SOCKET s);` (shutdown + closesocket)
- `HashMap.h` (Aleksa): ključ `int`, vrednost `void*`; `Init/Destroy/Insert (false za duplikat)/Lookup/Remove/Count`. Dizajn
  traži da Servis 2 radi lookup + enqueue dok drži CS mape, pa mora da postoji i zaključavanje spolja (npr.
  `HashMapLock/Unlock`) ili lookup sa callback-om.
- Poruke od Servisa 2 ka klijentu imaju isti format kao na žici (§4); handshake za `Connect` — otvoreno pitanje §9.1.

### Pravila za deljene fajlove i git
- Svako menja samo svoje foldere/fajlove. Deljeni: `Common/Constants.h` (samo dodavati), `Common/Common.vcxproj(.filters)` i
  `Tests/Tests.vcxproj(.filters)` (oboje dodajemo fajlove — pre izmene `git pull --rebase`, i commit odmah), `README.md`
  (štikliraš samo svoje `[L]`/`[A]` stavke), `CLAUDE.md` (menja se samo uz dogovor i obaveštenje).
- `MQS.slnx` se ne menja (projekti su već svi u njemu).
- Kratke grane, **nazvane po tome šta uvode** (ne po osobi): `feature/<šta-uvodi>` (npr. `feature/protokol-timing`),
  `fix/<šta-popravlja>` za ispravke. Merge u `main` kad build (0 upozorenja) i testovi prolaze; pre merge-a
  `git pull --rebase origin main`. Bez force push-a na `main` bez dogovora.
