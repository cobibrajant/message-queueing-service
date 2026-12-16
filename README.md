# Message Queueing Service — Deficit Round Robin

IKP (Industrijski komunikacioni protokoli) 2026/27 · projekat **#11** · C/C++ · Windows · WinSock2 · bez STL-a

Servis za razmenu poruka između klijentskih procesa na dva računara. Svaka poruka ima prioritet 0 (najviši) – 3
(najniži); Servis 1 drži poseban red po prioritetu i šalje ka Servisu 2 algoritmom **Deficit Round Robin** (kvantumi
u bajtovima, npr. 4000 / 2000 / 1000 / 500), pa i poruke najnižeg prioriteta stižu, samo sporije. Klijent na drugoj
strani prima poruke po redosledu dolaska i ispisuje prioritet i vreme čekanja svake poruke.

```
Računar 1                                               Računar 2
Proces A ┐                                                         ┌ Proces A'
Proces B ┴─ Servis 1 [4 reda + DRR] ══ TCP ══▶ Servis 2 [FIFO → per-klijent redovi] ┴ Proces B'
         Connect / SendMessage                                       Connect, ispis: p, wait [ms]
```

Interfejs: `Connect(int clientId)` · `SendMessage(int clientId, int priority, void *message, int messageSize)`

## Tim

- Lazar Mitrović, PR 54/2022
- Aleksa Kulić, PR 155/2022

## Build

Visual Studio 2026, otvoriti `MQS.slnx` (konfiguracija **x64**, Debug ili Release). Iz komandne linije:

```powershell
& "C:\Program Files\Microsoft Visual Studio\18\Community\MSBuild\Current\Bin\amd64\MSBuild.exe" MQS.slnx -p:Configuration=Release -p:Platform=x64 -m
```

Izlaz: `x64\<Konfiguracija>\` (ignorisano u gitu). Projekti: dve statičke biblioteke (`Common`, `ClientLib`) i šest
Console aplikacija; svi linkuju `ws2_32.lib`, bez STL-a i bez precompiled header-a.

## Struktura repozitorijuma

`MQS.slnx` u korenu sadrži sve projekte:

| Folder | Sadržaj |
|--------|---------|
| `Common/` | statička biblioteka: konstante, `Queue`, `HashMap`, protokol (zaglavlje, `put64/get64`), `sendAll/recvAll`, QPC tajming |
| `ClientLib/` | `Connect`, `SendMessage` (+ prijem za primaoce) |
| `Service1/` | prihvat klijenata, niti prijema, DRR raspoređivač, throttle, reconnect |
| `Service2/` | prihvat primalaca, prijem sa Servisa 1, isporuka po `clientId` |
| `SenderClient/`, `ReceiverClient/` | demo klijenti za Računar 1 i Računar 2 |
| `Tests/`, `StressTests/` | unit/funkcionalni testovi i stress testovi |
| `docs/` | dokumentacija, rezultati testova, UMDH izveštaj |

---

## To-do

### 1. Zajednička biblioteka (`Common`)
- [x] `Constants.h`: `NUM_PRIO=4`, `MAX_MSG_SIZE=4096`, `HDR_SIZE=20`
- [ ] Podrazumevani kvantumi (4000/2000/1000/500) i kapaciteti redova u `Constants.h`
- [ ] `Message` struktura
- [ ] `Queue` — kružni bafer + `CRITICAL_SECTION` + `semFree`
  - [ ] `enqueue` / `dequeue` / `isEmpty` / `count`, wrap-around
  - [ ] Unit testovi: prazan red, pun red, wrap-around, redosled (FIFO), više niti
- [ ] `HashMap` — ulančavanje + `CRITICAL_SECTION`
  - [ ] `insert` / `lookup` / `remove`, kolizije
  - [ ] Unit testovi: duplikat ključa, nepostojeći ključ, uklanjanje, kolizije, više niti
- [ ] FIFO red za Servis 2 (CS + semafor) ili reuse `Queue`
- [ ] Protokol: serijalizacija zaglavlja polje po polje u `char[20]`, big-endian, `put64/get64`
  - [ ] Unit test: round-trip zaglavlja (uklj. granične vrednosti `waitUs`)
- [ ] Mreža: `WSAStartup/Cleanup` wrapper, `sendAll`, `recvAll`, listen/connect helperi, bezbedno zatvaranje (`shutdown` + `closesocket`)
- [ ] Tajming: QPC + `usSince` bez prekoračenja (`d/f*10^6 + (d%f)*10^6/f`)
- [ ] Svi javni API-ji dokumentovani (Doxygen komentari u `.h`)

### 2. Servis 1 (pošiljalac, Računar 1)
- [ ] Prihvatna nit TS1 (`listen/accept`), registracija klijenata u `HashMap<clientId, ClientInfo>`
- [ ] Nit prijema po klijentu: `recvAll` zaglavlja → validacija (`size ∈ [1,4096]`, `priority ∈ [0,3]`) → `malloc` → `recvAll` podataka → `tEnqueue = QPC()` → `enqueue`
- [ ] Nevalidno zaglavlje → poruka se ne prima, veza sa klijentom se zatvara
- [ ] Backpressure: čekanje na `{semFree, hStopEvent}` kad je red pun
- [ ] `hMsgEvent` (auto-reset) — `SetEvent` posle svakog enqueue
- [ ] DRR nit (TD) po ispravljenom krugu: `deficit` reset kad je red prazan, `ReleaseSemaphore(semFree)` posle dequeue, `send` van CS
- [ ] `waitUs = usSince(tEnqueue)` neposredno pre `send`
- [ ] `throttle(size)` + argument `RATE` (0 = bez ograničenja)
- [ ] Konekcija ka Servisu 2 sa reconnect petljom (`Wait(hStopEvent, 1000)` između pokušaja)
- [ ] `inFlight` poruka — slanje cele poruke iznova posle reconnect-a (at-least-once)
- [ ] Argumenti komandne linije: portovi, adresa Servisa 2, `RATE`, kvantumi, kapacitet reda
- [ ] Graceful shutdown (vidi §6)

### 3. Servis 2 (primalac, Računar 2)
- [ ] TA: prihvat primalaca (`Connect` od A', B'), `HashMap<clientId, Receiver>`
- [ ] TR: `accept` od Servisa 1, `recvAll` + framing, enqueue u FIFO; na grešku/0 usred poruke odbaciti parcijalnu poruku, `closesocket`, nazad na `accept`
- [ ] TI: dequeue iz FIFO-a, `lookup`, `enqueue` u `outQ` bez čekanja
- [ ] TK (nit po primaocu): `outQ` → `send` klijentu; na grešku ukloni klijenta iz mape, `free` preostalih, `closesocket`
- [ ] Nepoznat `clientId` → drop + upozorenje + `dropUnknown++`
- [ ] Pun `outQ` → drop samo za tog klijenta (`dropSlow++`)
- [ ] Brojači `dropUnknown` / `dropSlow` vidljivi u ispisu/logu
- [ ] Graceful shutdown (vidi §6)

### 4. Klijenti
- [ ] `Connect(int clientId)` u `ClientLib`
- [ ] `SendMessage(...)` — greška za `size ≤ 0`, `size > 4096` i nevalidan prioritet
- [ ] Prijem poruka na strani primaoca (funkcija u biblioteci)
- [ ] `SenderClient`: argumenti `clientId`, prioritet, veličina, broj poruka, pauza
- [ ] `ReceiverClient`: ispis `p, wait [ms]` (`waitUs / 1000.0`), opciono upis `(p, waitUs, size)` u CSV

### 5. Testiranje
- [ ] Funkcionalni test — mali broj poruka (ispravnost, redosled, ispis `p` i `wait`)
- [ ] Funkcionalni test — veliki broj poruka (~10.000), provera da nijedna poruka nije izgubljena
- [ ] Test: poruka veća od kvantuma (4096 B u Redu 3 → 9 krugova)
- [ ] Test: nevalidno zaglavlje (`size`, `priority`) zatvara vezu
- [ ] Test: nepoznat primalac (drop), spor primalac (ne blokira ostale)
- [ ] Test: prekid veze Servis 1 ↔ Servis 2, reconnect, bez gubitka poruka
- [ ] Test: zaustavljanje servisa tokom opterećenja
- [ ] **Stress test 1** — prosečno kašnjenje po prioritetu kad su svi redovi puni (4 klijenta × 500 B, kapacitet 100, `RATE = 50 000 B/s`, 60 s, prvih 10 s se odbacuje)
- [ ] **Stress test 2** — uticaj veličine kvantuma (K1 4000/2000/1000/500, K2 4×1000, K3 8000/500/500/500, K4 = K1 sa porukama 100–4096 B)
- [ ] Upoređeno izmereno kašnjenje sa očekivanim (K1: 1,9 / 3,8 / 7,5 / 15 s; K2: 4 s; K3: 1,2 / 19 / 19 / 19 s)
- [ ] Tokom testova praćeno: CPU, memorija, mrežno opterećenje, broj niti, context switch/s
- [ ] Rezultati sačuvani i obrađeni (tabele, dijagrami) u `docs/results/`

### 6. Graceful shutdown i resursi
- [ ] `hStopEvent` — sve niti same izlaze iz petlji (`WaitForMultipleObjects`)
- [ ] `shutdown()` + `closesocket()` svih soketa (odblokira `recv`/`accept`)
- [ ] `free()` poruka zaostalih u redovima i `outQ`
- [ ] `CloseHandle()` za niti, semafore i evente; `WSACleanup()`
- [ ] **UMDH** izveštaj — dokaz da nema curenja memorije (priložiti u arhivi)
- [ ] **Performance counters** — handle count, thread count, private bytes stabilni (nema curenja handle-ova)

### 7. Alati i analiza
- [ ] **VS Profiler** — snimak i zaključci (CPU hot-spotovi)
- [ ] **PerfView**
- [ ] **WinDbg**
- [ ] Testiranje na **dva računara** (ne samo `localhost`)

### 8. Dokumentacija (pdf / docx / ppt)
- [ ] **Uvod** — opis problema, ciljevi zadatka
- [ ] **Dizajn** — dijagram komponenti, opis rešenja, razlozi zbog kojih je dizajn takav (DRR, backpressure, event umesto semafora, per-klijent `outQ`, reconnect…)
- [ ] **Strukture podataka** — razlozi izbora, semantika polja
- [ ] **Rezultati testiranja** — opis i obrazloženje testova, tabele/dijagrami
- [ ] **Zaključak** — zaključci iz rezultata, zašto su rezultati bolji/lošiji od očekivanih
- [ ] **Potencijalna unapređenja** — predlozi i razlozi

### 9. Clean code
- [ ] Odvojeni `.h` i `.cpp` fajlovi
- [ ] Sve metode dokumentovane
- [ ] Zajednički delovi izdvojeni u biblioteke (`Common`, `ClientLib`)
- [ ] **Nigde se ne koristi STL** (provera: `grep` za `std::`, `<vector>`, `<queue>`, `<map>`, `<string>`, `<thread>`, `<mutex>`, `<atomic>`)
- [ ] Nema magičnih brojeva (sve u `Constants.h` / argumentima)
- [ ] Build bez upozorenja (x64, Debug i Release)
