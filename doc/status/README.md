# Opti++ — README di progetto

## Status update, 2026-12-30 (English): response surface analysis

Branch `feat/rsm-stationary-point` (Phase 13 of the TODO):

- `stationaryPoint()` (`DesignAnalysis.h`): stationary point of a second-order fit, its nature (minimum, maximum,
  saddle, or undefined when the quadratic matrix is singular), the predicted response and the canonical form. Uses the
  Jacobi eigen-decomposition of the Numina small dense module.
- `steepestPath()` (`DesignAnalysis.h`): path of steepest ascent or descent from a first-order fit, in coded units, with
  the region flag of each point. The path is not truncated at the bounds.
- `CentralComposite` (`DesignStrategy.h`): central composite design with a chosen axial distance, coded with the axial
  points at the bounds and the cube at +-1/alpha. `rotatableAlpha()` and `orthogonalAlpha()` (Khuri and Cornell) give
  the usual values of alpha.
- `ThreeLevelFractionalFactorial` (`DesignStrategy.h`): three-level fractional factorial 3^(k-p), with generators
  taken modulo 3, for example `{"C=A+B", "D=A-B"}` (the Taguchi L9). The resolution is not computed.
- Regression test against the case study of Bradley (2007), chapter 5 (`test_bradley_lecithin`). The fit reproduces the
  thesis output. The printed table needs two corrections to do so (run 16 and the axial value), which are inferred and
  not checked against the original data. The thesis stationary point does not satisfy its own stationarity equations;
  the correct point is a saddle outside the design region.

Tests: `test_stationary_point`, `test_steepest_path`, `test_bradley_lecithin`, `test_three_level_ccd`. The full suite
(28 tests) passes with GCC 13 Debug, with no warnings. Doxygen 1.9.8 on the public configuration: 0 warnings.
Not verified: noisy data, Clang, Windows.

Previous sections are in Italian.

Aggiornato al 2026-12-29: commenti Doxygen dei sorgenti in `src/` e negli header (vedi la sezione finale e la voce 140 del TODO). Precedente: 2026-12-25, dopo l'aggiunta di `feat/doe-strategies` (strategie DOE selezionabili, vedi sotto); in precedenza `feat/phase3-process-pool` (esecuzione distribuita senza rete: formato di scambio, worker, pool di processi; in precedenza `feat/technique-parameters`). Descrive cosa esiste, cosa è stato verificato e cosa no.

## Obiettivo intermedio

Una libreria C++ di semplice uso per eseguire algoritmi di ottimizzazione:
- **in locale**, con parallelismo su thread (fatto, vedi sotto);
- **in modo distribuito**, su più processi (fatto, vedi sotto) e poi macchine (da fare).

Repository di riferimento:
- `ClaudeTO80/Opti_plus_plus` (questo repo);
- `ClaudeTO80/TK4CPP` (framework modulare C++23, sottomodulo in `3rdParty/TK4CPP`);
- `SaturnTsen/NSGA-II-cpp` (NSGA-II in C++23, sottomodulo in `3rdParty/NSGA-II-cpp`, usato solo come oracolo di test).

## Stato del codice

### Opti_plus_plus (libreria)

Componenti esistenti:
- **DOE** (API originale): `FullFactorial`, `LatinHypercube`, `RobustDesignGenerator` (`Generator` / `DoeGenerator`).
- **Strategie DOE** (`feat/doe-strategies`): `DesignSpec` descrive l'esperimento; `DesignStrategy` è l'interfaccia di `FractionalFactorial` (2^{k-p}, risoluzione dalle parole definienti), `CentralCompositeFaced` e `BoxBehnken`. `recommend(spec)` elenca le strategie compatibili con obiettivo, budget e vincoli; `byName()` le sceglie per nome. `toPhysical()` mappa il disegno codificato in [−1, 1] sui bound del problema. `Explorer` accetta una strategia, un budget `maxRuns` e punti centrali. Non ancora: Plackett–Burman, DSD, strategie discrete, analisi dei risultati, D/I-ottimali, Taguchi (vedi TODO, Fase 9).
- **Modello**: `Model` con `AnalysisParametersBlock`. Valutazione seriale o su thread pool. `Model::run(Algorithm&)` esegue un algoritmo della nuova gerarchia sul problema descritto dal blocco (adattatore `toProblem()`).
- **Algoritmi** (PR #3): classe base `Algorithm` con `run()` che restituisce `Result` (`x`, `f`, `violation`, `pareto`, `fStd`). `run()` valida i parametri contro il problema e poi chiama `execute()`, implementato dalle derivate. Derivate:
  - `Explorer`: esplorazione con `FullFactorial` o `LatinHypercube` su un `Problem`; parametri in `ExplorerParameters`;
  - `Optimizer` con `Nsga2`: NSGA-II nativo a valori reali (non-dominated sort, crowding distance, SBX, mutazione polinomiale, dominanza con vincoli); parametri in `OptimizerParameters`;
  - `RobustDesignAlgorithm`: avvolge un algoritmo di base e perturba i suoi punti di Pareto. Il nome è diverso da `RobustDesignGenerator` apposta. Parametri in `RobustDesignParameters`.
- **Parametri delle tecniche** (`feat/technique-parameters`): base `TechniqueParameters` con `validate()` e `validateFor(problem)`; ogni algoritmo espone i propri parametri come `options` e come `parameters()` (riferimento alla base). Errori con `std::invalid_argument` che nominano il parametro.
- **Problema**: `Problem` (limiti, versi di ottimizzazione `Sense`, numero di vincoli, funzione obiettivo). `Evaluation` con flag `failed`: un'eccezione o un NaN nella funzione obiettivo rende il campione fallito, con violazione `+inf`.
- **Pareto** (`AnalysisGenerator::Pareto`): `dominates`, `constrainedDominates`, `nonDominatedSort`, `crowdingDistance`.
- **Stochastic Design Improvement** (`feat/sdi`, PR #34): `Sdi` (`SdiParameters`: `target`, `initialSamples`, `batchSize`, `iterations`, `initialStep`, `stagnationThreshold`, `stagnantBatchesToStop`). Screening Latin hypercube, passo regolato con la regola 1/5 (disattivabile con `adaptStep`, come nel paper), arresto per stagnazione. `verify()` per la verifica attorno a un punto, `failedEvaluations()` per i fallimenti, `targetQuantiles()` per stimare il target dallo screening. Mappe di sensibilità `spearmanMap` e `prccMap`, da usare sul campione di screening. Screening con `SdiParameters::screening`: Latin hypercube (default), `Ulhs` o `ImanConover` con `screeningCorrelation`, da `CorrelatedSampling.h` (`ulhs()`, `imanConover()`; TODO 134). Non ancora: verifica Monte Carlo, variable freezing (TODO 135–136).
- **Esecuzione distribuita senza rete** (`feat/phase3-process-pool`, voci 24–26 del TODO):
  - `BatchExecutor` (interfaccia) e `Algorithm::setExecutor()`: quando è impostato, `evaluateBatch()` delega a lui e ignora `setThreads`. Un punto fallito viene normalizzato con la stessa regola del percorso in-process (`failedEvaluation`, `evaluateOrFail`, in `Problem.h`).
  - `Wire` (`DistributedExecution.h`): formato di scambio JSON con schema fisso. Job: `format` `optipp-job`, `bounds`, `senses`, numero di vincoli, `samples`. Risultati: `format` `optipp-results`, `count`, `results` con `failed`, `objectives`, `constraints`. I double sono scritti con 17 cifre significative (round-trip esatto); `inf`, `-inf`, `nan` sono stringhe. Il job contiene la descrizione del problema e il decoder rifiuta un worker con un problema diverso (dimensioni, bounds, sensi).
  - `runWorkerIfRequested(argc, argv, problem)`: il programma worker la chiama all'inizio di `main`. Invocazione: `<worker> --optipp-worker <job.json> <results.json>`. Ritorna -1 se non è una chiamata da worker.
  - `ProcessPoolExecutor` (`ProcessPoolExecutor.h`, solo con `OPTIPP_WITH_PROCESSPOOL`): scrive i job in una cartella temporanea e lancia i worker con `TK4CPP::Process`, al massimo `workers` alla volta. Un job che esce con codice diverso da 0, va in timeout o produce un risultato illeggibile viene spezzato a metà finché non si isola il punto. Un punto che fallisce `maxRetries` volte diventa una valutazione fallita. `stats()` conta job avviati, job falliti, punti persi (solo crash e timeout: un punto che lancia eccezione è riportato dal worker come fallito).

- **Persistenza** (fase 7 del TODO, opzionale con `OPTIPP_WITH_PERSISTENCE=ON`, libreria separata `OptiPersistence`): `Dataset` (problema, campioni, valutazioni, fronte di Pareto) salvato come JSON (`TK4CPP::JSON`), XML (`TK4CPP::XML`, libxml2) o in un database SQLite3 (`TK4CPP::DB`). `SqliteStore` tiene più sessioni con parametri in chiave/valore; `evaluate()` riprende i campioni pendenti dopo un’interruzione e calcola il fronte di Pareto a fine corsa. Il formato `Wire` della fase 3 resta invariato.

Modifiche pubblicate su `master`:
- **PR #2** (merge `1b3695f`): build ripristinata; metodi dichiarati e mai definiti implementati; flag `OPTIPP_DUMP_FEAS` / `OPTIPP_DUMP_PARETO` corretti (erano invertiti); test portabili; esecuzione parallela opzionale con `OPTIPP_WITH_THREADPOOL` (default OFF, richiede C++23) e `Model::setThreads(n)`; `Model::run()` lancia errore se `setObjf` non è stata chiamata.
- **PR #3** (merge `a7796a7`): fix del Latin Hypercube (più variabili che campioni, stato azzerato a ogni `generate()`, sottoinsiemi per variabile, seme `setSeed`); fix del Full Factorial (stato azzerato, un solo livello senza NaN); nuova gerarchia `Problem` / `Algorithm` / `Explorer` / `Optimizer` / `Nsga2` / `RobustDesignAlgorithm`; sottomoduli in `3rdParty/`; `CMakeLists.txt` aggiornato con `add_subdirectory(3rdParty/TK4CPP)` (solo modulo Thread) e opzione `OPTIPP_ORACLE_TESTS` (default OFF).
- **`feat/model-algorithm-adapter`**: `Model::run(Algorithm&)` con l'adattatore `Model` → `Problem`, test `testModelAdapter`; OptiLib rimosso dai riferimenti; stato e TODO aggiornati in `doc/status/`.

Verifiche eseguite (sandbox, Ubuntu 24.04):

| Verifica | Compilatore | Risultato |
|---|---|---|
| Build seriale, test originali (PR #2) | GCC 13.3, Debug | 3 test, exit 0. `testFullFact` 175 campioni = 7·5·5 |
| Latin Hypercube (PR #2) | GCC 13.3 | 1000 campioni: ogni variabile occupa 1000 strati distinti su 1000 |
| Thread pool (PR #2) | GCC 13.3 | output identico al seriale per 1, 2, 4, 8 thread su 400 campioni; 0.166 s (1 thread) vs 0.09 s (2 thread) su 2 core |
| `TK4CPP::Thread` (PR #2) | GCC 13.3 | ctest 1 di 1 (ThreadPool.Tests, 4.2 s) |
| `test_algorithms` (PR #3) | GCC 13.3, serial | tutti i controlli passati; ctest 4/4 |
| `test_algorithms` (PR #3) | GCC 13.3, thread pool | ctest 4/4 |
| Oracolo NSGA-II-cpp (PR #3) | GCC 14.2, `OPTIPP_ORACLE_TESTS=ON` | ctest 5/5; l'oracolo copre 21 punti su 21 del fronte LOTZ |
| Test con AddressSanitizer e UBSan (PR #3) | GCC 14 | nessun report dei sanitizer |
| `test_algorithms` con `testModelAdapter` (adattatore Model → Algorithm) | GCC 13.3, serial | tutti i controlli passati; ctest 4/4 |
| `test_algorithms` con `testModelAdapter` | GCC 13.3, thread pool (`OPTIPP_WITH_THREADPOOL=ON`) | tutti i controlli passati, anche con 4 thread |
| `test_algorithms` con `testModelAdapter` | GCC 13.3, ASan + UBSan, Debug | exit 0; nessun report dei sanitizer |
| Mutazione del mapping dei vincoli (`max` → `min` in `constraintViolation`) | GCC 13.3, serial | `testModelAdapter` fallisce: 1 check su `violation`; ripristinato, passa di nuovo |
| Regressione voce 21: `Explorer` e `Model` con obiettivo che lancia, seriale vs 4 thread | GCC 13.3, Debug | risultati identici; il secondo run parallelo riusa il pool; mutazione dell'ordine dei risultati: 24 check falliti, ripristinato e verde |
| `test_algorithms` con TSan (voce 22) | GCC 13.3, `-fsanitize=thread`, thread pool | exit 0, 0 warning ThreadSanitizer; rivelatore verificato con un data race volutamente introdotto (1 warning) |
| NSGA-II nativo, fronte LOTZ (PR #3) | Debug | seed 4 e 5, 1000 generazioni, popolazione 100: 21 di 21. Con 300 generazioni e popolazione 40: 12–18 di 21. Tempo ≈ 12.9 s per 5 seed in Debug |
| `test_technique_parameters` (feat/technique-parameters), 9/9 suite | GCC 13.3, Debug, C++17 | tutte le suite passano (prima della modifica: 8/8) |
| Stessa suite | GCC 13.3, Debug, ASan + UBSan | 9/9, nessun report dei sanitizer |
| Stessa suite | Clang 18.1.3, Debug | 9/9 |
| Stessa suite | GCC 13.3, Release, C++23, `OPTIPP_WITH_THREADPOOL=ON` | 9/9 (sottomodulo TK4CPP `227ae9f`) |
| Mutazione: `validateFor()` disattivata in `Algorithm::run()` | GCC 13.3, Debug | `testTechniqueParameters` termina con SIGFPE (exit 136) invece di fallire con check puliti; ripristinato, 9/9 |
| `test_distributed_wire` (feat/phase3-process-pool): round-trip di job e risultati, inf/NaN/-0.0 | GCC 13.3, Debug | tutti i controlli passati; ctest 10/10 con l'opzione del pool spenta |
| `test_process_pool`: 300 punti, pool (3 worker, chunk 17) contro seriale | GCC 13.3, Debug, `OPTIPP_WITH_PROCESSPOOL=ON` | identici bit per bit; 0 job falliti |
| `test_process_pool`: NSGA-II 4 generazioni, popolazione 16, pool contro seriale | GCC 13.3, Debug | fronte e popolazione identici bit per bit |
| `test_process_pool`: guasti (abort, eccezione, hang oltre timeout 1 s) su 300 punti | GCC 13.3, Debug | ogni punto difettoso è fallito; nessun punto sano alterato; punti persi = crash + hang |
| `test_process_pool`: worker inesistente | GCC 13.3, Debug | `ProcessPoolExecutor` lancia `std::runtime_error` |
| Mutazione: precisione del formato di scambio ridotta a 9 cifre | GCC 13.3, Debug | `test_process_pool` fallisce (3 check); ripristinato, verde |
| Ripetizione di `test_process_pool` (3 volte, con timeout reali) | GCC 13.3, Debug | verde in tutte e 3 |
| Build senza pool (`OPTIPP_WITH_PROCESSPOOL=OFF`) | GCC 13.3, Debug | 10/10 |
| Build con thread pool (`OPTIPP_WITH_THREADPOOL=ON`) | GCC 13.3, Release | 10/10; un warning GCC interno a `shared_ptr` (già noto) |
| Persistenza JSON, XML e SQLite3 (`testPersistence`, fase 7) | GCC 13.3, Debug, `OPTIPP_WITH_PERSISTENCE=ON` | 17/17 test in ctest; round trip bit-exact su valori speciali; corsa interrotta e ripresa uguale a una corsa unica; degradazione di precisione rilevata |
| Build di default, senza persistenza | GCC 13.3, Debug | 18/18 test in ctest |

Note sulle verifiche:
- Il NSGA-II nativo richiede circa 1000 generazioni con popolazione 100 per coprire tutto il fronte LOTZ. Non è ancora ottimizzato né confrontato con NSGA-II-cpp a parità di valutazioni.
- L'oracolo richiede GCC ≥ 14 o Clang ≥ 18 con libc++, perché NSGA-II-cpp usa `<print>`. Con GCC 13 l'oracolo non si compila e va escluso da CMake (`OPTIPP_ORACLE_TESTS=OFF`, default).
- Non verificato: Clang con thread pool (la CI esegue Clang 18 solo in seriale), Windows/MSVC, build shared, `find_package` da install di terzi, robust design con valutazioni fallite (un NaN può propagarsi alla media).
- Pool di processi: non compila con Clang 18 + libstdc++ 13, perché `TK4CPP::Process` richiede `std::expected` e quella libreria standard non lo fornisce. Clang può quindi solo compilare la configurazione seriale (quella della CI). Verificato solo su Linux con GCC 13.3. Il backend Windows di `TK4CPP::Process` (Job Object) non è testato. Nessun sanitizer eseguito sul pool.
- Il test del pool usa timeout reali (circa 9 s di durata): su macchine molto cariche il timeout di 1 s potrebbe scattare su job sani.

Bug confermati con AddressSanitizer sul codice originale (scratch, fuori dal repo) e ora risolti:
- Latin Hypercube con più parametri che campioni: SEGV in `generateIndicesMatrix`.
- Latin Hypercube e Full Factorial con `generate()` chiamato due volte: SEGV / heap overflow alla seconda chiamata.
- Full Factorial con 1 livello su parametro continuo: valore `-nan`.

Bug letti dal codice, non ancora riprodotti né risolti:
- `RobustDesignGenerator` (API originale): il valore dei parametri è ora esposto come deviazione standard (`stdDeviation`, prima `variance`); `Model::run()` in modalità robusta aggiunge gli obiettivi `mean_` / `stdvar_` una sola volta; `objs.size()/3` sostituito dal numero di obiettivi base. La nuova `RobustDesignAlgorithm` non usa questa classe, ma la vecchia è ancora usata da `Model`.
- Codice morto: `FileDoeGenerator.cpp` commentato, `LatinHypercubeOptions` non usata.

### OptiLib (rimosso dai riferimenti)
- Non era un sottomodulo in `3rdParty/` e non era usato da nessun file del repo: è stato tolto dall'elenco dei riferimenti (voce 40 del TODO).
- Motivo della scelta: il prototipo non compila (manca Poco) e il solo concetto utile, la separazione Design / Bounds, è già coperto da `Problem`.
- Il nome `OptiLib` resta come target CMake e nome del file della libreria Opti++: non ha a che fare con il repo esterno.

### TK4CPP (dipendenze candidate)
- Framework C++23, CMake ≥ 3.23, MIT, `find_package(TK4CPP)`.
- **Thread** (`TK4CPP::Thread`, namespace `TK4CPP::TP`): verificato. Usato da Opti++ per la valutazione parallela (`OPTIPP_WITH_THREADPOOL`), sottomodulo in `3rdParty/TK4CPP` con `add_subdirectory` limitato al modulo Thread.
- **Process** (`TK4CPP::Process`, `run_sync`, `start_detached`, limiti di risorse): usato dal `ProcessPoolExecutor` (Fase 3). Verificato su Linux il 2026-12-23 (GCC 13.3, Debug, `-Werror`): `process_tests` 54 test, 0 check falliti, 4 saltati (cgroup v2 assente).
- **Scheduler** (SQLite, job cron/interval): valutato, non necessario per il pool di processi della Fase 3 (nessun timeout sull'esecuzione dei job). Costruito nella build di valutazione: ctest 87 di 87 passati (Thread, JSON, Process, Scheduler).
- **JSON** (backend `JSONCPP` / `PICOJSON` / `NLOHMANN`): scelto `JSONCPP`, default. Round-trip di double bit-exact su JSONCPP e NLOHMANN; PICOJSON perde il segno di `-0.0`.
- **Assente**: nessun modulo di rete (HTTP / socket / RPC). La distribuzione su più macchine richiede un trasporto da decidere.
- Il `CLAUDE.md` di TK4CPP fissa le regole: compilare ed eseguire prima di dichiarare corretto; dichiarare le parti non verificate; numeri a supporto.

## Architettura attuale

```
Problem                          limiti, sensi, vincoli, funzione obiettivo
TechniqueParameters              validate() / validateFor(problem)
  ExplorerParameters             method, size
  OptimizerParameters            populationSize, generations, operatori (OptimizerOptions = alias)
  RobustDesignParameters         sigma[], samples

Algorithm::run()                 valida parameters() su Problem, poi execute() -> Result
  Algorithm::evaluateBatch()     executor impostato -> BatchExecutor::evaluate(); altrimenti serial, oppure TK4CPP::TP::ThreadPool persistente se threads > 1
    ProcessPoolExecutor          job JSON su disco -> worker (TK4CPP::Process, --optipp-worker) -> risultati JSON
    worker (programma utente)    runWorkerIfRequested(argc, argv, problem) in main()
  Explorer(FullFactorial|LHS)    campionamento DOE su Problem
  Optimizer -> Nsga2             NSGA-II nativo (valori reali)
  RobustDesignAlgorithm          wrapper: perturba i punti di Pareto di un algoritmo base

Model::run(Algorithm&) -> Result  adattatore toProblem():
  parametri scalari continui  -> limiti delle variabili
  obiettivi MIN_/MAX_         -> Minimize / Maximize (TARGET_ rifiutato)
  vincoli LB_/UB_/DB_/AV_     -> g(x) <= 0 quando soddisfatto (NaN = violato)
  valutazione                 -> copia del blocco con un campione, poi objf_
  il blocco non viene modificato; parallelismo impostato sull'algoritmo

Model::run() (API originale)
  generator_->generate()         -> matrice campioni (serial)
  block_->addSamples(mat)
  evalObjectives(dim)            -> serial, oppure thread pool se threads > 1
  per campione: vincoli (serial), feasibility
  robust design: percorso seriale (clona il blocco per campione)
```

Lacune dell'adattatore: parametri a valori fissi, parametri array e obiettivi `TARGET_` sono rifiutati con `std::invalid_argument`. `Model::run()` originale (generatore) e `RobustDesignGenerator` restano separati dalla nuova gerarchia.

## Piano di integrazione (aggiornato)

1. ✅ Locale parallelo con `TK4CPP::Thread` (PR #2).
2. ✅ Algoritmi con base class comune: `Explorer`, `Nsga2`, `RobustDesignAlgorithm` (PR #3).
3. ✅ Adattatore `Model` → `Problem`: `Model::run(Algorithm&)` (verificato in `test_algorithms`). Ancora aperto: decidere se migrare anche `RobustDesignGenerator`.
4. ✅ Distribuito senza rete: worker come processi con `TK4CPP::Process`, scambio via file JSON (`Wire`), `ProcessPoolExecutor` con bisezione dei job falliti (PR di `feat/phase3-process-pool`, verificato su Linux/GCC 13.3).
5. Distribuito in rete: trasporto da scegliere. Opzioni: nuovo modulo TK4CPP (HTTP / socket), oppure riuso di `LauncherRestService` (da verificare dove è).
6. API unica: `optimize(problem, algorithm, executor)` con executor `Serial`, `ThreadPool`, `ProcessPool`. Oggi l'executor esiste già come `Algorithm::setExecutor()`; manca la funzione unica.

## Convenzioni

- Codice e commenti in inglese, Doxygen. Conversazione in italiano.
- Opti++ è compilata come C++23 in ogni configurazione (voce 23); `OPTIPP_WITH_THREADPOOL=ON` aggiunge solo il thread pool di TK4CPP.
- Ogni affermazione di stato va accompagnata da un comando eseguito e dai numeri.
- Flusso di default per le modifiche al repo: branch dedicato, commit, push, pull request, merge su `master` se la verifica è passata. Il branch di default del repo è `master`, non `main`.
- Il clone di lavoro `/home/claude/opti_plus_plus` ha origin `https://github.com/ClaudeTO80/opti_plus_plus`, che reindirizza al nome canonico `Opti_plus_plus`.
- Per le API GitHub in sandbox si usa REST (`gh api`); GraphQL non è disponibile.

## Aggiornamento 2026-12-25 (fase 6)

Voci chiuse in `doc/status/TODO.md`: 41 (robust design con perturbazioni fallite), 42 (campionamento casuale in `Explorer`), 45 (test dei setter di `AnalysisParameter`). Voce 39 (NSGA-II) aperta: misure di tempo e sweep dei parametri fatti, confronto a operatori equivalenti richiede un NSGA-II binario.

Nuovo test `benchmark_functions` (`test/test_benchmark_functions.cpp`, funzioni in `test/TestFunctions.h`): 18 controlli, 16 passano. Falliscono G06 (vincoli, −6914.97 contro −6961.81) e ZDT3 (errore massimo sul fronte 0.0124 contro 0.01). Le soglie sono quelle fissate prima della corsa e non sono state modificate.

| Verifica | Compilatore | Risultato |
|---|---|---|
| Build Debug, `-Wall -Wextra` | GCC 13.3 | build senza warning nei file modificati; ctest: tutti i test verdi tranne `benchmark_functions` |
| Build Debug | Clang 18.1 | build senza warning nei file modificati; ctest: tutti i test verdi tranne `benchmark_functions` |
| Oracolo NSGA-II-cpp | GCC 14.2 Release | ctest 19/20: l'oracolo passa; fallisce solo `benchmark_functions` |

## Aggiornamento 2026-12-29 (documentazione Doxygen dei sorgenti)

Commenti Doxygen aggiunti o corretti in 39 file di `src/` e negli header di `include/` che ne avevano bisogno. Il passaggio è solo documentale: il codice non è stato toccato. Le frasi corrette sono elencate nella voce 140 del TODO. Ci sono anche possibili bug letti dal codice ma non riprodotti: sono nella voce 141.

| Verifica | Strumento | Risultato |
|---|---|---|
| Codice invariato rispetto a `HEAD` su 55 file modificati (commenti, righe vuote e indentazione esclusi dal confronto solo per i commenti) | script Python fuori dal repo, confronto del testo senza commenti | 55 file OK, nessuna riga di codice cambiata |
| Build Doxygen della configurazione pubblica (`doc/Doxyfile`) | Doxygen 1.9.8 | exit 0, 0 warning |
| Compilazione e test | CMake | non eseguiti: il sottomodulo `3rdParty/TK4CPP` è vuoto nel clone, quindi la configurazione si ferma |
