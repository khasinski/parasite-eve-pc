# Wymagane scenariusze i sanitizatory

`tests/suites/*.json` deklaruje nazwy wymaganych testów i targety potrzebne do ich
zbudowania. Runner odrzuca brak testu w CTest, pominięcie, błąd oraz niekompletny
raport. Nie opiera poprawności na samej liczbie testów ani na zielonym kodzie
wyjścia CTest, który dopuszcza skip.

```sh
cmake -S . -B build -DBUILD_TESTING=ON -DPE_MODS=ON -DPE_SANITIZERS=ON
python3 tools/run_test_suite.py build tests/suites/source-sanitizers.json --build
```

`PE_SANITIZERS` włącza ASan i UBSan dla kodu gry/modów oraz fixture. Kod zależności
PsyZ/SDL pozostaje w standardowej konfiguracji. Opcja wymaga natywnego Unix
GCC/Clang, nie jest ustawieniem wydania. Wymagane targety zachowują aktywne assert.

`PE_FUZZERS=ON` wymaga pełnego Clang z runtime libFuzzer oraz sanitizatorów.
Apple Clang nie zawsze zawiera ten runtime; na macOS można wskazać Homebrew LLVM:

```sh
cmake -S . -B build-fuzz -DBUILD_TESTING=ON -DPE_MODS=ON \
  -DPE_SANITIZERS=ON -DPE_FUZZERS=ON \
  -DCMAKE_C_COMPILER="$(brew --prefix llvm)/bin/clang"
cmake --build build-fuzz --target fuzz-import-json
ctest --test-dir build-fuzz --output-on-failure -R '^fuzz-import-json-smoke$'
```

Fuzz smoke jest deterministycznym sprawdzeniem 10000 wejść do parsera metadata
importera. Nie zastępuje długiego fuzzowania z korpusem ani testów innych formatów.
Workflow `native-sanitizers` wykonuje suite i fuzz smoke na push/PR/manual.

Obecny manifest jest bramką dla źródłowych regresji I/O/import/UI. Nie stanowi
jeszcze bramki wydania całej gry. Osobno wymagane pozostają scenariusze save/load,
EX i kombinacji modów, legalne retail fixture USA/JP oraz testy urządzeń.
