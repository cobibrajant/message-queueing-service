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

Oznake: **[L]** Lazar, **[A]** Aleksa, **[L+A]** zajedno (podela posla je u `CLAUDE.md`, §13). Štikliraj samo svoje stavke.

### 1. Zajednička biblioteka (`Common`)
- [x] **[L+A]** `Constants.h`: `NUM_PRIO=4`, `MAX_MSG_SIZE=4096`, `HDR_SIZE=20`
- [ ] **[L]** Podrazumevani kvantumi (4000/2000/1000/500) i kapaciteti redova u `Constants.h`
- [x] **[L]** `Message` struktura
- [x] **[L]** `Queue` — kružni bafer + `CRITICAL_SECTION` + `semFree`
  - [x] `enqueue` / `dequeue` / `isEmpty` / `count`, wrap-around (+ `QueueReserveSlot`, `QueueDequeueIfFits` za DRR)
  - [x] Unit testovi: prazan red, pun red, wrap-around, redosled (FIFO), više niti (11 testova, Debug i Release prolaze)
- [x] **[A]** `HashMap` — ulančavanje + `CRITICAL_SECTION`
  - [x] `insert` / `lookup` / `remove`, kolizije (+ `HashMapLock/Unlock` za atomaran lookup + upotrebu vrednosti)
  - [x] Unit testovi: duplikat ključa, nepostojeći ključ, uklanjanje, kolizije, obilazak (`HashMapForEach`), više niti (12 testova, Debug i Release prolaze)
- [x] **[A]** FIFO red za Servis 2 (CS + semafor) ili reuse `Queue`
  - [x] `FifoQueue` = `Queue` + `semItems`: `FifoPush`/`FifoPop` sa čekanjem, timeout-om i `hStop` (9 testova)
- [x] **[L]** Protokol: serijalizacija zaglavlja polje po polje u `char[20]`, big-endian, `put64/get64`
  - [x] Unit test: round-trip zaglavlja (uklj. granične vrednosti `waitUs`), big-endian raspored, `HeaderFieldsValid` (4 testa)
- [x] **[A]** Mreža: `WSAStartup/Cleanup` wrapper, `sendAll`, `recvAll`, listen/connect helperi, bezbedno zatvaranje (`shutdown` + `closesocket`)
  - [x] Testovi preko loopback-a: razmena u oba smera, fragmentisana poruka, 4 MB prenos, prekid veze usred poruke, `NetClose` odblokira `recv`, odbijena konekcija, zauzet port, `NetAccept`, `NetPeerClosed`, prekid i timeout za `NetConnect` (14 testova)
  - [x] `MessageIo`: `MessageSend` / `MessageRecv` — slanje i prijem cele poruke sa proverom zaglavlja (4 testa); zajedničko za Servis 2, klijente i Servis 1
- [x] **[L]** Tajming: QPC + `usSince` bez prekoračenja (`d/f*10^6 + (d%f)*10^6/f`) (3 testa)
- [ ] **[L+A]** Svi javni API-ji dokumentovani (kratak komentar u `.h`)

### 2. Servis 1 (pošiljalac, Računar 1) — **[L]**
- [x] Prihvatna nit TS1 (`listen/accept`), registracija klijenata u `HashMap<clientId, ClientInfo>`
- [x] Nit prijema po klijentu: `recvAll` zaglavlja → validacija (`size ∈ [1,4096]`, `priority ∈ [0,3]`) → `malloc` → `recvAll` podataka → `tEnqueue = QPC()` → `enqueue`
- [x] Nevalidno zaglavlje → poruka se ne prima, veza sa klijentom se zatvara
- [x] Backpressure: čekanje na `{semFree, hStopEvent}` kad je red pun
- [x] `hMsgEvent` (auto-reset) — `SetEvent` posle svakog enqueue
- [x] Handshake: 4 B `clientId` → 1 B status (zauzet `clientId` se odbija)
- [x] DRR nit (TD) po ispravljenom krugu: `deficit` reset kad je red prazan, `ReleaseSemaphore(semFree)` posle dequeue, `send` van CS
- [x] `waitUs = usSince(tEnqueue)` neposredno pre `send`
- [x] `throttle(size)` + argument `RATE` (0 = bez ograničenja)
- [x] Konekcija ka Servisu 2 sa reconnect petljom (`Wait(hStopEvent, 1000)` između pokušaja)
- [x] `inFlight` poruka — slanje cele poruke iznova posle reconnect-a (at-least-once); zatvorena veza se proverava i pre slanja (`NetPeerClosed`)
- [x] Argumenti komandne linije: portovi, adresa Servisa 2, `RATE`, kvantumi, kapacitet reda
  - [x] `--port` (klijenti), `--capacity`, `--s2-host`, `--s2-port`, `--quanta a,b,c,d`, `--rate`
- [x] Graceful shutdown (vidi §6; UMDH i perf counter provera su zasebne stavke)
  - [x] Ulazni deo: Ctrl+C / Ctrl+Break, niti prijema i prihvatna nit se gase i kad čekaju, redovi se oslobađaju
  - [x] DRR nit se gasi i dok se povezuje i dok je `send` blokiran

### 3. Servis 2 (primalac, Računar 2) — **[A]**
- [ ] TA: prihvat primalaca (`Connect` od A', B'), `HashMap<clientId, Receiver>`
- [x] TR: `accept` od Servisa 1, `recvAll` + framing, enqueue u FIFO; na grešku/0 usred poruke odbaciti parcijalnu poruku, `closesocket`, nazad na `accept` (`Intake`)
- [x] TI: dequeue iz FIFO-a, `lookup`, `enqueue` u `outQ` bez čekanja (`Dispatcher`, `Receiver`; 8 unit testova)
- [x] TK (nit po primaocu): `outQ` → `send` klijentu; na grešku ukloni klijenta iz mape, `free` preostalih, `closesocket` (`Delivery`)
  - [x] `Receiver` sa `outQ`; `ReceiverDestroy` zatvara socket i oslobađa poruke zaostale u `outQ`
- [x] Nepoznat `clientId` → drop + upozorenje (najviše jedno u sekundi) + `dropUnknown++`
- [x] Pun `outQ` → drop samo za tog klijenta (`dropSlow++`)
- [ ] Brojači `dropUnknown` / `dropSlow` vidljivi u ispisu/logu
- [ ] Graceful shutdown (vidi §6)
  - [x] Gašenje niti TR, TI i TK i dok čekaju u `accept`/`recv`/`send` ili na pun red (9 testova preko loopback-a, bez curenja handle-ova i memorije)

### 4. Klijenti — **[A]**
- [ ] `Connect(int clientId)` u `ClientLib`
- [ ] `SendMessage(...)` — greška za `size ≤ 0`, `size > 4096` i nevalidan prioritet
- [ ] Prijem poruka na strani primaoca (funkcija u biblioteci)
- [ ] `SenderClient`: argumenti `clientId`, prioritet, veličina, broj poruka, pauza
- [ ] `ReceiverClient`: ispis `p, wait [ms]` (`waitUs / 1000.0`), opciono upis `(p, waitUs, size)` u CSV

### 5. Testiranje
- [ ] **[L+A]** Funkcionalni test — mali broj poruka (ispravnost, redosled, ispis `p` i `wait`)
- [ ] **[L+A]** Funkcionalni test — veliki broj poruka (~10.000), provera da nijedna poruka nije izgubljena
- [x] **[L]** Test: poruka veća od kvantuma (4096 B u Redu 3 → 9 krugova)
- [x] **[L]** Test: nevalidno zaglavlje (`size`, `priority`) zatvara vezu
- [x] **[A]** Test: nepoznat primalac (drop), spor primalac (ne blokira ostale)
- [ ] **[L+A]** Test: prekid veze Servis 1 ↔ Servis 2, reconnect, bez gubitka poruka
  - [x] **[L]** Strana Servisa 1 preko loopback-a: reconnect i čekanje dok Servis 2 nije dostupan (bez prekida usred prenosa pod opterećenjem)
- [ ] **[L+A]** Test: zaustavljanje servisa tokom opterećenja
- [ ] **[L+A]** **Stress test 1** — prosečno kašnjenje po prioritetu kad su svi redovi puni (4 klijenta × 500 B, kapacitet 100, `RATE = 50 000 B/s`, 60 s, prvih 10 s se odbacuje)
- [ ] **[L+A]** **Stress test 2** — uticaj veličine kvantuma (K1 4000/2000/1000/500, K2 4×1000, K3 8000/500/500/500, K4 = K1 sa porukama 100–4096 B)
- [ ] **[L]** Upoređeno izmereno kašnjenje sa očekivanim (K1: 1,9 / 3,8 / 7,5 / 15 s; K2: 4 s; K3: 1,2 / 19 / 19 / 19 s)
- [ ] **[L+A]** Tokom testova praćeno: CPU, memorija, mrežno opterećenje, broj niti, context switch/s
- [ ] **[L]** Rezultati sačuvani i obrađeni (tabele, dijagrami) u `docs/results/`

### 6. Graceful shutdown i resursi
- [ ] **[L+A]** `hStopEvent` — sve niti same izlaze iz petlji (`WaitForMultipleObjects`)
- [ ] **[L+A]** `shutdown()` + `closesocket()` svih soketa (odblokira `recv`/`accept`)
- [ ] **[L+A]** `free()` poruka zaostalih u redovima i `outQ`
- [ ] **[L+A]** `CloseHandle()` za niti, semafore i evente; `WSACleanup()`
- [ ] **[L+A]** **UMDH** izveštaj (Lazar: Servis 1, Aleksa: Servis 2) — dokaz da nema curenja memorije (priložiti u arhivi)
- [ ] **[L+A]** **Performance counters** — handle count, thread count, private bytes stabilni (nema curenja handle-ova)

### 7. Alati i analiza
- [ ] **[L]** **VS Profiler** — snimak i zaključci (CPU hot-spotovi)
- [ ] **[A]** **PerfView**
- [ ] **[A]** **WinDbg**
- [ ] **[L+A]** Testiranje na **dva računara** (ne samo `localhost`)

### 8. Dokumentacija (pdf / docx / ppt)
- [ ] **[L]** **Uvod** — opis problema, ciljevi zadatka
- [ ] **[L]** **Dizajn** — dijagram komponenti, opis rešenja, razlozi zbog kojih je dizajn takav (DRR, backpressure, event umesto semafora, per-klijent `outQ`, reconnect…)
- [ ] **[A]** **Strukture podataka** — razlozi izbora, semantika polja
- [ ] **[L]** **Rezultati testiranja** — opis i obrazloženje testova, tabele/dijagrami
- [ ] **[A]** **Zaključak** — zaključci iz rezultata, zašto su rezultati bolji/lošiji od očekivanih
- [ ] **[A]** **Potencijalna unapređenja** — predlozi i razlozi

---

## Napomena: clean code

Važi za sav kod u repou i proverava se automatski (GitHub Actions, `scripts/check-clean-code.ps1` i `scripts/ci-build.ps1`; isto se pokreće lokalno iz PowerShell-a):

- odvojeni `.h` i `.cpp` fajlovi;
- svaka funkcija i tip u `.h` ima komentar;
- zajednički delovi su u bibliotekama (`Common`, `ClientLib`), ne dupliraju se po servisima;
- nigde se ne koristi STL (strukture podataka su sopstvene);
- bez magičnih brojeva — konstante u `Constants.h` ili argumenti komandne linije (CI samo upozorava);
- build x64 Debug i Release bez upozorenja, unit testovi prolaze.
