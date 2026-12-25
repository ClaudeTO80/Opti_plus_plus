# Opti++ — TODO

Aggiornato al 2026-12-25. Voci chiuse con ✅ e criterio verificato. Flusso di default: branch dedicato, PR, merge su `master` se la verifica passa.

## Stato dei merge

- PR #2 → `master` (`1b3695f`): build ripristinata, esecuzione parallela opzionale (TK4CPP::Thread).
- PR #3 → `master` (`a7796a7`): classe base `Algorithm`, `Explorer`, `Nsga2`, `RobustDesignAlgorithm`, sottomoduli in `3rdParty/`, fix del Latin Hypercube e del Full Factorial.
- `feat/model-algorithm-adapter` → `master`: `Model::run(Algorithm&)`, adattatore `Model` → `Problem`, OptiLib rimosso dai riferimenti.
- `feat/technique-parameters` → `master`: gerarchia dei parametri delle tecniche (`TechniqueParameters` e derivate), validazione prima dell'esecuzione in `Algorithm::run()`.
- `feat/phase3-process-pool` → `master`: esecuzione distribuita senza rete (`Wire`, `runWorkerIfRequested`, `ProcessPoolExecutor`, `BatchExecutor` / `Algorithm::setExecutor`), voci 24–26.

## Fase 0 — Libreria Opti_plus_plus

1. ✅ Build ripristinata (PR #2). Verificato: GCC 13.3, Debug.
2. ✅ Metodi dichiarati e mai definiti implementati (PR #2).
3. ✅ Test portabili (PR #2).
4. ✅ Latin Hypercube con più variabili che campioni (PR #3). Verificato: 5 variabili, 3 campioni, nessun crash; test di regressione in `test_algorithms`.
5. ✅ Stato azzerato a ogni `generate()` per Latin Hypercube e Full Factorial (PR #3). Verificato: chiamata ripetuta con output corretto.
6. ✅ Full Factorial con 1 livello su parametro continuo: lower bound invece di NaN (PR #3). Verificato: valore 0.0 per `[0,1]`.
7. ✅ Robust design (`RobustDesignGenerator`, vecchia API). `Model::run()` aggiunge `mean_`/`stdvar_` una sola volta (test `robust_objectives`, verificato anche con mutante che fallisce); `objs.size()/3` sostituito dal numero di obiettivi base; API `variance` rinominata `stdDeviation`, perché il valore è usato come deviazione standard (test `test_FullFactorial_RD`). Per `PERCENTAGE_` la deviazione standard è `valore * x / 100`.
8. ✅ `Model::run()` lancia errore se `setObjf` non è impostata (PR #2).
9. ✅ Test di regressione per gli indici del Full Factorial (`full_factorial_indices`): tabella confrontata con un oracolo nell'ordine standard (primo fattore più veloce). Verificato: 18 righe, 2 × 3 × 3 livelli.
10. ✅ CI GitHub Actions: workflow `.github/workflows/ci.yml` (GCC 13 seriale e thread pool, Clang 18 seriale, GCC 14 con oracolo). Verificato su GitHub sul commit `2a649ba` della PR #8: 4 job verdi (`gcc-14 oracle`, `clang-18 serial Debug`, `gcc-13 thread pool Release`, `gcc-13 serial Debug`). Già verificato in locale: GCC 13 thread pool, Clang 18 seriale.
11. ✅ Codice morto rimosso (`FileDoeGenerator.h/.cpp`, `LatinHypercubeOptions`) e refusi corretti (`Optipp_MissingOptionException`, `isSatisfied`, `setSampleFeasible`). Verificato: build e 7/7 test.
12. ✅ Test dedicato per i flag `OPTIPP_DUMP_FEAS` / `OPTIPP_DUMP_PARETO` (`dump_flags`): righe contate contro un oracolo nel test.
13. ✅ `include/version.h` escluso da git (`.gitignore`) e rimosso dall'indice. CMake continua a generarlo a ogni configurazione.

## Fase 1 — Valutazione dei repository di riferimento

14. ✅ OptiLib valutato: non compila (manca Poco). Non si porta il codice; resta da decidere se tenerlo come riferimento (voce 40).
15. ✅ TK4CPP `Thread` costruito e installato (PR #2), poi integrato come sottomodulo (PR #3).
16. ✅ TK4CPP `Process`: costruito (GCC 13.3, Debug, `-Werror`, static). `process_tests` e `process_tests_forkpath`: 54 test, 0 check falliti, 4 saltati (cgroup v2 assente). Controllo indipendente di `run_sync` (12 di 12): stdout/stderr separati, exit code 3 non è errore, 4 MB per stream senza deadlock, timeout, eseguibile mancante, nessuna shell. Corretto un bug del test con helper relativo (PR `chore/phase1-evaluation` in TK4CPP).
17. ✅ TK4CPP `JSON`: scelto `JSONCPP` (default). Round-trip di 1.999.562 double finiti: JSONCPP e NLOHMANN bit-exact; PICOJSON perde il segno di `-0.0`. Suite JSON: JSONCPP 36 passati; PICOJSON e NLOHMANN 35 passati e 1 saltato.
18. ✅ TK4CPP `Scheduler`: non serve alla Fase 3. È un pianificatore cron/intervallo con persistenza SQLite; le esecuzioni dei job non hanno timeout (README dello Scheduler). Il pool di processi della Fase 3 usa `Process`.

## Fase 2 — Esecuzione locale parallela

19. ✅ `OPTIPP_WITH_THREADPOOL` e `Model::setThreads()` (PR #2). Verificato: output identico per 1, 2, 4, 8 thread; 0.166 s → 0.09 s su 2 core.
20. ✅ Eccezioni e NaN della funzione obiettivo: il campione è marcato fallito (PR #2 per `Model`, PR #3 per `Algorithm`). Verificato con test in `test_algorithms`.
21. ✅ Test di regressione `Model` (seriale e parallelo) con un'eccezione reale (`testFailedEvaluationSerialVsParallel`, `testModelFailedEvaluationSerialVsParallel`). Verificato: `Explorer` e `Model` con funzione obiettivo che lancia danno gli stessi risultati seriale e con 4 thread; invertendo l'ordine dei risultati paralleli falliscono 24 check.
22. ✅ TSan sul percorso parallelo (libreria ricompilata con `-fsanitize=thread`, thread pool attivo). Verificato: `test_algorithms` exit 0 con 0 warning ThreadSanitizer; controllo del rivelatore con un data race volutamente introdotto: 1 warning. Limite: eseguito solo `test_algorithms`.
23. ✅ Migrazione a C++23 dell'intera libreria: `CMakeLists.txt` imposta `-std=gnu++23` sempre; rimossi `std::is_literal_type` (deprecato) sostituito da `is_arithmetic` nei tipi accettati da `AnalysisOptions`/`Stringify`; aggiunto `override` a `LatinHypercube::setOptions`. Verificato: build senza warning con GCC 13.3 Debug e Clang 18 Debug, GCC 13.3 Release con thread pool (1 warning GCC interno a `shared_ptr`), 9/9 test in tutte e tre. Non verificato: GCC 14 e oracolo NSGA-II-cpp (non installato qui).

## Fase 3 — Esecuzione distribuita senza rete

24. ✅ Formato JSON di scambio: job (bounds, senses, numero di vincoli, campioni) e risultati (failed, objectives, constraints). Verificato: round trip bit-exact in `test_distributed_wire`, anche con inf, NaN e -0.0; i valori non finiti sono stringhe "nan"/"inf"/"-inf".
25. ✅ Worker: `runWorkerIfRequested()` con `--optipp-worker <job> <results>`; un punto che lancia diventa `failed`, non errore del worker. Verificato: test in-process del worker e test del pool con worker reale (il binario di test stesso).
26. ✅ `ProcessPoolExecutor` con `TK4CPP::Process` (`-DOPTIPP_WITH_PROCESSPOOL=ON`): job in bisezione se falliscono, retry per punto, timeout con kill. Criterio: risultati identici al seriale bit per bit (300 punti; NSGA-II 4 generazioni tramite `Algorithm::setExecutor`). Verificato: GCC 13.3 Debug, Linux. Non verificato: Windows, macOS, sanitizer.

## Fase 4 — Esecuzione distribuita in rete

27. ⬜ Trasporto: nuovo modulo TK4CPP (HTTP / socket) oppure `LauncherRestService` (da verificare dove sia).
28. ⬜ Coordinatore e worker su due macchine; autenticazione con `TK4CPP::JWT` (opzionale).
29. ⬜ Test di guasto: worker che cade a metà job, il job viene rilanciato.

## Fase 5 — API e documentazione

30. ✅ Chiamata unica `optimize(problem, algorithm, executor)` (`include/Optimize.h`, `src/Optimize.cpp`), con esempi in `examples/` (`nsga2_zdt1.cpp`, `explorer_latin_hypercube.cpp`), compilati e eseguiti da `ctest`. Verificato: `test_optimize` (risultato identico a `run()` bit per bit, executor installato e riusato, parametri non validi senza alcuna valutazione). Non verificato: l'esecuzione con `ProcessPoolExecutor` e con il thread pool, perché i sottomoduli TK4CPP non sono presenti nel clone.
31. ✅ Doxygen su tutti i simboli pubblici, senza warning. `doc/Doxyfile`: `EXTRACT_ALL = NO`, `../src` rimosso dall'input (la documentazione pubblica viene dagli header), tag obsoleti rimossi, `DOT_PATH` vuoto (ricerca nel `PATH`, prima puntava a un percorso Windows). Verificato: 0 warning con Doxygen 1.9.8, dopo aver documentato i membri pubblici e protetti degli header e corretto i `\ref` non risolvibili in `doc/dox/introduction.dox`.
32. ✅ `README.md` aggiornato: API `optimize()`, elenco degli algoritmi, opzioni di build (incluso `OPTIPP_BUILD_EXAMPLES`), comandi di build, test e documentazione. Verificato: i comandi del README eseguiti su una copia pulita del repo, con 17/17 test verdi.

## Fase 6 — Algoritmi (PR #3)

33. ✅ Decisione: port nativo di NSGA-II, NSGA-II-cpp come oracolo.
34. ✅ Classe base `Algorithm` con `run()` che restituisce `Result`. Derivate: `Explorer`, `Optimizer` (con `Nsga2`), `RobustDesignAlgorithm`.
35. ✅ Valutazione dei batch in `Algorithm::evaluateBatch()`: seriale o thread pool, stesso codice.
36. ✅ NSGA-II nativo a valori reali: non-dominated sort, crowding distance, SBX, mutazione polinomiale, dominanza con vincoli. Verificato: fronte LOTZ 21/21 (seed 4 e 5, popolazione 100, 1000 generazioni).
37. ✅ Test di riferimento: NSGA-II-cpp come oracolo su LOTZ, fronte 21/21 (`ctest -R oracle_nsga2_cpp`, richiede GCC ≥ 14).
38. ✅ `3rdParty/`: sottomoduli `NSGA-II-cpp` (oracolo, non compilato nella libreria) e `TK4CPP` (`add_subdirectory`, solo modulo Thread).
39. ⬜ Ottimizzare il NSGA-II (parziale). Fatto: `etaMutation` di default 20 → 5 (voce precedente, misure LOTZ-20 e ZDT1/ZDT2 invariate). Aggiornamento 2026-12-25, benchmark fuori dal repository (`bench_nsga2.cpp`, `sweep.cpp`). Confronto LOTZ-20, 30 seed, Opti++ con N·(G+1) valutazioni per run (G = 199): N=40: Opti++ copertura completa 10/30, media 18.10/21, 0.022 s per run; NSGA-II-cpp (binario) 26/30, media 20.80/21, 0.18 s per run. N=100: Opti++ 27/30, media 20.57/21, 0.082 s; NSGA-II-cpp 30/30, media 21.00/21, 1.2 s per run. Correzione: l'oracolo chiama la funzione obiettivo circa 2.6 milioni di volte per run con N=40, perché la dominanza a coppie e la crowding distance la rivalutano. Con una cache per stringa le valutazioni distinte scendono a 2.2 mila (N=40), quindi il confronto di tempo con l'oracolo non misura il solo algoritmo. Il confronto non usa operatori equivalenti: Opti++ lavora su reali con soglia 0.5, l'oracolo su bit. Sweep (N=40 LOTZ-20, 30 seed; ZDT1 n=10, N=100, G=200, 10 seed; errore medio sul fronte): eta 2/5/10/20 con probabilità di mutazione 1/n: LOTZ copertura completa 9, 10, 6, 1 su 30; ZDT1 0.000210, 0.000143, 0.000277, 0.000525. Con probabilità 0.1 (2/n su LOTZ-20): LOTZ 22, 12, 4, 2 su 30; ZDT1 identico a 1/n, perché per n=10 coincide con 0.1. Il default resta eta=5 e probabilità 1/n: eta=2 con probabilità 0.1 alza LOTZ da 10 a 22 su 30 ma peggiora ZDT1 del 47%. È una scelta da prendere con il problema di destinazione. Aperto: il confronto a operatori equivalenti richiede un NSGA-II binario in Opti++, non implementato.
40. ✅ OptiLib rimosso dai riferimenti (`doc/status/README.md`). Non era in `3rdParty/`, quindi non c'era nulla da togliere lì; non compila e nessun file lo usa. Verificato con `grep -ri optilib`: restano solo il target CMake della libreria (che non è il repo esterno) e le note storiche in `doc/status/`.
41. ✅ Robust design: una perturbazione fallita (marcata `failed` o con obiettivo non finito) non entra più nella media. Un punto con almeno una perturbazione fallita non è robusto: `violation = +inf`, quindi non è nel fronte di Pareto. Media e deviazione standard usano le perturbazioni riuscite; con meno di due riuscite la media è il valore peggiore e la deviazione è +inf. Verificato: `testRobustDesignFailedPerturbations` e `testRobustDesignAllPerturbationsFail` in `test_algorithms`. Mutazione: con il codice precedente i due test falliscono in 12 controlli (NaN nella deviazione).
42. ✅ Esplorazione con campionamento casuale: `ExplorerParameters::Method::RandomSampling`, `size` punti uniformi nel box, riproducibili dal seed. `validateFor` rifiuta bound non finiti prima di qualsiasi valutazione. Verificato: `testExplorerRandomSampling` (stesso seme stesso disegno, seme diverso disegno diverso, zero valutazioni con bound infinito). La base comune per algoritmi futuri è già `Algorithm` (voce 34); non è stata aggiunta una seconda base per i piani di campionamento.
43. ✅ Adattatore `AnalysisParametersBlock` → `Problem`: `Model::run(Algorithm&)`. Verificato: `testModelAdapter` in `test_algorithms` confronta il risultato con un `Problem` scritto a mano (x, f, violazione, pareto identici), seriale e con 4 thread; ASan/UBSan puliti. Limiti: parametri a valori fissi, array e obiettivi `TARGET_` rifiutati.
44. ✅ Gerarchia dei bound (`include/Bounds.h`): `Bound` astratta con `isSatisfied()` e `violation()`, derivate `FreeBound`, `UpperBounded`, `LowerBounded`, `DoubleBounded`, `ValuesList`. Applicata a `Problem` (bound delle variabili come `DoubleBounded`, vincoli `g(x) <= 0` come `UpperBounded(0)`), `AnalysisConstraint` (bound costruito dal tipo) e `AnalysisParameter` (bound ricostruito alla creazione e alla copia). Verificato: 8/8 test con GCC 13 Debug e Clang 18 Debug; `test_bounds` con ASan/UBSan puliti. Cambi: un vincolo NaN ha violazione `+inf` (prima 0); lista vuota e limiti NaN rifiutati con `std::invalid_argument`.
45. ✅ Setter di `AnalysisParameter` (`setBounds`, `setValues`, `appendValues`) coperti da test in `test_bounds` tramite la classe di test `AnalysisParameterTestAccess`, amica di `AnalysisParameter`. Verificato: ogni setter aggiorna il bound (inclusi il rifiuto di lista vuota, passo o numero di elementi nullo, lb ≥ ub, e il passaggio da lista a intervallo). Mutazione: rimuovere `refreshBound()` da `setBounds` fa fallire 3 controlli. Nota: `lb()`/`ub()` non sono aggiornati da `setValues`/`appendValues` su parametri a lista; questo influisce solo sui generatori legacy e non è stato cambiato.
46. ✅ Pool persistente in `Algorithm::evaluateBatch` (voce della Fase 2, ramo `feat/persistent-thread-pool`): il `ThreadPool` viene creato alla prima chiamata parallela e riusato, invece di essere creato e fermato a ogni batch (`Nsga2` lo chiama a ogni generazione). I task sono attesi prima del ritorno anche sul percorso di errore. Verificato: `test_algorithms` verde in seriale, thread pool e TSan. Il guadagno di prestazioni non è misurato.
47. ✅ Gerarchia dei parametri delle tecniche (`feat/technique-parameters`): base `TechniqueParameters` con `validate()` (senza problema) e `validateFor(problem)` (con problema); derivate `ExplorerParameters` (metodo, dimensione), `OptimizerParameters` (`OptimizerOptions` resta come alias), `RobustDesignParameters` (sigma, campioni). `Algorithm::run()` non è più virtuale: valida i parametri e poi chiama `execute()`, quindi nessuna classe derivata può saltare la validazione. Verificato: `test_technique_parameters` 9/9 con GCC 13.3 Debug, ASan + UBSan, Clang 18 Debug e thread pool (GCC 13.3 Release, C++23). Mutazione (validazione disattivata): il test termina con SIGFPE (exit 136) invece di fallire in modo pulito. Cambi: probabilità NaN, `etaCrossover`/`etaMutation` NaN o negativi e `sigma` non finito ora rifiutati; `OptimizerParameters` non è più un aggregato.
115. ⬜ Funzioni di test chiuse (`test/TestFunctions.h`, aggiunta 2026-12-25): sfera, Rosenbrock, ellissoide, Rastrigin, Ackley, Griewank, Schwefel 2.26; Himmelblau, Six-Hump Camel, Branin, Shubert; disco vincolato, Mishra's Bird, G06; Schaffer N.1, Kursawe, ZDT1–3. Test `benchmark_functions`: 18 controlli, 16 passano, 2 falliscono con le soglie fissate prima della corsa (soglie non modificate). G06: migliore −6914.97 contro −6961.81 con 200 generazioni; con 1000 generazioni −6922 … −6934, quindi non è un problema di budget ma di gestione dei vincoli del NSGA-II reale. ZDT3: errore massimo sul fronte 0.0124 con seme 1 (soglia 0.01); con seme 2 un punto non dominato resta lontano (0.43 con 200 generazioni, 0.03 con 1000). Aperto: decidere se aumentare la popolazione o cambiare la soglia. Non applicate: funzioni discrete (OneMax, LeadingOnes, Knapsack, PBO), perché gli ottimizzatori sono a reali (la colonia di formiche usa un'altra interfaccia); vincolo di uguaglianza (la libreria accetta solo g ≤ 0); MMF1 e Omni-test, la cui formula nel testo è incompleta.

## Fase 7 — Persistenza (TK4CPP)

48. ✅ Persistenza JSON con `TK4CPP::JSON` (backend JSONCPP, voce 17): `saveJson` / `loadJson` (`include/Persistence.h`, `src/persistence/JsonStore.cpp`) per campioni, valutazioni e fronte di Pareto, con controllo che il file descriva lo stesso problema. Verificato: round trip bit-exact su campioni con -0.0, 5e-324, DBL_MAX, 2^53, infiniti e NaN (`testPersistence`); degradando la precisione di `formatReal` il test fallisce. Non verificato: backend PICOJSON e NLOHMANN (il backend PICOJSON memorizza ogni numero come double).
49. ✅ Persistenza XML con `TK4CPP::XML`, backend LIBXML2 (scelto perché è quello richiesto dal formato XML di `TK4CPP::DB`; TINYXML2 non è usato). `saveXml` / `loadXml` in `src/persistence/XmlStore.cpp`. Verificato: stesso criterio di round trip della voce 48, anche con la degradazione di precisione che il test rileva. Non verificato: TINYXML2.
50. ✅ Persistenza su database con `TK4CPP::DB` (backend SOCI, SQLite3 di sistema), scelta SQLite come da decisione. `SqliteStore` (`src/persistence/SqliteStore.cpp`): tabelle per sessioni, parametri (coppie chiave/valore), variabili, obiettivi, campioni, valori delle variabili, obiettivi, vincoli e fronte di Pareto; valori in colonne REAL, quindi interrogabili con SQL. `evaluate(id, problem, maxPoints, batchSize)` valuta i campioni pendenti a lotti, ciascuno in una transazione, e può fermarsi a metà: la sessione riprende alla riapertura del database. Verificato: una corsa interrotta a un terzo, chiusa e riaperta, dà un `Dataset` bit per bit uguale a una corsa unica; `sessions()` riporta avanzamento e fattibili corretti; una query SQL diretta conta i campioni falliti. Il -0.0 è scritto come BLOB di 8 byte: SQLite 3.45 (libreria di sistema) può salvare un REAL -0.0 come intero 0 e perdere il segno, rilevato dal test di round trip. Non verificato: altri motori (non richiesti) e Windows/macOS.

## Fase 8 — Algoritmi VAIS, AMGA, ACO (feat/vais-amga-aco)

Fonti: archivio VAIS-0.5.0 (AMGA, ACO, operatori VAIS) e Freschi, Repetto, "Multiobjective Optimization by a Modified Artificial Immune System Algorithm" (VAIS, sezione 3.2). Il codice dell'archivio usa tipi propri (`vais::Problem`, `Individual`, `Archive`); qui è riallineato a `Problem`, `Algorithm`, `Pareto`, `Bounds`, `TechniqueParameters` e `BatchExecutor`.

95. ✅ `Pareto::amgaCrowdingDistance` (metrica di affollamento di AMGA, `sum(l_i * r_i)`). Verificato: `testAmga` (linea equispaziata: 0.125; punti duplicati a zero).
96. ✅ AMGA (`Amga`, `AmgaParameters`, `src/Amga.cpp`): Latin hypercube, archivio con potatura per vicinanza, torneo senza rimpiazzo, SBX e mutazione polinomiale con indice casuale. Verificato contro VAIS 0.5.0 con lo stesso seme: fronte identico bit per bit, senza e con vincolo (script di confronto fuori dal repository); test di regressione con valori di riferimento VAIS in `testAmga`. Deviazioni: unità fisiche invece di coordinate normalizzate; un punto che lancia eccezione o ha obiettivo NaN è un punto fallito (regola del repository), non un errore; un obiettivo non finito rende il punto non fattibile.
97. ✅ ACO (`AntColony`, `ConstructiveProblem`): Ant System e Ant Colony System. Verificato contro VAIS 0.5.0 con lo stesso seme, in entrambe le varianti: stessa storia del costo migliore e stesso numero di valutazioni. Deviazioni: costo che lancia eccezione o non positivo → soluzione fallita (non più eccezione); `rho` rinominato `persistence` (la VAIS lo applicava come persistenza).
98. ✅ Operatori VAIS (`VaisOperators`): SiSA, fitness normalizzata, ampiezza di mutazione `beta * exp(-f*)`, spostamento gaussiano, selezione clonale. Verificato in `testVais`.
99. ✅ Ciclo VAIS (`Vais`, `VaisParameters`), implementato dal paper (passi 1–9 della sezione 3.2). Il ciclo non esiste nell'archivio, dove `vais::Optimizer::optimize()` lancia `logic_error`. Verificato: budget rispettato, fronte non dominato, vincoli, determinismo. Non verificato: riproduzione degli esperimenti del paper (Tanaka, Viennet, Zitzler).
   - Scelte dove il paper è ambiguo: la soppressione tiene la cella con fitness più bassa (la stessa convenzione della selezione clonale); la riparazione per bisezione si ferma alla migliore ampiezza fattibile trovata; se la memoria supera la popolazione, si tengono le celle a fitness più bassa; i cloni fuori dai limiti di variabile non vengono valutati.
   - Il paper è incoerente su Eq. (8) (formula della somma di forze) e sul testo (fitness = numero di dominanti per i punti dominati): si segue il testo, come fa l'archivio.
   - Prestazioni (ZDT-like, n=3, budget di valutazioni, seme 1, misurate fuori dal repository): GD 0.59 con 3k valutazioni, 0.004 con 30k, 0.001 con 100k. AMGA: GD 0.001 con 3k. VAIS richiede budget molto più grandi.
100. ✅ Verifica: 13/13 test in GCC 13 Debug, Clang 18 Debug (nuovi test), ASan+UBSan (nuovi test), GCC 13 Release con thread pool (incluso il confronto seriale-parallelo di AMGA).
101. ⬜ Non verificato: Model::run(Algorithm&) con `Amga` e `Vais`, esecuzione parallela di VAIS (usa lo stesso `evaluateBatch` di AMGA, verificato), Windows/MSVC, esperimenti del paper.

## Fase 8b — opt-aiNet (feat/vais-amga-aco)

- ✅ 102. `OptAiNet` (`include/OptAiNet.h`, `src/OptAiNet.cpp`): opt-aiNet di de Castro e Timmis (CEC 2002), single-objective, multimodale. Test `test/test_optainet.cpp`, target `optainet`.
- Deviazioni documentate in `OptAiNet.h`: mutazione e affinità nel box normalizzato `[0,1]^n`; vincoli con regole di fattibilità invece di penalità; `Result::pareto` elenca tutti i cellule di memoria (soluzioni multimodali).
- Nota sul paper: il testo dice che il rapporto di mutazione tra migliore e peggiore è circa 1/2, ma l'Eq. (1) con f* in [0,1] dà exp(-1) ≈ 0.37. Si segue l'equazione.
- ⚠️ Risultato da chiarire: sulla funzione Multi (Eq. 2) l'algoritmo trova 8–16 ottimi con 5 seed, contro i 61 riportati dal paper. Il valore migliore è ≈ 4.2537 in tutti i seed. Cause non ancora isolate: scala della mutazione (normalizzata vs. grandezze fisiche del paper) e criterio di stabilizzazione.
- ⬜ Algoritmi successivi della famiglia aiNet (dopt-aiNet, m-AINet di Campelo et al. 2006): non implementati. Per m-AINet l'estrazione del PDF non ha restituito le equazioni né i parametri.
- Verifiche: Debug GCC 13, ctest 14/14; ASan+UBSan su `testOptAiNet` senza report.

## Fase 9 — Strategie DOE (feat/doe-strategies)

Architettura: specifica (`DesignSpec`), strategia senza stato (`DesignStrategy`), mappa coded → fisico (`toPhysical`), selezione (`recommend`, `byName`). `Explorer` accetta una strategia opzionale, con budget `maxRuns` e punti centrali. Le strategie del repo legacy (`FullFactorial`, `LatinHypercube`, `Generator`) restano invariate.

103. ✅ Specifica, interfaccia e mappa coded → fisico (`include/DesignStrategy.h`, `src/DesignStrategy.cpp`). Il punto stella della CCF sta a ±1 (face-centred), quindi nessun run esce dai bound. `toPhysical` rifiuta valori fuori da [−1, 1] e restituisce gli estremi esatti. Verificato: `test_design_strategies`.
104. ✅ Fattoriale 2^k e frazionato 2^{k-p} con generatori (`FractionalFactorial`). La risoluzione è calcolata dalle parole definienti. Verificato: ortogonalità delle colonne (2^{4-1}, 2^{5-1}, 2^{7-4}_III), risoluzioni III, IV, V su casi noti.
105. ✅ CCF face-centred e Box–Behnken (`CentralCompositeFaced`, `BoxBehnken`). Conteggi dei run verificati (CCF k=3 con un centrale: 15; Box–Behnken k=3 con tre centrali: 15). Il rifiuto delle specifiche incompatibili (k, budget, angoli non ammessi) nomina la regola violata.
106. ✅ `recommend(spec)`: per screening e effetti lineari, il frazionato con il budget più alto e risoluzione massima. Generatori per ricerca esaustiva sulle parole base (fino a 2·10⁶ combinazioni, greedy oltre). Verificato: k=6 con budget 16 → 2^{6-2} di risoluzione IV; k=7 con budget 16 → 2^{7-3} di risoluzione IV (calcolato, non copiato da tabelle). Un primo greedy dava III su k=6: corretto dalla ricerca esaustiva.
107. ✅ `Explorer` con strategia opzionale e budget `maxRuns`. Un progetto oltre budget è rifiutato prima di qualsiasi valutazione. Verificato: budget 14 su un progetto da 15 run → errore e 0 valutazioni; budget 15 → 15 valutazioni.
108. ⬜ Piano Plackett–Burman (con tabelle o costruzione verificata) e DSD.
109. ⬜ Strategie discrete e categoriche in `DesignSpec` (oggi solo fattori continui).
110. ⬜ Modulo di analisi: OLS via QR, effetti, R², lack-of-fit con punti centrali. Prerequisito per dare valore alle strategie di superficie di risposta.
111. ⬜ D- e I-ottimali (scambio di coordinate, modello e insieme candidato da `DesignSpec`).
112. ⬜ Maximin sopra LHS; Sobol solo se `TK4CPP` lo fornisce (non verificato).
113. ⬜ Taguchi (array esterno per il rumore, legato a `RobustDesignAlgorithm`), blocking e split-plot: richiedono fattori di blocco e di difficile cambio in `DesignSpec`.
114. ⬜ Verifica con Clang 18 e build Release: non eseguita per questa fase.

## Note aperte

- Il repo `Opti_plus_plus` si chiama anche `opti_plus_plus` nei link: il remoto risponde con un redirect. Usare `ClaudeTO80/Opti_plus_plus`.
- Il TODO di TK4CPP segnala Clang e Windows non verificati.
- Oracle: richiede GCC ≥ 14 o Clang ≥ 18 con libc++ (`<print>`).
